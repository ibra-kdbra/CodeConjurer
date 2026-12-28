#include "dwarf/frame_table.h"

#include "dwarf/expression.h"

#include <algorithm>

namespace calltrace {

namespace {

constexpr std::size_t deepestRemembered = 64;

enum FrameInstruction : std::uint8_t {
    cfaNop = 0x00,
    cfaSetLoc = 0x01,
    cfaAdvanceLoc1 = 0x02,
    cfaAdvanceLoc2 = 0x03,
    cfaAdvanceLoc4 = 0x04,
    cfaOffsetExtended = 0x05,
    cfaRestoreExtended = 0x06,
    cfaUndefined = 0x07,
    cfaSameValue = 0x08,
    cfaRegister = 0x09,
    cfaRememberState = 0x0a,
    cfaRestoreState = 0x0b,
    cfaDefCfa = 0x0c,
    cfaDefCfaRegister = 0x0d,
    cfaDefCfaOffset = 0x0e,
    cfaDefCfaExpression = 0x0f,
    cfaExpression = 0x10,
    cfaOffsetExtendedSf = 0x11,
    cfaDefCfaSf = 0x12,
    cfaDefCfaOffsetSf = 0x13,
    cfaValOffset = 0x14,
    cfaValOffsetSf = 0x15,
    cfaValExpression = 0x16,
    cfaGnuArgsSize = 0x2e,
    cfaGnuNegativeOffsetExtended = 0x2f,
};

// Reads an address in one of the forms of .eh_frame. `place` is the address of the start of the section.
std::uint64_t encodedAddress(Cursor& cursor, std::uint8_t encoding, std::uint64_t place, bool withBase) {
    const std::uint64_t position = place + cursor.position();
    std::uint64_t value = 0;
    switch (encoding & 0x0f) {
        case 0x00:
        case 0x04:
        case 0x0c: value = cursor.u64(); break;
        case 0x01: value = cursor.uleb(); break;
        case 0x02: value = cursor.u16(); break;
        case 0x03: value = cursor.u32(); break;
        case 0x09: value = static_cast<std::uint64_t>(cursor.sleb()); break;
        case 0x0a: value = static_cast<std::uint64_t>(static_cast<std::int16_t>(cursor.u16())); break;
        case 0x0b: value = static_cast<std::uint64_t>(static_cast<std::int32_t>(cursor.u32())); break;
        default: throw FormatError("unknown encoding of an address");
    }
    if (withBase) {
        switch (encoding & 0x70) {
            case 0x00: break;
            case 0x10: value += position; break;
            default: throw FormatError("unknown base of an address");
        }
    }
    return value;
}

bool isPreserved(unsigned number) {
    switch (number) {
        case Registers::rbx:
        case Registers::rbp:
        case Registers::r12:
        case Registers::r13:
        case Registers::r14:
        case Registers::r15: return true;
        default: return false;
    }
}

}  // namespace

FrameTable::FrameTable(ElfFile& file) {
    for (const char* name : {".eh_frame", ".debug_frame"}) {
        try {
            const ElfSection* section = file.find(name);
            if (section) load(file.contents(*section), section->address, name[1] == 'e');
        } catch (const FormatError&) {
            // What was read before the damaged place can still be used.
        }
    }
    std::stable_sort(descriptions_.begin(), descriptions_.end(),
                     [](const Description& a, const Description& b) { return a.low < b.low; });
}

void FrameTable::load(ByteView data, std::uint64_t address, bool ehFrame) {
    std::unordered_map<std::uint64_t, std::uint32_t> known;
    const auto commonAt = [&](std::uint64_t offset) -> std::uint32_t {
        const auto found = known.find(offset);
        if (found != known.end()) return found->second;
        Cursor cursor(data, offset);
        std::uint64_t length = cursor.u32();
        const bool wide = length == 0xffffffff;
        if (wide) length = cursor.u64();
        const std::uint64_t start = cursor.position();
        const ByteView whole = data.sub(start, length);
        cursor.skip(wide && !ehFrame ? 8 : 4);
        Common common;
        const std::uint8_t version = cursor.u8();
        const std::string_view augmentation = cursor.text();
        if (version == 4) cursor.skip(2);
        common.codeFactor = cursor.uleb();
        common.dataFactor = cursor.sleb();
        if (version == 1) {
            cursor.u8();
        } else {
            cursor.uleb();
        }
        if (!augmentation.empty() && augmentation.front() == 'z') {
            common.hasAugmentation = true;
            const std::uint64_t size = cursor.uleb();
            const std::uint64_t end = cursor.position() + size;
            for (const char letter : augmentation.substr(1)) {
                if (letter == 'R') {
                    common.encoding = cursor.u8();
                } else if (letter == 'L') {
                    cursor.u8();
                } else if (letter == 'P') {
                    const std::uint8_t encoding = cursor.u8();
                    encodedAddress(cursor, encoding, address, false);
                } else if (letter == 'S') {
                    common.isSignalFrame = true;
                } else if (letter != 'B') {
                    break;
                }
            }
            cursor.seek(end);
        } else if (!augmentation.empty()) {
            throw FormatError("unknown augmentation");
        }
        const std::uint64_t used = cursor.position() - start;
        if (used > whole.size) throw FormatError("a description is too short");
        common.instructions = whole.sub(used, whole.size - used);
        commons_.push_back(common);
        const auto index = static_cast<std::uint32_t>(commons_.size() - 1);
        known.emplace(offset, index);
        return index;
    };

    Cursor cursor(data);
    while (!cursor.atEnd()) {
        std::uint64_t length = cursor.u32();
        if (length == 0) {
            if (ehFrame) break;
            continue;
        }
        const bool wide = length == 0xffffffff;
        if (wide) length = cursor.u64();
        const std::uint64_t start = cursor.position();
        const ByteView whole = data.sub(start, length);
        const std::uint64_t link = wide && !ehFrame ? cursor.u64() : cursor.u32();
        const bool isCommon = ehFrame ? link == 0 : link == (wide ? ~std::uint64_t{0} : 0xffffffff);
        if (!isCommon) {
            try {
                Description description;
                if (ehFrame && link > start) throw FormatError("a link leads out of the section");
                description.common = commonAt(ehFrame ? start - link : link);
                const Common& common = commons_[description.common];
                description.low = encodedAddress(cursor, common.encoding, address, true);
                description.high = description.low + encodedAddress(cursor, common.encoding, address, false);
                if (common.hasAugmentation) cursor.skip(cursor.uleb());
                const std::uint64_t used = cursor.position() - start;
                if (used > whole.size) throw FormatError("a description is too short");
                description.instructions = whole.sub(used, whole.size - used);
                if (description.low != 0 && description.low < description.high) descriptions_.push_back(description);
            } catch (const FormatError&) {
                // Only this function is without description.
            }
        }
        cursor.seek(start + whole.size);
    }
}

std::optional<FrameTable::Row> FrameTable::compute(const Description& description, std::uint64_t address) const {
    const Common& common = commons_[description.common];
    Row row;
    row.isSignalFrame = common.isSignalFrame;
    Row initial;
    std::vector<Row> remembered;
    std::uint64_t location = description.low;

    const auto rule = [](Rule::Kind kind, std::int64_t number = 0, ByteView expression = {}) {
        Rule result;
        result.kind = kind;
        result.number = number;
        result.expression = expression;
        return result;
    };
    const auto set = [&](std::uint64_t number, const Rule& value) {
        if (number < row.registers.size()) row.registers[number] = value;
    };
    const auto restore = [&](std::uint64_t number) {
        if (number < row.registers.size()) row.registers[number] = initial.registers[number];
    };
    // False as soon as the wanted address is passed.
    const auto run = [&](ByteView code) {
        Cursor cursor(code);
        while (!cursor.atEnd()) {
            const std::uint8_t byte = cursor.u8();
            const std::uint8_t low = byte & 0x3f;
            std::uint64_t advance = 0;
            switch (byte >> 6) {
                case 1: advance = low; break;
                case 2:
                    set(low, rule(Rule::Kind::Offset, static_cast<std::int64_t>(cursor.uleb()) * common.dataFactor));
                    continue;
                case 3: restore(low); continue;
                default: break;
            }
            if (byte >> 6 == 0) {
                switch (byte) {
                    case cfaNop: continue;
                    case cfaSetLoc: {
                        const std::uint64_t next = encodedAddress(cursor, common.encoding, 0, false);
                        if ((common.encoding & 0x70) != 0) throw FormatError("unsupported instruction");
                        if (next > address) return false;
                        location = next;
                        continue;
                    }
                    case cfaAdvanceLoc1: advance = cursor.u8(); break;
                    case cfaAdvanceLoc2: advance = cursor.u16(); break;
                    case cfaAdvanceLoc4: advance = cursor.u32(); break;
                    case cfaOffsetExtended: {
                        const std::uint64_t number = cursor.uleb();
                        set(number,
                            rule(Rule::Kind::Offset, static_cast<std::int64_t>(cursor.uleb()) * common.dataFactor));
                        continue;
                    }
                    case cfaOffsetExtendedSf: {
                        const std::uint64_t number = cursor.uleb();
                        set(number, rule(Rule::Kind::Offset, cursor.sleb() * common.dataFactor));
                        continue;
                    }
                    case cfaGnuNegativeOffsetExtended: {
                        const std::uint64_t number = cursor.uleb();
                        set(number,
                            rule(Rule::Kind::Offset, -static_cast<std::int64_t>(cursor.uleb()) * common.dataFactor));
                        continue;
                    }
                    case cfaValOffset: {
                        const std::uint64_t number = cursor.uleb();
                        set(number, rule(Rule::Kind::ValueOffset,
                                         static_cast<std::int64_t>(cursor.uleb()) * common.dataFactor));
                        continue;
                    }
                    case cfaValOffsetSf: {
                        const std::uint64_t number = cursor.uleb();
                        set(number, rule(Rule::Kind::ValueOffset, cursor.sleb() * common.dataFactor));
                        continue;
                    }
                    case cfaRestoreExtended: restore(cursor.uleb()); continue;
                    case cfaUndefined: set(cursor.uleb(), rule(Rule::Kind::Undefined)); continue;
                    case cfaSameValue: set(cursor.uleb(), rule(Rule::Kind::Same)); continue;
                    case cfaRegister: {
                        const std::uint64_t number = cursor.uleb();
                        set(number, rule(Rule::Kind::Register, static_cast<std::int64_t>(cursor.uleb())));
                        continue;
                    }
                    case cfaRememberState:
                        if (remembered.size() >= deepestRemembered) throw FormatError("too many remembered states");
                        remembered.push_back(row);
                        continue;
                    case cfaRestoreState:
                        if (remembered.empty()) throw FormatError("no remembered state");
                        row = remembered.back();
                        remembered.pop_back();
                        continue;
                    case cfaDefCfa:
                        row.frameRegister = static_cast<unsigned>(cursor.uleb());
                        row.frame = rule(Rule::Kind::Register, static_cast<std::int64_t>(cursor.uleb()));
                        continue;
                    case cfaDefCfaSf:
                        row.frameRegister = static_cast<unsigned>(cursor.uleb());
                        row.frame = rule(Rule::Kind::Register, cursor.sleb() * common.dataFactor);
                        continue;
                    case cfaDefCfaRegister: row.frameRegister = static_cast<unsigned>(cursor.uleb()); continue;
                    case cfaDefCfaOffset: row.frame.number = static_cast<std::int64_t>(cursor.uleb()); continue;
                    case cfaDefCfaOffsetSf: row.frame.number = cursor.sleb() * common.dataFactor; continue;
                    case cfaDefCfaExpression:
                        row.frame = rule(Rule::Kind::Value, 0, cursor.bytes(cursor.uleb()));
                        continue;
                    case cfaExpression: {
                        const std::uint64_t number = cursor.uleb();
                        set(number, rule(Rule::Kind::At, 0, cursor.bytes(cursor.uleb())));
                        continue;
                    }
                    case cfaValExpression: {
                        const std::uint64_t number = cursor.uleb();
                        set(number, rule(Rule::Kind::Value, 0, cursor.bytes(cursor.uleb())));
                        continue;
                    }
                    case cfaGnuArgsSize: cursor.uleb(); continue;
                    default: throw FormatError("unknown instruction");
                }
            }
            location += advance * common.codeFactor;
            if (location > address) return false;
        }
        return true;
    };

    try {
        run(common.instructions);
        location = description.low;
        initial = row;
        run(description.instructions);
    } catch (const FormatError&) {
        return std::nullopt;
    }
    return row;
}

const FrameTable::Row* FrameTable::rowAt(std::uint64_t address) {
    const auto known = rows_.find(address);
    if (known != rows_.end()) return known->second ? &*known->second : nullptr;
    std::optional<Row> row;
    auto next = std::upper_bound(descriptions_.begin(), descriptions_.end(), address,
                                 [](std::uint64_t value, const Description& entry) { return value < entry.low; });
    if (next != descriptions_.begin()) {
        const Description& candidate = *std::prev(next);
        if (address < candidate.high) row = compute(candidate, address);
    }
    if (rows_.size() > 100000) rows_.clear();
    const auto& stored = rows_[address] = std::move(row);
    return stored ? &*stored : nullptr;
}

std::optional<CallerFrame> FrameTable::caller(const FrameState& state, bool afterCall, std::uint64_t loadBias,
                                              const Memory& memory, bool& isOutermost) {
    isOutermost = false;
    // The return address can already belong to the next function if the call was the last instruction.
    const Row* row = rowAt(state.pc() - loadBias - (afterCall ? 1 : 0));
    if (!row) {
        // The first stack frame of a coroutine or a thread is often prepared by hand and "returns" to the beginning of
        // a function that was never called.
        const std::uint64_t address = state.pc() - loadBias;
        const auto same = std::lower_bound(descriptions_.begin(), descriptions_.end(), address,
                                           [](const Description& entry, std::uint64_t value) { return entry.low < value; });
        isOutermost = afterCall && same != descriptions_.end() && same->low == address;
        return std::nullopt;
    }

    Registers registers;
    registers.general = state.general;
    ExpressionContext context;
    context.memory = &memory;
    context.registers = &registers;
    context.loadBias = loadBias;

    std::uint64_t frameAddress = 0;
    if (row->frame.kind == Rule::Kind::Register) {
        if (row->frameRegister >= state.general.size() || !state.has(row->frameRegister)) return std::nullopt;
        frameAddress = state.general[row->frameRegister] + static_cast<std::uint64_t>(row->frame.number);
    } else if (row->frame.kind == Rule::Kind::Value) {
        const auto value = evaluateNumber(row->frame.expression, context);
        if (!value) return std::nullopt;
        frameAddress = *value;
    } else {
        return std::nullopt;
    }

    CallerFrame result;
    result.frameAddress = frameAddress;
    result.wasInterrupted = row->isSignalFrame;
    for (unsigned number = 0; number < row->registers.size(); ++number) {
        const Rule& rule = row->registers[number];
        const std::uint64_t place = frameAddress + static_cast<std::uint64_t>(rule.number);
        switch (rule.kind) {
            case Rule::Kind::Unspecified:
                if (isPreserved(number) && state.has(number)) result.state.set(number, state.general[number]);
                break;
            case Rule::Kind::Undefined:
                if (number == Registers::rip) {
                    isOutermost = true;
                    return std::nullopt;
                }
                break;
            case Rule::Kind::Same:
                if (state.has(number)) result.state.set(number, state.general[number]);
                break;
            case Rule::Kind::Offset:
                if (const auto value = memory.value<std::uint64_t>(place)) result.state.set(number, *value);
                break;
            case Rule::Kind::ValueOffset: result.state.set(number, place); break;
            case Rule::Kind::Register:
                if (rule.number >= 0 && rule.number < 17 && state.has(static_cast<unsigned>(rule.number)))
                    result.state.set(number, state.general[static_cast<std::size_t>(rule.number)]);
                break;
            case Rule::Kind::At:
                if (const auto address = evaluateNumber(rule.expression, context, frameAddress))
                    if (const auto value = memory.value<std::uint64_t>(*address)) result.state.set(number, *value);
                break;
            case Rule::Kind::Value:
                if (const auto value = evaluateNumber(rule.expression, context, frameAddress))
                    result.state.set(number, *value);
                break;
        }
    }
    if (!result.state.has(Registers::rsp)) result.state.set(Registers::rsp, frameAddress);
    if (!result.state.has(Registers::rip)) return std::nullopt;
    if (result.state.pc() == 0) {
        isOutermost = true;
        return std::nullopt;
    }
    return result;
}

}  // namespace calltrace
