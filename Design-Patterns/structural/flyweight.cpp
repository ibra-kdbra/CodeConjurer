#include "flyweight.hpp"

#include "common/errors.hpp"
#include "common/text.hpp"
#include "common/trace.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <ostream>
#include <stdexcept>
#include <tuple>

namespace patterns::flyweight {

namespace {

constexpr int steps_per_octave = 12;
constexpr int usual_octave = 4;
constexpr std::array<const char*, steps_per_octave> names = {"c",  "c#", "d",  "d#", "e",  "f",
                                                             "f#", "g",  "g#", "a",  "a#", "b"};

}  // namespace

double Tone::frequency() const { return 440 * std::exp2((key - 57) / static_cast<double>(steps_per_octave)); }

std::string Tone::name() const {
    std::string result = names.at(static_cast<std::size_t>(key % steps_per_octave));
    if (key / steps_per_octave != usual_octave) result += std::to_string(key / steps_per_octave);
    if (beats != 1) result += ':' + std::to_string(beats);
    return result;
}

bool operator==(const Tone& a, const Tone& b) { return a.key == b.key && a.beats == b.beats; }
bool operator<(const Tone& a, const Tone& b) { return std::tie(a.key, a.beats) < std::tie(b.key, b.beats); }

Note::Note(Tone tone) : tone_(tone) {
    if (tone.key < 0 || tone.key >= Tone::keys) throw std::invalid_argument("there is no such key");
    if (tone.beats < 1 || tone.beats > Tone::most_beats) throw std::invalid_argument("there is no note of this length");
    trace::say("the waveform of ", tone.name(), " is calculated");
    const auto size = static_cast<std::size_t>(tone.beats) * samples_per_beat;
    waveform_.reserve(size);
    const double step = 2 * std::acos(-1.0) * tone.frequency() / (2 * samples_per_beat);  // a beat is half a second
    for (std::size_t i = 0; i < size; ++i) {
        const double fading = 1 - static_cast<double>(i) / static_cast<double>(size);
        waveform_.push_back(
            static_cast<std::int16_t>(std::lround(30'000 * fading * std::sin(step * static_cast<double>(i)))));
    }
}

void Note::play(std::size_t first_beat, std::ostream& out) const {
    out << "  beat " << first_beat << ": " << tone_.name() << " sounds with " << waveform_.size() << " samples\n";
}

std::shared_ptr<const Note> NotePool::get(Tone tone) {
    const std::lock_guard<std::mutex> lock(mutex_);
    std::weak_ptr<const Note>& known = notes_[tone];
    std::shared_ptr<const Note> note = known.lock();
    if (note == nullptr) {
        // Not make_shared(): the memory of the note would then stay as long as this weak_ptr.
        note = std::shared_ptr<const Note>(new Note(tone));
        known = note;
    }
    return note;
}

std::size_t NotePool::size() const {
    const std::lock_guard<std::mutex> lock(mutex_);
    return static_cast<std::size_t>(
        std::count_if(notes_.begin(), notes_.end(), [](const auto& entry) { return !entry.second.expired(); }));
}

Melody::Number Melody::Index::add(Tone tone, std::size_t times, NotePool& pool) {
    const auto known = numbers.find(tone);
    if (known != numbers.end()) {
        entries[known->second].times += times;
        return known->second;
    }
    const auto unused =
        std::find_if(entries.begin(), entries.end(), [](const Entry& entry) { return entry.note == nullptr; });
    const auto number = static_cast<Number>(unused - entries.begin());
    Entry entry{pool.get(tone), times};
    if (unused == entries.end()) {
        entries.push_back(std::move(entry));
    } else {
        *unused = std::move(entry);
    }
    numbers.emplace(tone, number);
    return number;
}

void Melody::Index::drop_one(Number number) {
    Entry& entry = entries[number];
    if (--entry.times > 0) return;
    numbers.erase(entry.note->tone());
    entry.note.reset();  // if nobody else uses the note, this is its end
}

Melody::Melody(std::shared_ptr<NotePool> pool) : pool_(std::move(pool)) {
    if (pool_ == nullptr) throw std::invalid_argument("a melody needs a pool for its notes");
}

void Melody::append(const std::vector<Tone>& tones, std::size_t repeat) {
    if (tones.empty() || repeat == 0) return;
    if (repeat > (longest - size()) / tones.size()) {
        throw std::length_error("a melody cannot have more than " + std::to_string(longest) + " notes");
    }
    // Everything that can fail happens to a copy of the index and behind the end of the melody.
    Index changed = index_;
    std::vector<Number> phrase;
    phrase.reserve(tones.size());
    for (const Tone& tone : tones) phrase.push_back(changed.add(tone, repeat, *pool_));

    const std::size_t new_size = size() + tones.size() * repeat;
    // At least twice as much room as before. With exactly the room that is needed, many small additions would copy
    // the whole melody each time.
    if (new_size > numbers_.capacity()) numbers_.reserve(std::max(new_size, 2 * numbers_.capacity()));
    for (std::size_t i = 0; i < repeat; ++i) numbers_.insert(numbers_.end(), phrase.begin(), phrase.end());
    std::swap(index_, changed);
}

void Melody::exchange(std::size_t place, Tone tone) {
    Number& number = numbers_.at(place);
    Index changed = index_;
    const Number next = changed.add(tone, 1, *pool_);
    changed.drop_one(number);
    number = next;
    std::swap(index_, changed);
}

std::vector<Melody::Use> Melody::uses() const {
    std::vector<Use> result;
    for (const auto& known : index_.numbers) {
        const Entry& entry = index_.entries[known.second];
        result.push_back({entry.note.get(), entry.times});
    }
    return result;
}

void Melody::play(std::size_t count, std::ostream& out) const {
    std::size_t beat = 1;
    for (std::size_t place = 0; place < std::min(count, size()); ++place) {
        const Note& note = at(place);
        note.play(beat, out);
        beat += static_cast<std::size_t>(note.tone().beats);
    }
}

namespace {

std::size_t bytes(const Note& note) { return note.waveform().size() * sizeof(note.waveform().front()); }

}  // namespace

std::size_t Melody::bytes_shared() const {
    std::size_t sum = numbers_.size() * sizeof(Number);
    for (const Use& use : uses()) sum += bytes(*use.note);
    return sum;
}

std::size_t Melody::bytes_unshared() const {
    std::size_t sum = 0;
    for (const Use& use : uses()) sum += bytes(*use.note) * use.times;
    return sum;
}

namespace {

/// Nothing if the word is no note.
std::optional<Tone> read_tone(const std::string& word) {
    std::size_t place = 1;
    std::string name = word.substr(0, 1);
    if (word.compare(place, 1, "#") == 0) name += word[place++];
    const auto step = std::find(names.begin(), names.end(), name);
    if (step == names.end()) return std::nullopt;

    int octave = usual_octave;
    if (place < word.size() && word[place] >= '0' && word[place] <= '7') octave = word[place++] - '0';
    Tone tone{octave * steps_per_octave + static_cast<int>(step - names.begin()), 1};
    if (place + 2 == word.size() && word[place] == ':' && word[place + 1] >= '1' && word[place + 1] <= '8') {
        tone.beats = word[place + 1] - '0';
        place += 2;
    }
    if (place != word.size()) return std::nullopt;
    return tone;
}

}  // namespace

std::vector<Tone> read_melody(const std::string& text) {
    constexpr const char* blank = " \t\r\n";
    std::vector<Tone> tones;
    for (std::size_t start = text.find_first_not_of(blank); start != std::string::npos;) {
        const std::size_t end = std::min(text.find_first_of(blank, start), text.size());
        const std::string word = text.substr(start, end - start);
        const auto tone = read_tone(word);
        if (!tone) {
            throw InputError("position " + std::to_string(start + 1) + ": " + text::quoted(word) +
                             " is no note; notes are written like c, f#, a3 or g:2");
        }
        tones.push_back(*tone);
        start = text.find_first_not_of(blank, end);
    }
    return tones;
}

std::vector<Option> options() {
    return {
        Option::text("melody", "NOTES", "letters from a to g, with # and an octave from 0 to 7; g:2 is two beats long")
            .with_default("c d e c c d e c e f g:2 e f g:2"),
        Option::number("repeat", "play it so many times; at most 20000000 notes in all", {1, 1'000'000})
            .with_default("1")};
}

void run(const Options& options, Console& console) {
    const std::vector<Tone> tones = read_melody(options.text("melody"));
    const auto pool = std::make_shared<NotePool>();
    Melody melody(pool);
    melody.append(tones, static_cast<std::size_t>(options.number("repeat")));

    const auto summary = [&melody, &pool] {
        return text::counted(melody.size(), "note") + ", " + text::counted(pool->size(), "shared object");
    };
    console.out << summary() << '\n';
    for (const Melody::Use& use : melody.uses()) {
        const Tone& tone = use.note->tone();
        console.out << "  " << text::padded(tone.name(), 5)
                    << text::padded(text::one_decimal(tone.frequency()) + " Hz", 11) << text::counted(use.times, "time")
                    << '\n';
    }
    console.out << "waveforms and places: " << melody.bytes_shared()
                << " bytes; a waveform for each place: " << melody.bytes_unshared() << '\n';
    if (tones.empty()) return;

    console.out << "the beginning:\n";
    melody.play(3, console.out);
    const std::string old = melody.at(0).tone().name();
    melody.exchange(0, {69, 1});
    console.out << "the first " << old << " becomes " << melody.at(0).tone().name() << ": " << summary() << '\n';
}

}  // namespace patterns::flyweight
