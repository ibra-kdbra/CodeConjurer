{{#cxx}}
{{#library}}
{{#has_license}}
// SPDX-License-Identifier: {{license_id}}
{{/has_license}}
// Prints the mean of the numbers on the command line.
#include <{{identifier}}/{{identifier}}.hpp>

#include <cstdlib>
#include <exception>
#include <iostream>
#include <vector>

int main(int argc, char* argv[]) {
    if (argc < 2) {
        std::cerr << "usage: example NUMBER...\n";
        return 2;
    }

    try {
        std::vector<double> values;
        for (int i = 1; i < argc; ++i) {
            char* end = nullptr;
            const double value = std::strtod(argv[i], &end);
            if (end == argv[i] || *end != '\0') {
                std::cerr << "example: not a number: " << argv[i] << '\n';
                return 2;
            }
            values.push_back(value);
        }
        std::cout << {{identifier}}::mean(values) << '\n';
    } catch (const std::exception& error) {
        std::cerr << "example: " << error.what() << '\n';
        return 1;
    }

    if (!std::cout.flush()) {
        std::cerr << "example: the output cannot be written\n";
        return 1;
    }
    return 0;
}
{{/library}}
{{/cxx}}
