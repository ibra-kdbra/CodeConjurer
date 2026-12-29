// Numbers and lines of text files, independent of the locale.
#pragma once

#include <functional>
#include <istream>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace muster {

// A finite decimal number and nothing else; also "1e3", but neither "inf" nor "nan" nor "0x10".
std::optional<double> readNumber(std::string_view text);
std::optional<int> readInteger(std::string_view text, int smallest, int largest);

// The shortest text that is read back as the same number after rounding to 1/1024. For a length, `start` is the number that
// it is added to before the sum is rounded.
std::string writeCoordinate(double value, double start = 0);

// Something is wrong in a file; what() names the file and the line.
class FileError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};
FileError errorAt(const std::string& file, int line, const std::string& message);

// Calls `take` for every line that is not empty, split into words. Comments start with '#', lines end with LF or CR LF.
// Throws FileError if a line is longer than 4096 characters or the file has more than a million lines.
void readLines(std::istream& in, const std::string& file, const std::function<void(int line, const std::vector<std::string>& words)>& take);

}  // namespace muster
