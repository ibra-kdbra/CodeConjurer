#include "support.h"

#include "base/fault.h"
#include "base/native_stack.h"
#include "bytecode/compiler.h"
#include "run/run.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <functional>
#include <new>
#include <sstream>

namespace jsteps::testing {

namespace {

// Does the work and turns what it throws into the exit status, as main() does.
Outcome observe(const std::string& name, const SourceText* source,
                const std::function<bool(Output& output, Output& messages)>& work) {
    TextOutput output;
    TextOutput messages;
    Outcome outcome;
    onLargeStack([&] {
        try {
            outcome.status = work(output, messages) ? 0 : 1;
        } catch (const InputError& error) {
            outcome.status = 3;
            const Position at = error.at();
            messages.write(name + ":" + std::to_string(at.line) + ":" + std::to_string(at.column) + ": " + error.name() +
                           ": " + error.what() + "\n" + (source == nullptr ? "" : source->excerpt(at)));
        } catch (const LimitReached& error) {
            outcome.status = 4;
            messages.write(std::string(error.what()) + "\n");
        } catch (const std::bad_alloc&) {
            outcome.status = 4;
            messages.write("no memory\n");
        }
    });
    outcome.output = output.text();
    outcome.messages = messages.text();
    return outcome;
}

bool executeChecked(const Program& program, const SourceText* source, const RunOptions& options, Output& output,
                    Output& messages) {
    Problem problem;
    EXPECT_TRUE(checkProgram(program, problem)) << problem.text << " in function " << problem.function << " at "
                                                << problem.instruction;
    return execute(program, source, options, output, messages);
}

}  // namespace

const char* nameOf(Route route) {
    switch (route) {
        case Route::Interpreter: return "interpreter";
        case Route::Machine: return "machine";
        case Route::Assembly: return "assembly text";
        case Route::Binary: return "binary bytecode";
    }
    return "";
}

std::ostream& operator<<(std::ostream& stream, const Outcome& outcome) {
    const auto shortened = [](const std::string& text) {
        return text.size() < 3000 ? text : text.substr(0, 3000) + "... (" + std::to_string(text.size()) + " bytes)";
    };
    return stream << "status " << outcome.status << "\n--- output\n" << shortened(outcome.output) << "--- messages\n"
                  << shortened(outcome.messages) << "---";
}

Outcome run(const std::string& text, Route route, const RunOptions& options, const std::string& name) {
    std::shared_ptr<const SourceText> source;
    const Outcome faulty = observe(name, nullptr, [&](Output&, Output&) {
        source = std::make_shared<const SourceText>(name, text);
        return true;
    });
    if (faulty.status != 0) {
        return faulty;
    }
    return observe(name, source.get(), [&](Output& output, Output& messages) {
        const std::unique_ptr<SyntaxTree> tree = parseProgram(source);
        if (route == Route::Interpreter) {
            return interpret(*tree, options, output, messages);
        }
        const Program program = compileProgram(*tree);
        if (route == Route::Machine) {
            return executeChecked(program, source.get(), options, output, messages);
        }
        const std::string binary = programToBinary(program);
        if (route == Route::Assembly) {
            const Program assembled = assemble(SourceText("test.jsa", programToText(program, source.get())));
            EXPECT_EQ(programToBinary(assembled) == binary, true) << "assembled text gives other bytes";
            return executeChecked(assembled, source.get(), options, output, messages);
        }
        const std::string listing = programToText(programFromBinary(binary));
        const Program again = assemble(SourceText("test.jsa", listing));
        EXPECT_EQ(programToText(again) == listing, true) << "the assembly text changed on its way";
        EXPECT_EQ(programToBinary(again) == binary, true) << "the binary form changed on its way";
        return executeChecked(programFromBinary(programToBinary(again)), source.get(), options, output, messages);
    });
}

Outcome runEverywhere(const std::string& text, const RunOptions& options, const std::string& name) {
    const Outcome first = run(text, Route::Interpreter, options, name);
    for (const Route route : {Route::Machine, Route::Assembly, Route::Binary}) {
        const Outcome other = run(text, route, options, name);
        EXPECT_TRUE(other == first) << nameOf(route) << ": " << other << "\ninterpreter: " << first << "\nprogram:\n"
                                    << text.substr(0, 2000);
    }
    return first;
}

Outcome runAssembly(const std::string& text, const RunOptions& options) {
    const SourceText source("test.jsa", text);
    return observe("test.jsa", &source, [&](Output& output, Output& messages) {
        return executeChecked(assemble(source), nullptr, options, output, messages);
    });
}

Outcome runBinary(const std::string& bytes, const RunOptions& options) {
    return observe("test.jsb", nullptr, [&](Output& output, Output& messages) {
        return executeChecked(programFromBinary(bytes), nullptr, options, output, messages);
    });
}

std::string outputOf(const std::string& text) {
    const Outcome outcome = runEverywhere(text);
    EXPECT_EQ(outcome.status, 0) << outcome << "\nprogram:\n" << text.substr(0, 2000);
    return outcome.output;
}

std::string binaryOf(const std::string& text) {
    return programToBinary(compileProgram(*parseProgram(std::make_shared<const SourceText>("test.js", text))));
}

std::string assemblyOf(const std::string& text, bool notes) {
    const auto source = std::make_shared<const SourceText>("test.js", text);
    return programToText(compileProgram(*parseProgram(source)), notes ? source.get() : nullptr);
}

std::string programToText(const Program& program, const SourceText* source) {
    return printed(printProgram, program, source);
}

std::string readWholeFile(const std::string& path) {
    const std::ifstream file(path, std::ios::binary);
    EXPECT_TRUE(file) << path;
    std::ostringstream content;
    content << file.rdbuf();
    return content.str();
}

void writeWholeFile(const std::string& path, const std::string& content) {
    std::ofstream file(path, std::ios::binary);
    file << content;
    EXPECT_TRUE(file.flush()) << path;
}

std::vector<std::string> programFiles() {
    std::vector<std::string> files;
    for (const auto& entry : std::filesystem::directory_iterator(JSTEPS_TEST_PROGRAMS)) {
        if (entry.path().extension() == ".js") {
            files.push_back((entry.path().parent_path() / entry.path().stem()).string());
        }
    }
    std::sort(files.begin(), files.end());
    return files;
}

std::string repeated(const std::string& text, std::size_t count) {
    std::string out;
    out.reserve(text.size() * count);
    for (std::size_t i = 0; i < count; ++i) {
        out += text;
    }
    return out;
}

}  // namespace jsteps::testing
