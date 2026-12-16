#include "test_harness.h"

#include <vector>

#include "backend/fg/fg_identity.h"
#include "backend/fg/variant_registry.h"

using namespace dlssg::fg;

TEST_CASE(variant_registry_recycled_handle_clears_old_variants) {
    VariantRegistry registry;
    VariantSet set_a;
    set_a.source_rva = 0x1000;
    set_a.rows.push_back(VariantRow{1, 0x1000, 64, 128, "variant.a"});
    VariantRow wrong_row{2, 0x3000, 64, 64, "stale.row"};
    VariantSet set_bad;
    set_bad.source_rva = 0x1000;
    set_bad.rows.push_back(wrong_row);
    VariantSet empty_set;
    empty_set.source_rva = 0x2000;

    const uint64_t handle = 0xABC;
    auto outcome = registry.bind(handle, 0x1000, &set_a, true, 7);
    CHECK(!outcome.recycled);
    CHECK_EQ(registry.rvaOf(handle), 0x1000u);
    CHECK(registry.isRouted(handle));
    CHECK_EQ(registry.newestFor(0x1000), handle);
    CHECK(registry.setFor(handle, 0x1000) == &set_a);
    const auto* row = registry.select(handle, 0x1000, 64);
    CHECK(row != nullptr);
    CHECK_EQ(row->row_id, 1u);
    CHECK(registry.select(handle, 0x1000, 128) == nullptr);
    CHECK_EQ(registry.staleRowsRejected(), 1u);

    // Driver returns the same handle for a different (unrouted) kernel.
    outcome = registry.bind(handle, 0x2000, nullptr, false, 8);
    CHECK(outcome.recycled);
    CHECK(outcome.stale_binding_cleared);
    CHECK_EQ(outcome.old_rva, 0x1000u);
    CHECK_EQ(outcome.new_rva, 0u);
    CHECK(outcome.had_variants);
    CHECK_EQ(registry.rvaOf(handle), 0u);
    CHECK(!registry.isRouted(handle));
    CHECK_EQ(registry.newestFor(0x1000), 0u);
    CHECK_EQ(registry.handlesRecycled(), 1u);
    CHECK_EQ(registry.staleBindingsCleared(), 1u);
    CHECK(registry.select(handle, 0x1000, 64) == nullptr);

    // Same handle comes back for the original kernel: no stale variant set.
    outcome = registry.bind(handle, 0x1000, &set_a, true, 9);
    CHECK(outcome.recycled);
    CHECK_EQ(outcome.old_rva, 0u);
    CHECK_EQ(outcome.new_rva, 0x1000u);
    CHECK(registry.select(handle, 0x1000, 64) != nullptr);
    CHECK_EQ(registry.newestFor(0x1000), handle);

    // A routed handle with no variant rows still resets to unrouted later.
    outcome = registry.bind(handle, 0x2000, &empty_set, true, 10);
    CHECK(outcome.recycled);
    CHECK_EQ(outcome.old_rva, 0x1000u);
    CHECK(outcome.stale_binding_cleared); // previous entry was set_a with variants
    CHECK_EQ(registry.rvaOf(handle), 0x2000u);
    CHECK(registry.setFor(handle, 0x2000) == &empty_set);
}

TEST_CASE(variant_registry_row_level_guard_and_newest) {
    VariantRegistry registry;
    VariantSet set_a;
    set_a.source_rva = 0x1000;
    set_a.rows.push_back(VariantRow{1, 0x1000, 64, 128, "variant.a"});
    VariantSet set_bad;
    set_bad.source_rva = 0x1000;
    set_bad.rows.push_back(VariantRow{2, 0x3000, 64, 64, "stale.row"});

    registry.bind(1, 0x1000, &set_a, true);
    registry.bind(2, 0x1000, &set_a, true);
    CHECK_EQ(registry.newestFor(0x1000), 2u);
    registry.forget(2);
    CHECK_EQ(registry.newestFor(0x1000), 0u);

    registry.bind(3, 0x1000, &set_bad, true);
    CHECK(registry.select(3, 0x1000, 64) == nullptr);
    CHECK(registry.staleRowsRejected() >= 1u);

    // Wrong source RVA is rejected even if the handle belongs to a variant set.
    CHECK(registry.select(1, 0x9999, 64) == nullptr);
    CHECK(registry.setFor(1, 0x9999) == nullptr);

    // Binding a fresh handle directly as unrouted stores rva 0.
    VariantSet empty_set;
    registry.bind(4, 0x5555, nullptr, false);
    CHECK_EQ(registry.rvaOf(4), 0u);
    CHECK(!registry.isRouted(4));
}

TEST_CASE(fg_identity_and_counters) {
    CHECK(sameIdentity(KernelIdentity{128, "abc"}, KernelIdentity{128, "abc"}));
    CHECK(!sameIdentity(KernelIdentity{128, "abc"}, KernelIdentity{129, "abc"}));
    CHECK(!sameIdentity(KernelIdentity{128, "abc"}, KernelIdentity{128, "abd"}));
    CHECK(matchesIdentity("abc", 128, "abc", 128));
    CHECK(!matchesIdentity("abc", 127, "abc", 128));
}
