#include "test_harness.h"

#include <exception>
#include <iostream>
#include <string_view>

int main(int argc, char** argv) {
    std::string_view filter;
    for (int i = 1; i + 1 < argc; ++i) {
        if (std::string_view(argv[i]) == "--filter") {
            filter = argv[i + 1];
        }
    }

    int passed = 0;
    int failed = 0;
    for (const auto& test : dlssg_test::registry()) {
        if (!filter.empty() && test.name.find(filter) == std::string_view::npos) {
            continue;
        }
        try {
            test.run();
            ++passed;
        } catch (const std::exception& e) {
            ++failed;
            std::cerr << "FAIL " << test.name << ": " << e.what() << '\n';
        } catch (...) {
            ++failed;
            std::cerr << "FAIL " << test.name << ": unknown exception\n";
        }
    }

    std::cout << passed << " passed, " << failed << " failed\n";
    return failed == 0 ? 0 : 1;
}
