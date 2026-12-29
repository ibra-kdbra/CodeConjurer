{{#cxx}}
{{#library}}
{{#has_license}}
// SPDX-License-Identifier: {{license_id}}
{{/has_license}}
/* {{title|c_comment}}{{#description}}: {{description|c_comment}}{{/description}} */
#ifndef {{macro_prefix}}HPP
#define {{macro_prefix}}HPP

#include <vector>

// Marks what a shared library shows to its users; everything else stays hidden.
#if defined(__GNUC__)
#define {{macro_prefix}}API __attribute__((visibility("default")))
#else
#define {{macro_prefix}}API
#endif

namespace {{identifier}} {

// Returns the arithmetic mean. Throws std::invalid_argument if there are no values.
{{macro_prefix}}API double mean(const std::vector<double>& values);

}  // namespace {{identifier}}

#endif
{{/library}}
{{/cxx}}
