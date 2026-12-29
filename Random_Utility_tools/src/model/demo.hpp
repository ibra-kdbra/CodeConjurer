// Own instruments and tables, to try the tools without having old files.
#pragma once

#include <string>

#include "model/instrument.hpp"

namespace fm {

// Ten records: seven melodic ones, of which one is free, and three percussive ones.
Bank demoBank();
// Three instruments in the form of the PC-98 driver.
std::string demoPc98();
// A table with the names of the columns.
std::string demoTable();

} // namespace fm
