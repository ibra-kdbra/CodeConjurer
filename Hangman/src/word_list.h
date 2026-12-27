// The list of words: reading, checking and choosing.
#pragma once

#include <cstddef>
#include <functional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace hangman {

namespace limits {
constexpr std::size_t kWordCharacters = 40;
constexpr std::size_t kHintCharacters = 300;
constexpr std::size_t kSubjectCharacters = 40;
constexpr std::size_t kLineBytes = 64 * 1024;
constexpr std::size_t kFileBytes = 16 * 1024 * 1024;
constexpr std::size_t kEntries = 100000;
constexpr std::size_t kReportedFaults = 20;
} // namespace limits

struct Entry {
    std::string word;                  // as the list writes it
    std::vector<std::string> hints;    // several if equal words were merged, none if the list has none
    std::vector<std::string> subjects; // usually one or none
    int letters = 0;
};

struct Fault {
    std::size_t line = 0;
    std::string reason;
};

struct WordList {
    std::string name; // how messages and the window call the list
    std::vector<Entry> entries;
    std::size_t merged = 0; // lines that repeated an earlier word
    std::vector<Fault> faults; // only the first limits::kReportedFaults
    std::size_t faultCount = 0;

    // Every subject with the number of its words, in the order of the list.
    std::vector<std::pair<std::string, std::size_t>> subjects() const;

    // One message per fault, and a last one with the number of those that were not kept.
    std::vector<std::string> faultMessages() const;
};

// The list could not be read at all.
class UnreadableList : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// Fills the buffer and returns the number of bytes, 0 at the end. Throws UnreadableList.
using ByteSource = std::function<std::size_t(char* buffer, std::size_t size)>;

WordList readWordList(const ByteSource& source, std::string name);
WordList parseWordList(std::string_view text, std::string name);

// Reads a file, or standard input if the path is "-". Throws UnreadableList.
WordList loadWordList(const std::string& path);

// The list that is part of the program.
WordList builtInWordList();
std::string_view builtInWordListText();

struct Selection {
    std::string subject; // empty: all
    int shortest = 1;    // in letters
    int longest = static_cast<int>(limits::kWordCharacters);
};

// Subjects are compared without regard to case.
bool hasSubject(const WordList& list, const std::string& subject);
std::vector<Entry> selectEntries(const WordList& list, const Selection& selection);

} // namespace hangman
