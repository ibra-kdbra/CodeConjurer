// Build tool: writes the files of some directories as string literals into a C++ source file,
// so that the finished program needs no data files.
//
// usage: embed OUTPUT (FUNCTION DIRECTORY)...
#include <algorithm>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {

std::string read_file(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    std::string content((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (!in.is_open() || in.bad()) {
        throw std::runtime_error("cannot read " + path.string());
    }
    return content;
}

void write_literal(std::ostream& out, const std::string& text) {
    out << '"';
    for (const char c : text) {
        const auto byte = static_cast<unsigned char>(c);
        if (c == '\n') {
            out << "\\n\"\n        \"";
        } else if (c == '"' || c == '\\' || c == '?') {
            out << '\\' << c;
        } else if (byte < 0x20 || byte >= 0x7f) {
            char octal[5];
            std::snprintf(octal, sizeof octal, "\\%03o", static_cast<unsigned>(byte));
            out << octal;
        } else {
            out << c;
        }
    }
    out << "\"sv";
}

void write_function(std::ostream& out, const std::string& function, const fs::path& directory) {
    std::vector<std::string> names;
    for (const auto& entry : fs::recursive_directory_iterator(directory)) {
        if (entry.is_regular_file()) {
            names.push_back(entry.path().lexically_relative(directory).generic_string());
        }
    }
    std::sort(names.begin(), names.end());

    out << "\nconst std::vector<EmbeddedFile>& " << function << "() {\n"
        << "    static const std::vector<EmbeddedFile> files = {\n";
    for (const std::string& name : names) {
        out << "        {";
        write_literal(out, name);
        out << ",\n        ";
        write_literal(out, read_file(directory / name));
        out << "},\n";
    }
    out << "    };\n    return files;\n}\n";
}

}  // namespace

int main(int argc, char* argv[]) {
    if (argc < 4 || argc % 2 != 0) {
        std::cerr << "usage: embed OUTPUT (FUNCTION DIRECTORY)...\n";
        return 2;
    }
    try {
        std::ofstream out(argv[1], std::ios::binary | std::ios::trunc);
        out << "// Written by tools/embed.cpp during the build.\n"
            << "#include \"core/embedded.hpp\"\n\n"
            << "namespace cgen {\n\nusing namespace std::string_view_literals;\n";
        for (int i = 2; i < argc; i += 2) {
            write_function(out, argv[i], argv[i + 1]);
        }
        out << "\n}  // namespace cgen\n";
        out.close();
        if (!out) {
            throw std::runtime_error(std::string("cannot write ") + argv[1]);
        }
    } catch (const std::exception& error) {
        std::cerr << "embed: " << error.what() << '\n';
        return 1;
    }
    return 0;
}
