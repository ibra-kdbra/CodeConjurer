#pragma once

#include "console.hpp"
#include "options.hpp"
#include "signals.hpp"

#include "filelock/failure.hpp"

namespace filelock::app {

/// Carries out everything except help and version. Failures are thrown.
void runCommand(const Options& options, const SignalGate& gate, Console& console);

int exitCodeFor(Reason reason);

} // namespace filelock::app
