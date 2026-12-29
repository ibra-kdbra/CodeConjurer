// Scripts: commands from a text file, one per line, for tests and demonstrations. The README lists them.
#pragma once

#include <functional>
#include <istream>
#include <ostream>
#include <string>
#include <variant>
#include <vector>

#include "commander.hpp"
#include "muster/map.hpp"

namespace muster {

class Script {
public:
    // Reads the whole script and throws FileError if a line is wrong.
    static Script read(std::istream& in, const std::string& name);
    static Script readFile(const std::string& path);

    struct AddUnit { UnitLine unit; };
    struct AddWall { Rect area; };
    struct Give { Input input; };
    struct Select { std::vector<UnitId> units; };
    struct Go { Point target; bool afterwards; };
    struct Stop {};
    struct Steps { int count; };
    struct Rest { double seconds; };
    struct Print {};
    struct ExpectPlace { UnitId unit; Point place; double tolerance; };
    struct ExpectState { UnitId unit; std::string state; };
    struct ExpectNoOverlap {};
    struct Picture { std::string file; };
    struct Quit {};
    using Command = std::variant<AddUnit, AddWall, Give, Select, Go, Stop, Steps, Rest, Print, ExpectPlace, ExpectState,
                                 ExpectNoOverlap, Picture, Quit>;
    struct Line {
        int number;
        Command command;
    };

    const std::string& name() const { return name_; }
    const std::vector<Line>& lines() const { return lines_; }
    bool wantsPictures() const;

private:
    std::string name_;
    std::vector<Line> lines_;
};

class ScriptRun {
public:
    struct Surroundings {
        std::ostream& out;     // for `print`
        std::ostream& errors;  // for expectations that are not fulfilled
        std::function<void(const std::string& file, double now)> picture;  // throws std::runtime_error if it cannot be written
    };
    ScriptRun(const Script& script, Commander& commander, Surroundings surroundings);

    // Carries out commands until one of them needs a step of the simulation, and this step. False at the end of the
    // script. Throws FileError if a command is not possible.
    bool step(double now);
    int failures() const { return failures_; }
    bool wantsToEnd() const { return wantsToEnd_; }

private:
    void fail(const std::string& what);
    void simulate();
    // Each returns true if a step was made and the command is not finished.
    bool carryOut(const Script::Command& command, double now);
    Unit unitOf(UnitId id) const;

    const Script& script_;
    Commander& commander_;
    Surroundings surroundings_;
    std::size_t next_ = 0;
    long waited_ = 0;  // steps in the present command
    int failures_ = 0;
    bool wantsToEnd_ = false;
};

// Runs the script without a window. Returns the status for the program: 0, or 1 if an expectation was not fulfilled.
// `goesOn` is asked before every step.
int runScript(const Script& script, Commander& commander, const ScriptRun::Surroundings& surroundings, const std::function<bool()>& goesOn);

}  // namespace muster
