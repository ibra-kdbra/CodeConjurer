#include "game_screen.h"
#include "options.h"
#include "session.h"
#include "statistics.h"
#include "terminal.h"
#include "unicode.h"
#include "window.h"
#include "word_list.h"

#include <csignal>
#include <cstdio>
#include <exception>
#include <iostream>
#include <stdexcept>

#include <unistd.h>

namespace {

using namespace hangman;

enum ExitStatus { kSuccess = 0, kFailure = 1, kWrongUse = 2, kBadList = 3 };

int complain(ExitStatus status, const std::string& message) {
    std::cerr << "hangman: " << message << "\n";
    return status;
}

// Output that got lost, for example because the disk is full, must not look like a success.
int finishOutput(ExitStatus status) {
    std::cout.flush();
    return std::cout ? status : complain(kFailure, "cannot write to standard output");
}

void reportFaults(const WordList& list) {
    for (const std::string& message : list.faultMessages()) {
        std::cerr << message << "\n";
    }
}

WordList chooseList(const Options& options) {
    if (!options.wordsPath.empty()) {
        return loadWordList(options.wordsPath);
    }
    const std::string personal = personalWordList();
    if (!personal.empty() && access(personal.c_str(), F_OK) == 0) {
        return loadWordList(personal);
    }
    return builtInWordList();
}

void describeList(const WordList& list) {
    std::cout << "List:         " << printable(list.name) << "\n"
              << "Words:        " << list.entries.size() << "\n";
    const auto subjects = list.subjects();
    std::cout << "Categories:   " << subjects.size() << "\n";
    for (const auto& [subject, count] : subjects) {
        std::cout << "  " << subject << ": " << count << "\n";
    }
    std::cout << "Merged lines: " << list.merged << "\n"
              << "Faulty lines: " << list.faultCount << "\n";
}

int check(const std::string& path) {
    const WordList list = loadWordList(path);
    reportFaults(list);
    describeList(list);
    if (list.entries.empty()) {
        std::cerr << "hangman: " << printable(list.name) << " has no usable word\n";
    }
    return finishOutput(list.faultCount == 0 && !list.entries.empty() ? kSuccess : kBadList);
}

int unknownCategory(const WordList& list, const std::string& wanted) {
    std::string message = "there is no category \"" + printable(wanted) + "\" in " + printable(list.name);
    const auto subjects = list.subjects();
    if (subjects.empty()) {
        return complain(kWrongUse, message + ", the list has no categories");
    }
    message += "; the categories are:";
    for (const auto& [subject, count] : subjects) {
        message += "\n  " + subject;
    }
    return complain(kWrongUse, message);
}

int play(const Options& options) {
    const WordList list = chooseList(options);
    reportFaults(list);
    if (options.task == Task::ListInfo) {
        describeList(list);
        return finishOutput(kSuccess);
    }
    if (list.entries.empty()) {
        return complain(kBadList, printable(list.name) + " has no usable word");
    }
    if (!options.category.empty() && !hasSubject(list, options.category)) {
        return unknownCategory(list, options.category);
    }
    std::vector<Entry> entries = selectEntries(list, {options.category, options.minLength, options.maxLength});
    if (entries.empty()) {
        return complain(kBadList, "no word in " + printable(list.name) + " fits the chosen category and length");
    }
    if (!options.terminal) {
        const std::string problem = displayProblem();
        if (!problem.empty()) {
            return complain(kFailure, problem + "\nTry: hangman --terminal");
        }
    }

    const std::string directory = options.save ? statisticsDirectory() : "";
    if (options.save && directory.empty()) {
        std::cerr << "hangman: neither XDG_DATA_HOME nor HOME names a directory, the statistics are not saved\n";
    }
    StatisticsFile statistics(directory);
    const std::vector<std::string> notes = statistics.takeMessages();
    const auto report = [](const std::vector<std::string>& messages) {
        for (const std::string& message : messages) {
            std::cerr << "hangman: " << message << "\n";
        }
    };
    report(notes);

    Session::Settings settings;
    settings.rules = {options.maxErrors, options.strictAccents, options.hideHint};
    settings.seed = options.seed.value_or(Dice::freshSeed());
    settings.repeatLostWords = options.repeatLostWords;
    settings.useOpenWords = !options.seed;
    Session session(std::move(entries), settings, statistics);

    ExitStatus status = kSuccess;
    if (options.terminal) {
        switch (playInTerminal(session, list.name, isatty(STDIN_FILENO) != 0, std::cin, std::cout)) {
        case TerminalEnd::Finished:
            // The streams of C++ take a failure to read for the end of the input.
            if (std::ferror(stdin) != 0) {
                status = static_cast<ExitStatus>(complain(kFailure, "cannot read standard input"));
            }
            break;
        case TerminalEnd::BadInput:
            status = static_cast<ExitStatus>(complain(kFailure, "a line of the input is too long"));
            break;
        case TerminalEnd::BadOutput:
            status = static_cast<ExitStatus>(complain(kFailure, "cannot write to standard output"));
            break;
        }
    } else {
        GameScreen screen(session, {list.name, options.autoNextSeconds, !options.mute});
        if (!notes.empty()) {
            screen.notify(notes.front());
        }
        if (!runWindow(screen)) {
            return complain(kFailure, "the window cannot be opened\nTry: hangman --terminal");
        }
    }
    report(statistics.takeMessages());
    return statistics.failed() ? kFailure : status;
}

int run(const std::vector<std::string>& arguments) {
    const ParsedOptions parsed = parseOptions(arguments);
    if (!parsed.error.empty()) {
        std::cerr << "hangman: " << parsed.error << "\nTry: hangman --help\n";
        return kWrongUse;
    }
    switch (parsed.options.task) {
    case Task::Help:
        std::cout << helpText();
        return finishOutput(kSuccess);
    case Task::Version:
        std::cout << "hangman " << HANGMAN_VERSION << "\n";
        return finishOutput(kSuccess);
    case Task::Check:
        return check(parsed.options.checkPath);
    case Task::ListInfo:
    case Task::Play:
        break;
    }
    return play(parsed.options);
}

} // namespace

int main(int argc, char** argv) {
    // A reader that closes the pipe is an ordinary error of writing, not a reason to be killed.
    std::signal(SIGPIPE, SIG_IGN);
    try {
        return run(std::vector<std::string>(argv + (argc > 0 ? 1 : 0), argv + argc));
    } catch (const UnreadableList& error) {
        return complain(kFailure, error.what());
    } catch (const std::exception& error) {
        return complain(kFailure, std::string("unexpected problem: ") + error.what());
    }
}
