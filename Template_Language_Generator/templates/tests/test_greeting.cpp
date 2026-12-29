{{#cxx}}
{{#executable}}
{{#tests}}
{{#has_license}}
// SPDX-License-Identifier: {{license_id}}
{{/has_license}}
#include "greeting.hpp"

#include <iostream>
#include <stdexcept>

#define CHECK(condition) check((condition), #condition, __LINE__)

int main() {
    int failures = 0;
    const auto check = [&failures](bool passed, const char* condition, int line) {
        if (!passed) {
            std::cerr << "test_greeting.cpp:" << line << ": " << condition << " is false\n";
            ++failures;
        }
    };
    const auto refuses = [](const std::string& name) {
        try {
            {{identifier}}::greeting(name);
        } catch (const std::invalid_argument&) {
            return true;
        }
        return false;
    };

    CHECK({{identifier}}::greeting("world") == "Hello, world!");
    CHECK({{identifier}}::greeting("a b") == "Hello, a b!");
    CHECK(refuses(""));

    return failures == 0 ? 0 : 1;
}
{{/tests}}
{{/executable}}
{{/cxx}}
