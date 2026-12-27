#ifndef JSONCONVERTER_SRC_LIMITS_HPP
#define JSONCONVERTER_SRC_LIMITS_HPP

#include <cstddef>

namespace jsonconverter {

/// Throws input_too_large if there are more bytes than allowed.
void check_size(std::size_t bytes, std::size_t max_bytes);

}  // namespace jsonconverter

#endif
