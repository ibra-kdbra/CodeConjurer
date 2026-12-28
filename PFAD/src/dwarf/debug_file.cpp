#include "dwarf/debug_file.h"

#include <algorithm>
#include <filesystem>
#include <system_error>

namespace calltrace {

namespace {

constexpr std::size_t longestPath = 4096;

std::string hexadecimal(const std::vector<std::uint8_t>& bytes) {
    static const char digits[] = "0123456789abcdef";
    std::string out;
    for (const std::uint8_t byte : bytes) {
        out += digits[byte >> 4];
        out += digits[byte & 15];
    }
    return out;
}

std::string directoryOf(const std::string& path) {
    std::error_code failure;
    std::filesystem::path absolute = std::filesystem::canonical(path, failure);
    if (failure) absolute = std::filesystem::absolute(path, failure);
    return absolute.parent_path().string();
}

bool isScopeTag(std::uint16_t tag) {
    switch (tag) {
        case dw::tagNamespace:
        case dw::tagModule:
        case dw::tagClassType:
        case dw::tagStructureType:
        case dw::tagInterfaceType:
        case dw::tagUnionType:
        case dw::tagEnumerationType:
        case dw::tagSubprogram:
        case dw::tagLexicalBlock:
        case dw::tagInlinedSubroutine: return true;
        default: return false;
    }
}

}  // namespace

// ---------------------------------------------------------------------------------------------------------------------
// Attribute

bool Attribute::isBlock() const {
    return form == dw::formExprloc || form == dw::formBlock || form == dw::formBlock1 || form == dw::formBlock2 ||
           form == dw::formBlock4;
}

bool Attribute::isSectionOffset() const {
    // Up to version 3 there was no form of its own for this purpose.
    return form == dw::formSecOffset || form == dw::formLoclistx || form == dw::formRnglistx ||
           (unit->version < 4 && (form == dw::formData4 || form == dw::formData8));
}

bool Attribute::isAddress() const {
    switch (form) {
        case dw::formAddr:
        case dw::formAddrx:
        case dw::formAddrx1:
        case dw::formAddrx2:
        case dw::formAddrx3:
        case dw::formAddrx4:
        case dw::formGnuAddrIndex: return true;
        default: return false;
    }
}

bool Attribute::isConstant() const {
    switch (form) {
        case dw::formData1:
        case dw::formData2:
        case dw::formData4:
        case dw::formData8:
        case dw::formSdata:
        case dw::formUdata:
        case dw::formImplicitConst: return true;
        default: return false;
    }
}

std::uint64_t Attribute::address() const { return form == dw::formAddr ? number : unit->addressByIndex(number); }

std::string_view Attribute::text() const {
    const DebugFile& file = *unit->file;
    switch (form) {
        case dw::formString: return inlineText;
        case dw::formStrp: return Cursor(file.strings_, number).text();
        case dw::formLineStrp: return Cursor(file.lineStrings_, number).text();
        case dw::formStrx:
        case dw::formStrx1:
        case dw::formStrx2:
        case dw::formStrx3:
        case dw::formStrx4:
        case dw::formGnuStrIndex: {
            if (number > file.stringOffsets_.size) throw FormatError("a name has an invalid number");
            Cursor cursor(file.stringOffsets_, unit->stringOffsetsBase + number * unit->offsetSize);
            return Cursor(file.strings_, cursor.offset(unit->offsetSize)).text();
        }
        case dw::formGnuStrpAlt:
        case dw::formStrpSup: {
            DebugFile* alternate = unit->file->owner().alternateFile();
            if (!alternate) return {};
            return Cursor(alternate->strings_, number).text();
        }
        default: return {};
    }
}

std::optional<Die> Attribute::reference() const {
    switch (form) {
        case dw::formRef1:
        case dw::formRef2:
        case dw::formRef4:
        case dw::formRef8:
        case dw::formRefUdata: return unit->dieAt(unit->begin + number);
        case dw::formRefAddr: {
            const Unit* target = unit->file->unitContaining(number, false);
            if (!target) throw FormatError("a reference leads to no unit");
            return target->dieAt(number);
        }
        case dw::formRefSig8: {
            const Unit* target = unit->file->owner().typeUnit(number);
            if (!target) return std::nullopt;
            return target->dieAt(target->begin + target->typeOffset);
        }
        case dw::formGnuRefAlt:
        case dw::formRefSup4:
        case dw::formRefSup8: {
            DebugFile* alternate = unit->file->owner().alternateFile();
            const Unit* target = alternate ? alternate->unitContaining(number, false) : nullptr;
            if (!target) return std::nullopt;
            return target->dieAt(number);
        }
        default: return std::nullopt;
    }
}

// ---------------------------------------------------------------------------------------------------------------------
// Die

std::optional<Attribute> Die::find(std::uint16_t name) const {
    const AttributeSpec* specs = unit_->abbreviations->specs.data() + abbreviation_->firstSpec;
    std::uint32_t last = 0;
    while (last < abbreviation_->specCount && specs[last].name != name) ++last;
    if (last == abbreviation_->specCount) return std::nullopt;
    Cursor cursor(unit_->section, attributesAt_);
    for (std::uint32_t i = 0; i < last; ++i) unit_->decode(cursor, specs[i].form, specs[i].implicitValue);
    return unit_->decode(cursor, specs[last].form, specs[last].implicitValue);
}

std::optional<Attribute> Die::findInherited(std::uint16_t name) const {
    Die current = *this;
    for (int step = 0; step < 8; ++step) {
        if (const auto value = current.find(name)) return value;
        auto next = current.find(dw::atAbstractOrigin);
        if (!next) next = current.find(dw::atSpecification);
        if (!next) return std::nullopt;
        const auto target = next->reference();
        if (!target) return std::nullopt;
        current = *target;
    }
    return std::nullopt;
}

bool Die::flag(std::uint16_t name) const {
    const auto value = find(name);
    return value && value->flag();
}

std::string_view Die::name() const {
    const auto value = find(dw::atName);
    return value ? value->text() : std::string_view{};
}

std::uint64_t Die::endOfAttributes() const {
    return visitAttributes([](std::uint16_t, const Attribute&) {});
}

// ---------------------------------------------------------------------------------------------------------------------
// Unit

Attribute Unit::decode(Cursor& cursor, std::uint16_t form, std::int64_t implicitValue) const {
    Attribute value;
    value.unit = this;
    if (form == dw::formIndirect) {
        const std::uint64_t actual = cursor.uleb();
        if (actual == dw::formIndirect || actual == dw::formImplicitConst || actual > 0xffff)
            throw FormatError("an attribute has an invalid form");
        form = static_cast<std::uint16_t>(actual);
    }
    value.form = form;
    switch (form) {
        case dw::formAddr: value.number = cursor.u64(); break;
        case dw::formData1:
        case dw::formRef1:
        case dw::formFlag:
        case dw::formStrx1:
        case dw::formAddrx1: value.number = cursor.u8(); break;
        case dw::formData2:
        case dw::formRef2:
        case dw::formStrx2:
        case dw::formAddrx2: value.number = cursor.u16(); break;
        case dw::formStrx3:
        case dw::formAddrx3: value.number = cursor.unsignedOf(3); break;
        case dw::formData4:
        case dw::formRef4:
        case dw::formStrx4:
        case dw::formAddrx4:
        case dw::formRefSup4: value.number = cursor.u32(); break;
        case dw::formData8:
        case dw::formRef8:
        case dw::formRefSig8:
        case dw::formRefSup8: value.number = cursor.u64(); break;
        case dw::formData16: value.block = cursor.bytes(16); break;
        case dw::formSdata: value.number = static_cast<std::uint64_t>(cursor.sleb()); break;
        case dw::formUdata:
        case dw::formRefUdata:
        case dw::formStrx:
        case dw::formAddrx:
        case dw::formLoclistx:
        case dw::formRnglistx:
        case dw::formGnuAddrIndex:
        case dw::formGnuStrIndex: value.number = cursor.uleb(); break;
        case dw::formString: value.inlineText = cursor.text(); break;
        case dw::formStrp:
        case dw::formLineStrp:
        case dw::formSecOffset:
        case dw::formStrpSup:
        case dw::formGnuRefAlt:
        case dw::formGnuStrpAlt: value.number = cursor.offset(offsetSize); break;
        case dw::formRefAddr: value.number = version == 2 ? cursor.u64() : cursor.offset(offsetSize); break;
        case dw::formBlock1: value.block = cursor.bytes(cursor.u8()); break;
        case dw::formBlock2: value.block = cursor.bytes(cursor.u16()); break;
        case dw::formBlock4: value.block = cursor.bytes(cursor.u32()); break;
        case dw::formBlock:
        case dw::formExprloc: value.block = cursor.bytes(cursor.uleb()); break;
        case dw::formFlagPresent: value.number = 1; break;
        case dw::formImplicitConst: value.number = static_cast<std::uint64_t>(implicitValue); break;
        default: throw FormatError("an attribute has the unknown form " + std::to_string(form));
    }
    return value;
}

std::optional<Die> Unit::dieAt(std::uint64_t offset) const {
    if (offset < firstDie || offset >= end) throw FormatError("a reference leads out of its unit");
    Cursor cursor(section, offset);
    const std::uint64_t code = cursor.uleb();
    if (code == 0) return std::nullopt;
    Die die;
    die.unit_ = this;
    die.offset_ = offset;
    die.attributesAt_ = cursor.position();
    die.abbreviation_ = abbreviations->find(code);
    if (!die.abbreviation_) throw FormatError("an entry has the unknown abbreviation " + std::to_string(code));
    return die;
}

Die Unit::root() const {
    const auto die = dieAt(firstDie);
    if (!die) throw FormatError("a unit is empty");
    return *die;
}

bool Unit::isC() const {
    switch (language) {
        case 0x01:  // C89
        case 0x02:  // C
        case 0x0c:  // C99
        case 0x1d:  // C11
        case 0x2c:  // C17
        case 0x3e:  // C23
            return true;
        default: return false;
    }
}

std::uint64_t Unit::endOfTree(const Die& die) const {
    std::uint64_t sibling = 0;
    std::uint64_t position = die.visitAttributes([&](std::uint16_t name, const Attribute& value) {
        if (name == dw::atSibling) sibling = begin + value.number;
    });
    if (!die.hasChildren()) return position;
    if (sibling > position && sibling <= end) return sibling;
    for (std::uint64_t depth = 1; depth > 0;) {
        file->owner().charge(1);
        if (position >= end) throw FormatError("a list of entries has no end");
        const auto next = dieAt(position);
        if (!next) {
            --depth;
            ++position;
            continue;
        }
        position = next->endOfAttributes();
        if (next->hasChildren()) ++depth;
    }
    return position;
}

void Unit::forEachChild(const Die& parent, const std::function<bool(const Die&)>& visitor) const {
    if (!parent.hasChildren()) return;
    std::uint64_t position = parent.endOfAttributes();
    while (position < end) {
        file->owner().charge(1);
        const auto child = dieAt(position);
        if (!child || !visitor(*child)) return;
        position = endOfTree(*child);
    }
}

const std::vector<Scope>& Unit::scopes() const {
    if (scopes_) return *scopes_;
    std::vector<Scope> found;
    std::vector<std::int32_t> open;  // -1 for entries with children that give no name
    std::int32_t innermost = -1;
    std::uint64_t position = firstDie;
    while (position < end) {
        file->owner().charge(1);
        const auto die = dieAt(position);
        if (!die) {
            ++position;
            if (open.empty()) break;
            if (open.back() >= 0) {
                Scope& scope = found[static_cast<std::size_t>(open.back())];
                scope.end = position;
                innermost = scope.parent;
            }
            open.pop_back();
            if (open.empty()) break;
            continue;
        }
        const std::uint64_t start = position;
        position = die->endOfAttributes();
        if (!die->hasChildren()) {
            if (open.empty()) break;
            continue;
        }
        if (isScopeTag(die->tag())) {
            found.push_back({start, end, innermost});
            innermost = static_cast<std::int32_t>(found.size() - 1);
            open.push_back(innermost);
        } else {
            open.push_back(-1);
        }
    }
    scopes_ = std::move(found);
    return *scopes_;
}

std::optional<Die> Unit::enclosingScope(const Die& die) const {
    const auto& all = scopes();
    auto next = std::lower_bound(all.begin(), all.end(), die.offset(),
                                 [](const Scope& scope, std::uint64_t offset) { return scope.begin < offset; });
    std::int32_t index = static_cast<std::int32_t>(next - all.begin()) - 1;
    while (index >= 0) {
        const Scope& scope = all[static_cast<std::size_t>(index)];
        if (die.offset() < scope.end) return dieAt(scope.begin);
        file->owner().charge(1);
        index = scope.parent;
    }
    return std::nullopt;
}

std::uint64_t Unit::addressByIndex(std::uint64_t index) const {
    const Unit& owner = skeleton ? *skeleton : *this;
    const ByteView table = owner.file->addresses_;
    if (index > table.size / 8) throw FormatError("an address has an invalid number");
    return Cursor(table, owner.addressBase + index * 8).u64();
}

std::vector<AddressRange> Unit::ranges(const Attribute& attribute) const {
    std::vector<AddressRange> out;
    DebugInformation& owner = file->owner();
    std::uint64_t base = lowAddress;
    const auto add = [&](std::uint64_t low, std::uint64_t high) {
        owner.charge(4);
        if (low < high) out.push_back({low, high});
        if (out.size() > 100000) throw FormatError("a function consists of too many parts");
    };
    if (version < 5) {
        const Unit& holder = skeleton ? *skeleton : *this;
        Cursor cursor(holder.file->ranges_, attribute.number + (skeleton ? skeleton->oldRangesBase : 0));
        for (;;) {
            owner.charge(1);
            const std::uint64_t low = cursor.u64();
            const std::uint64_t high = cursor.u64();
            if (low == 0 && high == 0) return out;
            if (low == ~std::uint64_t{0}) {
                base = high;
            } else {
                add(base + low, base + high);
            }
        }
    }
    std::uint64_t offset = attribute.number;
    if (attribute.form == dw::formRnglistx) {
        if (attribute.number > file->rangeLists_.size) throw FormatError("a range list has an invalid number");
        offset = rangeListsBase +
                 Cursor(file->rangeLists_, rangeListsBase + attribute.number * offsetSize).offset(offsetSize);
    }
    Cursor cursor(file->rangeLists_, offset);
    for (;;) {
        owner.charge(1);
        switch (cursor.u8()) {
            case dw::rleEnd: return out;
            case dw::rleBaseAddressx: base = addressByIndex(cursor.uleb()); break;
            case dw::rleStartxEndx: {
                const std::uint64_t low = addressByIndex(cursor.uleb());
                add(low, addressByIndex(cursor.uleb()));
                break;
            }
            case dw::rleStartxLength: {
                const std::uint64_t low = addressByIndex(cursor.uleb());
                add(low, low + cursor.uleb());
                break;
            }
            case dw::rleOffsetPair: {
                const std::uint64_t low = cursor.uleb();
                add(base + low, base + cursor.uleb());
                break;
            }
            case dw::rleBaseAddress: base = cursor.u64(); break;
            case dw::rleStartEnd: {
                const std::uint64_t low = cursor.u64();
                add(low, cursor.u64());
                break;
            }
            case dw::rleStartLength: {
                const std::uint64_t low = cursor.u64();
                add(low, low + cursor.uleb());
                break;
            }
            default: throw FormatError("a range list has an unknown entry");
        }
    }
}

std::optional<ByteView> Unit::locationAt(const Attribute& attribute, std::uint64_t address) const {
    DebugInformation& owner = file->owner();
    std::uint64_t base = lowAddress;
    if (version < 5 && skeleton) {
        // The form used by GCC and Clang in .dwo files before version 5.
        Cursor cursor(file->locations_, oldLocationsBase + attribute.number);
        for (;;) {
            owner.charge(1);
            std::uint64_t low = 0;
            std::uint64_t high = 0;
            switch (cursor.u8()) {
                case 0: return std::nullopt;
                case 1: base = addressByIndex(cursor.uleb()); continue;
                case 2:
                    low = addressByIndex(cursor.uleb());
                    high = addressByIndex(cursor.uleb());
                    break;
                case 3:
                    low = addressByIndex(cursor.uleb());
                    high = low + cursor.u32();
                    break;
                case 4:
                    low = base + cursor.u32();
                    high = base + cursor.u32();
                    break;
                default: throw FormatError("a location list has an unknown entry");
            }
            const ByteView expression = cursor.bytes(cursor.u16());
            if (address >= low && address < high) return expression;
        }
    }
    if (version < 5) {
        Cursor cursor(file->locations_, attribute.number);
        for (;;) {
            owner.charge(1);
            const std::uint64_t low = cursor.u64();
            const std::uint64_t high = cursor.u64();
            if (low == 0 && high == 0) return std::nullopt;
            if (low == ~std::uint64_t{0}) {
                base = high;
                continue;
            }
            const ByteView expression = cursor.bytes(cursor.u16());
            if (address >= base + low && address < base + high) return expression;
        }
    }
    std::uint64_t offset = attribute.number;
    if (attribute.form == dw::formLoclistx) {
        if (attribute.number > file->locationLists_.size) throw FormatError("a location list has an invalid number");
        offset = locationListsBase +
                 Cursor(file->locationLists_, locationListsBase + attribute.number * offsetSize).offset(offsetSize);
    }
    Cursor cursor(file->locationLists_, offset);
    std::optional<ByteView> fallback;
    for (;;) {
        owner.charge(1);
        std::uint64_t low = 0;
        std::uint64_t high = 0;
        switch (cursor.u8()) {
            case dw::lleEnd: return fallback;
            case dw::lleBaseAddressx: base = addressByIndex(cursor.uleb()); continue;
            case dw::lleStartxEndx:
                low = addressByIndex(cursor.uleb());
                high = addressByIndex(cursor.uleb());
                break;
            case dw::lleStartxLength:
                low = addressByIndex(cursor.uleb());
                high = low + cursor.uleb();
                break;
            case dw::lleOffsetPair:
                low = base + cursor.uleb();
                high = base + cursor.uleb();
                break;
            case dw::lleDefaultLocation: fallback = cursor.bytes(cursor.uleb()); continue;
            case dw::lleBaseAddress: base = cursor.u64(); continue;
            case dw::lleStartEnd:
                low = cursor.u64();
                high = cursor.u64();
                break;
            case dw::lleStartLength:
                low = cursor.u64();
                high = low + cursor.uleb();
                break;
            case dw::lleGnuViewPair:
                cursor.uleb();
                cursor.uleb();
                continue;
            default: throw FormatError("a location list has an unknown entry");
        }
        const ByteView expression = cursor.bytes(cursor.uleb());
        if (address >= low && address < high) return expression;
    }
}

const FileTable& Unit::fileTable() const {
    if (fileTable_) return *fileTable_;
    fileTable_.emplace();
    // A unit in a .dwo file uses the table of the unit in the program; a type unit there has a table of its own.
    const Unit& holder = skeleton && type != dw::unitSplitType && type != dw::unitType ? *skeleton : *this;
    if (!holder.lineOffset) return *fileTable_;
    DebugFile& source = *holder.file;
    DebugInformation& owner = source.owner();

    Cursor cursor(source.line_, *holder.lineOffset);
    unsigned offsets = 4;
    std::uint64_t length = cursor.u32();
    if (length == 0xffffffff) {
        offsets = 8;
        length = cursor.u64();
    }
    FileTable table;
    table.version = cursor.u16();
    if (table.version < 2 || table.version > 5)
        throw FormatError("the line number table has the unknown version " + std::to_string(table.version));
    if (table.version == 5) cursor.skip(2);  // sizes of addresses and segments
    cursor.offset(offsets);                  // length of the header
    cursor.skip(table.version >= 4 ? 5 : 4);
    const std::uint8_t firstSpecial = cursor.u8();
    if (firstSpecial > 0) cursor.skip(firstSpecial - 1u);

    if (table.version < 5) {
        std::vector<std::string_view> directories{holder.compileDirectory};
        for (std::string_view name = cursor.text(); !name.empty(); name = cursor.text()) directories.push_back(name);
        for (std::string_view name = cursor.text(); !name.empty(); name = cursor.text()) {
            const std::uint64_t directory = cursor.uleb();
            cursor.uleb();
            cursor.uleb();
            table.files.push_back(
                {name, directory < directories.size() ? directories[directory] : std::string_view{}});
        }
        owner.charge(directories.size() + table.files.size());
    } else {
        struct Column {
            std::uint64_t content;
            std::uint64_t form;
        };
        const auto readList = [&](const std::function<void(std::string_view, std::uint64_t)>& add) {
            std::vector<Column> columns(cursor.u8());
            for (Column& column : columns) {
                column.content = cursor.uleb();
                column.form = cursor.uleb();
            }
            const std::uint64_t count = cursor.uleb();
            if (count > 0 && columns.empty()) throw FormatError("the line number table is damaged");
            for (std::uint64_t i = 0; i < count; ++i) {
                owner.charge(1);
                std::string_view path;
                std::uint64_t directory = 0;
                for (const Column& column : columns) {
                    std::uint64_t number = 0;
                    std::string_view text;
                    switch (column.form) {
                        case dw::formString: text = cursor.text(); break;
                        case dw::formLineStrp:
                            text = Cursor(source.lineStrings_, cursor.offset(offsets)).text();
                            break;
                        case dw::formStrp: text = Cursor(source.strings_, cursor.offset(offsets)).text(); break;
                        case dw::formUdata: number = cursor.uleb(); break;
                        case dw::formData1: number = cursor.u8(); break;
                        case dw::formData2: number = cursor.u16(); break;
                        case dw::formData4: number = cursor.u32(); break;
                        case dw::formData8: number = cursor.u64(); break;
                        case dw::formData16: cursor.skip(16); break;
                        case dw::formBlock: cursor.skip(cursor.uleb()); break;
                        default: throw FormatError("the line number table has an unknown form");
                    }
                    if (column.content == 1) path = text;
                    if (column.content == 2) directory = number;
                }
                add(path, directory);
            }
        };
        std::vector<std::string_view> directories;
        readList([&](std::string_view path, std::uint64_t) { directories.push_back(path); });
        readList([&](std::string_view path, std::uint64_t directory) {
            table.files.push_back(
                {path, directory < directories.size() ? directories[directory] : std::string_view{}});
        });
    }
    fileTable_ = std::move(table);
    return *fileTable_;
}

Unit::SourcePath Unit::sourcePath(std::uint64_t index) const {
    const FileTable& table = fileTable();
    if (table.version < 5) {
        if (index == 0) return {};
        --index;
    }
    if (index >= table.files.size()) return {};
    const FileEntry& entry = table.files[index];
    if (entry.name.size() > longestPath || entry.directory.size() > longestPath) return {};

    namespace fs = std::filesystem;
    const std::string_view home = skeleton ? skeleton->compileDirectory : compileDirectory;
    const fs::path start(home.size() > longestPath ? std::string_view{} : home);
    const fs::path relative = fs::path(entry.directory) / fs::path(entry.name);
    const fs::path complete = (start / relative).lexically_normal();
    SourcePath result;
    result.full = complete.string();
    std::string prefix = start.lexically_normal().string();
    if (!prefix.empty() && prefix.back() != '/') prefix += '/';
    const bool inside = prefix.size() > 1 && result.full.compare(0, prefix.size(), prefix) == 0;
    result.shown = inside ? result.full.substr(prefix.size()) : result.full;
    return result;
}

// ---------------------------------------------------------------------------------------------------------------------
// DebugFile

DebugFile::DebugFile(DebugInformation& owner, std::shared_ptr<ElfFile> file, bool split)
    : owner_(owner), file_(std::move(file)), split_(split) {
    info_ = section(".debug_info");
    types_ = section(".debug_types");
    abbreviations_ = section(".debug_abbrev");
    strings_ = section(".debug_str");
    line_ = section(".debug_line");
    stringOffsets_ = section(".debug_str_offsets");
    rangeLists_ = section(".debug_rnglists");
    locations_ = section(".debug_loc");
    locationLists_ = section(".debug_loclists");
    if (!split_) {
        lineStrings_ = section(".debug_line_str");
        addresses_ = section(".debug_addr");
        ranges_ = section(".debug_ranges");
    }
}

ByteView DebugFile::section(const char* name) { return file_->contents(split_ ? std::string(name) + ".dwo" : name); }

const AbbreviationTable& DebugFile::abbreviationsAt(std::uint64_t offset) {
    auto& slot = tables_[offset];
    if (slot) return *slot;
    auto table = std::make_unique<AbbreviationTable>();
    Cursor cursor(abbreviations_, offset);
    for (;;) {
        const std::uint64_t code = cursor.uleb();
        if (code == 0) break;
        Abbreviation entry;
        const std::uint64_t tag = cursor.uleb();
        entry.tag = tag > 0xffff ? 0 : static_cast<std::uint16_t>(tag);
        entry.hasChildren = cursor.u8() != 0;
        entry.firstSpec = static_cast<std::uint32_t>(table->specs.size());
        for (;;) {
            const std::uint64_t name = cursor.uleb();
            const std::uint64_t form = cursor.uleb();
            if (name == 0 && form == 0) break;
            if (form > 0xffff) throw FormatError("an attribute has an invalid form");
            AttributeSpec spec;
            spec.name = name > 0xffff ? 0 : static_cast<std::uint16_t>(name);
            spec.form = static_cast<std::uint16_t>(form);
            if (form == dw::formImplicitConst) spec.implicitValue = cursor.sleb();
            table->specs.push_back(spec);
            owner_.charge(1);
        }
        entry.specCount = static_cast<std::uint32_t>(table->specs.size()) - entry.firstSpec;
        owner_.charge(1);
        if (code == table->inOrder.size() + 1) {
            table->inOrder.push_back(entry);
        } else {
            table->others.emplace(code, entry);
        }
    }
    slot = std::move(table);
    return *slot;
}

void DebugFile::readPackageIndex(const char* name) {
    const ByteView data = file_->contents(name);
    if (data.empty()) return;
    Cursor cursor(data);
    const std::uint32_t version = cursor.u32() & 0xffff;
    if (version != 2 && version != 5) throw FormatError("the package index has an unknown version");
    const std::uint64_t columns = cursor.u32();
    const std::uint64_t rows = cursor.u32();
    const std::uint64_t slots = cursor.u32();
    cursor.skip(slots * 12);
    std::vector<std::uint32_t> kinds;
    for (std::uint64_t i = 0; i < columns; ++i) kinds.push_back(cursor.u32());
    for (std::uint64_t row = 0; row < rows; ++row) {
        owner_.charge(1);
        Contribution part;
        std::uint64_t unit = 0;
        for (const std::uint32_t kind : kinds) {
            const std::uint32_t offset = cursor.u32();
            switch (kind) {
                case 1: unit = offset; break;
                case 2: unit = offset | std::uint64_t{1} << 63; break;  // .debug_types.dwo
                case 3: part.abbreviations = offset; break;
                case 4: part.line = offset; break;
                case 5: part.locations = offset; break;
                case 6: part.stringOffsets = offset; break;
                case 8: part.rangeLists = version == 5 ? offset : 0; break;
                default: break;
            }
        }
        package_[unit] = part;
    }
}

void DebugFile::loadUnits() {
    if (split_) {
        readPackageIndex(".debug_cu_index");
        readPackageIndex(".debug_tu_index");
    }
    loadUnitsOf(info_, false);
    loadUnitsOf(types_, true);
}

void DebugFile::loadUnitsOf(ByteView data, bool types) {
    Cursor cursor(data);
    while (!cursor.atEnd()) {
        auto unit = std::make_unique<Unit>();
        unit->file = this;
        unit->section = data;
        unit->inTypesSection = types;
        unit->begin = cursor.position();
        std::uint64_t length = 0;
        try {
            length = cursor.u32();
            if (length == 0) continue;  // padding
            if (length == 0xffffffff) {
                length = cursor.u64();
                unit->offsetSize = 8;
            } else if (length >= 0xfffffff0) {
                throw FormatError("a unit has an invalid length");
            }
            if (length > cursor.size() - cursor.position()) throw FormatError("a unit is longer than its section");
        } catch (const FormatError& problem) {
            owner_.warn(file_->path() + ": the debug information from byte " + std::to_string(unit->begin) +
                        " on cannot be read (" + problem.what() + ")");
            return;
        }
        unit->end = cursor.position() + length;
        const std::uint64_t next = unit->end;
        try {
            Contribution part;
            const auto known = package_.find(unit->begin | std::uint64_t{types} << 63);
            if (known != package_.end()) part = known->second;

            unit->version = cursor.u16();
            if (unit->version < 2 || unit->version > 5)
                throw FormatError("DWARF version " + std::to_string(unit->version) + " is not supported");
            std::uint64_t abbreviations = 0;
            unsigned addressSize = 0;
            if (unit->version == 5) {
                unit->type = cursor.u8();
                addressSize = cursor.u8();
                abbreviations = cursor.offset(unit->offsetSize);
                if (unit->type == dw::unitSkeleton || unit->type == dw::unitSplitCompile) unit->splitId = cursor.u64();
            } else {
                abbreviations = cursor.offset(unit->offsetSize);
                addressSize = cursor.u8();
                unit->type = types ? dw::unitType : dw::unitCompile;
            }
            if (unit->type == dw::unitType || unit->type == dw::unitSplitType) {
                unit->signature = cursor.u64();
                unit->typeOffset = cursor.offset(unit->offsetSize);
            }
            if (addressSize != 8) throw FormatError("addresses are not 8 bytes long");
            unit->firstDie = cursor.position();
            unit->abbreviations = &abbreviationsAt(part.abbreviations + abbreviations);
            if (split_) {
                const std::uint64_t headerSize = unit->offsetSize == 8 ? 16 : 8;
                unit->stringOffsetsBase = part.stringOffsets + (unit->version == 5 ? headerSize : 0);
                unit->locationListsBase = part.locations + headerSize + 4;
                unit->rangeListsBase = part.rangeLists + headerSize + 4;
                unit->oldLocationsBase = part.locations;
            }
            readRoot(*unit);
            if (split_ && unit->lineOffset) *unit->lineOffset += part.line;
            units_.push_back(std::move(unit));
        } catch (const FormatError& problem) {
            const std::string name = unit->name.empty() ? "the unit at byte " + std::to_string(unit->begin)
                                                        : std::string(unit->name.substr(0, longestPath));
            owner_.warn(file_->path() + ": the debug information of " + name + " cannot be read (" + problem.what() +
                        ")");
        }
        cursor.seek(next);
    }
}

void DebugFile::readRoot(Unit& unit) {
    if (unit.firstDie >= unit.end) throw FormatError("a unit is empty");
    const Die root = unit.root();
    // Names and addresses can be stored as numbers whose meaning depends on a later attribute of the same entry.
    root.visitAttributes([&](std::uint16_t name, const Attribute& value) {
        switch (name) {
            case dw::atStringOffsetsBase: unit.stringOffsetsBase = value.number; break;
            case dw::atAddressBase:
            case dw::atGnuAddressBase: unit.addressBase = value.number; break;
            case dw::atRangeListsBase: unit.rangeListsBase = value.number; break;
            case dw::atGnuRangesBase: unit.oldRangesBase = value.number; break;
            case dw::atLocationListsBase: unit.locationListsBase = value.number; break;
            case dw::atStatementList: unit.lineOffset = value.number; break;
            case dw::atLanguage: unit.language = static_cast<unsigned>(value.number); break;
            case dw::atGnuDwoId: unit.splitId = value.number; break;
            default: break;
        }
    });
    root.visitAttributes([&](std::uint16_t name, const Attribute& value) {
        switch (name) {
            case dw::atName: unit.name = value.text(); break;
            case dw::atCompileDirectory: unit.compileDirectory = value.text(); break;
            case dw::atProducer: unit.producer = value.text(); break;
            case dw::atDwoName:
            case dw::atGnuDwoName:
                if (!split_) unit.splitName = value.text();
                break;
            case dw::atLowPc:
                if (value.isAddress() && !split_) unit.lowAddress = value.address();
                break;
            default: break;
        }
    });
}

const Unit* DebugFile::unitContaining(std::uint64_t offset, bool inTypesSection) const {
    // The units of both sections stand one after the other, each part ordered by offset.
    const auto begin = units_.begin();
    const auto middle = std::partition_point(begin, units_.end(),
                                             [](const std::unique_ptr<Unit>& unit) { return !unit->inTypesSection; });
    const auto from = inTypesSection ? middle : begin;
    const auto to = inTypesSection ? units_.end() : middle;
    const auto next = std::upper_bound(from, to, offset, [](std::uint64_t value, const std::unique_ptr<Unit>& unit) {
        return value < unit->begin;
    });
    if (next == from) return nullptr;
    const Unit* unit = std::prev(next)->get();
    return offset < unit->end ? unit : nullptr;
}

// ---------------------------------------------------------------------------------------------------------------------
// DebugInformation

DebugInformation::DebugInformation(std::shared_ptr<ElfFile> program, std::string debugDirectory, WarningHandler warn)
    : debugDirectory_(std::move(debugDirectory)), warn_(std::move(warn)), program_(std::move(program)) {
    constexpr std::uint64_t base = 20'000'000;
    workLimit_ = base;
    std::shared_ptr<ElfFile> source = program_;
    if (!program_->find(".debug_info") && !program_->find(".zdebug_info"))
        if (auto separate = findSeparateFile(*program_)) source = separate;
    main_ = std::make_unique<DebugFile>(*this, source, false);
    std::uint64_t total = 0;
    for (const ByteView view : {main_->info_, main_->types_, main_->abbreviations_, main_->strings_, main_->line_,
                                main_->lineStrings_, main_->rangeLists_, main_->ranges_})
        total += view.size;
    workLimit_ = base + 64 * total;
    main_->loadUnits();
    registerTypeUnits(*main_);
}

std::shared_ptr<ElfFile> DebugInformation::findSeparateFile(ElfFile& program) const {
    const auto id = program.buildId();
    if (id.size() > 1) {
        const std::string text = hexadecimal(id);
        const std::string path = debugDirectory_ + "/.build-id/" + text.substr(0, 2) + "/" + text.substr(2) + ".debug";
        try {
            auto file = ElfFile::open(path);
            if (file->buildId() == id) return file;
            warn_(path + ": this file belongs to another version of the program and is not used");
        } catch (const std::system_error&) {
        } catch (const FormatError& problem) {
            warn_(path + ": " + problem.what());
        }
    }
    const auto link = program.debugLink();
    if (!link || link->name.empty()) return nullptr;
    const std::string directory = directoryOf(program.path());
    for (const std::string& path :
         {directory + "/" + link->name, directory + "/.debug/" + link->name,
          debugDirectory_ + directory + "/" + link->name}) {
        try {
            auto file = ElfFile::open(path);
            if (file->crcOfFile() == link->crc) return file;
            warn_(path + ": this file belongs to another version of the program and is not used");
        } catch (const std::system_error&) {
        } catch (const FormatError& problem) {
            warn_(path + ": " + problem.what());
        }
    }
    return nullptr;
}

void DebugInformation::registerTypeUnits(const DebugFile& file) {
    for (const auto& unit : file.units())
        if (unit->type == dw::unitType || unit->type == dw::unitSplitType)
            typeUnits_.emplace(unit->signature, unit.get());
}

const Unit* DebugInformation::typeUnit(std::uint64_t signature) const {
    const auto found = typeUnits_.find(signature);
    return found == typeUnits_.end() ? nullptr : found->second;
}

const Unit* DebugInformation::findSplitUnit(const Unit& skeleton) {
    const auto matching = [&](const DebugFile& file) -> const Unit* {
        for (const auto& unit : file.units())
            if (unit->splitId == skeleton.splitId && unit->type != dw::unitType && unit->type != dw::unitSplitType) {
                unit->skeleton = &skeleton;
                unit->lowAddress = skeleton.lowAddress;
                return unit.get();
            }
        return nullptr;
    };
    const auto load = [&](const std::string& path) -> DebugFile* {
        auto file = std::make_unique<DebugFile>(*this, ElfFile::open(path), true);
        workLimit_ += 64 * (std::uint64_t{file->info_.size} + file->types_.size + file->abbreviations_.size +
                            file->strings_.size);
        file->loadUnits();
        registerTypeUnits(*file);
        // Type units have no unit in the program. What they need from there is the table of addresses only.
        splitFiles_.push_back(std::move(file));
        return splitFiles_.back().get();
    };

    if (!package_) {
        package_ = nullptr;
        try {
            package_ = load(program_->path() + ".dwp");
        } catch (const std::system_error&) {
        } catch (const FormatError& problem) {
            warn_(program_->path() + ".dwp: " + problem.what());
        }
    }
    if (*package_)
        if (const Unit* unit = matching(**package_)) return unit;

    const std::string name(skeleton.splitName.substr(0, longestPath));
    const std::string home(skeleton.compileDirectory.substr(0, longestPath));
    std::vector<std::string> places;
    if (!name.empty() && name.front() == '/') {
        places.push_back(name);
    } else {
        places.push_back(home + "/" + name);
    }
    places.push_back(directoryOf(program_->path()) + "/" + std::filesystem::path(name).filename().string());
    std::string reason;
    for (const std::string& path : places) {
        try {
            if (const Unit* unit = matching(*load(path))) return unit;
            reason = "the file belongs to another version of the program";
        } catch (const std::system_error& problem) {
            if (reason.empty()) reason = problem.code().message();
        } catch (const FormatError& problem) {
            reason = problem.what();
        }
    }
    warn_(places.front() + ": " + reason + "; the functions of " +
          (skeleton.name.empty() ? "the source file it belongs to" : std::string(skeleton.name)) + " are left out");
    return nullptr;
}

const std::vector<const Unit*>& DebugInformation::codeUnits() {
    if (codeUnits_) return *codeUnits_;
    std::vector<const Unit*> out;
    for (const auto& unit : main_->units()) {
        if (unit->type == dw::unitType) continue;
        if (unit->splitName.empty()) {
            out.push_back(unit.get());
        } else if (const Unit* split = findSplitUnit(*unit)) {
            out.push_back(split);
        }
    }
    codeUnits_ = std::move(out);
    return *codeUnits_;
}

DebugFile* DebugInformation::alternateFile() {
    if (alternateSearched_) return alternate_.get();
    alternateSearched_ = true;
    const auto link = main_->elf().alternateDebugLink();
    if (!link || link->empty()) return nullptr;
    const std::string path = link->front() == '/' ? *link : directoryOf(main_->elf().path()) + "/" + *link;
    try {
        auto file = std::make_unique<DebugFile>(*this, ElfFile::open(path), false);
        workLimit_ += 64 * std::uint64_t{file->info_.size};
        file->loadUnits();
        alternate_ = std::move(file);
    } catch (const std::system_error& problem) {
        warn_(path + ": shared debug information cannot be read (" + problem.code().message() +
              "); some names and types are missing");
    } catch (const FormatError& problem) {
        warn_(path + ": shared debug information cannot be read (" + problem.what() + "); some names are missing");
    }
    return alternate_.get();
}

}  // namespace calltrace
