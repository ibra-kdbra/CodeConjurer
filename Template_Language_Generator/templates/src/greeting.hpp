{{#cxx}}
{{#executable}}
{{#has_license}}
// SPDX-License-Identifier: {{license_id}}
{{/has_license}}
#ifndef {{macro_prefix}}GREETING_HPP
#define {{macro_prefix}}GREETING_HPP

#include <string>

namespace {{identifier}} {

// Returns "Hello, NAME!". Throws std::invalid_argument if the name is empty.
std::string greeting(const std::string& name);

}  // namespace {{identifier}}

#endif
{{/executable}}
{{/cxx}}
