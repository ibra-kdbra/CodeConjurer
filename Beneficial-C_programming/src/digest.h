/* BLAKE2b with 256 bits of output (RFC 7693, without a key). */
#ifndef DIGEST_H
#define DIGEST_H

#include "base.h"

#include <stdint.h>

#define DIGEST_TEXT 65 /* 64 hexadecimal digits and the terminating zero */

struct digest {
    uint64_t state[8];
    uint64_t length;
    unsigned char block[128];
    size_t filled;
};

void digest_start(struct digest *digest);
void digest_add(struct digest *digest, const void *bytes, size_t size);
void digest_field(struct digest *digest, const char *text); /* the length first, so that fields cannot run together */
void digest_end(struct digest *digest, char text[DIGEST_TEXT]);

/*
 * The digest of a regular file, together with its status after the last byte was read. Returns false with errno set;
 * EINVAL if it is not a regular file.
 */
bool digest_file(const char *path, char text[DIGEST_TEXT], struct stat *status);

#endif
