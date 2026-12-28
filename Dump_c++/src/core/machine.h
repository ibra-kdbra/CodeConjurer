// What differs from one processor to the next.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace abidump {

/// What a relocation does to the word it points at, as far as tables of addresses need it.
enum class RelocationEffect {
    none,      ///< nothing; such entries are left behind by linkers and strip
    symbol,    ///< the word becomes the address of a symbol plus an addend
    relative,  ///< the word becomes an address inside the file itself
    resolver,  ///< a function inside the file is asked for the address when the program starts
    copy,      ///< the loader copies a variable of another library to this place
    unknown    ///< anything else
};

/// The effect of relocation `type` on a word of `word_size` bytes.
RelocationEffect relocation_effect(std::uint16_t machine, std::uint32_t type, unsigned word_size);

/// True for the machines whose relocations are known at all.
bool has_known_relocations(std::uint16_t machine);

/// `x86-64`, `ARM`; `machine 4711` for a number without a name.
std::string machine_name(std::uint16_t machine);

/// ARM, AArch64 and RISC-V mark the borders between code and data with symbols such as `$x` and `$d.12`.
bool is_mapping_mark(std::uint16_t machine, std::string_view symbol_name);

}  // namespace abidump
