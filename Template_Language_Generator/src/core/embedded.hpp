// The files that are built into the program: the templates and the texts of the licences.
#pragma once

#include <string_view>
#include <vector>

namespace cgen {

struct EmbeddedFile {
    std::string_view path;
    std::string_view content;
};

const std::vector<EmbeddedFile>& embedded_templates();
const std::vector<EmbeddedFile>& embedded_licenses();

}  // namespace cgen
