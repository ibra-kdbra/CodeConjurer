// The file or terminal that receives the report.
#pragma once

#include <string>
#include <string_view>

namespace calltrace {

class Output {
public:
    // Takes over neither descriptor nor file.
    explicit Output(int descriptor) : descriptor_(descriptor) {}
    // Creates or empties a file. Throws std::system_error.
    explicit Output(const std::string& path);
    ~Output();
    Output(const Output&) = delete;
    Output& operator=(const Output&) = delete;

    // Writes everything at once. After the first error nothing is written any more.
    void write(std::string_view text);
    bool failed() const { return error_ != 0; }
    int error() const { return error_; }
    bool isTerminal() const;

private:
    int descriptor_ = -1;
    bool owned_ = false;
    int error_ = 0;
};

}  // namespace calltrace
