#include "test_harness.h"

#include <vector>

#include "backend/diag/capture_options.h"

TEST_CASE(capture_key_name_parsing) {
    using dlssg::capture::parseKeyName;
    CHECK_EQ(parseKeyName(""), 0u);
    CHECK_EQ(parseKeyName("0"), 0u);
    CHECK_EQ(parseKeyName("F9"), 0x78u);
    CHECK_EQ(parseKeyName("f1"), 0x70u);
    CHECK_EQ(parseKeyName("F24"), 0x87u);
    CHECK(!parseKeyName("F25").has_value());
    CHECK(!parseKeyName("F0").has_value());
    CHECK_EQ(parseKeyName("Insert"), 0x2Du);
    CHECK_EQ(parseKeyName("delete"), 0x2Eu);
    CHECK_EQ(parseKeyName("Home"), 0x24u);
    CHECK_EQ(parseKeyName("End"), 0x23u);
    CHECK_EQ(parseKeyName("PageUp"), 0x21u);
    CHECK_EQ(parseKeyName("PageDown"), 0x22u);
    CHECK_EQ(parseKeyName("Pause"), 0x13u);
    CHECK_EQ(parseKeyName("ScrollLock"), 0x91u);
    CHECK_EQ(parseKeyName("A"), 0x41u);
    CHECK_EQ(parseKeyName("z"), 0x5Au);
    CHECK_EQ(parseKeyName("5"), 0x35u);
    CHECK_EQ(parseKeyName("120"), 0x78u);
    CHECK_EQ(parseKeyName("0x78"), 0x78u);
    CHECK_EQ(parseKeyName("0x2D"), 0x2Du);
    CHECK(!parseKeyName("F9 / INSERT").has_value());
    CHECK(!parseKeyName("NotAKey").has_value());
    CHECK(!parseKeyName("999").has_value());
}

TEST_CASE(capture_demotes_numeric_pointer_alias) {
    using namespace dlssg::capture;
    std::vector<ParamObservation> obs = {
        {.name = "DLSSG.CameraPosY", .pointer_answer = true, .numeric_answer = true,
         .object_verified = false, .value_class = CapturedClass::Buffer, .reproducible = true},
        {.name = "DLSSG.Backbuffer", .pointer_answer = true, .numeric_answer = false,
         .object_verified = true, .value_class = CapturedClass::Object, .reproducible = true},
        {.name = "DLSSG.Matrix", .pointer_answer = true, .numeric_answer = true,
         .object_verified = true, .value_class = CapturedClass::Object, .reproducible = true},
        {.name = "DLSSG.Jitter", .pointer_answer = false, .numeric_answer = true,
         .object_verified = false, .value_class = CapturedClass::Numeric, .reproducible = true},
    };
    demoteNumericPointerAliases(obs);
    CHECK_EQ(obs[0].value_class, CapturedClass::Opaque);
    CHECK(!obs[0].reproducible);
    CHECK_EQ(obs[1].value_class, CapturedClass::Object);
    CHECK(obs[1].reproducible);
    CHECK_EQ(obs[2].value_class, CapturedClass::Object);
    CHECK(obs[2].reproducible);
    CHECK_EQ(obs[3].value_class, CapturedClass::Numeric);
    CHECK(obs[3].reproducible);
}

TEST_CASE(capture_constants_match_documented_contracts) {
    using namespace dlssg::capture;
    CHECK_EQ(kCaptureRingSlots, 4u);
    CHECK_EQ(kCaptureWaitLimitMs, 2000u);
    CHECK_EQ(kStartTimeoutMs, 180000u);
}
