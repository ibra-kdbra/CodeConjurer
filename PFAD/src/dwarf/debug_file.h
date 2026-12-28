// Access to the tree of debug information entries (DIE) in the DWARF sections of one file.
//
// A program can spread its debug information over several files (separate debug file, .dwo files, a file shared by a
// distribution). Each of them is a DebugFile; DebugInformation holds them together and resolves references between them.
#pragma once

#include "binary/cursor.h"
#include "binary/elf_file.h"
#include "dwarf/constants.h"

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace calltrace {

class DebugFile;
class DebugInformation;
struct Unit;

struct AddressRange {
    std::uint64_t low = 0;
    std::uint64_t high = 0;
    bool contains(std::uint64_t address) const { return address >= low && address < high; }
};

struct AttributeSpec {
    std::uint16_t name = 0;
    std::uint16_t form = 0;
    std::int64_t implicitValue = 0;
};

struct Abbreviation {
    std::uint16_t tag = 0;
    bool hasChildren = false;
    std::uint32_t firstSpec = 0;
    std::uint32_t specCount = 0;
};

struct AbbreviationTable {
    std::vector<AttributeSpec> specs;
    std::vector<Abbreviation> inOrder;  // for the usual numbering 1, 2, 3, ...
    std::unordered_map<std::uint64_t, Abbreviation> others;

    const Abbreviation* find(std::uint64_t code) const {
        if (code - 1 < inOrder.size()) return &inOrder[code - 1];
        const auto found = others.find(code);
        return found == others.end() ? nullptr : &found->second;
    }
};

class Die;

// The value of one attribute, still in the form in which it is stored.
struct Attribute {
    const Unit* unit = nullptr;
    std::uint16_t form = 0;
    std::uint64_t number = 0;
    ByteView block;
    std::string_view inlineText;

    bool isBlock() const;
    bool isSectionOffset() const;
    bool isAddress() const;
    bool isConstant() const;
    std::uint64_t address() const;
    bool flag() const { return number != 0; }
    std::string_view text() const;
    // Entry the attribute refers to, or nothing if it is not a reference.
    std::optional<Die> reference() const;
};

class Die {
public:
    Die() = default;

    const Unit* unit() const { return unit_; }
    std::uint64_t offset() const { return offset_; }
    std::uint16_t tag() const { return abbreviation_->tag; }
    bool hasChildren() const { return abbreviation_->hasChildren; }

    std::optional<Attribute> find(std::uint16_t name) const;
    // Also looks at the entries named by DW_AT_abstract_origin and DW_AT_specification.
    std::optional<Attribute> findInherited(std::uint16_t name) const;
    bool flag(std::uint16_t name) const;
    std::string_view name() const;

    // Calls visitor(name, attribute) for all attributes and returns the offset behind them.
    template <typename Visitor>
    std::uint64_t visitAttributes(Visitor&& visitor) const;
    std::uint64_t endOfAttributes() const;

    bool operator==(const Die& other) const { return unit_ == other.unit_ && offset_ == other.offset_; }

private:
    friend struct Unit;
    const Unit* unit_ = nullptr;
    std::uint64_t offset_ = 0;
    std::uint64_t attributesAt_ = 0;
    const Abbreviation* abbreviation_ = nullptr;
};

// A part of the tree that gives names to what it contains.
struct Scope {
    std::uint64_t begin = 0;
    std::uint64_t end = 0;
    std::int32_t parent = -1;
};

struct FileEntry {
    std::string_view name;
    std::string_view directory;
};

struct FileTable {
    unsigned version = 0;
    std::vector<FileEntry> files;
};

struct Unit {
    DebugFile* file = nullptr;
    ByteView section;
    bool inTypesSection = false;
    std::uint64_t begin = 0;
    std::uint64_t end = 0;
    std::uint64_t firstDie = 0;
    unsigned version = 0;
    unsigned offsetSize = 4;
    std::uint8_t type = dw::unitCompile;
    std::uint64_t signature = 0;   // of a type unit
    std::uint64_t typeOffset = 0;  // of a type unit
    std::uint64_t splitId = 0;
    const AbbreviationTable* abbreviations = nullptr;

    // Places in other sections, from the attributes of the first entry.
    std::uint64_t stringOffsetsBase = 0;
    std::uint64_t addressBase = 0;
    std::uint64_t rangeListsBase = 0;
    std::uint64_t oldRangesBase = 0;
    std::uint64_t locationListsBase = 0;
    std::uint64_t oldLocationsBase = 0;
    std::uint64_t lowAddress = 0;
    std::optional<std::uint64_t> lineOffset;
    const Unit* skeleton = nullptr;  // for a unit in a .dwo file: the unit in the program that belongs to it

    std::string_view name;
    std::string_view compileDirectory;
    std::string_view producer;
    std::string_view splitName;
    unsigned language = 0;

    // Throws FormatError for places outside of the unit. Nothing at the end of a list of children.
    std::optional<Die> dieAt(std::uint64_t offset) const;
    Die root() const;
    bool isC() const;
    bool isClang() const { return producer.find("clang") != std::string_view::npos; }

    // Offset of the entry behind `die` and everything below it.
    std::uint64_t endOfTree(const Die& die) const;
    // The visitor returns false to stop.
    void forEachChild(const Die& parent, const std::function<bool(const Die&)>& visitor) const;
    const std::vector<Scope>& scopes() const;
    std::optional<Die> enclosingScope(const Die& die) const;

    Attribute decode(Cursor& cursor, std::uint16_t form, std::int64_t implicitValue) const;
    std::uint64_t addressByIndex(std::uint64_t index) const;
    std::vector<AddressRange> ranges(const Attribute& attribute) const;
    // Expression that is valid at `address` (as stored in the file) in a location list.
    std::optional<ByteView> locationAt(const Attribute& attribute, std::uint64_t address) const;
    const FileTable& fileTable() const;
    // Path as shown to the user and complete path of a file of the line number table.
    struct SourcePath {
        std::string shown;
        std::string full;
    };
    SourcePath sourcePath(std::uint64_t index) const;

private:
    friend class DebugFile;
    mutable std::optional<std::vector<Scope>> scopes_;
    mutable std::optional<FileTable> fileTable_;
};

template <typename Visitor>
std::uint64_t Die::visitAttributes(Visitor&& visitor) const {
    Cursor cursor(unit_->section, attributesAt_);
    const AttributeSpec* spec = unit_->abbreviations->specs.data() + abbreviation_->firstSpec;
    for (std::uint32_t i = 0; i < abbreviation_->specCount; ++i, ++spec) {
        const Attribute value = unit_->decode(cursor, spec->form, spec->implicitValue);
        visitor(spec->name, value);
    }
    return cursor.position();
}

class DebugFile {
public:
    // `split` selects the section names of .dwo files.
    DebugFile(DebugInformation& owner, std::shared_ptr<ElfFile> file, bool split);

    ElfFile& elf() { return *file_; }
    DebugInformation& owner() { return owner_; }
    bool hasInformation() const { return !info_.empty(); }
    const std::vector<std::unique_ptr<Unit>>& units() const { return units_; }
    // Reads the headers of all units. Problems are reported to the owner.
    void loadUnits();
    const Unit* unitContaining(std::uint64_t offset, bool inTypesSection) const;

private:
    friend struct Unit;
    friend struct Attribute;
    friend class DebugInformation;
    void loadUnitsOf(ByteView section, bool types);
    void readRoot(Unit& unit);
    const AbbreviationTable& abbreviationsAt(std::uint64_t offset);
    ByteView section(const char* name);
    void readPackageIndex(const char* name);

    // Where the parts of one unit begin in a package (.dwp) of .dwo files.
    struct Contribution {
        std::uint64_t abbreviations = 0;
        std::uint64_t line = 0;
        std::uint64_t locations = 0;
        std::uint64_t stringOffsets = 0;
        std::uint64_t rangeLists = 0;
    };

    DebugInformation& owner_;
    std::shared_ptr<ElfFile> file_;
    bool split_;
    ByteView info_, types_, abbreviations_, strings_, lineStrings_, line_, stringOffsets_, addresses_, ranges_,
        rangeLists_, locations_, locationLists_;
    std::vector<std::unique_ptr<Unit>> units_;
    std::map<std::uint64_t, std::unique_ptr<AbbreviationTable>> tables_;
    std::unordered_map<std::uint64_t, Contribution> package_;  // by offset of the unit in .debug_info.dwo
};

class DebugInformation {
public:
    using WarningHandler = std::function<void(const std::string&)>;

    // Reads the headers of all units of `program`, or of the separate debug file that belongs to it.
    DebugInformation(std::shared_ptr<ElfFile> program, std::string debugDirectory, WarningHandler warn);

    bool available() const { return main_ && main_->hasInformation(); }
    DebugFile& main() { return *main_; }
    // Units that describe code: those of the program, or in their place the units of the .dwo files.
    const std::vector<const Unit*>& codeUnits();

    void warn(const std::string& text) { warn_(text); }
    const Unit* typeUnit(std::uint64_t signature) const;
    DebugFile* alternateFile();

    // Counts work that depends on the contents of the file. A damaged file can describe an amount of work that has no
    // relation to its size; this ends such a case with a FormatError.
    void charge(std::uint64_t amount) {
        work_ += amount;
        if (work_ > workLimit_) throw FormatError("the debug information is damaged (it repeats itself endlessly)");
    }

private:
    friend class DebugFile;
    std::shared_ptr<ElfFile> findSeparateFile(ElfFile& program) const;
    const Unit* findSplitUnit(const Unit& skeleton);
    void registerTypeUnits(const DebugFile& file);

    std::string debugDirectory_;
    WarningHandler warn_;
    std::shared_ptr<ElfFile> program_;
    std::unique_ptr<DebugFile> main_;
    std::vector<std::unique_ptr<DebugFile>> splitFiles_;
    std::optional<DebugFile*> package_;
    std::unique_ptr<DebugFile> alternate_;
    bool alternateSearched_ = false;
    std::optional<std::vector<const Unit*>> codeUnits_;
    std::unordered_map<std::uint64_t, const Unit*> typeUnits_;
    std::uint64_t work_ = 0;
    std::uint64_t workLimit_ = 0;
};

}  // namespace calltrace
