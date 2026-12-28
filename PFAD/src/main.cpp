#include "cli/options.h"
#include "cli/program_search.h"
#include "report/selection.h"
#include "trace/tracer.h"
#include "values/text.h"

#include <algorithm>
#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <new>
#include <sys/stat.h>
#include <sys/xattr.h>
#include <system_error>
#include <tuple>
#include <unistd.h>

using namespace calltrace;

namespace {

constexpr int statusOfToolError = 125;

void say(const std::string& text) {
    const std::string line = "calltrace: " + harmless(text) + "\n";
    Output(STDERR_FILENO).write(line);
}

// A file opened by the tool must not get one of the three standard numbers. They stay closed for the program.
void reserveStandardDescriptors() {
    for (int descriptor = 0; descriptor <= 2; ++descriptor)
        if (fcntl(descriptor, F_GETFD) < 0 && open("/dev/null", O_RDWR | O_CLOEXEC) != descriptor)
            std::_Exit(statusOfToolError);
}

struct Descriptor {
    explicit Descriptor(int number) : number(number) {}
    ~Descriptor() {
        if (number >= 0) close(number);
    }
    Descriptor(const Descriptor&) = delete;
    Descriptor& operator=(const Descriptor&) = delete;
    int number;
};

bool usesColor(Options::Color wanted, const Output& output) {
    if (wanted != Options::Color::Auto) return wanted == Options::Color::Always;
    const char* noColor = std::getenv("NO_COLOR");
    const char* terminal = std::getenv("TERM");
    return output.isTerminal() && (!noColor || !*noColor) && terminal && std::strcmp(terminal, "dumb") != 0;
}

void warnAboutRights(const std::string& path, int descriptor, const struct stat& info) {
    const bool changesUser = (info.st_mode & S_ISUID) != 0 && info.st_uid != geteuid();
    const bool changesGroup = (info.st_mode & (S_ISGID | S_IXGRP)) == (S_ISGID | S_IXGRP) && info.st_gid != getegid();
    if (geteuid() == 0) return;  // keeps all rights
    if (changesUser || changesGroup || fgetxattr(descriptor, "security.capability", nullptr, 0) > 0)
        say(path + ": runs without its additional rights, because it is traced");
}

std::string pathOfProcess(pid_t pid) {
    char text[4096];
    const ssize_t length = readlink(("/proc/" + std::to_string(pid) + "/exe").c_str(), text, sizeof text);
    return length > 0 ? std::string(text, static_cast<std::size_t>(length)) : "process " + std::to_string(pid);
}

int listFunctions(const Module& module, const Options& options) {
    std::unique_ptr<Output> output = options.outputFile.empty() ? std::make_unique<Output>(STDOUT_FILENO)
                                                                : std::make_unique<Output>(options.outputFile);
    std::vector<const Function*> functions;
    for (const auto& [address, group] : module.selected()) functions.insert(functions.end(), group.begin(), group.end());
    std::stable_sort(functions.begin(), functions.end(), [](const Function* a, const Function* b) {
        return std::tie(a->file, a->line, a->name) < std::tie(b->file, b->line, b->name);
    });
    // Variants of a constructor, and instances for the same arguments in several source files.
    const auto isSame = [](const Function* a, const Function* b) {
        return a->file == b->file && a->line == b->line && a->name == b->name;
    };
    if (!options.addresses) functions.erase(std::unique(functions.begin(), functions.end(), isSame), functions.end());

    std::string text;
    for (const Function* function : functions) {
        if (options.json) {
            text += "{\"event\":\"function\",\"function\":" + jsonString(function->name) +
                    ",\"file\":" + jsonString(function->file) + ",\"line\":" + std::to_string(function->line);
            if (options.addresses) text += ",\"address\":\"" + hexAddress(function->entry) + "\"";
            text += "}\n";
        } else {
            text += harmless(function->name) + "   " + harmless(locationOf(*function));
            if (options.addresses) text += "   " + hexAddress(function->entry);
            text += "\n";
        }
    }
    output->write(text);
    if (output->failed()) {
        say(std::string("the list could not be written: ") + strerror(output->error()));
        return statusOfToolError;
    }
    return 0;
}

int run(const Options& options) {
    const char* searchPath = std::getenv("PATH");
    const std::string path = options.process ? "/proc/" + std::to_string(*options.process) + "/exe"
                                             : findProgram(options.program, searchPath ? searchPath : "/bin:/usr/bin");
    const Descriptor file(open(path.c_str(), O_RDONLY | O_CLOEXEC));
    const int openError = errno;
    const std::string shownPath = options.process ? pathOfProcess(*options.process) : path;
    if (file.number < 0) {
        const bool isGone = options.process && openError == ENOENT;
        say(isGone ? "there is no process " + std::to_string(*options.process) + " with a program"
                   : shownPath + ": " + strerror(openError));
        return statusOfToolError;
    }
    struct stat info {};
    if (fstat(file.number, &info) != 0) throw std::system_error(errno, std::generic_category(), shownPath);
    const FileIdentity identity{info.st_dev, info.st_ino};

    const auto warn = [](const std::string& text) { say(text); };
    std::shared_ptr<Module> module;
    Selection selection;
    for (const std::string& pattern : options.functions) selection.include(Selection::Subject::Function, pattern);
    for (const std::string& pattern : options.excludedFunctions)
        selection.exclude(Selection::Subject::Function, pattern);
    for (const std::string& pattern : options.files) selection.include(Selection::Subject::File, pattern);
    for (const std::string& pattern : options.excludedFiles) selection.exclude(Selection::Subject::File, pattern);
    const FunctionFilter filter = [&selection](const Function& function) { return selection.contains(function); };
    try {
        module = std::make_shared<Module>(ElfFile::fromDescriptor(file.number, shownPath));
        auto program = std::make_unique<Program>(module->elfPointer(), options.trace.debugDirectory, warn);
        if (program->functions().empty() && !options.trace.libraries) {
            say(shownPath + (program->hasDebugInformation()
                                 ? ": the debug information describes no functions; compile all files with -g"
                                 : ": no debug information; compile it with -g"));
            return statusOfToolError;
        }
        module->setProgram(std::move(program), filter);
    } catch (const FormatError& problem) {
        say(shownPath + ": " + problem.what());
        return statusOfToolError;
    }
    // A function of a library may still match.
    if (!options.trace.libraries) {
        const std::vector<std::string> unused = selection.unusedPatterns();
        for (const std::string& pattern : unused) say("the pattern '" + pattern + "' matches nothing in " + shownPath);
        if (unused.empty() && module->selected().empty()) say("the options leave no function of " + shownPath);
    }

    if (options.action == Options::Action::List) return listFunctions(*module, options);

    if (!options.outputFile.empty() && identityOf(options.outputFile) == identity) {
        say(options.outputFile + ": the report would overwrite the program");
        return statusOfToolError;
    }
    std::unique_ptr<Output> output = options.outputFile.empty() ? std::make_unique<Output>(STDERR_FILENO)
                                                                : std::make_unique<Output>(options.outputFile);
    std::unique_ptr<Report> report;
    if (options.count) {
        report = makeCountReport(*output, options.json, options.trace.time);
    } else if (options.json) {
        report = makeJsonReport(*output, options.addresses);
    } else {
        report = makeTextReport(*output, {options.types, options.addresses, usesColor(options.color, *output)});
    }
    CallInspector inspector(options.inspection);
    int status = 0;
    {
        Tracer tracer(options.trace, module, identity, filter, inspector, *report, warn);
        if (options.process) {
            status = tracer.attach(*options.process);
        } else {
            warnAboutRights(shownPath, file.number, info);
            std::vector<std::string> arguments{options.program};
            arguments.insert(arguments.end(), options.arguments.begin(), options.arguments.end());
            status = tracer.launch(path, arguments);
        }
    }
    // The messages can have the same closed reader as the report. That must not decide about the status.
    std::signal(SIGPIPE, SIG_IGN);
    if (options.trace.libraries)
        for (const std::string& pattern : selection.unusedPatterns()) say("the pattern '" + pattern + "' matched nothing");
    if (output->failed()) {
        say(std::string("the report could not be written completely: ") + strerror(output->error()));
        return statusOfToolError;
    }
    return status;
}

int showText(const std::string& text) {
    Output output(STDOUT_FILENO);
    output.write(text);
    return output.failed() ? statusOfToolError : 0;
}

}  // namespace

int main(int argc, char** argv) {
    reserveStandardDescriptors();
    try {
        const Options options = parseOptions(std::vector<std::string>(argv + std::min(argc, 1), argv + argc));
        if (options.action == Options::Action::Help) return showText(helpText());
        if (options.action == Options::Action::Version) return showText("calltrace " CALLTRACE_VERSION "\n");
        return run(options);
    } catch (const UsageError& problem) {
        say(problem.what());
        say("the options are listed by 'calltrace --help'");
    } catch (const SearchError& problem) {
        say(problem.what());
        return problem.status;
    } catch (const StartError& problem) {
        say(problem.what());
        return problem.status;
    } catch (const std::system_error& problem) {
        say(problem.what());
    } catch (const std::bad_alloc&) {
        say("not enough memory");
    } catch (const std::exception& problem) {
        say(std::string("internal error: ") + problem.what());
    }
    return statusOfToolError;
}
