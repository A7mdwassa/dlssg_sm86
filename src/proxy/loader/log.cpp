#include "proxy/loader/log.h"

#include <chrono>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <mutex>
#ifdef _WIN32
#include <windows.h>
#endif

namespace dlssg::proxy::log {

namespace {

struct State {
    std::mutex mutex;
    Config config;
    std::string log_path;
#ifdef _WIN32
    HANDLE file_handle = INVALID_HANDLE_VALUE;
#else
    std::ofstream file;
#endif
    bool initialized = false;
    bool file_open = false;
    bool session_written = false;
};

#ifdef _WIN32
bool utf8ToWidePath(std::string_view utf8, std::wstring& wide) {
    if (utf8.empty()) return false;
    const int needed = MultiByteToWideChar(
        CP_UTF8, MB_ERR_INVALID_CHARS, utf8.data(), static_cast<int>(utf8.size()),
        nullptr, 0);
    if (needed <= 0) return false;
    wide.assign(static_cast<std::size_t>(needed), L'\0');
    return MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8.data(),
                               static_cast<int>(utf8.size()), wide.data(),
                               needed) == needed;
}

void ensureDirectoryTree(const std::wstring& directory) {
    if (directory.empty()) return;
    for (std::size_t i = 0; i < directory.size(); ++i) {
        const wchar_t c = directory[i];
        if (c != L'\\' && c != L'/') continue;
        if (i == 0 || (i == 2 && directory.size() >= 2 && directory[1] == L':')) {
            continue;
        }
        const std::wstring part = directory.substr(0, i);
        if (!part.empty()) CreateDirectoryW(part.c_str(), nullptr);
    }
    CreateDirectoryW(directory.c_str(), nullptr);
}
#endif

State& state() {
    static State instance;
    return instance;
}

std::string joinPath(std::string_view directory, std::string_view leaf) {
    std::string out(directory);
#ifdef _WIN32
    constexpr char separator = '\\';
    for (char& c : out) {
        if (c == '/') c = separator;
    }
#else
    constexpr char separator = '/';
    for (char& c : out) {
        if (c == '\\') c = separator;
    }
#endif
    if (!out.empty() && out.back() != separator && out.back() != '/') {
        out.push_back(separator);
    }
    out += leaf;
    return out;
}

std::string sessionFields(const Config& config) {
    std::string fields;
    fields += jsonStringField("exe", config.exe);
    fields += ',';
    fields += jsonNumberField("pid", config.pid);
    fields += ',';
    fields += jsonStringField("proxy", config.proxy_path);
    fields += ',';
    fields += jsonStringField("proxy_sha256", config.proxy_sha256);
    fields += ',';
    fields += jsonStringField("version", config.version);
    fields += ',';
    // Dedicated identity of the open-source reconstruction; stable binary marker for OptiScaler/version detection.
    fields += jsonStringField("implementation", "dlssg_sm86-open-source");
    return fields;
}

void writeLineLocked(State& s, std::string_view line) {
    if (!s.file_open) return;
#ifdef _WIN32
    if (s.file_handle == INVALID_HANDLE_VALUE) return;
    std::string bytes(line);
    bytes.push_back('\n');
    std::size_t offset = 0;
    while (offset < bytes.size()) {
        DWORD written = 0;
        const DWORD chunk = static_cast<DWORD>(
            (bytes.size() - offset) > 0x7fffffff
                ? 0x7fffffff
                : (bytes.size() - offset));
        if (!WriteFile(s.file_handle, bytes.data() + offset, chunk, &written, nullptr) ||
            written == 0) {
            break;
        }
        offset += written;
    }
#else
    s.file << line << '\n';
    s.file.flush();
#endif
}

} // namespace

std::string jsonEscape(std::string_view input) {
    static constexpr char kHex[] = "0123456789abcdef";
    std::string out;
    out.reserve(input.size() + 8);
    for (const unsigned char c : input) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    out += "\\u00";
                    out += kHex[(c >> 4) & 0x0f];
                    out += kHex[c & 0x0f];
                } else {
                    out.push_back(static_cast<char>(c));
                }
                break;
        }
    }
    return out;
}

std::string jsonStringField(std::string_view name, std::string_view value) {
    return "\"" + std::string(name) + "\":\"" + jsonEscape(value) + "\"";
}

std::string resolveLogDirectory(std::string_view proxy_dir,
                                std::string_view configured) {
#ifdef _WIN32
    std::string path(configured.empty() ? "dlssg_sm86\\logs"
                                        : std::string(configured));
    for (char& c : path) {
        if (c == '/') c = '\\';
    }
    const bool absolute =
        (!path.empty() && (path.front() == '\\' || path.front() == '/')) ||
        (path.size() >= 2 &&
         ((path[0] >= 'A' && path[0] <= 'Z') ||
          (path[0] >= 'a' && path[0] <= 'z')) &&
         path[1] == ':');
    if (absolute) return path;
    std::string base(proxy_dir);
    for (char& c : base) {
        if (c == '/') c = '\\';
    }
    while (base.size() > 1 && base.back() == '\\') base.pop_back();
    while (!path.empty() && path.front() == '\\') path.erase(path.begin());
    return base.empty() ? path : base + "\\" + path;
#else
    std::string path(configured.empty() ? "dlssg_sm86/logs"
                                        : std::string(configured));
    for (char& c : path) {
        if (c == '\\') c = '/';
    }
    if (!path.empty() && path.front() == '/') return path;
    std::string base(proxy_dir);
    for (char& c : base) {
        if (c == '\\') c = '/';
    }
    while (base.size() > 1 && base.back() == '/') base.pop_back();
    return base.empty() ? path : base + "/" + path;
#endif
}

std::string formatLine(std::string_view local_time, uint32_t pid,
                       std::string_view exe, Level level,
                       std::string_view event, std::string_view fields) {
    std::string line;
    line += local_time;
    line += "  pid ";
    line += std::to_string(pid);
    line += "  ";
    line += exe;
    line += "  ";
    line += levelLetter(level);
    line += "  {\"event\":\"";
    line += jsonEscape(event);
    line += '"';
    if (!fields.empty()) {
        line += ',';
        line += fields;
    }
    line += '}';
    return line;
}

std::string currentLocalTimestamp() {
    using namespace std::chrono;
    const auto now = system_clock::now();
    const std::time_t seconds = system_clock::to_time_t(now);
    const auto millis =
        duration_cast<milliseconds>(now.time_since_epoch()).count() % 1000;
    std::tm tm_value{};
#if defined(_MSC_VER)
    localtime_s(&tm_value, &seconds);
#else
    localtime_r(&seconds, &tm_value);
#endif
    char buffer[32];
    std::strftime(buffer, sizeof(buffer), "%Y-%m-%d %H:%M:%S", &tm_value);
    char out[48];
    std::snprintf(out, sizeof(out), "%s.%03d", buffer,
                  static_cast<int>(millis < 0 ? millis + 1000 : millis));
    return out;
}

bool init(const Config& config) {
    State& s = state();
    std::lock_guard<std::mutex> lock(s.mutex);
#ifdef _WIN32
    // Loader-lock-safe path: no CRT std::filesystem/std::ofstream and no
    // throwing narrow->wide locale conversion. The path is UTF-8 by contract.
    if (s.file_handle != INVALID_HANDLE_VALUE) {
        CloseHandle(s.file_handle);
        s.file_handle = INVALID_HANDLE_VALUE;
    }
#else
    if (s.file.is_open()) s.file.close();
#endif
    s.config = config;
    s.log_path = joinPath(resolveLogDirectory(config.proxy_dir, config.directory),
                          "dlssg_sm86.log");
    s.session_written = false;
    s.file_open = false;
    s.initialized = true;
    if (!config.file || config.level == Level::Off) return true;
#ifdef _WIN32
    std::wstring wide_path;
    if (!utf8ToWidePath(s.log_path, wide_path)) return false;
    const std::size_t slash = wide_path.find_last_of(L"\\/");
    if (slash != std::wstring::npos) {
        ensureDirectoryTree(wide_path.substr(0, slash));
    }
    s.file_handle = CreateFileW(
        wide_path.c_str(), FILE_APPEND_DATA,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
        OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    s.file_open = s.file_handle != INVALID_HANDLE_VALUE;
    return s.file_open;
#else
    std::error_code ec;
    const auto directory = std::filesystem::path(s.log_path).parent_path();
    if (!directory.empty()) std::filesystem::create_directories(directory, ec);
    s.file.open(s.log_path.c_str(), std::ios::binary | std::ios::app);
    s.file_open = s.file.is_open();
    return s.file_open;
#endif
}

void shutdown() {
    State& s = state();
    std::lock_guard<std::mutex> lock(s.mutex);
#ifdef _WIN32
    if (s.file_handle != INVALID_HANDLE_VALUE) {
        CloseHandle(s.file_handle);
        s.file_handle = INVALID_HANDLE_VALUE;
    }
#else
    if (s.file.is_open()) s.file.close();
#endif
    s.file_open = false;
    s.initialized = false;
    s.session_written = false;
}

bool initialized() noexcept {
    State& s = state();
    std::lock_guard<std::mutex> lock(s.mutex);
    return s.initialized;
}

std::string logFilePath() {
    State& s = state();
    std::lock_guard<std::mutex> lock(s.mutex);
    return s.log_path;
}

void write(Level level, std::string_view event, std::string_view fields) {
    State& s = state();
    std::lock_guard<std::mutex> lock(s.mutex);
    if (!s.initialized || level == Level::Off) return;
    if (static_cast<int>(level) > static_cast<int>(s.config.level)) return;
    if (!s.config.file) return;
    if (!s.file_open) return;

    if (!s.session_written) {
        const std::string session = formatLine(
            currentLocalTimestamp(), s.config.pid, s.config.exe, Level::Info,
            "log_session", sessionFields(s.config));
        writeLineLocked(s, session);
        s.session_written = true;
    }
    const std::string line =
        formatLine(currentLocalTimestamp(), s.config.pid, s.config.exe, level,
                   event, fields);
    writeLineLocked(s, line);
}

} // namespace dlssg::proxy::log
