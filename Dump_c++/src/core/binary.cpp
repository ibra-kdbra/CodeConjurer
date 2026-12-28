#include "binary.h"

#include <algorithm>

#include "text.h"

namespace abidump {

bool add_file_notes(const Binary& binary, std::vector<std::string>& notes) {
    const SymbolTable *full = binary.file.full_symbols(), *dynamic = binary.file.dynamic_symbols();
    if (full == nullptr && dynamic != nullptr) {
        notes.push_back("the file has no full symbol table; classes that it does not export cannot be found");
    }
    bool damaged = false;
    for (const SymbolTable* table : {full, dynamic}) {
        if (table == nullptr || table->damaged_names == 0) continue;
        notes.push_back(table->damage + "; a class may be missing");
        damaged = true;
    }
    return damaged;
}

std::string missing_classes_note(const Binary& binary, const std::string& what) {
    if (binary.file.full_symbols() == nullptr && binary.file.dynamic_symbols() == nullptr) {
        return "no " + what + ": the file has no symbol table; its names were removed";
    }
    const std::vector<const Symbol*>& symbols = binary.symbols.all();
    const auto any = [&](std::string_view prefix) {
        return std::any_of(symbols.begin(), symbols.end(), [&](const Symbol* symbol) { return starts_with(symbol->name, prefix); });
    };
    if (binary.symbols.find("__gnu_lto_slim") != nullptr) {
        return "no " + what + ": the file was compiled with gcc -flto; its tables are only created when it is linked";
    }
    if (!any("_Z")) return "no " + what + ": the file has no C++ names";
    return "no " + what + " in this file";
}

}  // namespace abidump
