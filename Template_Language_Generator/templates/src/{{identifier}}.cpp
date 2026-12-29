{{#cxx}}
{{#library}}
{{#has_license}}
// SPDX-License-Identifier: {{license_id}}
{{/has_license}}
#include "{{identifier}}/{{identifier}}.hpp"

#include <stdexcept>

namespace {{identifier}} {

double mean(const std::vector<double>& values) {
    if (values.empty()) {
        throw std::invalid_argument("there is no mean of zero values");
    }

    // A mean that is corrected with each value does not overflow like a sum.
    double result = 0.0;
    double count = 0.0;
    for (const double value : values) {
        count += 1.0;
        result += (value - result) / count;
    }
    return result;
}

}  // namespace {{identifier}}
{{/library}}
{{/cxx}}
