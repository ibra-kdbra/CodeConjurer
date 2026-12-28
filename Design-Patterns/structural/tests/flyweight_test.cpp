#include "common/errors.hpp"
#include "common/text.hpp"
#include "structural/flyweight.hpp"
#include "structural/lessons.hpp"
#include "tests/support.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <new>
#include <sstream>
#include <thread>

// This test program counts its requests for large pieces of memory. All forms are replaced that belong together.
static std::atomic<int> large_requests{0};
// GCC warns of a wrong pair if it sees free() after a call of operator new. Through this pointer it does not look.
static void (*volatile const release)(void*) = std::free;

void* operator new(std::size_t size, const std::nothrow_t&) noexcept {
    if (size >= 4096) ++large_requests;
    return std::malloc(size == 0 ? 1 : size);
}
void* operator new(std::size_t size) {
    void* const memory = operator new(size, std::nothrow);
    if (memory == nullptr) throw std::bad_alloc();
    return memory;
}
void operator delete(void* memory) noexcept { release(memory); }
void operator delete(void* memory, std::size_t) noexcept { release(memory); }
void operator delete(void* memory, const std::nothrow_t&) noexcept { release(memory); }

namespace {

using namespace patterns::flyweight;
using support::contains;
using support::message_of;

support::Result run(std::vector<std::string> arguments) {
    arguments.insert(arguments.begin(), {"run", "flyweight"});
    return support::run({patterns::structural_lessons()}, arguments);
}

const char* const round_of_the_readme = "c d e c c d e c e f g:2 e f g:2";

/// The names of all notes in their order.
std::string written(const Melody& melody) {
    std::string result;
    for (std::size_t place = 0; place < melody.size(); ++place)
        result += (place == 0 ? "" : " ") + melody.at(place).tone().name();
    return result;
}

TEST(FlyweightTest, EqualNotesAreOneObject) {
    const auto pool = std::make_shared<NotePool>();
    Melody melody(pool);
    melody.append(read_melody(round_of_the_readme));
    EXPECT_EQ(melody.size(), 14U);
    EXPECT_EQ(melody.different_notes(), 5U);
    EXPECT_EQ(pool->size(), 5U);
    EXPECT_EQ(&melody.at(0), &melody.at(3));
    EXPECT_NE(&melody.at(0), &melody.at(1));
    EXPECT_EQ(written(melody), round_of_the_readme);
    const std::vector<Melody::Use> uses = melody.uses();
    std::string all;
    for (const Melody::Use& use : uses) all += use.note->tone().name() + '=' + std::to_string(use.times) + ' ';
    EXPECT_EQ(all, "c=4 d=2 e=4 f=2 g:2=2 ");
}

TEST(FlyweightTest, TheLengthBelongsToTheNote) {
    NotePool pool;
    const auto one = pool.get({57, 1});
    const auto two = pool.get({57, 2});
    EXPECT_NE(one, two);
    EXPECT_EQ(one, pool.get({57, 1}));
    EXPECT_EQ(one->waveform().size(), 4000U);
    EXPECT_EQ(two->waveform().size(), 8000U);
}

TEST(FlyweightTest, Frequencies) {
    const auto frequency = [](const std::string& note) { return read_melody(note).at(0).frequency(); };
    EXPECT_DOUBLE_EQ(frequency("a"), 440);
    EXPECT_DOUBLE_EQ(frequency("a5"), 880);
    EXPECT_DOUBLE_EQ(frequency("a0"), 27.5);
    EXPECT_NEAR(frequency("c"), 261.6256, 0.0001);
    EXPECT_NEAR(frequency("g"), 391.9954, 0.0001);
    EXPECT_NEAR(frequency("c0"), 16.3516, 0.0001);
    EXPECT_NEAR(frequency("b7"), 3951.0664, 0.0001);  // less than 4000, half of the samples in a second
}

/// The waveform crosses zero twice in each period.
TEST(FlyweightTest, TheWaveformHasTheFrequency) {
    for (const char* name : {"a", "c", "a2:3", "c6"}) {
        const Note note(read_melody(name).at(0));
        const std::vector<std::int16_t>& samples = note.waveform();
        int crossings = 0;
        for (std::size_t i = 1; i < samples.size(); ++i) crossings += (samples[i - 1] < 0) != (samples[i] < 0) ? 1 : 0;
        const double seconds = note.tone().beats * 0.5;
        EXPECT_NEAR(crossings, 2 * note.tone().frequency() * seconds, 3) << name;
        EXPECT_GT(*std::max_element(samples.begin(), samples.end()), 25'000);
    }
}

TEST(FlyweightTest, ReadingAndNames) {
    Melody melody(std::make_shared<NotePool>());
    melody.append(read_melody("  c4\tc#5\nb0 a#7:8 e4:1 "));
    EXPECT_EQ(written(melody), "c c#5 b0 a#7:8 e");
    EXPECT_TRUE(read_melody("").empty());
    EXPECT_TRUE(read_melody(" \n").empty());
    EXPECT_EQ(message_of<patterns::InputError>([] { read_melody("c d h"); }),
              "position 5: \"h\" is no note; notes are written like c, f#, a3 or g:2");
    for (const char* wrong : {"C", "e#", "b#", "cb", "c8", "c-1", "c:0", "c:9", "c:", "c:22", "c4#", "c44", "#", ":2",
                              "4", "cd", "c,d", "c\xc3\xa4"}) {
        EXPECT_THROW(read_melody(wrong), patterns::InputError) << wrong;
    }
    // Every tone has a name that is read as the same tone.
    for (int key = 0; key < Tone::keys; ++key) {
        for (int beats = 1; beats <= Tone::most_beats; ++beats) {
            const Tone tone{key, beats};
            ASSERT_EQ(read_melody(tone.name()), std::vector<Tone>{tone}) << tone.name();
        }
    }
    for (const Tone wrong : {Tone{-1, 1}, Tone{96, 1}, Tone{0, 0}, Tone{0, 9}})
        EXPECT_THROW(Note{wrong}, std::invalid_argument);
}

TEST(FlyweightTest, OneNoteCanBeExchanged) {
    const auto pool = std::make_shared<NotePool>();
    Melody melody(pool);
    melody.append(read_melody("c c d"));
    melody.exchange(1, read_melody("e:2").at(0));
    EXPECT_EQ(written(melody), "c e:2 d");
    EXPECT_EQ(pool->size(), 3U);
    melody.exchange(0, read_melody("d").at(0));
    EXPECT_EQ(written(melody), "d e:2 d");
    EXPECT_EQ(pool->size(), 2U);  // nobody uses c any more
    EXPECT_EQ(melody.different_notes(), 2U);
    melody.exchange(2, read_melody("c").at(0));  // it gets the free number
    EXPECT_EQ(written(melody), "d e:2 c");
    melody.exchange(2, read_melody("c").at(0));  // itself
    EXPECT_EQ(written(melody), "d e:2 c");
    EXPECT_EQ(melody.uses().size(), 3U);

    EXPECT_THROW(melody.exchange(3, Tone()), std::out_of_range);
    EXPECT_THROW(melody.at(3), std::out_of_range);
    EXPECT_THROW(melody.exchange(0, {96, 1}), std::invalid_argument);
    EXPECT_THROW(melody.append({Tone(), Tone{0, 9}}), std::invalid_argument);
    EXPECT_EQ(written(melody), "d e:2 c");
    EXPECT_EQ(pool->size(), 3U);
}

TEST(FlyweightTest, MelodiesMayShareAPool) {
    const auto pool = std::make_shared<NotePool>();
    Melody first(pool);
    first.append(read_melody("c d"));
    {
        Melody second(pool);
        second.append(read_melody("d e"));
        EXPECT_EQ(pool->size(), 3U);
        EXPECT_EQ(&first.at(1), &second.at(0));
        const Melody copy = second;
        EXPECT_EQ(&copy.at(1), &second.at(1));
    }
    EXPECT_EQ(pool->size(), 2U);  // e has gone with the melody
    EXPECT_THROW(Melody(nullptr), std::invalid_argument);
}

TEST(FlyweightTest, MemoryAndLimits) {
    Melody melody(std::make_shared<NotePool>());
    melody.append(read_melody("c d:2"), 1000);
    EXPECT_EQ(melody.size(), 2000U);
    EXPECT_EQ(melody.bytes_shared(), 2000 * 2 + (4000 + 8000) * 2U);
    EXPECT_EQ(melody.bytes_unshared(), 1000 * (4000 + 8000) * 2U);
    EXPECT_THROW(melody.append(read_melody("e f"), Melody::longest / 2), std::length_error);
    EXPECT_THROW(melody.append(read_melody("e f"), static_cast<std::size_t>(-1)), std::length_error);
    EXPECT_EQ(melody.size(), 2000U);
    EXPECT_EQ(melody.different_notes(), 2U);
    melody.append({}, static_cast<std::size_t>(-1));
    melody.append(read_melody("e"), 0);
    EXPECT_EQ(melody.size(), 2000U);
}

TEST(FlyweightTest, MoreDifferentNotesThanFitIntoAByte) {
    std::vector<Tone> all;
    for (int key = 0; key < Tone::keys; ++key) {
        for (int beats = 1; beats <= 3; ++beats) all.push_back({key, beats});
    }
    const auto pool = std::make_shared<NotePool>();
    Melody melody(pool);
    melody.append(all);
    EXPECT_EQ(pool->size(), all.size());
    EXPECT_EQ(melody.at(287).tone().name(), "b7:3");
    EXPECT_EQ(melody.at(31).tone().name(), "a#0:2");
}

TEST(FlyweightTest, SeveralThreadsGetTheSameNotes) {
    NotePool pool;
    std::vector<std::vector<std::shared_ptr<const Note>>> results(4);
    std::atomic<bool> go{false};
    std::vector<std::thread> threads;
    for (std::size_t t = 0; t < results.size(); ++t) {
        threads.emplace_back([&, t] {
            while (!go) std::this_thread::yield();
            for (int key = 0; key < Tone::keys; ++key) results[t].push_back(pool.get({key, 1}));
        });
    }
    go = true;
    for (std::thread& thread : threads) thread.join();
    EXPECT_EQ(pool.size(), 96U);
    for (const auto& notes : results) EXPECT_EQ(notes, results.front());
    results.clear();
    EXPECT_EQ(pool.size(), 0U);
}

TEST(FlyweightTest, ThePlaceIsHandedOverForPlaying) {
    Melody melody(std::make_shared<NotePool>());
    melody.append(read_melody("c g:2 c"));
    std::ostringstream out;
    melody.play(99, out);
    EXPECT_EQ(out.str(),
              "  beat 1: c sounds with 4000 samples\n"
              "  beat 2: g:2 sounds with 8000 samples\n"
              "  beat 4: c sounds with 4000 samples\n");
    std::ostringstream nothing;
    melody.play(0, nothing);
    EXPECT_EQ(nothing.str(), "");
}

TEST(FlyweightTest, ManySmallAdditions) {
    // The melody must not move to a new place, with a copy of all numbers, at each addition.
    Melody melody(std::make_shared<NotePool>());
    melody.append(read_melody("c d"));
    const int before = large_requests;
    for (int i = 0; i < 10'000; ++i) melody.append({i % 2 == 0 ? Tone{48, 1} : Tone{50, 1}});
    EXPECT_LT(large_requests - before, 50);
    EXPECT_EQ(melody.size(), 10'002U);
    EXPECT_EQ(melody.uses().at(0).times, 5'001U);
    EXPECT_EQ(melody.at(10'001).tone().name(), "d");
}

TEST(FlyweightTest, Options) {
    EXPECT_EQ(run({}).out,
              "14 notes, 5 shared objects\n"
              "  c    261.6 Hz   4 times\n"
              "  d    293.7 Hz   2 times\n"
              "  e    329.6 Hz   4 times\n"
              "  f    349.2 Hz   2 times\n"
              "  g:2  392.0 Hz   2 times\n"
              "waveforms and places: 48028 bytes; a waveform for each place: 128000\n"
              "the beginning:\n"
              "  beat 1: c sounds with 4000 samples\n"
              "  beat 2: d sounds with 4000 samples\n"
              "  beat 3: e sounds with 4000 samples\n"
              "the first c becomes a5: 14 notes, 6 shared objects\n");
    const std::string many = run({"--repeat", "1000000"}).out;
    EXPECT_TRUE(contains(many, "14000000 notes, 5 shared objects\n"));
    EXPECT_TRUE(contains(many, " 28048000 bytes; a waveform for each place: 128000000000\n"));
    EXPECT_TRUE(contains(run({"--melody", "c"}).out, "1 note, 1 shared object\n  c    261.6 Hz   1 time\n"));
    EXPECT_EQ(run({"--melody", ""}).out,
              "0 notes, 0 shared objects\nwaveforms and places: 0 bytes; a waveform for each place: 0\n");
    EXPECT_EQ(run({"--repeat", "0"}).status, 2);
    EXPECT_EQ(run({"--repeat", "1000001"}).status, 2);
    EXPECT_EQ(run({"--melody", "c x"}).status, 1);
    std::string long_melody;
    for (int i = 0; i < 21; ++i) long_melody += "c ";
    const auto too_long = run({"--melody", long_melody, "--repeat", "1000000"});
    EXPECT_EQ(too_long.status, 1);
    EXPECT_EQ(too_long.out, "");
    EXPECT_TRUE(contains(too_long.err, "more than 20000000 notes")) << too_long.err;
}

}  // namespace
