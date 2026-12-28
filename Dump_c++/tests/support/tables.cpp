#include "tables.h"

#include <gtest/gtest.h>

#include <sstream>

#include "process.h"

namespace abidump::test {

std::vector<std::string> split_lines(const std::string& text) {
    std::vector<std::string> lines;
    std::istringstream in(text);
    for (std::string line; std::getline(in, line);) lines.push_back(line);
    return lines;
}

Tables tables_in(const std::string& output) {
    Tables tables;
    std::string heading;
    for (const std::string& line : split_lines(output)) {
        if (line.rfind(' ', 0) != 0) {
            heading = line;
            EXPECT_EQ(tables.count(heading), 0u) << heading << " appears twice";
            tables[heading];
        } else {
            tables[heading].push_back(line);
        }
    }
    return tables;
}

Tables tables_of_file(const std::string& path) {
    const RunResult result = run_program({path, "vtables", "--ids"});
    EXPECT_EQ(result.status, 0) << path << "\n" << result.err;
    Tables tables = tables_in(result.out);
    for (auto it = tables.begin(); it != tables.end();) {
        const bool runtime = it->first.rfind("VTable for std::", 0) == 0 || it->first.rfind("VTable for __", 0) == 0;
        it = runtime ? tables.erase(it) : std::next(it);
    }
    return tables;
}

std::string to_text(const Tables& tables) {
    std::string text;
    for (const auto& [heading, lines] : tables) {
        text += heading + "\n";
        for (const std::string& line : lines) text += line + "\n";
    }
    return text;
}

void replace_in(Tables& tables, const std::string& from, const std::string& to) {
    for (auto& [heading, lines] : tables) {
        for (std::string& line : lines) {
            const std::size_t place = line.find(from);
            if (place != std::string::npos) line.replace(place, from.size(), to);
        }
    }
}

}  // namespace abidump::test
