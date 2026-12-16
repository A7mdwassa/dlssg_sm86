#pragma once

#include <cstdint>
#include <optional>
#include <unordered_map>
#include <vector>

namespace dlssg::fg {

struct VariantRow {
    uint32_t row_id = 0;
    uint32_t rva = 0;          // source kernel RVA this row replaces
    uint32_t param_bytes = 0;
    uint32_t block_x = 0;
    const char* name = "";
};

struct VariantSet {
    uint32_t source_rva = 0;
    std::vector<VariantRow> rows;
};

struct RecycleEvent {
    uint64_t handle = 0;
    uint32_t old_rva = 0;
    uint32_t new_rva = 0;
    bool had_variants = false;
    uint32_t feature = 0;
};

struct BindOutcome {
    bool recycled = false;
    bool stale_binding_cleared = false;
    uint32_t old_rva = 0;
    uint32_t new_rva = 0;
    bool had_variants = false;
};

// Handle -> (source RVA, routed flag, variant set) registry. Drivers recycle
// CU function handles from a small pool, so every creation must first erase
// whatever meaning the handle previously carried. Queries also carry the RVA of
// the kernel being launched and reject bindings/rows that belong to another RVA.
class VariantRegistry {
public:
    BindOutcome bind(uint64_t handle, uint32_t rva, const VariantSet* set,
                     bool routed, uint32_t feature = 0) {
        BindOutcome outcome;
        const uint32_t effective_rva = routed ? rva : 0u;
        const bool has_variants = routed && set != nullptr && !set->rows.empty();

        auto existing = entries_.find(handle);
        if (existing != entries_.end()) {
            const Entry& old = existing->second;
            const bool different = old.rva != effective_rva || old.routed != routed ||
                                   old.has_variants != has_variants;
            if (different) {
                outcome.recycled = true;
                outcome.old_rva = old.rva;
                outcome.new_rva = effective_rva;
                outcome.had_variants = old.has_variants;
                ++handles_recycled_;
                if (old.has_variants) {
                    ++stale_bindings_cleared_;
                    outcome.stale_binding_cleared = true;
                }
                if (old.rva != 0) {
                    auto newest = newest_by_rva_.find(old.rva);
                    if (newest != newest_by_rva_.end() && newest->second == handle) {
                        newest_by_rva_.erase(newest);
                    }
                }
                recycle_events_.push_back(
                    RecycleEvent{handle, old.rva, effective_rva, old.has_variants, feature});
            }
        }

        Entry entry;
        entry.rva = effective_rva;
        entry.routed = routed;
        entry.has_variants = has_variants;
        entry.set = has_variants ? set : (routed && set && set->rows.empty() ? set : nullptr);
        entries_[handle] = entry;
        if (effective_rva != 0) newest_by_rva_[effective_rva] = handle;
        return outcome;
    }

    // Forget a single handle's meaning (e.g. on explicit destroy) without
    // counting it as driver recycling.
    void forget(uint64_t handle) {
        auto it = entries_.find(handle);
        if (it == entries_.end()) return;
        if (it->second.rva != 0) {
            auto newest = newest_by_rva_.find(it->second.rva);
            if (newest != newest_by_rva_.end() && newest->second == handle) {
                newest_by_rva_.erase(newest);
            }
        }
        entries_.erase(it);
    }

    void clear() {
        entries_.clear();
        newest_by_rva_.clear();
    }

    uint32_t rvaOf(uint64_t handle) const {
        const auto it = entries_.find(handle);
        if (it == entries_.end() || !it->second.routed) return 0u;
        return it->second.rva;
    }

    bool isRouted(uint64_t handle) const {
        const auto it = entries_.find(handle);
        return it != entries_.end() && it->second.routed && it->second.rva != 0;
    }

    // Latest handle for this source RVA, but only while that handle still
    // represents this exact RVA.
    uint64_t newestFor(uint32_t source_rva) const {
        const auto it = newest_by_rva_.find(source_rva);
        if (it == newest_by_rva_.end()) return 0u;
        const auto e = entries_.find(it->second);
        if (e == entries_.end() || !e->second.routed || e->second.rva != source_rva) {
            return 0u;
        }
        return it->second;
    }

    const VariantSet* setFor(uint64_t handle, uint32_t source_rva) const {
        const auto it = entries_.find(handle);
        if (it == entries_.end()) return nullptr;
        const Entry& e = it->second;
        if (!e.routed || e.rva != source_rva || e.set == nullptr) return nullptr;
        return e.set;
    }

    const VariantRow* select(uint64_t handle, uint32_t source_rva, uint32_t param_bytes) {
        const VariantSet* set = setFor(handle, source_rva);
        if (set == nullptr) {
            const auto it = entries_.find(handle);
            if (it == entries_.end() || it->second.rva != source_rva) {
                ++stale_rows_rejected_;
            }
            return nullptr;
        }
        for (const auto& row : set->rows) {
            if (row.rva == source_rva && row.param_bytes == param_bytes) return &row;
        }
        ++stale_rows_rejected_;
        return nullptr;
    }

    uint64_t handlesRecycled() const noexcept { return handles_recycled_; }
    uint64_t staleBindingsCleared() const noexcept { return stale_bindings_cleared_; }
    uint64_t staleRowsRejected() const noexcept { return stale_rows_rejected_; }
    const std::vector<RecycleEvent>& recycleEvents() const noexcept { return recycle_events_; }

private:
    struct Entry {
        uint32_t rva = 0;
        bool routed = false;
        bool has_variants = false;
        const VariantSet* set = nullptr;
    };
    std::unordered_map<uint64_t, Entry> entries_;
    std::unordered_map<uint32_t, uint64_t> newest_by_rva_;
    uint64_t handles_recycled_ = 0;
    uint64_t stale_bindings_cleared_ = 0;
    uint64_t stale_rows_rejected_ = 0;
    std::vector<RecycleEvent> recycle_events_;
};

} // namespace dlssg::fg
