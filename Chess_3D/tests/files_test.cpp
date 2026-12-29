#include <clocale>
#include <fstream>

#include "chess3d/base/files.hpp"
#include "chess3d/base/image.hpp"
#include "chess3d/base/numbers.hpp"
#include "chess3d/play/storage.hpp"
#include "helpers.hpp"

namespace fs = std::filesystem;

namespace {

std::string contentOf(const fs::path& path) {
    std::ifstream file(path, std::ios::binary);
    std::ostringstream text;
    text << file.rdbuf();
    return text.str();
}

void put(const fs::path& path, const std::string& text) { std::ofstream(path, std::ios::binary) << text; }

std::vector<std::string> namesIn(const fs::path& directory) {
    std::vector<std::string> names;
    for (const auto& entry : fs::directory_iterator(directory)) names.push_back(entry.path().filename().string());
    std::sort(names.begin(), names.end());
    return names;
}

std::uint32_t numberAt(const std::string& data, std::size_t place) {
    std::uint32_t value = 0;
    for (std::size_t i = 0; i < 4; ++i) value = value << 8 | static_cast<unsigned char>(data.at(place + i));
    return value;
}

/// Unpacks a "zlib" stream as RFC 1950 and 1951 describe it, as far as fixed codes and stored blocks go.
std::string unpack(const std::string& data) {
    std::size_t place = 16;  // in bits, after the two bytes of the header
    const auto bit = [&] {
        const int value = (static_cast<unsigned char>(data.at(place / 8)) >> (place % 8)) & 1;
        ++place;
        return value;
    };
    const auto bits = [&](int count) {
        int value = 0;
        for (int i = 0; i < count; ++i) value |= bit() << i;
        return value;
    };
    const auto code = [&](int count, int start) {
        for (int i = 0; i < count; ++i) start = start << 1 | bit();
        return start;
    };
    std::string out;
    for (bool last = false; !last;) {
        last = bit() == 1;
        if (bits(2) != 1) return "wrong kind of block";
        for (;;) {
            int value = code(7, 0);
            int symbol;
            if (value <= 0x17) {
                symbol = 256 + value;
            } else {
                value = code(1, value);
                if (value >= 0x30 && value <= 0xbf) symbol = value - 0x30;
                else if (value >= 0xc0 && value <= 0xc7) symbol = 280 + value - 0xc0;
                else symbol = 144 + code(1, value) - 0x190;
            }
            if (symbol == 256) break;
            if (symbol < 256) {
                out += static_cast<char>(symbol);
                continue;
            }
            int length;
            if (symbol == 285) {
                length = 258;
            } else if (symbol < 265) {
                length = symbol - 254;
            } else {
                const int extra = (symbol - 261) / 4;
                length = ((4 + (symbol - 265) % 4) << extra) + 3 + bits(extra);
            }
            const int far = code(5, 0);
            int distance = far + 1;
            if (far >= 4) {
                const int extra = far / 2 - 1;
                distance = ((2 + far % 2) << extra) + 1 + bits(extra);
            }
            if (static_cast<std::size_t>(distance) > out.size()) return "wrong distance";
            for (int i = 0; i < length; ++i) out += out[out.size() - static_cast<std::size_t>(distance)];
        }
    }
    std::uint32_t a = 1, b = 0;
    for (char c : out) {
        a = (a + static_cast<unsigned char>(c)) % 65521;
        b = (b + a) % 65521;
    }
    const std::size_t end = (place + 7) / 8;
    if (end + 4 != data.size() || numberAt(data, end) != (b << 16 | a)) return "wrong checksum";
    return out;
}

/// The pixels of a PNG file with 8 bits for each of three colours.
std::vector<std::uint8_t> decode(const std::string& png, int width, int height) {
    CHECK_EQUAL(png.substr(0, 8), "\x89PNG\r\n\x1a\n");
    std::string packed;
    std::size_t place = 8;
    std::string order;
    while (place < png.size()) {
        const std::uint32_t length = numberAt(png, place);
        const std::string type = png.substr(place + 4, 4);
        const std::string body = png.substr(place + 8, length);
        CHECK_EQUAL(numberAt(png, place + 8 + length), base::crc32(type + body));
        if (order.empty() || type != "IDAT" || order.substr(order.size() - 4) != "IDAT") order += type;
        if (type == "IHDR") {
            CHECK_EQUAL(numberAt(body, 0), static_cast<std::uint32_t>(width));
            CHECK_EQUAL(numberAt(body, 4), static_cast<std::uint32_t>(height));
            CHECK_EQUAL(body.substr(8), std::string("\x08\x02\x00\x00\x00", 5));
        }
        if (type == "IDAT") packed += body;
        place += length + 12;
    }
    CHECK_EQUAL(order, "IHDRsRGBIDATIEND");
    CHECK_EQUAL((static_cast<unsigned char>(packed.at(0)) * 256 + static_cast<unsigned char>(packed.at(1))) % 31, 0);
    const std::string raw = unpack(packed);
    const std::size_t row = static_cast<std::size_t>(width) * 3;
    CHECK_EQUAL(raw.size(), (row + 1) * static_cast<std::size_t>(height));
    std::vector<std::uint8_t> pixels(row * static_cast<std::size_t>(height));
    if (raw.size() != (row + 1) * static_cast<std::size_t>(height)) return pixels;
    for (std::size_t y = 0; y < static_cast<std::size_t>(height); ++y) {
        const int filter = raw[y * (row + 1)];
        for (std::size_t x = 0; x < row; ++x) {
            const int left = x >= 3 ? pixels[y * row + x - 3] : 0;
            const int up = y ? pixels[(y - 1) * row + x] : 0;
            const int corner = y && x >= 3 ? pixels[(y - 1) * row + x - 3] : 0;
            const int p = left + up - corner;
            const int pa = std::abs(p - left), pb = std::abs(p - up), pc = std::abs(p - corner);
            const int guess[] = {0, left, up, (left + up) / 2, pa <= pb && pa <= pc ? left : pb <= pc ? up : corner};
            CHECK(filter >= 0 && filter <= 4);
            pixels[y * row + x] = static_cast<std::uint8_t>(static_cast<unsigned char>(raw[y * (row + 1) + 1 + x]) + guess[filter & 7]);
        }
    }
    return pixels;
}

}  // namespace

TEST(numbers, decimal) {
    const auto good = [](const char* text, double value) {
        const auto result = base::parseDecimal(text);
        if (!result || *result != value) check::report(__FILE__, __LINE__, text);
    };
    good("5", 5);
    good("0.05", 0.05);
    good("-0.25", -0.25);
    good("1e3", 1000);
    good("600", 600);
    good("0.1", 0.1);
    for (const char* text : {"", " ", "5x", "5 ", " 5", "nan", "inf", "-inf", "1e999", "0x10", "1,5", "--1", ".", "e5", "1e", "1.2.3"})
        if (base::parseDecimal(text)) check::report(__FILE__, __LINE__, std::string("accepted: ") + text);
}

TEST(numbers, whole) {
    CHECK(base::parseInteger("0") == 0);
    CHECK(base::parseInteger("-12") == -12);
    CHECK(base::parseInteger("9223372036854775807") == 9223372036854775807LL);
    for (const char* text : {"", "5x", "5.0", " 5", "9223372036854775808", "1e3", "0x10", "+-1"})
        if (base::parseInteger(text)) check::report(__FILE__, __LINE__, std::string("accepted: ") + text);
}

TEST(numbers, as_text) {
    CHECK_EQUAL(base::formatDecimal(1.5, 2), "1.50");
    CHECK_EQUAL(base::formatDecimal(-0.05, 1), "-0.1");
    CHECK_EQUAL(base::formatDecimal(0, 3), "0.000");
    CHECK_EQUAL(base::formatDecimal(1234.5678, 0), "1235");
}

TEST(numbers, language_settings_do_not_matter) {
    // Where such a language is installed, the decimal sign of the C library is a comma now.
    const bool changed = std::setlocale(LC_ALL, "de_DE.UTF-8") || std::setlocale(LC_ALL, "fr_FR.UTF-8");
    CHECK(base::parseDecimal("0.5") == 0.5);
    CHECK_EQUAL(base::formatDecimal(0.5, 1), "0.5");
    if (changed) std::setlocale(LC_ALL, "C");
}

TEST(files, complete_or_not_there) {
    const TemporaryDirectory place;
    const fs::path file = place.path() / "text";
    put(file, "old");
    std::string error;
    {
        base::OutputFile output(file);
        output.write("new text");
        CHECK_EQUAL(contentOf(file), "old");
    }  // not finished: nothing has happened
    CHECK_EQUAL(contentOf(file), "old");
    CHECK_EQUAL(namesIn(place.path()).size(), 1U);
    CHECK(base::writeFile(file, "new text", error));
    CHECK_EQUAL(contentOf(file), "new text");
    CHECK_EQUAL(namesIn(place.path()).size(), 1U);
    CHECK(!base::writeFile(place.path() / "missing" / "text", "x", error));
    CHECK(!error.empty());
    fs::create_directory(place.path() / "directory");
    CHECK(!base::writeFile(place.path() / "directory", "x", error));
}

TEST(files, links_and_devices) {
#if !defined(_WIN32)
    const TemporaryDirectory place;
    std::string error;
    put(place.path() / "target", "old");
    fs::create_symlink("target", place.path() / "link");
    CHECK(base::writeFile(place.path() / "link", "new", error));
    CHECK(fs::is_symlink(place.path() / "link"));
    CHECK_EQUAL(contentOf(place.path() / "target"), "new");
    if (fs::exists("/dev/full")) {
        CHECK(!base::writeFile("/dev/full", "text", error));
        CHECK(!error.empty());
        CHECK(fs::exists("/dev/full"));
    }
#endif
}

TEST(files, reading_has_a_limit) {
    const TemporaryDirectory place;
    std::string error;
    put(place.path() / "a", std::string(100, 'x'));
    CHECK_EQUAL(base::readFile(place.path() / "a", 100, error).value_or("").size(), 100U);
    CHECK(!base::readFile(place.path() / "a", 99, error));
    CHECK(!base::readFile(place.path() / "b", 99, error));
    CHECK(!base::readFile(place.path(), 99, error));
}

TEST(files, damaged_ones_are_kept) {
    const TemporaryDirectory place;
    for (int i = 0; i < 3; ++i) {
        put(place.path() / "a", std::to_string(i));
        const fs::path other = base::setAside(place.path() / "a");
        CHECK(!other.empty());
        CHECK_EQUAL(contentOf(other), std::to_string(i));
        CHECK(!fs::exists(place.path() / "a"));
    }
    CHECK_EQUAL(namesIn(place.path()).size(), 3U);
}

TEST(files, locks) {
    const TemporaryDirectory place;
    base::FileLock first, second;
    CHECK(first.take(place.path() / "lock"));
    CHECK(!second.take(place.path() / "lock"));
    first = base::FileLock{};
    CHECK(second.take(place.path() / "lock"));
    CHECK(second.held() && !first.held());
}

TEST(files, pictures) {
    const TemporaryDirectory place;
    Dice dice(8);
    for (const auto& [width, height] : {std::pair{1, 1}, {7, 3}, {64, 40}, {301, 97}, {900, 50}}) {
        std::vector<std::uint8_t> pixels(static_cast<std::size_t>(width * height * 3));
        const int kind = dice.below(3);
        for (std::size_t i = 0; i < pixels.size(); ++i) {
            const int x = static_cast<int>(i / 3) % width, y = static_cast<int>(i / 3) / width;
            pixels[i] = static_cast<std::uint8_t>(kind == 0 || y % 9 == 0 ? dice.below(256) : kind == 1 ? (x * 3 + y) / 4 : (x / 20 + y / 10) % 2 * 200);
        }
        for (const bool png : {true, false}) {
            const fs::path path = place.path() / "picture";
            base::OutputFile file(path);
            base::ImageWriter writer(file, png ? base::ImageFormat::Png : base::ImageFormat::Ppm, width, height);
            for (int y = 0; y < height;) {
                const int rows = std::min(height - y, 1 + dice.below(20));
                writer.rows(pixels.data() + y * width * 3, rows);
                y += rows;
            }
            writer.finish();
            std::string error;
            CHECK(file.commit(error));
            const std::string data = contentOf(path);
            if (png) {
                CHECK(decode(data, width, height) == pixels);
            } else {
                const std::string head = "P6\n" + std::to_string(width) + " " + std::to_string(height) + "\n255\n";
                CHECK_EQUAL(data.substr(0, head.size()), head);
                CHECK(data.substr(head.size()) == std::string(pixels.begin(), pixels.end()));
            }
        }
    }
    CHECK_EQUAL(base::crc32("123456789"), 0xcbf43926U);
}

TEST(storage, settings) {
    const TemporaryDirectory place;
    play::Storage storage(place.path() / "c" / "chess-3d", place.path() / "s", place.path());
    std::string notice;
    CHECK_EQUAL(storage.loadSettings(notice).level, 5);
    play::Settings settings;
    settings.level = 8;
    settings.showMoves = false;
    settings.width = 700;
    storage.saveSettings(settings, notice);
    CHECK_EQUAL(notice, "");
    const play::Settings copy = storage.loadSettings(notice);
    CHECK(copy.level == 8 && !copy.showMoves && copy.width == 700 && copy.height == 720);
    CHECK_EQUAL(notice, "");
    for (const std::string& damaged : {std::string("nonsense"), std::string("chess-3d settings 1\nlevel=11\n"), std::string("chess-3d settings 1\nlevel\n"),
                                       std::string("chess-3d settings 1\nwidth=1e9\n"), std::string(), std::string(5000, 'x')}) {
        notice.clear();
        put(place.path() / "c" / "chess-3d" / "settings", damaged);
        CHECK_EQUAL(storage.loadSettings(notice).level, 5);
        CHECK(notice.find("damaged") != std::string::npos);
        CHECK(!fs::exists(place.path() / "c" / "chess-3d" / "settings"));
    }
    CHECK_EQUAL(namesIn(place.path() / "c" / "chess-3d").size(), 6U);
}

TEST(storage, running_games) {
    const TemporaryDirectory place;
    const fs::path state = place.path() / "state";
    std::string notice;
    chess::Game game, other;
    playAll(game, "e4 e5");
    playAll(other, "d4 d5 c4");
    {
        play::Storage storage({}, state, {});
        CHECK(!storage.takeRunningGame(notice));
        storage.keepRunningGame(game, notice);
    }
    {
        // Two copies at the same time do not get the same game and do not overwrite each other.
        play::Storage first({}, state, {}), second({}, state, {});
        const auto taken = first.takeRunningGame(notice);
        CHECK(taken && taken->position() == game.position());
        CHECK(!second.takeRunningGame(notice));
        second.keepRunningGame(other, notice);
        first.keepRunningGame(game, notice);
        CHECK_EQUAL(namesIn(state).size(), 4U);  // two games, two locks
        play::Storage third({}, state, {});
        CHECK(!third.takeRunningGame(notice));
        first.dropRunningGame();
    }
    {
        play::Storage storage({}, state, {});
        const auto taken = storage.takeRunningGame(notice);
        CHECK(taken && taken->position() == other.position());
        // "Later" leaves it for the next time.
        storage.releaseRunningGame();
        CHECK(play::Storage({}, state, {}).takeRunningGame(notice).has_value());
    }
    CHECK_EQUAL(notice, "");
}

TEST(storage, a_lost_place_is_not_written) {
    // The first file is damaged, the second belongs to another copy. After that no place is taken, and the game gets a new one.
    const TemporaryDirectory place;
    chess::Game game;
    playAll(game, "e4");
    std::string notice;
    play::Storage other({}, place.path(), {});
    put(place.path() / "game-1.pgn", "x");
    other.keepRunningGame(game, notice);
    CHECK(fs::exists(place.path() / "game-2.pgn"));
    fs::last_write_time(place.path() / "game-2.pgn", fs::last_write_time(place.path() / "game-1.pgn") - std::chrono::hours(1));
    play::Storage storage({}, place.path(), {});
    CHECK(!storage.takeRunningGame(notice));
    storage.keepRunningGame(game, notice);
    CHECK(!play::Storage({}, place.path(), {}).takeRunningGame(notice));  // both games are in use
}

TEST(storage, damaged_running_game) {
    const TemporaryDirectory place;
    put(place.path() / "game-1.pgn", "1. e4 e5 2. Ke4");
    play::Storage storage({}, place.path(), {});
    std::string notice;
    CHECK(!storage.takeRunningGame(notice));
    CHECK(notice.find("move 2 (White)") != std::string::npos);
    CHECK(!fs::exists(place.path() / "game-1.pgn"));
    bool kept = false;
    for (const std::string& name : namesIn(place.path())) kept = kept || contentOf(place.path() / name) == "1. e4 e5 2. Ke4";
    CHECK(kept);
}

TEST(storage, copies_never_overwrite) {
    const TemporaryDirectory place;
    play::Storage storage({}, {}, place.path());
    chess::Game game;
    playAll(game, "e4");
    std::string notice;
    const std::string first = storage.saveCopy(game, notice);
    const std::string second = storage.saveCopy(game, notice);
    CHECK(first != second);
    CHECK_EQUAL(fs::path(first).parent_path().string(), place.path().string());
    CHECK_EQUAL(fs::path(second).filename().string(), "chess-3d-" + base::today() + "-2.pgn");
    CHECK_EQUAL(contentOf(first), contentOf(second));
    CHECK_EQUAL(storage.gameFiles().size(), 2U);
    std::string error;
    CHECK(play::Storage::openGame(first, error)->position() == game.position());
}

TEST(storage, saves_to_the_other_place_at_the_very_first_start) {
    const TemporaryDirectory place;
    const play::Storage storage({}, place.path() / "not" / "yet", place.path() / "missing");
    std::string notice;
    const std::string path = storage.saveCopy({}, notice);
    CHECK_EQUAL(notice, "");
    CHECK_EQUAL(fs::path(path).parent_path().string(), (place.path() / "not" / "yet").string());
}

TEST(storage, places_that_cannot_be_written_are_reported_once) {
    const TemporaryDirectory place;
    put(place.path() / "file", "");
    play::Storage storage(place.path() / "file" / "c", place.path() / "file" / "s", place.path() / "missing");
    chess::Game game;
    std::string notice;
    storage.keepRunningGame(game, notice);
    CHECK(notice.find("cannot be made") != std::string::npos);
    notice.clear();
    storage.keepRunningGame(game, notice);
    storage.saveSettings({}, notice);
    CHECK_EQUAL(notice, "");
    CHECK_EQUAL(storage.saveCopy(game, notice), "");
    CHECK(notice.find("not saved") != std::string::npos);
    CHECK(storage.gameFiles().empty());
}

TEST(storage, open_refuses) {
    const TemporaryDirectory place;
    std::string error;
    const auto refused = [&](const fs::path& path, const char* reason) {
        CHECK(!play::Storage::openGame(path, error));
        if (error.find(reason) == std::string::npos) check::report(__FILE__, __LINE__, error);
    };
    refused(place.path(), "directory");
    refused(place.path() / "missing", "");
    CHECK(!error.empty());
    put(place.path() / "empty", "");
    refused(place.path() / "empty", "no game");
    put(place.path() / "large", "");
    fs::resize_file(place.path() / "large", play::Storage::maximumGameFile + 1);
    refused(place.path() / "large", "larger than 16 MB");
    put(place.path() / "two", "1. e4 * 1. d4 d5 *");
    CHECK_EQUAL(play::Storage::openGame(place.path() / "two", error)->plyCount(), 2);
}
