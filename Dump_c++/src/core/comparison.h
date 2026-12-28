// Differences between two versions of a library that matter to programs built with the old one.
#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "elf_file.h"
#include "report.h"

namespace abidump {

/// What other programs can see of a library. It owns its texts, so the file is not needed any more. An archive is the sum
/// of its members.
class LibrarySurface {
public:
    /// Adds a file. `readable` as in NameOptions.
    void add(const ElfFile& file, bool readable);

    struct ExportedSymbol {
        std::string name;  ///< as shown
        std::string kind;  ///< function, object, thread-local, other
        std::uint64_t size = 0;
        bool is_weak = false;
    };
    struct Slot {
        std::string text;       ///< as shown
        std::string signature;  ///< the same for all functions that can override each other; empty if not known
        bool pure = false;
        /// The signatures of other functions with the same code that a linker has put at the same address. Any of them can be
        /// the one that is meant.
        std::vector<std::string> others = {};
        bool others_complete = true;  ///< false: there are even more
    };
    struct Part {
        std::string base;  ///< name of the base class, empty if not known
        std::int64_t offset = 0;
        std::vector<Slot> slots;
    };
    struct Table {
        std::string class_name;
        bool exported = false;
        std::vector<Part> parts;
    };
    struct Base {
        std::string name;
        bool is_virtual = false, is_public = true;
        std::optional<std::int64_t> offset;
    };
    struct Class {
        std::string name;
        std::vector<Base> bases;
    };

    std::map<std::string, ExportedSymbol> symbols;  ///< by mangled name
    std::map<std::string, Table> tables;            ///< by mangled name of the class
    std::map<std::string, Class> classes;           ///< by mangled name of the class
    std::vector<std::string> notes;
    bool damaged = false;
    std::string machine;  ///< `x86-64, 64 bit, little-endian`
};

struct Difference {
    bool breaking = false;
    std::string kind;     ///< a fixed word for programs that read the result
    std::string subject;  ///< the class or symbol as shown
    std::string mangled;  ///< the symbol of the subject
    std::string text;     ///< what happened to it
};

/// All differences, the breaking ones first. Functions are compared by the slot they are in, because that is what a compiled
/// call uses.
std::vector<Difference> compare(const LibrarySurface& old_library, const LibrarySurface& new_library);

struct CompareOptions {
    bool only_breaking = false;
};
/// Writes the differences; `target.title` is not used. `found` means that there is a difference.
ReportResult report_differences(const LibrarySurface& old_library, const LibrarySurface& new_library, const std::string& old_title,
                                const std::string& new_title, const CompareOptions& options, const NameOptions& names,
                                const ReportTarget& target);

}  // namespace abidump
