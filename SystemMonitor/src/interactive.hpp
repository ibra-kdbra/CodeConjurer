#pragma once

#include "model/sampler.hpp"
#include "options.hpp"
#include "proc/reader.hpp"
#include "term/painter.hpp"

namespace app {

// Runs the full-screen monitor in the terminal on standard input and output. Returns the exit status.
int run_interactive(const Options& options, const model::Selection& selection, proc::Reader& reader,
                    model::Sampler& sampler, term::ColorDepth colors);

}  // namespace app
