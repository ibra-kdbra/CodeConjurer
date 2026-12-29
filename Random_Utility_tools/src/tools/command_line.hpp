// Options and operands of a command.
#pragma once

#include <map>
#include <stdexcept>
#include <string>
#include <vector>

namespace fm {

// The command line is wrong. Nothing has been read or written yet.
struct UsageError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

struct Option {
    std::string name;       // without the dashes
    char letter = 0;        // 0: none
    std::string value = ""; // what the option takes, "FILE"; empty: nothing
    std::string help = "";
};

class CommandLine {
public:
    // Options may stand in front of and behind operands; "--" ends them. After --help or
    // --version the rest is not looked at.
    CommandLine(const std::vector<Option>& options, const std::vector<std::string>& arguments);

    bool has(const std::string& name) const { return values_.count(name) > 0; }
    std::string value(const std::string& name, const std::string& otherwise = "") const;
    const std::vector<std::string>& operands() const { return operands_; }

private:
    std::map<std::string, std::string> values_;
    std::vector<std::string> operands_;
};

// A whole number without a sign, in full. `hex` permits "0x1F" as well.
// Throws UsageError; `what` names the value in the message.
unsigned long long parseNumber(const std::string& text, const std::string& what, unsigned long long least, unsigned long long most,
                               bool hex = false);

// "  -o, --output FILE   text", with the texts below each other.
std::string describe(const std::vector<Option>& options);

} // namespace fm
