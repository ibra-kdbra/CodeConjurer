#include "model/instrument.hpp"

namespace fm {

Registers toRegisters(const Operator& source) {
    const auto flag = [](bool set, unsigned bit) { return set ? bit : 0u; };
    Registers result;
    result.r20 = static_cast<std::uint8_t>(flag(source.tremolo, 0x80) | flag(source.vibrato, 0x40) | flag(source.sustained, 0x20) |
                                           flag(source.keyScaleRate, 0x10) | (source.multiplier & 0x0Fu));
    result.r40 = static_cast<std::uint8_t>((source.keyScaleLevel & 3u) << 6 | (source.totalLevel & 0x3Fu));
    result.r60 = static_cast<std::uint8_t>((source.attack & 0x0Fu) << 4 | (source.decay & 0x0Fu));
    result.r80 = static_cast<std::uint8_t>((source.sustainLevel & 0x0Fu) << 4 | (source.release & 0x0Fu));
    result.rE0 = static_cast<std::uint8_t>(source.waveform & 7u);
    return result;
}

Operator fromRegisters(const Registers& source) {
    Operator result;
    result.tremolo = (source.r20 & 0x80) != 0;
    result.vibrato = (source.r20 & 0x40) != 0;
    result.sustained = (source.r20 & 0x20) != 0;
    result.keyScaleRate = (source.r20 & 0x10) != 0;
    result.multiplier = source.r20 & 0x0F;
    result.keyScaleLevel = static_cast<std::uint8_t>(source.r40 >> 6);
    result.totalLevel = source.r40 & 0x3F;
    result.attack = static_cast<std::uint8_t>(source.r60 >> 4);
    result.decay = source.r60 & 0x0F;
    result.sustainLevel = static_cast<std::uint8_t>(source.r80 >> 4);
    result.release = source.r80 & 0x0F;
    result.waveform = source.rE0 & 7;
    return result;
}

std::uint8_t connectionRegister(const Instrument& instrument) {
    return static_cast<std::uint8_t>((instrument.feedback & 7u) << 1 | (instrument.additive ? 1u : 0u));
}

bool usesOneOperator(const Instrument& instrument) {
    return instrument.percussive && instrument.voice >= 7 && instrument.voice <= 10;
}

std::string kindOf(const Instrument& instrument) {
    if (!instrument.percussive) return "melodic";
    switch (instrument.voice) {
    case 6: return "bass drum";
    case 7: return "snare";
    case 8: return "tom";
    case 9: return "cymbal";
    case 10: return "hi-hat";
    default: return "percussion " + std::to_string(instrument.voice);
    }
}

} // namespace fm
