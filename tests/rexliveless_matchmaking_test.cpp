// Production guest/session/network ABI against a real loopback mock HTTP service.
// The small UDP admission protocol below is a fixture, not Condemned 2 gameplay.
#define C2_FIXTURE_REAL_HTTP
#include "rexliveless_guest_fixture.h"
#include <filesystem>
#include <fstream>
#include <nlohmann/json.hpp>
#include "live_sessions.h"
namespace {
using json = nlohmann::json;
constexpr uint32_t object = 0x9000, message_buffer = 0x2000, session_info = 0x3000,
    attributes = 0x3400, search_output = 0x5000, search_size = 8 * 1326 + 8,
    address = 0x8000, remote_address = 0x8010, from_length = 0x8020, token_output = 0x8030,
    send_buffer = 0x8100, receive_buffer = 0x8200;
constexpr uint64_t host_xuid = 0x0009000000001001, joiner_xuid = 0x0009000000001002,
    third_xuid = 0x0009000000001003;
// sub_8269BD40 uses procedure 0, no properties, contexts 800A/800B and optional 1.
constexpr uint32_t match_context = 0x800A, game_context = 0x800B, game_mode = 0, map_value = 7;
http::Endpoint endpoint;
Backend* account = nullptr;
const auto begin = std::chrono::steady_clock::now();

void Require(bool condition, const char* phase) {
  if (!condition) throw std::runtime_error(phase);
}
void Equal(uint32_t result, uint32_t expected, const char* phase) {
  if (result != expected) {
    char error[256]; std::snprintf(error, sizeof(error), "%s: result=%08X expected=%08X", phase, result, expected);
    throw std::runtime_error(error);
  }
}
void Tick() {
  if (account) account->Update(std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count());
}
json Control(const std::string& path, const json& body = json::object()) {
  const auto response = http::Request(endpoint, "POST", path, body.dump(), "", "application/json", 3000);
  Require(response.status == 200, "fixture control request");
  return json::parse(response.body);
}
void Event(const std::string& name) {
  std::printf("PHASE %s\n", name.c_str()); std::fflush(stdout);
  Control("/fixture/event", {{"name", name}});
}
uint32_t Message(uint32_t id, uint32_t size, uint32_t overlapped = 0) {
  return Invoke(0x1F7, {0xFB, id, overlapped, message_buffer, size});
}
void SetAttributes() {
  for (const auto& [id, value] : {std::pair{match_context, 1u}, std::pair{game_context, game_mode}, std::pair{1u, map_value}}) {
    Fill(At(message_buffer), 0, 32);
    Store32(At(message_buffer + 16), id); Store32(At(message_buffer + 20), value);
    Equal(Message(0xB0006, 24), 0, "advertise title context");
  }
}
void Create(bool host) {
  Fill(At(message_buffer), 0, 32);
  Store32(At(message_buffer), object); Store32(At(message_buffer + 4), host ? 3 : 2);
  Store32(At(message_buffer + 8), 2); Store32(At(message_buffer + 20), session_info);
  Store32(At(message_buffer + 24), 0x3100);
  Equal(Message(0xB0010, 28), 0, host ? "create host" : "create joiner");
}
uint32_t Member(uint64_t xuid, bool join, bool local = false) {
  Fill(At(message_buffer), 0, 20); Store32(At(message_buffer), object);
  Store32(At(message_buffer + 4), 1);
  Store32(At(message_buffer + (local ? 12 : 8)), attributes);
  if (local) Store32(At(attributes), 0); else Store64(At(attributes), xuid);
  Store32(At(attributes + 8), 0); Store32(At(message_buffer + 16), attributes + 8);
  return Message(join ? 0xB0012 : 0xB0013, join ? 20 : 16);
}
void Delete() {
  Store32(At(message_buffer), object); Equal(Message(0xB0011, 4), 0, "delete session");
}
uint32_t Search(uint32_t mode = game_mode, uint32_t size = search_size, uint32_t expected = 0, uint32_t map = 0) {
  Fill(At(message_buffer), 0, 32); Fill(At(attributes), 0, 0x40);
  Store32(At(message_buffer), 0); Store32(At(message_buffer + 8), 8);
  Store16(At(message_buffer + 14), map ? 3 : 2);
  Store32(At(message_buffer + 20), attributes);
  Store32(At(message_buffer + 24), size); Store32(At(message_buffer + 28), search_output);
  Store32(At(attributes), match_context); Store32(At(attributes + 4), 1);
  Store32(At(attributes + 8), game_context); Store32(At(attributes + 12), mode);
  Store32(At(attributes + 16), 1); Store32(At(attributes + 20), map);
  // The game's sub_8269BD40 passes its XOVERLAPPED after the local size query.
  Equal(Message(0xB0016, 32, 0x4100), 997, "title B0016 overlapped session search");
  Equal(Load32(At(0x4100)), expected & 0xFFFFu, "search completion status");
  Equal(Load32(At(0x4118)), expected, "search extended error");
  Require(event_state == 1, "search completion event signaled");
  return expected ? 0 : Load32(At(search_output));
}
uint32_t OpenSocket() {
  const uint32_t socket = Invoke(3, {0, 2, 2, 17}); Require(socket != 0xFFFFFFFF, "create UDP socket");
  Fill(At(address), 0, 16); Store16(At(address), 2); Store16(At(address + 2), 1001);
  Equal(Invoke(0xB, {0, socket, address, 16}), 0, "bind title port 1001");
  Store32(At(attributes), 1); Equal(Invoke(6, {0, socket, 0x8004667E, attributes}), 0, "nonblocking UDP");
  return socket;
}
void Send(uint32_t socket, uint32_t destination, const std::string& packet) {
  Copy(At(send_buffer), packet.data(), packet.size());
  Equal(Invoke(0x18, {0, socket, send_buffer, uint32_t(packet.size()), 0, destination, 16}),
        uint32_t(packet.size()), "send peer datagram");
}
std::string Receive(uint32_t socket, std::chrono::milliseconds timeout = std::chrono::seconds(10)) {
  const auto deadline = std::chrono::steady_clock::now() + timeout;
  while (std::chrono::steady_clock::now() < deadline) {
    Tick(); Store32(At(from_length), 16);
    const uint32_t count = Invoke(0x14, {0, socket, receive_buffer, 512, 0, remote_address, from_length});
    if (count != 0xFFFFFFFF && count) return std::string(reinterpret_cast<char*>(At(receive_buffer)), count);
    if (count == 0xFFFFFFFF) Equal(Invoke(0x1B, {}), 10035, "receive would-block");
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
  }
  throw std::runtime_error("peer UDP timeout");
}
void Exchange(uint32_t socket, const std::string& request, const std::string& expected) {
  Send(socket, address, request); Require(Receive(socket) == expected, "peer response payload");
}
void CheckHostQos(bool enabled = true, const std::string& payload = "") {
  Store32(At(attributes), session_info);
  Equal(Invoke(0x46, {0, 1, 0, attributes, 0, 0, 0, 0, 4, 0, 0, 0, token_output}), 0, "retrieve host QoS over HTTP");
  const uint32_t qos = Load32(At(token_output));
  Require(bool(At(qos)[8] & 2) == enabled, "host listener CONTACTED state");
  Require(Load16(At(qos + 14)) == payload.size(), "guest sees only title QoS payload length");
  Require(bool(At(qos)[8] & 8) == !payload.empty(), "DATA_RECEIVED excludes protocol metadata");
  if (payload.empty()) Equal(Load32(At(qos + 16)), 0, "no guest pointer for empty QoS payload");
  else Require(std::memcmp(At(Load32(At(qos + 16))), payload.data(), payload.size()) == 0, "published QoS payload preserved");
  Equal(Invoke(0x48, {0, qos}), 0, "release QoS result");
}
void Host() {
  SetAttributes(); Create(true); Equal(Member(host_xuid, true, true), 0, "host local member");
  Equal(Invoke(0x45, {0, session_info, 0, 0, 0, 1}), 0, "native title ENABLE-only QoS listener");
  const auto qos_deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
  bool published = false;
  while (!published && std::chrono::steady_clock::now() < qos_deadline) {
    const auto state = Control("/fixture/state");
    for (const auto& session : state.at("sessions")) published |= session.contains("qos");
    if (!published) std::this_thread::sleep_for(std::chrono::milliseconds(2));
  }
  Require(published, "host QoS reached actual local HTTP server");
  const uint32_t socket = OpenSocket(); Event("host-ready");
  Require(Receive(socket) == "join", "host received join");
  Require((Load32(At(remote_address + 4)) & 0xFF000000u) == 0xAB000000u, "peer XNADDR token returned by recvfrom");
  Equal(Member(joiner_xuid, true), 0, "host admits remote member");
  Event("host-admitted"); Send(socket, remote_address, "joined");
  for (const auto& [command, flags] : {std::pair{"disable", 2u}, std::pair{"enable", 1u},
                                     std::pair{"data", 4u}, std::pair{"release", 16u}, std::pair{"enable", 1u}}) {
    Require(Receive(socket) == command, "host received listener state command");
    const bool data = flags == 4;
    if (data) Copy(At(attributes), "fixture-qos", 11);
    Equal(Invoke(0x45, {0, session_info, data ? attributes : 0, data ? 11u : 0u, 0, flags}), 0, "update QoS listener state");
    Send(socket, remote_address, command);
  }
  Require(Receive(socket) == "third", "host received full probe");
  Equal(Member(third_xuid, true), 0x80070008, "host rejects third member when full");
  Event("host-full-rejected"); Send(socket, remote_address, "full");
  Require(Receive(socket) == "leave", "host received leave");
  Equal(Member(joiner_xuid, false), 0, "host removes remote member");
  Event("host-left"); Send(socket, remote_address, "left");
  Require(Receive(socket) == "end", "host received end request");
  Delete(); Event("host-ended"); Send(socket, remote_address, "ended");
  Equal(Invoke(4, {0, socket}), 0, "close host UDP");
}
void Joiner() {
  Require(Search(game_mode + 1) == 0, "no-match filter returns zero results");
  Require(Search(game_mode, search_size, 0, map_value + 1) == 0, "optional title map context no-match");
  Require(Search(game_mode, search_size, 0, map_value) == 1, "optional title map context match");
  Require(Search() == 1, "find advertised game");
  uint32_t result = Load32(At(search_output + 4));
  Require(Load32(At(result + 0x3C)) == 1 && Load32(At(result + 0x44)) == 1, "one host and one open public slot");
  Copy(At(session_info), At(result), 60);
  const auto original_info = std::vector<uint8_t>(At(session_info), At(session_info) + 60);
  CheckHostQos();
  Search(game_mode, 8, 0x8007007A); // size failure must not look like empty success
  Create(false); Equal(Member(joiner_xuid, true, true), 0, "joiner local member");
  Equal(Invoke(0x39, {0, session_info + 8, session_info, token_output}), 0, "map host XNADDR");
  const uint32_t peer = Load32(At(token_output)); Require((peer & 0xFF000000u) == 0xAB000000u, "secure peer token");
  Equal(Invoke(0x42, {0, peer}), 2, "peer connection mapping ready");
  const uint32_t socket = OpenSocket();
  Fill(At(address), 0, 16); Store16(At(address), 2); Store16(At(address + 2), 1001); Store32(At(address + 4), peer);
  Exchange(socket, "join", "joined");
  CheckHostQos();
  Exchange(socket, "disable", "disable"); CheckHostQos(false);
  Exchange(socket, "enable", "enable"); CheckHostQos();
  Exchange(socket, "data", "data"); CheckHostQos(true, "fixture-qos");
  // The service transports only opaque data; malformed metadata must never
  // become guest payload or imply an enabled listener. Legacy data stays valid.
  const auto service_state = Control("/fixture/state");
  const auto session_id = service_state.at("sessions").begin().key();
  const auto saved_wire = service_state.at("sessions").begin().value().at("qos");
  for (const auto* malformed : {"52584C51", "52584C510201000000000000", "52584C510102000000000000",
                                "52584C510101000000000001", "52584C510101000000000401"}) {
    Control("/fixture/qos-wire", {{"id", session_id}, {"data", malformed}}); CheckHostQos(false);
  }
  Control("/fixture/qos-wire", {{"id", session_id}, {"data", "666978747572652D716F73"}});
  CheckHostQos(true, "fixture-qos");
  Control("/fixture/qos-wire", {{"id", session_id}, {"data", saved_wire}});
  Exchange(socket, "release", "release"); CheckHostQos(false);
  Exchange(socket, "enable", "enable"); CheckHostQos();
  Require(Search() == 1, "full game is still discoverable with explicit zero capacity");
  result = Load32(At(search_output + 4));
  Require(Load32(At(result + 0x3C)) == 0 && Load32(At(result + 0x44)) == 2, "server advertises full capacity");
  Exchange(socket, "third", "full");
  Control("/fixture/fail-sessions", {{"enabled", true}});
  Search(game_mode, search_size, 0x8007065B);
  Control("/fixture/fail-sessions", {{"enabled", false}});
  Require(Search() == 1, "discovery recovers after service failure");
  Equal(Member(joiner_xuid, false, true), 0, "joiner local leave");
  Exchange(socket, "leave", "left");
  Require(Search() == 1 && Load32(At(Load32(At(search_output + 4)) + 0x3C)) == 1, "leaving reopens public slot");
  Exchange(socket, "end", "ended");
  Require(Search() == 0, "ended host disappears from discovery");
  Delete(); Equal(Invoke(4, {0, socket}), 0, "close joiner UDP");
  Require(std::memcmp(At(session_info), original_info.data(), original_info.size()) == 0, "session identity preserved through calls");
  Event("joiner-pass");
}
}

int main(int argc, char** argv) {
  try {
    Require(argc == 4, "usage: client host|joiner http://127.0.0.1:port directory");
    const bool host = std::string(argv[1]) == "host";
    Require(host || std::string(argv[1]) == "joiner", "invalid fixture role");
    Require(http::ParseUrl(argv[2], &endpoint) && endpoint.host == "127.0.0.1" && !endpoint.tls && endpoint.port,
            "fixture must connect exclusively to loopback");
#ifdef _WIN32
    _putenv_s("REXLIVELESS_SERVER", argv[2]);
#else
    setenv("REXLIVELESS_SERVER", argv[2], 1);
#endif
    std::filesystem::create_directories(argv[3]); image.title_id = 0x534507D3;
#define REX_ROUTE(name, ordinal) kernel::RegisterExport(kernel::Library::Xam, ordinal, Original);
#include "guest_exports.inc"
#undef REX_ROUTE
    current = std::make_shared<kernel::Thread>(); current->kthread = 0x4000;
    Fill(At(0x4100), 0, 28);
    Store32(At(0x410C), kernel::NewHandle(std::make_shared<kernel::Object>(kernel::ObjType::Event)));
    InstallExports();
    auto backend = CreateServerBackend(argv[3]); account = backend.get();
    bool done = false, signed_in = false;
    backend->SignIn(host ? "FixtureHost" : "FixtureJoiner", "fixture-only", [&](const Result& r) { done = true; signed_in = r.ok; });
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while ((!done || !backend->connected()) && std::chrono::steady_clock::now() < deadline) {
      Tick(); std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    Require(done && signed_in && backend->connected(), "real HTTP backend login and sync");
    live::Attach(0, backend.get()); Require(live::Online(), "authenticated connected online gate");
    if (host) Host(); else Joiner();
    backend->SignOut(); Require(!live::Online(), "signout closes online gate");
    live::Attach(0, nullptr); Shutdown(); account = nullptr;
    std::puts("PASS: production guest imports against loopback HTTP and UDP");
    return 0;
  } catch (const std::exception& error) {
    std::fprintf(stderr, "FAIL: %s\n", error.what());
    live::Attach(0, nullptr); Shutdown();
    return 1;
  }
}
