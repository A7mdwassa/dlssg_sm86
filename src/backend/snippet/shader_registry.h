#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace dlssg::snippet {

struct ShaderDescriptor {
    std::string name;        // kernel create name
    std::string entry_name;  // exported CU function name
    uint32_t param_bytes = 0;
    bool replaced = true;
    bool native = false;
    std::string fatbin_resource; // PTX container key
    std::string cubin_resource;  // cubin container key
    std::string sha256;          // dedicated kernel digest (optional for native)
};

class ShaderRegistry {
public:
    bool add(ShaderDescriptor desc) {
        for (const auto& existing : entries_) {
            if (existing.name == desc.name) return false;
        }
        entries_.push_back(std::move(desc));
        return true;
    }

    const ShaderDescriptor* findByName(std::string_view name) const noexcept {
        for (const auto& e : entries_) {
            if (e.name == name) return &e;
        }
        return nullptr;
    }

    const ShaderDescriptor* findByEntry(std::string_view entry) const noexcept {
        for (const auto& e : entries_) {
            if (e.entry_name == entry) return &e;
        }
        return nullptr;
    }

    std::vector<const ShaderDescriptor*> replacedShaders() const {
        std::vector<const ShaderDescriptor*> out;
        for (const auto& e : entries_) {
            if (e.replaced && !e.native) out.push_back(&e);
        }
        return out;
    }

    std::size_t size() const noexcept { return entries_.size(); }
    const std::vector<ShaderDescriptor>& entries() const noexcept { return entries_; }
    void clear() { entries_.clear(); }

private:
    std::vector<ShaderDescriptor> entries_;
};

} // namespace dlssg::snippet
