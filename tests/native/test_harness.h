#pragma once

#include <cstdint>
#include <exception>
#include <optional>
#include <ostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace dlssg_test {

struct TestCase {
    std::string_view name;
    void (*run)();
};

inline std::vector<TestCase>& registry() {
    static std::vector<TestCase> tests;
    return tests;
}

struct Registrar {
    Registrar(std::string_view name, void (*run)()) {
        registry().push_back(TestCase{name, run});
    }
};

class Failure : public std::runtime_error {
public:
    explicit Failure(const std::string& message) : std::runtime_error(message) {}
};

template <typename T>
void format_value(std::ostream& out, const T& value) {
    if constexpr (requires { out << value; }) {
        out << value;
    } else if constexpr (std::is_enum_v<T>) {
        out << "enum(" << static_cast<long long>(value) << ')';
    } else if constexpr (requires { value.has_value(); *value; }) {
        if (!value.has_value()) {
            out << "nullopt";
        } else {
            out << "optional(";
            format_value(out, *value);
            out << ')';
        }
    } else if constexpr (std::is_pointer_v<T>) {
        out << static_cast<const void*>(value);
    } else {
        out << "<unprintable>";
    }
}

template <typename A, typename B>
std::string format_eq(const A& a, const B& b, const char* expr_a, const char* expr_b,
                      const char* file, int line) {
    std::ostringstream out;
    out << file << ':' << line << ": CHECK_EQ(" << expr_a << ", " << expr_b << ") failed: [";
    format_value(out, a);
    out << "] != [";
    format_value(out, b);
    out << ']';
    return out.str();
}

} // namespace dlssg_test

#define TEST_CASE(name)                                                              \
    static void name();                                                              \
    static ::dlssg_test::Registrar dlssg_test_registrar_##name(#name, name);         \
    static void name()

#define CHECK(condition)                                                             \
    do {                                                                             \
        if (!(condition)) {                                                          \
            std::ostringstream dlssg_test_out;                                       \
            dlssg_test_out << __FILE__ << ':' << __LINE__ << ": CHECK(" << #condition \
                           << ") failed";                                            \
            throw ::dlssg_test::Failure(dlssg_test_out.str());                       \
        }                                                                            \
    } while (false)

#define CHECK_EQ(actual, expected)                                                   \
    do {                                                                             \
        const auto& dlssg_test_a = (actual);                                         \
        const auto& dlssg_test_b = (expected);                                       \
        if (!(dlssg_test_a == dlssg_test_b)) {                                       \
            throw ::dlssg_test::Failure(::dlssg_test::format_eq(                       \
                dlssg_test_a, dlssg_test_b, #actual, #expected, __FILE__, __LINE__));  \
        }                                                                            \
    } while (false)

#define CHECK_THROWS(expression, exception_type)                                     \
    do {                                                                             \
        bool dlssg_test_threw = false;                                               \
        try {                                                                        \
            (void)(expression);                                                      \
        } catch (const exception_type&) {                                             \
            dlssg_test_threw = true;                                                 \
        }                                                                            \
        CHECK(dlssg_test_threw);                                                     \
    } while (false)
