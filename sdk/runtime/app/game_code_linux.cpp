// Native Linux preparation uses the same recompiler and guest headers as Windows,
// with ELF shared objects and the System V ABI. No window, saves or settings are opened here.
#include "app/app.h"
#include "app/installed_game.h"
#include "core/log.h"
#include "cpu/dispatch.h"
#include "image_symbols.h"
#include "kernel/disc.h"

#include <toml++/toml.hpp>
#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <dlfcn.h>
#include <fcntl.h>
#include <fstream>
#include <map>
#include <signal.h>
#include <sys/file.h>
#include <sys/sysinfo.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>

namespace app {
namespace {
namespace fs = std::filesystem;

struct Image {
    std::string name;
    std::string xex;
    fs::path config;
    uint32_t partitions = 0;
};
struct Job { fs::path source, object; uint64_t bytes; };

fs::path Compiler() { return ExeDir() / "compiler"; }
fs::path Work(const Image& image) { return RuntimeDir() / "compiler/work" / image.name; }
fs::path Code(const Image& image) { return RuntimeDir() / (image.name + ".so"); }

bool Failure(const char* message) {
    LOGE("Game code: %s", message);
    return false;
}

void Progress(const char* stage, size_t done, size_t total) {
    std::printf("{\"type\":\"progress\",\"stage\":\"%s\",\"done\":%zu,\"total\":%zu}\n", stage, done, total);
    std::fflush(stdout);
}

bool Read(const fs::path& path, std::vector<uint8_t>& bytes) {
    std::string data;
    if (!installed::Read(path, 512ull * 1024 * 1024, data)) return false;
    bytes.assign(data.begin(), data.end());
    return !bytes.empty();
}

bool Write(const fs::path& path, const char* data, size_t size) {
    const auto temporary = path.string() + ".tmp";
    const int file = open(temporary.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC | O_NOFOLLOW, 0644);
    if (file < 0) return false;
    size_t done = 0;
    while (done < size) {
        const auto count = write(file, data + done, size - done);
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) break;
        done += size_t(count);
    }
    const bool stored = done == size && fsync(file) == 0;
    const bool closed = close(file) == 0;
    if (stored && closed && rename(temporary.c_str(), path.c_str()) == 0) return true;
    unlink(temporary.c_str());
    return false;
}

bool Stamp(const Image& image, const std::vector<uint8_t>& xex, std::string& stamp) {
    std::vector<uint8_t> host;
    if (!Read(ExeDir() / image.name, host)) return Failure("The native executable could not be read for verification.");
    stamp = Sha1(host) + " " + Sha1(xex) + " linux-elf-x86-64-v2-v1";
    return true;
}

bool Current(const Image& image, const std::string& stamp) {
    std::error_code ec;
    if (!fs::is_regular_file(Code(image), ec) || fs::file_size(Code(image), ec) == 0 || ec) return false;
    std::ifstream input(Work(image) / "built.txt");
    std::string saved;
    return std::getline(input, saved) && saved == stamp;
}

bool Images(std::vector<Image>& images) {
    for (const auto& [xex, executable] : kGame.images) {
        Image image{executable, xex};
        std::error_code ec;
        for (const auto& entry : fs::directory_iterator(Compiler() / "config", ec)) {
            if (entry.path().extension() != ".toml") continue;
            try {
                auto table = toml::parse_file(entry.path().string());
                if (fs::path(table["xex"]["library"].value_or(std::string())).stem() != executable) continue;
                if (!image.config.empty()) return Failure("More than one compiler configuration selects this game image.");
                const auto partitions = table["xex"]["partitions"].value_or(int64_t(0));
                if (partitions < 1 || partitions > 1024) return Failure("The compiler partition count is invalid.");
                image.config = entry.path();
                image.partitions = uint32_t(partitions);
            } catch (const toml::parse_error&) {
                return Failure("The compiler configuration could not be parsed.");
            }
        }
        if (ec || image.config.empty()) return Failure("The native compiler configuration is missing.");
        images.push_back(std::move(image));
    }
    return !images.empty() || Failure("No native game image is configured.");
}

class Processes {
public:
    Processes() {
        fs::create_directories(RuntimeDir() / "logs");
        log_ = open((RuntimeDir() / "logs/compile.log").c_str(), O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0644);
    }
    ~Processes() {
        for (const auto process : children_) kill(process, SIGKILL);
        for (const auto process : children_) { int status; while (waitpid(process, &status, 0) < 0 && errno == EINTR) {} }
        if (log_ >= 0) close(log_);
    }
    pid_t Start(const std::vector<std::string>& command, const fs::path& directory) {
        if (log_ < 0 || command.empty()) return -1;
        std::vector<char*> arguments;
        for (const auto& value : command) arguments.push_back(const_cast<char*>(value.c_str()));
        arguments.push_back(nullptr);
        const pid_t process = fork();
        if (process == 0) {
            if (chdir(directory.c_str()) || dup2(log_, STDOUT_FILENO) < 0 || dup2(log_, STDERR_FILENO) < 0) _exit(126);
            execv(arguments[0], arguments.data());
            _exit(127);
        }
        if (process > 0) children_.push_back(process);
        return process;
    }
    bool Wait(pid_t process) {
        if (process <= 0) return false;
        int status = 0;
        pid_t result;
        do { result = waitpid(process, &status, 0); } while (result < 0 && errno == EINTR);
        children_.erase(std::remove(children_.begin(), children_.end(), process), children_.end());
        return result == process && WIFEXITED(status) && WEXITSTATUS(status) == 0;
    }
    bool Run(const std::vector<std::string>& command, const fs::path& directory) { return Wait(Start(command, directory)); }
private:
    int log_ = -1;
    std::vector<pid_t> children_;
};

size_t Slots() {
    struct sysinfo memory{};
    const auto cpus = std::max(1u, std::thread::hardware_concurrency());
    if (sysinfo(&memory)) return 1;
    const uint64_t available = uint64_t(memory.freeram) * memory.mem_unit;
    return std::clamp<size_t>(available / (512ull << 20), 1, std::min(cpus, 8u));
}

bool Validate(const fs::path& path) {
    void* module = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
    if (!module) {
        LOGE("Game code: ELF validation failed: %s", dlerror());
        return false;
    }
    bool valid = true;
    for (const auto* name : {"PPCFuncMappings", "PPCImports", "PPCCodeBase", "PPCCodeEnd", "PPCEntryPoint", "PPCBodies", "PPCExactCallees"})
        if (!dlsym(module, name)) valid = false;
    dlclose(module);
    return valid;
}

bool Build(const Image& image, const std::vector<uint8_t>& xex, const std::string& stamp) {
    for (const auto* name : {"xex_recomp", "clang++", "ld.lld"})
        if (access((Compiler() / name).c_str(), X_OK)) return Failure("A native compiler component is missing or not executable.");
    const auto work = Work(image);
    fs::create_directories(work);
    if (!Write(work / image.xex, reinterpret_cast<const char*>(xex.data()), xex.size())) return Failure("The compiler input could not be saved.");
    Processes run;
    Progress("translate", 0, 1);
    if (!run.Run({(Compiler() / "xex_recomp").string(), image.config.string(), (work / image.xex).string(),
                  work.string(), "--xdk", (Compiler() / "xdk").string()}, work)) return Failure("Native translation failed. See logs/compile.log.");
    Progress("translate", 1, 1);

    std::vector<Job> jobs;
    std::vector<std::string> names{"ppc_func_mapping"};
    for (uint32_t index = 0; index < image.partitions; ++index) names.push_back("ppc_recomp." + std::to_string(index));
    auto newest = fs::last_write_time(work / "ppc_recomp_shared.h");
    newest = std::max(newest, fs::last_write_time(Compiler() / "clang++"));
    for (const auto& entry : fs::recursive_directory_iterator(Compiler() / "include"))
        if (entry.is_regular_file()) newest = std::max(newest, entry.last_write_time());
    std::ifstream architecture_file(work / "architecture.txt");
    std::string architecture;
    const bool compatible = std::getline(architecture_file, architecture) && architecture == "linux-elf-x86-64-v2-v1";
    for (const auto& name : names) {
        Job job{work / (name + ".cpp"), work / (name + ".o"), 0};
        job.bytes = fs::file_size(job.source);
        std::error_code ec;
        const auto compiled = fs::last_write_time(job.object, ec);
        if (!compatible || ec || compiled < newest || compiled < fs::last_write_time(job.source)) jobs.push_back(job);
    }
    std::sort(jobs.begin(), jobs.end(), [](const Job& left, const Job& right) { return left.bytes > right.bytes; });
    std::map<pid_t, const Job*> running;
    size_t next = 0, done = 0;
    Progress("compile", 0, jobs.size());
    while (next < jobs.size() || !running.empty()) {
        while (next < jobs.size() && running.size() < Slots()) {
            const auto& job = jobs[next++];
            const auto include = Compiler() / "include";
            const auto process = run.Start({(Compiler() / "clang++").string(), "-std=c++20", "-O2", "-march=x86-64-v2", "-fPIC",
                "-ffp-contract=off", "-fno-math-errno", "-fno-strict-aliasing", "-fno-exceptions", "-fno-rtti", "-DNDEBUG", "-DPPC_GAME_CODE",
                "-nostdinc", "-nostdinc++", "-w", "-mllvm", "-inline-threshold=500", "-isystem", (include / "freestanding").string(),
                "-I", include.string(), "-c", job.source.string(), "-o", job.object.string() + ".tmp"}, work);
            if (process < 0) return Failure("The native compiler could not start.");
            running.emplace(process, &job);
        }
        // Waiting for an owned compiler keeps unrelated host children outside our lifecycle.
        const auto [process, job] = *running.begin();
        if (!run.Wait(process)) return Failure("Native compilation failed. See logs/compile.log.");
        fs::rename(job->object.string() + ".tmp", job->object);
        running.erase(process);
        Progress("compile", ++done, jobs.size());
    }
    const auto prepared = work / "prepared.so";
    std::vector<std::string> link{(Compiler() / "ld.lld").string(), "-shared", "--hash-style=gnu", "--build-id=sha1",
                                  "-soname", image.name + ".so", "-o", prepared.string()};
    for (const auto& name : names) link.push_back((work / (name + ".o")).string());
    Progress("link", 0, 1);
    if (!run.Run(link, work) || !Validate(prepared)) return Failure("Native shared-object linking or loading failed. See logs/compile.log.");
    const int file = open(prepared.c_str(), O_RDONLY | O_CLOEXEC);
    if (file < 0) return Failure("The prepared shared object is missing.");
    const bool flushed = fsync(file) == 0;
    close(file);
    if (!flushed) return Failure("The prepared shared object could not be flushed.");
    fs::rename(prepared, Code(image));
    const std::string architecture_stamp = "linux-elf-x86-64-v2-v1\n";
    const auto built = stamp + "\n";
    if (!Write(work / "architecture.txt", architecture_stamp.data(), architecture_stamp.size()) ||
        !Write(work / "built.txt", built.data(), built.size())) return Failure("The native game preparation record could not be saved.");
    Progress("link", 1, 1);
    return Current(image, stamp);
}

bool Prepare(const GameFiles& game) {
    fs::create_directories(RuntimeDir() / "compiler/work");
    const int lock = open((RuntimeDir() / "compiler/work/prepare.lock").c_str(), O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (lock < 0) return Failure("The game preparation lock could not be opened.");
    struct Close { int value; ~Close() { close(value); } } held{lock};
    if (flock(lock, LOCK_EX | LOCK_NB)) return Failure("Another native game preparation is running.");
    std::vector<Image> images;
    if (!Images(images)) return false;
    for (const auto& image : images) {
        std::vector<uint8_t> xex;
        if (image.xex == IMAGE_XEX) xex = game.xex;
        else if (!Read(game.dir / image.xex, xex)) {
            const auto* disc = kernel::MountedDisc();
            if (!disc || !disc->Load(image.xex, xex)) return Failure("A configured game executable is missing.");
        }
        if (xex.empty()) return Failure("The game executable is empty.");
        std::string stamp;
        if (!Stamp(image, xex, stamp)) return false;
        if (!Current(image, stamp) && !Build(image, xex, stamp)) return false;
        if (!Current(image, stamp) || !Validate(Code(image))) return Failure("Native game-code verification failed.");
    }
    return true;
}
} // namespace

bool PrepareGameCodeOffline(const GameFiles& game) {
    bool prepared = false;
    try { prepared = Prepare(game); }
    catch (const std::exception& error) { LOGE("Native game preparation: %s", error.what()); }
    std::fputs(prepared ? "{\"type\":\"complete\",\"stage\":\"game_code\"}\n" :
        "{\"type\":\"error\",\"message\":\"Native game preparation failed. See logs/compile.log.\"}\n", stdout);
    std::fflush(stdout);
    logx::Flush();
    return prepared;
}

bool PrepareGameCode(const GameFiles& game) {
    if (!PrepareGameCodeOffline(game)) return false;
    std::error_code ec;
    const auto executable = fs::read_symlink("/proc/self/exe", ec).filename();
    return !ec && dispatch::Load(RuntimeDir() / (executable.string() + ".so"));
}
} // namespace app
