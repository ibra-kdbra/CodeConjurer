// An instrument for the chips YM3812 (OPL2) and YMF262 (OPL3) in two-operator mode.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace fm {

struct Operator {
    std::uint8_t waveform = 0;     // 0-7, on OPL2 0-3; 0 is a sine
    std::uint8_t attack = 0;       // 0-15, 15 is the fastest
    std::uint8_t decay = 0;        // 0-15
    std::uint8_t sustainLevel = 0; // 0-15, 0 is the loudest
    std::uint8_t release = 0;      // 0-15
    bool sustained = false;        // the level is held until the key is released
    std::uint8_t totalLevel = 0;   // 0-63, attenuation in steps of 0.75 dB
    std::uint8_t keyScaleLevel = 0; // 0-3 as in the register: 0 none, 1 3 dB, 2 1.5 dB, 3 6 dB per octave
    bool keyScaleRate = false;     // shorter envelopes for higher notes
    std::uint8_t multiplier = 0;   // 0-15 as in the register
    bool tremolo = false;
    bool vibrato = false;
};

struct Instrument {
    int number = 0;       // position in the bank, from 0
    std::string rawName;  // the bytes of the file
    std::string name;     // the same as UTF-8
    bool used = true;     // false: the bank marks this record as free
    bool percussive = false;
    std::uint8_t voice = 0;     // 6 bass drum, 7 snare, 8 tom, 9 cymbal, 10 hi-hat; 0 for melodic ones
    std::int8_t transposition = 0; // semitones
    std::uint8_t fixedNote = 0;    // of a percussive instrument
    Operator modulator;
    Operator carrier;
    std::uint8_t feedback = 0; // 0-7
    bool additive = false;     // false: the modulator changes the carrier (FM)
    bool wasCut = false;       // the file had values above their range, of which only the lower bits are here
};

struct Bank {
    std::vector<Instrument> instruments; // in the order of their numbers
};

// The registers of one operator, by the address of the first one.
struct Registers {
    std::uint8_t r20 = 0; // tremolo, vibrato, envelope type, rate scaling, multiplier
    std::uint8_t r40 = 0; // level scaling, total level
    std::uint8_t r60 = 0; // attack, decay
    std::uint8_t r80 = 0; // sustain level, release
    std::uint8_t rE0 = 0; // waveform
};

Registers toRegisters(const Operator& source);
// Bits of rE0 that mean nothing are ignored.
Operator fromRegisters(const Registers& source);
// Register 0xC0 without the output bits of OPL3.
std::uint8_t connectionRegister(const Instrument& instrument);

// Snare, tom, cymbal and hi-hat use only one of the two operators.
bool usesOneOperator(const Instrument& instrument);
// "melodic", "bass drum", "snare", ...
std::string kindOf(const Instrument& instrument);

} // namespace fm
