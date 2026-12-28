#include "report/inspector.h"

#include <algorithm>

namespace calltrace {

namespace {

void addNeeds(CallInspector::Needs& needs, const PassedValue& place) {
    for (const RegisterPart& part : place.parts) {
        if (part.number < Registers::firstVector || part.number == RegisterPart::onStack) continue;
        needs.vectors = true;
        if (part.number < Registers::firstX87 && part.size > 16) needs.wideVectors = true;
    }
}

bool isTextList(TypePtr type) {
    type = plain(type);
    if (!type || type->kind != TypeKind::Pointer) return false;
    const TypePtr inner = plain(type->details().target);
    return inner && inner->kind == TypeKind::Pointer && isCharacter(inner->details().target);
}

}  // namespace

const CallInspector::Prepared& CallInspector::prepare(Program& program, const Function& function) {
    const auto [entry, isNew] = prepared_.try_emplace(&function);
    Prepared& result = entry->second;
    if (!isNew) return result;
    result.signature = &program.signatureOf(function);
    for (const Parameter& parameter : result.signature->parameters) {
        ShownArgument head;
        head.name = parameter.name;
        head.type = declaration(parameter.type);
        head.declaration = declaration(parameter.type, parameter.name);
        result.heads.push_back(std::move(head));
        if (parameter.followsConvention) {
            addNeeds(result.forCall, parameter.place);
        } else {
            result.forCall.vectors = true;
        }
    }
    result.resultType = declaration(result.signature->result);
    addNeeds(result.forReturn, result.signature->resultPlace);
    const auto& parameters = result.signature->parameters;
    result.isMain = function.name == "main" && parameters.size() >= 2 && isTextList(parameters[1].type);
    return result;
}

std::vector<ShownArgument> CallInspector::arguments(Program& program, const Function& function, const Moment& moment,
                                                    const ValueReader::SymbolLookup& symbols) {
    const Prepared& prepared = prepare(program, function);
    const auto& parameters = prepared.signature->parameters;
    ValueReader reader(settings_.limits, symbols);
    std::vector<ShownArgument> out;
    out.reserve(parameters.size());

    const auto lengthFrom = [&](const std::string& name) -> std::optional<std::uint64_t> {
        for (const Parameter& parameter : parameters)
            if (parameter.name == name)
                return wholeNumber(parameter.type, placeOfArgument(function, parameter, moment));
        return std::nullopt;
    };

    for (std::size_t i = 0; i < parameters.size(); ++i) {
        const Parameter& parameter = parameters[i];
        if (parameter.isHidden) continue;
        ShownArgument argument = prepared.heads[i];
        const Place place = placeOfArgument(function, parameter, moment);

        if (parameter.isObject && function.isConstructor) {
            // The object does not exist yet, only its memory.
            std::uint64_t address = 0;
            if (place.read(0, &address, sizeof address) == Place::Status::Ok) {
                argument.value.kind = Value::Kind::Pointer;
                argument.value.address = address;
            } else {
                argument.value = Value::note(Value::Kind::OptimizedOut);
            }
            out.push_back(std::move(argument));
            continue;
        }
        if (prepared.isMain && i == 1) {
            const auto count = wholeNumber(parameters[0].type, placeOfArgument(function, parameters[0], moment));
            if (count) {
                Value list = reader.readSequence(parameter.type, place, *count, false);
                if (list.target == Value::Target::Shown && !list.elements.empty()) {
                    argument.value = std::move(list.elements.front());
                    out.push_back(std::move(argument));
                    continue;
                }
            }
        }
        const auto wanted = settings_.pointerElements.find(parameter.name);
        if (wanted != settings_.pointerElements.end()) {
            std::optional<std::uint64_t> count;
            const bool exact = std::holds_alternative<std::uint64_t>(wanted->second);
            if (exact) {
                count = std::get<std::uint64_t>(wanted->second);
            } else {
                count = lengthFrom(std::get<std::string>(wanted->second));
            }
            if (count) {
                argument.value = reader.readSequence(parameter.type, place, *count, exact);
                out.push_back(std::move(argument));
                continue;
            }
        }
        argument.value = reader.read(parameter.type, place);
        out.push_back(std::move(argument));
    }
    return out;
}

std::optional<Value> CallInspector::result(Program& program, const Function& function, const Moment& moment,
                                           const ValueReader::SymbolLookup& symbols) {
    const Signature& signature = *prepare(program, function).signature;
    if (!signature.result || !plain(signature.result)) return std::nullopt;
    if (!signature.resultIsKnown) return Value::note(Value::Kind::OptimizedOut);
    ValueReader reader(settings_.limits, symbols);
    return reader.read(signature.result, placeOfResult(signature, moment));
}

}  // namespace calltrace
