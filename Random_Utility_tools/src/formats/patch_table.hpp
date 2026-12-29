// A table of patch names (.csv) and the list of patches for a MIDI sequencer made from it.
#pragma once

#include <string>
#include <vector>

#include "model/report.hpp"

namespace fm {

struct Patch {
    int program = 0;
    std::string name;
    int line = 0; // in the table
};
struct PatchBank {
    int msb = 0;
    int lsb = 0;
    std::vector<Patch> patches;
};
// All rows with the same type and bank.
struct PatchSet {
    std::string type;
    std::string bank;
    std::vector<PatchBank> banks;
};

struct TableSummary {
    int rows = 0; // that were used
    int bad = 0;  // that were left out
};

// `text` is UTF-8. Everything stands in the order of its first appearance. With `skipBad`, rows
// that cannot be used are left out and reported; otherwise they throw FormatError.
std::vector<PatchSet> readPatchTable(const std::string& text, bool skipBad, Report& report, TableSummary& summary);

// `prefix` stands in front of the names of the sets.
std::string writePatchList(const std::vector<PatchSet>& sets, const std::string& prefix);

} // namespace fm
