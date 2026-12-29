#pragma once

#include <memory>
#include <string>

#include "core/patience.h"
#include "core/store.h"
#include "net/dialer.h"
#include "system/log.h"

namespace vitefa {

// The side of a follower that talks to its primary: keeps a connection and puts everything it hears into the store.
class Replica {
 public:
  Replica(Loop& loop, Endpoint primary, KeyFile key, Store& store, Log& log);
  ~Replica();
  Replica(const Replica&) = delete;
  Replica& operator=(const Replica&) = delete;

  const Endpoint& primary() const { return primary_; }
  bool connected() const { return channel_ != nullptr; }
  std::uint64_t records_behind() const;
  std::int64_t last_contact() const { return last_contact_; }  // unix milliseconds

 private:
  void dial();
  void retry(const std::string& reason);
  void on_record(const std::string& content);
  void drop_channel();

  Loop& loop_;
  Endpoint primary_;
  KeyFile key_;
  Store& store_;
  Log& log_;
  std::unique_ptr<Dialer> dialer_;
  std::shared_ptr<Channel> channel_;
  Loop::Timer timer_;
  Backoff backoff_;
  std::uint64_t newest_ = 0;
  std::int64_t last_contact_ = 0;
  bool from_scratch_ = false;  // the records did not fit, so the complete state is needed
  std::string last_problem_;
};

}  // namespace vitefa
