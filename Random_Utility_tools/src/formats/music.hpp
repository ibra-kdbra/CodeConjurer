// Definitions of instruments in the music languages of VGMCK and SiON.
#pragma once

#include <string>
#include <vector>

#include "model/instrument.hpp"
#include "model/report.hpp"

namespace fm {

enum class MusicTarget { VgmckOpl2, VgmckOpl3, SionOpl, SionOpn, SionOpm, SionOpx, SionMa3 };

struct MusicTargetName {
    MusicTarget target;
    int mode;         // 1 to 7
    std::string word; // "vgmck-opl2"
    std::string description;
};
const std::vector<MusicTargetName>& musicTargets();

// Both programs number instruments from 0 to 255.
constexpr int kMostMusicInstruments = 256;

// `title` is the name of the source; the instruments get the numbers from `first` on.
// Throws FormatError if a number is above 255.
std::string writeMusic(const Bank& bank, MusicTarget target, const std::string& title, int first, Report& report);

} // namespace fm
