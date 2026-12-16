#include "test_harness.h"

#include <stdexcept>

TEST_CASE(harness_reports_assertion_failure) {
    bool caught = false;
    try {
        CHECK_EQ(1, 2);
    } catch (const dlssg_test::Failure&) {
        caught = true;
    }
    CHECK(caught);
}

TEST_CASE(harness_compare_equal_values) {
    CHECK_EQ(2 + 2, 4);
    CHECK(true);
}
