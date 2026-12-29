#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

struct ssl_ctx_st;
struct ssl_st;

namespace vitefa {

// TLS 1.3 with pre-shared keys: both sides prove that they know the key, and nobody needs certificates. The key
// exchange is still done with fresh values, so a key that becomes known later does not open recorded connections.
class TlsContext {
 public:
  using FindSecret = std::function<std::optional<std::string>(const std::string& name)>;

  static std::shared_ptr<TlsContext> server(FindSecret find_secret);
  static std::shared_ptr<TlsContext> client(const std::string& name, const std::string& secret);
  ~TlsContext();
  TlsContext(const TlsContext&) = delete;
  TlsContext& operator=(const TlsContext&) = delete;

 private:
  friend class TlsStream;
  friend struct TlsCallbacks;
  TlsContext();
  ssl_ctx_st* context_ = nullptr;
  FindSecret find_secret_;  // server
  std::string name_;        // client
  std::string secret_;
  std::string decoy_;  // server: stands in for the secret of an unknown name
};

class TlsStream {
 public:
  enum class Result { done, want_read, want_write, closed, refused, failed };

  TlsStream(std::shared_ptr<TlsContext> context, int fd, bool server);
  ~TlsStream();
  TlsStream(const TlsStream&) = delete;
  TlsStream& operator=(const TlsStream&) = delete;

  Result handshake();
  Result read(char* buffer, std::size_t size, std::size_t& count);
  Result write(std::string_view bytes, std::size_t& count);
  void close();  // tells the other side, does not wait

  // Server: name and secret that the other side has proved to know, valid after the handshake.
  const std::string& peer_name() const { return peer_name_; }
  const std::string& peer_secret() const { return peer_secret_; }
  const std::string& problem() const { return problem_; }

 private:
  friend struct TlsCallbacks;
  Result result_of(int status);

  std::shared_ptr<TlsContext> context_;
  ssl_st* ssl_ = nullptr;
  bool established_ = false;
  std::string peer_name_;
  std::string peer_secret_;
  std::string problem_;
};

}  // namespace vitefa
