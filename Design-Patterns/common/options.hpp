#pragma once

#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace patterns {

struct Limits {
    long long smallest;
    long long largest;
};

/// Describes one option of an example: enough to check it and to write its help.
struct Option {
    std::string name;         ///< without the two hyphens
    std::string placeholder;  ///< name of the value in the help; empty for a switch
    std::string help;
    std::optional<std::string> fallback;  ///< the value if the option is not given
    std::optional<Limits> limits;         ///< set for whole numbers only
    bool repeatable = false;

    static Option flag(std::string name, std::string help);
    static Option text(std::string name, std::string placeholder, std::string help);
    static Option number(std::string name, std::string help, Limits limits);

    Option with_default(std::string value) &&;
    Option repeated() &&;
};

/// The checked options of one run.
class Options {
public:
    /// Reads "--name value" and "--name=value". Throws UsageError for everything that `known` does not allow.
    static Options parse(const std::vector<Option>& known, const std::vector<std::string>& arguments);

    /// True if the option stands on the command line; a default does not count.
    bool given(const std::string& name) const { return values_.count(name) != 0; }

    /// The value or the default. Asking for an option without either is a mistake of the example (std::logic_error).
    const std::string& text(const std::string& name) const;
    long long number(const std::string& name) const;

    /// All values of a repeatable option, in the order of the command line.
    std::vector<std::string> all(const std::string& name) const;

private:
    std::map<std::string, std::vector<std::string>> values_;
    std::map<std::string, std::string> fallbacks_;
};

/// The lines that explain `options` for `patterns run NAME --help`.
std::string describe(const std::vector<Option>& options);

/// Reads "12" and names option, value and limits in the UsageError if that is not possible.
long long checked_number(const std::string& option, const std::string& value, Limits limits);

/// Reads two numbers with a mark between them, such as "25x3", in the same way.
std::pair<int, int> checked_pair(const std::string& option, const std::string& value, char mark, Limits first,
                                 Limits second);

}  // namespace patterns
