#include "backend/diag/crash_record.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <sstream>

namespace dlssg::diag {

std::string_view exceptionName(uint32_t code) noexcept {
    switch (code) {
        case 0xc0000005u: return "access_violation";
        case 0xc00000fdu: return "stack_overflow";
        case 0xc000001du: return "illegal_instruction";
        case 0xc0000096u: return "privileged_instruction";
        case 0xc0000094u: return "integer_divide_by_zero";
        case 0xc0000006u: return "in_page_error";
        case 0x80000003u: return "breakpoint";
        case 0x80000002u: return "datatype_misalignment";
        case 0xc0000374u: return "heap_corruption";
        case 0xc0000409u: return "stack_buffer_overrun";
        case 0xe06d7363u: return "cpp_exception";
        case 0xE0D55001u: return "dlssg_kernel_fatal";
        default: return "unknown";
    }
}

namespace {
std::string lowerNormalize(std::string_view path) {
    std::string out(path);
    for (char& c : out) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        if (c == '/') c = '\\';
    }
    return out;
}

std::string_view leafOf(std::string_view path) noexcept {
    const auto slash = path.find_last_of("\\/");
    return slash == std::string_view::npos ? path : path.substr(slash + 1);
}

std::string jsonEscape(std::string_view input) {
    std::string out;
    out.reserve(input.size() + 8);
    for (char c : input) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (static_cast<unsigned char>(c) < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned char>(c));
                    out += buf;
                } else {
                    out += c;
                }
        }
    }
    return out;
}
} // namespace

ModuleRole classifyModule(std::string_view module_path) noexcept {
    if (module_path.empty()) return ModuleRole::Unknown;
    const std::string path = lowerNormalize(module_path);
    const std::string_view leaf = leafOf(path);
    if (leaf == "sm86_backend.dll" || path.find("dlssg_sm86\\backend\\") != std::string::npos) {
        return ModuleRole::Backend;
    }
    if (leaf == "nvngx.dll" || leaf == "_nvngx.dll" ||
        (leaf.rfind("nvngx_", 0) == 0)) {
        return ModuleRole::Runtime;
    }
    if (leaf == "version.dll" || leaf == "winmm.dll" || leaf == "dbghelp.dll" ||
        leaf == "dinput8.dll" || leaf == "dxgi.dll" || leaf == "d3d12.dll") {
        return ModuleRole::Proxy;
    }
    return ModuleRole::Other;
}

bool isOurModule(ModuleRole role) noexcept {
    return role == ModuleRole::Backend || role == ModuleRole::Proxy;
}

std::string_view moduleRoleName(ModuleRole role) noexcept {
    switch (role) {
        case ModuleRole::Unknown: return "unknown";
        case ModuleRole::Backend: return "backend";
        case ModuleRole::Proxy: return "proxy";
        case ModuleRole::Runtime: return "runtime";
        case ModuleRole::Other: return "other";
    }
    return "unknown";
}

std::string crashRecordJson(const CrashRecord& record) {
    std::ostringstream out;
    out << "{\"event\":\"fg_gate_crash\",\"code\":\"0x" << std::hex << record.code
        << "\",\"name\":\"" << exceptionName(record.code)
        << "\",\"address\":\"0x" << std::hex << record.address
        << "\",\"module\":\"" << jsonEscape(record.module)
        << "\",\"offset\":\"0x" << std::hex << record.module_offset
        << "\",\"role\":\"" << moduleRoleName(record.role)
        << "\",\"ours\":" << (record.ours ? "true" : "false")
        << ",\"thread\":" << std::dec << record.thread;
    if (!record.access.empty()) {
        out << ",\"access\":\"" << jsonEscape(record.access)
            << "\",\"target\":\"0x" << std::hex << record.target << "\"";
    }
    out << ",\"chained\":" << (record.chained ? "true" : "false")
        << ",\"rearmed\":" << (record.rearmed ? "true" : "false") << '}';
    return out.str();
}

HudFormattingResult formatHud(const HudSnapshot& snapshot) {
    HudFormattingResult out;
    out.row0 = buildRow0(snapshot);
    out.row1 = row1Text(snapshot);
    return out;
}

} // namespace dlssg::diag
