#include <csignal>
#include <cstdio>
#include <exception>
#include <string>
#include <vector>

#include "options.hpp"
#include "trig/export.hpp"
#include "trig/files.hpp"
#include "trig/table.hpp"

#if defined(TRIG_WINDOW)
#include "window.hpp"
#endif

namespace {

constexpr int ok = 0;
constexpr int failed = 1;
constexpr int wrongUse = 2;

void complain(const std::string& message) { std::fprintf(stderr, "TrigonometricFunctions: %s\n", message.c_str()); }

/// Ends an output. The reader of a pipe may stop early; that needs no message.
int finish(trig::OutputFile& file, const std::string& name) {
    std::string error;
    if (file.commit(error)) return ok;
    if (!file.readerGone()) complain(name + " cannot be written: " + error);
    return failed;
}

int print(const std::string& text) {
    trig::OutputFile output;
    output.write(text);
    return finish(output, "the standard output");
}

int render(const app::Options& options, trig::OutputFile& file, const std::string& name) {
    const trig::Scene scene(options.settings, options.width.value_or(1280), options.height.value_or(720), 1);
    std::string error;
    if (file.good() && !trig::writePicture(scene.picture(options.time), options.pictureFormat, file, error)) {
        complain(name + " cannot be written: " + error);
        return failed;
    }
    return finish(file, name);
}

int run(const app::Options& options) {
    using Task = app::Options::Task;
    if (options.task == Task::Help) return print(app::helpText());
    if (options.task == Task::Version) return print("TrigonometricFunctions " TRIG_VERSION "\n");
    if (options.task == Task::Table) {
        trig::OutputFile output;
        trig::writeTable(options.columns, options.settings.unit, *options.steps, options.tableFormat, output);
        return finish(output, "the standard output");
    }
    if (options.task == Task::Render) {
        if (options.file == "-") {
            trig::OutputFile output;
            return render(options, output, "the standard output");
        }
        trig::OutputFile::tidyUpWhenInterrupted();
        trig::OutputFile output{std::filesystem::path(options.file)};
        return render(options, output, app::printable(options.file));
    }
#if defined(TRIG_WINDOW)
    window::WindowOptions wanted;
    wanted.width = options.width;
    wanted.height = options.height;
    wanted.time = options.time;
    const std::string error = window::show(options.settings, wanted);
    if (error.empty()) return ok;
    complain(error);
    return failed;
#else
    complain("this program was built without a window; --render writes pictures and --table writes values, see --help");
    return failed;
#endif
}

}  // namespace

int main(int argc, char** argv) {
    // A closed pipe and a file that has become too large are noticed when writing.
#if defined(SIGPIPE)
    std::signal(SIGPIPE, SIG_IGN);
#endif
#if defined(SIGXFSZ)
    std::signal(SIGXFSZ, SIG_IGN);
#endif
    try {
        std::string error;
        const auto options = app::parseOptions(std::vector<std::string>(argv + (argc > 0 ? 1 : 0), argv + argc), error);
        if (!options) {
            complain(error);
            return wrongUse;
        }
        return run(*options);
    } catch (const std::bad_alloc&) {
        complain("there is not enough memory");
    } catch (const std::exception& problem) {
        complain(problem.what());
    }
    return failed;
}
