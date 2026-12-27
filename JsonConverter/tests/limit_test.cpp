// Deep nesting, damaged input, growth with the size, locale and threads.

#include "support.hpp"

#include <algorithm>
#include <chrono>
#include <clocale>
#include <ctime>
#include <locale>
#include <sstream>
#include <thread>
#include <vector>

#ifndef _WIN32
#    include <pthread.h>
#endif

using json::ErrorCode;
using json::Value;

namespace {

constexpr int very_deep = 200000;

// Arrays and objects in turns, with something beside each of them.
Value deep_value(int levels, int leaf = 1) {
    Value value = leaf;
    for (int level = 0; level < levels; ++level) {
        Value outer;
        if (level % 2 == 0) {
            outer.append("before");
            outer.append(std::move(value));
            outer.append("after");
        } else {
            outer["before"] = 1;
            outer["deep"] = std::move(value);
            outer["after"] = json::array();
        }
        value = std::move(outer);
    }
    return value;
}

// Runs an action in a thread with a stack of 512 KB.
template <class Action>
void with_small_stack(Action action) {
#ifndef _WIN32
    pthread_attr_t attributes;
    ASSERT_EQ(::pthread_attr_init(&attributes), 0);
    ASSERT_EQ(::pthread_attr_setstacksize(&attributes, 512 * 1024), 0);
    pthread_t thread{};
    ASSERT_EQ(::pthread_create(
                  &thread, &attributes,
                  [](void* argument) -> void* {
                      (*static_cast<Action*>(argument))();
                      return nullptr;
                  },
                  &action),
              0);
    ::pthread_join(thread, nullptr);
    ::pthread_attr_destroy(&attributes);
#else
    action();
#endif
}

}  // namespace

// ---- Nesting

TEST(Depth, AtBelowAndAboveTheLimit) {
    const auto brackets = [](std::size_t count) { return std::string(count, '[') + std::string(count, ']'); };
    EXPECT_TRUE(json::try_read(brackets(999)));
    EXPECT_TRUE(json::try_read(brackets(1000)));
    test::expect_refused(brackets(1001), ErrorCode::too_deep, 1, 1001);
    EXPECT_EQ(json::try_read(brackets(1001)).error().message(), "more than 1000 levels of arrays and objects");
    EXPECT_EQ(json::write(json::read(brackets(1000))), brackets(1000));

    json::ReadOptions options;
    options.max_depth = 2;
    EXPECT_TRUE(json::try_read(R"([{"a":1},[2]])", options));
    test::expect_refused(R"([{"a":{}}])", ErrorCode::too_deep, 1, 7, options);
    options.max_depth = 0;
    EXPECT_TRUE(json::try_read("1", options));
    test::expect_refused("[]", ErrorCode::too_deep, 1, 1, options);
}

TEST(Depth, ManyOpeningBracketsInASmallStack) {
    with_small_stack([] {
        const std::string brackets(100000, '[');
        EXPECT_EQ(json::try_read(brackets).error().code(), ErrorCode::too_deep);
        std::string objects;
        for (int count = 0; count < 100000; ++count) {
            objects += "{\"a\":";
        }
        EXPECT_EQ(json::try_read(objects).error().code(), ErrorCode::too_deep);
        // Without the limit they are only unfinished.
        json::ReadOptions options;
        options.max_depth = json::ReadOptions::no_limit;
        EXPECT_EQ(json::try_read(brackets, options).error().code(), ErrorCode::unexpected_end);
        EXPECT_EQ(json::try_read(objects, options).error().code(), ErrorCode::unexpected_end);
        const Value value = json::read(brackets + std::string(100000, ']'), options);
        EXPECT_EQ(value.size(), 1U);
    });
}

TEST(Depth, DeepValuesNeedNoStack) {
    with_small_stack([] {
        Value value = deep_value(very_deep);
        Value copy = value;
        EXPECT_TRUE(copy == value);
        EXPECT_EQ(json::first_difference(copy, value), std::nullopt);
        const Value other = deep_value(very_deep, 2);
        EXPECT_FALSE(other == value);
        const std::optional<std::string> path = json::first_difference(other, value);
        ASSERT_TRUE(path.has_value());
        EXPECT_EQ(path->substr(0, 9), "/deep/1/d");
        EXPECT_EQ(value.at_path(*path), 1);
        EXPECT_EQ(other.at_path(*path), 2);

        json::WriteOptions writing;
        test::expect_code(ErrorCode::too_deep, [&] { json::write(value, writing); });
        writing.max_depth = json::WriteOptions::no_limit;
        const std::string text = json::write(value, writing);
        json::ReadOptions reading;
        reading.max_depth = very_deep;
        EXPECT_TRUE(json::read(text, reading) == value);
        reading.max_depth = very_deep - 1;
        EXPECT_EQ(json::try_read(text, reading).error().code(), ErrorCode::too_deep);

        json::Array items = value.at("deep").as_array();
        const json::Object members = value.as_object();
        EXPECT_TRUE(members == value.as_object());
        items.clear();

        value["deep"][1] = nullptr;
        copy = std::move(copy["deep"]);
    });
}

TEST(Depth, DeepMergePatchNeedsNoStack) {
    with_small_stack([] {
        Value patch = 1;
        for (int level = 0; level < very_deep; ++level) {
            Value outer;
            outer["a"] = std::move(patch);
            patch = std::move(outer);
        }
        Value target;
        json::merge_patch(target, patch);
        EXPECT_TRUE(target == patch);
    });
}

TEST(Depth, WritingHasALimitWithAPath) {
    json::WriteOptions options;
    options.max_depth = 2;
    EXPECT_EQ(json::write(json::read("[[1]]"), options), "[[1]]");
    const std::optional<json::Error> error = test::error_of([&] { json::write(json::read(R"([0,{"a":[]}])"), options); });
    ASSERT_TRUE(error);
    EXPECT_EQ(error->code(), ErrorCode::too_deep);
    EXPECT_EQ(error->path(), "/1/a");
}

// ---- Damaged input: a value, or an error with a position inside the text

namespace {

void read_damaged(const std::string& text, const json::ReadOptions& options) {
    const json::ReadResult result = json::try_read(text, options);
    if (result) {
        ASSERT_TRUE(test::identical(json::read(json::write(result.value())), result.value())) << json::printable(text);
        return;
    }
    const std::optional<json::Position>& position = result.error().position();
    ASSERT_TRUE(position.has_value());
    ASSERT_LE(position->offset, text.size());
    ASSERT_GE(position->line, 1U);
    ASSERT_LE(position->line, 1U + static_cast<std::size_t>(std::count(text.begin(), text.end(), '\n')));
    ASSERT_GE(position->column, 1U);
    ASSERT_LE(position->column, text.size() + 1);
    const std::string message = result.error().what();
    ASSERT_FALSE(message.empty());
    ASSERT_TRUE(std::all_of(message.begin(), message.end(), [](char byte) { return byte >= 0x20 && byte < 0x7F; }))
        << json::printable(message);
}

const std::string damaged_sample =
    "\xEF\xBB\xBF{ \"text\": \"a\\u00fc\\n\\ud83d\\ude00\xC3\xBC\xF0\x9F\x98\x80\", \"numbers\": [0, -0, 12, -3.25e+10, 1E-3,"
    " 18446744073709551615],\n\"words\": [true, false, null], \"empty\": [[], {}], /* c */ \"text\": 1, // d\n \"last\": [1,],}";

json::ReadOptions lenient() {
    json::ReadOptions options;
    options.allow_comments = true;
    options.allow_trailing_commas = true;
    options.replace_lone_surrogates = true;
    return options;
}

}  // namespace

TEST(Damaged, TheSampleItselfIsFine) { EXPECT_TRUE(json::try_read(damaged_sample, lenient())); }

TEST(Damaged, CutOffAtEveryByte) {
    for (std::size_t length = 0; length < damaged_sample.size(); ++length) {
        const std::string text = damaged_sample.substr(0, length);
        read_damaged(text, {});
        read_damaged(text, lenient());
        // Every beginning of an object is incomplete, and that is what the error must say.
        const ErrorCode code = json::try_read(text, lenient()).error().code();
        const bool expected = code == ErrorCode::unexpected_end || code == ErrorCode::no_value ||
                              code == ErrorCode::invalid_utf8 || (length < 3 && code == ErrorCode::unexpected_character);
        EXPECT_TRUE(expected) << length << " " << code;
    }
}

TEST(Damaged, SingleBytesRemovedDoubledAndChanged) {
    const std::string interesting = test::bytes("\0\x01\n \"\\/{}[],:-+.eEu019tfn*\x7F\x80\xBF\xC3\xE2\xED\xF0\xFF");
    for (std::size_t place = 0; place < damaged_sample.size(); ++place) {
        std::string text = damaged_sample;
        text.erase(place, 1);
        read_damaged(text, lenient());
        text = damaged_sample;
        text.insert(place, 1, damaged_sample[place]);
        read_damaged(text, lenient());
        for (const char byte : interesting) {
            text = damaged_sample;
            text[place] = byte;
            read_damaged(text, {});
            read_damaged(text, lenient());
        }
    }
}

TEST(Damaged, RandomBytesAndRandomPieces) {
    static const char* const pieces[] = {"{", "}", "[", "]", ",", ":", "\"", "\\", "\"a\"", "1", "-", "e", ".", "true",
                                         "null", "\\u", "d83d", "/*", "*/", "//", "\n", " ", "\xC3", "\xBC", "\xFF"};
    test::Generator generator(1);
    for (int count = 0; count < 40000; ++count) {
        std::string text;
        for (std::uint64_t length = generator.below(24); length > 0; --length) {
            if (count % 2 == 0) {
                text += static_cast<char>(generator.below(256));
            } else {
                text += pieces[generator.below(std::size(pieces))];
            }
        }
        read_damaged(text, {});
        read_damaged(text, lenient());
    }
}

TEST(Damaged, PathsAndTables) {
    test::Generator generator(2);
    const Value document = json::read(R"({"a":[1,{"~/":2}],"":{"0":[]}})");
    const std::string path_characters = "/~01-a";
    const std::string table_characters = "a1,\"\r\n\n,";
    for (int count = 0; count < 40000; ++count) {
        std::string path;
        std::string table;
        for (std::uint64_t length = generator.below(12); length > 0; --length) {
            path += path_characters[generator.below(path_characters.size())];
            table += table_characters[generator.below(table_characters.size())];
        }
        Value changed = document;
        if (!test::error_of([&] { changed.set_path(path, "new"); })) {
            const bool added = path.size() >= 2 && path.compare(path.size() - 2, 2, "/-") == 0;
            ASSERT_TRUE(added || changed.at_path(path) == "new") << path;
        }
        static_cast<void>(test::error_of([&] { changed.remove_path(path); }));
        Value rows;
        if (!test::error_of([&] { rows = json::read_csv(table); }) && !rows.empty()) {
            ASSERT_EQ(json::read_csv(json::write_csv(rows)), rows) << json::printable(table);
        }
    }
}

// ---- Growth: eight times the input may take at most 32 times as long. Quadratic growth takes 64
// times as long. Only the time that this program gets from the processor counts, so that other
// programs disturb the measurement less.

namespace {

double processor_time() {
#ifdef _WIN32
    // Here std::clock counts all of the time, and only in milliseconds.
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
#else
    return static_cast<double>(std::clock()) / CLOCKS_PER_SEC;
#endif
}

// The input grows by `steps`, and the time may grow by less than `limit`.
template <class Prepare, class Action>
void expect_growth(const char* name, std::size_t size, std::size_t steps, double limit, Prepare prepare, Action action) {
    const auto best_time = [&](std::size_t count) {
        const auto input = prepare(count);
        double best = 1e9;
        for (int run = 0; run < 3; ++run) {
            const double start = processor_time();
            action(input);
            best = std::min(best, processor_time() - start);
        }
        return best;
    };
    // On a busy computer a single measurement can go wrong.
    double factor = 0;
    for (int attempt = 0; attempt < 5; ++attempt) {
        const double small = std::max(best_time(size), 1e-5);
        factor = best_time(steps * size) / small;
        if (factor < limit) {
            return;
        }
    }
    ADD_FAILURE() << name << ": " << steps << " times the input took " << factor << " times as long";
}

template <class Prepare, class Action>
void expect_linear_growth(const char* name, std::size_t size, Prepare prepare, Action action) {
    expect_growth(name, size, 8, 32, prepare, action);
}

std::string names_with(const std::string& prefix, std::size_t count) {
    std::string text = "{";
    for (std::size_t index = 0; index < count; ++index) {
        text += (index == 0 ? "\"" : ",\"") + prefix + std::to_string(index) + "\":1";
    }
    return text + "}";
}

}  // namespace

TEST(Growth, ReadingAndWriting) {
    const auto read = [](const std::string& text) { EXPECT_TRUE(json::try_read(text)); };
    expect_linear_growth("many objects", 3000, test::many_objects, read);
    expect_linear_growth("one large object", 5000, [](std::size_t count) { return names_with("", count); }, read);
    expect_linear_growth("one long string", 200000,
                         [](std::size_t count) { return "\"" + std::string(count, 'x') + "\\n\""; }, read);
    expect_linear_growth("one long number", 100000, [](std::size_t count) { return "0." + std::string(count, '1'); }, read);
    expect_linear_growth("many repeated names", 10000,
                         [](std::size_t count) {
                             std::string text = "{\"a\":0";
                             for (std::size_t index = 0; index < count; ++index) {
                                 text += ",\"a\":1";
                             }
                             return text + "}";
                         },
                         read);
    const auto value = [](std::size_t count) { return json::read(test::many_objects(count)); };
    expect_linear_growth("writing", 3000, value, [](const Value& input) { EXPECT_FALSE(json::write(input).empty()); });
    expect_linear_growth("one line width", 20000,
                         [](std::size_t count) { return Value(std::vector<std::string>(count, "xx")); },
                         [](const Value& input) {
                             json::WriteOptions options;
                             options.layout = json::Layout::spaces;
                             options.one_line_width = 1000000000;
                             EXPECT_FALSE(json::write(input, options).empty());
                         });
}

TEST(Growth, ManyErrorsLateInTheText) {
    expect_linear_growth("lines", 5000,
                         [](std::size_t count) {
                             std::string text;
                             for (std::size_t index = 0; index < count; ++index) {
                                 text += "[1]\n";
                             }
                             return text;
                         },
                         [](const std::string& text) { EXPECT_FALSE(json::read_lines(text).empty()); });
}

TEST(Growth, RemovingManyMembersWithAPatch) {
    struct Input {
        Value target;
        Value patch;
    };
    expect_linear_growth("merge patch", 5000,
                         [](std::size_t count) {
                             Input input;
                             for (std::size_t index = 0; index < count; ++index) {
                                 input.target[std::to_string(index)] = 1;
                                 input.patch[std::to_string(index)] = nullptr;
                             }
                             return input;
                         },
                         [](const Input& input) {
                             Value target = input.target;
                             json::merge_patch(target, input.patch);
                             EXPECT_TRUE(target.empty());
                         });
}

TEST(Growth, LookingUpEachOfManyMembers) {
    json::Object object;
    for (int index = 0; index < 100000; ++index) {
        object.set("member " + std::to_string(index), index);
    }
    const double start = processor_time();
    for (int index = 0; index < 100000; ++index) {
        ASSERT_EQ(*object.find("member " + std::to_string(index)), index);
    }
    // Takes about 0.05 s; comparing all names would take more than a minute.
    EXPECT_LT(processor_time() - start, 5.0);
}

TEST(Growth, LookingUpShortNamesAmongLongOnes) {
    // Each of the long names differs from the others at a place of its own, and the short names
    // look like the beginning of all of them. The time must depend on the short names only.
    std::vector<std::string> names;
    for (unsigned number = 0; number < 20000; ++number) {
        std::string name(18, '@');
        for (std::size_t bit = 0; bit < name.size(); ++bit) {
            name[bit] = ((number >> bit) & 1U) != 0 ? 'B' : '@';
        }
        names.push_back(std::move(name));
    }
    expect_growth("short names", 50, 32, 8,
                  [](std::size_t count) {
                      json::Object object;
                      for (std::size_t place = 0; place < count; ++place) {
                          std::string name(count, '@');
                          name[place] = 'A';
                          object.set(name, nullptr);
                      }
                      return object;
                  },
                  [&names](const json::Object& object) {
                      for (const std::string& name : names) {
                          ASSERT_EQ(object.find(name), nullptr);
                      }
                  });
}

// ---- Locale

namespace {

struct DecimalComma : std::numpunct<char> {
    char do_decimal_point() const override { return ','; }
    char do_thousands_sep() const override { return '.'; }
    std::string do_grouping() const override { return "\3"; }
};

}  // namespace

TEST(Locale, OfTheStreamHasNoEffect) {
    const std::locale comma(std::locale::classic(), new DecimalComma);
    std::ostringstream output;
    output.imbue(comma);
    output << 1234567.5 << ' ';
    ASSERT_NE(output.str().find(','), std::string::npos) << "the locale does not work";
    output.str("");
    output << json::array({1234567, 1234567.5});
    EXPECT_EQ(output.str(), "[1234567,1234567.5]");
    std::istringstream input("[1234567,1234567.5]");
    input.imbue(comma);
    EXPECT_EQ(json::read(input), json::array({1234567, 1234567.5}));
}

TEST(Locale, OfTheProgramHasNoEffectAndStays) {
    const std::string before = std::setlocale(LC_ALL, nullptr);
    const char* found = nullptr;
    for (const char* const name : {"de_DE.UTF-8", "de_DE.utf8", "fr_FR.UTF-8", "German_Germany.1252"}) {
        found = found != nullptr ? found : std::setlocale(LC_ALL, name);
    }
    if (found == nullptr) {
        GTEST_SKIP() << "no locale with a decimal comma is installed; the test \"locale\" makes one if it can";
    }
    const std::string during = found;
    EXPECT_EQ(std::localeconv()->decimal_point, std::string(","));
    // Not every system can turn the name into a std::locale.
    const std::locale global = std::locale::global(std::locale(std::locale::classic(), new DecimalComma));
    EXPECT_EQ(json::write(json::read("[1.5,-2.25e10]")), "[1.5,-22500000000.0]");
    EXPECT_EQ(json::read("[1.5]")[0].as<double>(), 1.5);
    EXPECT_EQ(json::read("0.05e-322").as<double>(), 5e-324);
    EXPECT_EQ(std::setlocale(LC_ALL, nullptr), during);
    std::locale::global(global);
    std::setlocale(LC_ALL, before.c_str());
}

// ---- Threads

TEST(Threads, OneConstantValueAndManyValuesOfTheirOwn) {
    const Value shared = json::read(test::many_objects(50));
    const Value large = json::read(names_with("name", 500));
    const std::string text = json::write(shared);
    std::vector<std::thread> threads;
    std::vector<int> failures(4);
    for (std::size_t number = 0; number < failures.size(); ++number) {
        threads.emplace_back([&, number] {
            for (int round = 0; round < 50; ++round) {
                Value own = json::read(text);
                own[0]["thread"] = number;
                const bool good = shared == json::read(text) && own != shared && json::write(shared) == text &&
                                  large.at("name" + std::to_string(round)) == 1 && !large.contains("other") &&
                                  !json::try_read("[1,") && Value(shared) == shared;
                failures[number] += good ? 0 : 1;
            }
        });
    }
    for (std::thread& thread : threads) {
        thread.join();
    }
    EXPECT_EQ(failures, std::vector<int>(4));
}
