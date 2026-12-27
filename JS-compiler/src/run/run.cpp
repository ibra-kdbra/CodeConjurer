#include "run/run.h"

#include "base/fault.h"
#include "interpreter/interpreter.h"
#include "vm/machine.h"

namespace jsteps {

namespace {

template <class RunnableEngine>
bool runWith(RunnableEngine& engine, Runtime& runtime, const std::string& sourceName, const SourceText* source) {
    bool ended = true;
    try {
        engine.run();
    } catch (const ScriptThrow& uncaught) {
        ended = false;
        runtime.output.flush();
        reportUncaught(runtime, *uncaught.thrown, sourceName, source, runtime.messages);
    } catch (const FileError&) {
        throw;  // of an output that has failed
    } catch (...) {
        // At a limit, what the script has written before must not get lost.
        runtime.output.flush();
        throw;
    }
    runtime.output.flush();
    runtime.messages.flush();
    return ended;
}

}  // namespace

bool interpret(const SyntaxTree& tree, const RunOptions& options, Output& output, Output& messages) {
    Runtime runtime(options, output, messages);
    Interpreter interpreter(runtime, tree);
    return runWith(interpreter, runtime, tree.source->name(), tree.source.get());
}

bool execute(const Program& program, const SourceText* source, const RunOptions& options, Output& output,
             Output& messages) {
    Runtime runtime(options, output, messages);
    Machine machine(runtime, program);
    return runWith(machine, runtime, program.sourceName, source);
}

}  // namespace jsteps
