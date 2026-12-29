// The program as its users see it: real processes, both output streams, exit statuses, signals.
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/un.h>

#include <atomic>
#include <filesystem>
#include <map>
#include <random>

#include "core/store.h"
#include "core/config.h"
#include "net/channel.h"
#include "process_support.h"
#include "system/file.h"
#include "vitefa/reader.hpp"

namespace vitefa::test {
namespace {

using std::chrono::milliseconds;

class Program : public ::testing::Test {
 protected:
  Site site;
  const TemporaryDirectory& directory = site.directory;
};

class RunningServer : public Program {
 protected:
  void SetUp() override {
    site.init();
    site.start_server();
    ASSERT_FALSE(::testing::Test::HasFatalFailure());
    site.ok({"env", "add", "shop"});
  }
};

// ---- Usage ----

TEST_F(Program, HelpAndVersion) {
  const std::string help = site.ok({"help"});
  EXPECT_EQ(site.ok({"--help"}), help);
  EXPECT_EQ(site.ok({"-h"}), help);
  EXPECT_NE(help.find("Exit status:"), std::string::npos);
  EXPECT_EQ(site.ok({"--version"}).rfind("vitefa ", 0), 0U);
  // Every command in the overview has help with its options.
  std::istringstream lines(help);
  std::string line;
  int commands = 0;
  while (std::getline(lines, line)) {
    if (line.rfind("  ", 0) != 0 || line[2] == ' ') continue;
    std::istringstream words(line);
    std::string first;
    std::string second;
    words >> first >> second;
    Words name = {first};
    if (first == "env" || first == "key") name.push_back(second);
    Words with_help = name;
    with_help.push_back("--help");
    const std::string text = site.ok(with_help);
    EXPECT_EQ(text.rfind("Usage: vitefa " + first, 0), 0U) << text;
    EXPECT_NE(text.find("--help"), std::string::npos);
    Words help_first = {"help"};
    help_first.insert(help_first.end(), name.begin(), name.end());
    EXPECT_EQ(site.ok(help_first), text);
    ++commands;
  }
  EXPECT_EQ(commands, 25);
}

TEST_F(Program, WrongUsage) {
  const std::vector<std::pair<Words, std::string>> cases = {
      {{}, "no command"},
      {{"sett", "a", "b", "c"}, "unknown command 'sett', did you mean 'set'?"},
      {{"frobnicate"}, "unknown command 'frobnicate'"},
      {{"help", "nothing"}, "there is no command 'nothing'"},
      {{"env"}, "'env' needs one of"},
      {{"key", "sign"}, "'key' needs one of"},
      {{"set", "shop"}, "needs more arguments; usage: vitefa set ENV NAME"},
      {{"set", "shop", "a"}, "needs a value or --file"},
      {{"set", "shop", "a", "b", "c"}, "'c' is one argument too many"},
      {{"set", "shop", "a", "b", "--file", "x"}, "not both"},
      {{"set", "shop", "a", "b", "--typ", "json"}, "unknown option '--typ', did you mean '--type'?"},
      {{"set", "shop", "a", "b", "-x"}, "unknown option '-x'"},
      {{"set", "shop", "a", "b", "--type", "number"}, "unknown type 'number'"},
      {{"set", "shop", "a", "b", "--type", "json", "--type", "list"}, "given twice"},
      {{"set", "shop", "a", "b", "--type"}, "needs a value"},
      {{"set", "shop", "a", "-5"}, "unknown option '-5'; write '--' before a value that starts with '-'"},
      {{"set", "shop", "a", "b", "--if-revision", "x"}, "'x' is not a whole number"},
      {{"list", "shop", "--limit", "0"}, "at least 1"},
      {{"list", "shop", "--limit", "-5"}, "at least 1"},
      {{"list", "shop", "--limit", "ten"}, "at least 1"},
      {{"list", "shop", "--limit", "5x"}, "at least 1"},
      {{"list", "shop", "--limit", "99999999999999999999999"}, "at least 1"},
      {{"list", "shop", "--match", ""}, "not empty"},
      {{"list", "shop", "--names=yes"}, "takes no value"},
      {{"list", "shop", "--prune"}, "does not belong to 'list'"},
      {{"get", "shop", "a", "--raw", "--json"}, "only one of"},
      {{"env", "add", "a b"}, "environment name"},
      {{"env", "add", "-- "}, "unknown option"},
      {{"env", "add", "--", "-x"}, "environment name '-x'"},
      {{"env", "add", std::string(129, 'e')}, "128"},
      {{"set", "shop", std::string(256, 'n'), "x"}, "255"},
      {{"set", "shop", "a\nb", "x"}, "control character"},
      {{"set", "shop", "a", "\xff"}, "not valid UTF-8"},
      {{"set", "shop", "l1", "a,b", "--type", "list"}, "value of 'l1' is not a list: line 1, column 1: expected '['"},
      {{"rollback", "shop"}, "--to"},
      {{"rollback", "shop", "--to", "last"}, "'last' is not a whole number"},
      {{"key", "add", "x"}, "--role"},
      {{"read", "a", "--env", "one", "--env", "two"}, "one environment"},
      {{"key", "add", "x", "--role", "boss"}, "unknown role 'boss'"},
      {{"key", "add", "x", "--role", "admin", "--env", "shop"}, "can not be limited"},
      {{"key", "add", "../x", "--role", "admin"}, "key name"},
      {{"init", "x"}, "--name"},
      {{"server"}, "--config"},
      {{"agent"}, "--config"},
      {{"promote"}, "--store"},
      {{"read"}, "one of: NAME, --all, --state"},
      {{"read", "a", "--all"}, "one of"},
      {{"read", "a", "--shm", "x", "--env", "y"}, "not both"},
      {{"status", "--server", "host:99999"}, "port"},
      {{"status", "--server", ""}, "address '' has no valid host"},
  };
  for (const auto& [arguments, message] : cases) site.fails(2, message, arguments);
}

TEST_F(Program, ConnectionData) {
  site.init();
  site.start_server();
  const std::string key = directory / "store/admin.key";
  const auto without = [&](const Words& arguments) {
    Words words = {VITEFA_PROGRAM};
    words.insert(words.end(), arguments.begin(), arguments.end());
    Process process(words, directory.path());
    Result result;
    result.status = process.wait();
    result.out = process.out();
    result.err = process.err();
    return result;
  };
  Result result = without({"env", "list"});
  EXPECT_EQ(result.status, 2) << result;
  EXPECT_NE(result.err.find("no key is given"), std::string::npos) << result;
  EXPECT_EQ(without({"status", "--server", site.address, "--key", key}).status, 0);
  write_text(directory / "client.conf", "[client]\nserver = " + site.address + "\nkey_file = " + key + "\n");
  EXPECT_EQ(without({"status", "--config", "client.conf"}).status, 0);
  std::filesystem::create_directories(directory / ".config/vitefa");
  std::filesystem::rename(directory / "client.conf", directory / ".config/vitefa/client.conf");
  EXPECT_EQ(without({"status"}).status, 0);
  EXPECT_EQ(without({"status", "--key", "wrong"}).status, 2);
  write_text(directory / ".config/vitefa/client.conf", "[client]\nservr = x\n");
  result = without({"status"});
  EXPECT_EQ(result.status, 2);
  EXPECT_NE(result.err.find("client.conf:2: unknown name 'servr'"), std::string::npos) << result;

  // The next server of the list is used if one does not answer.
  site.ok({"status", "--server", "127.0.0.1:1", "--server", site.address});
  site.fails(5, "127.0.0.1:1", {"status", "--server", "127.0.0.1:1"});
  site.fails(5, "127.0.0.1:1", {"key", "add", "new", "--role", "admin", "--server", "127.0.0.1:1"});
  EXPECT_FALSE(std::filesystem::exists(directory / "new.key"));
  ::chmod(key.c_str(), 0644);
  site.fails(2, "chmod 600", {"status"});
}

// ---- Values ----

TEST_F(RunningServer, ValuesStayAsTheyAre) {
  const std::vector<std::string> values = {
      "",        "0",       "true", "null", "[443, 8443]", "[1.0,2e3 , true]", "{\"a\":1}", "[Eu, Us]", "  x  ", "a\nb\r\n\t", "\x1b[31mred", "\"q\" \\ '",
      "%s%n%d", "gr\xc3\xbc\xc3\x9f \xf0\x9f\x8d\x8a", "a=b;c", "--", std::string(100000, 'v')};
  for (const std::string& value : values) {
    site.ok({"set", "shop", "x", "--", value});
    EXPECT_EQ(site.ok({"get", "shop", "x"}), value + "\n");
    EXPECT_EQ(site.ok({"get", "shop", "x", "--raw"}), value);
  }
  // From a file and from standard input, line break at the end included.
  std::string largest(1 << 20, 'z');
  largest.back() = '\n';
  write_text(directory / "value", largest);
  site.ok({"set", "shop", "x", "--file", "value"});
  EXPECT_EQ(site.ok({"get", "shop", "x", "--raw"}), largest);
  write_text(directory / "value", largest + "1");
  site.fails(2, "1048577 bytes, 1048576 are allowed", {"set", "shop", "x", "--file", "value"});
  site.ok({"set", "shop", "x", "--file", "-"}, {}, "from input\n");
  EXPECT_EQ(site.ok({"get", "shop", "x", "--raw"}), "from input\n");
  site.fails(2, "'/dev/zero' has more than 16777216 bytes", {"set", "shop", "x", "--file", "/dev/zero"});  // endless
  site.fails(2, "missing-file", {"set", "shop", "x", "--file", "missing-file"});
  write_text(directory / "value", std::string("a\0b", 3));
  site.fails(2, "value of 'x'", {"set", "shop", "x", "--file", "value"});
  // Names that look alike.
  site.ok({"set", "shop", "Key", "1"});
  site.ok({"set", "shop", "key", "2"});
  site.ok({"set", "shop", "k\xc3\xa9y", "3"});
  site.ok({"set", "shop", "a_b", "4"});
  site.ok({"set", "shop", "axb", "5"});
  EXPECT_EQ(site.ok({"list", "shop", "--match", "k?y"}), "key = 2\nk\xc3\xa9y = 3\n");
  EXPECT_EQ(site.ok({"list", "shop", "--match", "a_b"}), "a_b = 4\n");
  EXPECT_EQ(site.ok({"list", "shop", "--names", "--limit", "2"}), "Key\na_b\n");
  site.fails(3, "environment 'Shop' does not exist", {"get", "Shop", "key"});
}

TEST_F(RunningServer, TypesAreChecked) {
  site.ok({"set", "shop", "j", "[1.0, 1e400, -0, true]", "--type", "json"});
  EXPECT_EQ(site.ok({"get", "shop", "j"}), "[1.0, 1e400, -0, true]\n");
  site.fails(2, "line 2, column 1", {"set", "shop", "j", "{\n]", "--type", "map"});
  site.fails(2, "expected '{'", {"set", "shop", "j", "[]", "--type", "map"});
  site.fails(2, "value of 'j'", {"set", "shop", "j", "{\"a\":1,\"a\":2}", "--type", "json"});
  site.fails(2, "value of 'j'", {"set", "shop", "j", "01", "--type", "json"});
  EXPECT_EQ(site.ok({"get", "shop", "j"}), "[1.0, 1e400, -0, true]\n");
}

TEST_F(RunningServer, RevisionsAndConditions) {
  EXPECT_EQ(site.ok({"env", "show", "shop"}).find("revision: 0\n") != std::string::npos, true);
  const auto verbose = [&](const Words& arguments) {
    const Result result = site.run(arguments);
    EXPECT_EQ(result.status, 0) << result;
    EXPECT_EQ(result.out, "");
    return result.err;
  };
  EXPECT_EQ(verbose({"-v", "set", "shop", "a", "1"}), "shop/a is now revision 1\n");
  EXPECT_EQ(verbose({"set", "shop", "a", "1", "--verbose"}), "unchanged\n");
  EXPECT_EQ(verbose({"set", "-v", "shop", "a", "1", "--type=json"}), "shop/a is now revision 2\n");  // the type is part of it
  site.fails(4, "revision 2", {"set", "shop", "a", "3", "--if-revision", "1"});
  site.fails(4, "a", {"set", "shop", "a", "3", "--if-revision=0"});
  site.ok({"set", "shop", "a", "3", "--if-revision", "2"});
  site.fails(4, "b", {"set", "shop", "b", "3", "--if-revision", "2"});
  site.ok({"set", "shop", "b", "3", "--if-revision", "0"});
  site.fails(4, "a", {"delete", "shop", "a", "--if-revision", "1"});
  EXPECT_EQ(verbose({"delete", "shop", "a", "--if-revision", "3", "-v"}), "deleted shop/a, the environment is now revision 5\n");
  site.fails(3, "setting 'a' does not exist", {"delete", "shop", "a"});
  site.fails(3, "setting 'a' does not exist in environment 'shop'", {"get", "shop", "a"});
  site.fails(1, "exists already", {"env", "add", "shop"});
  site.fails(1, "--force", {"env", "delete", "shop"});
  EXPECT_EQ(verbose({"env", "delete", "shop", "--force", "-v"}), "deleted environment shop\n");
  site.fails(3, "'shop' does not exist", {"env", "delete", "shop"});
  site.fails(3, "'shop' does not exist", {"list", "shop"});
  site.ok({"env", "add", "shop"});
  EXPECT_EQ(site.ok({"list", "shop"}), "");
  EXPECT_EQ(site.ok({"env", "list"}), "shop\n");
}

TEST_F(RunningServer, HistoryAndRollback) {
  site.ok({"set", "shop", "a", "one", "--comment", "first try"});
  site.ok({"set", "shop", "a", "two\nlines"});
  site.ok({"set", "shop", "b", "x"});
  site.ok({"delete", "shop", "a"});
  const auto without_times = [](std::string text) {
    std::string result;
    std::istringstream lines(text);
    std::string line;
    while (std::getline(lines, line)) {
      const std::size_t first = line.find(' ');
      EXPECT_EQ(line.at(first + 20), 'Z') << line;
      result += line.substr(0, first) + line.substr(first + 21) + "\n";
    }
    return result;
  };
  EXPECT_EQ(without_times(site.ok({"history", "shop"})),
            "4 admin - a = two\\nlines\n3 admin + b = x\n2 admin ~ a = two\\nlines (was one)\n1 admin + a = one # first try\n");
  EXPECT_EQ(without_times(site.ok({"history", "shop", "b"})), "3 admin + b = x\n");
  EXPECT_EQ(without_times(site.ok({"history", "shop", "--limit", "1"})), "4 admin - a = two\\nlines\n");
  site.ok({"rollback", "shop", "--to", "2"});
  EXPECT_EQ(site.ok({"list", "shop"}), "a = two\\nlines\n");
  EXPECT_EQ(without_times(site.ok({"history", "shop", "a", "--limit", "1"})), "5 admin + a = two\\nlines # rollback to revision 2\n");
  site.ok({"rollback", "shop", "--to", "0"});
  EXPECT_EQ(site.ok({"list", "shop"}), "");
  site.fails(3, "7", {"rollback", "shop", "--to", "7"});
  EXPECT_NE(site.ok({"history", "shop", "--json", "--limit", "1"}).find("\"comment\": \"rollback to revision 0\""), std::string::npos);
  const std::string local = site.run({"history", "shop", "--local"}, {"TZ=CET-1"}).out;
  EXPECT_NE(local.find("+01:00"), std::string::npos) << local;
}

TEST_F(RunningServer, ExportDiffApply) {
  site.ok({"set", "shop", "b", "[1]", "--type", "list"});
  site.ok({"set", "shop", "a", "x\ny\x1b"});
  const std::string document = site.ok({"export", "shop"});
  EXPECT_EQ(document,
            "{\n  \"format\": \"vitefa-export-1\",\n  \"environment\": \"shop\",\n  \"settings\": [\n"
            "    {\"name\": \"a\", \"type\": \"string\", \"value\": \"x\\ny\\u001b\"},\n"
            "    {\"name\": \"b\", \"type\": \"list\", \"value\": \"[1]\"}\n  ]\n}\n");
  site.ok({"export", "shop", "--output", "file.json"});
  EXPECT_EQ(read_text(directory / "file.json"), document);
  struct stat exported {};
  ASSERT_EQ(::stat((directory / "file.json").c_str(), &exported), 0);
  EXPECT_EQ(exported.st_mode & 07777, 0600U);
  site.fails(1, "/dev/full", {"export", "shop", "--output", "/dev/full"});
  site.fails(1, "no/file", {"export", "shop", "--output", "no/file"});
  site.ok({"env", "add", "copy"});
  site.ok({"set", "copy", "c", "extra"});
  site.ok({"set", "copy", "a", "old"});
  Result result = site.run({"diff", "copy", "file.json"});
  EXPECT_EQ(result.status, 1);
  EXPECT_EQ(result.out, "~ a = x\\ny\\x1b (was old)\n+ b = [1]\n");
  EXPECT_EQ(result.err, "");
  result = site.run({"diff", "copy", "file.json", "--prune"});
  EXPECT_EQ(result.status, 1);
  EXPECT_NE(result.out.find("- c = extra\n"), std::string::npos) << result;
  EXPECT_EQ(site.ok({"apply", "copy", "file.json", "--prune", "--dry-run"}), result.out);
  EXPECT_EQ(site.ok({"get", "copy", "a"}), "old\n");
  EXPECT_EQ(site.run({"apply", "copy", "file.json", "-v"}).err, "copy is now revision 3\n");  // both changes in one revision
  EXPECT_EQ(site.run({"apply", "copy", "file.json", "-v"}).err, "unchanged\n");
  site.ok({"apply", "copy", "file.json", "--prune"});
  EXPECT_EQ(site.ok({"diff", "copy", "file.json", "--prune"}), "");
  EXPECT_EQ(site.ok({"list", "copy"}), site.ok({"list", "shop"}));
  // Standard input, and files that are not what they should be: nothing is changed.
  site.ok({"apply", "copy", "-"}, {}, document);
  const std::vector<std::pair<std::string, std::string>> bad = {
      {"", "line 1, column 1"},
      {"{}", "vitefa export"},
      {"{\"format\":\"vitefa-export-1\"}", "\"settings\" must be a list"},
      {"{\"format\":\"vitefa-export-1\",\"settings\":[{\"name\":\"a\"}]}", "setting 1 of the list needs"},
      {"{\"format\":\"vitefa-export-1\",\"settings\":[{\"name\":\"a\",\"value\":5}]}", "'value' must be a text"},
      {"{\"format\":\"vitefa-export-1\",\"settings\":[{\"name\":\"a\",\"value\":\"\"},{\"name\":\"a\",\"value\":\"\"}]}", "appears twice"},
      {"{\"format\":\"vitefa-export-1\",\"settings\":[{\"name\":\"a\",\"value\":\"x\",\"type\":\"map\"}]}", "value of 'a' is not a map"},
      {"{\"format\":\"vitefa-export-1\",\"settings\":[{\"name\":\"a\",\"value\":\"x\",\"typ\":\"map\"}]}", "unknown name 'typ'"},
      {"{\"format\":\"vitefa-export-1\",\"settings\":[{\"name\":\" a\",\"value\":\"x\"}]}", "space"},
      {"{\"format\":\"vitefa-export-1\",\"settings\":[5]}", "setting 1"},
  };
  const std::string before = site.ok({"env", "show", "copy"});
  for (const auto& [text, message] : bad) {
    write_text(directory / "bad.json", text);
    site.fails(2, message, {"apply", "copy", "bad.json", "--prune"});
  }
  EXPECT_EQ(site.ok({"env", "show", "copy"}), before);
}

TEST_F(RunningServer, JsonOutputIsValid) {
  site.ok({"set", "shop", "a", "x\n\x1b\"\\\x7f"});
  write_text(directory / "agent.conf", site.agent_text("one", "shop"));
  const auto agent = site.start_agent("one", "shop");
  ASSERT_TRUE(eventually([&] { return site.run({"read", "a", "--shm", "one.shm"}).status == 0; }));
  const std::vector<Words> commands = {{"env", "list"},      {"env", "show", "shop"}, {"get", "shop", "a"}, {"list", "shop"},
                                       {"list", "shop", "--names"}, {"history", "shop"}, {"agents"}, {"status"},
                                       {"key", "list"},      {"read", "a", "--shm", "one.shm"}, {"read", "--all", "--shm", "one.shm"},
                                       {"read", "--state", "--shm", "one.shm"}};
  for (Words command : commands) {
    command.emplace_back("--json");
    const std::string text = site.ok(command);
    EXPECT_EQ(std::count(text.begin(), text.end(), '\n'), 1) << text;
    // The program checks JSON itself: a document that it accepts as a value of this type is valid.
    site.ok({"set", "shop", "document", "--type", "map", "--file", "-"}, {}, text);
  }
}

TEST_F(RunningServer, ScreenAndPipes) {
  site.ok({"set", "shop", "a", "x\x1b[31m\ny"});
  // On a terminal nothing can send control sequences.
  const int master = ::posix_openpt(O_RDWR | O_NOCTTY | O_CLOEXEC);
  ASSERT_GE(master, 0);
  ASSERT_EQ(::grantpt(master), 0);
  ASSERT_EQ(::unlockpt(master), 0);
  const int slave = ::open(::ptsname(master), O_RDWR | O_NOCTTY | O_CLOEXEC);
  ASSERT_GE(slave, 0);
  Process process({VITEFA_PROGRAM, "get", "shop", "a"}, directory.path(),
                  {"VITEFA_SERVER=" + site.address, "VITEFA_KEY_FILE=store/admin.key"}, -1, slave);
  EXPECT_EQ(process.wait(), 0);
  char buffer[200] = {};
  EXPECT_GT(::read(master, buffer, sizeof buffer - 1), 0);
  EXPECT_STREQ(buffer, "x\\x1b[31m\\ny\r\n");
  ::close(slave);
  ::close(master);

  // Output that can not be written is an error, never a signal.
  const int full = ::open("/dev/full", O_WRONLY | O_CLOEXEC);
  ASSERT_GE(full, 0);
  for (const Words& arguments : {Words{"list", "shop"}, Words{"help"}, Words{"export", "shop"}}) {
    Words words = {VITEFA_PROGRAM};
    words.insert(words.end(), arguments.begin(), arguments.end());
    Process writer(words, directory.path(), {"VITEFA_SERVER=" + site.address, "VITEFA_KEY_FILE=store/admin.key"}, -1, full);
    EXPECT_EQ(writer.wait(), 1);
    EXPECT_NE(writer.err().find("standard output"), std::string::npos) << writer.err();
  }
  ::close(full);
  int ends[2];
  ASSERT_EQ(::pipe2(ends, O_CLOEXEC), 0);
  ::close(ends[0]);
  Process writer({VITEFA_PROGRAM, "list", "shop"}, directory.path(), {"VITEFA_SERVER=" + site.address, "VITEFA_KEY_FILE=store/admin.key"}, -1,
                 ends[1]);
  ::close(ends[1]);
  EXPECT_EQ(writer.wait(), 1);
  EXPECT_NE(writer.err().find("standard output"), std::string::npos) << writer.err();
}

TEST_F(RunningServer, Watch) {
  Process all({VITEFA_PROGRAM, "watch", "shop", "-v"}, directory.path(), {"VITEFA_SERVER=" + site.address, "VITEFA_KEY_FILE=store/admin.key"});
  Process json({VITEFA_PROGRAM, "watch", "shop", "b", "--json", "-v"}, directory.path(),
               {"VITEFA_SERVER=" + site.address, "VITEFA_KEY_FILE=store/admin.key"});
  ASSERT_TRUE(eventually([&] { return all.err().find("watching") != std::string::npos && json.err().find("watching") != std::string::npos; }));
  site.ok({"set", "shop", "a", "1"});
  site.ok({"set", "shop", "b", "2"});
  EXPECT_TRUE(eventually([&] { return all.out().find("+ b = 2\n") != std::string::npos; }));
  EXPECT_TRUE(eventually([&] { return json.out().find("\"revision\": 2,") != std::string::npos; }));
  EXPECT_NE(all.out().find("+ a = 1\n"), std::string::npos);
  EXPECT_EQ(json.out().find("\"name\": \"a\""), std::string::npos);
  EXPECT_EQ(all.stop(SIGINT), 130);
  site.server->stop();
  EXPECT_EQ(json.wait(), 5);
  EXPECT_NE(json.err().find("the server stops"), std::string::npos) << json.err();
  site.fails(5, site.address, {"env", "list"});
}

// ---- Keys ----

TEST_F(RunningServer, EveryCommandWithEveryKey) {
  site.ok({"set", "shop", "a", "1"});
  site.ok({"env", "add", "other"});
  site.ok({"export", "shop", "--output", "file.json"});
  for (const char* role : {"reader", "agent", "follower"}) {
    EXPECT_EQ(site.ok({"key", "add", role, "--role", role}), std::string(role) + ".key\n");
  }
  EXPECT_EQ(site.ok({"key", "add", "limited", "--role", "reader", "--env", "shop"}), "limited.key\n");
  struct stat info {};
  ASSERT_EQ(::stat((directory / "limited.key").c_str(), &info), 0);
  EXPECT_EQ(info.st_mode & 07777, 0600U);
  site.fails(1, "limited.key", {"key", "add", "limited", "--role", "reader"});  // never overwrites a key
  site.fails(1, "exists already", {"key", "add", "limited", "--role", "reader", "--output", "new.key"});
  EXPECT_FALSE(std::filesystem::exists(directory / "new.key"));
  site.fails(3, "'nothing' does not exist", {"key", "add", "x", "--role", "reader", "--env", "nothing"});

  const std::vector<std::pair<Words, bool>> commands = {
      // command, only for administrators
      {{"env", "list"}, false},
      {{"env", "show", "shop"}, false},
      {{"get", "shop", "a"}, false},
      {{"list", "shop"}, false},
      {{"export", "shop"}, false},
      {{"diff", "shop", "file.json"}, false},
      {{"apply", "shop", "file.json", "--dry-run"}, false},
      {{"history", "shop"}, false},
      {{"agents"}, false},
      {{"agents", "shop"}, false},
      {{"status"}, false},
      {{"env", "add", "new"}, true},
      {{"set", "shop", "a", "2"}, true},
      {{"delete", "shop", "a"}, true},
      {{"apply", "shop", "file.json"}, true},
      {{"rollback", "shop", "--to", "0"}, true},
      {{"key", "list"}, true},
      {{"key", "add", "evil", "--role", "admin"}, true},
      {{"key", "delete", "agent"}, true},
      {{"env", "delete", "shop", "--force"}, true},
  };
  for (const auto& [command, only_admin] : commands) {
    for (const std::string key : {"reader", "limited", "agent", "follower"}) {
      Words words = command;
      words.insert(words.end(), {"--key", directory / (key + ".key")});
      if (!only_admin && (key == "reader" || key == "limited")) {
        site.ok(words);
      } else {
        site.fails(6, "no permission", words);
      }
    }
  }
  EXPECT_FALSE(std::filesystem::exists(directory / "evil.key"));
  EXPECT_EQ(site.ok({"env", "list", "--key", "limited.key"}), "shop\n");
  site.fails(6, "'other'", {"list", "other", "--key", "limited.key"});
  site.fails(6, "'nothing'", {"list", "nothing", "--key", "limited.key"});
  EXPECT_EQ(site.ok({"get", "shop", "a"}), "1\n");

  // No secret in lists, state and logs.
  std::string secret = read_text(directory / "store/admin.key");
  secret = secret.substr(secret.find("secret = ") + 9);
  secret = secret.substr(0, secret.find('\n'));
  ASSERT_GE(secret.size(), 64U);
  for (const std::string& text : {site.ok({"key", "list"}), site.ok({"key", "list", "--json"}), site.ok({"status", "--json"}), site.server->err()}) {
    EXPECT_EQ(text.find(secret), std::string::npos);
  }

  // A deleted key ends what is open.
  Process watch({VITEFA_PROGRAM, "watch", "shop", "-v"}, directory.path(), {"VITEFA_SERVER=" + site.address, "VITEFA_KEY_FILE=reader.key"});
  ASSERT_TRUE(eventually([&] { return watch.err().find("watching") != std::string::npos; }));
  site.ok({"key", "delete", "reader"});
  EXPECT_EQ(watch.wait(), 6);
  site.fails(6, "'reader' is unknown there or wrong", {"env", "list", "--key", "reader.key"});
  site.fails(3, "'reader' does not exist", {"key", "delete", "reader"});
  site.fails(1, "delete it with another one", {"key", "delete", "admin"});
}

// ---- Services ----

TEST_F(Program, InitRefusesWhatIsThere) {
  std::filesystem::create_directory(directory / "store");
  EXPECT_NE(site.ok({"init", "store", "--name", "main"}).find("store/admin.key"), std::string::npos);
  struct stat info {};
  for (const char* file : {"store/admin.key", "store/store.vfa"}) {
    ASSERT_EQ(::stat((directory / file).c_str(), &info), 0);
    EXPECT_EQ(info.st_mode & 077, 0U) << file;
  }
  const std::string store = read_text(directory / "store/store.vfa");
  site.fails(1, "'store' is not empty", {"init", "store", "--name", "main"});
  EXPECT_EQ(read_text(directory / "store/store.vfa"), store);
  site.fails(1, "no/such/place", {"init", "no/such/place", "--name", "main"});
  write_text(directory / "file", "");
  site.fails(1, "file", {"init", "file", "--name", "main"});
}

TEST_F(Program, CheckConfigReportsEverything) {
  write_text(directory / "bad.conf",
             "[server]\nstore = x\nlisten = 127.0.0.1:99999\nheartbeat = 15\nhistroy = 5\nstore = y\nmax_environment_size = 64Q\n[clinet]\n");
  const Result result = site.run({"check-config", "bad.conf"});
  EXPECT_EQ(result.status, 2);
  EXPECT_EQ(result.out, "");
  for (const char* line : {"bad.conf:3:", "bad.conf:4:", "bad.conf:5: unknown name 'histroy' in section [server], did you mean 'history'?", "bad.conf:6:", "bad.conf:7:",
                           "bad.conf:8:"}) {
    EXPECT_NE(result.err.find(line), std::string::npos) << line << "\n" << result;
  }
  site.fails(2, "missing.conf", {"check-config", "missing.conf"});
  write_text(directory / "empty.conf", "# nothing\n");
  site.fails(2, "no section", {"check-config", "empty.conf"});
}

TEST_F(Program, FailedStarts) {
  write_text(directory / "server.conf", "[server]\nstore = store\nlisten = 127.0.0.1:0\n");
  const Words start = {"server", "--config", "server.conf"};
  site.fails(1, "there is no store at 'store/store.vfa'", start);
  EXPECT_FALSE(std::filesystem::exists(directory / "store"));  // and none was made
  site.init();
  site.start_server();
  write_text(directory / "same_store.conf", "[server]\nstore = store\nlisten = 127.0.0.1:0\n");
  site.fails(1, "in use by another server", {"server", "--config", "same_store.conf"});
  site.ok({"init", "store2", "--name", "second"});
  write_text(directory / "same_port.conf", "[server]\nstore = store2\nlisten = " + site.address + "\n");
  site.fails(1, "cannot listen on " + site.address, {"server", "--config", "same_port.conf"});
  EXPECT_EQ(site.server->stop(), 0);
  EXPECT_EQ(site.server->out(), "ready, listening on " + site.address + "\n");

  // One changed byte in the middle of the store.
  const std::string good = read_text(directory / "store/store.vfa");
  std::string bad = good;
  bad[good.size() / 2] = static_cast<char>(bad[good.size() / 2] ^ 4);
  write_text(directory / "store/store.vfa", bad);
  site.fails(1, "store/store.vfa", {"server", "--config", "same_store.conf"});
  EXPECT_EQ(read_text(directory / "store/store.vfa"), bad);  // nothing was repaired or replaced
  write_text(directory / "store/store.vfa", good);

  // Wrong key files, and an agent that has no place for its files.
  site.start_server();
  site.ok({"env", "add", "shop"});
  write_text(directory / "agent.conf", site.agent_text("one", "shop", "shm_size = 1M\n"));
  ::chmod((directory / "agent.key").c_str(), 0640);
  site.fails(2, "chmod 600", {"agent", "--config", "agent.conf"});
  ::chmod((directory / "agent.key").c_str(), 0600);
  std::string text = site.agent_text("one", "shop");
  text.replace(text.find("one.shm"), 7, "none/one.shm");
  write_text(directory / "agent.conf", text);
  site.fails(1, "none/one.shm", {"agent", "--config", "agent.conf"});
  text = site.agent_text("one", "shop");
  text.replace(text.find("one.cache"), 9, "none/one.cache");
  write_text(directory / "agent.conf", text);
  site.fails(1, "none/one.cache", {"agent", "--config", "agent.conf"});
  site.fails(2, "[agent]", {"agent", "--config", "server.conf"});
  if (::geteuid() != 0) {
    ::chmod((directory / "store2/store.vfa").c_str(), 0);
    write_text(directory / "unreadable.conf", "[server]\nstore = store2\nlisten = 127.0.0.1:0\n");
    site.fails(1, "store2", {"server", "--config", "unreadable.conf"});
  }
}

TEST_F(Program, Ipv6) {
  site.init();
  const int probe = ::socket(AF_INET6, SOCK_STREAM | SOCK_CLOEXEC, 0);
  sockaddr_in6 address{};
  address.sin6_family = AF_INET6;
  address.sin6_addr = in6addr_loopback;
  const bool available = probe >= 0 && ::bind(probe, reinterpret_cast<const sockaddr*>(&address), sizeof address) == 0;
  if (probe >= 0) ::close(probe);
  if (!available) GTEST_SKIP() << "this machine has no IPv6";
  site.address = "[::1]:0";
  site.start_server();
  EXPECT_EQ(site.address.rfind("[::1]:", 0), 0U);
  site.ok({"env", "add", "shop"});
  EXPECT_EQ(site.ok({"env", "list"}), "shop\n");
}

TEST_F(RunningServer, HangupReadsTheConfigurationAgain) {
  site.server->stop();
  site.start_server("log_file = server.log\nlog_level = info\n");
  site.ok({"set", "shop", "a", "SECRETVALUE"});
  const std::string log = directory / "server.log";
  ASSERT_TRUE(eventually([&] { return read_text(log).find("changed a in shop, revision 1") != std::string::npos; }));
  EXPECT_EQ(read_text(log).find("SECRETVALUE"), std::string::npos);
  // As logrotate does it.
  std::filesystem::rename(log, log + ".1");
  site.server->send(SIGHUP);
  ASSERT_TRUE(eventually([&] { return read_text(log).find("read again") != std::string::npos; }));
  site.ok({"set", "shop", "a", "x"});
  EXPECT_TRUE(eventually([&] { return read_text(log).find("revision 2") != std::string::npos; }));
  EXPECT_EQ(read_text(log + ".1").find("revision 2"), std::string::npos);
  // A faulty file changes nothing.
  const std::string good = read_text(directory / "server.conf");
  write_text(directory / "server.conf", good + "nonsense = 1\n");
  site.server->send(SIGHUP);
  EXPECT_TRUE(eventually([&] { return read_text(log).find("unknown name 'nonsense'") != std::string::npos; }));
  write_text(directory / "server.conf", good + "max_connections = 100\nlog_level = debug\n");
  site.server->send(SIGHUP);
  EXPECT_TRUE(eventually([&] { return read_text(log).find("server.conf:") != std::string::npos; }));  // log_level is there twice
  // A log file that can not be opened is a fault, too: the smaller limit must not count.
  std::string unusable = good;
  unusable.replace(unusable.find("server.log"), 10, "nothing/server.log");
  write_text(directory / "server.conf", unusable + "max_environment_size = 1K\n");
  site.server->send(SIGHUP);
  EXPECT_TRUE(eventually([&] { return read_text(log).find("nothing/server.log") != std::string::npos; }));
  site.ok({"set", "shop", "long", std::string(2000, 'x')});
  std::string changed = good;
  changed.replace(changed.find("info"), 4, "debug");
  changed.replace(changed.find("store = store"), 13, "store = other");
  write_text(directory / "server.conf", changed);
  site.server->send(SIGHUP);
  EXPECT_TRUE(eventually([&] { return read_text(log).find("a changed 'store' has no effect before the next start") != std::string::npos; }));
  site.ok({"get", "shop", "a"});
  EXPECT_TRUE(eventually([&] { return read_text(log).find("debug: key 'admin' logged in") != std::string::npos; }));
  EXPECT_EQ(site.server->stop(), 0);
}

TEST_F(RunningServer, AgentFromStartToEnd) {
  site.ok({"set", "shop", "title", "SECRETVALUE"});
  auto agent = site.start_agent("one", "shop", "log_level = debug\n");
  EXPECT_EQ(agent->out().rfind("ready, environment shop, revision 0", 0), 0U) << agent->out();
  ASSERT_TRUE(eventually([&] { return site.run({"read", "title", "--shm", "one.shm"}).status == 0; }));
  EXPECT_EQ(site.ok({"read", "title", "--shm", "one.shm"}), "SECRETVALUE\n");
  EXPECT_EQ(site.ok({"read", "title", "--shm", "one.shm", "--raw"}), "SECRETVALUE");
  EXPECT_EQ(site.ok({"read", "--all", "--shm", "one.shm"}), "title = SECRETVALUE\n");
  EXPECT_NE(site.ok({"read", "--state", "--shm", "one.shm"}).find("connected: yes\n"), std::string::npos);
  site.fails(3, "setting 'x' does not exist in environment 'shop'", {"read", "x", "--shm", "one.shm"});
  site.fails(1, "nothing.shm", {"read", "x", "--shm", "nothing.shm"});
  site.fails(1, "/dev/shm/vitefa-no-such-environment", {"read", "x", "--env", "no-such-environment"});
  EXPECT_NE(site.ok({"agents"}).find("one  127.0.0.1:"), std::string::npos);
  EXPECT_NE(site.ok({"agents", "shop"}).find("  shop  1  "), std::string::npos);
  EXPECT_EQ(agent->stop(), 0);
  EXPECT_EQ(agent->err().find("SECRETVALUE"), std::string::npos);
  EXPECT_NE(site.ok({"read", "--state", "--shm", "one.shm"}).find("connected: no\n"), std::string::npos);
  EXPECT_EQ(site.ok({"read", "title", "--shm", "one.shm"}), "SECRETVALUE\n");
  EXPECT_EQ(site.ok({"agents"}), "");
  // Without any server it starts with what it had.
  site.server->stop();
  std::filesystem::remove(directory / "one.shm");
  agent = site.start_agent("one", "shop");
  EXPECT_NE(agent->out().find("revision 1"), std::string::npos) << agent->out();
  EXPECT_EQ(site.ok({"read", "title", "--shm", "one.shm"}), "SECRETVALUE\n");
  // Then the server comes back.
  site.start_server();
  site.ok({"set", "shop", "title", "new"});
  EXPECT_TRUE(eventually([&] { return site.run({"read", "title", "--shm", "one.shm"}).out == "new\n"; }));
}

TEST_F(Program, TellsSystemdWhenItIsReady) {
  site.init();
  const int socket = ::socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC, 0);
  sockaddr_un address{};
  address.sun_family = AF_UNIX;
  const std::string path = directory / "notify";
  ASSERT_LT(path.size(), sizeof address.sun_path);
  std::copy(path.begin(), path.end(), address.sun_path);
  ASSERT_EQ(::bind(socket, reinterpret_cast<const sockaddr*>(&address), sizeof address), 0);
  write_text(directory / "server.conf", "[server]\nstore = store\nlisten = 127.0.0.1:0\n");
  Process server({VITEFA_PROGRAM, "server", "--config", "server.conf"}, directory.path(), {"NOTIFY_SOCKET=" + path});
  pollfd waiting{socket, POLLIN, 0};
  ASSERT_EQ(::poll(&waiting, 1, 20000), 1);
  char text[100] = {};
  EXPECT_EQ(::recv(socket, text, sizeof text - 1, 0), 7);
  EXPECT_STREQ(text, "READY=1");
  EXPECT_NE(server.out().find("ready"), std::string::npos);
  EXPECT_EQ(server.stop(), 0);
  ::close(socket);
}

TEST_F(RunningServer, OnChangeRunsAProgram) {
  write_text(directory / "hook", "#!/bin/sh\necho \"$VITEFA_ENVIRONMENT $VITEFA_REVISION $(cat)\" >> hook.out\nexit 3\n");
  ::chmod((directory / "hook").c_str(), 0755);
  auto agent = site.start_agent("one", "shop", "on_change = " + (directory / "hook") + "\n");
  site.ok({"set", "shop", "a", "1"});
  ASSERT_TRUE(eventually([&] { return read_text(directory / "hook.out") == "shop 1 a\n"; })) << agent->err();
  EXPECT_TRUE(eventually([&] { return agent->err().find("with status 3") != std::string::npos; }));
  EXPECT_EQ(agent->stop(), 0);
}

// ---- Followers ----

TEST_F(RunningServer, FollowerAndPromotion) {
  site.ok({"set", "shop", "a", "1"});
  site.ok({"key", "add", "second", "--role", "follower"});
  site.ok({"key", "add", "agent", "--role", "agent"});
  write_text(directory / "follower.conf",
             "[server]\nrole = follower\nprimary = " + site.address + "\nstore = copy\nlisten = 127.0.0.1:0\nkey_file = second.key\n");
  auto follower = site.start({"server", "--config", "follower.conf"});
  const std::string address = Site::address_in(follower->out());
  ASSERT_FALSE(address.empty()) << follower->err();
  EXPECT_TRUE(eventually([&] { return site.run({"get", "shop", "a", "--server", address}).out == "1\n"; }));
  const std::string status = site.ok({"status", "--server", address});
  EXPECT_NE(status.find("name: second\nrole: follower\n"), std::string::npos) << status;
  EXPECT_NE(status.find("primary: " + site.address + ", connected"), std::string::npos) << status;
  EXPECT_NE(status.find("behind the primary: 0 changes\n"), std::string::npos) << status;
  site.fails(1, "the primary is " + site.address, {"set", "shop", "a", "2", "--server", address});
  site.ok({"set", "shop", "a", "2", "--server", address, "--server", site.address});  // finds the primary in the list
  EXPECT_TRUE(eventually([&] { return site.run({"get", "shop", "a", "--server", address}).out == "2\n"; }));
  site.fails(1, "in use", {"promote", "--store", "copy", "--yes"});
  site.server->stop(SIGKILL);
  EXPECT_EQ(site.ok({"get", "shop", "a", "--server", address}), "2\n");
  EXPECT_TRUE(eventually([&] { return site.ok({"status", "--server", address}).find("not connected") != std::string::npos; }));

  // An agent that starts now is served by the follower.
  auto agent = site.start_agent("one", "shop", "server = " + site.address + "\nserver = " + address + "\n");
  EXPECT_TRUE(eventually([&] { return site.run({"read", "a", "--shm", "one.shm"}).out == "2\n"; }));
  EXPECT_EQ(follower->stop(), 0);
  site.fails(2, "--yes", {"promote", "--store", "copy"});
  write_text(directory / "promoted.conf", "[server]\nstore = copy\nlisten = " + address + "\n");
  site.fails(1, "vitefa promote", {"server", "--config", "promoted.conf"});
  site.ok({"promote", "--store", "copy", "--yes"});
  site.fails(1, "primary already", {"promote", "--store", "copy", "--yes"});
  site.fails(1, "nothing", {"promote", "--store", "nothing", "--yes"});
  follower = site.start({"server", "--config", "promoted.conf"});
  site.ok({"set", "shop", "a", "3", "--server", address});
  EXPECT_TRUE(eventually([&] { return site.run({"read", "a", "--shm", "one.shm"}).out == "3\n"; }));
}

// The limits of the server are not known to 'promote', so it must not drop anything because of them.
TEST_F(Program, PromotionKeepsTheHistory) {
  constexpr std::uint64_t kChanges = 1200;  // more than the default of `history`
  std::filesystem::create_directory(directory / "copy");
  DiskDirectory copy(directory / "copy");
  StoreInfo info;
  info.id = 7;
  info.role = ServerRole::follower;
  info.server_name = "second";
  Store::create(copy, info, {{"admin", Role::admin, {}, std::string(32, 'k'), 0}});
  const Rules rules{5000, std::uint64_t{64} << 20};
  std::uint64_t number = 0;
  const auto random = [&] { return ++number; };
  {
    Store store(copy, rules, random);
    store.add_environment("shop", 1);
    for (std::uint64_t i = 1; i <= kChanges; ++i) store.change("shop", {{"a", false, ValueType::string, std::to_string(i), {}}}, false, 2, "admin", "");
  }
  site.ok({"promote", "--store", "copy", "--yes"});
  const Store promoted(copy, rules, random);
  EXPECT_EQ(promoted.data().info().role, ServerRole::primary);
  EXPECT_EQ(promoted.data().require("shop").history.size(), kChanges);
}

// ---- Sudden ends ----

// Every write fails here, as on a full disk. What was begun is removed, so that the same command works afterwards.
TEST_F(Program, InitOnAFullDisk) {
  // The limit counts for every file, also for one that takes the message: it has to leave through a pipe.
  const std::string small = "{ ( ulimit -f 0; exec '" VITEFA_PROGRAM "' init store --name main ); echo \"status $?\"; } 2>&1 | cat";
  Process process({"/bin/sh", "-c", small}, directory.path());
  EXPECT_EQ(process.wait(), 0) << process.err();
  EXPECT_NE(process.out().find("File too large"), std::string::npos) << process.out();
  EXPECT_NE(process.out().find("status 1\n"), std::string::npos) << process.out();
  site.init();
}

TEST_F(Program, WatchCanBeEndedWhileItConnects) {
  const int silent = ::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
  sockaddr_in address{};
  address.sin_family = AF_INET;
  address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  socklen_t length = sizeof address;
  ASSERT_EQ(::bind(silent, reinterpret_cast<sockaddr*>(&address), sizeof address), 0);
  ASSERT_EQ(::listen(silent, 8), 0);
  ASSERT_EQ(::getsockname(silent, reinterpret_cast<sockaddr*>(&address), &length), 0);
  site.init();
  Process watch({VITEFA_PROGRAM, "watch", "shop", "--key", "store/admin.key", "--server", "127.0.0.1:" + std::to_string(ntohs(address.sin_port))},
                directory.path());
  // The connection has arrived, but nobody will ever answer.
  pollfd waiting{silent, POLLIN, 0};
  ASSERT_EQ(::poll(&waiting, 1, 20000), 1);
  const auto begin = std::chrono::steady_clock::now();
  const int status = watch.stop(SIGINT);
  EXPECT_TRUE(status == 130 || status == 1000 + SIGINT) << status;
  EXPECT_LT(std::chrono::steady_clock::now() - begin, milliseconds(2500));
  ::close(silent);
}

TEST_F(Program, ServerThatLeavesRightAfterTheGreeting) {
  // The greeting and the end of the connection arrive together, before the command has had a look at anything else.
  site.init();
  const KeyFile key = read_key_file(directory / "store/admin.key");
  const int listener = ::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
  sockaddr_in address{};
  address.sin_family = AF_INET;
  address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  socklen_t length = sizeof address;
  ASSERT_EQ(::bind(listener, reinterpret_cast<sockaddr*>(&address), sizeof address), 0);
  ASSERT_EQ(::listen(listener, 8), 0);
  ASSERT_EQ(::getsockname(listener, reinterpret_cast<sockaddr*>(&address), &length), 0);
  Process get({VITEFA_PROGRAM, "get", "shop", "x", "--key", "store/admin.key", "--server", "127.0.0.1:" + std::to_string(ntohs(address.sin_port))},
              directory.path());
  pollfd waiting{listener, POLLIN, 0};
  ASSERT_EQ(::poll(&waiting, 1, 20000), 1);
  Loop loop;
  const auto tls = TlsContext::server([&](const std::string&) { return std::optional<std::string>(key.secret); });
  Fd socket(::accept4(listener, nullptr, nullptr, SOCK_CLOEXEC | SOCK_NONBLOCK));
  const int accepted = socket.get();
  const auto channel = Channel::create(loop, std::move(socket), tls, true);
  Channel::Events events;
  events.message = [&](MessageKind, const std::string&) {
    const int one = 1;  // held back until the connection is closed, so that both leave in one packet
    ::setsockopt(accepted, IPPROTO_TCP, TCP_CORK, &one, sizeof one);
    channel->send(MessageKind::welcome, Welcome{"main", ServerRole::primary, 15000});
    channel->fail(Status::ok, "");
  };
  channel->start(std::move(events));
  const auto end = std::chrono::steady_clock::now() + milliseconds(20000);
  while (get.running() && std::chrono::steady_clock::now() < end) loop.run_once(10);
  ASSERT_FALSE(get.running()) << "the command waits for an answer that can not come";
  EXPECT_EQ(get.wait(), 5) << get.err();
  ::close(listener);
}

TEST_F(RunningServer, KilledServerKeepsEveryConfirmedChange) {
  std::mt19937 random(17);
  std::uint64_t confirmed = 0;
  for (int round = 0; round < 8; ++round) {
    std::atomic<bool> stop{false};
    std::thread killer([&] {
      std::this_thread::sleep_for(milliseconds(20 + random() % 60));
      stop = true;
      site.server->send(SIGKILL);
    });
    std::uint64_t tried = confirmed;
    while (!stop) {
      ++tried;
      const Result result = site.run({"set", "shop", "counter", std::to_string(tried)});
      if (result.status == 0) {
        confirmed = tried;
      } else {
        EXPECT_EQ(result.status, 5) << result;
        break;
      }
    }
    killer.join();
    site.server->wait();
    site.start_server();
    const Result found = site.run({"get", "shop", "counter"});
    const std::uint64_t value = found.status == 0 ? std::stoull(found.out) : 0;
    EXPECT_TRUE(value == confirmed || value == tried) << value << " after " << confirmed << " and " << tried;
    confirmed = value;
  }
  EXPECT_GT(confirmed, 0U);
}

TEST_F(RunningServer, BackupIsACopyOfTheFile) {
  std::atomic<bool> stop{false};
  std::thread writer([&] {
    for (int i = 1; !stop; ++i) site.run({"set", "shop", "n" + std::to_string(i % 5), std::to_string(i) + std::string(2000, 'x')});
  });
  // Copies made while the server writes. Each one opens and has the state of some moment.
  for (int i = 0; i < 10; ++i) {
    std::this_thread::sleep_for(milliseconds(5));
    const std::string copy = "backup" + std::to_string(i);
    std::filesystem::create_directory(directory / copy);
    std::filesystem::copy_file(directory / "store/store.vfa", directory / (copy + "/store.vfa"));
  }
  stop = true;
  writer.join();
  for (int i = 0; i < 10; ++i) {
    write_text(directory / "backup.conf", "[server]\nstore = backup" + std::to_string(i) + "\nlisten = 127.0.0.1:0\n");
    const auto server = site.start({"server", "--config", "backup.conf"});
    const std::string address = Site::address_in(server->out());
    ASSERT_FALSE(address.empty()) << server->err();
    EXPECT_EQ(site.ok({"env", "list", "--server", address}), "shop\n");
  }
}

TEST_F(RunningServer, KilledAgentNeverHarmsReaders) {
  const auto checksum = [](const std::string& text) {
    std::uint32_t sum = 1;
    for (const char c : text) sum = sum * 31 + static_cast<unsigned char>(c);
    return sum;
  };
  const auto make = [&](int number) {
    const std::string body = std::to_string(number) + ":" + std::string(static_cast<std::size_t>(number * 131 % 30000), static_cast<char>('a' + number % 26));
    return std::to_string(checksum(body)) + "=" + body;
  };
  const auto put = [&](int number) {
    // Two settings in one revision.
    write_text(directory / "pair.json", "{\"format\": \"vitefa-export-1\", \"settings\": [{\"name\": \"a\", \"value\": \"" + make(number) +
                                            "\"}, {\"name\": \"b\", \"value\": \"" + make(number) + "\"}]}");
    site.ok({"apply", "shop", "pair.json"});
  };
  put(1);
  auto agent = site.start_agent("one", "shop");
  ASSERT_TRUE(eventually([&] { return site.run({"read", "a", "--shm", "one.shm"}).status == 0; }));
  std::atomic<bool> stop{false};
  std::atomic<int> failures{0};
  std::atomic<int> newest{0};
  std::atomic<std::uint64_t> reads{0};
  std::vector<std::thread> readers;
  for (int i = 0; i < 4; ++i) {
    readers.emplace_back([&] {
      const Reader reader = Reader::from_file(directory / "one.shm");
      std::uint64_t last = 0;
      while (!stop) {
        const ReadSnapshot snapshot = reader.snapshot();
        const auto a = snapshot.get("a");
        const auto b = snapshot.get("b");
        if (!a || !b || *a != *b || snapshot.revision() < last) {
          ++failures;
          continue;
        }
        last = snapshot.revision();
        const std::string text(*a);
        const std::size_t equal = text.find('=');
        const std::string body = text.substr(equal + 1);
        if (std::to_string(checksum(body)) != text.substr(0, equal)) ++failures;
        int number = std::stoi(body);
        int seen = newest;
        while (seen < number && !newest.compare_exchange_weak(seen, number)) {
        }
        ++reads;
        reader.wait(last, milliseconds(5));
      }
    });
  }
  std::mt19937 random(23);
  int number = 1;
  for (int round = 0; round < 15; ++round) {
    for (int i = 0; i < 4; ++i) put(++number);
    std::this_thread::sleep_for(milliseconds(random() % 8));
    agent->stop(SIGKILL);
    agent = site.start({"agent", "--config", "one.conf"});
    EXPECT_NE(agent->out().find("ready"), std::string::npos) << agent->err();
  }
  put(++number);
  EXPECT_TRUE(eventually([&] { return newest == number; })) << newest << " of " << number;
  stop = true;
  for (std::thread& reader : readers) reader.join();
  EXPECT_EQ(failures, 0);
  EXPECT_GT(reads, 50U);
}

}  // namespace
}  // namespace vitefa::test
