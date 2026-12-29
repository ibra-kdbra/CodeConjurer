#include "formats/music.hpp"

#include <cstdio>

#include "formats/losses.hpp"
#include "model/text.hpp"

namespace fm {
namespace {

// These would end a definition or a comment.
std::string inComment(const std::string& text) { return withoutCharacters(text, "{};"); }

std::string hexLine(std::initializer_list<unsigned> values) {
    std::string line = " ";
    for (const unsigned value : values) {
        char text[8];
        std::snprintf(text, sizeof text, " $%02X", value & 0xFF);
        line += text;
    }
    return line + "\n";
}

std::string decimalLine(const std::vector<int>& values) {
    std::string line = " ";
    for (const int value : values) {
        char text[16];
        std::snprintf(text, sizeof text, " %02d", value);
        line += text;
    }
    return line + "\n";
}

std::string vgmckDefinition(const Instrument& instrument, bool opl3, int number, Report& report) {
    std::string text = "@x" + std::to_string(number) + " = {" + (instrument.name.empty() ? "" : " ; " + inComment(instrument.name)) + "\n";
    Registers m = toRegisters(instrument.modulator);
    Registers c = toRegisters(instrument.carrier);
    if (opl3) {
        text += hexLine({m.r20, m.r40, m.r60, m.r80, m.rE0});
        text += hexLine({c.r20, c.r40, c.r60, c.r80, c.rE0});
        text += hexLine({(instrument.additive ? 0x10u : 0u) | instrument.feedback});
    } else {
        if (m.rE0 > 3 || c.rE0 > 3)
            report.loss("use waveforms 4 to 7, which OPL2 does not have; the two lower bits are used", nameOf(instrument));
        m.rE0 &= 3;
        c.rE0 &= 3;
        text += hexLine({m.r20, c.r20, m.r40, c.r40, m.r60});
        text += hexLine({c.r60, m.r80, c.r80, m.rE0, c.rE0});
        text += hexLine({connectionRegister(instrument)});
    }
    return text + "}\n";
}

// The rules of the other chips. Their rates have twice as many steps, and a level that is not
// held needs a sustain rate, because they have no switch for it.
struct Converted {
    int attack, decay, sustainRate, release, sustainLevel, totalLevel, keyScale, multiplier, amplitude;
};

Converted convert(const Operator& source) {
    Converted result{};
    result.attack = source.attack == 15 ? 31 : source.attack * 2; // 31: no attack phase at all
    result.decay = source.decay * 2;
    result.sustainRate = source.sustained ? 0 : source.release * 2;
    result.release = source.release;
    result.sustainLevel = source.sustainLevel;
    result.totalLevel = source.totalLevel; // 0.75 dB a step on all of these chips
    result.keyScale = source.keyScaleRate ? 2 : 0;
    // An OPL chip plays 11 as 10, 13 as 12 and 14 as 15.
    switch (source.multiplier) {
    case 11: result.multiplier = 10; break;
    case 13: result.multiplier = 12; break;
    case 14: result.multiplier = 15; break;
    default: result.multiplier = source.multiplier;
    }
    result.amplitude = source.tremolo ? 1 : 0;
    return result;
}

std::string sionOperator(const Operator& source, MusicTarget target) {
    const Converted c = convert(source);
    const int ksr = source.keyScaleRate ? 1 : 0;
    const int held = source.sustained ? 1 : 0;
    switch (target) {
    case MusicTarget::SionOpl:
        return decimalLine({source.waveform, source.attack, source.decay, source.release, held, source.sustainLevel, source.totalLevel, ksr,
                            source.keyScaleLevel, source.multiplier, c.amplitude});
    case MusicTarget::SionMa3:
        return decimalLine({source.waveform, source.attack, source.decay, held ? 0 : source.release, source.release, source.sustainLevel,
                            source.totalLevel, ksr, source.keyScaleLevel, source.multiplier, 0, c.amplitude});
    case MusicTarget::SionOpn:
        return decimalLine({c.attack, c.decay, c.sustainRate, c.release, c.sustainLevel, c.totalLevel, c.keyScale, c.multiplier, 0, c.amplitude});
    case MusicTarget::SionOpm:
        return decimalLine({c.attack, c.decay, c.sustainRate, c.release, c.sustainLevel, c.totalLevel, c.keyScale, c.multiplier, 0, 0, c.amplitude});
    default:
        return decimalLine({source.waveform, c.attack, c.decay, c.sustainRate, c.release, c.sustainLevel, c.totalLevel, c.keyScale, c.multiplier,
                            0, 0, c.amplitude});
    }
}

std::string sionDefinition(const Instrument& instrument, MusicTarget target, int number, Report& report) {
    const char* command = "#OPL@";
    const char* chip = "OPL";
    switch (target) {
    case MusicTarget::SionOpn: command = "#OPN@", chip = "OPN"; break;
    case MusicTarget::SionOpm: command = "#OPM@", chip = "OPM"; break;
    case MusicTarget::SionOpx: command = "#OPX@", chip = "OPX"; break;
    case MusicTarget::SionMa3: command = "#MA@", chip = "MA3"; break;
    default: break;
    }
    const bool onlySine = target == MusicTarget::SionOpn || target == MusicTarget::SionOpm;
    const bool hasLevelScaling = target == MusicTarget::SionOpl || target == MusicTarget::SionMa3;
    for (const Operator* one : {&instrument.modulator, &instrument.carrier}) {
        if (onlySine && one->waveform != 0)
            report.loss("use waveforms that " + std::string(chip) + " does not have; sine is used", nameOf(instrument));
        if (!hasLevelScaling && one->keyScaleLevel != 0)
            report.loss("get quieter with higher notes (KSL), which " + std::string(chip) + " cannot do; it is lost", nameOf(instrument));
        if (one->vibrato) report.loss("use vibrato, which " + std::string(command) + " has no place for; it is lost", nameOf(instrument));
    }

    const int additive = target == MusicTarget::SionOpx ? 2 : 1;
    std::string text = command + std::to_string(number) + "{" + std::to_string(instrument.additive ? additive : 0) + " " +
                       std::to_string(instrument.feedback) + (instrument.name.empty() ? "" : " // " + inComment(instrument.name)) + "\n";
    return text + sionOperator(instrument.modulator, target) + sionOperator(instrument.carrier, target) + "};\n";
}

} // namespace

const std::vector<MusicTargetName>& musicTargets() {
    static const std::vector<MusicTargetName> targets = {
        {MusicTarget::VgmckOpl2, 1, "vgmck-opl2", "VGMCK, chip YM3812 (OPL2)"},
        {MusicTarget::VgmckOpl3, 2, "vgmck-opl3", "VGMCK, chip YMF262 (OPL3)"},
        {MusicTarget::SionOpl, 3, "sion-opl", "SiON, #OPL@"},
        {MusicTarget::SionOpn, 4, "sion-opn", "SiON, #OPN@"},
        {MusicTarget::SionOpm, 5, "sion-opm", "SiON, #OPM@"},
        {MusicTarget::SionOpx, 6, "sion-opx", "SiON, #OPX@"},
        {MusicTarget::SionMa3, 7, "sion-ma3", "SiON, #MA@ (MA-3)"},
    };
    return targets;
}

std::string writeMusic(const Bank& bank, MusicTarget target, const std::string& title, int first, Report& report) {
    if (static_cast<std::size_t>(first) + bank.instruments.size() > static_cast<std::size_t>(kMostMusicInstruments))
        throw FormatError(std::to_string(bank.instruments.size()) + " instruments from number " + std::to_string(first) +
                          " on are too many: the numbers end with 255");
    const bool vgmck = target == MusicTarget::VgmckOpl2 || target == MusicTarget::VgmckOpl3;
    std::string text = vgmck ? "#TITLE-E Patches from " + inComment(title) + "\n" : "#TITLE{Patches from " + inComment(title) + "};\n";
    if (target == MusicTarget::VgmckOpl2) text += "#EX-OPL2 ABCDEFGHI\n";
    if (target == MusicTarget::VgmckOpl3) text += "#EX-OPL3 ABCDEFGHIJKLMNOPQR\n";
    int number = first;
    for (const Instrument& instrument : bank.instruments) {
        reportMelodicUse(instrument, report);
        reportFixedNote(instrument, report);
        text += "\n" + (vgmck ? vgmckDefinition(instrument, target == MusicTarget::VgmckOpl3, number, report)
                              : sionDefinition(instrument, target, number, report));
        ++number;
    }
    return text;
}

} // namespace fm
