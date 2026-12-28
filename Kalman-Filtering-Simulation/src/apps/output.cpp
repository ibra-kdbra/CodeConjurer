#include "output.hpp"

#include <array>
#include <charconv>
#include <iostream>
#include <stdexcept>
#include <system_error>

#include "kfs/angle.hpp"

namespace kfs::apps {
namespace {

/// Times are multiples of steps and sample intervals. Nine digits hide that 3 * 0.1 is not exactly 0.3.
std::string time_text(double seconds) {
    std::string text = rounded_text(seconds, 9);
    text.erase(text.find_last_not_of('0') + 1);
    if (text.back() == '.') text.pop_back();
    return text;
}

std::string degrees_text(double radians) { return number_text(to_degrees(radians)); }

/// The conversion to degrees may round the smallest possible heading to -180, which means 180.
std::string heading_text(double radians) {
    const double degrees = to_degrees(radians);
    return number_text(degrees <= -180.0 || degrees > 180.0 ? 180.0 : degrees);
}

std::string rounded_degrees(std::optional<double> radians, int digits) {
    return rounded_text(radians ? std::optional<double>(to_degrees(*radians)) : std::nullopt, digits);
}

std::string count_text(std::size_t count, std::size_t width) { return right(std::to_string(count), width); }

void write_counts(std::ostream& out, const char* name, const SensorCounts& counts) {
    const std::optional<double> nis = counts.nis.value();
    const std::size_t other =
        counts.starting + counts.unassigned + counts.unknown + counts.too_close + counts.ignored;
    out << left(name, 10) << count_text(counts.taken, 9) << count_text(counts.used, 9)
        << count_text(counts.rejected, 9) << count_text(other, 9) << count_text(counts.faulty, 9)
        << count_text(counts.faulty_used, 9) << right(nis ? rounded_text(nis, 2) + " (2)" : "-", 17) << '\n';
}

}  // namespace

std::string number_text(double value) {
    std::array<char, 40> text;
    const auto result = std::to_chars(text.data(), text.data() + text.size(), value);
    return {text.data(), result.ptr};
}

std::string rounded_text(std::optional<double> value, int digits) {
    if (!value) return "-";
    std::array<char, 400> text;  // enough for the largest double written out in full
    const auto result =
        std::to_chars(text.data(), text.data() + text.size(), *value, std::chars_format::fixed, digits);
    if (result.ec != std::errc()) return number_text(*value);
    std::string rounded(text.data(), result.ptr);
    // "-0.00" would look like a mistake.
    if (rounded[0] == '-' && rounded.find_first_not_of("-0.") == std::string::npos) rounded.erase(0, 1);
    return rounded;
}

std::string right(const std::string& text, std::size_t width) {
    return text.size() < width ? std::string(width - text.size(), ' ') + text : text;
}

std::string left(const std::string& text, std::size_t width) {
    return text.size() < width ? text + std::string(width - text.size(), ' ') : text;
}

OutputFile::OutputFile(const std::string& name) : name_(name) {
    if (name == "-") return;
    file_.open(name, std::ios::binary | std::ios::trunc);
    if (!file_) throw std::runtime_error("cannot write to '" + name + "'");
}

std::ostream& OutputFile::stream() {
    if (name_ == "-") return std::cout;
    return file_;
}

void OutputFile::check() {
    if (!stream()) {
        throw std::runtime_error(name_ == "-" ? "cannot write to standard output" : "cannot write to '" + name_ + "'");
    }
}

void OutputFile::finish() {
    stream().flush();
    check();
}

void write_step_header(std::ostream& out) {
    out << "t,true_x,true_y,true_heading_deg,true_speed,true_gyro_offset_deg_s,"
           "est_x,est_y,est_heading_deg,est_speed,est_gyro_offset_deg_s,"
           "sd_x,sd_y,sd_heading_deg,sd_speed,sd_gyro_offset_deg_s,nees\n";
}

void write_step(std::ostream& out, const StepRecord& step) {
    const VehicleState& t = step.truth;
    out << time_text(step.time) << ',' << number_text(t.x) << ',' << number_text(t.y) << ',' << heading_text(t.heading)
        << ',' << number_text(t.speed) << ',' << degrees_text(step.gyro_offset);
    if (!step.estimate) {
        out << ",,,,,,,,,,,\n";
        return;
    }
    const Estimate& e = *step.estimate;
    out << ',' << number_text(e.x) << ',' << number_text(e.y) << ',' << (e.heading ? heading_text(*e.heading) : "")
        << ',' << number_text(e.speed) << ',' << (e.gyro_offset ? degrees_text(*e.gyro_offset) : "") << ','
        << number_text(e.sd_x) << ',' << number_text(e.sd_y) << ',' << (e.sd_heading ? degrees_text(*e.sd_heading) : "")
        << ',' << number_text(e.sd_speed) << ',' << (e.sd_gyro_offset ? degrees_text(*e.sd_gyro_offset) : "") << ','
        << (step.nees ? number_text(*step.nees) : "") << '\n';
}

void write_measurement_header(std::ostream& out) {
    out << "t,sensor,value_1,value_2,true_beacon,assigned_beacon,nis,verdict,accepted,faulty\n";
}

void write_measurement(std::ostream& out, const MeasurementRecord& m) {
    out << time_text(m.time) << ',';
    switch (m.sensor) {
        case Sensor::gyro: out << "gyro," << degrees_text(m.first) << ",,,"; break;
        case Sensor::gps: out << "gps," << number_text(m.first) << ',' << number_text(m.second) << ",,"; break;
        case Sensor::scanner:
            out << "beacon," << number_text(m.first) << ',' << degrees_text(m.second) << ','
                << std::to_string(m.true_beacon) << ',';
            if (m.judgement.beacon != 0) out << std::to_string(m.judgement.beacon);
            break;
    }
    out << ',' << (m.judgement.nis ? number_text(*m.judgement.nis) : "") << ',' << name_of(m.judgement.verdict) << ','
        << (m.judgement.verdict == Verdict::used ? '1' : '0') << ',' << (m.faulty ? '1' : '0') << '\n';
}

void write_report(std::ostream& out, const Simulation& simulation) {
    const Scenario& scenario = simulation.scenario();
    const Statistics& s = simulation.statistics();
    out << "scenario      " << scenario.name << '\n'
        << "filter        " << name_of(simulation.options().filter) << (simulation.options().gate ? "" : ", no gate")
        << ", seed " << std::to_string(simulation.options().seed) << '\n'
        << "run           " << std::to_string(s.steps) << " steps of " << number_text(scenario.step_s) << " s";
    if (simulation.options().statistics_from > 0.0) {
        out << ", errors counted from " << number_text(simulation.options().statistics_from) << " s";
    }
    out << "\nestimate      ";
    if (s.first_estimate_time) {
        out << "first after " << time_text(*s.first_estimate_time) << " s, "
            << std::to_string(s.restarts) << (s.restarts == 1 ? " restart\n" : " restarts\n");
    } else {
        out << "none\n";
    }
    if (s.steps_with_estimate > 0) {
        out << "position      RMSE " << rounded_text(s.position_rmse(), 2) << " m (x "
            << rounded_text(s.square_x.root(), 2) << ", y " << rounded_text(s.square_y.root(), 2) << "), largest error "
            << rounded_text(s.largest_position_error, 2) << " m\n"
            << "heading       RMSE " << rounded_degrees(s.square_heading.root(), 2) << " deg\n"
            << "speed         RMSE " << rounded_text(s.square_speed.root(), 2) << " m/s\n";
        if (s.final_offset_error) {
            out << "gyro offset   error at the end " << rounded_degrees(s.final_offset_error, 3) << " deg/s\n";
        }
        out << "NEES          whole state " << rounded_text(s.nees.value(), 2) << " (expected "
            << std::to_string(simulation.components()) << "), position " << rounded_text(s.position_nees.value(), 2)
            << " (expected 2)\n";
    }
    out << "\nsensor        taken     used rejected    other   faulty believed   NIS (expected)\n";
    if (scenario.gyro) write_counts(out, "gyro", s.gyro);
    if (scenario.gps) write_counts(out, "gps", s.gps);
    if (scenario.beacons) {
        write_counts(out, "beacons", s.scanner);
        out << "\nother beacon echoes: " << std::to_string(s.scanner.starting) << " before the start, "
            << std::to_string(s.scanner.unassigned) << " not assigned, " << std::to_string(s.scanner.unknown)
            << " with an unknown number, " << std::to_string(s.scanner.too_close) << " too close, "
            << std::to_string(s.scanner.ignored) << " ignored\n"
            << "wrong associations: " << std::to_string(s.wrong_beacons) << " of " << std::to_string(s.scanner.used)
            << " used\n";
    }
}

}  // namespace kfs::apps
