#include "dwarf/argument_reader.h"

#include "dwarf/expression.h"

#include <algorithm>
#include <cstring>

namespace calltrace {

namespace {

constexpr std::uint64_t largestCopy = 4096;

// Copies `size` bytes of a register. False if it has no such number.
bool copyRegister(const Registers& registers, std::uint64_t number, std::uint8_t* out, std::uint64_t size) {
    if (size == 0) return true;
    if (number < registers.general.size()) {
        std::memcpy(out, &registers.general[number], std::min<std::uint64_t>(size, 8));
        return size <= 8;
    }
    if (number >= Registers::firstVector && number < Registers::firstVector + registers.vector.size()) {
        const auto& source = registers.vector[number - Registers::firstVector];
        std::memcpy(out, source.data(), std::min<std::uint64_t>(size, source.size()));
        return size <= source.size();
    }
    if (number >= Registers::firstX87 && number < Registers::firstX87 + registers.x87.size()) {
        const auto& source = registers.x87[number - Registers::firstX87];
        std::memcpy(out, source.data(), std::min<std::uint64_t>(size, source.size()));
        return size <= source.size();
    }
    return false;
}

Place lost(const Memory& memory) { return Place::inBytes(memory, {}); }

Place fromConvention(const PassedValue& passed, std::uint64_t size, std::uint64_t stackStart, const Moment& moment) {
    const Memory& memory = moment.memory;
    switch (passed.kind) {
        case PassedValue::Kind::Nothing:
            return Place::inBytes(memory, std::vector<std::uint8_t>(std::min(size, largestCopy)));
        case PassedValue::Kind::OnStack: return Place::inMemory(memory, stackStart + passed.stackOffset);
        case PassedValue::Kind::AddressInRegister:
            return Place::inMemory(memory, moment.registers.general[passed.parts.front().number]);
        case PassedValue::Kind::AddressOnStack: {
            const auto address = memory.value<std::uint64_t>(stackStart + passed.stackOffset);
            return address ? Place::inMemory(memory, *address) : lost(memory);
        }
        case PassedValue::Kind::InRegisters: break;
    }
    std::vector<std::uint8_t> bytes(std::min(size, largestCopy));
    for (const RegisterPart& part : passed.parts) {
        if (part.offset >= bytes.size()) continue;
        const std::uint64_t length = std::min<std::uint64_t>(part.size, bytes.size() - part.offset);
        std::uint8_t* const out = bytes.data() + part.offset;
        if (part.number != RegisterPart::onStack)
            copyRegister(moment.registers, part.number, out, length);
        else if (!memory.readAll(stackStart + part.stackOffset, out, length))
            return lost(memory);
    }
    return Place::inBytes(memory, std::move(bytes));
}

}  // namespace

Place placeOfArgument(const Function& function, const Parameter& parameter, const Moment& moment) {
    const Memory& memory = moment.memory;
    const std::uint64_t size = sizeOf(parameter.type).value_or(8);
    // The return address is on top of the stack, the arguments follow.
    const std::uint64_t stackStart = moment.registers.general[Registers::rsp] + 8;
    if (parameter.followsConvention) {
        if (!parameter.passedAsDouble) return fromConvention(parameter.place, size, stackStart, moment);
        double given = 0;
        if (fromConvention(parameter.place, sizeof given, stackStart, moment).read(0, &given, sizeof given) !=
            Place::Status::Ok)
            return lost(memory);
        const float value = static_cast<float>(given);
        std::vector<std::uint8_t> bytes(sizeof value);
        std::memcpy(bytes.data(), &value, sizeof value);
        return Place::inBytes(memory, std::move(bytes));
    }

    if (!parameter.location.empty()) {
        ExpressionContext context;
        context.memory = &memory;
        context.registers = &moment.registers;
        context.unit = function.die.unit();
        context.loadBias = moment.loadBias;
        context.frameAddress = stackStart;
        // Other bases of the frame are only set up by the first instructions of the function.
        if (Program::frameBaseIsFrameAddress(function)) context.frameBase = stackStart;
        const auto pieces = evaluateLocation(parameter.location, context);
        if (!pieces) return lost(memory);
        if (pieces->size() == 1 && pieces->front().size == 0 && pieces->front().kind == LocationPiece::Kind::Memory)
            return Place::inMemory(memory, pieces->front().place);
        std::vector<std::uint8_t> bytes;
        std::vector<bool> known;
        for (const LocationPiece& piece : *pieces) {
            const std::uint64_t length = piece.size == 0 ? size : piece.size;
            if (length > largestCopy || bytes.size() > largestCopy) return lost(memory);
            std::vector<std::uint8_t> part(static_cast<std::size_t>(length));
            bool valid = false;
            switch (piece.kind) {
                case LocationPiece::Kind::Register:
                    valid = copyRegister(moment.registers, piece.place, part.data(), length);
                    break;
                case LocationPiece::Kind::Memory: valid = memory.readAll(piece.place, part.data(), part.size()); break;
                case LocationPiece::Kind::Bytes:
                    std::copy_n(piece.bytes.begin(), std::min(piece.bytes.size(), part.size()), part.begin());
                    valid = piece.bytes.size() >= part.size();
                    break;
                case LocationPiece::Kind::Lost: break;
            }
            bytes.insert(bytes.end(), part.begin(), part.end());
            known.insert(known.end(), part.size(), valid);
        }
        return Place::inBytes(memory, std::move(bytes), std::move(known));
    }
    if (!parameter.constant.empty() && parameter.constant.size() >= size) return Place::inBytes(memory, parameter.constant);
    return lost(memory);
}

Place placeOfResult(const Signature& signature, const Moment& moment) {
    return fromConvention(signature.resultPlace, sizeOf(signature.result).value_or(8), 0, moment);
}

std::optional<std::uint64_t> wholeNumber(TypePtr type, const Place& place) {
    const TypePtr actual = plain(type);
    if (!actual) return std::nullopt;
    if (isReference(*actual)) {
        std::uint64_t address = 0;
        if (place.read(0, &address, sizeof address) != Place::Status::Ok) return std::nullopt;
        const TypePtr target = actual->details().target;
        const TypePtr behind = plain(target);
        if (!behind || isReference(*behind)) return std::nullopt;
        return wholeNumber(target, Place::inMemory(place.memory(), address));
    }
    const std::uint64_t size = actual->size.value_or(0);
    if (actual->kind != TypeKind::Integer || size == 0 || size > 8) return std::nullopt;
    std::uint64_t value = 0;
    if (place.read(0, &value, size) != Place::Status::Ok) return std::nullopt;
    if (actual->isSigned) {
        const std::uint64_t sign = std::uint64_t{1} << (size * 8 - 1);
        // A negative length means nothing.
        if (value & sign) return 0;
    }
    return value;
}

}  // namespace calltrace
