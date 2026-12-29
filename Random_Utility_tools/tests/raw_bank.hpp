// Banks made byte by byte, and what has to come out of them. This is written from the tables of
// the formats and uses nothing of the library, so that both can be compared.
#pragma once

#include <array>
#include <cstdint>
#include <cstdio>
#include <random>
#include <string>
#include <vector>

namespace raw {

using Byte = unsigned char;

inline void number(std::string& data, unsigned long long value, int bytes) {
    for (int i = 0; i < bytes; ++i) data += static_cast<char>(static_cast<Byte>(value >> (8 * i)));
}

// The places in the 13 bytes of an operator in a .BNK file
enum Field { Ksl, Multiplier, Feedback, Attack, SustainLevel, Held, Decay, Release, Level, Tremolo, Vibrato, Ksr, Connection };

// The 30 bytes of an instrument in a .BNK file
struct Record {
    std::array<Byte, 30> bytes{};

    Byte& percussive() { return bytes[0]; }
    Byte& voice() { return bytes[1]; }
    Byte& at(int carrier, Field field) { return bytes[static_cast<std::size_t>(2 + 13 * carrier + field)]; }
    Byte at(int carrier, Field field) const { return bytes[static_cast<std::size_t>(2 + 13 * carrier + field)]; }
    Byte& wave(int carrier) { return bytes[static_cast<std::size_t>(28 + carrier)]; }
    Byte wave(int carrier) const { return bytes[static_cast<std::size_t>(28 + carrier)]; }
};

struct Entry {
    unsigned record = 0;
    unsigned flag = 1;
    std::string name; // up to 9 bytes
};

struct File {
    std::vector<Record> records;
    std::vector<Entry> names;
    unsigned major = 1, minor = 0;
    int announced = -1;     // records in use; -1: count the flags
    bool namesBehind = false;
    std::size_t gap = 0;    // bytes in front of each part and at the end

    std::string bytes() const {
        std::string head;
        head += static_cast<char>(major);
        head += static_cast<char>(minor);
        head += "ADLIB-";
        unsigned used = 0;
        for (const Entry& entry : names) used += entry.flag != 0 ? 1 : 0;
        number(head, announced >= 0 ? static_cast<unsigned>(announced) : used, 2);
        number(head, records.size(), 2);
        std::string list, data;
        for (const Entry& entry : names) {
            number(list, entry.record, 2);
            number(list, entry.flag, 1);
            std::string name = entry.name;
            name.resize(9, '\0');
            list += name;
        }
        for (const Record& record : records) data.append(reinterpret_cast<const char*>(record.bytes.data()), record.bytes.size());
        const std::string filler(gap, '\x5A');
        const std::size_t first = 28 + gap;
        const std::size_t second = first + (namesBehind ? data.size() : list.size()) + gap;
        number(head, namesBehind ? second : first, 4);
        number(head, namesBehind ? first : second, 4);
        head.append(8, '\0');
        return head + filler + (namesBehind ? data : list) + filler + (namesBehind ? list : data) + filler;
    }
};

// `count` records with names in the same order: I0, I1, ...
inline File plainFile(std::vector<Record> records) {
    File file;
    for (unsigned i = 0; i < records.size(); ++i) file.names.push_back({i, 1, "I" + std::to_string(i)});
    file.records = std::move(records);
    return file;
}

inline Record demo() {
    Record record;
    const Byte bytes[30] = {0, 0, 0, 1, 5, 15, 3, 1, 2, 7, 16, 1, 0, 0, 1, 0, 1, 0, 15, 3, 0, 2, 7, 0, 0, 0, 0, 0, 2, 0};
    std::copy(bytes, bytes + 30, record.bytes.begin());
    return record;
}

inline Record randomRecord(std::mt19937& random, bool inRange) {
    const Byte largest[13] = {3, 15, 7, 15, 15, 1, 15, 15, 63, 1, 1, 1, 1};
    Record record;
    for (Byte& byte : record.bytes) byte = static_cast<Byte>(random());
    record.percussive() = random() % 4 == 0 ? 1 : 0;
    record.voice() = record.percussive() != 0 ? static_cast<Byte>(6 + random() % 5) : 0;
    if (!inRange) return record;
    for (int carrier = 0; carrier < 2; ++carrier) {
        for (int field = 0; field < 13; ++field) record.at(carrier, static_cast<Field>(field)) &= largest[field];
        record.wave(carrier) &= 7;
    }
    return record;
}

// ---- What the formats have to contain ----

inline int bit(Byte value, int mask) { return (value & 1) != 0 ? mask : 0; }
inline int additive(const Record& r) { return r.at(0, Connection) == 0 ? 1 : 0; }
inline int feedback(const Record& r) { return r.at(0, Feedback) % 8; }

// Registers 0x20, 0x40, 0x60, 0x80, 0xE0
inline std::array<int, 5> registers(const Record& r, int c) {
    return {bit(r.at(c, Tremolo), 128) + bit(r.at(c, Vibrato), 64) + (r.at(c, Held) != 0 ? 32 : 0) + bit(r.at(c, Ksr), 16) + r.at(c, Multiplier) % 16,
            r.at(c, Ksl) % 4 * 64 + r.at(c, Level) % 64, r.at(c, Attack) % 16 * 16 + r.at(c, Decay) % 16,
            r.at(c, SustainLevel) % 16 * 16 + r.at(c, Release) % 16, r.wave(c) % 8};
}

// The 28 bytes of .OP3
inline std::string op3(const Record& r) {
    std::string data;
    for (int c = 0; c < 2; ++c)
        for (const int value : registers(r, c)) data += static_cast<char>(value);
    data += std::string(12, '\0');
    for (const int value : {0x10, 0, 0x30 + feedback(r) * 2 + additive(r), 0, 2, 0}) data += static_cast<char>(value);
    return data;
}

// The 11 registers of .SBI and .IBK
inline std::string registerPairs(const Record& r) {
    std::string data;
    for (std::size_t i = 0; i < 5; ++i)
        for (int c = 0; c < 2; ++c) data += static_cast<char>(registers(r, c)[i]);
    return data + static_cast<char>(feedback(r) * 2 + additive(r));
}

inline std::string sbi(const Record& r, const std::string& name) {
    std::string data = "SBI\x1A" + name + std::string(32 - name.size(), '\0') + registerPairs(r);
    data += static_cast<char>(r.bytes[0] != 0 ? r.bytes[1] : 0);
    return data + std::string(4, '\0');
}

// The numbers in a definition for mode 1 to 7, without number and name
inline std::vector<int> music(const Record& r, int mode) {
    std::vector<int> result;
    const std::array<int, 5> m = registers(r, 0), c = registers(r, 1);
    if (mode == 1) {
        for (std::size_t i = 0; i < 5; ++i) {
            result.push_back(i == 4 ? m[i] % 4 : m[i]);
            result.push_back(i == 4 ? c[i] % 4 : c[i]);
        }
        result.push_back(feedback(r) * 2 + additive(r));
        return result;
    }
    if (mode == 2) {
        result.assign(m.begin(), m.end());
        result.insert(result.end(), c.begin(), c.end());
        result.push_back(additive(r) * 16 + feedback(r));
        return result;
    }
    const int attackOf[16] = {0, 2, 4, 6, 8, 10, 12, 14, 16, 18, 20, 22, 24, 26, 28, 31};
    const int multiplierOf[16] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 10, 12, 12, 15, 15};
    result = {additive(r) * (mode == 6 ? 2 : 1), feedback(r)};
    for (int i = 0; i < 2; ++i) {
        const int wave = r.wave(i) % 8, attack = r.at(i, Attack) % 16, decay = r.at(i, Decay) % 16, release = r.at(i, Release) % 16;
        const int held = r.at(i, Held) != 0 ? 1 : 0, sustain = r.at(i, SustainLevel) % 16, level = r.at(i, Level) % 64;
        const int ksr = r.at(i, Ksr) % 2, ksl = r.at(i, Ksl) % 4, multiplier = r.at(i, Multiplier) % 16, tremolo = r.at(i, Tremolo) % 2;
        std::vector<int> line;
        if (mode == 3) line = {wave, attack, decay, release, held, sustain, level, ksr, ksl, multiplier, tremolo};
        else if (mode == 7) line = {wave, attack, decay, (1 - held) * release, release, sustain, level, ksr, ksl, multiplier, 0, tremolo};
        else {
            if (mode == 6) line = {wave};
            for (const int value : {attackOf[attack], 2 * decay, (1 - held) * 2 * release, release, sustain, level, 2 * ksr, multiplierOf[multiplier], 0})
                line.push_back(value);
            if (mode != 4) line.push_back(0);
            line.push_back(tremolo);
        }
        result.insert(result.end(), line.begin(), line.end());
    }
    return result;
}

} // namespace raw
