#pragma once

#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <string>
#include <utility>

#include "core/protocol.h"
#include "net/tls.h"
#include "system/file.h"
#include "system/loop.h"

namespace vitefa {

// One encrypted connection that carries messages. Reports everything through callbacks, never from inside of one of
// its own functions, so an owner can send or close at any time.
class Channel : public std::enable_shared_from_this<Channel> {
 public:
  struct Events {
    std::function<void()> ready;                             // the handshake is complete
    std::function<void(MessageKind, std::string)> message;   // never `alive`
    std::function<void()> drained;                           // everything that was sent has left
    std::function<void()> alive;                             // something has arrived
    std::function<void(Status, const std::string&)> closed;  // the last call
  };

  static constexpr const char* kKeyRefused = "the key is unknown or wrong";
  static constexpr std::int64_t kLoginTime = 5000;
  static constexpr std::size_t kLoginMessage = 1024;  // limit for messages before the other side is known

  static std::shared_ptr<Channel> create(Loop& loop, Fd socket, std::shared_ptr<TlsContext> tls, bool server);
  ~Channel();

  void start(Events events);
  void set_events(Events events) { events_ = std::make_shared<const Events>(std::move(events)); }
  void set_heartbeat(std::int64_t milliseconds);  // the login is complete, too
  void set_max_message(std::size_t size) { reader_.set_max_message(size); }

  template <class Message>
  void send(MessageKind kind, const Message& message) {
    send_bytes(kind, encode(message));
  }
  void send_bytes(MessageKind kind, std::string content);
  void send_parts(MessageKind kind, Producer producer);
  bool idle() const { return outgoing_.empty() && sent_ == buffer_.size(); }

  // Sends a goodbye, waits until it has left and closes.
  void finish(Status status, const std::string& reason);
  // Closes now. `closed` is called with these values.
  void fail(Status status, const std::string& reason);

  bool open() const { return state_ != State::closed; }
  const std::string& peer_key() const { return tls_->peer_name(); }
  const std::string& peer_secret() const { return tls_->peer_secret(); }

 private:
  enum class State { handshake, open, finishing, lingering, closed };
  struct Outgoing {
    MessageKind kind;
    std::string content;
    std::size_t sent = 0;
    Producer producer;  // null: content is complete
  };

  Channel(Loop& loop, Fd socket, std::shared_ptr<TlsContext> tls, bool server);
  void on_events(std::uint32_t events);
  void do_handshake();
  void do_read();
  void handle_messages();
  void do_write();
  void do_linger();
  bool fill_buffer();
  void want(bool write);
  void set_timer();
  void on_timer();
  void on_tls_problem(TlsStream::Result result);

  Loop& loop_;
  Fd socket_;
  std::unique_ptr<TlsStream> tls_;
  std::shared_ptr<const Events> events_ = std::make_shared<const Events>();  // may be replaced during a call
  State state_ = State::handshake;
  FrameReader reader_{kLoginMessage};

  // Messages that have arrived but wait, because the other side has not read the answers to earlier ones.
  std::deque<std::pair<MessageKind, std::string>> incoming_;
  std::deque<Outgoing> outgoing_;
  std::string buffer_;
  std::size_t sent_ = 0;
  std::uint32_t watched_ = 0;
  bool reading_paused_ = false;
  bool was_busy_ = false;

  Loop::Timer timer_;
  std::int64_t heartbeat_ = 0;  // 0: login not complete
  std::int64_t opened_ = 0;
  std::int64_t last_received_ = 0;
  std::int64_t last_sent_ = 0;
  std::int64_t busy_since_ = 0;
  std::uint64_t busy_bytes_ = 0;
  Status end_status_ = Status::ok;  // why finish() was called
  std::string end_reason_;
};

}  // namespace vitefa
