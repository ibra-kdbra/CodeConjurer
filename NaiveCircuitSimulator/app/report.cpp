#include "report.hpp"

#include <algorithm>
#include <cmath>
#include <string_view>

#include "nodewise/quantity.hpp"

namespace app {

using nodewise::Column;
using nodewise::NodeResult;
using nodewise::OperatingPoint;
using nodewise::PartResult;

namespace {

// Empty for a value that does not exist: the decibels of an amplitude of 0. Everything else has to be a number.
std::string plain(double value, std::string_view unit, int precision) {
    if (!std::isfinite(value)) {
        if (unit == "dB") return "";
        throw nodewise::Error(nodewise::ErrorKind::overflow, "a result is too large for a floating point number");
    }
    std::string text = nodewise::format_plain(value, precision);
    // The phase is above -180 degrees, and rounding shall not change that.
    if (unit == "deg" && text == "-180") return "180";
    return text;
}

// The columns of an operating point as a table with a single row.
struct WidePoint {
    std::vector<Column> columns;
    std::vector<double> values;

    explicit WidePoint(const OperatingPoint& point) {
        const auto add = [this](std::string name, const char* unit, double value) {
            columns.push_back({std::move(name), unit});
            values.push_back(value);
        };
        for (const NodeResult& node : point.nodes()) add("v(" + node.name + ")", "V", node.voltage);
        for (const PartResult& part : point.parts()) {
            add("i(" + part.name + ")", "A", part.current);
            add("p(" + part.name + ")", "W", part.power);
        }
    }
};

class TextReport : public Report {
public:
    TextReport(Output& output, int precision) : output_(output), precision_(precision) {}

    void begin(const std::string& title, const std::vector<std::string>&) override {
        if (title.empty()) return;
        output_.write(title + "\n");
        separate_ = true;
    }

    void operating_point(const OperatingPoint& point) override {
        heading("operating point");
        std::vector<std::vector<std::string>> nodes = {{"node", "voltage"}};
        for (const NodeResult& node : point.nodes()) nodes.push_back({node.name, cell(node.voltage, "V")});
        std::vector<std::vector<std::string>> parts = {{"part", "voltage", "current", "power"}};
        for (const PartResult& part : point.parts())
            parts.push_back({part.name, cell(part.voltage, "V"), cell(part.current, "A"), cell(part.power, "W")});
        std::size_t first = 0;
        for (const auto* table : {&nodes, &parts}) {
            for (const auto& line : *table) first = std::max(first, line[0].size());
        }
        if (nodes.size() > 1) {
            write_aligned(nodes, first);
            output_.write("\n");
        }
        write_aligned(parts, first);
        output_.write("\npower: " + cell(point.delivered_power(), "W") + " delivered, " +
                      cell(point.absorbed_power(), "W") + " absorbed\n");
    }

    void begin_table(const std::string& type, const std::vector<Column>& columns) override {
        heading(type == "op" ? "operating point" : type == "dc" ? "dc sweep" : type == "ac" ? "ac analysis" : "transient analysis");
        columns_ = columns;
        std::string line;
        for (const Column& column : columns) append(line, column.name, width_of(column));
        output_.write(line + "\n");
    }

    void row(const std::vector<double>& values) override {
        std::string line;
        for (std::size_t i = 0; i < values.size(); ++i) append(line, cell(values[i], columns_[i].unit), width_of(columns_[i]));
        output_.write(line + "\n");
    }

    void end_table() override {}
    void end() override {}
    void end_with_error(const std::string&) override {}

private:
    void heading(const std::string& text) {
        output_.write((separate_ ? "\n" : "") + text + "\n");
        separate_ = true;
    }

    std::string cell(double value, std::string_view unit) const {
        const std::string text = plain(value, unit, precision_);
        if (text.empty()) return "-";
        if (unit == "dB" || unit == "deg") return text + " " + std::string(unit);
        return nodewise::format_engineering(value, unit, precision_);
    }

    std::size_t width_of(const Column& column) const {
        return std::max(column.name.size(), static_cast<std::size_t>(precision_) + 8);
    }

    static void append(std::string& line, const std::string& text, std::size_t width) {
        if (!line.empty()) line += "  ";
        if (text.size() < width) line.append(width - text.size(), ' ');
        line += text;
    }

    // The first column to the left, numbers to the right.
    void write_aligned(const std::vector<std::vector<std::string>>& lines, std::size_t first) {
        for (const auto& cells : lines) {
            std::string line = cells[0] + std::string(first - cells[0].size(), ' ');
            for (std::size_t i = 1; i < cells.size(); ++i) append(line, cells[i], static_cast<std::size_t>(precision_) + 8);
            output_.write(line + "\n");
        }
    }

    Output& output_;
    int precision_;
    bool separate_ = false;
    std::vector<Column> columns_;
};

class CsvReport : public Report {
public:
    CsvReport(Output& output, int precision) : output_(output), precision_(precision) {}

    void begin(const std::string&, const std::vector<std::string>&) override {}

    void operating_point(const OperatingPoint& point) override {
        const WidePoint wide(point);
        begin_table("op", wide.columns);
        row(wide.values);
    }

    void begin_table(const std::string&, const std::vector<Column>& columns) override {
        if (separate_) output_.write("\n");
        separate_ = true;
        columns_ = columns;
        std::string line;
        for (const Column& column : columns) {
            if (!line.empty()) line += ',';
            // v(a,b) contains a comma. Names never contain quotes.
            const bool quote = column.name.find(',') != std::string::npos;
            line += quote ? "\"" + column.name + "\"" : column.name;
        }
        output_.write(line + "\n");
    }

    void row(const std::vector<double>& values) override {
        std::string line;
        for (std::size_t i = 0; i < values.size(); ++i) line += (i > 0 ? "," : "") + plain(values[i], columns_[i].unit, precision_);
        output_.write(line + "\n");
    }

    void end_table() override {}
    void end() override {}
    void end_with_error(const std::string&) override {}

private:
    Output& output_;
    int precision_;
    bool separate_ = false;
    std::vector<Column> columns_;
};

class JsonReport : public Report {
public:
    JsonReport(Output& output, int precision) : output_(output), precision_(precision) {}

    void begin(const std::string& title, const std::vector<std::string>& warnings) override {
        output_.write("{\n\"title\": " + quoted(title) + ",\n\"warnings\": [");
        for (std::size_t i = 0; i < warnings.size(); ++i) output_.write((i > 0 ? ", " : "") + quoted(warnings[i]));
        output_.write("],\n\"analyses\": [");
    }

    void operating_point(const OperatingPoint& point) override {
        const WidePoint wide(point);
        begin_table("op", wide.columns);
        row(wide.values);
        output_.write("],\n \"parts\": [");
        bool first = true;
        for (const PartResult& part : point.parts()) {
            output_.write(first ? "\n  " : ",\n  ");
            first = false;
            output_.write("{\"name\": " + quoted(part.name) + ", \"voltage\": " + number(part.voltage, "V") +
                          ", \"current\": " + number(part.current, "A") + ", \"power\": " + number(part.power, "W") + "}");
        }
        output_.write("],\n \"power\": {\"delivered\": " + number(point.delivered_power(), "W") +
                      ", \"absorbed\": " + number(point.absorbed_power(), "W") + "}}");
        in_table_ = false;
    }

    void begin_table(const std::string& type, const std::vector<Column>& columns) override {
        columns_ = columns;
        std::string names;
        std::string units;
        for (const Column& column : columns) {
            const char* comma = names.empty() ? "" : ", ";
            names += comma + quoted(column.name);
            units += comma + quoted(column.unit);
        }
        output_.write(std::string(any_table_ ? "," : "") + "\n{\"type\": " + quoted(type) + ",\n \"columns\": [" + names +
                      "],\n \"units\": [" + units + "],\n \"rows\": [");
        any_table_ = true;
        in_table_ = true;
        any_row_ = false;
    }

    void row(const std::vector<double>& values) override {
        std::string line = any_row_ ? ",\n  [" : "\n  [";
        any_row_ = true;
        for (std::size_t i = 0; i < values.size(); ++i) line += (i > 0 ? ", " : "") + number(values[i], columns_[i].unit);
        output_.write(line + "]");
    }

    void end_table() override {
        output_.write("]}");
        in_table_ = false;
    }

    void end() override { output_.write("\n]\n}\n"); }

    void end_with_error(const std::string& text) override {
        if (in_table_) end_table();
        output_.write("\n],\n\"error\": " + quoted(text) + "\n}\n");
    }

private:
    std::string number(double value, std::string_view unit) const {
        const std::string text = plain(value, unit, precision_);
        return text.empty() ? "null" : text;
    }

    static std::string quoted(const std::string& text) {
        std::string out = "\"";
        for (const char c : text) {
            if (c == '"' || c == '\\') out += '\\';
            out += c;  // the library lets no control characters into titles, names and messages
        }
        return out + "\"";
    }

    Output& output_;
    int precision_;
    bool any_table_ = false;
    bool in_table_ = false;
    bool any_row_ = false;
    std::vector<Column> columns_;
};

}  // namespace

std::unique_ptr<Report> Report::make(Format format, Output& output, int precision) {
    switch (format) {
        case Format::csv: return std::make_unique<CsvReport>(output, precision);
        case Format::json: return std::make_unique<JsonReport>(output, precision);
        case Format::text: break;
    }
    return std::make_unique<TextReport>(output, precision);
}

}  // namespace app
