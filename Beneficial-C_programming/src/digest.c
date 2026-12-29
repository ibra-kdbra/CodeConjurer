#include "digest.h"

#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <unistd.h>

static const uint64_t start_value[8] = {
    0x6a09e667f3bcc908, 0xbb67ae8584caa73b, 0x3c6ef372fe94f82b, 0xa54ff53a5f1d36f1,
    0x510e527fade682d1, 0x9b05688c2b3e6c1f, 0x1f83d9abfb41bd6b, 0x5be0cd19137e2179,
};

static const unsigned char order[10][16] = {
    {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15}, {14, 10, 4, 8, 9, 15, 13, 6, 1, 12, 0, 2, 11, 7, 5, 3},
    {11, 8, 12, 0, 5, 2, 15, 13, 10, 14, 3, 6, 7, 1, 9, 4}, {7, 9, 3, 1, 13, 12, 11, 14, 2, 6, 5, 10, 4, 0, 15, 8},
    {9, 0, 5, 7, 2, 4, 10, 15, 14, 1, 11, 12, 6, 8, 3, 13}, {2, 12, 6, 10, 0, 11, 8, 3, 4, 13, 7, 5, 15, 14, 1, 9},
    {12, 5, 1, 15, 14, 13, 4, 10, 0, 7, 6, 3, 9, 2, 8, 11}, {13, 11, 7, 14, 12, 1, 3, 9, 5, 0, 15, 4, 8, 6, 2, 10},
    {6, 15, 14, 9, 11, 3, 0, 8, 12, 2, 13, 7, 1, 4, 10, 5}, {10, 2, 8, 4, 7, 6, 1, 5, 15, 11, 9, 14, 3, 12, 13, 0},
};

static uint64_t rotated(uint64_t value, int bits)
{
    return value >> bits | value << (64 - bits);
}

static uint64_t load(const unsigned char *bytes)
{
    uint64_t value = 0;
    for (int i = 7; i >= 0; i--)
        value = value << 8 | bytes[i];
    return value;
}

static inline void mix(uint64_t *v, int a, int b, int c, int d, uint64_t x, uint64_t y)
{
    v[a] += v[b] + x;
    v[d] = rotated(v[d] ^ v[a], 32);
    v[c] += v[d];
    v[b] = rotated(v[b] ^ v[c], 24);
    v[a] += v[b] + y;
    v[d] = rotated(v[d] ^ v[a], 16);
    v[c] += v[d];
    v[b] = rotated(v[b] ^ v[c], 63);
}

static void compress(struct digest *digest, const unsigned char *block, bool last)
{
    uint64_t v[16], m[16];
    for (int i = 0; i < 16; i++)
        m[i] = load(block + 8 * i);
    memcpy(v, digest->state, sizeof digest->state);
    memcpy(v + 8, start_value, sizeof start_value);
    v[12] ^= digest->length;
    if (last)
        v[14] = ~v[14];
    for (int round = 0; round < 12; round++) {
        const unsigned char *s = order[round % 10];
        mix(v, 0, 4, 8, 12, m[s[0]], m[s[1]]);
        mix(v, 1, 5, 9, 13, m[s[2]], m[s[3]]);
        mix(v, 2, 6, 10, 14, m[s[4]], m[s[5]]);
        mix(v, 3, 7, 11, 15, m[s[6]], m[s[7]]);
        mix(v, 0, 5, 10, 15, m[s[8]], m[s[9]]);
        mix(v, 1, 6, 11, 12, m[s[10]], m[s[11]]);
        mix(v, 2, 7, 8, 13, m[s[12]], m[s[13]]);
        mix(v, 3, 4, 9, 14, m[s[14]], m[s[15]]);
    }
    for (int i = 0; i < 8; i++)
        digest->state[i] ^= v[i] ^ v[i + 8];
}

void digest_start(struct digest *digest)
{
    memset(digest, 0, sizeof *digest);
    memcpy(digest->state, start_value, sizeof start_value);
    digest->state[0] ^= 0x01010000 ^ 32; /* no key, 32 bytes of output */
}

void digest_add(struct digest *digest, const void *bytes, size_t size)
{
    const unsigned char *next = bytes;
    while (size) {
        /* The last block is treated differently, so a full block waits until it is known not to be the last one. */
        if (digest->filled == sizeof digest->block) {
            digest->length += sizeof digest->block;
            compress(digest, digest->block, false);
            digest->filled = 0;
        }
        size_t part = sizeof digest->block - digest->filled;
        if (part > size)
            part = size;
        memcpy(digest->block + digest->filled, next, part);
        digest->filled += part;
        next += part;
        size -= part;
    }
}

void digest_field(struct digest *digest, const char *text)
{
    uint64_t length = strlen(text);
    unsigned char bytes[8];
    for (int i = 0; i < 8; i++)
        bytes[i] = (unsigned char)(length >> 8 * i);
    digest_add(digest, bytes, sizeof bytes);
    digest_add(digest, text, (size_t)length);
}

void digest_end(struct digest *digest, char text[DIGEST_TEXT])
{
    static const char digits[] = "0123456789abcdef";
    digest->length += digest->filled;
    memset(digest->block + digest->filled, 0, sizeof digest->block - digest->filled);
    compress(digest, digest->block, true);
    for (int i = 0; i < 32; i++) {
        unsigned byte = (unsigned)(digest->state[i / 8] >> 8 * (i % 8)) & 0xff;
        text[2 * i] = digits[byte >> 4];
        text[2 * i + 1] = digits[byte & 15];
    }
    text[64] = '\0';
}

bool digest_file(const char *path, char text[DIGEST_TEXT], struct stat *status)
{
    static unsigned char piece[1 << 17];
    /* Not blocking: the path may have become a pipe since it was recorded. */
    int descriptor = open(path, O_RDONLY | O_CLOEXEC | O_NONBLOCK);
    if (descriptor < 0)
        return false;
    int error = 0;
    struct digest digest;
    digest_start(&digest);
    if (fstat(descriptor, status) != 0)
        error = errno;
    else if (!S_ISREG(status->st_mode))
        error = EINVAL;
    while (!error) {
        ssize_t got = read(descriptor, piece, sizeof piece);
        if (got == 0)
            break;
        if (got > 0)
            digest_add(&digest, piece, (size_t)got);
        else if (errno != EINTR)
            error = errno;
    }
    if (!error && fstat(descriptor, status) != 0)
        error = errno;
    close(descriptor);
    digest_end(&digest, text);
    errno = error;
    return !error;
}
