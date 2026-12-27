#include "interface.h"
#include "keeper.h"
#include "options.h"
#include "safe_file.h"
#include "simulate.h"
#include "window.h"

#include <chrono>
#include <csignal>
#include <exception>
#include <iostream>
#include <random>

namespace {

enum Status { good = 0, trouble = 1, wrong_use = 2 };

std::uint64_t accidental_seed()
{
    std::random_device device;
    const auto clock = std::chrono::system_clock::now().time_since_epoch().count();
    return (static_cast<std::uint64_t>(device()) << 32 | device()) ^ static_cast<std::uint64_t>(clock);
}

int finish_output()
{
    if (std::cout.flush())
        return good;
    std::cerr << "snake: cannot write to standard output\n";
    return trouble;
}

void report(snake::Keeper& keeper)
{
    for (const std::string& message : keeper.take_messages())
        std::cerr << "snake: " << message << "\n";
}

int run(const std::vector<std::string>& arguments)
{
    const auto options = snake::read_options(arguments, std::cerr);
    if (!options)
        return wrong_use;
    if (options->help) {
        snake::print_help(std::cout);
        return finish_output();
    }
    if (options->version) {
        std::cout << "snake " << snake::version << "\n";
        return finish_output();
    }
    const std::uint64_t seed = options->seed ? *options->seed : accidental_seed();
    if (options->simulate) {
        snake::Field field = options->field.value_or(snake::Field{});
        field.open_edges = options->open_edges;
        snake::print_course(snake::simulate(field, seed, *options->simulate), std::cout);
        std::cout << "seed " << seed << "\n";
        return finish_output();
    }

    const auto directory = snake::data_directory();
    if (!directory)
        std::cerr << "snake: note: there is no home directory, so results and settings are not kept\n";
    snake::Keeper keeper(directory);
    report(keeper);
    snake::Interface::Start start;
    start.seed = seed;
    start.name = options->name;
    start.steps_per_second = options->steps_per_second;
    start.field = options->field;
    start.open_edges = options->open_edges;
    start.mute = options->mute;
    snake::Interface interface(start, keeper);
    const snake::WindowResult result = snake::run_window(interface);
    report(keeper);
    return result == snake::WindowResult::no_display || keeper.failures() > 0 ? trouble : good;
}

} // namespace

int main(int count, char** arguments)
{
#ifdef SIGXFSZ
    std::signal(SIGXFSZ, SIG_IGN); // a limit for the size of files is an error of writing, not the end of the program
#endif
    try {
        return run(std::vector<std::string>(arguments + (count > 0 ? 1 : 0), arguments + count));
    } catch (const std::exception& error) {
        std::cerr << "snake: " << error.what() << "\n";
        return trouble;
    }
}
