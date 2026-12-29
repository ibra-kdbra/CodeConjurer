// Damaged and random files. Whatever a file contains, a reader returns something or refuses it
// with a FormatError. This program uses only the library, so that it can also be built with
// MemorySanitizer, for which everything has to be compiled with the same options. The checksum
// over all results is the same for every compiler.
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <random>

#include "formats/banks.hpp"
#include "formats/music.hpp"
#include "formats/opl_files.hpp"
#include "formats/opn.hpp"
#include "formats/patch_table.hpp"
#include "model/demo.hpp"
#include "model/text.hpp"

#if defined(__has_feature)
#if __has_feature(memory_sanitizer)
#include <sanitizer/msan_interface.h>
#define FM_KNOWN_TEXT(text) __msan_unpoison_string(text)
#define FM_WITHOUT_TABLES
#endif
#endif
#ifndef FM_KNOWN_TEXT
#define FM_KNOWN_TEXT(text)
#endif

using namespace fm;

namespace {

unsigned long long checksum = 0;
long good = 0, refused = 0;

// Looks at every byte, so that a value that was never set is noticed.
void use(const std::string& text) {
    for (const char c : text) checksum = checksum * 31 + static_cast<unsigned char>(c);
    if (checksum == 1) std::puts("");
}

void use(const Report& report) {
    for (const std::string& line : report.warnings()) use(line);
    for (const std::string& line : report.hints()) use(line);
}

void useBank(Bank bank, Report& report) {
    use(writeOp3(bank, report));
    if (bank.instruments.size() > 32) bank.instruments.resize(32);
    for (const Instrument& instrument : bank.instruments) use(writeSbi(instrument, report));
    for (const MusicTargetName& target : musicTargets()) use(writeMusic(bank, target.target, "x", 0, report));
    if (!bank.instruments.empty()) use(writeOplHeader(bank, "x", 0, report));
}

using Reader = std::function<void(const std::string&, Report&)>;

void readTable(const std::string& data, Report& report) {
#ifdef FM_WITHOUT_TABLES
    // The tree of std::map is inside of the standard library as well, so MemorySanitizer would
    // report errors that are none.
    static_cast<void>(data);
    static_cast<void>(report);
#else
    for (const bool skipBad : {false, true}) {
        TableSummary summary;
        use(writePatchList(readPatchTable(asValidUtf8(data), skipBad, report, summary), "x"));
    }
#endif
}

const Reader kBnk = [](const std::string& data, Report& report) { useBank(readBnk(data, report), report); };
const Reader kIbk = [](const std::string& data, Report& report) { useBank(readIbk(data, report), report); };
const Reader kOpn = [](const std::string& data, Report& report) {
    const std::vector<OpnInstrument> instruments = readPc98(data, 0, 0, report);
    use(writeFmmidi(instruments, report));
    use(writeVopm(instruments, "x", true, report));
    use(listOpn(instruments));
};

void feed(const Reader& reader, const std::string& data) {
    Report report;
    try {
        reader(data, report);
        ++good;
    } catch (const FormatError& error) {
        // Exceptions keep their text inside of the standard library, where MemorySanitizer sees nothing.
        FM_KNOWN_TEXT(error.what());
        use(error.what());
        ++refused;
    }
    use(report);
}

void expect(bool condition, const char* text) {
    if (condition) return;
    std::printf("wrong: %s\n", text);
    std::exit(1);
}

} // namespace

int main() {
    const std::string bnk = writeBnk(demoBank());
    const std::string ibk = writeIbk(demoBank());

    // Cut off at every byte
    for (std::size_t size = 0; size < bnk.size(); ++size) feed(kBnk, bnk.substr(0, size));
    expect(good == 0, "a part of a .BNK is refused");
    for (std::size_t size = 0; size < ibk.size(); ++size) feed(kIbk, ibk.substr(0, size));
    expect(good == 0, "a part of an .IBK is refused");
    for (std::size_t size = 0; size < demoPc98().size(); ++size) feed(kOpn, demoPc98().substr(0, size));
    expect(good == 128, "64 bytes are the shortest PC-98 data");
    for (std::size_t size = 0; size <= demoTable().size(); ++size) feed(readTable, demoTable().substr(0, size));

    // Every field of the header, and every number in the list of names, with extreme values
    for (std::size_t offset = 0; offset < 28 + 12 * 10; ++offset)
        for (const std::size_t size : {1u, 2u, 4u})
            for (const unsigned long value : {0ul, 1ul, 0x7FFFul, 0xFFFFul, 0x7FFFFFFFul, 0x80000000ul, 0xFFFFFFE0ul, 0xFFFFFFFFul}) {
                std::string data = bnk;
                for (std::size_t i = 0; i < size; ++i) data[offset + i] = static_cast<char>(static_cast<unsigned char>(value >> (8 * i)));
                feed(kBnk, data);
            }

    std::mt19937 random(1987);
    const auto randomBytes = [&](std::size_t size) {
        std::string data(size, '\0');
        for (char& c : data) c = static_cast<char>(static_cast<unsigned char>(random()));
        return data;
    };
    for (int i = 0; i < 20000; ++i) {
        const std::size_t size = random() % 600;
        const std::string noise = randomBytes(size);
        switch (i % 8) {
        case 0: feed(kBnk, noise); break;
        case 1: feed(kBnk, "\x01" "0ADLIB-" + noise); break;
        case 2: { // a good header, everything else is random
            std::string data = std::string("\x01\x00" "ADLIB-", 8);
            const std::size_t count = random() % 12;
            const std::size_t rest = random() % 40;
            for (const std::size_t value : {random() % (count + 1), count}) data += static_cast<char>(value), data += '\0';
            for (const std::size_t value : {std::size_t{28}, 28 + count * 12}) data += static_cast<char>(value), data += std::string(3, '\0');
            data += std::string(8, '\0');
            for (std::size_t k = 0; k < count; ++k) {
                const std::size_t numbers = count + (random() % 20 == 0 ? 2 : 1); // more than there are records
                data += static_cast<char>(random() % numbers);
                data += '\0';
                data += static_cast<char>(random() % 3);
                data += randomBytes(9);
            }
            feed(kBnk, data + randomBytes(count * 30 + rest));
            break;
        }
        case 3: feed(kIbk, i % 16 == 3 ? noise : "IBK\x1A" + randomBytes(3190 + random() % 20)); break;
        case 4: feed(kOpn, noise); break;
        case 5: { // a table made of the pieces that matter
            const char* const pieces[] = {",", ",", ",", "\n", "\r\n", "\"", "1", "127", "128", "MSB", "LSB", "PC", "Type", "Bank", "Name", "x", " ", "=", "[", "]"};
            std::string table = i % 16 == 5 ? "" : "Type,Bank,Name,MSB,LSB,PC\n";
            for (std::size_t k = 0; k < size / 4; ++k) table += pieces[random() % 20];
            feed(readTable, table);
            break;
        }
        case 6: feed(readTable, noise); break;
        default: { // one changed byte in a good file
            std::string data = random() % 2 == 0 ? bnk : ibk;
            const bool isBnk = data.size() == bnk.size();
            data[random() % data.size()] = static_cast<char>(static_cast<unsigned char>(random()));
            feed(isBnk ? kBnk : kIbk, data);
        }
        }
        for (const char* name : {"utf-8", "utf-16", "utf-16be", "windows-1252", "cp437"}) {
            try {
                const std::string text = toUtf8(noise, name);
                expect(findInvalidUtf8(text) == std::string::npos, "the result of toUtf8 is UTF-8");
                use(text);
            } catch (const InvalidText& error) {
                use(error.before);
            }
        }
        expect(findInvalidUtf8(fromCodePage437(noise)) == std::string::npos, "code page 437 becomes UTF-8");
        expect(findInvalidUtf8(asValidUtf8(noise)) == std::string::npos, "asValidUtf8");
    }
    expect(good > 5000 && refused > 5000, "both results appear often");
    std::printf("%ld files accepted, %ld refused, checksum %016llx\n", good, refused, checksum);
}
