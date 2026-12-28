// One small hierarchy as every kind of file for every machine, without a compiler:
//
//   struct Sender { virtual void send(); virtual void stop() = 0; virtual void name(); };
//   struct Timer  { virtual void tick(); };
//   struct Radio : Sender, Timer { void send(); void tick(); virtual void tune(int); };
//
// `stop` stays pure in Radio, so that a mark is in the middle of its table.
#pragma once

#include "elf_builder.h"

namespace abidump::test {

/// The numbers of the relocations that a machine uses for whole addresses, from the ELF supplement of the machine.
struct MachineRules {
    const char* name;
    Format format;
    bool addends;              ///< the usual form of the machine: with addends in the list (RELA) or in the place (REL)
    unsigned absolute;         ///< the address of a symbol
    unsigned relative;         ///< an address in the file itself
    unsigned global_data;      ///< the address of a symbol without addend; 0 if the machine has none
    unsigned copy;
    unsigned pc_relative;      ///< something that cannot stand in a table
};
const std::vector<MachineRules>& machines();

enum class Linking {
    object_by_section,   ///< the relocations name the section of a function and its position
    object_by_symbol,    ///< the relocations name the function
    fixed_address,       ///< a program without relocations
    relative,            ///< a library whose addresses are moved by the loader
    packed,              ///< the same in the bit map form
    by_symbol,           ///< the loader looks for the functions by name
    global_data          ///< the same with the relocation type that has no addend
};

struct ClassFileOptions {
    bool addends = true;
    bool stripped = false;             ///< without the full symbol table
    bool thumb = false;                ///< the functions are Thumb code: odd addresses
    bool type_information = true;
    bool without_size = false;         ///< the symbols of the tables have the size 0
    bool without_section_headers = false;
    std::uint32_t unknown_relocation = 0;  ///< used for the third slot of Radio instead of the right one
    bool half_word = false;            ///< the relocation of the third slot changes the second half of the word
};

/// The builder is returned as well, so that a test can change the file or look for positions.
ElfBuilder class_file(const MachineRules& machine, Linking linking, const ClassFileOptions& options = {});

/// What `vtables --ids` has to print for the file, with the names of the bases.
std::string expected_tables(unsigned word);

}  // namespace abidump::test
