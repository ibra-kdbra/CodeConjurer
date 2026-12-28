#pragma once

#include "common/lesson.hpp"

#include <iosfwd>
#include <memory>
#include <string>
#include <vector>

/// Template Method: every report is written in the same five steps; the formats only fill them in.
namespace patterns::template_method {

struct Row {
    std::string name;
    long long amount;
};

/// Role: abstract class.
class Report {
public:
    explicit Report(std::ostream& out) : out_(out) {}
    virtual ~Report() = default;
    Report(const Report&) = delete;
    Report& operator=(const Report&) = delete;

    /// Role: template method. Not virtual: no format can leave out a step or change the order.
    /// If a step after open() throws, close() still runs and the exception goes on to the caller.
    /// Throws std::overflow_error if the total does not fit.
    void write(const std::vector<Row>& rows);

private:
    // The steps are private: a format defines them but only write() calls them.
    virtual void open(std::ostream&) {}  // a hook: may be left as it is
    virtual void heading(std::ostream& out) = 0;
    virtual void row(std::ostream& out, const Row& row) = 0;
    virtual void total(std::ostream& out, long long sum) = 0;
    virtual void close(std::ostream&) {}  // a hook as well

    std::ostream& out_;
};

/// Role: concrete class. For people.
class TextReport : public Report {
public:
    using Report::Report;

private:
    void open(std::ostream& out) override;
    void heading(std::ostream& out) override;
    void row(std::ostream& out, const Row& row) override;
    void total(std::ostream& out, long long sum) override;
    void close(std::ostream& out) override;
};

/// Role: concrete class. For other programs; needs no opening and no closing.
class CsvReport : public Report {
public:
    using Report::Report;

private:
    void heading(std::ostream& out) override;
    void row(std::ostream& out, const Row& row) override;
    void total(std::ostream& out, long long sum) override;
};

/// The text as a CSV field: in quotation marks if it contains a comma, a quotation mark or a line end.
std::string csv_field(const std::string& text);

std::vector<Option> options();
void run(const Options& options, Console& console);

}  // namespace patterns::template_method
