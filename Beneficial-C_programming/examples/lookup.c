#!/bin/sh
#if 0
exec "$(dirname -- "$0")/../c" "$0" "$@"
#endif
/* Prints the addresses of a host. Needs only the C library. */
#define _GNU_SOURCE
#include <errno.h>
#include <netdb.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>

static int usage(FILE *stream, const char *name)
{
    fprintf(stream,
            "usage: %s [-4 | -6] HOST\n"
            "Prints every address of HOST once, one per line. -4 and -6 choose one kind of address.\n",
            name);
    return stream == stdout ? EXIT_SUCCESS : EXIT_FAILURE;
}

static const char *explain(int code)
{
    switch (code) {
    case EAI_NONAME:
        return "there is no such host";
    case EAI_AGAIN:
        return "the name service does not answer, try again later";
#ifdef EAI_NODATA
    case EAI_NODATA:
        return "the host has no address of this kind";
#endif
#ifdef EAI_ADDRFAMILY
    case EAI_ADDRFAMILY:
        return "the host has no address of this kind";
#endif
    case EAI_SYSTEM:
        return strerror(errno);
    default:
        return gai_strerror(code);
    }
}

/*
 * For a name service, "unknown" and "known, but with another kind of address" are often the same. So ask again without the
 * restriction to one kind.
 */
static int find_addresses(const char *host, int family, struct addrinfo **found)
{
    /* One kind of socket is enough, otherwise every address would come three times. */
    struct addrinfo wanted = {.ai_family = family, .ai_socktype = SOCK_STREAM}, *others = NULL;
    int code = getaddrinfo(host, NULL, &wanted, found);
#ifdef EAI_NODATA
    if ((code == EAI_NONAME || code == EAI_NODATA) && family != AF_UNSPEC) {
        wanted.ai_family = AF_UNSPEC;
        code = getaddrinfo(host, NULL, &wanted, &others);
        if (code == 0) {
            freeaddrinfo(others);
            code = EAI_NODATA;
        }
    }
#else
    (void)others;
#endif
    return code;
}

struct seen {
    struct seen *next;
    char text[NI_MAXHOST];
};

int main(int count, char **word)
{
    int family = AF_UNSPEC;
    const char *host = NULL;
    for (int i = 1; i < count; i++) {
        if (strcmp(word[i], "-h") == 0 || strcmp(word[i], "--help") == 0)
            return usage(stdout, word[0]);
        else if (strcmp(word[i], "-4") == 0 && family == AF_UNSPEC)
            family = AF_INET;
        else if (strcmp(word[i], "-6") == 0 && family == AF_UNSPEC)
            family = AF_INET6;
        else if (!host && word[i][0] != '-' && word[i][0])
            host = word[i];
        else
            return usage(stderr, word[0]);
    }
    if (!host)
        return usage(stderr, word[0]);

    struct addrinfo *found = NULL;
    int code = find_addresses(host, family, &found);
    if (code != 0) {
        fprintf(stderr, "%s: %s: %s\n", word[0], host, explain(code));
        return EXIT_FAILURE;
    }

    struct seen *seen = NULL;
    int status = EXIT_SUCCESS;
    for (struct addrinfo *entry = found; entry; entry = entry->ai_next) {
        struct seen *address = calloc(1, sizeof *address), *old = seen;
        if (!address || getnameinfo(entry->ai_addr, entry->ai_addrlen, address->text, sizeof address->text, NULL, 0, NI_NUMERICHOST) != 0) {
            fprintf(stderr, "%s: %s: cannot write an address as text\n", word[0], host);
            free(address);
            status = EXIT_FAILURE;
            break;
        }
        while (old && strcmp(old->text, address->text) != 0)
            old = old->next;
        if (old) {
            free(address);
            continue;
        }
        puts(address->text);
        address->next = seen;
        seen = address;
    }
    freeaddrinfo(found);
    while (seen) {
        struct seen *next = seen->next;
        free(seen);
        seen = next;
    }
    if (fflush(stdout) != 0) {
        fprintf(stderr, "%s: cannot write: %s\n", word[0], strerror(errno));
        status = EXIT_FAILURE;
    }
    return status;
}
