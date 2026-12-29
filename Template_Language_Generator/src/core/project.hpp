// A project with all decisions made, and the files that belong to it.
#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "core/license.hpp"
#include "core/name.hpp"
#include "core/template.hpp"

namespace cgen {

enum class Language { c, cxx };
enum class Kind { executable, library };
enum class Linking { fixed, dynamic, both };  // "static" is a keyword
enum class BuildSystem { make, cmake, both };

struct Project {
    ProjectName name;
    std::string title;
    std::string description;
    Language language = Language::c;
    int standard = 11;  // 99, 11, 17 or 23 for C; 11, 14, 17, 20 or 23 for C++
    Kind kind = Kind::executable;
    Linking linking = Linking::dynamic;
    BuildSystem build = BuildSystem::both;
    std::vector<std::string> packages;
    const License* license = nullptr;
    std::string author;  // may be empty if the licence text does not name a holder
    std::string year;
    bool tests = true;
};

// True if this standard exists for the language: standard_exists(Language::c, 99).
bool standard_exists(Language language, int standard);

// A template or a file made from one. The path is relative and has '/' between its parts.
struct TextFile {
    std::string path;
    std::string content;
};

constexpr std::size_t max_files = 1000;
constexpr std::size_t max_total_size = 16 * max_file_size;

// The templates that are built into the program.
std::vector<TextFile> builtin_templates();

// Everything that a template can use. The README has the list with explanations.
Values make_values(const Project& project);

// Expands all templates. Files without content are left out. The result is sorted by path.
// Throws Failure for errors in a template and for paths that cannot be used.
std::vector<TextFile> make_files(const std::vector<TextFile>& templates, const Values& values);

}  // namespace cgen
