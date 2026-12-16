#pragma once

#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>

#include "backend/ngx/ngx_abi.h"

namespace dlssg::ngx {

// Typed value with the numeric cross-conversion behavior observed on the
// driver parameter store: an integer written through the +0x20 setter reads
// back as int (+0x58), uint (+0x60), double (+0x68), float (+0x70), and its
// low 64 bits through the pointer/bytes getter (+0x78). Float values read
// through integer/bytes getters truncate toward zero.
class ParamValue {
public:
    enum class Kind : uint8_t { Int, UInt, Float, Double, Bytes };

    constexpr ParamValue() noexcept : kind_(Kind::Int), bits_(0) {}

    static constexpr ParamValue fromInt(int32_t v) noexcept {
        ParamValue p; p.kind_ = Kind::Int; p.bits_ = static_cast<uint32_t>(v); return p;
    }
    static constexpr ParamValue fromUInt(uint32_t v) noexcept {
        ParamValue p; p.kind_ = Kind::UInt; p.bits_ = v; return p;
    }
    static constexpr ParamValue fromFloat(float v) noexcept {
        ParamValue p; p.kind_ = Kind::Float; p.bits_ = std::bit_cast<uint32_t>(v); return p;
    }
    static constexpr ParamValue fromDouble(double v) noexcept {
        ParamValue p; p.kind_ = Kind::Double; p.bits_ = std::bit_cast<uint64_t>(v); return p;
    }
    static constexpr ParamValue fromBytes(uint64_t v) noexcept {
        ParamValue p; p.kind_ = Kind::Bytes; p.bits_ = v; return p;
    }

    constexpr Kind kind() const noexcept { return kind_; }

    constexpr int32_t asInt() const noexcept {
        switch (kind_) {
            case Kind::Int: return static_cast<int32_t>(static_cast<uint32_t>(bits_));
            case Kind::UInt: return static_cast<int32_t>(static_cast<uint32_t>(bits_));
            case Kind::Float: return static_cast<int32_t>(std::bit_cast<float>(static_cast<uint32_t>(bits_)));
            case Kind::Double: return static_cast<int32_t>(std::bit_cast<double>(bits_));
            case Kind::Bytes: return static_cast<int32_t>(static_cast<uint32_t>(bits_));
        }
        return 0;
    }

    constexpr uint32_t asUInt() const noexcept {
        switch (kind_) {
            case Kind::Int:
            case Kind::UInt: return static_cast<uint32_t>(bits_);
            case Kind::Float: return static_cast<uint32_t>(std::bit_cast<float>(static_cast<uint32_t>(bits_)));
            case Kind::Double: return static_cast<uint32_t>(std::bit_cast<double>(bits_));
            case Kind::Bytes: return static_cast<uint32_t>(bits_);
        }
        return 0;
    }

    constexpr float asFloat() const noexcept {
        switch (kind_) {
            case Kind::Int: return static_cast<float>(static_cast<int32_t>(static_cast<uint32_t>(bits_)));
            case Kind::UInt: return static_cast<float>(static_cast<uint32_t>(bits_));
            case Kind::Float: return std::bit_cast<float>(static_cast<uint32_t>(bits_));
            case Kind::Double: return static_cast<float>(std::bit_cast<double>(bits_));
            case Kind::Bytes: return static_cast<float>(static_cast<uint32_t>(bits_));
        }
        return 0.0f;
    }

    constexpr double asDouble() const noexcept {
        switch (kind_) {
            case Kind::Int: return static_cast<double>(static_cast<int32_t>(static_cast<uint32_t>(bits_)));
            case Kind::UInt: return static_cast<double>(static_cast<uint32_t>(bits_));
            case Kind::Float: return static_cast<double>(std::bit_cast<float>(static_cast<uint32_t>(bits_)));
            case Kind::Double: return std::bit_cast<double>(bits_);
            case Kind::Bytes: return static_cast<double>(static_cast<uint32_t>(bits_));
        }
        return 0.0;
    }

    constexpr uint64_t asBytes() const noexcept {
        switch (kind_) {
            case Kind::Int: return static_cast<uint32_t>(bits_);
            case Kind::UInt: return static_cast<uint32_t>(bits_);
            case Kind::Float: return static_cast<uint32_t>(std::bit_cast<float>(static_cast<uint32_t>(bits_)));
            case Kind::Double: return static_cast<uint32_t>(std::bit_cast<double>(bits_));
            case Kind::Bytes: return bits_;
        }
        return 0;
    }

    constexpr bool operator==(const ParamValue& other) const noexcept {
        return kind_ == other.kind_ && bits_ == other.bits_;
    }

private:
    Kind kind_ = Kind::Int;
    uint64_t bits_ = 0;
};

class ParamStore {
public:
    void set(std::string_view name, ParamValue value) {
        values_[std::string(name)] = value;
    }
    void setInt(std::string_view name, int32_t v) { set(name, ParamValue::fromInt(v)); }
    void setUInt(std::string_view name, uint32_t v) { set(name, ParamValue::fromUInt(v)); }
    void setFloat(std::string_view name, float v) { set(name, ParamValue::fromFloat(v)); }
    void setDouble(std::string_view name, double v) { set(name, ParamValue::fromDouble(v)); }
    void setBytes(std::string_view name, uint64_t v) { set(name, ParamValue::fromBytes(v)); }

    std::optional<ParamValue> get(std::string_view name) const {
        const auto it = values_.find(std::string(name));
        if (it == values_.end()) return std::nullopt;
        return it->second;
    }
    bool has(std::string_view name) const {
        return values_.find(std::string(name)) != values_.end();
    }
    void erase(std::string_view name) { values_.erase(std::string(name)); }
    void clear() { values_.clear(); }

    int32_t readInt(std::string_view name, int32_t fallback = 0) const {
        const auto v = get(name);
        return v ? v->asInt() : fallback;
    }
    uint32_t readUInt(std::string_view name, uint32_t fallback = 0) const {
        const auto v = get(name);
        return v ? v->asUInt() : fallback;
    }
    float readFloat(std::string_view name, float fallback = 0.0f) const {
        const auto v = get(name);
        return v ? v->asFloat() : fallback;
    }
    double readDouble(std::string_view name, double fallback = 0.0) const {
        const auto v = get(name);
        return v ? v->asDouble() : fallback;
    }
    uint64_t readBytes(std::string_view name, uint64_t fallback = 0) const {
        const auto v = get(name);
        return v ? v->asBytes() : fallback;
    }

private:
    std::unordered_map<std::string, ParamValue> values_;
};

// Shared getter implementations: +0x40 and +0x48 are the same function on the
// live vtable, so the capture hooks only the lowest slot and records the group.
inline constexpr std::array<uint32_t, 8> kGetterSlots = {
    param_slot::kGetterPtr8, param_slot::kGetter8, param_slot::kGetter50,
    param_slot::kGetterInt, param_slot::kGetterUInt, param_slot::kGetterDouble,
    param_slot::kGetterFloat, param_slot::kGetterBytes,
};

inline constexpr uint32_t getterGroupOwner(uint32_t slot) noexcept {
    return slot == param_slot::kGetter8 ? param_slot::kGetterPtr8 : slot;
}

inline constexpr std::array<uint32_t, 2> getterGroupMembers(uint32_t owner) noexcept {
    if (owner == param_slot::kGetterPtr8) {
        return {param_slot::kGetterPtr8, param_slot::kGetter8};
    }
    return {owner, 0};
}

inline constexpr uint32_t kDistinctGetterImplementations = 7;

inline ParamValue convertForSlot(const ParamValue& value, uint32_t slot) {
    switch (slot) {
        case param_slot::kGetterPtr8:
        case param_slot::kGetter8:
        case param_slot::kGetter50:
        case param_slot::kGetterBytes:
            return ParamValue::fromBytes(value.asBytes());
        case param_slot::kGetterInt:
            return ParamValue::fromInt(value.asInt());
        case param_slot::kGetterUInt:
            return ParamValue::fromUInt(value.asUInt());
        case param_slot::kGetterDouble:
            return ParamValue::fromDouble(value.asDouble());
        case param_slot::kGetterFloat:
            return ParamValue::fromFloat(value.asFloat());
        default:
            return value;
    }
}

inline std::optional<ParamValue> readBySlot(const ParamStore& store, std::string_view name,
                                            uint32_t getter_slot) {
    const auto value = store.get(name);
    if (!value) return std::nullopt;
    return convertForSlot(*value, getter_slot);
}

} // namespace dlssg::ngx
