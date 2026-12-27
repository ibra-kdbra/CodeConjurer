// UTF-8, letters and accents: everything the game has to know about characters.
#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace hangman {

// Strict decoding: overlong forms, surrogates and values above U+10FFFF are refused.
std::optional<std::u32string> decodeUtf8(std::string_view bytes);
void appendUtf8(std::string& out, char32_t character);
std::string encodeUtf8(std::u32string_view text);

// Simple case folding of Unicode 15. Characters without a case are returned unchanged.
char32_t foldCase(char32_t character);
std::u32string foldCase(std::u32string_view text);

// The capital of a folded letter, for the keys on the screen.
char32_t capitalOf(char32_t folded);

// A letter in the sense of the game: it takes part in case folding, or it is one of the few Latin and Greek letters
// that have no capital. Scripts without upper and lower case are not covered.
bool isLetter(char32_t character);

bool isCombiningMark(char32_t character);

// Characters that steer the output instead of being text: control codes and changes of the writing direction.
bool isControl(char32_t character);

// Characters without any visible form that are harmless, such as the soft hyphen. They can be left out of a text.
bool isIgnorable(char32_t character);

struct AccentedLetter {
    char32_t base;
    char32_t mark; // a combining mark, U+0300 and above
};

// Takes one accent away: U+00EF gives i and U+0308. Empty for letters without an accent.
std::optional<AccentedLetter> splitAccent(char32_t letter);

// Joins a letter and the combining marks behind it where a single character exists for them.
std::u32string composeAccents(std::u32string_view text);

// The letter to type when accents do not matter, always folded. Cyrillic letters keep their marks, because й and ё
// have keys of their own on a Cyrillic keyboard.
char32_t plainLetter(char32_t letter);

// One place in a word: a character together with the marks that could not be joined with it.
struct Cell {
    std::u32string shown;
    char32_t letter = 0; // folded and with its accent; 0 if there is nothing to guess
};

std::vector<Cell> splitCells(std::u32string_view text);

// Text for messages: bytes that could control a terminal are replaced by '?'.
std::string printable(std::string_view bytes);

} // namespace hangman
