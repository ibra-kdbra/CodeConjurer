// Report: collects what a conversion could not carry over.
//
// Each kind of loss is reported once, with the number of instruments and the first of them, so
// that a bank with a thousand instruments does not give a thousand lines.
#pragma once

#include <cstddef>
#include <stdexcept>
#include <string>
#include <vector>

namespace fm {

// An input that cannot be used. The message names the place, not the file.
struct FormatError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

class Report {
public:
    // "3 instruments <text>". `who` names the instrument; at most `shown` of them appear.
    void loss(const std::string& text, const std::string& who, std::size_t shown = 3);
    // One sentence of its own.
    void warn(const std::string& text);
    // Something to know that is no loss.
    void hint(const std::string& text) { hints_.push_back(text); }

    // In the order in which the kinds appeared.
    std::vector<std::string> warnings() const;
    const std::vector<std::string>& hints() const { return hints_; }

private:
    struct Entry {
        std::string text;
        std::size_t count = 0; // 0: a sentence
        std::vector<std::string> examples;
        std::string last;
    };
    std::vector<Entry> entries_;
    std::vector<std::string> hints_;
};

struct Instrument;
// 7 "FLUTE"
std::string nameOf(const Instrument& instrument);

} // namespace fm
