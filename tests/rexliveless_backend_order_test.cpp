// Exercise the production backend with explicitly ordered HTTP completions.
// No sockets, HTTP library, credentials, or production service are used.
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <utility>
#include "../third_party/rexliveless/src/server_backend.cpp"

namespace logx { void Write(Level, const char*, ...) {} }

namespace fixture {
using namespace rexglue_guide;
struct Pending {
    http::Worker* owner;
    std::string path, token;
    http::Worker::Done callback;
};
struct Ready {
    http::Worker* owner;
    http::Worker::Done callback;
    http::Response response;
};
std::deque<Pending> pending;
std::deque<Ready> ready;

void Require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}
void Respond(const std::string& path, const std::string& token, int status, std::string body) {
    const auto it = std::find_if(pending.begin(), pending.end(), [&](const Pending& request) {
        return request.path == path && request.token == token;
    });
    Require(it != pending.end(), "Expected HTTP request was not queued");
    ready.push_back({it->owner, std::move(it->callback), {status, std::move(body), {}}});
    pending.erase(it);
}
void Forget(http::Worker* owner) {
    std::erase_if(pending, [=](const Pending& request) { return request.owner == owner; });
    std::erase_if(ready, [=](const Ready& response) { return response.owner == owner; });
}
} // namespace fixture

namespace rexglue_guide::http {
Worker::Worker() = default;
Worker::~Worker() { fixture::Forget(this); }
void Worker::Post(Endpoint, std::string, std::string path, std::string, std::string token,
                  Done done, std::string) {
    fixture::pending.push_back({this, std::move(path), std::move(token), std::move(done)});
}
void Worker::Pump() {
    std::deque<fixture::Ready> completions;
    for (auto it = fixture::ready.begin(); it != fixture::ready.end();) {
        if (it->owner != this) { ++it; continue; }
        completions.push_back(std::move(*it));
        it = fixture::ready.erase(it);
    }
    for (auto& response : completions)
        if (response.callback) response.callback(response.response);
}
size_t Worker::pending() const {
    return std::count_if(fixture::pending.begin(), fixture::pending.end(),
                         [this](const fixture::Pending& request) { return request.owner == this; });
}
bool ParseUrl(const std::string& url, Endpoint* endpoint) {
    fixture::Require(url == "http://fixture.invalid:36100", "Unexpected fixture endpoint");
    *endpoint = {"fixture.invalid", 36100, false};
    return true;
}
} // namespace rexglue_guide::http

namespace fixture {
using nlohmann::json;
constexpr const char* kEndpoint = "http://fixture.invalid:36100";
constexpr uint64_t kA = 0x0009000000001234ULL, kB = 0x0009000000005678ULL;
json ProfileJson(bool second = false) {
    return {{"gamertag", second ? "Fixture Two" : "Fixture One"},
            {"xuid", second ? "0009000000005678" : "0009000000001234"},
            {"gamerpic", second ? 2 : 1}};
}
json SyncJson(bool second = false) {
    return {{"me", ProfileJson(second)}, {"friends", json::array()},
            {"requests", json::array()}, {"notifications", json::array()},
            {"messages", json::array()}, {"public_ip", "127.0.0.1"}};
}
std::unique_ptr<Backend> NewBackend(const std::filesystem::path& root, const std::string& name) {
    const auto directory = root / name;
    std::filesystem::create_directories(directory);
    return CreateServerBackend(directory);
}
void Login(Backend& backend, bool second = false) {
    bool success = false;
    backend.SignIn(second ? "Fixture Two" : "Fixture One", "fixture-only-password",
                   [&](const Result& result) { success = result.ok; });
    Respond("/api/account/login", "", 200,
            json{{"token", second ? "token-b" : "token-a"}, {"profile", ProfileJson(second)}}.dump());
    backend.Update(0.0);
    Require(success && backend.signed_in(), "Fixture login did not succeed");
}
void Sync(Backend& backend, bool second = false) {
    Respond("/api/sync", second ? "token-b" : "token-a", 200, SyncJson(second).dump());
    backend.Update(0.0);
    Require(backend.connected(), "Fixture sync did not connect");
}
void LoggedOut(const Backend& backend) {
    const auto snapshot = backend.Snapshot();
    Require(!snapshot.signed_in && !snapshot.connected && snapshot.me.xuid == 0 && snapshot.token.empty(),
            "Late response resurrected signed-out account state");
}
} // namespace fixture

int main(int argc, char** argv) {
    using namespace fixture;
    Require(argc == 2, "Pass an isolated fixture output directory");
    const auto root = std::filesystem::absolute(argv[1]) /
        ("ordered-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
#ifdef _WIN32
    _putenv_s("REXLIVELESS_SERVER", kEndpoint);
#else
    setenv("REXLIVELESS_SERVER", kEndpoint, 1);
#endif
    int passed = 0, failed = 0;
    const auto test = [&](const char* name, auto work) {
        try { work(); ++passed; std::printf("PASS %s\n", name); }
        catch (const std::exception& error) { ++failed; std::printf("FAIL %s: %s\n", name, error.what()); }
        Require(pending.empty() && ready.empty(), "Fixture retained callbacks after backend destruction");
    };
    test("sync after logout", [&] {
        auto backend = NewBackend(root, "sync-logout"); Login(*backend); backend->SignOut();
        Respond("/api/sync", "token-a", 200, SyncJson().dump()); backend->Update(0.0);
        LoggedOut(*backend);
    });
    for (const int status : {200, 401}) test(status == 200 ? "old sync success after new login" : "old sync 401 after new login", [&] {
        auto backend = NewBackend(root, "account-switch-" + std::to_string(status));
        Login(*backend); backend->SignOut(); Login(*backend, true); Sync(*backend, true);
        Respond("/api/sync", "token-a", status, SyncJson().dump()); backend->Update(0.0);
        const auto state = backend->Snapshot();
        Require(state.signed_in && state.connected && state.me.xuid == kB && state.token == "token-b",
                "Old account response changed new account state");
    });
    test("pending login after logout", [&] {
        auto backend = NewBackend(root, "login-logout"); bool success = false;
        backend->SignIn("Fixture One", "fixture-only-password", [&](const Result& result) { success = result.ok; });
        backend->SignOut();
        Respond("/api/account/login", "", 200, json{{"token", "token-a"}, {"profile", ProfileJson()}}.dump());
        backend->Update(0.0); LoggedOut(*backend);
        Require(!success, "Cancelled login reported success");
        const auto account = json::parse(std::ifstream(root / "login-logout" / "account.json"));
        Require(account.value("token", "").empty(), "Cancelled login persisted credentials");
    });
    test("replacement login suspends old account sync", [&] {
        auto backend = NewBackend(root, "sync-during-login"); Login(*backend); Sync(*backend);
        bool success = false;
        backend->SignIn("Fixture Two", "fixture-only-password", [&](const Result& result) { success = result.ok; });
        backend->Update(4.0);
        Require(std::none_of(pending.begin(), pending.end(), [](const Pending& request) {
            return request.path == "/api/sync" && request.token == "token-a";
        }), "Old account started a new sync while replacement login was pending");
        Respond("/api/account/login", "token-a", 200,
                json{{"token", "token-b"}, {"profile", ProfileJson(true)}}.dump());
        backend->Update(4.0);
        Require(success, "Replacement login did not succeed");
        const auto state = backend->Snapshot();
        Require(state.signed_in && state.me.xuid == kB && state.token == "token-b",
                "Replacement login did not activate the new account");
    });
    test("remembered login after logout", [&] {
        const auto directory = root / "remembered-logout"; std::filesystem::create_directories(directory);
        auto account = ProfileJson(); account["server"] = kEndpoint; account["token"] = "token-a";
        std::ofstream(directory / "account.json") << account;
        auto backend = CreateServerBackend(directory); bool success = false;
        backend->SignInRemembered([&](const Result& result) { success = result.ok; }); backend->SignOut();
        Respond("/api/sync", "token-a", 200, SyncJson().dump()); backend->Update(0.0);
        LoggedOut(*backend); Require(!success, "Cancelled remembered login reported success");
    });
    for (int kind = 0; kind != 3; ++kind) test("malformed sync is atomic", [&] {
        auto backend = NewBackend(root, "malformed-sync-" + std::to_string(kind)); Login(*backend); Sync(*backend);
        backend->Update(4.0);
        auto malformed = SyncJson();
        malformed["me"]["gamertag"] = "Changed Name";
        malformed["me"]["gamerpic"] = 2;
        if (kind == 0) malformed["me"] = nullptr;
        if (kind == 1) malformed["friends"] = 42;
        if (kind == 2) malformed["messages"] = json::array({json{{"id", "wrong type"}}});
        Respond("/api/sync", "token-a", 200, malformed.dump()); backend->Update(4.0);
        const auto state = backend->Snapshot();
        Require(state.signed_in && state.me.xuid == kA && state.token == "token-a" && backend->me().xuid == kA &&
                state.me.gamertag == "Fixture One" && backend->me().gamertag == "Fixture One" && backend->me().gamerpic == 1,
                "Malformed sync partially replaced profile");
        const auto account = json::parse(std::ifstream(root / ("malformed-sync-" + std::to_string(kind)) / "account.json"));
        Require(account.at("xuid") == "0009000000001234" && account.at("gamertag") == "Fixture One" &&
                account.at("gamerpic") == 1, "Malformed sync persisted partial profile");
    });
    for (int kind = 0; kind != 4; ++kind) test("invalid login rejected", [&] {
        auto backend = NewBackend(root, "invalid-login-" + std::to_string(kind));
        bool finished = false, success = false;
        backend->SignIn("Fixture One", "fixture-only-password", [&](const Result& result) { finished = true; success = result.ok; });
        auto profile = ProfileJson(); std::string token = "token-a";
        if (kind == 0) profile.erase("xuid");
        if (kind == 1) profile["gamertag"] = "invalid/slash";
        if (kind == 2) token.clear();
        if (kind == 3) profile["xuid"] = "0009000000001234trailing";
        Respond("/api/account/login", "", 200, json{{"token", token}, {"profile", profile}}.dump()); backend->Update(0.0);
        Require(finished && !success, "Invalid server identity accepted as successful login");
        LoggedOut(*backend);
    });
    std::printf("Backend ordering: %d passed, %d failed; no network used.\n", passed, failed);
    return failed ? 1 : 0;
}
