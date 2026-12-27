#include "keeper.h"
#include "safe_file.h"

#include <gtest/gtest.h>

#include <cstdlib>
#include <fstream>
#include <sstream>
#include <thread>

#ifndef _WIN32
#include <csignal>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

using namespace snake;
namespace fs = std::filesystem;

namespace {

/// A directory of its own for every test.
class Files : public testing::Test {
protected:
    void SetUp() override
    {
        const auto* test = testing::UnitTest::GetInstance()->current_test_info();
        directory = fs::temp_directory_path()
                    / (std::string("snake-") + test->name() + "-" + std::to_string(std::rand()) + "-"
                       + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        fs::create_directories(directory);
    }
    void TearDown() override
    {
        std::error_code error;
        fs::permissions(directory, fs::perms::owner_all, error);
        fs::remove_all(directory, error);
    }

    static void write(const fs::path& path, const std::string& text)
    {
        std::ofstream(path, std::ios::binary) << text;
    }
    static std::string text_of(const fs::path& path)
    {
        std::ifstream file(path, std::ios::binary);
        std::ostringstream text;
        text << file.rdbuf();
        return text.str();
    }

    fs::path directory;
    std::string problem;
};

Record record(long long points, const std::string& name, const std::string& date = "2026-12-27T10:00:00Z")
{
    return {points, static_cast<int>(4 + points / 10), "40x40 normal deadly", date, name};
}

const std::string good_board = "snake leaderboard 1\n"
                               "120\t16\t40x40 normal deadly\t2026-12-27T10:00:00Z\tmira\n"
                               "50\t9\t20x20 25/s open\t2026-12-26T10:00:00Z\tJ\xC3\xBCrgen M\n";

} // namespace

TEST(Leaderboard, TenBestInOrder)
{
    Leaderboard board;
    EXPECT_EQ(board.best_points(), 0);
    EXPECT_EQ(board.insert(record(50, "b", "2026-02-01T00:00:00Z")), 0u);
    EXPECT_EQ(board.insert(record(50, "c", "2026-03-01T00:00:00Z")), 1u) << "equal results in the order of their date";
    EXPECT_EQ(board.insert(record(50, "a", "2026-01-01T00:00:00Z")), 0u);
    for (int i = 0; i < 7; ++i)
        EXPECT_EQ(board.insert(record(60 + 10 * i, "d")), 0u);
    EXPECT_EQ(board.records().size(), 10u);
    EXPECT_EQ(board.insert(record(40, "e")), std::nullopt);
    EXPECT_EQ(board.insert(record(55, "f")), 7u);
    EXPECT_EQ(board.records().size(), 10u);
    EXPECT_EQ(board.records().back().name, "b");
    EXPECT_EQ(board.best_points(), 120);
}

TEST(Leaderboard, TextAndBack)
{
    const auto board = Leaderboard::from_text(good_board);
    ASSERT_TRUE(board);
    ASSERT_EQ(board->records().size(), 2u);
    EXPECT_EQ(board->records()[1].name, "J\xC3\xBCrgen M");
    EXPECT_EQ(board->records()[1].length, 9);
    EXPECT_EQ(board->to_text(), good_board);
    EXPECT_TRUE(Leaderboard::from_text(Leaderboard().to_text()));

    for (const std::string damaged : {
             "", "x", "snake leaderboard 2\n", "snake leaderboard 1", "snake leaderboard 1\n\n",
             "snake leaderboard 1\n120\t16\t40x40\t2026-12-27T10:00:00Z\tmira", // cut off
             "snake leaderboard 1\n120\t16\t40x40\t2026-12-27T10:00:00Z\n",
             "snake leaderboard 1\n-120\t16\t40x40\t2026-12-27T10:00:00Z\tmira\n",
             "snake leaderboard 1\n120\t1600000\t40x40\t2026-12-27T10:00:00Z\tmira\n",
             "snake leaderboard 1\n99999999999999999999999999\t16\t40x40\t2026-12-27T10:00:00Z\tmira\n",
             "snake leaderboard 1\n120\t16\t40x40\t2026-12-27\tmira\n",
             "snake leaderboard 1\n120\t16\t\t2026-12-27T10:00:00Z\tmira\n",
             "snake leaderboard 1\n120\t16\t40x40\t2026-12-27T10:00:00Z\tmi\033ra\n"})
        EXPECT_FALSE(Leaderboard::from_text(damaged)) << damaged;
}

TEST(Leaderboard, Names)
{
    EXPECT_EQ(clean_name("mira"), "mira");
    EXPECT_EQ(clean_name(" a\tb \n"), "ab");
    EXPECT_EQ(clean_name(""), "player");
    EXPECT_EQ(clean_name("\033\a"), "player");
    EXPECT_EQ(clean_name("\xFFJ\xC3\xBCrgen\xC3"), "J\xC3\xBCrgen");
    EXPECT_EQ(clean_name("\xE2\x80\xAEx\xC2\x9B\xED\xA0\x80\xC0\x80\xF8"), "x");
    EXPECT_EQ(clean_name(std::string(50, 'x')), std::string(32, 'x'));
    EXPECT_EQ(date_now().size(), 20u);
}

TEST(SettingsText, AndBack)
{
    for (const Speed speed : {Speed::slow, Speed::normal, Speed::fast, Speed::rising})
        for (const Size size : {Size::small, Size::normal, Size::large})
            for (const bool open : {false, true}) {
                const Settings settings{speed, size, open, !open};
                const auto back = settings_from_text(to_text(settings));
                ASSERT_TRUE(back);
                EXPECT_TRUE(*back == settings);
            }
    for (const std::string damaged :
         {"", "speed=slow\n", "snake settings 1\nspeed=quick\n", "snake settings 1\nspeed\n", "snake settings 1\ncolour=red\n",
          "snake settings 1\nsound=1\n", "snake settings 1\nedges=\n"})
        EXPECT_FALSE(settings_from_text(damaged)) << damaged;
}

TEST(GameSettings, SpeedAndField)
{
    GameSettings settings;
    EXPECT_EQ(settings.playing_field().width, 40);
    EXPECT_EQ(settings.speed(4), settings.speed(400));
    EXPECT_EQ(settings.description(), "40x40 normal deadly");
    settings.chosen.speed = Speed::rising;
    EXPECT_GT(settings.speed(20), settings.speed(4));
    EXPECT_GT(settings.speed(40), settings.speed(20));
    EXPECT_EQ(settings.speed(40000), 24);
    settings.chosen.open_edges = true;
    Field field;
    field.width = 9;
    field.height = 8;
    settings.field = field;
    settings.steps_per_second = 7;
    EXPECT_EQ(settings.speed(100), 7);
    EXPECT_TRUE(settings.playing_field().open_edges);
    EXPECT_EQ(settings.description(), "9x8 7/s open");
}

TEST_F(Files, WriteAndRead)
{
    const fs::path path = directory / "new" / "deep" / "file";
    EXPECT_FALSE(read_file(path, problem));
    EXPECT_EQ(problem, "");
    ASSERT_TRUE(replace_file(path, "one\n", problem)) << problem;
    ASSERT_TRUE(replace_file(path, "two\n", problem)) << problem;
    EXPECT_EQ(read_file(path, problem), "two\n");
    EXPECT_EQ(std::distance(fs::directory_iterator(path.parent_path()), {}), 1) << "nothing else stays behind";

    write(directory / "huge", std::string(1024 * 1024 + 1, 'x'));
    EXPECT_FALSE(read_file(directory / "huge", problem));
    EXPECT_NE(problem.find("too large"), std::string::npos);
    EXPECT_FALSE(read_file(directory, problem));
    EXPECT_NE(problem, "");
    EXPECT_FALSE(replace_file(directory / "new", "x", problem));
    EXPECT_NE(problem.find("not a regular file"), std::string::npos);
    EXPECT_FALSE(replace_file(directory / "huge" / "file", "x", problem));
    EXPECT_NE(problem, "");
}

TEST_F(Files, DamagedFilesAreSetAside)
{
    for (int round = 0; round < 2; ++round) {
        write(directory / "leaderboard", "snake leaderboard 1\nrubbish\n");
        write(directory / "settings", "rubbish");
        Keeper keeper(directory);
        EXPECT_TRUE(keeper.leaderboard().records().empty());
        EXPECT_TRUE(keeper.settings() == Settings());
        const std::vector<std::string> messages = keeper.take_messages();
        ASSERT_EQ(messages.size(), 2u);
        EXPECT_NE(messages[1].find("is damaged; it was renamed to leaderboard.damaged"), std::string::npos) << messages[1];
        EXPECT_FALSE(fs::exists(directory / "leaderboard"));
        EXPECT_EQ(keeper.failures(), 0);
        EXPECT_EQ(keeper.add(record(10, "a")), 0u);
    }
    EXPECT_EQ(text_of(directory / "leaderboard.damaged"), "snake leaderboard 1\nrubbish\n");
    EXPECT_TRUE(fs::exists(directory / "leaderboard.damaged-2"));
    EXPECT_TRUE(fs::exists(directory / "settings.damaged-2"));
    EXPECT_EQ(Keeper(directory).leaderboard().records().size(), 1u);
}

#ifndef _WIN32

TEST_F(Files, AFileThatAnotherGameRepairsStays)
{
    write(directory / "leaderboard", "rubbish");
    int ends[2];
    ASSERT_EQ(pipe(ends), 0);
    const pid_t other = fork();
    ASSERT_GE(other, 0);
    if (other == 0) { // the other game: it already has the lock and stores a good list a little later
        const auto lock = FileLock::take(directory / "leaderboard", problem);
        Leaderboard board;
        board.insert(record(70, "other"));
        const bool told = lock && ::write(ends[1], "x", 1) == 1;
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
        _exit(told && replace_file(directory / "leaderboard", board.to_text(), problem) ? 0 : 1);
    }
    close(ends[1]);
    char byte;
    EXPECT_EQ(::read(ends[0], &byte, 1), 1);
    close(ends[0]);
    Keeper keeper(directory);
    int status = -1;
    EXPECT_EQ(waitpid(other, &status, 0), other);
    EXPECT_EQ(status, 0);
    EXPECT_EQ(keeper.leaderboard().records().size(), 1u);
    EXPECT_TRUE(keeper.take_messages().empty());
    EXPECT_FALSE(fs::exists(directory / "leaderboard.damaged"));
}

#endif

TEST_F(Files, KeeperRemembers)
{
    {
        Keeper keeper(directory / "snake");
        keeper.store({Speed::fast, Size::small, true, false});
        EXPECT_EQ(keeper.add(record(30, "a")), 0u);
        EXPECT_EQ(keeper.add(record(20, "b")), 1u);
        EXPECT_TRUE(keeper.take_messages().empty());
    }
    Keeper keeper(directory / "snake");
    EXPECT_TRUE(keeper.settings() == (Settings{Speed::fast, Size::small, true, false}));
    EXPECT_EQ(keeper.leaderboard().records().size(), 2u);

    Keeper other(directory / "snake"); // a second game that runs at the same time
    other.add(record(25, "c"));
    keeper.add(record(15, "d"));
    EXPECT_EQ(keeper.leaderboard().records().size(), 4u);
    EXPECT_EQ(Keeper(directory / "snake").leaderboard().records().size(), 4u);

    Keeper memory(std::nullopt);
    EXPECT_EQ(memory.add(record(1, "a")), 0u);
    memory.store(Settings());
    EXPECT_EQ(memory.failures(), 0);
}

TEST_F(Files, ManyWritersAtTheSameTime)
{
    // Locks belong to processes, so this needs real ones.
#ifndef _WIN32
    const int writers = 20;
    for (int i = 0; i < writers; ++i) {
        if (fork() == 0) {
            Keeper keeper(directory);
            keeper.add(record(10 * (i + 1), "player " + std::to_string(i)));
            _exit(keeper.failures());
        }
    }
    for (int i = 0; i < writers; ++i) {
        int status = -1;
        wait(&status);
        EXPECT_EQ(status, 0);
    }
    const Keeper keeper(directory);
    const std::vector<Record>& records = keeper.leaderboard().records();
    ASSERT_EQ(records.size(), 10u);
    for (std::size_t i = 0; i < records.size(); ++i)
        EXPECT_EQ(records[i].points, 200 - 10 * static_cast<long long>(i));
#endif
}

#ifndef _WIN32

TEST_F(Files, TroubleNeverRemovesTheList)
{
    write(directory / "leaderboard", good_board);
    // The full disk: a file cannot grow beyond ten bytes. In a child, because the limit cannot be taken back.
    int status = -1;
    if (fork() == 0) {
        Keeper keeper(directory);
        const rlimit limit = {10, 10};
        std::signal(SIGXFSZ, SIG_IGN);
        setrlimit(RLIMIT_FSIZE, &limit);
        const auto place = keeper.add(record(500, "new"));
        _exit(place == 0u && keeper.failures() == 1 && keeper.leaderboard().records().size() == 3 ? 0 : 1);
    }
    wait(&status);
    EXPECT_EQ(status, 0);
    EXPECT_EQ(text_of(directory / "leaderboard"), good_board);

    // A directory where nothing can be written, and a list that cannot be read. Root may do both, so it becomes nobody.
    fs::permissions(directory, fs::perms(0555));
    if (fork() == 0) {
        if (chdir(directory.c_str()) != 0 || (geteuid() == 0 && setuid(65534) != 0))
            _exit(2);
        Keeper keeper(fs::path("."));
        const auto place = keeper.add(record(500, "new"));
        _exit(place == 0u && keeper.failures() == 1 && !keeper.take_messages().empty() ? 0 : 1);
    }
    wait(&status);
    EXPECT_EQ(status, 0);
    fs::permissions(directory, fs::perms(0777));
    fs::permissions(directory / "leaderboard", fs::perms::none);
    fs::remove(directory / "leaderboard.lock"); // so that everything except reading works
    if (fork() == 0) {
        if (chdir(directory.c_str()) != 0 || (geteuid() == 0 && setuid(65534) != 0))
            _exit(2);
        Keeper keeper(fs::path("."));
        keeper.add(record(500, "new"));
        std::string message;
        for (const std::string& one : keeper.take_messages())
            message += one;
        _exit(keeper.failures() == 1 && message.find("not written either") != std::string::npos ? 0 : 1);
    }
    wait(&status);
    EXPECT_EQ(status, 0);
    fs::permissions(directory / "leaderboard", fs::perms(0600));
    EXPECT_EQ(text_of(directory / "leaderboard"), good_board);
}

TEST_F(Files, LinksAndPipes)
{
    write(directory / "treasure", "gold");
    fs::create_directory(directory / "shared");
    ASSERT_EQ(chmod((directory / "shared").c_str(), 01777), 0);
    fs::create_symlink(directory / "treasure", directory / "shared" / "file");
    EXPECT_FALSE(replace_file(directory / "shared" / "file", "x", problem));
    EXPECT_NE(problem.find("not followed"), std::string::npos);
    EXPECT_FALSE(read_file(directory / "shared" / "file", problem));
    EXPECT_FALSE(FileLock::take(directory / "shared" / "file", problem));
    fs::create_symlink(directory / "treasure", directory / "shared" / "list.lock");
    EXPECT_FALSE(FileLock::take(directory / "shared" / "list", problem));
    EXPECT_EQ(text_of(directory / "treasure"), "gold");
    // The same for a directory on the way.
    fs::create_directory(directory / "vault");
    fs::create_directory_symlink(directory / "vault", directory / "shared" / "snake");
    EXPECT_FALSE(replace_file(directory / "shared" / "snake" / "file", "x", problem));
    EXPECT_NE(problem.find("shared/snake is a link"), std::string::npos) << problem;
    EXPECT_FALSE(FileLock::take(directory / "shared" / "snake" / "deeper" / "file", problem));
    EXPECT_TRUE(fs::is_empty(directory / "vault"));

    fs::create_directory(directory / "private");
    fs::create_directory_symlink("../vault", directory / "private" / "folder");
    EXPECT_TRUE(replace_file(directory / "private" / "folder" / "file", "x", problem)) << problem;
    EXPECT_EQ(text_of(directory / "vault" / "file"), "x");
    fs::create_symlink("../treasure", directory / "private" / "file");
    EXPECT_TRUE(replace_file(directory / "private" / "file", "silver", problem)) << problem;
    EXPECT_TRUE(fs::is_symlink(directory / "private" / "file"));
    EXPECT_EQ(text_of(directory / "treasure"), "silver");
    fs::create_symlink("nowhere", directory / "private" / "broken");
    EXPECT_FALSE(replace_file(directory / "private" / "broken", "x", problem));

    ASSERT_EQ(mkfifo((directory / "pipe").c_str(), 0600), 0);
    EXPECT_FALSE(read_file(directory / "pipe", problem)) << "must not wait for a writer";
    EXPECT_NE(problem.find("not a regular file"), std::string::npos);
}

TEST(DataDirectory, FollowsTheStandard)
{
    setenv("XDG_DATA_HOME", "/data", 1);
    setenv("HOME", "/home/mira", 1);
    EXPECT_EQ(data_directory(), fs::path("/data/snake"));
    setenv("XDG_DATA_HOME", "relative", 1);
    EXPECT_EQ(data_directory(), fs::path("/home/mira/.local/share/snake"));
    unsetenv("XDG_DATA_HOME");
    EXPECT_EQ(data_directory(), fs::path("/home/mira/.local/share/snake"));
}

#endif
