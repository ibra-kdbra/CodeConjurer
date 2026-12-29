// Maps: reading, writing, wrong files, a disk that is full.
#include <sys/resource.h>
#include <sys/stat.h>
#include <unistd.h>

#include <clocale>
#include <csignal>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <locale>
#include <random>
#include <sstream>

#include "check.hpp"
#include "muster/map.hpp"

using namespace muster;

namespace {

World readText(const std::string& text) {
    std::istringstream in(text);
    return readMap(in, "test.map");
}
// The message, or "" if the text is a correct map.
std::string errorIn(const std::string& text) {
    try {
        readText(text);
    } catch (const FileError& error) {
        return error.what();
    }
    return "";
}

// An own empty folder that goes away at the end.
class Folder {
public:
    Folder() {
        std::string name = (std::filesystem::temp_directory_path() / "muster-XXXXXX").string();
        if (!::mkdtemp(name.data())) throw std::runtime_error("no folder for the test");
        path_ = name;
    }
    ~Folder() { std::filesystem::remove_all(path_); }
    std::string operator/(const std::string& name) const { return (path_ / name).string(); }
    std::size_t files() const { return static_cast<std::size_t>(std::distance(std::filesystem::directory_iterator(path_), {})); }

private:
    std::filesystem::path path_;
};

std::string contentOf(const std::string& path) {
    std::ifstream in(path);
    return {std::istreambuf_iterator<char>(in), {}};
}

const char* const example =
    "# a comment\r\n"
    "world 1000 800  # another one\r\n"
    "\n"
    "wall 480 0 40 600\n"
    "\t unit   100 500 \n"
    "unit 200 500 size 30 speed 120\n"
    "unit 300.25 500.5 colour 3060ff kind 4";

}  // namespace

TEST(reads_a_map) {
    const World world = readText(example);
    CHECK_EQUAL(world.width(), 1000.0);
    CHECK_EQUAL(world.height(), 800.0);
    CHECK_EQUAL(world.walls().size(), std::size_t{1});
    CHECK((world.walls()[0].area == Rect{480, 0, 520, 600}));
    CHECK_EQUAL(world.unitCount(), std::size_t{3});
    CHECK(world.unit(1)->spec == UnitSpec{});
    CHECK((world.unit(2)->spec == UnitSpec{.size = 30, .speed = 120}));
    CHECK((world.unit(3)->position == Point{300.25, 500.5}));
    CHECK((world.unit(3)->spec == UnitSpec{.colour = 0x3060ff, .kind = 4}));
    const World empty = readText("");
    CHECK_EQUAL(empty.width(), 1000.0);
    CHECK_EQUAL(empty.unitCount(), std::size_t{0});
}

TEST(writes_what_it_reads) {
    std::mt19937 random(5);
    for (int scene = 0; scene < 50; ++scene) {
        const auto upTo = [&](double limit) { return static_cast<double>(random()) / 4294967296.0 * limit; };
        World world(100 + upTo(3000), 100 + upTo(3000));
        for (int i = 0; i < 5; ++i) {
            const double x = upTo(world.width() - 20);
            const double y = upTo(world.height() - 20);
            world.addWall({x, y, x + 1 + upTo(world.width() - x - 1), y + 1 + upTo(10)});
        }
        for (int i = 0; i < 30; ++i)
            world.addUnitNear({upTo(world.width()), upTo(world.height())}, {.size = 8 + upTo(90), .speed = 1 + upTo(4999), .colour = static_cast<std::uint32_t>(random() & 0xFFFFFF), .kind = static_cast<int>(random() % 5)});
        const std::string text = writeMap(world);
        const World again = readText(text);
        CHECK_EQUAL(writeMap(again), text);
        CHECK_EQUAL(again.unitCount(), world.unitCount());
        const auto a = world.units();
        const auto b = again.units();
        for (std::size_t i = 0; i < a.size() && i < b.size(); ++i) CHECK(a[i].position == b[i].position && a[i].spec == b[i].spec);
        // In the middle of a movement the map still can be read again.
        world.go(world.unitIds(), {upTo(1000), upTo(1000)});
        for (int i = 0; i < 20; ++i) world.step();
        CHECK_EQUAL(errorIn(writeMap(world)), std::string());
    }
}

TEST(wrong_lines) {
    const auto isWrong = [](const std::string& text, const std::string& start) {
        const std::string error = errorIn(text);
        if (error.rfind(start, 0) != 0) NOTE_FAILURE("'" + text + "' gives '" + error + "'");
    };
    isWrong("tree 5 5", "test.map:1: ");
    isWrong("\n\n# x\nUnit 5 5", "test.map:4: ");
    isWrong("world 1000", "test.map:1: ");
    isWrong("world 1000 1000 5", "test.map:1: ");
    isWrong("world 99 1000", "test.map:1: ");
    isWrong("world 1000 20001", "test.map:1: ");
    isWrong("world 1000 1000\nworld 1000 1000", "test.map:2: ");
    isWrong("unit 500 500\nworld 1000 1000", "test.map:2: ");
    isWrong("unit 500", "test.map:1: ");
    isWrong("unit 500 500 500", "test.map:1: ");
    isWrong("unit 500 500 size", "test.map:1: ");
    isWrong("unit 500 500 size 7", "test.map:1: ");
    isWrong("unit 500 500 size 30 size 30", "test.map:1: ");
    isWrong("unit 500 500 speed 0", "test.map:1: ");
    isWrong("unit 500 500 speed 5000.1", "test.map:1: ");
    isWrong("unit 500 500 colour 12345g", "test.map:1: ");
    isWrong("unit 500 500 colour 1234567", "test.map:1: ");
    isWrong("unit 500 500 kind -1", "test.map:1: ");
    isWrong("unit 500 500 weight 3", "test.map:1: ");
    isWrong("unit nan 500", "test.map:1: ");
    isWrong("unit inf 500", "test.map:1: ");
    isWrong("unit 1e999 500", "test.map:1: ");
    isWrong("unit 5e2x 500", "test.map:1: ");
    isWrong("unit 500,5 500", "test.map:1: ");
    isWrong("unit 24 500", "test.map:1: ");
    isWrong("unit 500 500\nunit 549 500", "test.map:2: ");
    isWrong("wall 0 0 500 500\nunit 400 400", "test.map:2: ");
    isWrong("unit 400 400\nwall 0 0 500 500", "test.map:2: ");
    isWrong("wall 0 0 1001 10", "test.map:1: ");
    isWrong("wall -1 0 10 10", "test.map:1: ");
    isWrong("wall 0 0 0 10", "test.map:1: ");
    isWrong("wall 0 0 10", "test.map:1: ");
    isWrong(std::string("unit 500 500\0", 13), "test.map:1: ");
    isWrong(std::string(5000, 'x'), "test.map:1: ");
    CHECK_EQUAL(errorIn("unit 500 500\nunit 550 500"), std::string());  // edge to edge
    CHECK_EQUAL(errorIn("wall 0 0 475 1000\nunit 500 500"), std::string());
}

TEST(too_much) {
    std::string many = "world 20000 20000\n";
    for (int i = 0; i < 2001; ++i) many += "unit " + std::to_string(100 + 10 * (i % 1000)) + " " + std::to_string(100 + 10 * (i / 1000)) + " size 8\n";
    CHECK_EQUAL(errorIn(many).substr(0, 14), std::string("test.map:2002:"));
    many = "world 20000 20000\n";
    for (int i = 0; i < 2001; ++i) many += "wall " + std::to_string(i) + " 0 1 1\n";
    CHECK_EQUAL(errorIn(many).substr(0, 14), std::string("test.map:2002:"));
}

// Whatever is in the file: it is a map or there is a message with a line. A map that could be read can be used.
TEST(damaged_files) {
    std::mt19937 random(1);
    int readable = 0;
    for (int file = 0; file < 1000; ++file) {
        std::string text = example;
        for (unsigned i = random() % 6 + 1; i > 0; --i) {
            const std::size_t at = random() % (text.size() + 1);
            const unsigned what = random() % 5;
            if (what == 0) text.resize(at);
            else if (what == 1) text.insert(at, 1, static_cast<char>(random() % 256));
            else if (what == 2 && at < text.size()) text[at] = static_cast<char>(random() % 256);
            else if (what == 3) text.erase(at, random() % 5);
            else text.insert(at, text.substr(random() % (text.size() + 1), random() % 20));
        }
        try {
            World world = readText(text);
            ++readable;
            world.go(world.unitIds(), {900, 100});
            for (int i = 0; i < 100; ++i) world.step();
            CHECK_EQUAL(errorIn(writeMap(world)), std::string());
        } catch (const FileError& error) {
            CHECK(std::string(error.what()).rfind("test.map:", 0) == 0);
        }
    }
    std::printf("       %d of 1000 damaged files could still be read\n", readable);
    CHECK(readable > 20 && readable < 900);
}

TEST(saving) {
    const Folder folder;
    World world = readText(example);
    const std::string file = folder / "a.map";
    CHECK(!saveMap(world, file));
    CHECK_EQUAL(contentOf(file), writeMap(world));
    CHECK_EQUAL(writeMap(readMapFile(file)), writeMap(world));
    ::chmod(file.c_str(), 0600);
    world.removeUnit(1);
    CHECK(!saveMap(world, file));
    CHECK_EQUAL(contentOf(file), writeMap(world));
    struct stat info {};
    ::stat(file.c_str(), &info);
    CHECK_EQUAL(info.st_mode & 0777, 0600U);
    CHECK_EQUAL(folder.files(), std::size_t{1});

    std::filesystem::create_symlink("a.map", folder / "link.map");
    world.removeUnit(2);
    CHECK(!saveMap(world, folder / "link.map"));
    CHECK(std::filesystem::is_symlink(folder / "link.map"));
    CHECK_EQUAL(contentOf(file), writeMap(world));
}

TEST(saving_goes_wrong) {
    const Folder folder;
    const World world = readText(example);
    const std::string file = folder / "a.map";
    CHECK(!saveMap(world, file));
    const std::string old = contentOf(file);
    World larger = readText(example);
    for (int i = 0; i < 100; ++i) larger.addUnitNear({500, 700});

    // The limit for the size of files does the same as a full disk: a part is written, then there is an error.
    std::signal(SIGXFSZ, SIG_IGN);
    rlimit before{};
    ::getrlimit(RLIMIT_FSIZE, &before);
    rlimit small = before;
    small.rlim_cur = 512;
    ::setrlimit(RLIMIT_FSIZE, &small);
    const auto error = saveMap(larger, file);
    ::setrlimit(RLIMIT_FSIZE, &before);
    CHECK(error && error->find(file) != std::string::npos);
    CHECK_EQUAL(contentOf(file), old);
    CHECK_EQUAL(folder.files(), std::size_t{1});

    CHECK(saveMap(world, folder / "missing/a.map").has_value());
    CHECK(saveMap(world, "/dev/full").has_value());
    CHECK(saveMap(world, folder / ".").has_value());
    if (::geteuid() != 0) {  // for root no folder is read-only
        ::chmod((folder / "").c_str(), 0555);
        CHECK(saveMap(world, file).has_value());
        ::chmod((folder / "").c_str(), 0755);
    }
    CHECK(saveMap(world, "/proc/a.map").has_value());
    CHECK_EQUAL(contentOf(file), old);
}

TEST(unreadable_files) {
    const auto fails = [](const std::string& path) {
        try {
            readMapFile(path);
        } catch (const FileError& error) {
            return std::string(error.what()).find(path) != std::string::npos;
        }
        return false;
    };
    CHECK(fails("/no/such/file.map"));
    CHECK(fails("/"));
    CHECK(fails("/dev/zero"));  // endless, without a line
}

// Numbers have a decimal point, whatever the language of the computer.
TEST(decimal_comma) {
    std::string name;
    for (const char* candidate : {"de_DE.UTF-8", "de_DE.utf8", "fr_FR.UTF-8", "ru_RU.UTF-8"})
        if (std::setlocale(LC_ALL, candidate)) name = candidate;
    struct Comma : std::numpunct<char> {
        char do_decimal_point() const override { return ','; }
        char do_thousands_sep() const override { return '.'; }
        std::string do_grouping() const override { return "\3"; }
    };
    const std::locale before = std::locale::global(std::locale(std::locale::classic(), new Comma));
    std::ostringstream probe;
    probe << 1234.5;
    CHECK_EQUAL(probe.str(), std::string("1.234,5"));
    const World world = readText("world 1500 1000\nunit 1200.25 500.5");
    CHECK((world.unit(1)->position == Point{1200.25, 500.5}));
    CHECK_EQUAL(writeMap(world), std::string("world 1500 1000\nunit 1200.25 500.5\n"));
    std::locale::global(before);
    std::setlocale(LC_ALL, "C");
    std::printf("       C library: %s\n", name.empty() ? "no language with a comma is installed, only the C++ library was tested" : name.c_str());
}

TEST(saved_while_a_unit_is_held) {
    World world(1000, 1000);
    const auto held = world.addUnit({100, 100});
    const auto other = world.addUnit({500, 500});
    CHECK(held && other && world.grab(*held));
    world.drag(*held, {800, 800});
    world.go({*other}, {100, 100});  // the old place of the unit in the hand, which hangs elsewhere
    world.drag(*held, {100, 100});
    std::istringstream in(writeMap(world));
    const World again = readMap(in, "saved");
    CHECK_EQUAL(again.unitCount(), std::size_t{2});
}

TEST(wall_at_the_edge_of_a_world_with_fractions) {
    World world(1198.084, 1000.0021);
    CHECK(world.addWall({1180.86, 25.909, 1198.084, 1000.0021}).has_value());
    std::istringstream in(writeMap(world));
    const World again = readMap(in, "saved");
    CHECK_EQUAL(again.walls().size(), std::size_t{1});
}

int main(int argc, char** argv) { return check::main(argc, argv); }
