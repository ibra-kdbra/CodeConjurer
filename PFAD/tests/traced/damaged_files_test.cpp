// Damaged programs and debug information: a message, but never a crash, an endless loop or a lot of memory.
#include "dwarf/frame_table.h"
#include "dwarf/program.h"
#include "report/inspector.h"
#include "support/fake.h"
#include "support/traced.h"

#include <chrono>
#include <elf.h>
#include <random>
#include <sys/resource.h>
#include <sys/stat.h>

#if defined(__has_feature)
#define CALLTRACE_TEST_HAS_ASAN __has_feature(address_sanitizer)
#else
#define CALLTRACE_TEST_HAS_ASAN 0
#endif

using namespace calltrace;
using namespace testing_support;

namespace {

const char* const source = R"(
namespace shop {
enum class Kind { food, tool };
enum Flags { a = 1, b = 2 };
struct Base { virtual ~Base() {} int id; };
struct Item : virtual Base { const char* name; int low : 3; unsigned high : 5; double price[3]; Item* next; };
union Either { int i; float f; };
template <typename T> struct Box { T value; T get(int n) const { return value; } };
int total(const Item& item, float discount, Kind kind) { return item.low; }
long double wide(long double x, __int128 y, Either e, Flags f, int (*callback)(const char*), int (&m)[2][3]) { return x; }
}
static int twice(int n) { return n * 2; }
int main(int argc, char** argv) {
    auto lambda = [argc](short s) { return argc + s; };
    shop::Box<shop::Either> box{};
    box.get(1);
    try { if (argc > 5) throw 1; } catch (int) {}
    return lambda(3) + twice(4);
}
)";

struct Counts {
    int accepted = 0;
    int rejected = 0;
};

// Everything the tool reads from a file before it starts it, and the types of all arguments.
bool readEverything(std::vector<std::uint8_t> bytes) {
    std::shared_ptr<ElfFile> file;
    try {
        file = ElfFile::fromBytes(std::move(bytes), "damaged");
        Program program(file, "", [](const std::string&) {});
        CallInspector inspector{InspectionSettings{}};
        const auto symbols = [&](std::uint64_t address) { return program.symbolName(address); };
        FakeMemory memory;
        memory.put(0x7000, std::string(4096, '\x70'));
        Registers registers;
        registers.general.fill(0x7100);
        for (const Function& function : program.functions()) {
            const Signature& signature = program.signatureOf(function);
            for (const Parameter& parameter : signature.parameters) declaration(parameter.type, parameter.name);
            declaration(signature.result);
            inspector.arguments(program, function, {registers, memory, 0}, symbols);
            inspector.result(program, function, {registers, memory, 0}, symbols);
        }
        program.symbolName(0x1234);
        FrameTable frames(*file);
        for (const Function& function : program.functions()) {
            FrameState state;
            for (unsigned i = 0; i < 17; ++i) state.set(i, 0x7100);
            state.set(Registers::rip, function.entry + 4);
            bool isOutermost = false;
            frames.caller(state, false, 0, memory, isOutermost);
        }
        file->buildId();
        file->debugLink();
        file->alternateDebugLink();
        return true;
    } catch (const FormatError& error) {
        EXPECT_NE(std::string(error.what()), "");
        return false;
    }
}

struct Variant {
    std::string name;
    std::size_t compiler;
    std::vector<std::string> flags;
};

std::vector<Variant> variants() {
    std::vector<Variant> all = {{"Gcc5", 0, {"-g", "-gdwarf-5"}},
                                {"Gcc4Compressed", 0, {"-g", "-gdwarf-4", "-O2", "-gz"}},
                                {"GccTypeUnits", 0, {"-g", "-fdebug-types-section", "-O1"}}};
    if (compilers().size() > 1) all.push_back({"Clang5", 1, {"-g", "-O2"}});
    return all;
}

class DamagedFiles : public ::testing::TestWithParam<Variant> {
protected:
    void SetUp() override {
        workspace.write("small.cpp", source);
        ASSERT_TRUE(compile(workspace, "small.cpp", "small", GetParam().flags, compilers().at(GetParam().compiler)));
        const std::string text = workspace.read("small");
        original.assign(text.begin(), text.end());
        ASSERT_TRUE(readEverything(original));
        const auto file = ElfFile::fromBytes(original, "small");
        for (const ElfSection& section : file->sections())
            if (section.type != SHT_NOBITS && section.size > 0 && section.offset + section.size <= original.size() &&
                (section.name.compare(0, 7, ".debug_") == 0 || section.name == ".eh_frame" || section.name == ".symtab"))
                interesting.push_back(section);
        ASSERT_GE(interesting.size(), 6u);
    }
    void TearDown() override {
        rusage usage{};
        getrusage(RUSAGE_SELF, &usage);
        EXPECT_LT(usage.ru_maxrss, 1024 * 1024) << "KiB";
    }
    // Reads a file and measures the time it takes.
    void check(std::vector<std::uint8_t> bytes, Counts& counts, const std::string& what) {
        const auto start = std::chrono::steady_clock::now();
        ++(readEverything(std::move(bytes)) ? counts.accepted : counts.rejected);
        const std::chrono::duration<double> time = std::chrono::steady_clock::now() - start;
        EXPECT_LT(time.count(), 5) << what;
    }

    Workspace workspace;
    std::vector<std::uint8_t> original;
    std::vector<ElfSection> interesting;
};

INSTANTIATE_TEST_SUITE_P(Variants, DamagedFiles, ::testing::ValuesIn(variants()),
                         [](const ::testing::TestParamInfo<Variant>& info) { return info.param.name; });

TEST_P(DamagedFiles, ChangedBytes) {
    std::mt19937_64 random(5);
    Counts counts;
    for (int round = 0; round < 6000; ++round) {
        std::vector<std::uint8_t> bytes = original;
        const int changes = 1 + static_cast<int>(random() % 4);
        for (int i = 0; i < changes; ++i) {
            // Most changes go where the tool reads, a few anywhere, some into the headers.
            std::size_t position = 0;
            const std::uint64_t choice = random() % 16;
            if (choice == 0) {
                position = random() % bytes.size();
            } else if (choice == 1) {
                position = random() % 64;
            } else if (choice == 2) {
                position = bytes.size() - 1 - random() % 2000;
            } else {
                const ElfSection& section = interesting[random() % interesting.size()];
                position = section.offset + random() % section.size;
            }
            static constexpr std::uint8_t special[] = {0, 1, 0x7f, 0x80, 0xff, 0xfe, 0x40, 0x08};
            bytes[position] = random() % 2 ? special[random() % 8] : static_cast<std::uint8_t>(random());
        }
        check(std::move(bytes), counts, "round " + std::to_string(round));
        if (HasFailure()) break;
    }
    EXPECT_GT(counts.accepted, 100);
    EXPECT_GT(counts.rejected, 100);
}

TEST_P(DamagedFiles, CutOff) {
    Counts counts;
    for (std::size_t size = 0; size < original.size(); size += 1 + original.size() / 300)
        check({original.begin(), original.begin() + static_cast<std::ptrdiff_t>(size)}, counts, std::to_string(size));
    EXPECT_EQ(counts.accepted, 0);
}

// Files in which a few bytes describe a lot of work or memory. They are well-formed, so changed bytes hardly lead there.
class ExpensiveFiles : public ::testing::Test {
protected:
    struct Section {
        std::string name;
        std::uint32_t type;
        std::uint64_t address;
        std::string bytes;
    };

    static std::string number(std::uint64_t value, std::size_t size) {
        return std::string(reinterpret_cast<const char*>(&value), size);
    }
    static std::string uleb(std::uint64_t value) {
        std::string out;
        do {
            out += static_cast<char>((value & 127) | (value > 127 ? 128 : 0));
            value >>= 7;
        } while (value != 0);
        return out;
    }
    static std::string header(std::uint64_t sectionsAt, std::uint64_t count, std::uint64_t names) {
        Elf64_Ehdr header{};
        std::memcpy(header.e_ident, ELFMAG, SELFMAG);
        header.e_ident[EI_CLASS] = ELFCLASS64;
        header.e_ident[EI_DATA] = ELFDATA2LSB;
        header.e_ident[EI_VERSION] = EV_CURRENT;
        header.e_type = ET_EXEC;
        header.e_machine = EM_X86_64;
        header.e_version = EV_CURRENT;
        header.e_shoff = sectionsAt;
        header.e_ehsize = sizeof(Elf64_Ehdr);
        header.e_shentsize = sizeof(Elf64_Shdr);
        header.e_shnum = static_cast<Elf64_Half>(count);
        header.e_shstrndx = static_cast<Elf64_Half>(names);
        return std::string(reinterpret_cast<const char*>(&header), sizeof header);
    }
    static std::string elf(std::vector<Section> sections) {
        std::string names(1, '\0');
        std::string contents;
        std::vector<Elf64_Shdr> headers(1);
        sections.push_back({".shstrtab", SHT_STRTAB, 0, ""});
        for (Section& section : sections) {
            Elf64_Shdr entry{};
            entry.sh_name = static_cast<Elf64_Word>(names.size());
            names += section.name + '\0';
            if (&section == &sections.back()) section.bytes = names;
            entry.sh_type = section.type;
            entry.sh_flags = section.address ? SHF_ALLOC | SHF_EXECINSTR : 0;
            entry.sh_addr = section.address;
            entry.sh_offset = sizeof(Elf64_Ehdr) + contents.size();
            entry.sh_size = section.bytes.size();
            contents += section.bytes;
            headers.push_back(entry);
        }
        return header(sizeof(Elf64_Ehdr) + contents.size(), headers.size(), headers.size() - 1) + contents +
               std::string(reinterpret_cast<const char*>(headers.data()), headers.size() * sizeof(Elf64_Shdr));
    }
    // Sections of one unit in version 4 with the given entries.
    static std::string program(const std::string& entries, const std::string& strings, const std::string& ranges) {
        const auto abbreviation = [](unsigned code, unsigned tag, bool children, const std::vector<unsigned>& attributes) {
            std::string out = uleb(code) + uleb(tag) + (children ? '\1' : '\0');
            for (const unsigned value : attributes) out += uleb(value);
            return out + std::string(2, '\0');
        };
        const std::string abbreviations =
            abbreviation(1, 0x11, true, {0x03, 0x08, 0x11, 0x01}) +                 // unit: name, low_pc
            abbreviation(2, 0x2e, false, {0x03, 0x08, 0x55, 0x17, 0x3b, 0x0b}) +    // function: name, ranges, line
            abbreviation(3, 0x39, true, {0x03, 0x0e}) +                             // namespace: name in .debug_str
            abbreviation(4, 0x2e, false, {0x03, 0x08, 0x11, 0x01, 0x3b, 0x0b}) +    // function: name, low_pc, line
            std::string(1, '\0');
        const std::string body = uleb(1) + "a.c" + '\0' + number(0, 8) + entries + '\0';
        const std::string info = number(body.size() + 7, 4) + number(4, 2) + number(0, 4) + number(8, 1) + body;
        return elf({{".text", SHT_PROGBITS, code, std::string(4096, '\xc3')},
                    {".debug_info", SHT_PROGBITS, 0, info},
                    {".debug_abbrev", SHT_PROGBITS, 0, abbreviations},
                    {".debug_str", SHT_PROGBITS, 0, strings},
                    {".debug_ranges", SHT_PROGBITS, 0, ranges}});
    }
    // Lists the functions with a limited address space, which would end a tool that needs more with another message.
    RunResult list(const std::string& bytes, const std::string& name = "program") {
        workspace.write(name, bytes);
        chmod(workspace.path(name).c_str(), 0755);
        RunSettings settings;
        settings.directory = workspace.path();
        settings.seconds = 10;
#if defined(__SANITIZE_ADDRESS__) || CALLTRACE_TEST_HAS_ASAN
        const std::string limit;  // the sanitizer reserves a large part of the address space
#else
        const std::string limit = "ulimit -v 1048576; ";
#endif
        const RunResult result = run({"/bin/sh", "-c", limit + "exec '" + toolPath() + "' --list ./program"}, settings);
        expectClean(result);
        EXPECT_EQ(result.err.find("not enough memory"), std::string::npos) << result.err;
        return result;
    }

    static constexpr std::uint64_t code = 0x401000;
    Workspace workspace;
};

TEST_F(ExpensiveFiles, SectionsThatShareTheirBytes) {
    constexpr std::uint64_t count = 8000;
    constexpr std::uint64_t large = 1000000;
    // Once every section has the same endless name, once every section is a note that covers the whole file.
    for (const std::uint32_t type : {SHT_PROGBITS, SHT_NOTE}) {
        std::string bytes = header(sizeof(Elf64_Ehdr) + large, count, 0) + std::string(large, 'A');
        for (std::uint64_t i = 0; i < count; ++i) {
            Elf64_Shdr entry{};
            entry.sh_type = i == 0 ? SHT_STRTAB : type;
            entry.sh_name = type == SHT_NOTE ? large - 1 : 0;
            entry.sh_offset = sizeof(Elf64_Ehdr);
            entry.sh_size = large;
            bytes.append(reinterpret_cast<const char*>(&entry), sizeof entry);
        }
        const RunResult result = list(bytes);
        EXPECT_EQ(result.status, 125);
        EXPECT_EQ(result.err, "calltrace: ./program: no debug information; compile it with -g\n");
    }
}

TEST_F(ExpensiveFiles, FunctionsThatShareALongList) {
    std::string ranges;
    for (int i = 0; i < 100000; ++i) ranges += number(~std::uint64_t{0}, 8) + number(0, 8);  // only sets the base
    ranges += number(code, 8) + number(code + 1, 8) + std::string(16, '\0');
    std::string entries;
    for (int i = 0; i < 100000; ++i) entries += uleb(2) + "f" + '\0' + number(0, 4) + number(1, 1);
    const RunResult result = list(program(entries, std::string(1, '\0'), ranges));
    EXPECT_NE(result.err.find("it repeats itself endlessly"), std::string::npos) << result.err;
}

TEST_F(ExpensiveFiles, ScopesThatShareALongName) {
    constexpr std::uint64_t length = 16000;
    const std::string strings = '\0' + std::string(length, 'N') + '\0';
    std::string entries = uleb(3) + number(1, 4);
    for (std::uint64_t i = 0; i < 200000; ++i)
        entries += uleb(3) + number(length, 4) + uleb(4) + "f" + '\0' + number(code + i % 4000, 8) + number(1, 1) + '\0';
    const RunResult result = list(program(entries + '\0', strings, ""));
    EXPECT_NE(result.err.find("the names are too long"), std::string::npos) << result.err;
}

TEST_F(ExpensiveFiles, PackageIndexWithoutColumns) {
    workspace.write("split.cpp", "int main() { return 0; }\n");
    ASSERT_TRUE(compile(workspace, "split.cpp", "program", {"-g", "-gsplit-dwarf"}));
    const std::string index = number(5, 4) + number(0, 4) + number(0xffffffff, 4) + number(0, 4);
    workspace.write("program.dwp", elf({{".debug_cu_index", SHT_PROGBITS, 0, index}}));
    const RunResult result = list(workspace.read("program"));
    EXPECT_EQ(result.status, 0);
    EXPECT_EQ(result.out, "main   split.cpp:1\n");
    EXPECT_NE(result.err.find("program.dwp: "), std::string::npos) << result.err;
}

// The same through the program: a message and status 125.
TEST(DamagedPrograms, EndWithAMessage) {
    Workspace workspace;
    workspace.write("small.cpp", source);
    ASSERT_TRUE(compile(workspace, "small.cpp", "small"));
    const std::string original = workspace.read("small");
    for (const std::size_t size : {std::size_t{3}, std::size_t{40}, std::size_t{200}, original.size() / 2, original.size() - 100}) {
        workspace.write("cut", original.substr(0, size));
        chmod(workspace.path("cut").c_str(), 0755);
        for (const std::vector<std::string>& arguments : {std::vector<std::string>{"--list", "./cut"}, {"./cut"}}) {
            const RunResult result = testing_support::calltrace(workspace, arguments);
            expectClean(result);
            EXPECT_EQ(result.status, 125);
            EXPECT_EQ(result.out, "");
            EXPECT_EQ(result.err.compare(0, 18, "calltrace: ./cut: "), 0) << result.err;
            EXPECT_EQ(lines(result.err).size(), 1u);
        }
    }
}

}  // namespace
