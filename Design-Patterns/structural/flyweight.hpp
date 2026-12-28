#pragma once

#include "common/lesson.hpp"

#include <cstddef>
#include <cstdint>
#include <iosfwd>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

/// Flyweight: a melody in which equal notes share one object, because each note has a large waveform.
namespace patterns::flyweight {

/// Which note, and how long.
struct Tone {
    static constexpr int keys = 96;  ///< c0 to b7; anything higher needs more samples per second
    static constexpr int most_beats = 8;

    int key = 57;  ///< in half steps from c0, so 57 is a4 with 440 Hz
    int beats = 1;

    double frequency() const;  ///< twelve equal steps in an octave
    std::string name() const;  ///< "g", "c#5", "g:2"; octave 4 and one beat are left out, as in read_melody()
};
bool operator==(const Tone& a, const Tone& b);
bool operator<(const Tone& a, const Tone& b);

/// Role: flyweight. Contains only what is the same at each place of a melody (the intrinsic state).
class Note {
public:
    static constexpr int samples_per_beat = 4000;  ///< half a second with 8000 samples per second

    explicit Note(Tone tone);  ///< throws std::invalid_argument for a tone that does not exist
    const Tone& tone() const { return tone_; }
    const std::vector<std::int16_t>& waveform() const { return waveform_; }

    /// The place is not known to the shared object (it is extrinsic), so whoever has the melody hands it over.
    void play(std::size_t first_beat, std::ostream& out) const;

private:
    Tone tone_;
    std::vector<std::int16_t> waveform_;
};

/// Role: flyweight factory. A note exists as long as somebody uses it. All functions may be called by several threads
/// at the same time; while one of them calculates a waveform, the others wait.
class NotePool {
public:
    /// The one note for this tone. It is calculated if nobody has it.
    std::shared_ptr<const Note> get(Tone tone);
    std::size_t size() const;  ///< notes that are in use

private:
    mutable std::mutex mutex_;
    std::map<Tone, std::weak_ptr<const Note>> notes_;
};

/// Role: client. Has for each place the number of a note, and each different note once. Several melodies may share a
/// pool. If a function throws, the melody is as before.
class Melody {
public:
    static constexpr std::size_t longest = 20'000'000;  ///< notes; append() throws std::length_error

    explicit Melody(std::shared_ptr<NotePool> pool);  ///< throws std::invalid_argument for null

    void append(const std::vector<Tone>& tones, std::size_t repeat = 1);
    /// Another note at one place, counted from 0. Both throw std::out_of_range for a place that does not exist.
    void exchange(std::size_t place, Tone tone);
    const Note& at(std::size_t place) const { return *index_.entries[numbers_.at(place)].note; }

    std::size_t size() const { return numbers_.size(); }
    std::size_t different_notes() const { return index_.numbers.size(); }

    struct Use {
        const Note* note;
        std::size_t times;
    };
    std::vector<Use> uses() const;  ///< from the lowest note to the highest

    /// Plays the first notes, up to `count`.
    void play(std::size_t count, std::ostream& out) const;

    /// Bytes for all waveforms and for the numbers at the places; and for the waveforms if each place had its own one.
    /// The small rest, such as the names, the pool and the pointers, is not counted.
    std::size_t bytes_shared() const;
    std::size_t bytes_unshared() const;

private:
    using Number = std::uint16_t;  // enough, because there are not even 1000 different tones

    struct Entry {
        std::shared_ptr<const Note> note;  // null: free for another note
        std::size_t times = 0;
    };
    struct Index {
        std::vector<Entry> entries;
        std::map<Tone, Number> numbers;

        Number add(Tone tone, std::size_t times, NotePool& pool);
        void drop_one(Number number);
    };

    std::shared_ptr<NotePool> pool_;
    Index index_;
    std::vector<Number> numbers_;
};

/// Reads notes with spaces between them: a letter from a to g, # for a half step more, an octave from 0 to 7
/// (otherwise 4), and :2 to :8 for more than one beat. Throws InputError with the position, counted from 1.
std::vector<Tone> read_melody(const std::string& text);

std::vector<Option> options();
void run(const Options& options, Console& console);

}  // namespace patterns::flyweight
