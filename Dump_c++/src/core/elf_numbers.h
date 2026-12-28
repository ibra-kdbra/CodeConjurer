// The numbers of the ELF standard (and of the extensions of GNU, LLVM and Android) that this program needs.
#pragma once

#include <cstdint>

namespace abidump::elf {

// Kinds of files (e_type)
constexpr std::uint16_t et_rel = 1, et_exec = 2, et_dyn = 3, et_core = 4;

// Section types (sh_type)
constexpr std::uint32_t sht_null = 0, sht_symtab = 2, sht_strtab = 3, sht_rela = 4, sht_nobits = 8, sht_rel = 9,
                        sht_dynsym = 11, sht_symtab_shndx = 18, sht_relr = 19, sht_crel = 0x40000014,
                        sht_android_rel = 0x60000001, sht_android_rela = 0x60000002, sht_android_relr = 0x6fffff00;

// Section flags (sh_flags)
constexpr std::uint64_t shf_alloc = 0x2, shf_execinstr = 0x4, shf_tls = 0x400, shf_compressed = 0x800;

// Section numbers with a meaning of their own (st_shndx, e_shstrndx, e_phnum)
constexpr std::uint32_t shn_undef = 0, shn_loreserve = 0xff00, shn_abs = 0xfff1, shn_common = 0xfff2,
                        shn_xindex = 0xffff, pn_xnum = 0xffff;

// Segment types (p_type) and flags
constexpr std::uint32_t pt_load = 1, pt_dynamic = 2, pf_x = 1;

// Entries of the dynamic section (d_tag)
constexpr std::uint64_t dt_null = 0, dt_pltrelsz = 2, dt_hash = 4, dt_strtab = 5, dt_symtab = 6, dt_rela = 7,
                        dt_relasz = 8, dt_relaent = 9, dt_strsz = 10, dt_syment = 11, dt_rel = 17, dt_relsz = 18,
                        dt_relent = 19, dt_pltrel = 20, dt_jmprel = 23, dt_relrsz = 35, dt_relr = 36, dt_relrent = 37,
                        dt_gnu_hash = 0x6ffffef5, dt_crel = 0x40000026, dt_android_rel = 0x6000000f, dt_android_rela = 0x60000011,
                        dt_android_relr = 0x6fffe000, dt_android_relrsz = 0x6fffe001;

// Symbol types (low half of st_info)
constexpr std::uint8_t stt_notype = 0, stt_object = 1, stt_func = 2, stt_section = 3, stt_file = 4, stt_common = 5,
                       stt_tls = 6, stt_gnu_ifunc = 10;

// Symbol bindings (high half of st_info)
constexpr std::uint8_t stb_local = 0, stb_global = 1, stb_weak = 2, stb_gnu_unique = 10;

// Visibility (low two bits of st_other)
constexpr std::uint8_t stv_default = 0, stv_internal = 1, stv_hidden = 2, stv_protected = 3;

// Machines (e_machine) with rules of their own in this program
constexpr std::uint16_t em_386 = 3, em_ppc64 = 21, em_arm = 40, em_x86_64 = 62, em_aarch64 = 183, em_riscv = 243;

}  // namespace abidump::elf
