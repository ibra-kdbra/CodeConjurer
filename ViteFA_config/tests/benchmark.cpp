// Measures the times that README.md names. Server and agents run in this process, each agent with its own encrypted
// connection, its own shared memory file and its own cache file.
// Usage: vitefa_benchmark [AGENTS [CHANGES]]
#include <algorithm>
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <iostream>

#include "service_support.h"
#include "vitefa/reader.hpp"

namespace {

using namespace vitefa;
using namespace vitefa::test;
using Time = std::chrono::steady_clock::time_point;

Time now() { return std::chrono::steady_clock::now(); }
double milliseconds_between(Time from, Time to) { return std::chrono::duration<double, std::milli>(to - from).count(); }

void print_times(const std::string& what, std::vector<double> times) {
  std::sort(times.begin(), times.end());
  const auto at = [&](double part) { return times[static_cast<std::size_t>(part * static_cast<double>(times.size() - 1))]; };
  std::cout << what << ": median " << at(0.5) << " ms, 99% " << at(0.99) << " ms, longest " << times.back() << " ms\n";
}

bool all_at(const std::vector<std::unique_ptr<Agent>>& agents, std::uint64_t revision) {
  return std::all_of(agents.begin(), agents.end(), [&](const auto& agent) { return agent->position().revision == revision; });
}

ChangeRequest one_change(const std::string& name, const std::string& value) {
  ChangeRequest request;
  request.environment = "shop";
  Edit edit;
  edit.name = name;
  edit.value = value;
  request.edits.push_back(edit);
  return request;
}

int run(std::size_t count, std::uint64_t changes) {
  const TemporaryDirectory directory;
  Loop loop;
  Log log(LogLevel::error, Clock::system());
  make_store(directory / "store");
  Server server(loop, server_config(directory / "store"), log);
  const Endpoint endpoint = server.addresses().at(0);
  Peer admin(loop, endpoint, "admin", Purpose::administration);
  if (!admin.connect() || !admin.environment(MessageKind::add_environment, "shop")) return 1;

  const Time begin = now();
  std::vector<std::unique_ptr<Agent>> agents;
  for (std::size_t i = 0; i < count; ++i) {
    agents.push_back(std::make_unique<Agent>(loop, agent_config(directory, "a" + std::to_string(i), {endpoint}), log));
    loop.run_once(0);
  }
  if (!run_until(loop, [&] {
        return std::all_of(agents.begin(), agents.end(), [](const auto& agent) { return agent->position().identity.sequence != 0; });
      })) {
    return 1;
  }
  std::cout << count << " agents connected after " << milliseconds_between(begin, now()) << " ms\n";

  std::vector<double> from_confirmation;
  std::vector<double> from_request;
  for (std::uint64_t revision = 1; revision <= changes; ++revision) {
    const Time sent = now();
    admin.channel->send(MessageKind::change, one_change("value", std::to_string(revision) + std::string(90, 'x')));
    if (!run_until(loop, [&] { return !admin.messages.empty(); })) return 1;
    const Time confirmed = now();
    admin.messages.clear();
    if (!run_until(loop, [&] { return all_at(agents, revision); })) return 1;
    const Time visible = now();
    from_confirmation.push_back(milliseconds_between(confirmed, visible));
    from_request.push_back(milliseconds_between(sent, visible));
  }
  print_times("one change, from its confirmation until all " + std::to_string(count) + " shared memories have it", from_confirmation);
  print_times("the same, from sending the request", from_request);

  // Reading by an application.
  agents.resize(1);
  {
    const Reader reader = Reader::from_file(directory / "a0.shm");
    vitefa_reader* raw = nullptr;
    if (vitefa_open_file((directory / "a0.shm").c_str(), &raw) != VITEFA_OK) return 1;
    constexpr int kReads = 2000000;
    char buffer[200];
    std::size_t sum = 0;
    Time start = now();
    for (int i = 0; i < kReads; ++i) {
      if (vitefa_get(raw, "value", buffer, sizeof buffer, nullptr) == VITEFA_OK) sum += static_cast<unsigned char>(buffer[0]);
    }
    std::cout << "one read of a value of about 100 bytes in C: " << milliseconds_between(start, now()) * 1e6 / kReads << " ns\n";
    start = now();
    for (int i = 0; i < kReads; ++i) sum += reader.changed_since(1) ? 1 : 0;
    std::cout << "asking whether anything has changed: " << milliseconds_between(start, now()) * 1e6 / kReads << " ns\n";
    if (sum == 0) return 1;
    vitefa_close(raw);
  }

  // The complete state of a large environment for a new agent.
  ChangeRequest large;
  large.environment = "shop";
  for (int i = 0; i < 10000; ++i) large.edits.push_back(one_change("setting-" + std::to_string(i), std::string(100, 'v')).edits.front());
  if (admin.ask(MessageKind::change, large).first != MessageKind::done) return 1;
  const Time start = now();
  Agent late(loop, agent_config(directory, "late", {endpoint}), log);
  if (!run_until(loop, [&] { return late.position().revision == changes + 1; })) return 1;
  std::cout << "a new agent has 10000 settings of 100 bytes after " << milliseconds_between(start, now()) << " ms\n";
  return 0;
}

}  // namespace

int main(int argc, char** argv) {
  std::signal(SIGPIPE, SIG_IGN);
  const int agents = argc > 1 ? std::atoi(argv[1]) : 100;
  const int changes = argc > 2 ? std::atoi(argv[2]) : 200;
  if (agents < 1 || changes < 1) {
    std::cerr << "Usage: vitefa_benchmark [AGENTS [CHANGES]]\n";
    return 2;
  }
  std::cout.precision(3);
  return run(static_cast<std::size_t>(agents), static_cast<std::uint64_t>(changes));
}
