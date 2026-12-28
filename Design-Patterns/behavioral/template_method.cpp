#include "template_method.hpp"

#include "common/errors.hpp"
#include "common/text.hpp"
#include "common/trace.hpp"

#include <limits>
#include <ostream>
#include <stdexcept>

namespace patterns::template_method {

namespace {

long long checked_sum(long long a, long long b) {
    using Range = std::numeric_limits<long long>;
    if (b > 0 ? a > Range::max() - b : a < Range::min() - b) {
        throw std::overflow_error("the total of the report is too large");
    }
    return a + b;
}

}  // namespace

void Report::write(const std::vector<Row>& rows) {
    trace::say("step open");
    open(out_);
    try {
        trace::say("step heading");
        heading(out_);
        long long sum = 0;
        for (const Row& entry : rows) {
            trace::say("step row, ", entry.name);
            row(out_, entry);
            sum = checked_sum(sum, entry.amount);
        }
        trace::say("step total");
        total(out_, sum);
    } catch (...) {
        try {
            trace::say("a step has failed; step close");
            close(out_);
        } catch (...) {
            // The first failure is the one that explains what went wrong.
        }
        throw;
    }
    trace::say("step close");
    close(out_);
}

namespace {

constexpr std::size_t name_width = 20;
constexpr std::size_t amount_width = 10;

void print_line(std::ostream& out, const std::string& name, const std::string& amount) {
    const std::size_t space = amount.size() < amount_width ? amount_width - amount.size() : 0;
    out << text::padded(name, name_width) << std::string(space, ' ') << amount << '\n';
}

}  // namespace

void TextReport::open(std::ostream& out) { out << std::string(name_width + amount_width, '=') << '\n'; }
void TextReport::heading(std::ostream& out) { print_line(out, "name", "amount"); }
void TextReport::row(std::ostream& out, const Row& row) { print_line(out, row.name, std::to_string(row.amount)); }
void TextReport::total(std::ostream& out, long long sum) { print_line(out, "total", std::to_string(sum)); }
void TextReport::close(std::ostream& out) { out << std::string(name_width + amount_width, '=') << '\n'; }

void CsvReport::heading(std::ostream& out) { out << "name,amount\n"; }
void CsvReport::row(std::ostream& out, const Row& row) { out << csv_field(row.name) << ',' << row.amount << '\n'; }
void CsvReport::total(std::ostream& out, long long sum) { out << "total," << sum << '\n'; }

std::string csv_field(const std::string& text) {
    if (text.find_first_of(",\"\r\n") == std::string::npos) return text;
    std::string result = "\"";
    for (const char c : text) {
        if (c == '"') result += '"';
        result += c;
    }
    return result + '"';
}

std::vector<Option> options() {
    return {Option::text("format", "NAME", "text or csv; without it both, one after another"),
            Option::text("row", "NAME=AMOUNT", "a row of the report; without it a small shopping list").repeated()};
}

void run(const Options& options, Console& console) {
    std::vector<Row> rows;
    for (const std::string& text : options.all("row")) {
        const std::size_t equals = text.rfind('=');  // the last one: a name may contain others
        if (equals == std::string::npos) {
            throw UsageError("option --row: " + text::quoted(text) + " is not of the form NAME=AMOUNT");
        }
        const Limits limits{-1'000'000'000, 1'000'000'000};
        rows.push_back({text.substr(0, equals), checked_number("row (the amount)", text.substr(equals + 1), limits)});
    }
    if (rows.empty()) rows = {{"nails, long", 12}, {"glue \"strong\"", 3}};

    const std::string format = options.given("format") ? options.text("format") : "";
    if (options.given("format") && format != "text" && format != "csv") {
        throw InputError("unknown format " + text::quoted(format) + "; known are text, csv");
    }
    if (format != "csv") TextReport(console.out).write(rows);
    if (format.empty()) console.out << '\n';
    if (format != "text") CsvReport(console.out).write(rows);
}

}  // namespace patterns::template_method
