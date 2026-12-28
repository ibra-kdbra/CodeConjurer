#pragma once

#include <cstdint>
#include <fstream>
#include <ostream>
#include <string>

#include "verlet/scene.hpp"

namespace verlet::apps {

/// The shortest text that gives the same bits when it is read again. Independent of the locale.
std::string number_text(double value);

/// Rounded to a number of digits after the point, for people. Independent of the locale.
std::string rounded_text(double value, int digits);

/// 16 hexadecimal digits.
std::string checksum_text(std::uint64_t checksum);

/// A file for writing, or standard output for the name "-". Every failure throws std::runtime_error.
class OutputFile {
public:
    explicit OutputFile(const std::string& name);

    std::ostream& stream();
    bool is_standard_output() const { return name_ == "-"; }

    /// Closes the file. Must be called after the last output: a full disk is often only noticed here.
    void finish();

private:
    std::string name_;
    std::ofstream file_;
};

void write_state(std::ostream& out, const World& world);  ///< CSV id,x,y,vx,vy

void write_stats_header(std::ostream& out);
void write_stats_row(std::ostream& out, const World& world);

/// The summary for people.
void write_report(std::ostream& out, const Scene& scene, unsigned threads);

/// One sentence if discs were so fast that they may have flown through each other, otherwise nothing.
std::string speed_warning(const World& world);

}  // namespace verlet::apps
