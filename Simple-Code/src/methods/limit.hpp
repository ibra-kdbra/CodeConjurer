// LimitError: a method cannot solve this input within the memory it may use.
#pragma once

#include <stdexcept>

namespace algo {

struct LimitError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

} // namespace algo
