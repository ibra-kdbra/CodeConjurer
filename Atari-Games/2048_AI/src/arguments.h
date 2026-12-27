#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace ai2048 {

/// The words after a command: "--name value" or "--name=value" for the options in `with_value`, "--name" for the ones
/// in `flags`, everything else is a plain word. Throws WrongUse for unknown options and missing values.
class Arguments {
public:
    Arguments(std::vector<std::string> words, const std::vector<std::string>& with_value,
              const std::vector<std::string>& flags);

    const std::vector<std::string>& words() const { return words_; }
    /// Throws WrongUse if there are fewer or more plain words.
    void expect_words(std::size_t least, std::size_t most, const std::string& what) const;

    bool has(const std::string& option) const { return options_.count(option) != 0; }
    /// All values of an option that may be repeated.
    std::vector<std::string> all(const std::string& option) const;
    /// The only value. Throws WrongUse if the option is there more than once.
    std::optional<std::string> text(const std::string& option) const;
    long long whole(const std::string& option, long long otherwise, long long least, long long most) const;
    std::uint64_t seed(std::uint64_t otherwise) const;
    double real(const std::string& option, double otherwise, double least, double most) const;

private:
    std::vector<std::string> words_;
    std::map<std::string, std::vector<std::string>> options_;
};

} // namespace ai2048
