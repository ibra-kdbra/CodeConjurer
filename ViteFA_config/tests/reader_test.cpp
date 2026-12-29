// The library for applications, with the writing side of the agent in the same process.
#include <gtest/gtest.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <atomic>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <random>
#include <sstream>
#include <thread>

#include "agent/publisher.h"
#include "core/bytes.h"
#include "vitefa/reader.hpp"

namespace vitefa {
namespace {

using std::chrono::milliseconds;

SettingSet make_settings(std::initializer_list<std::tuple<const char*, std::string, ValueType>> list, std::uint64_t revision = 1) {
  SettingSet settings;
  for (const auto& [name, value, type] : list) {
    auto setting = std::make_shared<Setting>();
    setting->name = name;
    setting->value = value;
    setting->type = type;
    setting->revision = revision;
    put_setting(settings, std::move(setting));
  }
  return settings;
}
SettingSet make_settings(const std::string& name, const std::string& value) { return make_settings({{name.c_str(), value, ValueType::string}}); }

class ReaderTest : public ::testing::Test {
 protected:
  void SetUp() override {
    std::string pattern = "/dev/shm/vitefa-test-XXXXXX";
    if (::access("/dev/shm", W_OK) != 0) pattern = (std::filesystem::temp_directory_path() / "vitefa-test-XXXXXX").string();
    ASSERT_NE(::mkdtemp(pattern.data()), nullptr);
    directory = pattern;
    path = directory + "/shm";
    publisher = std::make_unique<Publisher>(path, 0600, "", Clock::system());
  }
  void TearDown() override { std::filesystem::remove_all(directory); }
  void publish(std::uint64_t revision, const SettingSet& settings, std::uint64_t identity = 1) {
    publisher->publish(build_image("shop", {{identity, 77}, revision, revision}, settings, {}));
  }
  std::string directory;
  std::string path;
  std::unique_ptr<Publisher> publisher;
};

TEST_F(ReaderTest, ReadsValuesOfEveryKind) {
  const std::string long_value(5000, 'x');
  publish(9, make_settings({{"empty", "", ValueType::string},
                            {"Key", "upper", ValueType::string},
                            {"key", "lower", ValueType::string},
                            {"k\xc3\xa9y", "accent", ValueType::string},
                            {"list", "[1, 2]", ValueType::list},
                            {"long", long_value, ValueType::string},
                            {"map", "{}", ValueType::map}}));
  const Reader reader = Reader::from_file(path);
  EXPECT_EQ(reader.find("empty")->text, "");
  EXPECT_EQ(reader.find("Key")->text, "upper");
  EXPECT_EQ(reader.find("key")->text, "lower");
  EXPECT_EQ(reader.find("k\xc3\xa9y")->text, "accent");
  EXPECT_EQ(reader.find("long")->text, long_value);
  EXPECT_EQ(reader.find("list")->type, VITEFA_LIST);
  EXPECT_EQ(reader.find("list")->revision, 1U);
  EXPECT_FALSE(reader.find("KEY"));
  EXPECT_FALSE(reader.find(""));
  EXPECT_FALSE(reader.find("zzz"));
  EXPECT_EQ(reader.get("nothing", "default"), "default");
  std::string names;
  reader.snapshot().for_each([&](std::string_view name, const vitefa_value&) { names += std::string(name) + " "; });
  EXPECT_EQ(names, "Key empty key k\xc3\xa9y list long map ");
}

TEST_F(ReaderTest, TypedValues) {
  publish(1, make_settings({{"int", "-42", ValueType::string},
                            {"max", "9223372036854775807", ValueType::string},
                            {"over", "9223372036854775808", ValueType::string},
                            {"plus", "+1", ValueType::string},
                            {"space", " 1", ValueType::string},
                            {"unit", "10s", ValueType::string},
                            {"empty", "", ValueType::string},
                            {"real", "2.5e-3", ValueType::string},
                            {"nan", "nan", ValueType::string},
                            {"huge", "1e999", ValueType::string},
                            {"yes", "true", ValueType::string},
                            {"no", "false", ValueType::string},
                            {"True", "True", ValueType::string}}));
  const Reader reader = Reader::from_file(path);
  vitefa_result result = VITEFA_OK;
  EXPECT_EQ(reader.get_int("int", 7, &result), -42);
  EXPECT_EQ(result, VITEFA_OK);
  EXPECT_EQ(reader.get_int("max", 7), INT64_MAX);
  for (const char* name : {"over", "plus", "space", "unit", "empty", "real", "yes"}) {
    EXPECT_EQ(reader.get_int(name, 7, &result), 7) << name;
    EXPECT_EQ(result, VITEFA_NO_FIT) << name;
  }
  EXPECT_EQ(reader.get_int("missing", 7, &result), 7);
  EXPECT_EQ(result, VITEFA_NOT_FOUND);
  EXPECT_DOUBLE_EQ(reader.get_double("real", 1), 0.0025);
  EXPECT_DOUBLE_EQ(reader.get_double("int", 1), -42);
  for (const char* name : {"nan", "huge", "empty", "unit"}) {
    EXPECT_DOUBLE_EQ(reader.get_double(name, 1.5, &result), 1.5) << name;
    EXPECT_EQ(result, VITEFA_NO_FIT) << name;
  }
  EXPECT_TRUE(reader.get_bool("yes", false));
  EXPECT_FALSE(reader.get_bool("no", true));
  EXPECT_TRUE(reader.get_bool("True", true, &result));
  EXPECT_EQ(result, VITEFA_NO_FIT);
}

TEST_F(ReaderTest, BufferOfTheCaller) {
  publish(1, make_settings("name", "12345"));
  vitefa_reader* reader = nullptr;
  ASSERT_EQ(vitefa_open_file(path.c_str(), &reader), VITEFA_OK);
  char buffer[7];
  vitefa_value value;
  std::memset(buffer, 'z', sizeof buffer);
  EXPECT_EQ(vitefa_get(reader, "name", buffer, 6, &value), VITEFA_OK);
  EXPECT_STREQ(buffer, "12345");
  EXPECT_EQ(buffer[6], 'z');
  EXPECT_EQ(value.length, 5U);
  std::memset(buffer, 'z', sizeof buffer);
  EXPECT_EQ(vitefa_get(reader, "name", buffer, 5, &value), VITEFA_NO_FIT);
  EXPECT_STREQ(buffer, "");
  EXPECT_EQ(buffer[5], 'z');
  EXPECT_EQ(value.length, 5U);
  EXPECT_EQ(vitefa_get(reader, "name", nullptr, 0, &value), VITEFA_NO_FIT);  // asks for the length only
  EXPECT_EQ(value.length, 5U);
  EXPECT_EQ(vitefa_get(reader, "name", buffer, 6, nullptr), VITEFA_OK);
  // Wrong arguments are answers and no crashes.
  EXPECT_EQ(vitefa_get(nullptr, "name", buffer, 6, &value), VITEFA_INVALID);
  EXPECT_EQ(vitefa_get(reader, nullptr, buffer, 6, &value), VITEFA_INVALID);
  EXPECT_EQ(vitefa_get(reader, "name", nullptr, 6, &value), VITEFA_INVALID);
  EXPECT_EQ(vitefa_get_int(reader, "name", 1, nullptr), VITEFA_INVALID);
  EXPECT_EQ(vitefa_open_file(nullptr, &reader), VITEFA_INVALID);
  EXPECT_EQ(vitefa_open_file(path.c_str(), nullptr), VITEFA_INVALID);
  vitefa_reader* other = nullptr;
  for (const char* name : {"", "../../etc/passwd", "a/b"}) EXPECT_EQ(vitefa_open(name, &other), VITEFA_INVALID) << name;
  EXPECT_EQ(vitefa_open("no-such-environment-on-this-machine", &other), VITEFA_UNREADABLE);
  EXPECT_NE(std::string(vitefa_last_error()).find("no-such-environment"), std::string::npos);
  EXPECT_EQ(other, nullptr);
  vitefa_close(reader);
  vitefa_close(nullptr);
  vitefa_snapshot_release(nullptr);
  EXPECT_EQ(vitefa_snapshot_count(nullptr), 0U);
  EXPECT_EQ(vitefa_changed_since(nullptr, 1), 0);
}

TEST_F(ReaderTest, SnapshotStaysAndReaderFollows) {
  publish(1, make_settings("a", "old"));
  auto reader = std::make_unique<Reader>(Reader::from_file(path));
  const ReadSnapshot before = reader->snapshot();
  const auto old_text = before.get("a");
  SettingSet many;
  for (int i = 0; i < 20000; ++i) {
    auto setting = std::make_shared<Setting>();
    setting->name = "n" + std::to_string(i);
    setting->value = std::string(100, 'v');
    many.insert(setting);
  }
  publish(2, many);  // much larger than before
  EXPECT_EQ(reader->find("n19999")->text, std::string(100, 'v'));
  EXPECT_FALSE(reader->find("a"));
  EXPECT_EQ(before.revision(), 1U);
  EXPECT_EQ(before.size(), 1U);
  EXPECT_FALSE(before.get("n1"));
  const ReadSnapshot after = reader->snapshot();
  EXPECT_EQ(after.size(), 20000U);
  publisher.reset();
  std::filesystem::remove(path);
  reader.reset();
  EXPECT_EQ(*old_text, "old");  // the snapshot keeps its memory
  EXPECT_EQ(*after.get("n7"), std::string(100, 'v'));
}

TEST_F(ReaderTest, ChangesAndWaiting) {
  publish(5, make_settings("a", "1"));
  const Reader reader = Reader::from_file(path);
  EXPECT_FALSE(reader.changed_since(5));
  EXPECT_TRUE(reader.changed_since(4));
  const auto begin = std::chrono::steady_clock::now();
  EXPECT_FALSE(reader.wait(5, milliseconds(30)));
  EXPECT_GE(std::chrono::steady_clock::now() - begin, milliseconds(29));
  EXPECT_FALSE(reader.wait(5, milliseconds(0)));
  EXPECT_TRUE(reader.wait(3, milliseconds(0)));
  // Several readers sleep; one change wakes all of them.
  std::atomic<int> ready{0};
  std::atomic<int> woken{0};
  std::vector<std::thread> sleepers;
  for (int i = 0; i < 3; ++i) {
    sleepers.emplace_back([&] {
      ++ready;
      if (reader.wait(5, milliseconds(20000)) && reader.get("a", "") == "2") ++woken;
    });
  }
  while (ready < 3) std::this_thread::yield();
  publish(6, make_settings("a", "2"));
  for (std::thread& sleeper : sleepers) sleeper.join();
  EXPECT_EQ(woken, 3);
}

// More milliseconds than an int can hold: 2^32 of them must not become 0.
TEST_F(ReaderTest, WaitingForVeryLong) {
  publish(1, make_settings("a", "1"));
  const Reader reader = Reader::from_file(path);
  std::thread agent([&] {
    std::this_thread::sleep_for(milliseconds(50));
    publish(2, make_settings("a", "2"));
  });
  EXPECT_TRUE(reader.wait(1, milliseconds(std::int64_t{1} << 32)));
  agent.join();
  EXPECT_TRUE(reader.wait(1, milliseconds(-1)));
}

TEST_F(ReaderTest, StateOfTheAgent) {
  ASSERT_THROW(Reader::from_file(path), ReadError);  // nothing was published yet
  publisher->publish(build_image(std::string(128, 'e'), {}, {}, {}));
  const Reader reader = Reader::from_file(path);
  vitefa_state state = reader.state();
  EXPECT_EQ(std::string(state.environment), std::string(128, 'e'));
  EXPECT_EQ(state.exists, 0);
  EXPECT_EQ(state.last_contact, 0);
  EXPECT_EQ(state.contact_age, -1);
  EXPECT_EQ(state.connected, 0);
  const std::int64_t now = Clock::system().wall();
  publisher->set_contact();
  publisher->set_connected(true);
  state = reader.state();
  EXPECT_LT(std::abs(state.last_contact - now), 20000);
  EXPECT_GE(state.contact_age, 0);
  EXPECT_LT(state.contact_age, 20000);
  EXPECT_EQ(state.connected, 1);
  publish(3, make_settings("a", "1"));
  EXPECT_EQ(reader.state().exists, 1);
  EXPECT_EQ(reader.state().settings, 1U);
}

TEST_F(ReaderTest, AgentIsReplacedOrDies) {
  publish(1, make_settings("a", "1"));
  const Reader reader = Reader::from_file(path);
  // Dies between the mark on the old file and the new file.
  publisher.reset();
  {
    std::fstream file(path, std::ios::in | std::ios::out | std::ios::binary);
    file.seekp(offsetof(ImageHeader, superseded));
    const std::uint32_t one = 1;
    file.write(reinterpret_cast<const char*>(&one), sizeof one);
  }
  EXPECT_EQ(reader.get("a", ""), "1");
  EXPECT_FALSE(reader.changed_since(1));
  EXPECT_FALSE(reader.wait(1, milliseconds(10)));
  // Somebody removes the file for a while.
  std::filesystem::remove(path);
  EXPECT_EQ(reader.get("a", ""), "1");
  // The next agent finds the way to readers that are open already.
  publisher = std::make_unique<Publisher>(path, 0600, "", Clock::system());
  publish(2, make_settings("a", "2"));
  EXPECT_EQ(reader.get("a", ""), "2");
  publisher.reset();
  publisher = std::make_unique<Publisher>(path, 0600, "", Clock::system());
  publish(3, make_settings("a", "3"));
  EXPECT_EQ(reader.get("a", ""), "3");
}

// In a directory like /dev/shm a stranger can be the first to use the name.
TEST_F(ReaderTest, FilesOfStrangersAreNotBelieved) {
  if (::geteuid() != 0) GTEST_SKIP() << "only root can make a file of another user";
  std::ofstream(path, std::ios::binary) << build_image("shop", {{1, 2}, 3, 4}, make_settings({{"a", "bad", ValueType::string}}), {});
  const auto problem = [&](const std::string& file) -> std::string {
    try {
      Reader::from_file(file);
    } catch (const ReadError& error) {
      EXPECT_EQ(error.result(), VITEFA_UNREADABLE);
      return error.what();
    }
    return "(opened)";
  };
  ASSERT_EQ(::chmod(path.c_str(), 0644), 0);
  ASSERT_EQ(::chown(path.c_str(), 54321, static_cast<gid_t>(-1)), 0);
  EXPECT_EQ(problem(path), "(opened)");  // only root can have put it into this directory
  ASSERT_EQ(::chmod(directory.c_str(), 01777), 0);
  EXPECT_NE(problem(path).find("belongs to user 54321"), std::string::npos) << problem(path);
  ASSERT_EQ(::chown(path.c_str(), 0, static_cast<gid_t>(-1)), 0);
  EXPECT_EQ(problem(path), "(opened)");
  const std::string link = directory + "/link";
  ASSERT_EQ(::symlink(path.c_str(), link.c_str()), 0);
  EXPECT_NE(problem(link).find("is a link"), std::string::npos) << problem(link);
  ASSERT_EQ(::chmod(path.c_str(), 0666), 0);
  EXPECT_NE(problem(path).find("every user can write"), std::string::npos) << problem(path);
  // A lock of a stranger is not waited for either.
  ASSERT_EQ(::chown((path + "~lock").c_str(), 54321, static_cast<gid_t>(-1)), 0);
  EXPECT_THROW(Publisher(path, 0600, "", Clock::system()), Error);
}

TEST_F(ReaderTest, ForeignAndDamagedFiles) {
  const auto problem = [&]() -> std::string {
    try {
      Reader::from_file(path);
    } catch (const ReadError& error) {
      EXPECT_EQ(error.result(), VITEFA_UNREADABLE);
      return error.what();
    }
    return "(opened)";
  };
  const auto put = [&](const std::string& content) { std::ofstream(path, std::ios::binary) << content; };
  EXPECT_NE(problem().find("No such file"), std::string::npos);
  put("");
  EXPECT_NE(problem().find("too short"), std::string::npos);
  put(std::string(10000, 'x'));
  EXPECT_NE(problem().find("not a file of a vitefa agent"), std::string::npos);
  std::filesystem::remove(path);
  std::filesystem::create_directory(path);
  EXPECT_NE(problem().find("not a regular file"), std::string::npos);
  std::filesystem::remove(path);
  ASSERT_EQ(::mkfifo(path.c_str(), 0600), 0);
  EXPECT_NE(problem().find("not a regular file"), std::string::npos);  // and does not wait for a writer
  std::filesystem::remove(path);

  // Each byte changed and each length cut: refused, or read without leaving the file.
  const std::string good = build_image("shop", {{1, 2}, 3, 4},
                                       make_settings({{"a", "first", ValueType::string}, {"b", "[]", ValueType::list}, {"c", "", ValueType::string}}), {});
  int opened = 0;
  const auto read_everything = [&] {
    try {
      const Reader reader = Reader::from_file(path);
      ++opened;
      for (const char* name : {"a", "b", "c", "d"}) reader.get(name, "");
      reader.state();
      std::size_t sum = 0;
      reader.snapshot().for_each([&](std::string_view name, const vitefa_value& value) { sum += name.size() + std::strlen(value.text); });
    } catch (const ReadError&) {
    }
  };
  for (std::size_t length = 0; length < good.size(); ++length) {
    put(good.substr(0, length));
    EXPECT_NE(problem(), "(opened)") << length;
  }
  for (std::size_t i = 0; i < good.size(); ++i) {
    for (const int change : {0x01, 0x80, 0xff}) {
      std::string bad = good;
      bad[i] = static_cast<char>(bad[i] ^ change);
      put(bad);
      read_everything();
      // The agent checks everything, because it would hand the damage on.
      Position position;
      SettingSet settings;
      ImageContact contact;
      const bool live_part = i >= offsetof(ImageHeader, superseded) && i < sizeof(ImageHeader);
      EXPECT_EQ(read_image(path, "shop", position, settings, contact), live_part) << i;
    }
  }
  // With a correct header checksum the offsets in the table are still not believed.
  std::mt19937 random(8);
  for (int i = 0; i < 3000; ++i) {
    std::string bad = good;
    const std::size_t end = sizeof(ImageHeader) + 3 * sizeof(ImageEntry);
    for (std::uint32_t j = 0; j <= random() % 4; ++j) {
      const std::size_t at = random() % end;
      if (at >= offsetof(ImageHeader, environment_length) && at < offsetof(ImageHeader, environment)) continue;
      bad[at] = static_cast<char>(random());
    }
    ImageHeader header;
    std::memcpy(&header, bad.data(), sizeof header);
    header.header_checksum = crc32({bad.data(), offsetof(ImageHeader, header_checksum)});
    std::memcpy(bad.data(), &header, sizeof header);
    put(bad);
    read_everything();
  }
  EXPECT_GT(opened, 1000);
}

// Four threads with one handle check each value against the revision it belongs to, while new revisions of changing size appear.
TEST_F(ReaderTest, ThreadsNeverSeeAMixture) {
  const auto state = [](std::uint64_t revision) {
    const std::string number = std::to_string(revision);
    return make_settings({{"first", number + ":" + std::string(revision * 37 % 9000, 'f'), ValueType::string},
                          {"revision", number, ValueType::string},
                          {"zlast", number + ":" + std::string(revision * 91 % 5000, 'z'), ValueType::string}},
                         revision);
  };
  publish(1, state(1));
  const Reader reader = Reader::from_file(path);
  std::atomic<bool> stop{false};
  std::atomic<int> failures{0};
  std::atomic<std::uint64_t> reads{0};
  std::vector<std::thread> threads;
  for (int i = 0; i < 4; ++i) {
    threads.emplace_back([&, i] {
      std::uint64_t newest = 0;
      while (!stop) {
        if (i % 2 == 0) {
          const ReadSnapshot snapshot = reader.snapshot();
          const std::uint64_t revision = snapshot.revision();
          const std::string number = std::to_string(revision);
          const auto first = snapshot.get("first");
          const auto last = snapshot.get("zlast");
          if (!first || !last || *first != number + ":" + std::string(revision * 37 % 9000, 'f') ||
              *last != number + ":" + std::string(revision * 91 % 5000, 'z') || revision < newest) {
            ++failures;
          }
          newest = revision;
        } else {
          const auto value = reader.find("first");
          if (!value || value->revision < newest ||
              value->text != std::to_string(value->revision) + ":" + std::string(value->revision * 37 % 9000, 'f')) {
            ++failures;
          }
          if (value) newest = value->revision;
        }
        ++reads;
      }
    });
  }
  for (std::uint64_t revision = 2; revision <= 3000; ++revision) publish(revision, state(revision));
  while (reads < 2000) std::this_thread::yield();
  stop = true;
  for (std::thread& thread : threads) thread.join();
  EXPECT_EQ(failures, 0);
  EXPECT_EQ(reader.snapshot().revision(), 3000U);
}

// A child process has the handle, but not the threads that used it when it was made.
TEST_F(ReaderTest, ChildProcessesCanRead) {
  publish(1, make_settings("a", "1"));
  const Reader reader = Reader::from_file(path);
  const Reader other = Reader::from_file(path);
  std::atomic<bool> stop{false};
  std::vector<std::thread> threads;
  for (int i = 0; i < 3; ++i) {
    threads.emplace_back([&] {
      while (!stop) reader.get("a", "");
    });
  }
  int failures = 0;
  for (int round = 0; round < 100 && failures == 0; ++round) {
    const pid_t child = ::fork();
    ASSERT_GE(child, 0);
    if (child == 0) {
      ::alarm(5);  // ends a child that waits for ever
      const bool good = reader.get("a", "") == "1" && other.get("a", "") == "1" && reader.snapshot().size() == 1;
      ::_exit(good ? 0 : 1);
    }
    int status = 0;
    ASSERT_EQ(::waitpid(child, &status, 0), child);
    if (status != 0) ++failures;
  }
  stop = true;
  for (std::thread& thread : threads) thread.join();
  EXPECT_EQ(failures, 0);
}

// "x.new" is a valid name of an environment, too.
TEST_F(ReaderTest, NeighboursAreLeftAlone) {
  Publisher neighbour(path + ".new", 0600, "", Clock::system());
  neighbour.publish(build_image("shop.new", {{1, 1}, 1, 1}, make_settings("a", "neighbour"), {}));
  publish(1, make_settings("a", "mine"));
  publish(2, make_settings("a", "mine"));
  EXPECT_EQ(Reader::from_file(path + ".new").get("a", ""), "neighbour");
}

TEST_F(ReaderTest, OneFileOneAgent) {
  // The place belongs to an agent from its start, not only from its first state.
  EXPECT_THROW(Publisher(path, 0600, "", Clock::system()), Error);
  publish(1, make_settings("a", "1"));
  EXPECT_THROW(Publisher(path, 0600, "", Clock::system()), Error);
  publisher.reset();
  if (::geteuid() != 0) GTEST_SKIP() << "only root can give a file to another user";
  // Another user could have put anything into it.
  ASSERT_EQ(::chown(path.c_str(), 65534, static_cast<gid_t>(-1)), 0);
  EXPECT_THROW(Publisher(path, 0600, "", Clock::system()), Error);
}

TEST_F(ReaderTest, FileModeIsTheConfiguredOne) {
  const mode_t old = ::umask(077);  // the mode of the configuration counts, whatever the caller has set
  Publisher wide(directory + "/wide", 0644, std::to_string(::getgid()), Clock::system());
  wide.publish(build_image("shop", {}, {}, {}));
  ::umask(old);
  struct stat info {};
  ASSERT_EQ(::stat((directory + "/wide").c_str(), &info), 0);
  EXPECT_EQ(info.st_mode & 07777, 0644U);
  for (const auto& entry : std::filesystem::directory_iterator(directory)) {
    const std::string name = entry.path().filename().string();
    EXPECT_TRUE(name == "wide" || (std::filesystem::file_size(entry) == 0 && name.find("~lock") != std::string::npos)) << name;
  }
}

}  // namespace
}  // namespace vitefa
