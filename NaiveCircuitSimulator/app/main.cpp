#include <algorithm>
#include <complex>
#include <cstdio>
#include <exception>
#include <memory>
#include <string>
#include <vector>

#include "files.hpp"
#include "nodewise/netlist.hpp"
#include "nodewise/simulate.hpp"
#include "nodewise/version.hpp"
#include "options.hpp"
#include "report.hpp"

namespace {

using nodewise::AcSweep;
using nodewise::Analysis;
using nodewise::Circuit;
using nodewise::Column;
using nodewise::Quantity;

enum ExitCode { success = 0, no_solution = 1, wrong_usage = 2, wrong_netlist = 3, file_failure = 4 };

void say(const std::string& text) { std::fprintf(stderr, "%s\n", text.c_str()); }

int code_for(const nodewise::Error& error) { return nodewise::is_circuit_fault(error.kind()) ? no_solution : wrong_netlist; }

const char* type_of(const Analysis& analysis) {
    constexpr const char* names[] = {"op", "dc", "ac", "tran"};
    return names[analysis.index()];
}

// The outputs that make sense in an ac analysis: the product of two amplitudes is not the amplitude of the power.
std::vector<Quantity> without_power(std::vector<Quantity> outputs) {
    std::vector<Quantity> kept;
    for (Quantity& quantity : outputs) {
        if (quantity.kind != Quantity::Kind::power) kept.push_back(std::move(quantity));
    }
    return kept;
}

class Session {
public:
    Session(const app::Options& options, const Circuit& circuit, app::Report& report)
        : options_(options), circuit_(circuit), report_(report) {}

    void run(const Analysis& analysis) {
        std::visit([this](const auto& request) { calculate(request); }, analysis);
    }

private:
    nodewise::Receiver receiver(const char* type) {
        return {[this, type](const std::vector<Column>& columns) { report_.begin_table(type, columns); },
                [this](const std::vector<double>& values) { report_.row(values); }};
    }

    void calculate(const nodewise::OperatingPointRequest&) {
        const nodewise::OperatingPoint point = nodewise::operating_point(circuit_);
        if (circuit_.outputs().empty()) {
            report_.operating_point(point);
            return;
        }
        std::vector<Column> columns;
        std::vector<double> values;
        for (const Quantity& quantity : circuit_.outputs()) {
            constexpr const char* units[] = {"V", "A", "W"};
            columns.push_back({quantity.text(), units[static_cast<int>(quantity.kind)]});
            values.push_back(point.value(quantity));
        }
        report_.begin_table("op", columns);
        report_.row(values);
        report_.end_table();
    }

    void calculate(const nodewise::DcSweep& sweep) {
        nodewise::dc_sweep(circuit_, sweep, circuit_.outputs(), receiver("dc"), options_.run_limits);
        report_.end_table();
    }

    void calculate(const nodewise::TransientRun& run) {
        nodewise::transient(circuit_, run, circuit_.outputs(), receiver("tran"), options_.run_limits);
        report_.end_table();
    }

    void calculate(const AcSweep& sweep) {
        nodewise::AcReceiver receiver;
        receiver.begin = [this](const std::vector<Column>& columns) {
            std::vector<Column> all = {columns[0]};
            for (std::size_t i = 1; i < columns.size(); ++i) {
                all.push_back({"mag(" + columns[i].name + ")", columns[i].unit});
                all.push_back({"db(" + columns[i].name + ")", "dB"});
                all.push_back({"phase(" + columns[i].name + ")", "deg"});
            }
            report_.begin_table("ac", all);
        };
        receiver.row = [this](const std::vector<std::complex<double>>& values) {
            row_.assign(1, values[0].real());
            for (std::size_t i = 1; i < values.size(); ++i)
                row_.insert(row_.end(), {std::abs(values[i]), nodewise::decibel(values[i]), nodewise::phase_degrees(values[i])});
            report_.row(row_);
        };
        nodewise::ac_sweep(circuit_, sweep, without_power(circuit_.outputs()), receiver, options_.run_limits);
        report_.end_table();
    }

    const app::Options& options_;
    const Circuit& circuit_;
    app::Report& report_;
    std::vector<double> row_;
};

std::string count(std::size_t number, const std::string& what) {
    return std::to_string(number) + " " + what + (number == 1 ? "" : "s");
}

int run(const app::Options& options) {
    if (options.task == app::Task::help || options.task == app::Task::version) {
        app::Output output("");
        output.write(options.task == app::Task::help ? app::usage_text : "nodewise " + std::string(nodewise::version) + "\n");
        output.finish();
        return success;
    }

    const std::string name = options.input == "-" ? "<stdin>" : options.input;
    const nodewise::ReadResult read =
        nodewise::read_netlist(app::read_input(options.input, options.read_limits.bytes), options.read_limits);
    std::vector<std::string> warnings;
    for (const nodewise::Message& message : read.messages) {
        if (message.is_warning) {
            const std::string where = message.line > 0 ? "line " + std::to_string(message.line) + ": " : "";
            warnings.push_back(where + message.text);
        }
        if (!message.is_warning || !options.quiet) say(nodewise::format_message(message, name));
    }
    if (read.omitted_errors > 0) say(name + ": error: " + count(read.omitted_errors, "more error") + " not shown");
    if (read.omitted_warnings > 0 && !options.quiet)
        say(name + ": warning: " + count(read.omitted_warnings, "more warning") + " not shown");
    if (!read.circuit) return wrong_netlist;
    const Circuit& circuit = *read.circuit;

    std::vector<Analysis> analyses;
    if (options.operating_point || circuit.analyses().empty()) analyses.emplace_back(nodewise::OperatingPointRequest{});
    analyses.insert(analyses.end(), circuit.analyses().begin(), circuit.analyses().end());

    if (options.task == app::Task::check) {
        for (const Analysis& analysis : analyses) nodewise::check_structure(circuit, analysis);
        app::Output output(options.output);
        output.write(name + ": no errors, " + count(circuit.parts().size(), "part") + ", " +
                     count(circuit.node_count(), "node") + "\n");
        output.finish();
        return success;
    }

    const bool has_ac = std::any_of(analyses.begin(), analyses.end(),
                                    [](const Analysis& analysis) { return std::holds_alternative<AcSweep>(analysis); });
    if (has_ac && without_power(circuit.outputs()).size() < circuit.outputs().size()) {
        warnings.emplace_back("p() is left out of the ac analysis, where it is not defined");
        if (!options.quiet) say(name + ": warning: " + warnings.back());
    }

    app::Output output(options.output);
    const std::unique_ptr<app::Report> report = app::Report::make(options.format, output, options.precision);
    report->begin(circuit.title(), warnings);
    Session session(options, circuit, *report);
    for (const Analysis& analysis : analyses) {
        try {
            session.run(analysis);
        } catch (const nodewise::Error& error) {
            const std::string text = "." + std::string(type_of(analysis)) + ": " + error.what();
            // The results so far are of use on the screen or in a pipe; a file appears only after success.
            if (options.output.empty()) {
                report->end_with_error(text);
                output.finish();
            }
            say(name + ": error: " + text);
            return code_for(error);
        }
    }
    report->end();
    output.finish();
    return success;
}

}  // namespace

int main(int argc, char** argv) {
    app::install_signal_handlers();
    std::string input = "nodewise";
    try {
        const app::Options options = app::parse_options(std::vector<std::string>(argv + (argc > 0 ? 1 : 0), argv + argc));
        if (!options.input.empty()) input = options.input == "-" ? "<stdin>" : options.input;
        return run(options);
    } catch (const app::UsageError& error) {
        say("nodewise: error: " + std::string(error.what()));
        say("Try 'nodewise --help'.");
        return wrong_usage;
    } catch (const app::FileError& error) {
        say("nodewise: error: " + std::string(error.what()));
        return file_failure;
    } catch (const nodewise::Error& error) {
        say(input + ": error: " + error.what());
        return code_for(error);
    } catch (const std::exception& error) {
        say("nodewise: error: " + std::string(error.what()));
        return no_solution;
    }
}
