// Files that hold the registers of an OPL chip.
#pragma once

#include <string>

#include "model/instrument.hpp"
#include "model/report.hpp"

namespace fm {

// Bank of the OPL3 MIDI drivers for Windows, .OP3: 28 bytes for each instrument, no header.
std::string writeOp3(const Bank& bank, Report& report);

// The same data as two arrays of C. `title` is the name of the source. The numbers in the
// table of the percussion begin with `first`. Throws FormatError if the bank is empty.
std::string writeOplHeader(const Bank& bank, const std::string& title, int first, Report& report);

// One Sound Blaster instrument, .SBI: 52 bytes.
std::string writeSbi(const Instrument& instrument, Report& report);

} // namespace fm
