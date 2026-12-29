#include "core/config.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <fstream>
#include <sstream>

#include "core/error.h"
#include "core/text.h"

namespace vitefa {
namespace {

using Problems = std::vector<std::string>;

Config parse(std::string_view text, Problems& problems) { return parse_config(text, "/etc/x.conf", problems); }

Problems problems_of(std::string_view text) {
  Problems problems;
  parse(text, problems);
  return problems;
}

TEST(ConfigFile, ServerDefaults) {
  Problems problems;
  const Config config = parse("[server]\nstore = /var/lib/v\n", problems);
  EXPECT_EQ(problems, Problems{});
  ASSERT_TRUE(config.server);
  EXPECT_FALSE(config.agent);
  EXPECT_FALSE(config.client);
  const ServerConfig& server = *config.server;
  EXPECT_EQ(server.role, ServerRole::primary);
  EXPECT_EQ(server.store, "/var/lib/v");
  ASSERT_EQ(server.listen.size(), 2U);
  EXPECT_EQ(server.listen[0].text(), "127.0.0.1:20000");
  EXPECT_EQ(server.listen[1].text(), "[::1]:20000");
  EXPECT_EQ(server.max_connections, 10000U);
  EXPECT_EQ(server.max_environment_size, 64U << 20);
  EXPECT_EQ(server.history, 1000U);
  EXPECT_EQ(server.heartbeat, 15000);
  EXPECT_EQ(server.log_level, LogLevel::info);
  EXPECT_EQ(server.log_file, "");
}

TEST(ConfigFile, EveryServerOption) {
  Problems problems;
  const Config config = parse(
      "# comment\n[server]\nrole = follower\nprimary = main.example\nstore=data # comment\nlisten = 0.0.0.0:0\n"
      "listen = [::]:7\nkey_file = f.key\nmax_connections = 5\nmax_environment_size = 1M\nhistory = 1\nheartbeat = 500ms\n"
      "log_level = debug\nlog_file = /l#g\n",
      problems);
  EXPECT_EQ(problems, Problems{});
  const ServerConfig& server = config.server.value();
  EXPECT_EQ(server.role, ServerRole::follower);
  EXPECT_EQ(server.primary->text(), "main.example:20000");
  EXPECT_EQ(server.store, "/etc/data");
  EXPECT_EQ(server.listen.size(), 2U);
  EXPECT_EQ(server.listen[1].text(), "[::]:7");
  EXPECT_EQ(server.key_file, "/etc/f.key");
  EXPECT_EQ(server.max_connections, 5U);
  EXPECT_EQ(server.max_environment_size, 1U << 20);
  EXPECT_EQ(server.history, 1U);
  EXPECT_EQ(server.heartbeat, 500);
  EXPECT_EQ(server.log_level, LogLevel::debug);
  EXPECT_EQ(server.log_file, "/l#g");
}

TEST(ConfigFile, EveryAgentOption) {
  Problems problems;
  std::string text = "[agent]\nenvironment = shop\nkey_file = /k\nname = web 1\nshm_file = /dev/shm/x\nshm_size = 2M\nshm_mode = 0600\n"
                     "shm_group = www\ncache_file = /c\non_change = /bin/true\non_change_timeout = 5s\ntakeover_delay = 1s\n";
  for (int i = 0; i < 20; ++i) text += "server = s" + std::to_string(i) + "\n";
  const Config config = parse(text, problems);
  EXPECT_EQ(problems, Problems{});
  const AgentConfig& agent = config.agent.value();
  EXPECT_EQ(agent.servers.size(), 20U);
  EXPECT_EQ(agent.servers[19].text(), "s19:20000");
  EXPECT_EQ(agent.environment, "shop");
  EXPECT_EQ(agent.name, "web 1");
  EXPECT_EQ(agent.shm_file, "/dev/shm/x");
  EXPECT_EQ(agent.shm_size, 2U << 20);
  EXPECT_EQ(agent.shm_mode, 0600U);
  EXPECT_EQ(agent.shm_group, "www");
  EXPECT_EQ(agent.cache_file, "/c");
  EXPECT_EQ(agent.on_change, "/bin/true");
  EXPECT_EQ(agent.on_change_timeout, 5000);
  EXPECT_EQ(agent.takeover_delay, 1000);
}

TEST(ConfigFile, AgentDefaults) {
  Problems problems;
  const Config config = parse("[agent]\nserver = a\nenvironment = ENV-1\nkey_file = /k\n", problems);
  EXPECT_EQ(problems, Problems{});
  EXPECT_EQ(config.agent->shm_file, "/dev/shm/vitefa-ENV-1");
  EXPECT_EQ(config.agent->cache_file, "/var/lib/vitefa/ENV-1.cache");
  EXPECT_EQ(config.agent->shm_mode, 0640U);
  EXPECT_FALSE(config.agent->shm_size);
  EXPECT_EQ(config.agent->takeover_delay, 60000);
}

TEST(ConfigFile, AllProblemsAtOnce) {
  const Problems expected = {
      "/etc/x.conf:2: unknown name 'stroe' in section [server], did you mean 'store'?",
      "/etc/x.conf:4: 'history' was already set in line 3",
      "/etc/x.conf:5: expected 'name = value'",
      "/etc/x.conf:6: 'heartbeat' has no value",
      "/etc/x.conf:11: unknown section [servr], expected [server], [agent] or [client]",
      "/etc/x.conf:1: section [server] needs a line 'store = ...'",
      "/etc/x.conf:7: listen: address '::1:5' has several colons; an IPv6 address needs brackets: [::1]:20000",
      "/etc/x.conf:9: max_connections: '0' is not a number from 1 to 1000000",
      "/etc/x.conf:8: max_environment_size: '64MB' is not a size from 1K to 1G, for example 512K or 64M",
      "/etc/x.conf:10: log_level: 'loud' is not one of error, warning, info, debug",
  };
  EXPECT_EQ(problems_of("[server]\nstroe = a\nhistory = 1\nhistory = 2\nhello\nheartbeat =\nlisten = ::1:5\nmax_environment_size = 64MB\n"
                        "max_connections = 0\nlog_level = loud\n[servr]\nx = 1\n"),
            expected);
}

TEST(ConfigFile, RefusedValues) {
  const auto refused = [](const std::string& section, const std::string& line) {
    const std::string base = section == "server" ? "store = /s\n" : "server = a\nenvironment = e\nkey_file = /k\n";
    const Problems problems = problems_of("[" + section + "]\n" + base + line + "\n");
    ASSERT_EQ(problems.size(), 1U) << line;
    EXPECT_EQ(problems[0].rfind("/etc/x.conf:" + std::string(section == "server" ? "3" : "5") + ": ", 0), 0U) << problems[0];
  };
  for (const char* line : {"heartbeat = 15", "heartbeat = 0s", "heartbeat = -1s", "heartbeat = 99h", "history = ten", "history = 5x", "history = -1", "history = 0",
                           "max_environment_size = 2G", "role = boss", "listen = a:70000", "listen = a:", "listen = [::1", "primary = x",
                           "key_file = x"}) {
    refused("server", line);
  }
  for (const char* line : {"shm_mode = 640", "shm_mode = 0666", "shm_mode = 0750", "shm_mode = 0899", "shm_size = 1", "on_change = reload.sh",
                           "on_change_timeout = 0s", "takeover_delay = soon"}) {
    refused("agent", line);
  }
  EXPECT_EQ(problems_of("[server]\nrole = follower\nstore = s\n").size(), 2U);  // primary and key_file
  EXPECT_EQ(problems_of("store = x\n").size(), 1U);
  EXPECT_EQ(problems_of("[server\n").size(), 1U);
  EXPECT_EQ(problems_of("[server]\nstore = a\n[server]\n").size(), 1U);
  EXPECT_EQ(problems_of("[server]\nstore = \xFF\n"), Problems{"/etc/x.conf:2: not valid UTF-8"});
  EXPECT_EQ(problems_of("[agent]\nserver = a\nkey_file = k\nenvironment = -x\n").size(), 1U);
}

TEST(ConfigFile, Addresses) {
  EXPECT_EQ(parse_endpoint("host").text(), "host:20000");
  EXPECT_EQ(parse_endpoint("192.0.2.1:1").text(), "192.0.2.1:1");
  EXPECT_EQ(parse_endpoint("[2001:db8::1]").text(), "[2001:db8::1]:20000");
  EXPECT_EQ(parse_endpoint("[::1]:65535").text(), "[::1]:65535");
  for (const char* bad : {"", ":1", "a b", "[::1]x", "[]:1", "::1", "a:65536", "a:1x", "a:-1", "a/b"}) EXPECT_THROW(parse_endpoint(bad), Error) << bad;
}

TEST(KeyFiles, BothWays) {
  const KeyFile key{"web-1", std::string(32, '\x7F')};
  const KeyFile read = parse_key_file(format_key_file(key), "k");
  EXPECT_EQ(read.name, key.name);
  EXPECT_EQ(read.secret, key.secret);
  const std::string hex64(64, 'a');
  for (const std::string& bad : std::vector<std::string>{"", "name = a\n", "secret = " + hex64, "name = a\nsecret = " + hex64.substr(2),
                                 "name = a\nsecret = " + hex64 + "\nsecret = " + hex64, "name = a b\nsecret = " + hex64, "x\n"}) {
    try {
      parse_key_file(bad, "k");
      ADD_FAILURE() << bad;
    } catch (const Error& error) {
      EXPECT_EQ(std::string(error.what()).find("aaaa"), std::string::npos) << "the secret is in the message";
    }
  }
}

// The delivered example files name each option with its real default, or without a default where there is none.
TEST(ExampleFiles, StateTheDefaults) {
  for (const std::string section : {"server", "agent", "client"}) {
    std::ifstream file(std::string(VITEFA_SOURCE_DIR) + "/examples/" + section + ".conf");
    ASSERT_TRUE(file) << section;
    std::stringstream content;
    content << file.rdbuf();
    std::string line;
    std::vector<std::string> found;
    std::string expected_default;
    while (std::getline(content, line)) {
      if (line.rfind("# Default: ", 0) == 0) expected_default = line.substr(11);
      const std::string assignment = line.rfind("#", 0) == 0 && line.rfind("# ", 0) != 0 ? line.substr(1) : line;
      const std::size_t equal = assignment.find(" = ");
      if (equal == std::string::npos || line.rfind("# ", 0) == 0) continue;
      const std::string name = assignment.substr(0, equal);
      for (const ConfigField& field : config_fields()) {
        if (section != field.section || name != field.name) continue;
        EXPECT_EQ(expected_default, field.fallback ? field.fallback : "") << section << " " << name;
        found.push_back(name);
      }
      expected_default.clear();
    }
    for (const ConfigField& field : config_fields()) {
      if (section != field.section) continue;
      EXPECT_EQ(std::count(found.begin(), found.end(), field.name), 1) << section << " " << field.name;
    }
    Problems problems;
    parse_config(content.str(), "example", problems);
    EXPECT_EQ(problems, Problems{}) << section;
  }
}

}  // namespace
}  // namespace vitefa
