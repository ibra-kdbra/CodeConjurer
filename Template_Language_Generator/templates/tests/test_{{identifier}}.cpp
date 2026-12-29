{{#cxx}}
{{#library}}
{{#tests}}
{{#has_license}}
// SPDX-License-Identifier: {{license_id}}
{{/has_license}}
#include <{{identifier}}/{{identifier}}.hpp>

#include <iostream>
#include <stdexcept>

#define CHECK(condition) check((condition), #condition, __LINE__)

int main() {
    int failures = 0;
    const auto check = [&failures](bool passed, const char* condition, int line) {
        if (!passed) {
            std::cerr << "test_{{identifier}}.cpp:" << line << ": " << condition << " is false\n";
            ++failures;
        }
    };
    const auto refuses = [](const std::vector<double>& values) {
        try {
            {{identifier}}::mean(values);
        } catch (const std::invalid_argument&) {
            return true;
        }
        return false;
    };

    const std::vector<double> values = {1.0, 2.0, 6.0};
    const std::vector<double> one = {-2.5};
    const std::vector<double> large = {1e308, 1e308, 1e308};

    CHECK({{identifier}}::mean(values) == 3.0);
    CHECK({{identifier}}::mean(one) == -2.5);
    CHECK({{identifier}}::mean(large) == 1e308);
    CHECK(refuses(std::vector<double>()));

    return failures == 0 ? 0 : 1;
}
{{/tests}}
{{/library}}
{{/cxx}}
