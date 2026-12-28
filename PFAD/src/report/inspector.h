// Turns the registers and the memory at a call into the list of arguments that is shown.
#pragma once

#include "dwarf/argument_reader.h"
#include "report/report.h"
#include "values/value_reader.h"

#include <map>
#include <string>
#include <unordered_map>
#include <variant>

namespace calltrace {

struct InspectionSettings {
    ValueLimits limits;
    // For pointer parameters by name: a number of elements, or the parameter that holds it.
    std::map<std::string, std::variant<std::uint64_t, std::string>> pointerElements;
};

class CallInspector {
public:
    explicit CallInspector(InspectionSettings settings) : settings_(std::move(settings)) {}

    struct Needs {
        bool vectors = false;  // registers of the floating point unit
        bool wideVectors = false;
    };
    Needs needsForCall(Program& program, const Function& function) { return prepare(program, function).forCall; }
    Needs needsForReturn(Program& program, const Function& function) { return prepare(program, function).forReturn; }

    std::vector<ShownArgument> arguments(Program& program, const Function& function, const Moment& moment,
                                         const ValueReader::SymbolLookup& symbols);
    // Nothing for void.
    std::optional<Value> result(Program& program, const Function& function, const Moment& moment,
                                const ValueReader::SymbolLookup& symbols);
    const std::string& resultType(Program& program, const Function& function) {
        return prepare(program, function).resultType;
    }

private:
    struct Prepared {
        const Signature* signature = nullptr;
        std::vector<ShownArgument> heads;  // without values; one for each parameter
        std::string resultType;
        Needs forCall;
        Needs forReturn;
        bool isMain = false;
    };
    const Prepared& prepare(Program& program, const Function& function);

    InspectionSettings settings_;
    std::unordered_map<const Function*, Prepared> prepared_;
};

}  // namespace calltrace
