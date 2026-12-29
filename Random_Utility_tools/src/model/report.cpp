#include "model/report.hpp"

#include <algorithm>

#include "model/instrument.hpp"

namespace fm {

void Report::loss(const std::string& text, const std::string& who, std::size_t shown) {
    auto entry = std::find_if(entries_.begin(), entries_.end(), [&](const Entry& known) { return known.count > 0 && known.text == text; });
    if (entry == entries_.end()) entry = entries_.insert(entries_.end(), Entry{text, 0, {}, {}});
    // An instrument can lose the same thing in both operators.
    if (entry->count > 0 && entry->last == who) return;
    entry->last = who;
    ++entry->count;
    if (entry->examples.size() < shown) entry->examples.push_back(who);
}

void Report::warn(const std::string& text) { entries_.push_back({text, 0, {}, {}}); }

namespace {

// The texts begin with a verb in the plural: "use waveforms ...".
std::string singular(const std::string& text) {
    const std::size_t end = text.find(' ');
    const std::string verb = text.substr(0, end);
    const std::string rest = end == std::string::npos ? "" : text.substr(end);
    return (verb == "have" ? "has" : verb == "are" ? "is" : verb + "s") + rest;
}

} // namespace

std::vector<std::string> Report::warnings() const {
    std::vector<std::string> result;
    for (const Entry& entry : entries_) {
        if (entry.count == 0) {
            result.push_back(entry.text);
            continue;
        }
        std::string line = std::to_string(entry.count) + (entry.count == 1 ? " instrument " + singular(entry.text) : " instruments " + entry.text) + " (";
        for (std::size_t i = 0; i < entry.examples.size(); ++i) line += (i > 0 ? ", " : "") + entry.examples[i];
        if (entry.count > entry.examples.size()) line += ", ...";
        result.push_back(line + ")");
    }
    return result;
}

std::string nameOf(const Instrument& instrument) {
    return std::to_string(instrument.number) + (instrument.name.empty() ? "" : " \"" + instrument.name + "\"");
}

} // namespace fm
