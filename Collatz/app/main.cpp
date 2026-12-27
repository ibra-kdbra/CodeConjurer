#include <cstdio>
#include <exception>
#include <new>
#include <string>
#include <vector>

#include "commands.hpp"
#include "hailstone/version.hpp"
#include "options.hpp"
#include "output.hpp"
#include "stop.hpp"

namespace {

int fail(int code, const std::string& text) {
    std::fprintf(stderr, "hailstone: error: %s\n", text.c_str());
    return code;
}

int run(const std::vector<std::string>& arguments) {
    const app::Options options = app::parse_options(arguments);
    if (options.command == app::Command::help || options.command == app::Command::version) {
        app::Output out("");
        if (options.command == app::Command::help) out << app::usage_text;
        else out << "hailstone " << hailstone::version << '\n';
        out.finish();
        return app::exit_complete;
    }
    return app::run_command(options);
}

}  // namespace

int main(int argc, char** argv) {
    app::occupy_standard_descriptors();
    app::install_signal_handlers();
    try {
        return run(std::vector<std::string>(argv + (argc > 0 ? 1 : 0), argv + argc));
    } catch (const app::ReaderGone&) {
        return app::exit_complete;
    } catch (const app::UsageError& error) {
        fail(app::exit_usage, error.what());
        std::fputs("Try 'hailstone --help'.\n", stderr);
        return app::exit_usage;
    } catch (const hailstone::Error& error) {
        return fail(app::exit_usage, error.what());
    } catch (const app::FileError& error) {
        return fail(app::exit_files, error.what());
    } catch (const std::bad_alloc&) {
        return fail(app::exit_internal, "not enough memory");
    } catch (const std::exception& error) {
        return fail(app::exit_internal, error.what());
    }
}
