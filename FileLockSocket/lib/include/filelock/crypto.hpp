// Thin wrappers around the OpenSSL 3 primitives this program uses. Every call is checked; a failure
// throws. Nothing in here implements cryptography itself.
#pragma once

#include "filelock/bytes.hpp"

#include <array>
#include <cstdint>
#include <memory>

struct evp_cipher_ctx_st;
struct evp_mac_ctx_st;
struct evp_md_ctx_st;

namespace filelock {

using Digest = std::array<std::uint8_t, 32>;
using Tag = std::array<std::uint8_t, 16>;
using Nonce = std::array<std::uint8_t, 12>;

void fillRandom(MutableBytes out);
/// Compares in a time that depends only on the length.
bool sameBytes(ByteView a, ByteView b);

struct ScryptCost {
    std::uint8_t log2N = 17;
    std::uint8_t r = 8;
    std::uint8_t p = 1;

    /// Bytes of working memory: 128 * N * r.
    std::uint64_t memory() const { return (std::uint64_t{128} * r) << log2N; }
};

SecretBytes scrypt(ByteView password, ByteView salt, const ScryptCost& cost, std::size_t length);
SecretBytes pbkdf2HmacSha3(ByteView password, ByteView salt, unsigned iterations, std::size_t length);

namespace detail {
struct ContextDeleter {
    void operator()(evp_cipher_ctx_st* context) const;
    void operator()(evp_mac_ctx_st* context) const;
    void operator()(evp_md_ctx_st* context) const;
};
} // namespace detail

class HmacSha256 {
public:
    explicit HmacSha256(ByteView key);
    HmacSha256& add(ByteView data);
    Digest finish();

private:
    std::unique_ptr<evp_mac_ctx_st, detail::ContextDeleter> context_;
};

class Sha3 {
public:
    Sha3();
    void add(ByteView data);
    Digest finish();

private:
    std::unique_ptr<evp_md_ctx_st, detail::ContextDeleter> context_;
};

/// AES-256-GCM with one key and one string of additional data for many messages.
class Aes256Gcm {
public:
    enum class Mode { Seal, Open };
    static constexpr std::size_t kTagSize = 16;

    Aes256Gcm(Mode mode, ByteView key, ByteView additionalData);
    /// Writes the ciphertext followed by its tag; `out` holds plain.size + kTagSize bytes.
    void seal(const Nonce& nonce, ByteView plain, MutableBytes out);
    /// Returns false, and leaves `out` wiped, unless the tag is right. `out` holds sealed.size - kTagSize.
    [[nodiscard]] bool open(const Nonce& nonce, ByteView sealed, MutableBytes out);

private:
    std::unique_ptr<evp_cipher_ctx_st, detail::ContextDeleter> context_;
    std::vector<std::uint8_t> additionalData_;
};

/// AES-256 in counter mode, one continuous stream. Only the reader for old files needs it.
class Aes256Ctr {
public:
    Aes256Ctr(ByteView key, const std::array<std::uint8_t, 16>& firstCounterBlock);
    void apply(ByteView in, MutableBytes out); // in place is fine

private:
    std::unique_ptr<evp_cipher_ctx_st, detail::ContextDeleter> context_;
};

} // namespace filelock
