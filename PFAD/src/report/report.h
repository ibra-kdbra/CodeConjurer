// What happens in the observed program, and the ways to write it down.
#pragma once

#include "dwarf/program.h"
#include "report/output.h"
#include "values/value.h"

#include <chrono>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <sys/types.h>
#include <vector>

namespace calltrace {

struct Origin {
    pid_t process = 0;
    pid_t thread = 0;
};

struct ShownArgument {
    std::string name;
    std::string type;
    std::string declaration;  // both together, as in the source
    Value value;
};

struct CallEvent {
    Origin origin;
    int depth = 0;
    std::uint64_t address = 0;
    const std::vector<const Function*>* functions = nullptr;  // several if the linker has merged them
    std::vector<ShownArgument> arguments;
    bool variadic = false;
};

struct ReturnEvent {
    Origin origin;
    int depth = 0;
    const Function* function = nullptr;
    bool wasLeft = false;  // by an exception or longjmp, without a result
    std::string type;
    std::optional<Value> value;  // nothing for void
    std::optional<std::chrono::nanoseconds> time;  // not for calls inside of a call of the same function
};

struct SignalEvent {
    Origin origin;
    int number = 0;
    std::optional<std::uint64_t> address;  // that could not be accessed
    bool dumpedCore = false;
};

struct ExitEvent {
    Origin origin;
    int status = 0;
};

class Report {
public:
    virtual ~Report() = default;
    // Whether arguments and results are needed.
    virtual bool wantsValues() const { return true; }
    virtual void call(const CallEvent& event) = 0;
    virtual void returned(const ReturnEvent& event) = 0;
    virtual void signal(const SignalEvent& event) = 0;
    virtual void exit(const ExitEvent&) {}
    // From now on there is more than one thread or process.
    virtual void severalThreads() {}
    // Nothing follows any more.
    virtual void finish() {}
};

struct TextStyle {
    bool types = true;
    bool addresses = false;
    bool color = false;
};

std::unique_ptr<Report> makeTextReport(Output& output, TextStyle style);
std::unique_ptr<Report> makeJsonReport(Output& output, bool addresses);
// One table at the end.
std::unique_ptr<Report> makeCountReport(Output& output, bool json, bool time);

// "shop.cpp:13"
std::string locationOf(const Function& function);

}  // namespace calltrace
