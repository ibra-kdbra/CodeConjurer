#include "arguments.h"

#include "failure.h"
#include "numbers.h"

#include <algorithm>
#include <charconv>
#include <utility>

namespace ai2048 {

Arguments::Arguments(std::vector<std::string> words, const std::vector<std::string>& with_value,
                     const std::vector<std::string>& flags)
{
    const auto contains = [](const std::vector<std::string>& names, const std::string& name) {
        return std::find(names.begin(), names.end(), name) != names.end();
    };
    for (std::size_t i = 0; i < words.size(); ++i) {
        const std::string& word = words[i];
        if (word.compare(0, 2, "--") != 0) {
            words_.push_back(word);
            continue;
        }
        const std::size_t equals = word.find('=');
        const std::string name = word.substr(0, equals);
        if (contains(flags, name) && equals == std::string::npos) {
            options_[name].push_back("");
        } else if (contains(with_value, name)) {
            if (equals != std::string::npos)
                options_[name].push_back(word.substr(equals + 1));
            else if (i + 1 < words.size())
                options_[name].push_back(words[++i]);
            else
                throw WrongUse(name + " needs a value");
        } else {
            throw WrongUse("unknown option " + word);
        }
    }
}

void Arguments::expect_words(std::size_t least, std::size_t most, const std::string& what) const
{
    if (words_.size() < least)
        throw WrongUse(what + " is missing");
    if (words_.size() > most)
        throw WrongUse("\"" + words_[most] + "\" is too much");
}

std::vector<std::string> Arguments::all(const std::string& option) const
{
    const auto found = options_.find(option);
    return found == options_.end() ? std::vector<std::string>() : found->second;
}

std::optional<std::string> Arguments::text(const std::string& option) const
{
    const auto found = options_.find(option);
    if (found == options_.end())
        return std::nullopt;
    if (found->second.size() > 1)
        throw WrongUse(option + " is there more than once");
    return found->second.front();
}

long long Arguments::whole(const std::string& option, long long otherwise, long long least, long long most) const
{
    const std::optional<std::string> value = text(option);
    if (!value)
        return otherwise;
    const std::optional<long long> number = whole_number(*value);
    if (!number || *number < least || *number > most)
        throw WrongUse(option + " must be a whole number from " + std::to_string(least) + " to " + std::to_string(most)
                       + ", not \"" + *value + "\"");
    return *number;
}

std::uint64_t Arguments::seed(std::uint64_t otherwise) const
{
    const std::optional<std::string> value = text("--seed");
    if (!value)
        return otherwise;
    std::uint64_t number = 0;
    const char* const end = value->data() + value->size();
    const auto [stop, error] = std::from_chars(value->data(), end, number);
    if (error != std::errc() || stop != end)
        throw WrongUse("--seed must be a whole number from 0 to 18446744073709551615, not \"" + *value + "\"");
    return number;
}

double Arguments::real(const std::string& option, double otherwise, double least, double most) const
{
    const std::optional<std::string> value = text(option);
    if (!value)
        return otherwise;
    const std::optional<double> number = real_number(*value);
    if (!number || *number < least || *number > most)
        throw WrongUse(option + " must be a number from " + short_number(least, 6) + " to " + short_number(most, 6)
                       + ", not \"" + *value + "\"");
    return *number;
}

} // namespace ai2048
