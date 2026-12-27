#include "app/bench.h"
#include "app/command_line.h"
#include "app/files.h"
#include "base/fault.h"
#include "base/native_stack.h"
#include "bytecode/compiler.h"
#include "run/run.h"

#include <csignal>
#include <new>
#include <unistd.h>

namespace {

using namespace jsteps;

enum Status { kSuccess = 0, kUncaught = 1, kMisuse = 2, kInvalid = 3, kLimit = 4 };

// Messages on standard error. If they cannot be written nobody can be told.
void tell(const std::string& text) {
    try {
        FileOutput messages(STDERR_FILENO, "standard error", true);
        messages.write(text);
        messages.flush();
    } catch (const FileError&) {
    }
}

// Executes one command. `input` is filled as soon as there is a text to which
// the position of an error belongs.
int perform(const CommandLine& line, std::shared_ptr<const SourceText>& input) {
    if (line.command == "version") {
        writeFile("-", "jsteps " JSTEPS_VERSION "\n");
        return kSuccess;
    }
    if (line.command == "help") {
        writeFile("-", line.files.empty() ? generalHelp() : helpFor(line.files[0]));
        return kSuccess;
    }
    if (line.command == "bench") {
        return runBench(line, input) ? kSuccess : kUncaught;
    }

    const std::string name = line.hasText ? "<text>" : shownName(line.files[0]);
    std::string content = line.hasText ? line.text : readFile(line.files[0], line.run.maxMemory);
    FileOutput output(STDOUT_FILENO, "standard output", ::isatty(STDOUT_FILENO) == 1);
    FileOutput messages(STDERR_FILENO, "standard error", true);
    const std::string target = line.out.empty() ? "-" : line.out;
    if (!line.hasText && isSameFile(line.files[0], target)) {
        throw FileError(target + " is the input, it is not overwritten");
    }

    if (line.command == "disasm" || (line.command == "exec" && looksBinary(content))) {
        Program program = programFromBinary(content, line.run.maxMemory);
        if (line.command == "disasm") {
            writeFile(target, [&](Output& out) { printProgram(program, nullptr, out); });
            return kSuccess;
        }
        if (program.sourceName.empty()) {
            program.sourceName = name;
        }
        return execute(program, nullptr, line.run, output, messages) ? kSuccess : kUncaught;
    }

    const auto source = std::make_shared<const SourceText>(name, std::move(content));
    input = source;
    if (line.command == "assemble" || line.command == "exec") {
        Program program = assemble(*source, line.run.maxMemory);
        if (line.command == "assemble") {
            writeFile(target, programToBinary(program));
            return kSuccess;
        }
        if (program.sourceName.empty()) {
            program.sourceName = name;
        }
        return execute(program, nullptr, line.run, output, messages) ? kSuccess : kUncaught;
    }
    if (line.command == "tokens") {
        Budget budget(line.run.maxMemory);
        TextTable texts(budget);
        const TokenList list = readTokens(*source, texts, budget);
        writeFile("-", [&](Output& out) {
            line.json ? printTokensAsJson(*source, list, out) : printTokens(*source, list, out);
        });
        if (!list.problem.empty()) {
            throw SyntaxFault(list.problem, list.problemAt);
        }
        return kSuccess;
    }

    const std::unique_ptr<SyntaxTree> tree = parseProgram(source, line.run.maxMemory);
    if (line.command == "ast") {
        writeFile("-", [&](Output& out) { line.json ? printTreeAsJson(*tree, out) : printTree(*tree, out); });
    } else if (line.command == "interpret") {
        return interpret(*tree, line.run, output, messages) ? kSuccess : kUncaught;
    } else if (line.command == "compile") {
        const Program program = compileProgram(*tree);
        if (line.binary) {
            writeFile(target, programToBinary(program));
        } else {
            writeFile(target, [&](Output& out) { printProgram(program, source.get(), out); });
        }
    } else if (line.command == "run") {
        return execute(compileProgram(*tree), source.get(), line.run, output, messages) ? kSuccess : kUncaught;
    }
    return kSuccess;  // check
}

int performSafely(const std::vector<std::string>& arguments) {
    std::shared_ptr<const SourceText> input;
    std::string name;
    try {
        const CommandLine line = parseCommandLine(arguments);
        name = line.hasText ? "<text>" : line.files.empty() ? "" : shownName(line.files[0]);
        return perform(line, input);
    } catch (const UsageError& error) {
        tell(std::string("jsteps: ") + error.what() + "\nTry 'jsteps help" +
             (error.command.empty() ? "" : " " + error.command) + "'.\n");
        return kMisuse;
    } catch (const FileError& error) {
        tell(std::string("jsteps: ") + error.what() + "\n");
        return kMisuse;
    } catch (const InputError& error) {
        const Position at = error.at();
        const std::string place =
            at.known() ? ":" + std::to_string(at.line) + ":" + std::to_string(at.column) : std::string();
        tell((input == nullptr ? name : input->name()) + place + ": " + error.name() + ": " + error.what() + "\n" +
             (input == nullptr ? "" : input->excerpt(at)));
        return kInvalid;
    } catch (const LimitReached& error) {
        tell(std::string("jsteps: ") + error.what() + "\n");
        return kLimit;
    } catch (const std::bad_alloc&) {
        tell("jsteps: the system has no more memory\n");
        return kLimit;
    } catch (const std::exception& error) {
        tell(std::string("jsteps: ") + error.what() + "\n");
        return kLimit;
    }
}

}  // namespace

int main(int argc, char** argv) {
    // A closed pipe and a file that gets larger than allowed are reported by
    // write() and handled like any failed output.
    std::signal(SIGPIPE, SIG_IGN);
    std::signal(SIGXFSZ, SIG_IGN);
    const std::vector<std::string> arguments(argv + (argc > 0 ? 1 : 0), argv + argc);
    int status = kSuccess;
    onLargeStack([&] { status = performSafely(arguments); });
    return status;
}
