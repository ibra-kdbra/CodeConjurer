// One instrument in the driver has 64 bytes. In each group of four bytes the operators stand in
// the order of the registers of the chip: 1, 3, 2, 4. Some values are stored as their difference
// from the largest one.
//
//   0      algorithm (bits 0-2), feedback (bits 3-5)     26-29  total level, 127 - x
//   1- 4   attack rate, 31 - x                           30     LFO, depth for the amplitude
//   5      operators that are on (bits 0-3)              31-34  rate scaling
//   6- 9   decay rate, 31 - x                            35     sensitivity for the pitch
//  10      LFO, waveform                                 36-39  multiplier
//  11-14   sustain rate, 31 - x                          40     -
//  15      LFO, delay                                    41-44  detune
//  16-19   release rate, 15 - x                          45     -
//  20      LFO, speed                                    46-49  sensitivity for the amplitude
//  21-24   sustain level, 15 - x                         50-63  -
//  25      LFO, depth for the pitch
#include "formats/opn.hpp"

#include <algorithm>
#include <cstdio>

#include "formats/bytes.hpp"
#include "model/text.hpp"

namespace fm {
namespace {

// The places of the operators 1, 2, 3, 4 in a group of four.
constexpr std::size_t kPlace[4] = {0, 2, 1, 3};

struct Group {
    std::size_t at;
    int largest;
    bool inverted;
    int OpnOperator::*value;
};

const Group kGroups[] = {
    {1, 31, true, &OpnOperator::attack},          {6, 31, true, &OpnOperator::decay},         {11, 31, true, &OpnOperator::sustainRate},
    {16, 15, true, &OpnOperator::release},        {21, 15, true, &OpnOperator::sustainLevel}, {26, 127, true, &OpnOperator::totalLevel},
    {31, 3, false, &OpnOperator::rateScaling},    {36, 15, false, &OpnOperator::multiplier},  {41, 7, false, &OpnOperator::detune},
    {46, 3, false, &OpnOperator::amplitudeSensitivity},
};

struct Single {
    std::size_t at;
    int OpnInstrument::*value;
};

const Single kSingles[] = {
    {10, &OpnInstrument::lfoWaveform}, {15, &OpnInstrument::lfoDelay},       {20, &OpnInstrument::lfoSpeed},
    {25, &OpnInstrument::pitchDepth},  {30, &OpnInstrument::amplitudeDepth}, {35, &OpnInstrument::pitchSensitivity},
};

bool isUnused(std::size_t place) { return place == 40 || place == 45 || place >= 50; }

std::string who(const OpnInstrument& instrument) { return std::to_string(instrument.number); }

OpnInstrument readRecord(const std::string& data, std::size_t at, int number, Report& report) {
    OpnInstrument result;
    result.number = number;
    bool wasCut = byteAt(data, at) > 0x3F || byteAt(data, at + 5) > 0x0F;
    result.algorithm = byteAt(data, at) & 7;
    result.feedback = byteAt(data, at) >> 3 & 7;
    for (const Single& single : kSingles) result.*single.value = byteAt(data, at + single.at);
    for (std::size_t i = 0; i < 4; ++i) {
        result.operators[i].on = (byteAt(data, at + 5) >> kPlace[i] & 1) != 0;
        for (const Group& group : kGroups) {
            const int stored = byteAt(data, at + group.at + kPlace[i]);
            wasCut = wasCut || stored > group.largest;
            const int value = stored & group.largest;
            result.operators[i].*group.value = group.inverted ? group.largest - value : value;
        }
    }
    if (wasCut) report.loss("have values above their range; only the bits that belong to them are used", who(result));
    return result;
}

void checkLooks(const std::string& data, std::size_t offset, std::size_t count, Report& report) {
    std::size_t strange = 0;
    for (std::size_t i = 0; i < count; ++i) {
        const std::size_t at = offset + i * kPc98Record;
        bool uniform = true;
        bool rest = false;
        for (std::size_t k = 0; k < kPc98Record; ++k) {
            uniform = uniform && data[at + k] == data[at];
            rest = rest || (isUnused(k) && data[at + k] != 0);
        }
        strange += uniform || rest ? 1 : 0;
    }
    if (strange * 2 > count)
        report.warn("this does not look like instrument data: " + std::to_string(strange) + " of " + std::to_string(count) +
                    " records have values in unused places or 64 equal bytes");
}

} // namespace

std::vector<OpnInstrument> readPc98(const std::string& data, std::uint64_t offset, std::uint64_t count, Report& report) {
    if (offset > data.size())
        throw FormatError(offsetText(offset) + " is behind the end of the file, which has " + std::to_string(data.size()) + " bytes");
    const std::size_t start = static_cast<std::size_t>(offset);
    const std::size_t available = (data.size() - start) / kPc98Record;
    const std::size_t rest = (data.size() - start) % kPc98Record;
    if (available == 0)
        throw FormatError("an instrument has " + std::to_string(kPc98Record) + " bytes, but there are only " + std::to_string(data.size() - start));
    if (count > available)
        throw FormatError(std::to_string(count) + " instruments are wanted, but there is data for " + std::to_string(available) + " only");
    const std::size_t used = count > 0 ? static_cast<std::size_t>(count) : std::min(available, kPc98Instruments);
    if (count == 0 && offset == 0) {
        if (available > used)
            report.warn("there is data for " + std::to_string(available) + " instruments; only the first 128 are read (--count reads more)");
        else if (rest > 0)
            report.warn(std::to_string(rest) + (rest == 1 ? " byte at the end is" : " bytes at the end are") + " no complete instrument and ignored");
    }
    checkLooks(data, start, used, report);
    std::vector<OpnInstrument> result;
    result.reserve(used);
    for (std::size_t i = 0; i < used; ++i) result.push_back(readRecord(data, start + i * kPc98Record, static_cast<int>(i), report));
    return result;
}

std::string writePc98(const std::vector<OpnInstrument>& instruments) {
    std::string data;
    for (const OpnInstrument& instrument : instruments) {
        std::string record(kPc98Record, '\0');
        const auto put = [&](std::size_t at, int value) { record[at] = static_cast<char>(static_cast<unsigned char>(value & 0xFF)); };
        put(0, instrument.feedback << 3 | instrument.algorithm);
        int on = 0;
        for (std::size_t i = 0; i < 4; ++i) {
            on |= instrument.operators[i].on ? 1 << kPlace[i] : 0;
            for (const Group& group : kGroups) {
                const int value = instrument.operators[i].*group.value;
                put(group.at + kPlace[i], group.inverted ? group.largest - value : value);
            }
        }
        put(5, on);
        for (const Single& single : kSingles) put(single.at, instrument.*single.value);
        data += record;
    }
    return data;
}

std::string writeFmmidi(const std::vector<OpnInstrument>& instruments, Report& report) {
    std::string text;
    for (const OpnInstrument& instrument : instruments) {
        if (instrument.lfoDelay != 0 || instrument.lfoSpeed != 0 || instrument.pitchDepth != 0 || instrument.amplitudeDepth != 0 ||
            instrument.pitchSensitivity != 0)
            report.loss("have settings of the LFO; FMMIDI takes only its waveform, the others are lost", who(instrument));
        text += "@" + std::to_string(instrument.number) + "\n" + std::to_string(instrument.algorithm) + " " + std::to_string(instrument.feedback) +
                " " + std::to_string(instrument.lfoWaveform) + "\n";
        for (const OpnOperator& one : instrument.operators) {
            const int level = one.on ? one.totalLevel : 127; // there is no switch
            char line[120];
            std::snprintf(line, sizeof line, "%d %d %d %d %d %d %d %d %d %d\n", one.attack, one.decay, one.sustainRate, one.release,
                          one.sustainLevel, level, one.rateScaling, one.multiplier, one.detune, one.amplitudeSensitivity);
            text += line;
        }
        text += "\n\n";
    }
    return text;
}

std::string writeVopm(const std::vector<OpnInstrument>& instruments, const std::string& title, bool crlf, Report& report) {
    if (instruments.size() > 128)
        throw FormatError(std::to_string(instruments.size()) + " instruments are too many for .OPM, which holds 128");
    std::string text = "// Patches from " + withoutCharacters(title, "") +
                       "\n"
                       "// LFO: speed, depth for the amplitude, depth for the pitch, waveform, noise frequency\n"
                       "// CH: panorama, feedback, algorithm, sensitivity for the amplitude, sensitivity for the pitch, operators, noise\n"
                       "// M1, C1, M2, C2: attack, decay, sustain rate, release, sustain level, total level, rate scaling, multiplier,\n"
                       "//   detune 1, detune 2, amplitude modulation\n";
    for (const OpnInstrument& instrument : instruments) {
        const auto limited = [&](int value, int largest) {
            if (value > largest) report.loss("have settings of the LFO above the range of .OPM; the largest value is used", who(instrument));
            return std::min(value, largest);
        };
        if (instrument.lfoDelay != 0) report.loss("have a delay of the LFO, which .OPM has no place for; it is lost", who(instrument));
        int mask = 0;
        int sensitivity = 0;
        bool different = false;
        for (std::size_t i = 0; i < 4; ++i) {
            const OpnOperator& one = instrument.operators[i];
            mask |= one.on ? 8 << i : 0;
            sensitivity = std::max(sensitivity, one.amplitudeSensitivity);
        }
        for (const OpnOperator& one : instrument.operators)
            different = different || (one.amplitudeSensitivity != 0 && one.amplitudeSensitivity != sensitivity);
        if (different)
            report.loss("have operators with different sensitivities for the amplitude; .OPM has one for all, the largest is used", who(instrument));

        char line[160];
        std::snprintf(line, sizeof line, "\n@:%d Instrument %d\n", instrument.number, instrument.number);
        text += line;
        std::snprintf(line, sizeof line, "LFO: %d %d %d %d 0\n", instrument.lfoSpeed, limited(instrument.amplitudeDepth, 127),
                      limited(instrument.pitchDepth, 127), limited(instrument.lfoWaveform, 3));
        text += line;
        std::snprintf(line, sizeof line, "CH: 64 %d %d %d %d %d 0\n", instrument.feedback, instrument.algorithm, sensitivity,
                      limited(instrument.pitchSensitivity, 7), mask);
        text += line;
        const char* const labels[4] = {"M1", "C1", "M2", "C2"};
        for (std::size_t i = 0; i < 4; ++i) {
            const OpnOperator& one = instrument.operators[i];
            std::snprintf(line, sizeof line, "%s: %d %d %d %d %d %d %d %d %d 0 %d\n", labels[i], one.attack, one.decay, one.sustainRate, one.release,
                          one.sustainLevel, one.totalLevel, one.rateScaling, one.multiplier, one.detune, one.amplitudeSensitivity != 0 ? 128 : 0);
            text += line;
        }
    }
    if (!crlf) return text;
    std::string result;
    for (const char c : text) result += c == '\n' ? "\r\n" : std::string(1, c);
    return result;
}

std::string listOpn(const std::vector<OpnInstrument>& instruments) {
    std::string text;
    for (const OpnInstrument& instrument : instruments) {
        char line[200];
        std::snprintf(line, sizeof line, "%sInstrument %d: algorithm %d, feedback %d\n", text.empty() ? "" : "\n", instrument.number,
                      instrument.algorithm, instrument.feedback);
        text += line;
        std::snprintf(line, sizeof line, "  LFO: waveform %d, delay %d, speed %d, pitch depth %d, amplitude depth %d, pitch sensitivity %d\n",
                      instrument.lfoWaveform, instrument.lfoDelay, instrument.lfoSpeed, instrument.pitchDepth, instrument.amplitudeDepth,
                      instrument.pitchSensitivity);
        text += line;
        text += "  Operator   On  Attack  Decay  Sus.rate  Release  Sus.level  Level  Scaling  Mult.  Detune  Amp.sens.\n";
        for (std::size_t i = 0; i < 4; ++i) {
            const OpnOperator& one = instrument.operators[i];
            std::snprintf(line, sizeof line, "  %8d  %3s  %6d  %5d  %8d  %7d  %9d  %5d  %7d  %5d  %6d  %9d\n", static_cast<int>(i) + 1,
                          one.on ? "yes" : "no", one.attack, one.decay, one.sustainRate, one.release, one.sustainLevel, one.totalLevel,
                          one.rateScaling, one.multiplier, one.detune, one.amplitudeSensitivity);
            text += line;
        }
    }
    return text;
}

} // namespace fm
