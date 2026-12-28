// What the debug information of one ELF file says about its functions.
#pragma once

#include "dwarf/names.h"
#include "dwarf/type_loader.h"
#include "values/calling_convention.h"

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace calltrace {

struct Parameter {
    std::string name;
    TypePtr type = nullptr;
    bool isObject = false;  // `this`, or the closure of a lambda
    bool isHidden = false;  // added by the compiler, takes a register but is not shown
    // How the value reaches the function. If the compiler changed the parameters of a function it calls itself,
    // only the debug information knows the place.
    PassedValue place;
    bool followsConvention = true;
    ByteView location;                      // if not
    std::vector<std::uint8_t> constant;     // if not, and the compiler found out that the value is always the same
    bool passedAsDouble = false;            // `float` in a function without prototype
};

struct Signature {
    std::vector<Parameter> parameters;
    bool variadic = false;
    TypePtr result = nullptr;
    PassedValue resultPlace;
    bool resultIsKnown = true;  // false if the compiler can have dropped it
};

struct Function {
    std::string name;
    std::string file;      // as shown
    std::string fullPath;  // for patterns
    std::uint64_t line = 0;
    std::uint64_t entry = 0;  // address in the file, before loading
    std::vector<AddressRange> ranges;
    Die die;
    bool isConstructor = false;
    bool isDestructor = false;

    // Constructors and destructors can consist of several variants that call each other.
    bool isVariantOf(const Function& other) const {
        return (isConstructor || isDestructor) && entry != other.entry && line == other.line && name == other.name &&
               file == other.file;
    }
    bool contains(std::uint64_t address) const {
        for (const AddressRange& range : ranges)
            if (range.contains(address)) return true;
        return false;
    }
};

class Program {
public:
    using WarningHandler = DebugInformation::WarningHandler;

    // Throws FormatError if the debug information is damaged as a whole.
    Program(std::shared_ptr<ElfFile> file, std::string debugDirectory, WarningHandler warn);
    Program(const Program&) = delete;
    Program& operator=(const Program&) = delete;

    ElfFile& elf() { return *file_; }
    bool hasDebugInformation() const { return information_.available(); }
    // Ordered by address.
    const std::vector<Function>& functions() const { return functions_; }
    // The first of the functions that begin at an address.
    const Function* functionAt(std::uint64_t entry) const;
    const Signature& signatureOf(const Function& function);
    // Name of the function that contains an address, from the debug information or the symbol table.
    std::string symbolName(std::uint64_t address);
    // Context for the expressions in `Parameter::location`.
    const Unit* unitOf(const Function& function) const { return function.die.unit(); }
    // Whether DW_OP_fbreg means the frame address at the moment of the call.
    static bool frameBaseIsFrameAddress(const Function& function);

private:
    void collect(const Unit& unit);
    void addFunction(const Die& die, std::uint64_t entry, std::vector<AddressRange> ranges);
    Signature readSignature(const Function& function);
    std::string symbolSuffixAt(std::uint64_t entry);
    bool isLocal(const Function& function);

    std::shared_ptr<ElfFile> file_;
    DebugInformation information_;
    NameBuilder names_;
    TypeLoader types_;
    std::vector<Function> functions_;
    std::uint64_t nameBytes_ = 0;
    std::unordered_map<const Function*, std::unique_ptr<Signature>> signatures_;
};

}  // namespace calltrace
