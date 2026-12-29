#include "server/replica.h"

namespace vitefa {

Replica::Replica(Loop& loop, Endpoint primary, KeyFile key, Store& store, Log& log)
    : loop_(loop), primary_(std::move(primary)), key_(std::move(key)), store_(store), log_(log) {
  dial();
}

Replica::~Replica() {
  loop_.cancel(timer_);
  drop_channel();
}

std::uint64_t Replica::records_behind() const {
  const std::uint64_t own = store_.data().info().sequence;
  return newest_ > own ? newest_ - own : 0;
}

void Replica::drop_channel() {
  if (!channel_) return;
  channel_->set_events({});
  channel_->fail(Status::ok, "");
  channel_.reset();
}

void Replica::dial() {
  const auto connected = [this](std::shared_ptr<Channel> channel, const Welcome& welcome) {
    channel_ = std::move(channel);
    if (welcome.role != ServerRole::primary) {
      drop_channel();
      return retry("server " + primary_.text() + " is not a primary");
    }
    channel_->set_max_message(UINT32_MAX / 2);
    Channel::Events events;
    events.alive = [this] { last_contact_ = loop_.clock().wall(); };
    events.message = [this](MessageKind kind, const std::string& content) {
      if (kind != MessageKind::record) throw ProtocolError("unknown message");
      on_record(content);
    };
    events.closed = [this](Status, const std::string& reason) {
      channel_.reset();
      retry("connection to the primary " + primary_.text() + " lost: " + reason);
    };
    channel_->set_events(std::move(events));
    last_contact_ = loop_.clock().wall();
    const StoreInfo& info = store_.data().info();
    const bool nothing = info.sequence == 0 && info.tag == 0 && store_.data().keys().empty();
    Replicate request;
    if (!nothing) request = {info.id, from_scratch_ ? 0 : info.sequence, from_scratch_ ? 0 : info.tag};
    channel_->send(MessageKind::replicate, request);
    log_.info("connected to the primary " + primary_.text());
    last_problem_.clear();
  };
  const auto failed = [this](Status, const std::string& reason) { retry(reason); };
  dialer_ = std::make_unique<Dialer>(loop_, primary_, key_, Purpose::follower, connected, failed);
}

void Replica::retry(const std::string& reason) {
  store_.drop_replacement();
  if (reason != last_problem_) log_.warning(reason);  // the same reason every half minute would only hide the others
  last_problem_ = reason;
  loop_.cancel(timer_);
  timer_ = loop_.after(backoff_.next(random_number()), [this] {
    timer_ = {};
    dial();
  });
}

void Replica::on_record(const std::string& content) {
  RecordMessage message;
  if (!decode(content, message)) throw ProtocolError("unknown message");
  newest_ = message.newest;
  const std::uint64_t before = store_.data().info().sequence;
  try {
    switch (message.phase) {
      case RecordPhase::current: break;
      case RecordPhase::change: store_.append(std::move(message.record)); break;
      case RecordPhase::state_begin: store_.begin_replacement(); break;
      case RecordPhase::state_part: store_.add_to_replacement(message.record); break;
      case RecordPhase::state_end:
        store_.finish_replacement();
        from_scratch_ = false;
        if (store_.data().info().sequence < before) {
          log_.warning("the primary has an older state than this follower had: record " + std::to_string(store_.data().info().sequence) +
                       " instead of " + std::to_string(before) + "; it was taken over");
        } else {
          log_.info("took over the complete state of the primary, record " + std::to_string(store_.data().info().sequence));
        }
        break;
    }
    if (message.phase != RecordPhase::state_begin && message.phase != RecordPhase::state_part) backoff_.reset();
  } catch (const Error& problem) {
    drop_channel();
    retry(problem.what());
  } catch (const std::logic_error& problem) {
    from_scratch_ = true;
    drop_channel();
    retry(std::string("a record of the primary does not fit: ") + problem.what() + "; the complete state is requested");
  }
}

}  // namespace vitefa
