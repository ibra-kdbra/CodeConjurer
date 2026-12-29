#include "core/license.hpp"

#include <stdexcept>

#include "core/embedded.hpp"
#include "core/text.hpp"

namespace cgen {

namespace {

std::string embedded_text(std::string_view file) {
    const std::string path = std::string(file) + ".txt";
    for (const EmbeddedFile& candidate : embedded_licenses()) {
        if (candidate.path == path) {
            std::string text(candidate.content);
            while (!text.empty() && text.back() == '\n') {
                text.pop_back();
            }
            return text;
        }
    }
    throw std::logic_error("the licence text " + path + " is missing in the program");
}

}  // namespace

const std::vector<License>& all_licenses() {
    static const std::vector<License> licenses = {
        {"Unlicense", "The Unlicense", "Unlicense", "", "", "", true},
        {"CC0-1.0", "Creative Commons Zero v1.0 Universal", "CC0-1.0", "", "", "", true},
        {"MIT", "MIT License", "MIT", "<year> <copyright holders>", " ", "", false},
        {"ISC", "ISC License", "ISC", "<year> <owner>", " ", "", false},
        {"0BSD", "BSD Zero Clause License", "0BSD", "YEAR by AUTHOR EMAIL", " by ", "", false},
        {"BSD-1-Clause", "BSD 1-Clause License", "BSD-1-Clause", "<year> <owner>", " ", "", false},
        {"BSD-2-Clause", "BSD 2-Clause \"Simplified\" License", "BSD-2-Clause", "<year> <owner>", " ",
         "", false},
        {"BSD-3-Clause", "BSD 3-Clause \"New\" or \"Revised\" License", "BSD-3-Clause",
         "<year> <owner>", " ", "", false},
        {"Apache-2.0", "Apache License 2.0", "Apache-2.0", "", "", "", false},
        {"MPL-2.0", "Mozilla Public License 2.0", "MPL-2.0", "", "", "", false},
        {"LGPL-3.0-only", "GNU Lesser General Public License v3.0 only", "LGPL-3.0", "", "",
         "GPL-3.0", false},
        {"LGPL-3.0-or-later", "GNU Lesser General Public License v3.0 or later", "LGPL-3.0", "", "",
         "GPL-3.0", false},
        {"GPL-2.0-only", "GNU General Public License v2.0 only", "GPL-2.0", "", "", "", false},
        {"GPL-2.0-or-later", "GNU General Public License v2.0 or later", "GPL-2.0", "", "", "", false},
        {"GPL-3.0-only", "GNU General Public License v3.0 only", "GPL-3.0", "", "", "", false},
        {"GPL-3.0-or-later", "GNU General Public License v3.0 or later", "GPL-3.0", "", "", "", false},
        {"AGPL-3.0-only", "GNU Affero General Public License v3.0 only", "AGPL-3.0", "", "", "", false},
        {"AGPL-3.0-or-later", "GNU Affero General Public License v3.0 or later", "AGPL-3.0", "", "", "",
         false},
        {"none", "No licence, all rights reserved", "", "", "", "", false},
    };
    return licenses;
}

const License* find_license(std::string_view id) {
    const std::string wanted = to_lower(id);
    for (const License& license : all_licenses()) {
        if (to_lower(license.id) == wanted) {
            return &license;
        }
    }
    return nullptr;
}

std::string license_text(const License& license, std::string_view year, std::string_view holder) {
    if (license.file.empty()) {
        return "";
    }
    std::string text = embedded_text(license.file);
    if (!license.text_names_holder()) {
        return text;
    }

    const std::size_t begin = text.find(license.placeholder);
    if (begin == std::string::npos) {
        throw std::logic_error("the licence text " + std::string(license.file) + " has no place for a holder");
    }
    const std::string line_end_part(text, begin + license.placeholder.size(),
                                    text.find('\n', begin) - begin - license.placeholder.size());
    // "Example Inc." is not followed by a second full stop, and the line has no blank at its end.
    std::string_view rest = trim(line_end_part);
    if (!holder.empty() && holder.back() == '.' && !rest.empty() && rest.front() == '.') {
        rest.remove_prefix(1);
    }
    std::string line(year);
    line += license.between;
    line += holder;
    line += rest;
    text.replace(begin, license.placeholder.size() + line_end_part.size(), line);
    return text;
}

std::string license_extra_text(const License& license) {
    return license.extra_file.empty() ? std::string() : embedded_text(license.extra_file);
}

}  // namespace cgen
