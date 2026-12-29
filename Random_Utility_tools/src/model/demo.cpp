#include "model/demo.hpp"

#include <utility>

#include "formats/opn.hpp"

namespace fm {
namespace {

Operator envelope(int attack, int decay, int sustainLevel, int release, bool sustained, int totalLevel, int multiplier) {
    Operator result;
    result.attack = static_cast<std::uint8_t>(attack);
    result.decay = static_cast<std::uint8_t>(decay);
    result.sustainLevel = static_cast<std::uint8_t>(sustainLevel);
    result.release = static_cast<std::uint8_t>(release);
    result.sustained = sustained;
    result.totalLevel = static_cast<std::uint8_t>(totalLevel);
    result.multiplier = static_cast<std::uint8_t>(multiplier);
    return result;
}

Instrument sound(const std::string& name, Operator modulator, Operator carrier, int feedback, bool additive) {
    Instrument result;
    result.name = result.rawName = name;
    result.modulator = modulator;
    result.carrier = carrier;
    result.feedback = static_cast<std::uint8_t>(feedback);
    result.additive = additive;
    return result;
}

Instrument drum(Instrument base, int voice, int note) {
    base.percussive = true;
    base.voice = static_cast<std::uint8_t>(voice);
    base.fixedNote = static_cast<std::uint8_t>(note);
    return base;
}

OpnOperator opn(int attack, int decay, int sustainRate, int release, int sustainLevel, int totalLevel, int multiplier, int detune) {
    OpnOperator result;
    result.attack = attack;
    result.decay = decay;
    result.sustainRate = sustainRate;
    result.release = release;
    result.sustainLevel = sustainLevel;
    result.totalLevel = totalLevel;
    result.multiplier = multiplier;
    result.detune = detune;
    return result;
}

} // namespace

Bank demoBank() {
    Bank bank;

    Instrument demo = sound("DEMO", envelope(15, 2, 3, 7, true, 16, 1), envelope(15, 2, 3, 7, false, 0, 1), 5, false);
    demo.modulator.waveform = 2;
    demo.modulator.tremolo = true;

    Instrument flute = sound("FLUTE", envelope(6, 4, 2, 6, true, 30, 2), envelope(8, 4, 1, 7, true, 4, 1), 2, false);
    flute.modulator.vibrato = flute.carrier.vibrato = true;

    Instrument bell = sound("BELL", envelope(15, 3, 2, 3, false, 20, 7), envelope(15, 3, 15, 4, false, 2, 2), 0, false);
    bell.modulator.keyScaleLevel = 2;

    Instrument organ = sound("ORGAN", envelope(14, 0, 0, 10, true, 12, 1), envelope(14, 0, 0, 10, true, 8, 4), 3, true);
    organ.carrier.tremolo = true;

    Instrument bass = sound("BASS", envelope(15, 5, 6, 8, false, 14, 0), envelope(14, 4, 8, 8, true, 0, 1), 6, false);
    bass.modulator.waveform = 1;
    bass.modulator.keyScaleRate = bass.carrier.keyScaleRate = true;

    Instrument pluck = sound("PLUCK", envelope(15, 6, 10, 5, false, 18, 11), envelope(15, 5, 12, 6, false, 0, 1), 4, false);
    pluck.carrier.keyScaleLevel = 1;
    pluck.carrier.keyScaleRate = true;
    pluck.carrier.waveform = 4;

    Instrument empty;
    empty.used = false;

    const Instrument kick = drum(sound("KICK", envelope(15, 8, 9, 8, false, 6, 0), envelope(15, 6, 15, 8, false, 0, 1), 5, false), 6, 36);
    const Instrument snare = drum(sound("SNARE", envelope(15, 7, 15, 8, false, 0, 1), envelope(15, 7, 15, 8, false, 0, 1), 0, true), 7, 60);
    const Instrument hihat = drum(sound("HIHAT", envelope(15, 9, 15, 10, false, 4, 1), envelope(15, 9, 15, 10, false, 4, 1), 0, true), 10, 72);

    bank.instruments = {demo, flute, bell, organ, empty, bass, pluck, kick, snare, hihat};
    for (std::size_t i = 0; i < bank.instruments.size(); ++i) bank.instruments[i].number = static_cast<int>(i);
    return bank;
}

std::string demoPc98() {
    OpnInstrument piano;
    piano.algorithm = 4;
    piano.feedback = 5;
    piano.operators = {{opn(31, 11, 3, 6, 2, 28, 1, 3), opn(31, 8, 5, 7, 3, 0, 1, 0), opn(31, 12, 4, 6, 4, 36, 7, 7), opn(31, 9, 5, 7, 3, 4, 1, 0)}};

    OpnInstrument strings;
    strings.algorithm = 2;
    strings.feedback = 6;
    strings.lfoWaveform = 2;
    strings.lfoSpeed = 100;
    strings.lfoDelay = 20;
    strings.pitchDepth = 12;
    strings.pitchSensitivity = 3;
    strings.operators = {{opn(17, 4, 0, 5, 1, 30, 1, 1), opn(16, 5, 0, 5, 2, 38, 2, 5), opn(18, 4, 0, 5, 1, 34, 1, 0), opn(15, 3, 0, 6, 1, 2, 1, 0)}};

    // Only two of the four operators are heard.
    OpnInstrument bass;
    bass.algorithm = 4;
    bass.feedback = 3;
    bass.operators = {{opn(31, 14, 2, 8, 5, 22, 0, 0), opn(31, 10, 3, 9, 4, 0, 1, 0), opn(0, 0, 0, 0, 0, 0, 0, 0), opn(0, 0, 0, 0, 0, 0, 0, 0)}};
    bass.operators[2].on = bass.operators[3].on = false;
    bass.operators[1].rateScaling = 1;
    bass.operators[1].amplitudeSensitivity = 1;

    return writePc98({piano, strings, bass});
}

std::string demoTable() {
    return "Type,Bank,Number,Name,MSB,LSB,PC,Category\n"
           "Keys,Room,1,Felt Piano,87,0,1,Piano\n"
           "Keys,Room,2,\"Clavi, muted\",87,1,8,Clavi\n"
           "Keys,Room,3,Glass Organ,87,0,17,Organ\n"
           "Beats,Room,1,Small Kit,86,0,1,Kit\n";
}

} // namespace fm
