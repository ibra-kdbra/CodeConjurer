// AdLib instrument bank, .BNK. All numbers are little endian.
//
//   Header, 28 bytes                     Name entry, 12 bytes        Instrument, 30 bytes
//    0  version, major and minor         0  number of the record     0  percussive
//    2  "ADLIB-"                         2  1: in use                1  number of the percussion voice
//    8  records in use                   3  name, 9 bytes            2  modulator, 13 bytes
//   10  records in the file                                         15  carrier, 13 bytes
//   12  position of the names                                       28  waveform of the modulator
//   16  position of the instruments                                 29  waveform of the carrier
//   20  not used, 8 bytes
#include <algorithm>

#include "formats/banks.hpp"
#include "formats/bytes.hpp"
#include "model/text.hpp"

namespace fm {
namespace {

constexpr std::size_t kHeader = 28;
constexpr std::size_t kNameEntry = 12;
constexpr std::size_t kRecord = 30;
constexpr std::size_t kNameSize = 9;

// Reads one field after the other and cuts each one to its bits.
class FieldReader {
public:
    FieldReader(const std::string& data, std::size_t offset) : data_(data), at_(offset) {}
    std::uint8_t field(unsigned largest) {
        const std::uint8_t value = byteAt(data_, at_++);
        cut_ = cut_ || value > largest;
        return static_cast<std::uint8_t>(value & largest);
    }
    bool isSet() { return byteAt(data_, at_++) != 0; }
    void skip() { ++at_; }
    bool wasCut() const { return cut_; }

private:
    const std::string& data_;
    std::size_t at_;
    bool cut_ = false;
};

struct OperatorFields {
    Operator values;
    std::uint8_t feedback = 0;
    bool frequencyModulation = false;
};

OperatorFields readOperator(FieldReader& reader, bool isModulator) {
    OperatorFields result;
    result.values.keyScaleLevel = reader.field(3);
    result.values.multiplier = reader.field(15);
    if (isModulator) result.feedback = reader.field(7);
    else reader.skip(); // has no meaning for the carrier
    result.values.attack = reader.field(15);
    result.values.sustainLevel = reader.field(15);
    result.values.sustained = reader.isSet();
    result.values.decay = reader.field(15);
    result.values.release = reader.field(15);
    result.values.totalLevel = reader.field(63);
    result.values.tremolo = reader.field(1) != 0;
    result.values.vibrato = reader.field(1) != 0;
    result.values.keyScaleRate = reader.field(1) != 0;
    result.frequencyModulation = reader.isSet(); // 0 means additive in this format
    return result;
}

void readRecord(const std::string& data, std::size_t offset, Instrument& instrument) {
    FieldReader reader(data, offset);
    instrument.percussive = reader.isSet();
    instrument.voice = byteAt(data, offset + 1);
    if (!instrument.percussive) instrument.voice = 0;
    reader.skip();
    const OperatorFields modulator = readOperator(reader, true);
    const OperatorFields carrier = readOperator(reader, false);
    instrument.modulator = modulator.values;
    instrument.carrier = carrier.values;
    instrument.feedback = modulator.feedback;
    instrument.additive = !modulator.frequencyModulation;
    instrument.modulator.waveform = reader.field(7);
    instrument.carrier.waveform = reader.field(7);
    instrument.wasCut = reader.wasCut();
}

void checkPart(const std::string& what, std::uint64_t offset, std::uint64_t count, std::uint64_t each, std::uint64_t size) {
    if (count == 0) return;
    if (offset < kHeader) throw FormatError("the " + what + " begin at " + offsetText(offset) + ", inside of the header");
    const std::uint64_t end = offset + count * each;
    if (end > size)
        throw FormatError(std::to_string(count) + " " + (count == 1 ? what.substr(0, what.size() - 1) : what) + " from " + offsetText(offset) +
                          (count == 1 ? " on needs" : " on need") + " a file of " + std::to_string(end) + " bytes, but it has only " +
                          std::to_string(size));
}

} // namespace

Bank readBnk(const std::string& data, Report& report) {
    if (data.size() < 8 || data.compare(2, 6, "ADLIB-") != 0) throw FormatError("this is no AdLib bank: \"ADLIB-\" is missing at offset 0x2");
    if (data.size() < kHeader)
        throw FormatError("the header needs " + std::to_string(kHeader) + " bytes, but the file has only " + std::to_string(data.size()));
    const std::size_t announcedUse = wordAt(data, 8);
    const std::size_t total = wordAt(data, 10);
    const std::size_t names = longAt(data, 12);
    const std::size_t records = longAt(data, 16);
    // Banks of some games have the version 0.0 and do not use the flags in the usual way.
    const bool gameVariant = byteAt(data, 0) == 0 && byteAt(data, 1) == 0;

    checkPart("names", names, total, kNameEntry, data.size());
    checkPart("instruments", records, total, kRecord, data.size());
    if (total > 0 && names < records + total * kRecord && records < names + total * kNameEntry)
        throw FormatError("the names at " + offsetText(names) + " and the instruments at " + offsetText(records) + " overlap");
    if (announcedUse > total)
        throw FormatError("the header announces " + std::to_string(announcedUse) + " records in use, but there are only " + std::to_string(total));

    Bank bank;
    bank.instruments.resize(total);
    for (std::size_t i = 0; i < total; ++i) {
        bank.instruments[i].number = static_cast<int>(i);
        bank.instruments[i].used = gameVariant;
    }

    // Used entries come first: a free one often has the number 0 without meaning record 0.
    std::vector<bool> named(total, false);
    std::size_t inUse = 0;
    std::size_t doubled = 0;
    std::string firstDoubled;
    for (const bool wantUsed : {true, false})
        for (std::size_t i = 0; i < total; ++i) {
            const std::size_t entry = names + i * kNameEntry;
            const bool used = gameVariant || byteAt(data, entry + 2) != 0;
            if (used != wantUsed) continue;
            const std::size_t record = wordAt(data, entry);
            if (record >= total) {
                if (!used) continue;
                throw FormatError("name " + std::to_string(i) + " belongs to record " + std::to_string(record) + ", but there are only " +
                                  std::to_string(total) + " records");
            }
            if (named[record]) {
                if (used && doubled++ == 0) firstDoubled = std::to_string(record);
                continue;
            }
            named[record] = true;
            inUse += used ? 1 : 0;
            Instrument& instrument = bank.instruments[record];
            instrument.used = used;
            instrument.rawName = nameAt(data, entry + 3, kNameSize);
            instrument.name = fromCodePage437(instrument.rawName);
        }

    for (std::size_t i = 0; i < total; ++i) readRecord(data, records + i * kRecord, bank.instruments[i]);

    if (doubled > 0)
        report.warn(std::to_string(doubled) + (doubled == 1 ? " name belongs" : " names belong") +
                    " to a record that has a name already, beginning with record " + firstDoubled + "; the first name counts");
    if (gameVariant) report.hint("this bank has the version 0.0; all of its records are taken as in use");
    else if (inUse != announcedUse)
        report.hint("the header announces " + std::to_string(announcedUse) + (announcedUse == 1 ? " record" : " records") + " in use, the list of names " + std::to_string(inUse) +
                    "; the list counts");
    return bank;
}

std::string writeBnk(const Bank& bank) {
    const std::size_t total = bank.instruments.size();
    if (total > 0xFFFF) throw FormatError("an AdLib bank holds 65535 instruments at most");
    std::string data("\x01\x00" "ADLIB-", 8);
    const auto isUsed = [](const Instrument& instrument) { return instrument.used; };
    addWord(data, static_cast<unsigned>(std::count_if(bank.instruments.begin(), bank.instruments.end(), isUsed)));
    addWord(data, static_cast<unsigned>(total));
    addLong(data, static_cast<std::uint32_t>(kHeader));
    addLong(data, static_cast<std::uint32_t>(kHeader + total * kNameEntry));
    data.append(8, '\0');

    // Programs look for a name by halving, so the used entries are sorted and stand in front.
    std::vector<std::size_t> order(total);
    for (std::size_t i = 0; i < total; ++i) order[i] = i;
    std::stable_sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
        const Instrument& first = bank.instruments[a];
        const Instrument& second = bank.instruments[b];
        return first.used != second.used ? first.used : first.rawName < second.rawName;
    });
    for (const std::size_t i : order) {
        addWord(data, static_cast<unsigned>(i));
        addByte(data, bank.instruments[i].used ? 1 : 0);
        addName(data, bank.instruments[i].rawName.substr(0, kNameSize - 1), kNameSize);
    }
    for (const Instrument& instrument : bank.instruments) {
        addByte(data, instrument.percussive ? 1 : 0);
        addByte(data, instrument.voice);
        for (const Operator* one : {&instrument.modulator, &instrument.carrier}) {
            const std::uint8_t feedback = one == &instrument.modulator ? instrument.feedback : std::uint8_t{0};
            addBytes(data, {one->keyScaleLevel, one->multiplier, feedback, one->attack, one->sustainLevel, one->sustained, one->decay,
                            one->release, one->totalLevel, one->tremolo, one->vibrato, one->keyScaleRate, !instrument.additive});
        }
        addBytes(data, {instrument.modulator.waveform, instrument.carrier.waveform});
    }
    return data;
}

} // namespace fm
