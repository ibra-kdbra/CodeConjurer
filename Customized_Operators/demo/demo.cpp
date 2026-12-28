// opword-demo: prints a table of the ready-made words with an expression, its meaning and its result.
//
// The text of each expression is the source code itself, so the table cannot show anything that was not calculated.
#include <algorithm>
#include <cstddef>
#include <iomanip>
#include <iostream>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include <opword/opword.hpp>

namespace {

using namespace opword::words;
using namespace opword::literals;

struct row {
    std::string word;
    std::string synonyms;  // separated by ", "
    std::string expression;
    std::string meaning;
    std::string result;
};

template <class Calculation>
std::string result_of(Calculation calculation)
{
    std::ostringstream text;
    text << std::boolalpha << std::setprecision(10);
    try {
        text << calculation();
    } catch (std::overflow_error const&) {
        text << "std::overflow_error";
    } catch (std::domain_error const&) {
        text << "std::domain_error";
    }
    return text.str();
}

// A line for a word, and one for a word with synonyms.
#define ROW(word, meaning, ...) ROW_ALSO(word, "", meaning, __VA_ARGS__)
#define ROW_ALSO(word, synonyms, meaning, ...)                                                                         \
    table.push_back({word, synonyms, #__VA_ARGS__, meaning, result_of([&] { return __VA_ARGS__; })})

std::vector<row> make_table()
{
    std::vector<row> table;
    int const x = 3;
    int const list[] = {2, 3, 5};
    std::set<int> const others = {7, 9};

    ROW("xx", "power", 3 /xx/ 4);
    ROW("xx", "power with floating point numbers", 2 /xx/ 0.5);
    ROW("xx", "a result that does not fit", 3 /xx/ 20);
    ROW("_pow", "power as a literal", 1000_pow2);
    ROW("mod", "remainder, never negative", -17 /mod/ 5);
    ROW("mod", "signed and unsigned", -7 /mod/ 10u);
    ROW("over", "real division", 1 /over/ 4);
    ROW("over_float", "the same in float", 1 /over_float/ 4);
    ROW("over_long_double", "the same in long double", 1 /over_long_double/ 4);

    ROW("is", "equal", x <is> 3);
    ROW("is", "one of several values", x <is> 1 or 3);
    ROW("is_not", "not equal", x <is_not> 3);
    ROW_ALSO("less", "lt, before", "less", x <less> 5);
    ROW("less", "less or equal", x <less>= 3);
    ROW("less", "integers are compared by value", -1 <less> 1u);
    ROW("less", "a chain", 1 <lt> x <lt> 5);
    ROW_ALSO("more", "gt, after", "greater", x <more> 5);
    ROW("more", "greater or equal", x <more>= 3);
    ROW("le", "less or equal", x <le> 3);
    ROW("ge", "greater or equal", x <ge> 4);
    ROW_ALSO("not_less", "not_lt, not_before", "the opposite of less", x <not_less> 3);
    ROW_ALSO("not_more", "not_gt, not_after", "the opposite of more", x <!more> 3);
    ROW("not_le", "the opposite of le", x <not_le> 3);
    ROW("not_ge", "the opposite of ge", x <not_ge> 4);

    ROW_ALSO("near", "approx", "equal within 0.1 %", 2.0 / 3.0 <near> 0.666666);
    ROW("near", "with an own margin", 10.0 <near(0.1)> 10.9);
    ROW("near", "written with ~", 1000 <~is> 1001);
    ROW_ALSO("far", "not_approx", "the opposite of near", 1000.0 <far> 1.0);

    ROW("in", "contained in a container", x <in> list);
    ROW("in", "contained in one of two", 9 <in> list or others);
    ROW("in", "contained in a text", "bcd" <in> "abcde");
    ROW("not_in", "not contained", 4 <not_in> list);

    ROW_ALSO("one_of", "any_of", "holds for at least one", x <is> one_of(1, 3, 5));
    ROW("all_of", "holds for all", x <less> all_of(4, 5));
    ROW("none_of", "holds for none", x <is> none_of(1, 5));

    ROW("match", "a choice by value",
        match(x) |when| 0 |then| [] { return "none"; } |when| 1 |when| 2 |then| [] { return "few"; }
                 |otherwise| [] { return "many"; });
    return table;
}

#undef ROW
#undef ROW_ALSO

// The word of the table that has this name or this synonym, or an empty text.
std::string find_word(std::vector<row> const& table, std::string_view name)
{
    for (row const& r : table) {
        if (r.word == name)
            return r.word;
        std::istringstream synonyms(r.synonyms);
        for (std::string one; std::getline(synonyms >> std::ws, one, ',');)
            if (one == name)
                return r.word;
    }
    return "";
}

char const usage[] =
    "Usage: opword-demo [--list | --help | WORD]\n"
    "\n"
    "Prints a table of the ready-made operators: word, expression, result, meaning.\n"
    "\n"
    "  WORD     show only the lines of this word, for example: opword-demo near\n"
    "  --list   print the names of the words, each with its synonyms\n"
    "  --help   print this text\n";

void print(std::vector<row> const& table, std::ostream& out)
{
    std::size_t word = std::string_view("word").size();
    std::size_t expression = std::string_view("expression").size();
    std::size_t result = std::string_view("result").size();
    for (row const& r : table) {
        word = std::max(word, r.word.size());
        result = std::max(result, r.result.size());
        if (r.expression.size() < 50)
            expression = std::max(expression, r.expression.size());
    }
    auto const width = [](std::size_t columns) { return std::setw(static_cast<int>(columns) + 2); };
    out << "x is 3, list contains 2, 3 and 5, others contains 7 and 9.\n\n";
    out << std::left << width(word) << "word" << width(expression) << "expression" << width(result) << "result"
        << "meaning\n";
    for (row const& r : table) {
        out << width(word) << r.word;
        out << width(expression) << r.expression;
        if (r.expression.size() >= 50)  // a long expression gets a line of its own
            out << '\n' << std::string(word + expression + 4, ' ');
        out << width(result) << r.result << r.meaning;
        if (!r.synonyms.empty())
            out << " (also " << r.synonyms << ')';
        out << '\n';
    }
}

}  // namespace

int main(int argc, char* argv[])
{
    if (argc > 2) {
        std::cerr << "opword-demo: too many arguments\n" << usage;
        return 2;
    }
    std::string_view const argument = argc == 2 ? argv[1] : "";

    if (argument == "--help") {
        std::cout << usage;
    } else {
        std::vector<row> table = make_table();
        if (argument == "--list") {
            std::string last;
            for (row const& r : table) {
                if (r.word != last)
                    std::cout << r.word << (r.synonyms.empty() ? "" : ", ") << r.synonyms << '\n';
                last = r.word;
            }
        } else if (argc == 1) {
            print(table, std::cout);
        } else {
            if (!argument.empty() && argument.front() == '-') {
                std::cerr << "opword-demo: unknown option '" << argument << "'\n" << usage;
                return 2;
            }
            std::string const word = find_word(table, argument);
            table.erase(std::remove_if(table.begin(), table.end(), [&](row const& r) { return r.word != word; }),
                        table.end());
            if (table.empty()) {
                std::cerr << "opword-demo: unknown word '" << argument << "'; --list shows all words\n";
                return 2;
            }
            print(table, std::cout);
        }
    }

    std::cout.flush();
    if (!std::cout) {
        std::cerr << "opword-demo: the output could not be written\n";
        return 1;
    }
    return 0;
}
