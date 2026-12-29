#include "formats/opl_files.hpp"

#include <algorithm>
#include <cstdio>

#include "formats/bytes.hpp"
#include "formats/losses.hpp"
#include "model/text.hpp"

namespace fm {
namespace {

constexpr std::size_t kPatch = 28;

// The five registers of the modulator, the same of the carrier, room for two operators more,
// then values that the driver reads as words: 0x10, register 0xC0 with both outputs on, 2.
std::string patchOf(const Instrument& instrument) {
    std::string data;
    for (const Operator* one : {&instrument.modulator, &instrument.carrier}) {
        const Registers r = toRegisters(*one);
        addBytes(data, {r.r20, r.r40, r.r60, r.r80, r.rE0});
    }
    data.append(12, '\0');
    addWord(data, 0x10);
    addWord(data, connectionRegister(instrument) | 0x30u);
    addWord(data, 2);
    return data;
}

std::string number(int value) {
    char text[16];
    std::snprintf(text, sizeof text, "%3d", value);
    return text;
}

} // namespace

std::string writeOp3(const Bank& bank, Report& report) {
    std::string data;
    data.reserve(bank.instruments.size() * kPatch);
    for (const Instrument& instrument : bank.instruments) {
        reportMelodicUse(instrument, report);
        reportFixedNote(instrument, report);
        data += patchOf(instrument);
    }
    return data;
}

std::string writeOplHeader(const Bank& bank, const std::string& title, int first, Report& report) {
    constexpr std::size_t kNotes = 128;
    if (bank.instruments.empty()) throw FormatError("there is no instrument for the C header");
    // Without '*' a name can neither end a comment nor begin another one.
    const auto inComment = [](const std::string& text) { return withoutCharacters(text, "*"); };

    std::string text = "/* Patches from " + inComment(title) + " */\n\n/* number, fixed note */\nBYTE BCODE gbPercMap[128][2] =\n{\n";
    for (std::size_t i = 0; i < kNotes; ++i) {
        const int note = i < bank.instruments.size() ? bank.instruments[i].fixedNote : 0;
        text += (i % 8 == 0 ? "    " : " ") + ("{" + number(first + static_cast<int>(i))) + "," + number(note) + "}";
        text += i + 1 == kNotes ? "\n" : i % 8 == 7 ? ",\n" : ",";
    }
    text += "};\n\npatchStruct glpPatch[] =\n{\n";
    for (std::size_t i = 0; i < bank.instruments.size(); ++i) {
        const Instrument& instrument = bank.instruments[i];
        reportMelodicUse(instrument, report);
        if (i >= kNotes) reportFixedNote(instrument, report);
        const std::string patch = patchOf(instrument);
        text += "    /* " + std::to_string(first + static_cast<int>(i));
        if (!instrument.name.empty()) text += " " + inComment(instrument.name);
        text += " */\n    {";
        for (std::size_t k = 0; k < patch.size(); ++k) {
            char value[16];
            std::snprintf(value, sizeof value, "%s0x%02x", k == 0 ? " " : k == 14 ? ",\n      " : ", ", byteAt(patch, k));
            text += value;
        }
        text += i + 1 == bank.instruments.size() ? " }\n" : " },\n";
    }
    return text + "};\n";
}

std::string writeSbi(const Instrument& instrument, Report& report) {
    constexpr std::size_t kNameSize = 32;
    reportCutValues(instrument, report);
    std::string data = "SBI\x1A";
    addName(data, instrument.rawName.substr(0, kNameSize - 1), kNameSize);
    const Registers m = toRegisters(instrument.modulator);
    const Registers c = toRegisters(instrument.carrier);
    addBytes(data, {m.r20, c.r20, m.r40, c.r40, m.r60, c.r60, m.r80, c.r80, m.rE0, c.rE0, connectionRegister(instrument)});
    if (instrument.percussive) {
        if (instrument.voice < 6 || instrument.voice > 10)
            report.loss("are percussive with a voice other than 6 to 10; the number is kept", nameOf(instrument));
        addBytes(data, {instrument.voice, static_cast<std::uint8_t>(instrument.transposition), instrument.fixedNote});
    } else {
        // Programs take an instrument with a value in these places for a percussive one.
        reportTransposition(instrument, report);
        data.append(3, '\0');
    }
    data.append(2, '\0');
    return data;
}

} // namespace fm
