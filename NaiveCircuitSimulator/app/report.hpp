#pragma once

#include <memory>
#include <string>
#include <vector>

#include "files.hpp"
#include "nodewise/simulate.hpp"
#include "options.hpp"

namespace app {

// Writes results in one of the output formats, row by row as they are calculated.
class Report {
public:
    static std::unique_ptr<Report> make(Format format, Output& output, int precision);
    virtual ~Report() = default;

    virtual void begin(const std::string& title, const std::vector<std::string>& warnings) = 0;
    // The voltages of all nodes and the voltage, current and power of all parts.
    virtual void operating_point(const nodewise::OperatingPoint& point) = 0;
    // type: op, dc, ac or tran.
    virtual void begin_table(const std::string& type, const std::vector<nodewise::Column>& columns) = 0;
    virtual void row(const std::vector<double>& values) = 0;
    virtual void end_table() = 0;
    virtual void end() = 0;
    // Ends the document after a failure in the middle of it.
    virtual void end_with_error(const std::string& text) = 0;
};

}  // namespace app
