{{#cxx}}
{{#executable}}
{{#has_license}}
// SPDX-License-Identifier: {{license_id}}
{{/has_license}}
/* {{title|c_comment}}{{#description}}: {{description|c_comment}}{{/description}} */
#include "greeting.hpp"

#include <exception>
#include <iostream>
#include <string>

int main(int argc, char* argv[]) {
    if (argc > 2) {
        std::cerr << "usage: {{file_name}} [NAME | --version]\n";
        return 2;
    }

    try {
        const std::string name = argc > 1 ? argv[1] : "world";
        if (name == "--version") {
            std::cout << "{{title|c_string}} " << {{macro_prefix}}VERSION << '\n';
        } else {
            std::cout << {{identifier}}::greeting(name) << '\n';
        }
    } catch (const std::exception& error) {
        std::cerr << "{{file_name}}: " << error.what() << '\n';
        return 1;
    }

    // A full disk or a closed pipe is noticed here at the latest.
    if (!std::cout.flush()) {
        std::cerr << "{{file_name}}: the output cannot be written\n";
        return 1;
    }
    return 0;
}
{{/executable}}
{{/cxx}}
