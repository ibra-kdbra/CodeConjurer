#include "net/channel.h"

#include <sys/socket.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <utility>

#include "core/text.h"

namespace vitefa {
namespace {

constexpr std::size_t kReadPortion = std::size_t{1} << 14;
constexpr int kReadsPerTurn = 32;
constexpr std::size_t kBytesPerTurn = std::size_t{1} << 20;
constexpr int kLingerReadsPerTurn = 16;
constexpr std::size_t kWaitingAnswers = 16;     // more unsent messages stop the work on further requests
constexpr std::int64_t kLingerTime = 1000;
constexpr std::int64_t kSlowestRate = 4;        // bytes in a millisecond; a slower reader keeps old states in memory too long

}  // namespace

std::shared_ptr<Channel> Channel::create(Loop& loop, Fd socket, std::shared_ptr<TlsContext> tls, bool server) {
  return std::shared_ptr<Channel>(new Channel(loop, std::move(socket), std::move(tls), server));
}

Channel::Channel(Loop& loop, Fd socket, std::shared_ptr<TlsContext> tls, bool server)
    : loop_(loop), socket_(std::move(socket)), tls_(std::make_unique<TlsStream>(std::move(tls), socket_.get(), server)) {}

Channel::~Channel() {
  loop_.cancel(timer_);
  if (socket_) loop_.forget(socket_.get());
}

void Channel::start(Events events) {
  set_events(std::move(events));
  opened_ = last_received_ = last_sent_ = loop_.now();
  watched_ = EPOLLIN | EPOLLOUT;
  loop_.watch(socket_.get(), watched_, [weak = weak_from_this()](std::uint32_t happened) {
    if (const auto self = weak.lock()) self->on_events(happened);
  });
  set_timer();
}

void Channel::set_heartbeat(std::int64_t milliseconds) {
  heartbeat_ = milliseconds;
  loop_.cancel(timer_);
  set_timer();
}

void Channel::set_timer() {
  const std::int64_t delay = heartbeat_ == 0 ? kLoginTime / 5 : std::max<std::int64_t>(heartbeat_ / 4, 10);
  timer_ = loop_.after(delay, [weak = weak_from_this()] {
    if (const auto self = weak.lock()) self->on_timer();
  });
}

void Channel::on_timer() {
  timer_ = {};
  if (state_ == State::closed) return;
  const std::int64_t now = loop_.now();
  if (state_ == State::lingering) {
    if (now - busy_since_ >= kLingerTime) return fail(end_status_, end_reason_);
  } else if (heartbeat_ == 0) {
    if (now - opened_ >= kLoginTime) return fail(Status::unreachable, "no login within " + format_duration(kLoginTime));
  } else {
    const std::int64_t limit = 3 * heartbeat_;
    if (now - last_received_ >= limit && !reading_paused_) return fail(Status::unreachable, "no sign of life for " + format_duration(limit));
    if (!idle() && now - std::max(last_sent_, busy_since_) >= limit) {
      return fail(Status::unreachable, "the other side has not read for " + format_duration(limit));
    }
    if (!idle() && now - busy_since_ >= limit + static_cast<std::int64_t>(busy_bytes_) / kSlowestRate) {
      return fail(Status::unreachable, "the other side reads too slowly");
    }
    if (idle() && now - last_sent_ >= heartbeat_ && state_ == State::open) {
      buffer_ += frame_header(MessageKind::alive, false, 0);
      do_write();
    }
  }
  if (state_ != State::closed) set_timer();
}

void Channel::on_events(std::uint32_t happened) {
  const auto self = shared_from_this();
  if (state_ == State::handshake) return do_handshake();
  if (state_ == State::lingering) return do_linger();
  if ((happened & (EPOLLIN | EPOLLHUP | EPOLLERR)) != 0) do_read();
  if (state_ == State::open || state_ == State::finishing) do_write();
  if (state_ == State::open && !incoming_.empty()) handle_messages();
}

void Channel::do_handshake() {
  const TlsStream::Result result = tls_->handshake();
  switch (result) {
    case TlsStream::Result::want_read: return want(false);
    case TlsStream::Result::want_write: return want(true);
    case TlsStream::Result::done: break;
    default: return on_tls_problem(result);
  }
  state_ = State::open;
  const auto events = events_;
  if (events->ready) events->ready();
  if (state_ == State::open) do_read();
  if (state_ == State::open || state_ == State::finishing) do_write();
}

void Channel::on_tls_problem(TlsStream::Result result) {
  switch (result) {
    case TlsStream::Result::closed: return fail(Status::unreachable, "the other side closed the connection");
    case TlsStream::Result::refused: return fail(Status::denied, kKeyRefused);
    default: return fail(Status::unreachable, tls_->problem());
  }
}

void Channel::want(bool write) {
  // While the other side leaves many answers unread, it does not get to ask for more.
  const bool paused = state_ == State::open && (outgoing_.size() >= kWaitingAnswers || !incoming_.empty());
  if (reading_paused_ && !paused) last_received_ = loop_.now();  // nobody has listened for signs of life meanwhile
  reading_paused_ = paused;
  const std::uint32_t events = (reading_paused_ ? 0U : static_cast<std::uint32_t>(EPOLLIN)) | (write ? static_cast<std::uint32_t>(EPOLLOUT) : 0U);
  if (events == watched_) return;
  watched_ = events;
  loop_.change(socket_.get(), events);
}

void Channel::do_read() {
  std::array<char, kReadPortion> portion;
  for (int turn = 0; turn < kReadsPerTurn && (state_ == State::open || state_ == State::finishing) && !reading_paused_; ++turn) {
    std::size_t count = 0;
    const TlsStream::Result result = tls_->read(portion.data(), portion.size(), count);
    if (result == TlsStream::Result::want_read || result == TlsStream::Result::want_write) return;
    if (result != TlsStream::Result::done) return on_tls_problem(result);
    last_received_ = loop_.now();
    const auto events = events_;
    if (events->alive) events->alive();
    std::string problem;
    try {
      reader_.feed({portion.data(), count}, [this](MessageKind kind, std::string content) {
        if (kind != MessageKind::alive && state_ == State::open) incoming_.emplace_back(kind, std::move(content));
      });
    } catch (const ProtocolError& error) {
      problem = error.what();
    }
    handle_messages();  // what was complete before the wrong part counts
    if (!problem.empty()) return finish(Status::refused, problem);
  }
}

void Channel::handle_messages() {
  try {
    while (state_ == State::open && !incoming_.empty() && outgoing_.size() < kWaitingAnswers) {
      const MessageKind kind = incoming_.front().first;
      std::string content = std::move(incoming_.front().second);
      incoming_.pop_front();
      if (kind == MessageKind::goodbye) {
        Refusal refusal;
        if (!decode(content, refusal)) throw ProtocolError("unknown message");
        return fail(refusal.status, printable(refusal.text));
      }
      const auto receiver = events_;
      if (receiver->message) receiver->message(kind, std::move(content));
    }
  } catch (const ProtocolError& problem) {
    return finish(Status::refused, problem.what());
  }
  if (state_ == State::open) want(!idle());
}

bool Channel::fill_buffer() {
  while (!outgoing_.empty() && buffer_.size() < kMaxFrame) {
    Outgoing& next = outgoing_.front();
    if (next.sent == next.content.size() && next.producer) {
      next.content.clear();
      next.sent = 0;
      if (!next.producer(next.content)) next.producer = nullptr;
    }
    const std::size_t length = std::min(kMaxFrame, next.content.size() - next.sent);
    const bool last = next.sent + length == next.content.size() && !next.producer;
    if (length > 0 || last) {
      buffer_ += frame_header(next.kind, !last, length);
      buffer_.append(next.content, next.sent, length);
      next.sent += length;
    }
    if (last) outgoing_.pop_front();
  }
  return !buffer_.empty();
}

void Channel::do_write() {
  std::size_t turn = 0;
  while (true) {
    if (sent_ == buffer_.size()) {
      buffer_.clear();
      sent_ = 0;
      if (!fill_buffer()) break;
    }
    if (turn >= kBytesPerTurn) return want(true);  // other connections come first
    std::size_t count = 0;
    const TlsStream::Result result = tls_->write(std::string_view(buffer_).substr(sent_), count);
    if (result == TlsStream::Result::want_write || result == TlsStream::Result::want_read) return want(true);
    if (result != TlsStream::Result::done) return on_tls_problem(result);
    sent_ += count;
    turn += count;
    busy_bytes_ += count;
    last_sent_ = loop_.now();
  }
  if (buffer_.capacity() > 2 * kMaxFrame) std::string().swap(buffer_);
  if (state_ == State::finishing) {
    // Closing at once could destroy the goodbye on its way if unread bytes of the other side are left here.
    tls_->close();
    ::shutdown(socket_.get(), SHUT_WR);
    state_ = State::lingering;
    busy_since_ = loop_.now();
    return want(false);
  }
  want(false);
  if (!was_busy_) return;
  was_busy_ = false;
  loop_.soon([self = shared_from_this()] {
    const auto events = self->events_;
    if (self->state_ == State::open && self->idle() && events->drained) events->drained();
  });
}

void Channel::do_linger() {
  std::array<char, kReadPortion> portion;
  // Not without end: somebody who sends for ever must neither hold up the others nor outlive the time limit.
  for (int turn = 0; turn < kLingerReadsPerTurn; ++turn) {
    const ssize_t count = ::recv(socket_.get(), portion.data(), portion.size(), MSG_DONTWAIT);
    if (count > 0) continue;
    if (count < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) return;
    return fail(end_status_, end_reason_);
  }
}

void Channel::send_bytes(MessageKind kind, std::string content) {
  if (state_ != State::open) return;
  if (idle()) {
    busy_since_ = loop_.now();
    busy_bytes_ = 0;
  }
  outgoing_.push_back({kind, std::move(content), 0, nullptr});
  do_write();
  if (!idle()) was_busy_ = true;
}

void Channel::send_parts(MessageKind kind, Producer producer) {
  if (state_ != State::open) return;
  if (idle()) {
    busy_since_ = loop_.now();
    busy_bytes_ = 0;
  }
  outgoing_.push_back({kind, {}, 0, std::move(producer)});
  do_write();
  if (!idle()) was_busy_ = true;
}

void Channel::finish(Status status, const std::string& reason) {
  if (state_ == State::handshake) return fail(status, reason);
  if (state_ != State::open) return;
  outgoing_.push_back({MessageKind::goodbye, encode(Refusal{status, reason, false}), 0, nullptr});
  state_ = State::finishing;
  end_status_ = status;
  end_reason_ = reason;
  busy_since_ = loop_.now();
  do_write();
}

void Channel::fail(Status status, const std::string& reason) {
  if (state_ == State::closed) return;
  state_ = State::closed;
  loop_.cancel(timer_);
  loop_.forget(socket_.get());
  socket_.reset();
  outgoing_.clear();
  incoming_.clear();
  // The owner may be in the middle of something that uses this channel, so it is told afterwards.
  loop_.soon([self = shared_from_this(), status, reason] {
    const auto events = std::exchange(self->events_, std::make_shared<const Events>());
    if (events->closed) events->closed(status, reason);
  });
}

}  // namespace vitefa
