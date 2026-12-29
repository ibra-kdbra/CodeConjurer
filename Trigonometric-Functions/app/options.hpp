// The command line.
#pragma once

#include <optional>
#include <string>
#include <vector>

#include "trig/export.hpp"
#include "trig/picture.hpp"
#include "trig/table.hpp"

namespace app {

struct Options {
    enum class Task { Window, Render, Table, Help, Version };

    Task task = Task::Window;
    trig::Settings settings;
    std::optional<int> width;
    std::optional<int> height;
    double time = 0;

    // for a picture
    std::string file;
    trig::PictureFormat pictureFormat = trig::PictureFormat::Png;

    // for a table
    std::vector<trig::Function> columns;  // in the order in which they were given
    std::optional<trig::Steps> steps;
    trig::TableFormat tableFormat = trig::TableFormat::Text;
};

/// Nothing and a message of one line if the command line is wrong.
std::optional<Options> parseOptions(const std::vector<std::string>& arguments, std::string& error);

std::string helpText();

/// A name from outside in a message: control characters do not reach the terminal.
std::string printable(std::string text);

}  // namespace app
