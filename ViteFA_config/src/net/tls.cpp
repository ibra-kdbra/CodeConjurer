#include "net/tls.h"

#include <openssl/err.h>
#include <openssl/ssl.h>

#include <cerrno>

#include "core/limits.h"
#include "system/file.h"

namespace vitefa {
namespace {

constexpr unsigned char kCipherId[] = {0x13, 0x02};  // TLS_AES_256_GCM_SHA384

std::string openssl_text() {
  const unsigned long code = ERR_peek_last_error();
  const char* reason = code == 0 ? nullptr : ERR_reason_error_string(code);
  return reason == nullptr ? "unknown TLS error" : reason;
}

[[noreturn]] void tls_error(const char* action) { throw Error(Status::refused, std::string(action) + ": " + openssl_text()); }

SSL_SESSION* make_session(SSL* ssl, const std::string& secret) {
  const SSL_CIPHER* cipher = SSL_CIPHER_find(ssl, kCipherId);
  SSL_SESSION* session = SSL_SESSION_new();
  if (session == nullptr || cipher == nullptr ||
      SSL_SESSION_set1_master_key(session, reinterpret_cast<const unsigned char*>(secret.data()), secret.size()) != 1 ||
      SSL_SESSION_set_cipher(session, cipher) != 1 || SSL_SESSION_set_protocol_version(session, TLS1_3_VERSION) != 1) {
    SSL_SESSION_free(session);
    return nullptr;
  }
  return session;
}

}  // namespace

struct TlsCallbacks {
  static int find_session(SSL* ssl, const unsigned char* identity, std::size_t length, SSL_SESSION** session) {
    auto* stream = static_cast<TlsStream*>(SSL_get_app_data(ssl));
    const TlsContext& context = *stream->context_;
    *session = nullptr;
    try {
      std::optional<std::string> secret;
      if (length <= kMaxKeyName) {
        stream->peer_name_.assign(reinterpret_cast<const char*>(identity), length);
        secret = context.find_secret_(stream->peer_name_);
      }
      // An unknown name goes the same way as a wrong key and fails at the same place: when the proof is checked.
      stream->peer_secret_ = secret ? *secret : context.decoy_;
      *session = make_session(ssl, stream->peer_secret_);
    } catch (const std::exception&) {
      return 0;
    }
    return *session != nullptr ? 1 : 0;
  }

  static int use_session(SSL* ssl, const EVP_MD* digest, const unsigned char** identity, std::size_t* length, SSL_SESSION** session) {
    const TlsContext& context = *static_cast<TlsStream*>(SSL_get_app_data(ssl))->context_;
    *session = nullptr;
    *identity = nullptr;
    *length = 0;
    const SSL_CIPHER* cipher = SSL_CIPHER_find(ssl, kCipherId);
    if (digest != nullptr && (cipher == nullptr || digest != SSL_CIPHER_get_handshake_digest(cipher))) return 1;
    *session = make_session(ssl, context.secret_);
    if (*session == nullptr) return 0;
    *identity = reinterpret_cast<const unsigned char*>(context.name_.data());
    *length = context.name_.size();
    return 1;
  }
};

TlsContext::TlsContext() : context_(SSL_CTX_new(TLS_method())) {
  if (context_ == nullptr) tls_error("cannot start TLS");
  SSL_CTX_set_mode(context_, SSL_MODE_ENABLE_PARTIAL_WRITE | SSL_MODE_ACCEPT_MOVING_WRITE_BUFFER | SSL_MODE_RELEASE_BUFFERS);
  SSL_CTX_set_session_cache_mode(context_, SSL_SESS_CACHE_OFF);
  if (SSL_CTX_set_min_proto_version(context_, TLS1_3_VERSION) != 1 || SSL_CTX_set_ciphersuites(context_, "TLS_AES_256_GCM_SHA384") != 1 ||
      SSL_CTX_set_num_tickets(context_, 0) != 1) {
    SSL_CTX_free(context_);
    tls_error("cannot configure TLS");
  }
}

TlsContext::~TlsContext() { SSL_CTX_free(context_); }

std::shared_ptr<TlsContext> TlsContext::server(FindSecret find_secret) {
  std::shared_ptr<TlsContext> result(new TlsContext);
  result->find_secret_ = std::move(find_secret);
  result->decoy_ = random_bytes(kMinSecret);
  SSL_CTX_set_psk_find_session_callback(result->context_, TlsCallbacks::find_session);
  return result;
}

std::shared_ptr<TlsContext> TlsContext::client(const std::string& name, const std::string& secret) {
  std::shared_ptr<TlsContext> result(new TlsContext);
  result->name_ = name;
  result->secret_ = secret;
  // No certificate is trusted, so a server that offers one instead of proving the key is refused.
  SSL_CTX_set_verify(result->context_, SSL_VERIFY_PEER, nullptr);
  SSL_CTX_set_psk_use_session_callback(result->context_, TlsCallbacks::use_session);
  return result;
}

TlsStream::TlsStream(std::shared_ptr<TlsContext> context, int fd, bool server) : context_(std::move(context)) {
  ERR_clear_error();
  ssl_ = SSL_new(context_->context_);
  if (ssl_ == nullptr || SSL_set_fd(ssl_, fd) != 1) {
    SSL_free(ssl_);
    tls_error("cannot prepare a TLS connection");
  }
  SSL_set_app_data(ssl_, this);
  if (server) {
    SSL_set_accept_state(ssl_);
  } else {
    SSL_set_connect_state(ssl_);
  }
}

TlsStream::~TlsStream() { SSL_free(ssl_); }

TlsStream::Result TlsStream::result_of(int status) {
  const int system = errno;
  switch (SSL_get_error(ssl_, status)) {
    case SSL_ERROR_NONE: return Result::done;
    case SSL_ERROR_WANT_READ: return Result::want_read;
    case SSL_ERROR_WANT_WRITE: return Result::want_write;
    case SSL_ERROR_ZERO_RETURN: return Result::closed;
    case SSL_ERROR_SYSCALL:
      problem_ = system != 0 ? error_text(system) : "the other side closed the connection";
      return Result::failed;
    default: break;
  }
  const unsigned long code = ERR_peek_last_error();
  problem_ = openssl_text();
  if (ERR_GET_REASON(code) == SSL_R_UNEXPECTED_EOF_WHILE_READING) {
    problem_ = "the other side closed the connection";
    return Result::failed;
  }
  // An alert, which is the answer of a server, or a failed check of the proof. Everything else is not about the key,
  // for example a program that speaks another protocol.
  const int reason = ERR_GET_REASON(code);
  const bool about_key = reason >= SSL_AD_REASON_OFFSET || reason == SSL_R_BINDER_DOES_NOT_VERIFY;
  return about_key && !established_ ? Result::refused : Result::failed;
}

TlsStream::Result TlsStream::handshake() {
  ERR_clear_error();
  errno = 0;
  const int status = SSL_do_handshake(ssl_);
  if (status != 1) return result_of(status);
  if (SSL_session_reused(ssl_) != 1) {  // the connection does not rest on the key
    problem_ = "the key was not used";
    return Result::refused;
  }
  established_ = true;
  return Result::done;
}

TlsStream::Result TlsStream::read(char* buffer, std::size_t size, std::size_t& count) {
  ERR_clear_error();
  errno = 0;
  count = 0;
  const int status = SSL_read_ex(ssl_, buffer, size, &count);
  return status == 1 ? Result::done : result_of(status);
}

TlsStream::Result TlsStream::write(std::string_view bytes, std::size_t& count) {
  ERR_clear_error();
  errno = 0;
  count = 0;
  const int status = SSL_write_ex(ssl_, bytes.data(), bytes.size(), &count);
  return status == 1 ? Result::done : result_of(status);
}

void TlsStream::close() {
  if (!established_) return;
  ERR_clear_error();
  SSL_shutdown(ssl_);
  ERR_clear_error();
}

}  // namespace vitefa
