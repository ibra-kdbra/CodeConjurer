#pragma once

#include "base/position.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace jsteps {

// The text of a program together with the name it is reported under.
class SourceText {
public:
    // A byte order mark at the start is dropped. Throws SyntaxFault for texts of
    // 4 GiB and more, because offsets are kept in 32 bits.
    SourceText(std::string name, std::string text);

    const std::string& name() const { return name_; }
    std::string_view text() const { return std::string_view(bytes_).substr(start_); }

    // The line without its line end, or nothing for a line that does not exist or
    // that is not among the first millions.
    std::string_view line(std::uint32_t number) const;

    // The source line of a position and below it a marker under the column, both
    // ended by a line feed. Long lines are shortened around the position.
    std::string excerpt(Position at) const;

private:
    void findLines() const;

    std::string name_;
    std::string bytes_;
    std::size_t start_ = 0;
    mutable std::vector<std::uint32_t> lineStarts_;  // up to the start of the first line that is not known
};

}  // namespace jsteps
