// Reading and writing banks of OPL instruments.
#pragma once

#include <string>

#include "model/instrument.hpp"
#include "model/report.hpp"

namespace fm {

// AdLib bank, .BNK: a header, a list of names and the instruments, connected by numbers.
// Throws FormatError. All records are returned; those that are free have used == false.
// Values above their range are cut to their bits. The functions that write an instrument in
// another format report that.
Bank readBnk(const std::string& data, Report& report);
std::string writeBnk(const Bank& bank);

// Creative bank, .IBK: always 128 instruments. Names are cut to 8 characters.
Bank readIbk(const std::string& data, Report& report);
std::string writeIbk(const Bank& bank);

} // namespace fm
