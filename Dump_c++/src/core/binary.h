// Everything that is worked out from a file before a report about its classes can start.
#pragma once

#include <string>
#include <vector>

#include "class_catalog.h"
#include "elf_file.h"
#include "loaded_image.h"
#include "symbol_index.h"
#include "virtual_tables.h"

namespace abidump {

struct Binary {
    explicit Binary(const ElfFile& elf) : file(elf), image(elf), symbols(image), classes(image, symbols), tables(image, symbols, classes) {}
    Binary(const Binary&) = delete;
    Binary& operator=(const Binary&) = delete;

    const ElfFile& file;
    LoadedImage image;
    SymbolIndex symbols;
    ClassCatalog classes;
    TableReader tables;
};

/// Tells what cannot be known about the classes of this file: a missing full symbol table, damaged names. Returns true if
/// the file is damaged.
bool add_file_notes(const Binary& binary, std::vector<std::string>& notes);

/// Why a file has no virtual tables or classes at all.
std::string missing_classes_note(const Binary& binary, const std::string& what);

}  // namespace abidump
