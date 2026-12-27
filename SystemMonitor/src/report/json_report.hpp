// One picture as a JSON object (RFC 8259) in a single line.
#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "model/snapshot.hpp"

namespace report {

std::string json_report(const model::Snapshot& snapshot, const std::vector<std::size_t>& positions);

// A JSON string for arbitrary bytes. A byte 0xNN that does not belong to valid UTF-8 is written as \udcNN. This half of
// a surrogate pair cannot come from valid text, so the original bytes can be computed; Python does it with
// os.fsencode().
std::string json_string(std::string_view bytes);

}  // namespace report
