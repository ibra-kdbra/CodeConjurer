#include "proxy.hpp"

#include "common/errors.hpp"
#include "common/text.hpp"
#include "common/trace.hpp"

#include <array>
#include <iomanip>
#include <limits>
#include <locale>
#include <optional>
#include <ostream>
#include <sstream>
#include <utility>

namespace patterns::proxy {

namespace {

constexpr std::array<const char*, 3> rule_names = {"primes", "powers", "triangles"};  // in the order of Rule

std::optional<Rule> rule_with(const std::string& name) {
    for (std::size_t i = 0; i < rule_names.size(); ++i) {
        if (name == rule_names[i]) return static_cast<Rule>(i);
    }
    return std::nullopt;
}

std::string name_of(Rule rule) { return rule_names.at(static_cast<std::size_t>(rule)); }

void check_row(int row, const std::string& title, int rows) {
    if (row >= 1 && row <= rows) return;
    throw std::out_of_range("there is no row " + std::to_string(row) + " in " + text::quoted(title) + "; it has " +
                            std::to_string(rows));
}

std::vector<long long> primes(std::size_t count) {
    std::vector<long long> found;
    for (long long candidate = 2; found.size() < count; ++candidate) {
        bool is_prime = true;
        for (const long long divisor : found) {
            if (divisor * divisor > candidate) break;
            if (candidate % divisor == 0) {
                is_prime = false;
                break;
            }
        }
        if (is_prime) found.push_back(candidate);
    }
    return found;
}

std::vector<long long> powers_of_3(std::size_t count) {
    std::vector<long long> values;
    long long power = 1;
    while (values.size() < count) {
        if (power > std::numeric_limits<long long>::max() / 3) {
            throw std::overflow_error("row " + std::to_string(values.size() + 1) +
                                      " of the powers of 3 does not fit into 64 bits");
        }
        power *= 3;
        values.push_back(power);
    }
    return values;
}

std::vector<long long> triangles(std::size_t count) {
    std::vector<long long> values;
    long long sum = 0;
    while (values.size() < count) {
        sum += static_cast<long long>(values.size()) + 1;
        values.push_back(sum);
    }
    return values;
}

}  // namespace

CalculatedTable::CalculatedTable(const Recipe& recipe) : title_(recipe.title) {
    if (recipe.rows < 1 || recipe.rows > Recipe::most_rows) {
        throw std::invalid_argument("a table has 1 to " + std::to_string(Recipe::most_rows) + " rows");
    }
    trace::say(recipe.rows, " rows of ", name_of(recipe.rule), " are calculated");
    const auto count = static_cast<std::size_t>(recipe.rows);
    switch (recipe.rule) {
        case Rule::primes: values_ = primes(count); break;
        case Rule::powers: values_ = powers_of_3(count); break;
        case Rule::triangles: values_ = triangles(count); break;
    }
}

long long CalculatedTable::value(int row) const {
    check_row(row, title_, rows());
    return values_[static_cast<std::size_t>(row) - 1];
}

TableOnDemand::TableOnDemand(Recipe recipe, Calculator calculator)
    : calculator_(std::move(calculator)), recipe_(std::move(recipe)) {}

std::shared_ptr<const Table> TableOnDemand::calculate(const Recipe& recipe) {
    return std::make_shared<const CalculatedTable>(recipe);
}

long long TableOnDemand::value(int row) const {
    std::shared_ptr<const Table> table;
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        check_row(row, recipe_.title, recipe_.rows);  // no reason to calculate anything for a row that does not exist
        if (table_ == nullptr) {
            const trace::Step step("the first use of ", text::quoted(recipe_.title));
            table_ = calculator_(recipe_);
            if (table_ == nullptr) throw std::logic_error("no table has been calculated");
        }
        table = table_;
    }
    return table->value(row);  // still this table if another thread points the proxy to a new one meanwhile
}

Recipe TableOnDemand::recipe() const {
    const std::lock_guard<std::mutex> lock(mutex_);
    return recipe_;
}

void TableOnDemand::point_to(Recipe recipe) {
    const std::lock_guard<std::mutex> lock(mutex_);
    recipe_ = std::move(recipe);
    table_.reset();
}

bool TableOnDemand::calculated() const {
    const std::lock_guard<std::mutex> lock(mutex_);
    return table_ != nullptr;
}

GuardedTable::GuardedTable(std::shared_ptr<const Table> table, std::function<bool()> may_read)
    : table_(std::move(table)), may_read_(std::move(may_read)) {
    if (table_ == nullptr || may_read_ == nullptr)
        throw std::invalid_argument("a guarded table needs a table and a permission");
}

long long GuardedTable::value(int row) const {
    if (!may_read_()) throw NoPermission("you have no permission to read values in " + text::quoted(title()));
    return table_->value(row);
}

std::string Book::summary() const {
    std::size_t calculated = 0;
    for (const auto& table : tables_) calculated += table->calculated() ? 1 : 0;
    return text::counted(tables_.size(), "table") + ", " + std::to_string(calculated) + " calculated";
}

std::string Book::to_text() const {
    std::ostringstream out;
    out.imbue(std::locale::classic());
    for (const auto& table : tables_) {
        const Recipe recipe = table->recipe();
        out << std::quoted(recipe.title) << ' ' << name_of(recipe.rule) << ' ' << recipe.rows << '\n';
    }
    return out.str();
}

Book Book::from_text(const std::string& text) {
    std::istringstream in(text);
    in.imbue(std::locale::classic());
    Book book;
    while ((in >> std::ws) && in.peek() != std::istringstream::traits_type::eof()) {
        const std::string number = "table " + std::to_string(book.tables_.size() + 1) + ": ";
        std::string title;
        std::string rule_name;
        std::string rows;
        if (in.peek() != '"' || !(in >> std::quoted(title)))
            throw InputError(number + "a title in quotation marks is missing");
        in >> rule_name >> rows;
        const std::optional<Rule> rule = rule_with(rule_name);
        if (!rule)
            throw InputError(number + "unknown rule " + text::quoted(rule_name) +
                             "; known are primes, powers, triangles");
        const std::optional<long long> count = text::whole_number(rows);
        if (!count || *count < 1 || *count > Recipe::most_rows) {
            throw InputError(number + text::quoted(rows) + " is not a number of rows from 1 to " +
                             std::to_string(Recipe::most_rows));
        }
        book.add({title, *rule, static_cast<int>(*count)});
    }
    return book;
}

Book example_book() {
    Book book;
    book.add({"The first prime numbers", Rule::primes, 1000});
    book.add({"Powers of 3", Rule::powers, 39});
    book.add({"Triangular numbers", Rule::triangles, 1000});
    return book;
}

std::vector<Option> options() {
    return {Option::text("ask", "TABLE:ROW", "read a value from primes, powers or triangles; without it primes:10")
                .repeated()};
}

void run(const Options& options, Console& console) {
    std::vector<std::pair<std::string, int>> questions;
    for (const std::string& question :
         options.given("ask") ? options.all("ask") : std::vector<std::string>{"primes:10"}) {
        const std::size_t colon = question.find(':');
        if (colon == std::string::npos)
            throw UsageError("option --ask: " + text::quoted(question) + " is not of the form TABLE:ROW");
        const long long row = checked_number("ask", question.substr(colon + 1), {1, Recipe::most_rows});
        questions.emplace_back(question.substr(0, colon), static_cast<int>(row));
    }

    const Book book = example_book();
    std::ostringstream lines;
    for (const auto& table : book.tables())
        lines << table->title() << ", " << text::counted(static_cast<std::size_t>(table->rows()), "row") << '\n';
    lines << book.summary() << '\n';
    for (const auto& [name, row] : questions) {
        const std::optional<Rule> rule = rule_with(name);
        if (!rule) throw InputError("unknown table " + text::quoted(name) + "; known are primes, powers, triangles");
        for (const auto& table : book.tables()) {
            if (table->recipe().rule == *rule) lines << name << ", row " << row << ": " << table->value(row) << '\n';
        }
    }
    lines << book.summary() << '\n';

    lines << "a copy, written and read: " << Book::from_text(book.to_text()).summary() << '\n';
    const GuardedTable guarded(book.tables().back(), [] { return false; });
    try {
        lines << guarded.value(1) << '\n';
    } catch (const GuardedTable::NoPermission& refusal) {
        lines << "guarded: " << refusal.what() << '\n';
    }
    console.out << lines.str();
}

}  // namespace patterns::proxy
