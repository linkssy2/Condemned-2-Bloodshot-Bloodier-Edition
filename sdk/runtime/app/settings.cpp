// the settings file beside the exe
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifdef _WIN32
#include <windows.h>
#else
#include <SDL3/SDL.h>
#include "app/host_window.h"
#include <cstdlib>
#include <string_view>
#include "core/posix_file.h"
#endif

#include <algorithm>
#include <atomic>
#include <fstream>
#include <iterator>
#include <mutex>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>

#include <toml++/toml.hpp>

#include "app/app.h"
#include "audio/xaudio2.h"
#include "core/log.h"

namespace app {

namespace {

const char* kModes[] = {"fullscreen", "borderless", "windowed"};

std::filesystem::path File() { return RuntimeDir() / kGame.settings; }

// "keyboard", "controllerN", both joined by '+', or "none"
std::string PortName(const Port& p) {
    std::string name = p.keyboard ? "keyboard" : "";
    if (p.pad >= 0) name += (name.empty() ? "controller" : "+controller") + std::to_string(p.pad + 1);
    return name.empty() ? "none" : name;
}

// the Windows display language as a console one, English for one the console lacks
uint32_t SystemLanguage() {
#ifdef _WIN32
    LANGID id = GetUserDefaultUILanguage();
    switch (PRIMARYLANGID(id)) {
        case LANG_JAPANESE: return kJapanese;
        case LANG_GERMAN: return kGerman;
        case LANG_FRENCH: return kFrench;
        case LANG_SPANISH: return kSpanish;
        case LANG_ITALIAN: return kItalian;
        case LANG_KOREAN: return kKorean;
        case LANG_PORTUGUESE: return kPortuguese;
        case LANG_POLISH: return kPolish;
        case LANG_RUSSIAN: return kRussian;
        case LANG_CHINESE: {
            WORD sub = SUBLANGID(id);
            bool simplified = sub == SUBLANG_CHINESE_SIMPLIFIED || sub == SUBLANG_CHINESE_SINGAPORE;
            return simplified ? kChineseSimplified : kChineseTraditional;
        }
        default: return kEnglish;
    }
#else
    const char* locale = std::getenv("LC_ALL");
    if (!locale || !*locale) locale = std::getenv("LC_MESSAGES");
    if (!locale || !*locale) locale = std::getenv("LANG");
    const std::string_view name = locale ? locale : "en";
    const std::pair<std::string_view, uint32_t> languages[] = {
        {"ja", kJapanese}, {"de", kGerman}, {"fr", kFrench}, {"es", kSpanish},
        {"it", kItalian}, {"ko", kKorean}, {"pt", kPortuguese}, {"pl", kPolish}, {"ru", kRussian}};
    for (const auto& [prefix, language] : languages) if (name.starts_with(prefix)) return language;
    if (name.starts_with("zh")) return name.starts_with("zh_CN") || name.starts_with("zh_SG") ? kChineseSimplified : kChineseTraditional;
    return kEnglish;
#endif
}

Port ParsePort(const std::string& name, Port fallback) {
    Port p;
    p.keyboard = name.find("keyboard") != std::string::npos;
    if (size_t at = name.find("controller"); at != std::string::npos && at + 10 < name.size()) {
        int n = name[at + 10] - '0';  // the digit after "controller"
        if (n >= 1 && n <= kPorts) p.pad = n - 1;
    }
    return p.keyboard || p.pad >= 0 || name == "none" ? p : fallback;
}

std::string PlayerKey(int port) { return "player" + std::to_string(port + 1); }

// a device sits on one port only, the first that names it; player 1 drives single player, so never empty
void LoadPlayers(const toml::table& t, Settings& s) {
    Port read[kPorts];
    for (int i = 0; i < kPorts; i++) {
        std::string name = t[PlayerKey(i)].value_or(PortName(s.players[i]));
        read[i] = ParsePort(name, s.players[i]);
    }
    for (int i = 0; i < kPorts; i++) {
        for (int j = 0; j < i; j++) {
            if (read[j].keyboard) read[i].keyboard = false;
            if (read[j].pad == read[i].pad) read[i].pad = -1;
        }
    }
    for (int i = 1; i < kPorts && !read[0].keyboard && read[0].pad < 0; i++) std::swap(read[0], read[i]);
    std::copy(std::begin(read), std::end(read), s.players);
}

}  // namespace

Settings& Get() {
    static Settings s;
    return s;
}

void Load() {
    Settings& s = Get();
    toml::table t;
    try {
        t = toml::parse_file(File().string());
    } catch (...) {
        return;
    }
    const auto renderer = t["renderer"].value_or(std::string("d3d12"));
    s.renderer = renderer == "d3d11" ? Renderer::D3D11 : renderer == "vulkan" ? Renderer::Vulkan : Renderer::D3D12;
    std::string mode = t["display_mode"].value_or(std::string(kModes[uint32_t(s.display_mode)]));
    for (uint32_t i = 0; i < 3; i++)
        if (mode == kModes[i]) s.display_mode = DisplayMode(i);
    s.width = t["width"].value_or(s.width);
    s.height = t["height"].value_or(s.height);
    const auto aspect = t["aspect_mode"].value_or(uint32_t(s.aspect_mode));
    s.aspect_mode = aspect <= uint32_t(AspectMode::Superwide) ? AspectMode(aspect) : AspectMode::Auto;
    s.render_percent = t["render_percent"].value_or(s.render_percent);
    s.fps_cap = t["fps_cap"].value_or(s.fps_cap);
    s.vsync = t["vsync"].value_or(s.vsync);
    if (t["hdr"].is_boolean()) s.hdr = t["hdr"].value_or(s.hdr);
    const auto luminance = [&](const char* key, uint32_t current, uint32_t low, uint32_t high) {
        const auto node = t[key];
        return std::clamp(node.is_integer() ? node.value<uint32_t>().value_or(current) : current, low, high);
    };
    s.hdr_peak_nits = luminance("hdr_peak_nits", s.hdr_peak_nits, 200, 4000);
    s.hdr_paper_white_nits = luminance("hdr_paper_white_nits", s.hdr_paper_white_nits, 80, std::min(400u, s.hdr_peak_nits));
    s.aniso = t["anisotropic_filtering"].value_or(s.aniso);
    s.msaa = t["msaa"].value_or(s.msaa);
    s.async_shaders = t["async_shaders"].value_or(s.async_shaders);
    s.custom_textures = t["custom_textures"].value_or(s.custom_textures);
    s.dump_textures = t["dump_textures"].value_or(s.dump_textures);
    s.texture_dump_format = std::min(t["texture_dump_format"].value_or(s.texture_dump_format), 1u);
    s.join_ip = t["join_ip"].value_or(s.join_ip);
    s.microphone = t["microphone"].value_or(s.microphone);
    s.push_to_talk = t["push_to_talk"].value_or(s.push_to_talk);
    LoadPlayers(t, s);
    s.audio_output = std::min(t["audio_output"].value_or(s.audio_output), audio::kOutputMax);
    FocusPauseSetting().store(t["pause_on_focus_loss"].value_or(FocusPauseSetting().load()));
    s.language = std::min(t["language"].value_or(s.language), uint32_t(kRussian));
    for (const Option& o : kGame.options) {
        if (o.flag) *o.flag = t[o.key].value_or(*o.flag);
        else *o.value = t[o.key].value_or(*o.value);
    }
    if (kGame.load) kGame.load(&t);
    audio::SetOutputMode(s.audio_output);
}

namespace {

toml::table Table() {
    const Settings& s = Get();
    toml::table t{{"display_mode", kModes[uint32_t(s.display_mode)]},
                  {"renderer", s.renderer == Renderer::D3D11 ? "d3d11" : s.renderer == Renderer::Vulkan ? "vulkan" : "d3d12"},
                  {"width", int64_t(s.width)},
                  {"height", int64_t(s.height)},
                  {"aspect_mode", int64_t(s.aspect_mode)},
                  {"render_percent", int64_t(s.render_percent)},
                  {"fps_cap", int64_t(s.fps_cap)},
                  {"vsync", s.vsync},
                  {"hdr", s.hdr},
                  {"hdr_peak_nits", int64_t(s.hdr_peak_nits)},
                  {"hdr_paper_white_nits", int64_t(s.hdr_paper_white_nits)},
                  {"anisotropic_filtering", int64_t(s.aniso)},
                  {"msaa", int64_t(s.msaa)},
                  {"async_shaders", s.async_shaders},
                  {"custom_textures", s.custom_textures},
                  {"dump_textures", s.dump_textures},
                  {"texture_dump_format", int64_t(s.texture_dump_format)},
                  {"join_ip", s.join_ip},
                  {"microphone", s.microphone},
                  {"push_to_talk", s.push_to_talk},
                  {"audio_output", int64_t(s.audio_output)},
                  {"pause_on_focus_loss", FocusPauseSetting().load()},
                  {"language", int64_t(s.language)}};
    for (int i = 0; i < kPorts; i++) t.insert(PlayerKey(i), PortName(s.players[i]));
    for (const Option& o : kGame.options) {
        if (o.flag) t.insert(o.key, *o.flag);
        else t.insert(o.key, int64_t(*o.value));
    }
    if (kGame.save) kGame.save(&t);
    return t;
}

}  // namespace

bool Save(std::string* error) {
    std::lock_guard lock(UiLock());
    if (error) error->clear();
    const auto file = File();
#ifdef _WIN32
    const auto temporary = std::filesystem::path(file.wstring() + L".tmp." + std::to_wstring(GetCurrentProcessId()));
#else
    auto temporary = file;
    temporary += ".tmp." + std::to_string(getpid());
    bool owned_temporary = false;
#endif
    try {
        toml::table contents;
        if (std::filesystem::exists(file)) contents = toml::parse_file(file.string());
        // Preserve unknown settings, including future fields within title-owned tables.
        auto merge = [](auto&& self, toml::table& into, const toml::table& from) -> void {
            for (auto&& [key, value] : from) {
                if (auto src = value.as_table(); src && into[key].is_table()) self(self, *into[key].as_table(), *src);
                else into.insert_or_assign(key, value);
            }
        };
        merge(merge, contents, Table());
#ifdef _WIN32
        std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
        output << contents << '\n';
        output.flush();
        if (!output) throw std::runtime_error("write or flush failed");
        output.close();
        if (!output) throw std::runtime_error("close failed");
        if (!MoveFileExW(temporary.c_str(), file.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
            throw std::runtime_error("atomic replacement failed (Windows error " + std::to_string(GetLastError()) + ")");
#else
        std::ostringstream output; output << contents << '\n';
        const auto bytes = output.str();
        // Reserve first so cleanup can never remove somebody else's temporary file.
        posix_file::File reserved(::open(temporary.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600));
        owned_temporary = true;
        size_t done = 0;
        while (done < bytes.size()) {
            const auto n = ::write(reserved.fd, bytes.data() + done, bytes.size() - done);
            if (n < 0 && errno == EINTR) continue;
            posix_file::Check(n > 0); done += size_t(n);
        }
        posix_file::Check(::fsync(reserved.fd) == 0);
        posix_file::Check(::rename(temporary.c_str(), file.c_str()) == 0);
        owned_temporary = false;
        posix_file::SyncDirectory(file.parent_path());
#endif
        return true;
    } catch (const std::exception& failure) {
        std::error_code ignored;
#ifdef _WIN32
        std::filesystem::remove(temporary, ignored);
#else
        if (owned_temporary) std::filesystem::remove(temporary, ignored);
#endif
        const std::string message = "Could not save " + file.string() + ": " + failure.what();
        if (error) *error = message;
        LOGR("settings: %s", message.c_str());
        return false;
    }
}

void LogSettings() {
    std::ostringstream text;
    text << Table();
    std::istringstream lines(text.str());
    LOGR("Settings:");
    for (std::string line; std::getline(lines, line);)
        if (!line.empty()) LOGR("  %s", line.c_str());
}

Mode Desktop() {
#ifdef _WIN32
    HMONITOR mon = MonitorFromWindow(static_cast<HWND>(Window()), MONITOR_DEFAULTTOPRIMARY);
    MONITORINFOEXW mi{};
    mi.cbSize = sizeof(mi);
    DEVMODEW dm{};
    dm.dmSize = sizeof(dm);
    if (GetMonitorInfoW(mon, &mi) && EnumDisplaySettingsW(mi.szDevice, ENUM_REGISTRY_SETTINGS, &dm))
        return {dm.dmPelsWidth, dm.dmPelsHeight};
    return {uint32_t(GetSystemMetrics(SM_CXSCREEN)), uint32_t(GetSystemMetrics(SM_CYSCREEN))};
#else
    return HostDesktop();
#endif
}

Mode Output() {
    const Settings& s = Get();
    if (s.width && s.height) return {s.width, s.height};
    return Desktop();
}

namespace {
bool IsWidescreen(AspectMode aspect, Mode output) {
    if (aspect == AspectMode::Display || aspect == AspectMode::Ultrawide || aspect == AspectMode::Superwide) return true;
    if (aspect == AspectMode::Widescreen) return true;
    if (aspect == AspectMode::Standard) return false;
    return uint64_t(output.width) * 2 >= uint64_t(output.height) * 3;
}
}
bool Widescreen() {
    // The guest caches its video mode at boot; presentation must keep that same
    // aspect until restart instead of stretching an already-rendered camera view.
    static const bool wide = IsWidescreen(Get().aspect_mode, Output());
    return wide;
}

Mode CachedOutput();
float PresentationAspect() {
    std::lock_guard lock(UiLock());
    switch (Get().aspect_mode) {
    case AspectMode::Display: {
        const auto mode = CachedOutput();
        return mode.height ? std::clamp(float(mode.width) / mode.height, 16.f / 9.f, 32.f / 9.f) : 16.f / 9.f;
    }
    case AspectMode::Ultrawide: return 21.f / 9.f;
    case AspectMode::Superwide: return 32.f / 9.f;
    default: return Widescreen() ? 16.f / 9.f : 4.f / 3.f;
    }
}

// Output for every frame: the desktop mode lookup reads the registry, so it runs again only when the resolution
// setting or the window's monitor changes
Mode CachedOutput() {
#ifdef _WIN32
    struct Key {
        uint32_t width;
        uint32_t height;
#ifdef _WIN32
        HMONITOR monitor;
#else
        SDL_DisplayID monitor;
#endif
        bool operator==(const Key&) const = default;
    };
    static std::mutex lock;
    static Key key{};
    static Mode mode{};
    const Settings& s = Get();
#ifdef _WIN32
    Key now{s.width, s.height, MonitorFromWindow(static_cast<HWND>(Window()), MONITOR_DEFAULTTOPRIMARY)};
#else
    const auto window=static_cast<SDL_Window*>(Window());
    Key now{s.width,s.height,window?SDL_GetDisplayForWindow(window):SDL_GetPrimaryDisplay()};
#endif
    std::lock_guard<std::mutex> guard(lock);
    if (!(now == key) || !mode.height) {
        key = now;
        mode = Output();
    }
    return mode;
#else
    // Desktop() is already an atomic main-thread snapshot on SDL.
    return Output();
#endif
}

float RenderScale(uint32_t guest_height) {
    float h = CachedOutput().height * (Get().render_percent / 100.0f);
    return guest_height ? std::max(h / guest_height, 0.1f) : 1.0f;
}

uint32_t ResolveLanguage(uint32_t setting) {
    // The optional pack substitutes only the English text database. Audio stays on the retail paths.
    if (!setting && RussianInstalled()) return kEnglish;
    uint32_t language = setting ? setting : SystemLanguage();
    const std::vector<uint32_t>& shipped = kGame.languages;
    return std::find(shipped.begin(), shipped.end(), language) != shipped.end() ? language : uint32_t(kEnglish);
}

uint32_t BootLanguage() {
    static const uint32_t language = ResolveLanguage(Get().language);
    return language;
}

}  // namespace app
