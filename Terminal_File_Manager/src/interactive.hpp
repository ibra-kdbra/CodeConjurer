// Connects the file manager with the terminal.
#pragma once

#include <memory>
#include <string>

#include "start.hpp"
#include "term/painter.hpp"
#include "ui/app.hpp"

namespace app {

struct End {
    int status = 0;
    std::string directory;  // the last one
};

End run_interactive(std::shared_ptr<files::Os> os, ui::Settings settings, Start start, term::ColorDepth colors);

}  // namespace app
