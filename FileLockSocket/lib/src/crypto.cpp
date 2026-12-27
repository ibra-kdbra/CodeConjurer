#include "filelock/crypto.hpp"

#include "filelock/failure.hpp"

#include <openssl/core_names.h>
#include <openssl/crypto.h>
#include <openssl/err.h>
#include <openssl/evp.h>
#include <openssl/kdf.h>
#include <openssl/params.h>
#include <openssl/rand.h>

namespace filelock {
namespace {

template <auto Free>
struct FreeWith {
    template <class T>
    void operator()(T* object) const
    {
        Free(object);
    }
};

[[noreturn]] void throwLibraryError(const char* what)
{
    const unsigned long code = ERR_peek_last_error();
    const char* reason = code == 0 ? nullptr : ERR_reason_error_string(code);
    std::string message = std::string("OpenSSL could not ") + what;
    if (reason != nullptr)
        message += std::string(": ") + reason;
    ERR_clear_error();
    throw Failure(Reason::System, message);
}

void require(bool ok, const char* what)
{
    if (!ok)
        throwLibraryError(what);
}

int asInt(std::size_t size)
{
    require(size <= 0x7fffffff, "process a block of this size");
    return static_cast<int>(size);
}

OSSL_PARAM octets(const char* key, ByteView bytes)
{
    // OpenSSL takes parameters through pointers to non-const but only reads them; it refuses null pointers.
    static std::uint8_t nothing = 0;
    void* data = bytes.size == 0 ? &nothing : const_cast<std::uint8_t*>(bytes.data);
    return OSSL_PARAM_construct_octet_string(key, data, bytes.size);
}

SecretBytes derive(const char* algorithm, const OSSL_PARAM* parameters, std::size_t length)
{
    std::unique_ptr<EVP_KDF, FreeWith<EVP_KDF_free>> kdf(EVP_KDF_fetch(nullptr, algorithm, nullptr));
    require(kdf != nullptr, "provide the key derivation function");
    std::unique_ptr<EVP_KDF_CTX, FreeWith<EVP_KDF_CTX_free>> context(EVP_KDF_CTX_new(kdf.get()));
    require(context != nullptr, "prepare the key derivation");
    SecretBytes key(length);
    require(EVP_KDF_derive(context.get(), key.data(), key.size(), parameters) == 1,
            "derive the key (is there enough free memory?)");
    return key;
}

using CipherPtr = std::unique_ptr<EVP_CIPHER, FreeWith<EVP_CIPHER_free>>;

} // namespace

void detail::ContextDeleter::operator()(EVP_CIPHER_CTX* context) const { EVP_CIPHER_CTX_free(context); }
void detail::ContextDeleter::operator()(EVP_MAC_CTX* context) const { EVP_MAC_CTX_free(context); }
void detail::ContextDeleter::operator()(EVP_MD_CTX* context) const { EVP_MD_CTX_free(context); }

void fillRandom(MutableBytes out)
{
    require(RAND_bytes(out.data, asInt(out.size)) == 1, "deliver random numbers");
}

bool sameBytes(ByteView a, ByteView b)
{
    return a.size == b.size && (a.size == 0 || CRYPTO_memcmp(a.data, b.data, a.size) == 0);
}

SecretBytes scrypt(ByteView password, ByteView salt, const ScryptCost& cost, std::size_t length)
{
    std::uint64_t n = std::uint64_t{1} << cost.log2N;
    std::uint32_t r = cost.r;
    std::uint32_t p = cost.p;
    // OpenSSL refuses to use more than this. It counts two more blocks per lane and some scratch space in
    // addition to the big table.
    std::uint64_t memoryLimit = cost.memory() + std::uint64_t{128} * r * (p + 2) + 1024;
    const OSSL_PARAM parameters[] = {
        octets(OSSL_KDF_PARAM_PASSWORD, password),
        octets(OSSL_KDF_PARAM_SALT, salt),
        OSSL_PARAM_construct_uint64(OSSL_KDF_PARAM_SCRYPT_N, &n),
        OSSL_PARAM_construct_uint32(OSSL_KDF_PARAM_SCRYPT_R, &r),
        OSSL_PARAM_construct_uint32(OSSL_KDF_PARAM_SCRYPT_P, &p),
        OSSL_PARAM_construct_uint64(OSSL_KDF_PARAM_SCRYPT_MAXMEM, &memoryLimit),
        OSSL_PARAM_construct_end(),
    };
    return derive("SCRYPT", parameters, length);
}

SecretBytes pbkdf2HmacSha3(ByteView password, ByteView salt, unsigned iterations, std::size_t length)
{
    char digest[] = "SHA3-256";
    int skipLowerBounds = 1; // the salt of the old format is shorter than today's recommendation
    const OSSL_PARAM parameters[] = {
        octets(OSSL_KDF_PARAM_PASSWORD, password),
        octets(OSSL_KDF_PARAM_SALT, salt),
        OSSL_PARAM_construct_uint(OSSL_KDF_PARAM_ITER, &iterations),
        OSSL_PARAM_construct_utf8_string(OSSL_KDF_PARAM_DIGEST, digest, 0),
        OSSL_PARAM_construct_int(OSSL_KDF_PARAM_PKCS5, &skipLowerBounds),
        OSSL_PARAM_construct_end(),
    };
    return derive("PBKDF2", parameters, length);
}

HmacSha256::HmacSha256(ByteView key)
{
    std::unique_ptr<EVP_MAC, FreeWith<EVP_MAC_free>> mac(EVP_MAC_fetch(nullptr, "HMAC", nullptr));
    require(mac != nullptr, "provide HMAC");
    context_.reset(EVP_MAC_CTX_new(mac.get()));
    char digest[] = "SHA256";
    const OSSL_PARAM parameters[] = {OSSL_PARAM_construct_utf8_string(OSSL_MAC_PARAM_DIGEST, digest, 0),
                                     OSSL_PARAM_construct_end()};
    require(context_ != nullptr && EVP_MAC_init(context_.get(), key.data, key.size, parameters) == 1,
            "prepare HMAC");
}

HmacSha256& HmacSha256::add(ByteView data)
{
    require(EVP_MAC_update(context_.get(), data.data, data.size) == 1, "compute HMAC");
    return *this;
}

Digest HmacSha256::finish()
{
    Digest digest{};
    std::size_t written = 0;
    require(EVP_MAC_final(context_.get(), digest.data(), &written, digest.size()) == 1 && written == digest.size(),
            "finish HMAC");
    return digest;
}

Sha3::Sha3() : context_(EVP_MD_CTX_new())
{
    std::unique_ptr<EVP_MD, FreeWith<EVP_MD_free>> algorithm(EVP_MD_fetch(nullptr, "SHA3-256", nullptr));
    require(context_ != nullptr && algorithm != nullptr &&
                EVP_DigestInit_ex2(context_.get(), algorithm.get(), nullptr) == 1,
            "prepare SHA3-256");
}

void Sha3::add(ByteView data)
{
    require(EVP_DigestUpdate(context_.get(), data.data, data.size) == 1, "compute SHA3-256");
}

Digest Sha3::finish()
{
    Digest digest{};
    unsigned written = 0;
    require(EVP_DigestFinal_ex(context_.get(), digest.data(), &written) == 1 && written == digest.size(),
            "finish SHA3-256");
    return digest;
}

Aes256Gcm::Aes256Gcm(Mode mode, ByteView key, ByteView additionalData)
    : context_(EVP_CIPHER_CTX_new()), additionalData_(additionalData.data, additionalData.data + additionalData.size)
{
    CipherPtr cipher(EVP_CIPHER_fetch(nullptr, "AES-256-GCM", nullptr));
    require(context_ != nullptr && cipher != nullptr && key.size == 32 &&
                EVP_CipherInit_ex2(context_.get(), cipher.get(), key.data, nullptr, mode == Mode::Seal ? 1 : 0,
                                   nullptr) == 1,
            "prepare AES-256-GCM");
}

void Aes256Gcm::seal(const Nonce& nonce, ByteView plain, MutableBytes out)
{
    int written = 0;
    int rest = 0;
    bool ok = out.size == plain.size + kTagSize &&
              EVP_EncryptInit_ex2(context_.get(), nullptr, nullptr, nonce.data(), nullptr) == 1 &&
              EVP_EncryptUpdate(context_.get(), nullptr, &written, additionalData_.data(),
                                asInt(additionalData_.size())) == 1;
    written = 0;
    if (ok && plain.size != 0)
        ok = EVP_EncryptUpdate(context_.get(), out.data, &written, plain.data, asInt(plain.size)) == 1;
    ok = ok && EVP_EncryptFinal_ex(context_.get(), out.data + written, &rest) == 1 &&
         static_cast<std::size_t>(written + rest) == plain.size &&
         EVP_CIPHER_CTX_ctrl(context_.get(), EVP_CTRL_AEAD_GET_TAG, kTagSize, out.data + plain.size) == 1;
    require(ok, "encrypt");
}

bool Aes256Gcm::open(const Nonce& nonce, ByteView sealed, MutableBytes out)
{
    require(sealed.size >= kTagSize && out.size == sealed.size - kTagSize, "decrypt a block of this size");
    Tag tag;
    for (std::size_t i = 0; i < tag.size(); ++i)
        tag[i] = sealed.data[out.size + i];
    int written = 0;
    bool ok = EVP_DecryptInit_ex2(context_.get(), nullptr, nullptr, nonce.data(), nullptr) == 1 &&
              EVP_DecryptUpdate(context_.get(), nullptr, &written, additionalData_.data(),
                                asInt(additionalData_.size())) == 1;
    written = 0;
    if (ok && out.size != 0)
        ok = EVP_DecryptUpdate(context_.get(), out.data, &written, sealed.data, asInt(out.size)) == 1;
    ok = ok && EVP_CIPHER_CTX_ctrl(context_.get(), EVP_CTRL_AEAD_SET_TAG, kTagSize, tag.data()) == 1;
    require(ok && static_cast<std::size_t>(written) == out.size, "decrypt");

    int rest = 0;
    std::uint8_t unused[kTagSize];
    if (EVP_DecryptFinal_ex(context_.get(), unused, &rest) == 1)
        return true;
    ERR_clear_error();
    if (out.size != 0)
        OPENSSL_cleanse(out.data, out.size);
    return false;
}

Aes256Ctr::Aes256Ctr(ByteView key, const std::array<std::uint8_t, 16>& firstCounterBlock)
    : context_(EVP_CIPHER_CTX_new())
{
    CipherPtr cipher(EVP_CIPHER_fetch(nullptr, "AES-256-CTR", nullptr));
    require(context_ != nullptr && cipher != nullptr && key.size == 32 &&
                EVP_DecryptInit_ex2(context_.get(), cipher.get(), key.data, firstCounterBlock.data(), nullptr) == 1,
            "prepare AES-256-CTR");
}

void Aes256Ctr::apply(ByteView in, MutableBytes out)
{
    int written = 0;
    require(in.size == out.size && EVP_DecryptUpdate(context_.get(), out.data, &written, in.data, asInt(in.size)) == 1 &&
                static_cast<std::size_t>(written) == in.size,
            "decrypt");
}

} // namespace filelock
