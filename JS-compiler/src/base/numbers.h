#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace jsteps {

// Shortest decimal text that reads back as the same number, in the notation of
// ECMAScript. Both zeros give "0".
std::string numberToText(double value);
// The same for a radix from 2 to 36, but never with an exponent.
std::string numberToRadix(double value, unsigned radix);
// Fixed number of decimals (0 to 100), rounded from the exact binary value with
// ties away from zero; switches to numberToText from 1e21 on.
std::string numberToFixed(double value, unsigned decimals);

// Reads digits, fraction and exponent of a decimal number that is known to be
// well formed. Correctly rounded; too large values give infinity.
double readDecimal(std::string_view text);
// Reads whole numbers in any radix from 2 to 36. The text may hold only digits
// of that radix. Exact rounding for radix 2, 4, 8, 10, 16 and 32.
double readWhole(std::string_view digits, unsigned radix);

// The conversion of a string by Number(): NaN if the text is not a number.
double textToNumber(std::u16string_view text);
// The longest number at the start, as parseFloat finds it.
double leadingNumber(std::u16string_view text);
// parseInt; radix 0 means "decide by the prefix".
double leadingInteger(std::u16string_view text, std::int32_t radix);

// The conversions ToInt32 and ToUint32 of ECMAScript for every double.
std::int32_t toInt32(double value);
inline std::uint32_t toUint32(double value) { return static_cast<std::uint32_t>(toInt32(value)); }

// The operators % and ** of ECMAScript.
double remainderOf(double left, double right);
double powerOf(double base, double exponent);

// If the text is the decimal form of an array index (0 to 2^32 - 2, without
// leading zeros) stores it and returns true.
bool readArrayIndex(std::u16string_view text, std::uint32_t& index);

}  // namespace jsteps
