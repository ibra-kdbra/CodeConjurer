{{#cxx}}
{{#executable}}
{{#has_license}}
// SPDX-License-Identifier: {{license_id}}
{{/has_license}}
#include "greeting.hpp"

#include <stdexcept>

namespace {{identifier}} {

std::string greeting(const std::string& name) {
    if (name.empty()) {
        throw std::invalid_argument("the name is empty");
    }
    return "Hello, " + name + "!";
}

}  // namespace {{identifier}}
{{/executable}}
{{/cxx}}
