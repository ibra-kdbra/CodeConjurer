#pragma once

#include <fstream>
#include <optional>
#include <ostream>
#include <string>

#include "kfs/simulation.hpp"

namespace kfs::apps {

/// The shortest text that gives the same bits when it is read again. Independent of the locale.
std::string number_text(double value);

/// Rounded to a number of digits after the point, for people. "-" for no value. Independent of the locale.
std::string rounded_text(std::optional<double> value, int digits);

/// `text` with spaces in front, at least `width` characters long.
std::string right(const std::string& text, std::size_t width);
/// The same with spaces behind.
std::string left(const std::string& text, std::size_t width);

/// A file for writing, or standard output for the name "-". Every failure throws std::runtime_error.
class OutputFile {
public:
    explicit OutputFile(const std::string& name);

    std::ostream& stream();

    /// Throws if anything could not be written so far.
    void check();

    /// Must be called after the last output: a full disk is often only noticed here.
    void finish();

private:
    std::string name_;
    std::ofstream file_;
};

void write_step_header(std::ostream& out);
void write_step(std::ostream& out, const StepRecord& step);

void write_measurement_header(std::ostream& out);
void write_measurement(std::ostream& out, const MeasurementRecord& measurement);

/// The summary of one run for people.
void write_report(std::ostream& out, const Simulation& simulation);

}  // namespace kfs::apps
