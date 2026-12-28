#include "exports.h"

#include "elf_numbers.h"

namespace abidump {
namespace {

bool looks_exported(const Symbol& symbol) {
    return symbol.defined() && !symbol.name.empty() && symbol.binding != elf::stb_local &&
           symbol.type != elf::stt_section && symbol.type != elf::stt_file &&
           (symbol.visibility == elf::stv_default || symbol.visibility == elf::stv_protected);
}

}  // namespace

ExportList::ExportList(const ElfFile& file) : is_object_(file.is_object()) {
    if (is_object_ || file.dynamic_symbols() == nullptr) return;
    for (const Symbol& symbol : file.dynamic_symbols()->symbols) {
        if (looks_exported(symbol)) dynamic_.emplace(without_version(symbol.name), symbol.value);
    }
}

bool ExportList::contains(const Symbol& symbol) const {
    if (!looks_exported(symbol)) return false;
    return is_object_ || dynamic_.count({without_version(symbol.name), symbol.value}) != 0;
}

}  // namespace abidump
