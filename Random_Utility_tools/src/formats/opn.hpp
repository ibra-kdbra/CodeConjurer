// Instruments for the chip YM2203 (OPN) with four operators: read from the data of a sound
// driver of the PC-98, written for the synthesiser FMMIDI and the plug-in VOPM.
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "model/report.hpp"

namespace fm {

struct OpnOperator {
    bool on = true;
    int attack = 0;       // 0-31
    int decay = 0;        // 0-31
    int sustainRate = 0;  // 0-31
    int release = 0;      // 0-15
    int sustainLevel = 0; // 0-15
    int totalLevel = 0;   // 0-127
    int rateScaling = 0;  // 0-3
    int multiplier = 0;   // 0-15
    int detune = 0;       // 0-7
    int amplitudeSensitivity = 0; // 0-3
};

struct OpnInstrument {
    int number = 0;
    int algorithm = 0; // 0-7
    int feedback = 0;  // 0-7
    int lfoWaveform = 0; // this and the others of the LFO: 0-255
    int lfoDelay = 0;
    int lfoSpeed = 0;
    int pitchDepth = 0;
    int amplitudeDepth = 0;
    int pitchSensitivity = 0;
    std::array<OpnOperator, 4> operators; // operator 1, 2, 3, 4
};

constexpr std::size_t kPc98Record = 64;
constexpr std::size_t kPc98Instruments = 128; // in the driver

// Reads `count` instruments from `offset` on; 0 means as many as there are, but at most 128.
// Throws FormatError.
std::vector<OpnInstrument> readPc98(const std::string& data, std::uint64_t offset, std::uint64_t count, Report& report);
std::string writePc98(const std::vector<OpnInstrument>& instruments);

// "programs.txt"
std::string writeFmmidi(const std::vector<OpnInstrument>& instruments, Report& report);
// ".OPM". Throws FormatError if there are more than 128.
std::string writeVopm(const std::vector<OpnInstrument>& instruments, const std::string& title, bool crlf, Report& report);
// A table for people.
std::string listOpn(const std::vector<OpnInstrument>& instruments);

} // namespace fm
