#include "behavioral/lessons.hpp"
#include "behavioral/template_method.hpp"
#include "tests/support.hpp"

#include <gtest/gtest.h>

#include <limits>

namespace {

using namespace patterns::template_method;

/// Writes down its steps and fails in one of them.
class Recorder : public Report {
public:
    Recorder(std::ostream& out, std::string failing_step) : Report(out), failing_step_(std::move(failing_step)) {}
    std::string steps;

private:
    void step(const std::string& name) {
        steps += name + ' ';
        if (name == failing_step_) throw std::runtime_error(name + " failed");
    }
    void open(std::ostream&) override { step("open"); }
    void heading(std::ostream&) override { step("heading"); }
    void row(std::ostream&, const Row&) override { step("row"); }
    void total(std::ostream&, long long) override { step("total"); }
    void close(std::ostream&) override { step("close"); }

    std::string failing_step_;
};

std::string steps(const std::string& failing_step, std::string* error = nullptr) {
    std::ostringstream out;
    Recorder recorder(out, failing_step);
    const std::string message =
        support::message_of<std::runtime_error>([&] { recorder.write({{"a", 1}, {"b", 2}}); });
    if (error != nullptr) *error = message;
    return recorder.steps;
}

TEST(TemplateMethodTest, StepsInTheirOrder) { EXPECT_EQ(steps(""), "open heading row row total close "); }

TEST(TemplateMethodTest, CloseRunsAfterAFailure) {
    std::string error;
    EXPECT_EQ(steps("row", &error), "open heading row close ");
    EXPECT_EQ(error, "row failed");
    EXPECT_EQ(steps("heading"), "open heading close ");
    EXPECT_EQ(steps("total"), "open heading row row total close ");
    EXPECT_EQ(steps("open"), "open ");  // nothing has been opened
    EXPECT_EQ(steps("close", &error), "open heading row row total close ");
    EXPECT_EQ(error, "close failed");
}

TEST(TemplateMethodTest, Csv) {
    std::ostringstream out;
    CsvReport(out).write({{"nails, long", 12}, {"glue \"strong\"", 3}});
    EXPECT_EQ(out.str(), "name,amount\n\"nails, long\",12\n\"glue \"\"strong\"\"\",3\ntotal,15\n");
    EXPECT_EQ(csv_field("plain"), "plain");
    EXPECT_EQ(csv_field("two\nlines"), "\"two\nlines\"");
    EXPECT_EQ(csv_field("a\rb"), "\"a\rb\"");
    EXPECT_EQ(csv_field(""), "");
}

TEST(TemplateMethodTest, NoRows) {
    std::ostringstream out;
    CsvReport(out).write({});
    EXPECT_EQ(out.str(), "name,amount\ntotal,0\n");
}

TEST(TemplateMethodTest, TooLargeTotals) {
    std::ostringstream out;
    CsvReport report(out);
    const long long largest = std::numeric_limits<long long>::max();
    EXPECT_THROW(report.write({{"a", largest}, {"b", 1}}), std::overflow_error);
    EXPECT_THROW(report.write({{"a", -largest}, {"b", -2}}), std::overflow_error);
    EXPECT_NO_THROW(report.write({{"a", largest}, {"b", -1}, {"c", 1}}));
}

TEST(TemplateMethodTest, Options) {
    const patterns::Catalogue catalogue = {patterns::behavioral_lessons()};
    const auto run = [&](std::vector<std::string> arguments) {
        arguments.insert(arguments.begin(), {"run", "template-method"});
        return support::run(catalogue, arguments);
    };
    EXPECT_EQ(run({"--format", "csv", "--row", "a=b=5", "--row", "c=-7"}).out, "name,amount\na=b,5\nc,-7\ntotal,-2\n");
    EXPECT_EQ(run({"--format", "pdf"}).status, 1);
    EXPECT_EQ(run({"--format", ""}).status, 1);
    EXPECT_EQ(run({"--row", "a"}).status, 2);
    EXPECT_EQ(run({"--row", "a"}).err, "patterns: option --row: \"a\" is not of the form NAME=AMOUNT\n");
    EXPECT_EQ(run({"--row", "a=5x"}).status, 2);
}

}  // namespace
