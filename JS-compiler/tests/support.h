#pragma once

#include "bytecode/program.h"
#include "runtime/runtime.h"
#include "syntax/tree.h"

#include <ostream>
#include <string>
#include <vector>

namespace jsteps::testing {

// The ways from a source text to its result.
enum class Route {
    Interpreter,  // syntax tree
    Machine,      // bytecode
    Assembly,     // bytecode as assembly text and back
    Binary,       // binary file, back to assembly text and to a binary file again
};
constexpr Route kRoutes[] = {Route::Interpreter, Route::Machine, Route::Assembly, Route::Binary};

const char* nameOf(Route route);

// What a program did. `status` is the exit status of the command line.
struct Outcome {
    int status = 0;
    std::string output;
    std::string messages;

    bool operator==(const Outcome& other) const {
        return status == other.status && output == other.output && messages == other.messages;
    }
};
std::ostream& operator<<(std::ostream& stream, const Outcome& outcome);

// Never throws for a fault of the program; anything unexpected is a test failure.
Outcome run(const std::string& text, Route route, const RunOptions& options = {}, const std::string& name = "test.js");

// Runs the program in all ways, expects the same everywhere and returns it.
Outcome runEverywhere(const std::string& text, const RunOptions& options = {}, const std::string& name = "test.js");

// Runs assembly text or a binary file.
Outcome runAssembly(const std::string& text, const RunOptions& options = {});
Outcome runBinary(const std::string& bytes, const RunOptions& options = {});

// The output of a program that has to succeed in all ways.
std::string outputOf(const std::string& text);

// Bytecode of a valid source text.
std::string binaryOf(const std::string& text);
std::string assemblyOf(const std::string& text, bool notes = false);

std::string programToText(const Program& program, const SourceText* source = nullptr);

std::string readWholeFile(const std::string& path);
void writeWholeFile(const std::string& path, const std::string& content);
// Paths of the programs in tests/programs, without the ending.
std::vector<std::string> programFiles();

// What a function that prints to an Output writes.
template <class Print, class... Arguments>
std::string printed(Print print, const Arguments&... arguments) {
    TextOutput out;
    print(arguments..., out);
    return out.text();
}

std::string repeated(const std::string& text, std::size_t count);

}  // namespace jsteps::testing
