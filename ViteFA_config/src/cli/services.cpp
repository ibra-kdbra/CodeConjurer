#include <dirent.h>
#include <fcntl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <iostream>

#include "agent/agent.h"
#include "cli/arguments.h"
#include "cli/client.h"
#include "core/text.h"
#include "server/server.h"

namespace vitefa {
namespace {

// Tells systemd that the service is ready, if it was started by it.
void notify_ready() {
  const char* path = std::getenv("NOTIFY_SOCKET");
  sockaddr_un address{};
  address.sun_family = AF_UNIX;
  if (path == nullptr || path[0] == '\0' || std::strlen(path) >= sizeof address.sun_path) return;
  std::memcpy(address.sun_path, path, std::strlen(path));
  if (address.sun_path[0] == '@') address.sun_path[0] = '\0';
  const Fd socket(::socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC, 0));
  const auto length = static_cast<socklen_t>(offsetof(sockaddr_un, sun_path) + std::strlen(path));
  if (socket) ::sendto(socket.get(), "READY=1", 7, MSG_NOSIGNAL, reinterpret_cast<const sockaddr*>(&address), length);
}

// One line on standard output. Nobody may be listening there, which is no reason to end a service.
void announce(const std::string& text) {
  try {
    Output out;
    out << "ready, " + text + "\n";
    out.flush();
  } catch (const Error&) {
  }
  notify_ready();
}

std::string required(const Arguments& arguments, const char* option) {
  const auto value = arguments.get(option);
  if (!value || value->empty()) throw Error(Status::usage, std::string("'") + arguments.command->name + "' needs the option --" + option);
  return *value;
}

template <class Section>
const Section& section_of(const std::optional<Section>& section, const std::string& file, const char* name) {
  if (!section) throw Error(Status::usage, file + ": there is no section [" + name + "]");
  return *section;
}

// What SIGHUP does for both services. A fault anywhere leaves everything as it was.
template <class Section, class Service>
void reload(const std::string& file, Log& log, std::optional<Section> Config::*section, const char* name, Service& service) {
  try {
    const Config config = load_config(file);
    const Section& next = section_of(config.*section, file, name);
    Fd log_file = Log::open_file(next.log_file);
    const std::vector<std::string> fixed = service.reconfigure(next);
    log.use(std::move(log_file), next.log_level);
    log.info("configuration was read again");
    for (const std::string& option : fixed) log.warning("a changed '" + option + "' has no effect before the next start");
  } catch (const Error& problem) {
    log.error(std::string("the configuration stays as it was: ") + problem.what());
  }
}

}  // namespace

int run_init(const Arguments& arguments) {
  const std::string name = required(arguments, "name");
  const std::string problem = check_key_name(name);
  if (!problem.empty()) throw Error(Status::usage, "server name: " + problem);
  const std::string& path = arguments.values.at(0);
  if (::mkdir(path.c_str(), 0700) != 0) {
    if (errno != EEXIST) throw Error(Status::refused, "cannot create directory '" + path + "': " + error_text(errno));
    DIR* const entries = ::opendir(path.c_str());
    if (entries == nullptr) throw Error(Status::refused, "cannot open directory '" + path + "': " + error_text(errno));
    bool empty = true;
    while (const dirent* entry = ::readdir(entries)) {
      const std::string_view found = entry->d_name;
      empty = empty && (found == "." || found == "..");
    }
    ::closedir(entries);
    if (!empty) throw Error(Status::refused, "directory '" + path + "' is not empty");
  }
  const KeyFile admin{"admin", random_bytes(kMinSecret)};
  const std::string key_path = path + "/admin.key";
  try {
    replace_file(key_path, format_key_file(admin), {0600, static_cast<gid_t>(-1), true});
    StoreInfo info;
    info.id = random_number() | 1;
    info.server_name = name;
    DiskDirectory directory(path);
    Store::create(directory, info, {{admin.name, Role::admin, {}, admin.secret, Clock::system().wall()}});
  } catch (const StorageError& failure) {
    // The directory was empty before, and only an empty one is accepted the next time.
    for (const char* name : {"admin.key", Store::kNewFile}) ::unlink((path + "/" + name).c_str());
    throw Error(Status::refused, failure.what());
  }
  Output out;
  out << "store: " + path + "\nadministrator key: " + key_path + "\n";
  out.flush();
  return 0;
}

int run_server(const Arguments& arguments) {
  const std::string file = required(arguments, "config");
  const Config config = load_config(file);
  const ServerConfig& settings = section_of(config.server, file, "server");
  Log log(settings.log_level, Clock::system());
  log.use(Log::open_file(settings.log_file), settings.log_level);
  Loop loop;
  std::unique_ptr<Server> server;
  bool stopping = false;
  const SignalWatch signals(loop, {SIGTERM, SIGINT, SIGHUP}, [&](int signal) {
    if (signal == SIGHUP) return reload(file, log, &Config::server, "server", *server);
    if (std::exchange(stopping, true)) return;
    log.info("stopping");
    server->shut_down([&] { loop.stop(); });
  });
  try {
    server = std::make_unique<Server>(loop, settings, log);
  } catch (const Error& problem) {
    if (!settings.log_file.empty()) log.error(problem.what());
    throw;
  }
  std::string addresses;
  for (const Endpoint& endpoint : server->addresses()) addresses += (addresses.empty() ? "" : ", ") + endpoint.text();
  log.info(std::string(settings.role == ServerRole::primary ? "primary" : "follower") + " is listening on " + addresses);
  announce("listening on " + addresses);
  loop.run();
  log.info("stopped");
  return 0;
}

int run_agent(const Arguments& arguments) {
  const std::string file = required(arguments, "config");
  const Config config = load_config(file);
  const AgentConfig& settings = section_of(config.agent, file, "agent");
  Log log(settings.log_level, Clock::system());
  log.use(Log::open_file(settings.log_file), settings.log_level);
  Loop loop;
  std::unique_ptr<Agent> agent;
  const SignalWatch signals(loop, {SIGTERM, SIGINT, SIGHUP, SIGCHLD}, [&](int signal) {
    if (signal == SIGCHLD) return agent->child_ended();
    if (signal == SIGHUP) return reload(file, log, &Config::agent, "agent", *agent);
    log.info("stopping");
    loop.stop();
  });
  try {
    agent = std::make_unique<Agent>(loop, settings, log);
  } catch (const Error& problem) {
    if (!settings.log_file.empty()) log.error(problem.what());
    throw;
  }
  announce("environment " + settings.environment + ", revision " + std::to_string(agent->position().revision) + ", shared memory " +
           settings.shm_file);
  loop.run();
  agent.reset();
  log.info("stopped");
  return 0;
}

int run_check_config(const Arguments& arguments) {
  const std::string& file = arguments.values.at(0);
  const Config config = load_config(file);
  std::string sections;
  if (config.server) sections += " [server]";
  if (config.agent) sections += " [agent]";
  if (config.client) sections += " [client]";
  Output out;
  out << file + ": no problems in" + sections + "\n";
  out.flush();
  return 0;
}

int run_promote(const Arguments& arguments) {
  const std::string path = required(arguments, "store");
  DiskDirectory directory(path);
  try {
    if (!Store::exists(directory)) throw Error(Status::refused, "there is no store at '" + directory.path(Store::kFile) + "'");
    const Fd lock = lock_file(directory.path("lock"));
    if (!lock) throw Error(Status::refused, "store '" + path + "' is in use; stop the follower first");
    Store store(directory, Rules::unlimited(), random_number);
    for (const std::string& warning : store.warnings()) std::cerr << "vitefa: " << warning << "\n";
    if (!arguments.has("yes")) {
      throw Error(Status::usage, "store '" + path + "' would become the one of a primary with the state of record " +
                                     std::to_string(store.data().info().sequence) +
                                     "; changes that the old primary made later are lost, and it must not be started again with its old store; "
                                     "repeat the command with --yes");
    }
    store.promote();
  } catch (const StorageError& problem) {
    throw Error(Status::refused, problem.what());
  }
  if (arguments.verbose()) std::cerr << "store '" << path << "' belongs to a primary now; set 'role = primary' in the configuration\n";
  return 0;
}

}  // namespace vitefa
