// The name of a project and the forms that are made from it.
#pragma once

#include <cstddef>
#include <string>
#include <string_view>

namespace cgen {

constexpr std::size_t max_name_length = 64;

struct ProjectName {
    std::string typed;            // Weather Station
    std::string file_name;        // Weather-Station: directory, program, packages
    std::string identifier;       // weather_station: namespace, header
    std::string macro;            // WEATHER_STATION
    std::string function_prefix;  // weather_station_
    std::string macro_prefix;     // WEATHER_STATION_
    std::string library_file;     // libWeather-Station: library files without .a or .so
    std::string link_name;        // Weather-Station: the text after -l
};

// Throws UsageError with the reason if the name cannot be used.
ProjectName make_project_name(std::string_view name);

// Throws UsageError if a library of this name would hide a library of the system.
void check_library_name(const ProjectName& name);

// True for keywords of C and C++ and for names that the system headers already use, so that
// "namespace clock" would not compile.
bool is_reserved_identifier(std::string_view identifier);

}  // namespace cgen
