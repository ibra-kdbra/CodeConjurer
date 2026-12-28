#include "machine.h"

#include "elf_numbers.h"

namespace abidump {
namespace {

struct Rule {
    std::uint16_t machine;
    std::uint32_t type;
    unsigned width;  // of the word in bytes, 0 if the rule holds for every width
    RelocationEffect effect;
};

constexpr RelocationEffect none = RelocationEffect::none, symbol = RelocationEffect::symbol,
                           relative = RelocationEffect::relative, resolver = RelocationEffect::resolver,
                           copy = RelocationEffect::copy;

// From the processor supplements of the ELF standard. Type 0 is "nothing" on every machine and not listed.
constexpr Rule rules[] = {
    {elf::em_x86_64, 1, 8, symbol},      // R_X86_64_64
    {elf::em_x86_64, 10, 4, symbol},     // R_X86_64_32, a whole word in files of the x32 kind only
    {elf::em_x86_64, 6, 0, symbol},      // R_X86_64_GLOB_DAT
    {elf::em_x86_64, 8, 0, relative},    // R_X86_64_RELATIVE
    {elf::em_x86_64, 37, 0, resolver},   // R_X86_64_IRELATIVE
    {elf::em_x86_64, 5, 0, copy},        // R_X86_64_COPY
    {elf::em_386, 1, 4, symbol},         // R_386_32
    {elf::em_386, 6, 4, symbol},         // R_386_GLOB_DAT
    {elf::em_386, 8, 4, relative},       // R_386_RELATIVE
    {elf::em_386, 42, 4, resolver},      // R_386_IRELATIVE
    {elf::em_386, 5, 0, copy},           // R_386_COPY
    {elf::em_aarch64, 256, 0, none},     // R_AARCH64_NONE in its old form
    {elf::em_aarch64, 257, 8, symbol},   // R_AARCH64_ABS64
    {elf::em_aarch64, 1025, 8, symbol},  // R_AARCH64_GLOB_DAT
    {elf::em_aarch64, 1027, 8, relative},   // R_AARCH64_RELATIVE
    {elf::em_aarch64, 1032, 8, resolver},   // R_AARCH64_IRELATIVE
    {elf::em_aarch64, 1024, 0, copy},       // R_AARCH64_COPY
    {elf::em_arm, 2, 4, symbol},         // R_ARM_ABS32
    {elf::em_arm, 21, 4, symbol},        // R_ARM_GLOB_DAT
    {elf::em_arm, 23, 4, relative},      // R_ARM_RELATIVE
    {elf::em_arm, 160, 4, resolver},     // R_ARM_IRELATIVE
    {elf::em_arm, 20, 0, copy},          // R_ARM_COPY
    {elf::em_riscv, 1, 4, symbol},       // R_RISCV_32
    {elf::em_riscv, 2, 8, symbol},       // R_RISCV_64
    {elf::em_riscv, 3, 0, relative},     // R_RISCV_RELATIVE
    {elf::em_riscv, 58, 0, resolver},    // R_RISCV_IRELATIVE
    {elf::em_riscv, 4, 0, copy},         // R_RISCV_COPY
    {elf::em_ppc64, 38, 8, symbol},      // R_PPC64_ADDR64
    {elf::em_ppc64, 43, 8, symbol},      // R_PPC64_UADDR64
    {elf::em_ppc64, 20, 8, symbol},      // R_PPC64_GLOB_DAT
    {elf::em_ppc64, 22, 8, relative},    // R_PPC64_RELATIVE
    {elf::em_ppc64, 248, 8, resolver},   // R_PPC64_IRELATIVE
    {elf::em_ppc64, 19, 0, copy},        // R_PPC64_COPY
};

struct Name {
    std::uint16_t machine;
    const char* name;
};

constexpr Name names[] = {
    {2, "SPARC"},         {elf::em_386, "x86"},     {4, "Motorola 68000"},   {8, "MIPS"},
    {15, "PA-RISC"},      {18, "SPARC V8+"},        {20, "PowerPC"},         {elf::em_ppc64, "PowerPC 64"},
    {22, "IBM S/390"},    {elf::em_arm, "ARM"},     {42, "SuperH"},          {43, "SPARC V9"},
    {50, "Itanium"},      {elf::em_x86_64, "x86-64"}, {83, "AVR"},           {94, "Xtensa"},
    {105, "MSP430"},      {164, "Hexagon"},         {elf::em_aarch64, "AArch64"}, {189, "MicroBlaze"},
    {elf::em_riscv, "RISC-V"}, {247, "BPF"},        {252, "C-SKY"},          {258, "LoongArch"},
    {0x9026, "Alpha"},
};

}  // namespace

RelocationEffect relocation_effect(std::uint16_t machine, std::uint32_t type, unsigned word_size) {
    if (!has_known_relocations(machine)) return RelocationEffect::unknown;
    if (type == 0) return RelocationEffect::none;
    for (const Rule& rule : rules) {
        if (rule.machine != machine || rule.type != type) continue;
        if (rule.width == 0 || rule.width == word_size) return rule.effect;
    }
    return RelocationEffect::unknown;
}

bool has_known_relocations(std::uint16_t machine) {
    for (const Rule& rule : rules) {
        if (rule.machine == machine) return true;
    }
    return false;
}

std::string machine_name(std::uint16_t machine) {
    for (const Name& entry : names) {
        if (entry.machine == machine) return entry.name;
    }
    return "machine " + std::to_string(machine);
}

bool is_mapping_mark(std::uint16_t machine, std::string_view name) {
    if (name.size() < 2 || name[0] != '$') return false;
    std::string_view letters;
    switch (machine) {
        case elf::em_arm: letters = "atd"; break;
        case elf::em_aarch64: letters = "xd"; break;
        case elf::em_riscv: letters = "xd"; break;
        default: return false;
    }
    if (letters.find(name[1]) == std::string_view::npos) return false;
    if (name.size() == 2 || name[2] == '.') return true;
    // RISC-V may name the instruction set behind the mark: `$xrv64i2p1_m2p0`.
    return machine == elf::em_riscv && name[1] == 'x' && name.compare(2, 2, "rv") == 0;
}

}  // namespace abidump
