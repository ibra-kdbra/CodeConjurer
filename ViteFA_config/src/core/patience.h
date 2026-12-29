#pragma once

#include <algorithm>
#include <cstdint>
#include <functional>
#include <optional>

namespace vitefa {

// Waiting time between two rounds of attempts: doubles from half a second to half a minute. The random part keeps
// thousands of agents that lost the same server from coming back in the same moment.
class Backoff {
 public:
  static constexpr std::int64_t kFirst = 500;
  static constexpr std::int64_t kLast = 30000;

  std::int64_t next(std::uint64_t random) {
    const std::int64_t half = delay_ / 2;
    const std::int64_t result = half + static_cast<std::int64_t>(random % static_cast<std::uint64_t>(half + 1));
    delay_ = std::min(delay_ * 2, kLast);
    return result;
  }
  void reset() { delay_ = kFirst; }

 private:
  std::int64_t delay_ = kFirst;
};

// Decides when an agent gives up a state that no server has. A server that is behind, or that was restored from an
// old copy, must not take anything away at once; but if for some time every server that answers has less, the newer
// state is lost and staying apart for ever would be worse.
class LowerStateJudge {
 public:
  explicit LowerStateJudge(std::int64_t patience) : patience_(patience) {}
  void set_patience(std::int64_t patience) { patience_ = patience; }

  void begin_round() {
    lower_in_round_ = false;
    best_ = {};
  }
  void saw_lower(std::size_t server, std::uint64_t identity, std::uint64_t revision, std::int64_t now) {
    if (!since_) since_ = now;
    if (!lower_in_round_ || identity > best_.identity || (identity == best_.identity && revision > best_.revision)) {
      best_ = {server, identity, revision};
    }
    lower_in_round_ = true;
  }
  void saw_usable() { since_.reset(); }

  // After a complete round: the server whose lower state is to be taken over, if it has come to that.
  std::optional<std::size_t> verdict(std::int64_t now) const {
    if (!lower_in_round_ || !since_ || now - *since_ < patience_) return std::nullopt;
    return best_.server;
  }

 private:
  struct Best {
    std::size_t server = 0;
    std::uint64_t identity = 0;
    std::uint64_t revision = 0;
  };
  std::int64_t patience_;
  std::optional<std::int64_t> since_;
  bool lower_in_round_ = false;
  Best best_;
};

}  // namespace vitefa
