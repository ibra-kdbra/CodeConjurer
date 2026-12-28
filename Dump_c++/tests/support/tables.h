// Reads what the program writes for `vtables`, for tests that compare the tables of several files.
#pragma once

#include <map>
#include <string>
#include <vector>

namespace abidump::test {

/// The lines below each heading, by heading. The order of the tables in a file is the choice of the compiler.
using Tables = std::map<std::string, std::vector<std::string>>;

Tables tables_in(const std::string& output);

/// Runs `vtables --ids` and checks that the program succeeds. Tables of the C++ runtime are left out.
Tables tables_of_file(const std::string& path);

std::string to_text(const Tables& tables);

/// Changes `from` to `to` in all lines.
void replace_in(Tables& tables, const std::string& from, const std::string& to);

std::vector<std::string> split_lines(const std::string& text);

}  // namespace abidump::test
