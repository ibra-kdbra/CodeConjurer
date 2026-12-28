#include "class_file.h"

#include <map>
#include <stdexcept>

namespace abidump::test {

const std::vector<MachineRules>& machines() {
    static const std::vector<MachineRules> all = {
        {"x86-64", {8, false, 62}, true, 1, 8, 6, 5, 2},
        {"x32", {4, false, 62}, true, 10, 8, 6, 5, 2},
        {"x86", {4, false, 3}, false, 1, 8, 6, 5, 2},
        {"aarch64", {8, false, 183}, true, 257, 1027, 1025, 1024, 260},
        {"aarch64 big-endian", {8, true, 183}, true, 257, 1027, 1025, 1024, 260},
        {"arm", {4, false, 40}, false, 2, 23, 21, 20, 3},
        {"arm big-endian", {4, true, 40}, false, 2, 23, 21, 20, 3},
        {"riscv64", {8, false, 243}, true, 2, 3, 0, 4, 57},
        {"riscv32", {4, false, 243}, true, 1, 3, 0, 4, 57},
        {"ppc64 little-endian", {8, false, 21}, true, 38, 22, 20, 19, 26},
        {"ppc64 big-endian", {8, true, 21}, true, 38, 22, 20, 19, 26},
    };
    return all;
}

namespace {

/// A word of a table before it is known how the address gets there.
struct Entry {
    std::uint64_t number = 0;
    std::string symbol;         // empty for a number
    std::uint64_t addend = 0;
};

struct Definition {
    std::uint32_t section = 0;  // 0 if another library has it
    std::uint64_t value = 0, size = 0;
    unsigned type = 0;
};

}  // namespace

ElfBuilder class_file(const MachineRules& machine, Linking linking, const ClassFileOptions& options) {
    const Format format = machine.format;
    const std::uint64_t word = format.word, minus_word = std::uint64_t{0} - word;
    const bool is_object = linking == Linking::object_by_section || linking == Linking::object_by_symbol;
    const std::uint16_t type = is_object ? ElfBuilder::object : linking == Linking::fixed_address ? ElfBuilder::program : ElfBuilder::shared;
    ElfBuilder elf(format, type);
    elf.with_section_headers = !options.without_section_headers;

    const std::uint64_t code_address = is_object ? 0 : 0x10000, data_address = is_object ? 0 : 0x20000;
    const std::uint32_t code = elf.add({".text", 1, 6, code_address, Bytes(64, 0)});
    const std::uint32_t data = elf.add({".data.rel.ro", 1, 3, data_address});

    std::map<std::string, Definition> definitions;
    const char* const functions[] = {"_ZN6Sender4sendEv", "_ZN6Sender4nameEv", "_ZN5Timer4tickEv", "_ZN5Radio4sendEv",
                                     "_ZN5Radio4tickEv",  "_ZN5Radio4tuneEi"};
    // The number in the name of the thunk is the size of a word.
    const std::string thunk = word == 8 ? "_ZThn8_N5Radio4tickEv" : "_ZThn4_N5Radio4tickEv";
    for (std::size_t i = 0; i < 7; ++i) {
        const std::string name = i == 6 ? thunk : functions[i];
        definitions[name] = {code, code_address + 8 * i + (options.thumb ? 1 : 0), 8, ElfBuilder::function};
    }

    // The contents of the data section: names, type information, tables.
    std::vector<Entry> words;
    std::vector<std::pair<std::string, std::size_t>> objects;  // name and first word
    const std::uint64_t name_bytes = 32;
    const auto begin = [&](const std::string& name) { objects.emplace_back(name, words.size()); };
    const auto number = [&](std::uint64_t value) { words.push_back({value, "", 0}); };
    const auto address = [&](const std::string& symbol, std::uint64_t addend = 0) { words.push_back({0, symbol, addend}); };
    const std::string info_of_sender = options.type_information ? "_ZTI6Sender" : "", info_of_timer = options.type_information ? "_ZTI5Timer" : "",
                      info_of_radio = options.type_information ? "_ZTI5Radio" : "";
    const auto info = [&](const std::string& symbol) { symbol.empty() ? number(0) : address(symbol); };
    const auto flags_and_count = [&](std::uint32_t flags, std::uint32_t count) {  // two numbers of 32 bits
        if (word == 4) {
            number(flags);
            number(count);
        } else {
            number(format.big ? std::uint64_t{flags} << 32 | count : std::uint64_t{count} << 32 | flags);
        }
    };
    if (options.type_information) {
        begin("_ZTI6Sender");
        address("_ZTVN10__cxxabiv117__class_type_infoE", 2 * word);
        address("_ZTS6Sender");
        begin("_ZTI5Timer");
        address("_ZTVN10__cxxabiv117__class_type_infoE", 2 * word);
        address("_ZTS5Timer");
        begin("_ZTI5Radio");
        address("_ZTVN10__cxxabiv121__vmi_class_type_infoE", 2 * word);
        address("_ZTS5Radio");
        flags_and_count(0, 2);
        address("_ZTI6Sender");
        number(2);  // public, offset 0
        address("_ZTI5Timer");
        number(word << 8 | 2);
    }
    begin("_ZTV6Sender");
    number(0);
    info(info_of_sender);
    address("_ZN6Sender4sendEv");
    address("__cxa_pure_virtual");
    address("_ZN6Sender4nameEv");
    begin("_ZTV5Timer");
    number(0);
    info(info_of_timer);
    address("_ZN5Timer4tickEv");
    begin("_ZTV5Radio");
    number(0);
    info(info_of_radio);
    address("_ZN5Radio4sendEv");
    address("__cxa_pure_virtual");
    const std::size_t third_slot = words.size();
    address("_ZN6Sender4nameEv");
    address("_ZN5Radio4tuneEi");
    number(minus_word);
    info(info_of_radio);
    address(thunk);

    const char* const names[] = {"6Sender", "5Timer", "5Radio"};
    for (std::size_t i = 0; i < 3; ++i) definitions[std::string("_ZTS") + names[i]] = {data, data_address + 8 * i, 8, ElfBuilder::data_object};
    for (std::size_t i = 0; i < objects.size(); ++i) {
        const std::size_t end = i + 1 < objects.size() ? objects[i + 1].second : words.size();
        definitions[objects[i].first] = {data, data_address + name_bytes + objects[i].second * word,
                                         options.without_size ? 0 : (end - objects[i].second) * word, ElfBuilder::data_object};
    }
    definitions["__cxa_pure_virtual"] = {};
    definitions["_ZTVN10__cxxabiv117__class_type_infoE"] = {};
    definitions["_ZTVN10__cxxabiv121__vmi_class_type_infoE"] = {};
    if (linking == Linking::fixed_address || linking == Linking::packed) {
        // Nothing may come from outside: the program contains the runtime.
        definitions["__cxa_pure_virtual"] = {code, code_address + 56, 8, ElfBuilder::function};
        const std::uint32_t runtime = elf.add({".data", 1, 3, 0x30000, Bytes(256)});
        definitions["_ZTVN10__cxxabiv117__class_type_infoE"] = {runtime, 0x30000, 88, ElfBuilder::data_object};
        definitions["_ZTVN10__cxxabiv121__vmi_class_type_infoE"] = {runtime, 0x30080, 88, ElfBuilder::data_object};
    }

    // Symbols. Relocations of object files use the full table, those for the loader the dynamic one.
    std::map<std::string, std::uint32_t> numbers;
    std::uint32_t code_symbol = 0, data_symbol = 0;
    if (is_object) {
        code_symbol = elf.add_symbol({"", 0, 0, ElfBuilder::section_symbol, ElfBuilder::local, 0, code});
        data_symbol = elf.add_symbol({"", 0, 0, ElfBuilder::section_symbol, ElfBuilder::local, 0, data});
    }
    for (const auto& [name, definition] : definitions) {
        const ElfBuilder::Symbol symbol = {name, definition.value, definition.size, definition.type, ElfBuilder::global, 0, definition.section};
        if (!is_object) numbers[name] = elf.add_dynamic_symbol(symbol);
        if (is_object || !options.stripped) {
            const std::uint32_t in_full_table = elf.add_symbol(symbol);
            if (is_object) numbers[name] = in_full_table;
        }
    }

    // The words and what fills them.
    Data contents(format), relocations(format);
    contents.text("6Sender").text("5Timer").zeros(1).text("5Radio").zeros(1).zeros(name_bytes - 24);
    std::vector<std::uint64_t> packed;
    const auto relocate = [&](std::uint64_t place, unsigned kind, std::uint32_t symbol, std::uint64_t addend) {
        relocations.word(place).word(word == 8 ? std::uint64_t{symbol} << 32 | kind : std::uint64_t{symbol} << 8 | kind);
        if (options.addends) relocations.word(addend);
    };
    for (std::size_t i = 0; i < words.size(); ++i) {
        const Entry& entry = words[i];
        const std::uint64_t place = data_address + name_bytes + i * word;
        if (entry.symbol.empty()) {
            contents.word(entry.number);
            continue;
        }
        const Definition& target = definitions.at(entry.symbol);
        const std::uint64_t value = target.value + entry.addend;
        const bool is_third_slot = i == third_slot;
        std::uint64_t stored = 0;
        if (linking == Linking::fixed_address) {
            stored = value;
        } else if (linking == Linking::packed) {
            stored = value;
            packed.push_back(place);
        } else {
            std::uint32_t symbol = numbers.at(entry.symbol);
            unsigned kind = machine.absolute;
            std::uint64_t addend = entry.addend;
            const bool is_here = target.section != 0;
            if (linking == Linking::object_by_section && is_here) {
                symbol = target.section == code ? code_symbol : data_symbol;
                addend = value;
            } else if (linking == Linking::relative && is_here) {
                kind = machine.relative;
                symbol = 0;
                addend = value;
            } else if (linking == Linking::global_data && entry.addend == 0) {
                kind = machine.global_data;
            }
            if (is_third_slot && options.unknown_relocation != 0) kind = options.unknown_relocation;
            relocate(place + (is_third_slot && options.half_word ? word / 2 : 0), kind, symbol, addend);
            stored = options.addends ? 0 : addend;
        }
        contents.word(stored);
    }
    elf.section(data).data = contents.bytes();

    std::uint32_t relocation_section = 0;
    if (linking == Linking::packed) {
        // The first address as it is, then bit maps for the words behind it.
        Data list(format);
        const std::uint64_t bits = 8 * word - 1;
        list.word(packed.front());
        std::uint64_t next = packed.front() + word;
        for (std::size_t i = 1; i < packed.size();) {
            std::uint64_t map = 0;
            while (i < packed.size() && packed[i] < next + bits * word) map |= std::uint64_t{1} << ((packed[i++] - next) / word);
            list.word(map << 1 | 1);
            next += bits * word;
        }
        relocation_section = elf.add({".relr.dyn", 19, 2, 0x40000, list.bytes()});
        elf.section(relocation_section).entry_size = word;
    } else if (relocations.size() != 0) {
        relocation_section = elf.add({options.addends ? ".rela" : ".rel", options.addends ? 4u : 9u, is_object ? 0u : 2u,
                                      is_object ? 0u : 0x40000u, relocations.bytes()});
        ElfBuilder::Section& list = elf.section(relocation_section);
        list.entry_size = (options.addends ? 3 : 2) * word;
        list.link = is_object ? elf.symbol_section() : elf.dynamic_symbol_section();
        list.info = is_object ? data : 0;
    }

    if (options.without_section_headers) {
        if (is_object) throw std::logic_error("an object file needs its section headers");
        elf.dynamic_symbol_address = 0x50000;
        elf.dynamic_string_address = 0x60000;
        elf.section(elf.dynamic_symbol_section()).address = elf.dynamic_symbol_address;
        elf.section(elf.dynamic_symbol_section() + 1).address = elf.dynamic_string_address;
        const Bytes sizes = Data(format).number(1, 4).number(definitions.size() + 1, 4).zeros(8).bytes();
        const std::uint32_t hash = elf.add({".hash", 5, 2, 0x70000, sizes});
        std::uint64_t string_bytes = 1;
        for (const auto& definition : definitions) string_bytes += definition.first.size() + 1;
        Data dynamic(format);
        dynamic.word(4).word(0x70000).word(5).word(0x60000).word(6).word(0x50000).word(10).word(string_bytes);
        if (relocation_section != 0) {
            const std::uint64_t size = elf.section(relocation_section).data.size();
            if (linking == Linking::packed) {
                dynamic.word(36).word(0x40000).word(35).word(size);
            } else {
                dynamic.word(options.addends ? 7 : 17).word(0x40000).word(options.addends ? 8 : 18).word(size);
            }
        }
        dynamic.word(0).word(0);
        const std::uint32_t dynamic_section = elf.add({".dynamic", 6, 3, 0x80000, dynamic.bytes()});
        elf.add_segment({2, 6, dynamic_section});
        for (const std::uint32_t section : {data, relocation_section, elf.dynamic_symbol_section(), elf.dynamic_symbol_section() + 1, hash, dynamic_section}) {
            if (section != 0) elf.add_segment({1, 6, section});
        }
        if (linking == Linking::fixed_address || linking == Linking::packed) elf.add_segment({1, 6, data + 1});
        elf.add_segment({1, 5, code});
    }
    return elf;
}

std::string expected_tables(unsigned word) {
    return "VTable for Radio:\n"
           "    [0] Radio::send()\n"
           "    [1] (pure virtual)\n"
           "    [2] Sender::name()\n"
           "    [3] Radio::tune(int)\n"
           "  Part for Timer, " + std::to_string(word) + " bytes behind the start of the object:\n"
           "    [0] non-virtual thunk to Radio::tick()\n"
           "VTable for Timer:\n"
           "    [0] Timer::tick()\n"
           "VTable for Sender:\n"
           "    [0] Sender::send()\n"
           "    [1] (pure virtual)\n"
           "    [2] Sender::name()\n";
}

}  // namespace abidump::test
