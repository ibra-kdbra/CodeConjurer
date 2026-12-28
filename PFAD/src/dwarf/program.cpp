#include "dwarf/program.h"

#include "dwarf/expression.h"

#include <algorithm>
#include <cxxabi.h>
#include <cstdlib>
#include <cstring>

namespace calltrace {

namespace {

constexpr std::uint64_t mostNameBytes = std::uint64_t{200} << 20;

void collectParameters(const Die& function, std::vector<Die>& out, bool& variadic) {
    function.unit()->forEachChild(function, [&](const Die& child) {
        switch (child.tag()) {
            case dw::tagFormalParameter: out.push_back(child); break;
            case dw::tagGnuFormalParameterPack:
                child.unit()->forEachChild(child, [&](const Die& inner) {
                    if (inner.tag() == dw::tagFormalParameter) out.push_back(inner);
                    return true;
                });
                break;
            case dw::tagUnspecifiedParameters: variadic = true; break;
            default: break;
        }
        return true;
    });
}

std::vector<std::uint8_t> constantBytes(const Attribute& value) {
    if (value.isBlock() || value.form == dw::formData16)
        return {value.block.data, value.block.data + value.block.size};
    std::vector<std::uint8_t> bytes(16, value.isConstant() && static_cast<std::int64_t>(value.number) < 0 ? 0xff : 0);
    std::memcpy(bytes.data(), &value.number, sizeof value.number);
    return bytes;
}

// The register in which a location begins, if it is a plain register.
std::optional<unsigned> registerOf(ByteView location) {
    if (location.empty()) return std::nullopt;
    Cursor cursor(location);
    const std::uint8_t operation = cursor.u8();
    if (operation >= dw::opReg0 && operation < dw::opReg0 + 32) return operation - dw::opReg0;
    if (operation == dw::opRegx) return static_cast<unsigned>(cursor.uleb());
    return std::nullopt;
}

}  // namespace

Program::Program(std::shared_ptr<ElfFile> file, std::string debugDirectory, WarningHandler warn)
    : file_(file), information_(file, std::move(debugDirectory), std::move(warn)), types_(information_, names_) {
    for (const Unit* unit : information_.codeUnits()) {
        const std::size_t before = functions_.size();
        try {
            collect(*unit);
        } catch (const FormatError& problem) {
            information_.warn("the debug information of " +
                              (unit->name.empty() ? std::string("a source file")
                                                  : std::string(unit->name.substr(0, 4096))) +
                              " cannot be read completely (" + problem.what() + "); " +
                              std::to_string(functions_.size() - before) + " of its functions were found");
        }
    }
    // The same inline function can be described in many units.
    std::stable_sort(functions_.begin(), functions_.end(), [](const Function& a, const Function& b) {
        if (a.entry != b.entry) return a.entry < b.entry;
        return a.name < b.name;
    });
    functions_.erase(std::unique(functions_.begin(), functions_.end(),
                                 [](const Function& a, const Function& b) {
                                     return a.entry == b.entry && a.name == b.name;
                                 }),
                     functions_.end());
    functions_.shrink_to_fit();
}

void Program::collect(const Unit& unit) {
    std::uint64_t position = unit.firstDie;
    int open = 0;
    while (position < unit.end) {
        information_.charge(1);
        const auto die = unit.dieAt(position);
        if (!die) {
            ++position;
            if (--open <= 0) break;
            continue;
        }
        const bool isFunction = die->tag() == dw::tagSubprogram;
        std::optional<Attribute> low;
        std::optional<Attribute> high;
        std::optional<Attribute> parts;
        position = die->visitAttributes([&](std::uint16_t name, const Attribute& value) {
            if (!isFunction) return;
            if (name == dw::atLowPc) low = value;
            if (name == dw::atHighPc) high = value;
            if (name == dw::atRanges) parts = value;
        });
        if (die->hasChildren()) ++open;
        if (open == 0) break;
        if (!isFunction || (!low && !parts)) continue;

        std::vector<AddressRange> ranges;
        std::uint64_t entry = 0;
        if (parts) {
            ranges = unit.ranges(*parts);
            if (ranges.empty()) continue;
            entry = ranges.front().low;
        } else {
            if (!low->isAddress()) continue;
            entry = low->address();
            const std::uint64_t end = !high ? entry + 1 : high->isAddress() ? high->address() : entry + high->number;
            ranges.push_back({entry, end});
        }
        addFunction(*die, entry, std::move(ranges));
    }
}

void Program::addFunction(const Die& die, std::uint64_t entry, std::vector<AddressRange> ranges) {
    // The linker sets the address of functions it has thrown away to a value outside of the code.
    if (!file_->isCode(entry)) return;

    // What the entry does not say itself is said by the ones it refers to.
    std::optional<Attribute> file;
    std::optional<Attribute> line;
    bool artificial = false;
    Die current = die;
    for (int step = 0; step < 8; ++step) {
        std::optional<Attribute> next;
        current.visitAttributes([&](std::uint16_t name, const Attribute& value) {
            if (name == dw::atDeclarationFile && !file) file = value;
            if (name == dw::atDeclarationLine && !line) line = value;
            if (name == dw::atArtificial && value.flag()) artificial = true;
            if (name == dw::atAbstractOrigin || (name == dw::atSpecification && !next)) next = value;
        });
        const auto target = next ? next->reference() : std::nullopt;
        if (!target) break;
        current = *target;
    }
    const auto scope = NameBuilder::namingScope(current);
    if (scope && NameBuilder::isLambda(*scope)) {
        // Only the body was written by somebody, not the conversion to a function pointer and the like. GCC marks the
        // body as its own work, too, and knows the place only for the whole expression.
        if (current.name().substr(0, 10) != "operator()") return;
        if (!line || line->number == 0) {
            line = scope->find(dw::atDeclarationLine);
            file = scope->find(dw::atDeclarationFile);
        }
        artificial = false;
    }
    if (artificial || !line || line->number == 0) return;
    // The compiler can take rare parts out of a function, and it divides a coroutine into its start and what happens when
    // it goes on or is destroyed. Calling such a part is not a call of the source, and it has other arguments.
    const std::string suffix = symbolSuffixAt(entry);
    for (const char* part : {".part.", ".resume", ".destroy", ".cleanup", ".actor"})
        if (suffix.find(part) != std::string::npos) return;

    Function function;
    function.name = withShortNames(names_.completeName(current));
    const std::string own = names_.ownName(current);
    if (own.empty()) return;
    nameBytes_ += function.name.size();
    if (nameBytes_ > mostNameBytes) throw FormatError("the names are too long");
    function.line = line->number;
    if (file) {
        const Unit::SourcePath path = file->unit->sourcePath(file->number);
        function.file = path.shown;
        function.fullPath = path.full;
    }
    if (function.file.empty()) function.file = std::string(die.unit()->name.substr(0, 4096));
    function.entry = entry;
    function.ranges = std::move(ranges);
    function.die = die;
    function.isDestructor = own.front() == '~';
    if (scope && !function.isDestructor && scope->tag() != dw::tagNamespace && scope->tag() != dw::tagSubprogram) {
        const std::string type = names_.ownName(firstDeclaration(*scope));
        function.isConstructor = own.substr(0, own.find('<')) == type.substr(0, type.find('<'));
    }
    functions_.push_back(std::move(function));
}

const Function* Program::functionAt(std::uint64_t entry) const {
    const auto found = std::lower_bound(functions_.begin(), functions_.end(), entry,
                                        [](const Function& function, std::uint64_t value) { return function.entry < value; });
    return found != functions_.end() && found->entry == entry ? &*found : nullptr;
}

bool Program::isLocal(const Function& function) {
    // Optimization of the whole program makes functions local that were not in the source.
    for (ElfFile* source : {file_.get(), &information_.main().elf()})
        if (const auto symbol = source->symbolAt(function.entry); symbol && symbol->address == function.entry)
            return symbol->isLocal;
    return !function.die.findInherited(dw::atExternal);
}

std::string Program::symbolSuffixAt(std::uint64_t entry) {
    std::string text;
    for (ElfFile* source : {file_.get(), &information_.main().elf()}) {
        const auto& symbols = source->functionSymbols();
        auto symbol = std::lower_bound(symbols.begin(), symbols.end(), entry,
                                       [](const ElfSymbol& a, std::uint64_t value) { return a.address < value; });
        for (; symbol != symbols.end() && symbol->address == entry; ++symbol) {
            const std::size_t dot = symbol->name.find('.', 1);
            if (dot != std::string_view::npos) text += symbol->name.substr(dot);
        }
        if (source == &information_.main().elf()) break;
    }
    return text;
}

std::string Program::symbolName(std::uint64_t address) {
    // Functions do not overlap, so the last one that begins before the address is the only candidate, apart from
    // parts that were moved away.
    auto next = std::upper_bound(functions_.begin(), functions_.end(), address,
                                 [](std::uint64_t value, const Function& function) { return value < function.entry; });
    if (next != functions_.begin()) {
        const auto same = functionAt(std::prev(next)->entry);
        if (same && same->contains(address)) return same->name;
    }
    for (ElfFile* source : {file_.get(), &information_.main().elf()}) {
        if (const auto symbol = source->symbolAt(address)) {
            const std::string raw(symbol->name.substr(0, symbol->name.find('@')));
            int status = 0;
            char* readable = abi::__cxa_demangle(raw.c_str(), nullptr, nullptr, &status);
            std::string name = status == 0 && readable ? readable : raw;
            std::free(readable);
            return name;
        }
    }
    return {};
}

bool Program::frameBaseIsFrameAddress(const Function& function) {
    const auto base = function.die.find(dw::atFrameBase);
    return base && base->isBlock() && base->block.size == 1 && base->block.data[0] == dw::opCallFrameCfa;
}

const Signature& Program::signatureOf(const Function& function) {
    auto& slot = signatures_[&function];
    if (!slot) {
        slot = std::make_unique<Signature>();
        try {
            *slot = readSignature(function);
        } catch (const FormatError& problem) {
            information_.warn("the parameters of " + function.name + " cannot be read (" + problem.what() + ")");
        }
    }
    return *slot;
}

Signature Program::readSignature(const Function& function) {
    const Unit& unit = *function.die.unit();
    Signature signature;
    signature.result = types_.typeOf(function.die);

    // The parameters of the code, and those of the function it was made from. Usually only one of them is complete.
    std::vector<Die> own;
    collectParameters(function.die, own, signature.variadic);
    std::vector<Die> written = own;
    std::vector<Die> original;
    if (const auto link = function.die.find(dw::atAbstractOrigin))
        if (const auto origin = link->reference()) collectParameters(*origin, original, signature.variadic);
    if (!original.empty()) {
        written = original;
    } else if (const auto declared = function.die.find(dw::atSpecification)) {
        if (const auto declaration = declared->reference()) {
            bool ignored = false;
            collectParameters(*declaration, original, ignored);
            if (original.size() > own.size()) written = original;
            original.clear();
        }
    }

    const auto locationOf = [&](const Die& parameter) -> std::optional<ByteView> {
        const auto location = parameter.find(dw::atLocation);
        if (!location) return std::nullopt;
        if (location->isBlock()) return location->block;
        if (!location->isSectionOffset()) return std::nullopt;
        return parameter.unit()->locationAt(*location, function.entry);
    };

    struct Description {
        std::optional<Die> code;  // the entry that belongs to the machine code
        std::optional<ByteView> location;
        bool isPlainStack = false;
    };
    std::vector<Description> descriptions;
    std::vector<TypePtr> types;
    std::vector<bool> takesPlace;
    const bool withoutPrototype = unit.isC() && !own.empty() && !function.die.findInherited(dw::atPrototyped);
    static const Type promoted = [] {
        Type type;
        type.kind = TypeKind::Float;
        type.name = "double";
        type.size = 8;
        return type;
    }();

    for (std::size_t i = 0; i < written.size(); ++i) {
        const Die& die = written[i];
        Description description;
        if (original.empty()) {
            if (i < own.size()) description.code = own[i];
        } else {
            for (const Die& candidate : own) {
                const auto link = candidate.find(dw::atAbstractOrigin);
                const auto target = link ? link->reference() : std::nullopt;
                if (target && *target == die) description.code = candidate;
            }
        }
        if (description.code) description.location = locationOf(*description.code);
        if (description.location && !description.location->empty())
            description.isPlainStack = description.location->data[0] == dw::opFbreg;

        Parameter parameter;
        const auto name = die.findInherited(dw::atName);
        if (name) parameter.name = std::string(name->text().substr(0, 4096));
        parameter.type = types_.typeOf(die);
        const auto artificial = die.findInherited(dw::atArtificial);
        if (artificial && artificial->flag()) {
            parameter.isObject = parameter.name == "this" || parameter.name == "__closure" ||
                                 (parameter.name.empty() && i == 0);
            parameter.isHidden = !parameter.isObject;
            if (parameter.isObject) {
                // Compilers disagree on whether the address of the object is a constant.
                while (parameter.type && parameter.type->kind == TypeKind::Const)
                    parameter.type = parameter.type->details().target;
                parameter.name = "this";
            }
        }
        // Not every variant of a constructor gets the hidden arguments of the written one.
        const bool imaginary =
            parameter.isHidden && (parameter.name == "__in_chrg" || (!original.empty() && !description.code));
        const TypePtr actual = plain(parameter.type);
        if (withoutPrototype && actual && actual->kind == TypeKind::Float && actual->size == 4)
            parameter.passedAsDouble = true;
        takesPlace.push_back(!imaginary);
        if (!imaginary) types.push_back(parameter.passedAsDouble ? &promoted : parameter.type);
        signature.parameters.push_back(std::move(parameter));
        descriptions.push_back(description);
    }

    const CallLayout layout = layoutCall(signature.result, types, unit.isClang() ? CompilerFamily::Clang : CompilerFamily::Gcc);
    signature.resultPlace = layout.result;
    std::size_t next = 0;
    for (std::size_t i = 0; i < signature.parameters.size(); ++i)
        if (takesPlace[i]) signature.parameters[i].place = layout.arguments[next++];

    // A function that is only called from its own file can be changed by the compiler: parameters disappear or arrive
    // elsewhere. Then the calling convention says nothing and only the debug information counts.
    const std::string suffix = symbolSuffixAt(function.entry);
    bool changed = suffix.find(".isra.") != std::string::npos || suffix.find(".constprop.") != std::string::npos;
    const auto convention = function.die.findInherited(dw::atCallingConvention);
    if (convention && convention->number == dw::conventionNoCall) changed = true;
    bool optimized = false;
    bool missing = false;
    for (std::size_t i = 0; i < signature.parameters.size(); ++i) {
        const Description& description = descriptions[i];
        if (!takesPlace[i]) continue;
        const PassedValue& place = signature.parameters[i].place;
        if (!description.location) missing = missing || place.kind != PassedValue::Kind::Nothing;
        if (!description.location || description.isPlainStack) continue;
        const auto given = registerOf(*description.location);
        if (!given) continue;
        optimized = true;
        if (place.kind == PassedValue::Kind::OnStack || place.kind == PassedValue::Kind::AddressOnStack ||
            (!place.parts.empty() && place.parts.front().number != *given))
            changed = true;
    }
    if (unit.isClang() && optimized && missing && isLocal(function)) changed = true;
    // The convention also says nothing about a result that nobody uses.
    if ((convention && convention->number == dw::conventionNoCall) || suffix.find(".isra.") != std::string::npos)
        signature.resultIsKnown = false;
    if (!changed) {
        // Clang does not pass what the function never reads, but the other arguments keep their places.
        if (unit.isClang())
            for (std::size_t i = 0; i < signature.parameters.size(); ++i) {
                const Description& description = descriptions[i];
                Parameter& parameter = signature.parameters[i];
                if (parameter.place.kind != PassedValue::Kind::Nothing && description.code &&
                    !description.code->find(dw::atLocation) && !description.code->find(dw::atConstValue))
                    parameter.followsConvention = false;
            }
        return signature;
    }
    for (std::size_t i = 0; i < signature.parameters.size(); ++i) {
        Parameter& parameter = signature.parameters[i];
        parameter.followsConvention = false;
        if (descriptions[i].location) parameter.location = *descriptions[i].location;
        const auto constant = descriptions[i].code ? descriptions[i].code->find(dw::atConstValue) : std::nullopt;
        if (constant) parameter.constant = constantBytes(*constant);
    }
    return signature;
}

}  // namespace calltrace
