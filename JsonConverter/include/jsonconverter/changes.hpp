#ifndef JSONCONVERTER_CHANGES_HPP
#define JSONCONVERTER_CHANGES_HPP

#include <jsonconverter/export.hpp>
#include <jsonconverter/value.hpp>

#include <optional>
#include <string>

namespace jsonconverter {

/// Nothing if the values are equal (as with ==), otherwise the path to the first difference in the
/// order of `left`; members that only `right` has come last.
JSONCONVERTER_API std::optional<std::string> first_difference(const Value& left, const Value& right);

/// JSON Merge Patch (RFC 7396): members of `patch` replace or extend those of `target`, null
/// removes a member, and anything but an object replaces the target as a whole.
JSONCONVERTER_API void merge_patch(Value& target, Value patch);

}  // namespace jsonconverter

#endif
