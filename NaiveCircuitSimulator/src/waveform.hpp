#pragma once

#include "nodewise/circuit.hpp"

namespace nodewise::detail {

// `print_step` replaces the times that are 0 in a pulse or an exponential.
double value_at(const Waveform& waveform, double time, double print_step);

// The value at which a source stands still: the dc value, else that of the waveform at time 0, else 0.
double rest_value(const Source& source);
// The value during a transient analysis: that of the waveform if there is one, else the dc value.
double running_value(const Source& source, double time, double print_step);

// The slope during a transient analysis, just after `time` if that is a corner.
double running_slope(const Source& source, double time, double print_step);

// The earliest time from `from` on at which the waveform has a corner; infinity when there is none.
double next_corner(const Waveform& waveform, double from, double print_step);

// The longest step that still follows the curved parts of the waveform closely; infinity when it is made of lines.
double longest_smooth_step(const Waveform& waveform, double time, double print_step);

// About how many steps the waveform forces upon an analysis of this duration.
double forced_steps(const Waveform& waveform, double duration);

}  // namespace nodewise::detail
