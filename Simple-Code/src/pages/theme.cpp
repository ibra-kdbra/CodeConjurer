#include "pages/theme.hpp"

#include <algorithm>
#include <cmath>

namespace algo {

const std::vector<Theme>& allThemes() {
    // Marks in the order current, visited, found, first, second, refused.
    static const std::vector<Theme> themes{
        {"blue", "Blue",
         0xDCE8F5, 0x0F2742, 0xFFFFFF, 0x0F2742, 0x56687D, 0xBFD5EC, 0x0F2742, 0x1F5FA8, 0xFFFFFF, 0x5C6D80, 0xA01818,
         0xF3F8FD, 0x1D3F66, 0xCFE2F7, 0x0F2742, 0x1F5FA8, 0x56708C,
         {0xFFC94D, 0xE3D9F7, 0x9BE3A5, 0xFFD9A8, 0xA9E5EE, 0xFFB3AD}, 0x101820, 0x102F52},
        {"green", "Green",
         0xDDEFE0, 0x12331B, 0xFFFFFF, 0x12331B, 0x55695A, 0xBFDFC5, 0x12331B, 0x24733A, 0xFFFFFF, 0x586C5D, 0xA01818,
         0xF4FBF5, 0x1D4A2A, 0xCDEBD3, 0x12331B, 0x24733A, 0x55765E,
         {0xFFC94D, 0xE3D9F7, 0x8FD0FF, 0xFFD9A8, 0xA9E5EE, 0xFFB3AD}, 0x101820, 0x12331B},
        {"light", "Light",
         0xF2F2F2, 0x1C1C1C, 0xFFFFFF, 0x1C1C1C, 0x646464, 0xE0E0E0, 0x1C1C1C, 0x3B5BA5, 0xFFFFFF, 0x686868, 0xA81414,
         0xFFFFFF, 0x404040, 0xF0F0F0, 0x1C1C1C, 0x555555, 0x767676,
         {0xFFD35C, 0xE6DEF8, 0xA2E8AC, 0xFFDDB0, 0xB0E8F0, 0xFFBAB5}, 0x101820, 0x1C1C1C},
        {"dark", "Dark",
         0x25282D, 0xECECEC, 0x181A1E, 0xECECEC, 0xA0A6B0, 0x3A3F47, 0xF2F2F2, 0x7DB2F5, 0x0C1420, 0x9AA0AA, 0xFF9C94,
         0x181A1E, 0xC4CAD4, 0x333A45, 0xF2F2F2, 0x8FA3BD, 0x8A929E,
         {0xFFC94D, 0xC9B8F0, 0x86DB92, 0xFFC488, 0x8ADAE6, 0xFF9C94}, 0x101418, 0xF2F2F2},
    };
    return themes;
}

const Theme* findTheme(const std::string& name) {
    for (const Theme& theme : allThemes())
        if (theme.name == name) return &theme;
    return nullptr;
}

double contrast(Colour a, Colour b) {
    const auto luminance = [](Colour colour) {
        const auto part = [&](int shift) {
            const double value = ((colour >> shift) & 0xFF) / 255.0;
            return value <= 0.03928 ? value / 12.92 : std::pow((value + 0.055) / 1.055, 2.4);
        };
        return 0.2126 * part(16) + 0.7152 * part(8) + 0.0722 * part(0);
    };
    const double first = luminance(a);
    const double second = luminance(b);
    return (std::max(first, second) + 0.05) / (std::min(first, second) + 0.05);
}

} // namespace algo
