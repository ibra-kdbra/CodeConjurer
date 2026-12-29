// Creative instrument bank, .IBK: "IBK" 0x1A, 128 instruments of 16 bytes, 128 names of 9 bytes.
//
// An instrument holds the registers of the chip, those of the modulator and the carrier in turn:
// 0x20, 0x40, 0x60, 0x80, 0xE0, then 0xC0 once; then the number of the percussion voice, the
// transposition, the note of a percussive instrument and two bytes that are not used.
#include "formats/banks.hpp"
#include "formats/bytes.hpp"
#include "model/text.hpp"

namespace fm {
namespace {

constexpr std::size_t kInstruments = 128;
constexpr std::size_t kRecord = 16;
constexpr std::size_t kNameSize = 9;
constexpr std::size_t kNames = 4 + kInstruments * kRecord;
constexpr std::size_t kFile = kNames + kInstruments * kNameSize;

} // namespace

Bank readIbk(const std::string& data, Report& report) {
    if (data.compare(0, 4, "IBK\x1A") != 0) throw FormatError("this is no Creative bank: \"IBK\" and 0x1A are missing at the beginning");
    if (data.size() < kFile)
        throw FormatError("a Creative bank has " + std::to_string(kFile) + " bytes, but the file has only " + std::to_string(data.size()));
    if (data.size() > kFile) {
        const std::size_t rest = data.size() - kFile;
        report.warn(std::to_string(rest) + (rest == 1 ? " byte behind the end of the bank is" : " bytes behind the end of the bank are") + " ignored");
    };

    Bank bank;
    for (std::size_t i = 0; i < kInstruments; ++i) {
        const std::size_t at = 4 + i * kRecord;
        Instrument instrument;
        instrument.number = static_cast<int>(i);
        instrument.rawName = nameAt(data, kNames + i * kNameSize, kNameSize);
        instrument.name = fromCodePage437(instrument.rawName);
        for (const bool second : {false, true}) {
            const std::size_t first = at + (second ? 1 : 0);
            const Registers registers{byteAt(data, first), byteAt(data, first + 2), byteAt(data, first + 4), byteAt(data, first + 6),
                                      byteAt(data, first + 8)};
            (second ? instrument.carrier : instrument.modulator) = fromRegisters(registers);
            instrument.wasCut = instrument.wasCut || registers.rE0 > 7;
        }
        const std::uint8_t connection = byteAt(data, at + 10);
        // Bits 4 to 7 choose the outputs of an OPL3 and are no part of the sound.
        instrument.feedback = connection >> 1 & 7;
        instrument.additive = (connection & 1) != 0;
        instrument.voice = byteAt(data, at + 11);
        instrument.percussive = instrument.voice != 0;
        instrument.transposition = static_cast<std::int8_t>(byteAt(data, at + 12));
        instrument.fixedNote = byteAt(data, at + 13);
        bank.instruments.push_back(std::move(instrument));
    }
    return bank;
}

std::string writeIbk(const Bank& bank) {
    if (bank.instruments.size() > kInstruments) throw FormatError("a Creative bank holds 128 instruments");
    std::string data = "IBK\x1A";
    std::string names;
    for (std::size_t i = 0; i < kInstruments; ++i) {
        const Instrument instrument = i < bank.instruments.size() ? bank.instruments[i] : Instrument();
        const Registers m = toRegisters(instrument.modulator);
        const Registers c = toRegisters(instrument.carrier);
        addBytes(data, {m.r20, c.r20, m.r40, c.r40, m.r60, c.r60, m.r80, c.r80, m.rE0, c.rE0, connectionRegister(instrument), instrument.voice,
                        static_cast<std::uint8_t>(instrument.transposition), instrument.fixedNote, 0, 0});
        addName(names, instrument.rawName.substr(0, kNameSize - 1), kNameSize);
    }
    return data + names;
}

} // namespace fm
