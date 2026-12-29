// The licences that a project can have. The texts are in the directory licenses/.
#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace cgen {

struct License {
    std::string_view id;           // SPDX identifier
    std::string_view name;
    std::string_view file;         // text below licenses/, without .txt
    std::string_view placeholder;  // the part of the text that is replaced by year and holder
    std::string_view between;      // what stands between year and holder
    std::string_view extra_file;   // a second text that belongs to the licence
    bool public_domain;            // the author gives up the copyright, so there is no holder

    bool text_names_holder() const { return !placeholder.empty(); }
};

// All licences, in the order of the menu.
const std::vector<License>& all_licenses();

// Finds a licence without regard to case. Returns nullptr if there is none.
const License* find_license(std::string_view id);

// The complete text of LICENSE, without the last line end.
std::string license_text(const License& license, std::string_view year, std::string_view holder);

// The text of the second file, or an empty text. Without the last line end.
std::string license_extra_text(const License& license);

}  // namespace cgen
