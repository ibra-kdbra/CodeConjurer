// The commands as functions, so that a test can call them.
#pragma once

#include <string>
#include <vector>

#include "tools/files.hpp"

namespace fm {

// bnk2mml, ibk2mml, bnk2opl, ibk2opl, bnk2sbi, ibk2sbi, csvtowjini, opndumper, fmdemo
const std::vector<std::string>& toolNames();

// Returns the exit status: 0 done, 1 a file is wrong, 2 the command line is wrong,
// 3 something would be lost and --strict is given. Never throws.
int runTool(const std::string& name, const std::vector<std::string>& arguments, Streams streams);

} // namespace fm
