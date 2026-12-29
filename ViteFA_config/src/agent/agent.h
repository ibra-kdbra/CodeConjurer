#pragma once

#include <memory>
#include <string>
#include <vector>

#include "agent/hook.h"
#include "agent/publisher.h"
#include "core/config.h"
#include "core/patience.h"
#include "net/dialer.h"
#include "system/log.h"

namespace vitefa {

// Keeps the settings of one environment in shared memory. The constructor publishes the last known state, or throws
// Error if shared memory, cache or key can not be used.
class Agent {
 public:
  Agent(Loop& loop, const AgentConfig& config, Log& log);
  ~Agent();
  Agent(const Agent&) = delete;
  Agent& operator=(const Agent&) = delete;

  std::vector<std::string> reconfigure(const AgentConfig& config);
  void child_ended() { hook_.child_ended(); }
  void save();  // writes the cache file if it is not up to date

  const Position& position() const { return position_; }
  bool connected() const { return channel_ != nullptr; }

 private:
  enum class Publication { done, too_small, failed };

  void restore();
  void begin_round();
  void dial_next();
  void on_connected(std::shared_ptr<Channel> channel);
  void on_message(MessageKind kind, const std::string& content);
  void on_update(const Update& update);
  void leave(const std::string& reason);
  void drop_channel();
  void report(const std::string& reason);
  void take_state(const Position& position, SettingSet settings, const std::set<std::string>& names);
  Publication publish();
  void save_later(std::int64_t delay);

  Loop& loop_;
  AgentConfig config_;
  Log& log_;
  std::string name_;
  KeyFile key_;
  Fd lock_;
  std::unique_ptr<Publisher> publisher_;
  Hook hook_;

  // What the server sent, which can be ahead of what is published if there is not enough space.
  Position position_;
  SettingSet settings_;
  Position published_;
  std::set<std::string> unpublished_names_;
  Loop::Timer publish_timer_;

  std::unique_ptr<Dialer> dialer_;
  std::shared_ptr<Channel> channel_;
  std::size_t first_server_ = 0;  // of this round
  std::size_t tried_ = 0;
  std::size_t server_ = 0;
  std::optional<std::size_t> takeover_;  // the server whose lower state is accepted
  Backoff backoff_;
  LowerStateJudge judge_;
  Loop::Timer round_timer_;
  std::string last_problem_;

  bool saved_ = true;
  Loop::Timer save_timer_;
  std::string save_problem_;  // the last one, which is logged only once
};

}  // namespace vitefa
