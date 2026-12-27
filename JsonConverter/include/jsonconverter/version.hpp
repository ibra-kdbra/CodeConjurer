#ifndef JSONCONVERTER_VERSION_HPP
#define JSONCONVERTER_VERSION_HPP

#include <jsonconverter/export.hpp>

#include <string_view>

namespace jsonconverter {

/// The version of the library that is running, for example "2.0.0".
JSONCONVERTER_API std::string_view version() noexcept;

}  // namespace jsonconverter

#endif
