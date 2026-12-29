// The tasks of the program that need no window.
#pragma once

#include <memory>
#include <string>

#include "options.hpp"
#include "render.hpp"

namespace nimbus {

// A renderer on the graphics card, if the program was built with one.
class PictureRenderer {
public:
    virtual ~PictureRenderer() = default;
    virtual std::vector<Vec3> rows(const Scene& scene, int width, int height, int first, int last) = 0;
    virtual std::string name() const = 0;
};
struct GraphicsCard {
    // Null with the reason in `problem` if it cannot be used.
    std::unique_ptr<PictureRenderer> (*open)(std::string& problem);
    // Prints what was found; returns the status.
    int (*info)();
    // Opens the window and returns the status at its end.
    int (*window)(const Options& options, int argc, char** argv);
};

int processorThreads(const Options& options);
// Handles SIGINT and SIGTERM: the program ends normally as soon as it can.
void watchSignals();
bool stopIsWanted();
// Can be read as soon as one of these signals has arrived; -1 if there is no such file.
int signalFile();

// The whole program. `card` is null if there is no Qt.
int runProgram(int argc, char** argv, const GraphicsCard* card);

}  // namespace nimbus
