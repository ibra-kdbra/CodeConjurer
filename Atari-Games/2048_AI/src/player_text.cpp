#include "player_text.h"

#include "failure.h"
#include "network.h"
#include "numbers.h"
#include "search.h"

#include <algorithm>
#include <map>
#include <sstream>
#include <stdexcept>
#include <utility>

namespace ai2048 {

const char* const default_player = "expectimax:p=0.01,rating=monotonicity";

namespace {

enum class Kind { ordered, rotating, random, spam_corner, monte_carlo, random_trials, minimax, expectimax, model };

struct Description {
    Kind kind;
    const char* name;
    const char* other_name; // in tables
    const char* parameters; // allowed keys
    const char* text;
};

constexpr Description descriptions[] = {
    {Kind::ordered, "ordered", "", "", "the first possible move of left, up, right, down"},
    {Kind::rotating, "rotating", "", "", "up, right, down, left in turn"},
    {Kind::random, "random", "", "", "any possible move"},
    {Kind::spam_corner, "spamcorner", "spam_corner", "", "left or up at random, right or down only if needed"},
    {Kind::monte_carlo, "montecarlo", "monte_carlo", "trials", "plays random games after each move, best average"},
    {Kind::random_trials, "randomtrials", "rnd_t", "depth trials rating", "looks ahead with some random new tiles"},
    {Kind::minimax, "minimax", "mnmx", "depth rating", "expects the worst new tile"},
    {Kind::expectimax, "expectimax", "expmx", "depth p rating memory", "average over all new tiles"},
    {Kind::model, "model", "", "memory", "a network that was trained with \"train\""},
};

const Description* find_player(const std::string& word)
{
    // "random_trials" and "randomtrials", "monte_carlo" and "montecarlo"
    const auto letters = [](std::string text) {
        text.erase(std::remove(text.begin(), text.end(), '_'), text.end());
        return text;
    };
    for (const Description& description : descriptions)
        if (!word.empty() && (letters(word) == description.name || word == description.other_name))
            return &description;
    return nullptr;
}

std::string trimmed(const std::string& text)
{
    const std::size_t from = text.find_first_not_of(" \t");
    return from == std::string::npos ? "" : text.substr(from, text.find_last_not_of(" \t") - from + 1);
}

std::vector<std::string> split(const std::string& text, const char* separators)
{
    std::vector<std::string> parts;
    for (std::size_t from = 0; from <= text.size();) {
        const std::size_t to = std::min(text.find_first_of(separators, from), text.size());
        parts.push_back(text.substr(from, to - from));
        from = to + 1;
    }
    return parts;
}

class Parameters {
public:
    Parameters(const Description& player, std::string text) : player_(player), text_(std::move(text)) {}

    void add(const std::string& part)
    {
        const std::size_t equals = part.find('=');
        if (equals == std::string::npos)
            throw WrongUse("player \"" + text_ + "\": \"" + part + "\" is not a parameter, these look like depth=3");
        std::string key = plain_word(trimmed(part.substr(0, equals)));
        static const std::map<std::string, std::string> short_names = {
            {"d", "depth"}, {"t", "trials"}, {"r", "rating"}, {"heuristic", "rating"}, {"probability", "p"}};
        if (const auto found = short_names.find(key); found != short_names.end())
            key = found->second;
        const std::vector<std::string> allowed = split(player_.parameters, " ");
        if (key.empty() || std::find(allowed.begin(), allowed.end(), key) == allowed.end())
            throw WrongUse("player \"" + text_ + "\": " + player_.name + " has no parameter \"" + key + "\""
                           + (*player_.parameters == '\0' ? "" : std::string("; there is ") + player_.parameters));
        if (!values_.emplace(key, trimmed(part.substr(equals + 1))).second)
            throw WrongUse("player \"" + text_ + "\": \"" + key + "\" is there twice");
    }

    bool has(const std::string& key) const { return values_.count(key) != 0; }

    int whole(const std::string& key, int otherwise) const
    {
        const auto found = values_.find(key);
        if (found == values_.end())
            return otherwise;
        const std::optional<long long> number = whole_number(found->second);
        if (!number || *number < -1000000000 || *number > 1000000000)
            throw WrongUse("player \"" + text_ + "\": " + key + " must be a whole number, not \"" + found->second + "\"");
        return static_cast<int>(*number);
    }

    double real(const std::string& key) const
    {
        const std::optional<double> number = real_number(values_.at(key));
        if (!number)
            throw WrongUse("player \"" + text_ + "\": " + key + " must be a number, not \"" + values_.at(key) + "\"");
        return *number;
    }

    RatingKind rating() const
    {
        const auto found = values_.find("rating");
        if (found == values_.end())
            return RatingKind::monotonicity;
        if (const std::optional<RatingKind> kind = rating_of(found->second))
            return *kind;
        std::string names;
        for (int number = 0; number < rating_count; ++number)
            names += std::string(number == 0 ? "" : ", ") + name_of(static_cast<RatingKind>(number));
        throw WrongUse("player \"" + text_ + "\": there is no rating \"" + found->second + "\"; there are " + names);
    }

private:
    const Description& player_;
    std::string text_;
    std::map<std::string, std::string> values_;
};

template <typename Type, typename... Arguments>
std::function<std::unique_ptr<Player>()> maker(Arguments... arguments)
{
    return [arguments...] { return std::make_unique<Type>(arguments...); };
}

std::function<std::unique_ptr<Player>()> maker_for(Kind kind, const Parameters& given)
{
    switch (kind) {
    case Kind::ordered:
        return maker<OrderedPlayer>();
    case Kind::rotating:
        return maker<RotatingPlayer>();
    case Kind::random:
        return maker<RandomPlayer>();
    case Kind::spam_corner:
        return maker<SpamCornerPlayer>();
    case Kind::monte_carlo:
        return maker<MonteCarloPlayer>(given.whole("trials", 100));
    case Kind::random_trials:
        return maker<RandomTrialsPlayer>(given.whole("depth", 3), given.whole("trials", 5), given.rating());
    case Kind::minimax:
        return maker<MinimaxPlayer>(given.whole("depth", 0), given.rating());
    case Kind::expectimax:
        if (given.has("p") && given.has("depth"))
            throw std::invalid_argument("expectimax needs either a depth or a probability, not both");
        if (given.has("p"))
            return maker<LikelyExpectimaxPlayer>(given.real("p"), given.rating(), given.whole("memory", default_memory));
        return maker<ExpectimaxPlayer>(given.whole("depth", 0), given.rating(), given.whole("memory", default_memory));
    case Kind::model:
        break;
    }
    throw std::logic_error("models are read somewhere else");
}

/// "model:FILE" or "model:FILE,memory=MB". The name of the file may contain any other sign.
PlayerChoice choose_model(const std::string& text, std::string file)
{
    int memory = default_memory;
    if (const std::size_t at = file.rfind(",memory="); at != std::string::npos) {
        Parameters given(*find_player("model"), text);
        given.add(file.substr(at + 1));
        memory = given.whole("memory", default_memory);
        if (memory < smallest_memory || memory > largest_memory)
            throw WrongUse("player \"" + text + "\": memory must be " + std::to_string(smallest_memory) + " to "
                           + std::to_string(largest_memory) + " megabytes");
        file.erase(at);
    }
    if (file.empty())
        throw WrongUse("player \"" + text + "\": the name of the file is missing, for example model:small.model");
    PlayerChoice choice;
    choice.name = "model:" + file;
    for (char& sign : choice.name)
        if (static_cast<unsigned char>(sign) < ' ')
            sign = '?';
    const auto network = std::make_shared<const Network>(Network::read(file, memory));
    choice.make = maker<NetworkPlayer>(choice.name, network);
    return choice;
}

} // namespace

PlayerChoice choose_player(const std::string& text)
{
    if (plain_word(text.substr(0, 6)) == "model:")
        return choose_model(text, text.substr(6));

    std::string head = text, rest;
    std::vector<std::string> parts;
    const std::string table_name = trimmed(text);
    if (const std::size_t open = table_name.find('('); open != std::string::npos && table_name.back() == ')') {
        // The form of the tables: "corner-expmx(d=2)", "monte_carlo (t=500)"
        head = trimmed(table_name.substr(0, open));
        parts = split(table_name.substr(open + 1, table_name.size() - open - 2), ", ");
        parts.erase(std::remove(parts.begin(), parts.end(), ""), parts.end());
    } else if (const std::size_t colon = text.find(':'); colon != std::string::npos) {
        head = text.substr(0, colon);
        parts = split(text.substr(colon + 1), ",");
    }
    head = plain_word(trimmed(head));
    const Description* player = find_player(head);
    for (int number = 0; number < rating_count && player == nullptr; ++number) {
        const std::string rating = name_of(static_cast<RatingKind>(number));
        if (head.compare(0, rating.size() + 1, rating + "_") == 0) {
            player = find_player(head.substr(rating.size() + 1));
            parts.push_back("rating=" + rating);
        }
    }
    if (player == nullptr || player->kind == Kind::model)
        throw WrongUse("there is no player \"" + text + "\"; \"ai2048 list\" shows all of them");
    Parameters given(*player, text);
    for (const std::string& part : parts)
        given.add(part);
    PlayerChoice choice;
    try {
        choice.make = maker_for(player->kind, given);
        choice.name = choice.make()->name();
    } catch (const std::invalid_argument& error) {
        throw WrongUse("player \"" + text + "\": " + error.what());
    }
    return choice;
}

std::string player_list()
{
    std::ostringstream text;
    const auto line = [&](const std::string& name, const std::string& explanation) {
        text << "  " << name << std::string(name.size() < 16 ? 16 - name.size() : 1, ' ') << explanation << "\n";
    };
    text << "Players\n";
    for (const Description& player : descriptions)
        line(player.name, player.text);
    text << "\nParameters, for example expectimax:depth=3,rating=corner\n";
    line("depth", "moves to look ahead, 1 to " + std::to_string(largest_depth)
                      + "; for minimax and expectimax also 0 (by position)");
    line("", "and -1 (one more than that)");
    line("p", "expectimax: positions less likely than this are not looked at further,");
    line("", "0.000000001 to 1; instead of a depth");
    line("trials", "random games or random new tiles, 1 to " + std::to_string(largest_trials));
    line("rating", "one of the ratings below");
    line("memory", "largest size of the memory for one player in megabytes, usually " + std::to_string(default_memory));
    line("", "models: model:FILE or model:FILE,memory=600");
    text << "\nRatings\n";
    for (int number = 0; number < rating_count; ++number)
        line(name_of(static_cast<RatingKind>(number)), explanation_of(static_cast<RatingKind>(number)));
    text << "\nDefault of play, watch, move: " << default_player << "\n";
    return text.str();
}

} // namespace ai2048
