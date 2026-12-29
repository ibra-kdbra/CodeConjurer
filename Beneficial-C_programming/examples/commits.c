#!/bin/sh
#if 0
exec "$(dirname -- "$0")/../c" '-lcurl -ljansson --' "$0" "$@"
#endif
/*
 * Lists the latest commits of a repository on GitHub.
 * Needs the libraries libcurl and Jansson: apt install libcurl4-openssl-dev libjansson-dev
 * With the command itself: c 'commits.c -lcurl -ljansson' USER REPOSITORY
 */
#include <curl/curl.h>
#include <jansson.h>

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>

enum { STATUS_USAGE = 2, PAGE_SIZE = 100 };

static const char *program;

struct answer {
    char *text;
    size_t size;
    int more;                /* the service has another page */
    int no_requests_left;
    long long usable_again;  /* seconds since 1970, or 0 */
    long long retry_after;   /* seconds from now, or 0 */
};

static int usage(FILE *stream)
{
    fprintf(stream,
            "usage: %s [-n NUMBER] USER REPOSITORY\n"
            "Lists the latest commits of a repository on GitHub, 30 without -n: the first eight digits of the\n"
            "hash and the first line of the message.\n"
            "\n"
            "Environment:\n"
            "  GITHUB_TOKEN    sent to the service if set, which then permits more requests\n"
            "  GITHUB_API_URL  another address of the service instead of https://api.github.com\n",
            program);
    return stream == stdout ? EXIT_SUCCESS : STATUS_USAGE;
}

static size_t take_body(char *bytes, size_t size, size_t count, void *target)
{
    struct answer *answer = target;
    size *= count;
    char *larger = realloc(answer->text, answer->size + size + 1);
    if (!larger)
        return 0;
    answer->text = larger;
    memcpy(larger + answer->size, bytes, size);
    answer->size += size;
    larger[answer->size] = '\0';
    return size;
}

/* If the line is this header, returns its value. */
static const char *header_value(const char *line, const char *name)
{
    size_t length = strlen(name);
    if (strncasecmp(line, name, length) != 0 || line[length] != ':')
        return NULL;
    line += length + 1;
    return line + strspn(line, " \t");
}

static size_t take_header(char *bytes, size_t size, size_t count, void *target)
{
    struct answer *answer = target;
    char line[4096];
    const char *value;
    size *= count;
    snprintf(line, sizeof line, "%.*s", (int)(size < sizeof line ? size : sizeof line - 1), bytes);
    if (strncmp(line, "HTTP/", 5) == 0) { /* after a redirection the headers start again */
        answer->more = answer->no_requests_left = 0;
        answer->usable_again = answer->retry_after = 0;
    } else if ((value = header_value(line, "link"))) {
        answer->more = strstr(value, "rel=\"next\"") != NULL;
    } else if ((value = header_value(line, "x-ratelimit-remaining"))) {
        answer->no_requests_left = strtoll(value, NULL, 10) == 0 && isdigit((unsigned char)*value);
    } else if ((value = header_value(line, "x-ratelimit-reset"))) {
        answer->usable_again = strtoll(value, NULL, 10);
    } else if ((value = header_value(line, "retry-after"))) {
        answer->retry_after = strtoll(value, NULL, 10);
    }
    return size;
}

/* Letters, digits and a few other characters. So nothing in a name can change the address. */
static int is_name(const char *name, const char *others, size_t longest)
{
    size_t length = strlen(name);
    if (length == 0 || length > longest || strcmp(name, ".") == 0 || strcmp(name, "..") == 0)
        return 0;
    for (; *name; name++)
        if (!(isascii((unsigned char)*name) && isalnum((unsigned char)*name)) && !strchr(others, *name))
            return 0;
    return 1;
}

static void complain(const char *user, const char *repository, long code, const struct answer *answer)
{
    fprintf(stderr, "%s: %s/%s: ", program, user, repository);
    if ((code == 403 || code == 429) && (answer->no_requests_left || answer->retry_after)) {
        time_t when = answer->retry_after ? time(NULL) + (time_t)answer->retry_after : (time_t)answer->usable_again;
        char text[100];
        const struct tm *parts = when > 0 ? localtime(&when) : NULL;
        if (parts && strftime(text, sizeof text, "%Y-%m-%d %H:%M:%S", parts))
            fprintf(stderr, "too many requests; the service answers again from %s on\n", text);
        else
            fputs("too many requests, try again later\n", stderr);
        return;
    }
    switch (code) {
    case 401:
        fputs("the service does not accept the token in GITHUB_TOKEN\n", stderr);
        break;
    case 404:
        fputs("there is no such repository, or it is not public\n", stderr);
        break;
    case 409:
        fputs("the repository is empty\n", stderr);
        break;
    default:
        fprintf(stderr, "the service answers with status %ld\n", code);
    }
}

/* The first line of a message. A commit must not be able to control the terminal of the reader. */
static void print_line(const char *text)
{
    for (; *text && *text != '\n' && *text != '\r'; text++) {
        unsigned char character = (unsigned char)*text;
        if (character == 0xc2 && (unsigned char)text[1] >= 0x80 && (unsigned char)text[1] < 0xa0) {
            putchar('?'); /* U+0080 to U+009F are control characters, too */
            text++;
        } else {
            putchar(character < 0x20 || character == 0x7f ? '?' : character);
        }
    }
    putchar('\n');
}

/* Returns how many commits were printed, or -1 if the text is not a list of commits. */
static long print_commits(const struct answer *answer, long wanted, int *more)
{
    json_error_t error;
    json_t *list = json_loadb(answer->text ? answer->text : "", answer->size, JSON_ALLOW_NUL, &error);
    long printed = json_is_array(list) ? 0 : -1;
    for (size_t i = 0; printed >= 0 && i < json_array_size(list); i++) {
        json_t *entry = json_array_get(list, i);
        const char *hash = json_string_value(json_object_get(entry, "sha"));
        const char *message = json_string_value(json_object_get(json_object_get(entry, "commit"), "message"));
        if (!hash || !message || strspn(hash, "0123456789abcdef") < 8) {
            printed = -1;
            break;
        }
        if (printed == wanted) {
            *more = 1;
            break;
        }
        printf("%.8s ", hash);
        print_line(message);
        printed++;
    }
    json_decref(list);
    return printed;
}

static int is_loopback(const char *address)
{
    static const char *const known[] = {"http://localhost", "http://127.0.0.1", "http://[::1]"};
    for (size_t i = 0; i < sizeof known / sizeof *known; i++) {
        size_t length = strlen(known[i]);
        if (strncasecmp(address, known[i], length) == 0 && (!address[length] || strchr(":/", address[length])))
            return 1;
    }
    return 0;
}

static CURL *prepare(const char *service, struct answer *answer, char *error)
{
    CURL *curl = curl_easy_init();
    if (!curl)
        return NULL;
    /* Only the tests use an address without encryption. From https nothing leads back to http. */
    const char *protocols = strncasecmp(service, "http://", 7) == 0 ? "http,https" : "https";
    curl_easy_setopt(curl, CURLOPT_PROTOCOLS_STR, protocols);
    curl_easy_setopt(curl, CURLOPT_REDIR_PROTOCOLS_STR, protocols);
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 5L);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 20L);
    curl_easy_setopt(curl, CURLOPT_LOW_SPEED_LIMIT, 1L);
    curl_easy_setopt(curl, CURLOPT_LOW_SPEED_TIME, 30L);
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "commits-example");
    curl_easy_setopt(curl, CURLOPT_ACCEPT_ENCODING, "");
    curl_easy_setopt(curl, CURLOPT_ERRORBUFFER, error);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, take_body);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, answer);
    curl_easy_setopt(curl, CURLOPT_HEADERFUNCTION, take_header);
    curl_easy_setopt(curl, CURLOPT_HEADERDATA, answer);

    const char *token = getenv("GITHUB_TOKEN");
    if (token && *token) {
        size_t length = strlen(token);
        for (size_t i = 0; i < length; i++)
            if (!isgraph((unsigned char)token[i]))
                token = NULL, length = 0;
        if (!token)
            fprintf(stderr, "%s: the token in GITHUB_TOKEN contains characters that are not possible; it is not used\n", program);
        else if (strncasecmp(service, "https://", 8) != 0 && !is_loopback(service))
            fprintf(stderr, "%s: the token in GITHUB_TOKEN is not sent without encryption\n", program);
        else {
            /* libcurl does not pass this on to another host. */
            curl_easy_setopt(curl, CURLOPT_HTTPAUTH, CURLAUTH_BEARER);
            curl_easy_setopt(curl, CURLOPT_XOAUTH2_BEARER, token);
        }
    }
    return curl;
}

static int list_commits(const char *service, const char *user, const char *repository, long wanted)
{
    struct answer answer = {0};
    char error[CURL_ERROR_SIZE] = "";
    struct curl_slist *headers = curl_slist_append(NULL, "Accept: application/vnd.github+json");
    CURL *curl = prepare(service, &answer, error);
    int good = curl && headers, more = good;
    if (!good)
        fprintf(stderr, "%s: cannot prepare the connection\n", program);
    else
        curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);

    long left = wanted;
    for (long page = 1; good && more && left > 0; page++) {
        size_t length = strlen(service);
        while (length && service[length - 1] == '/')
            length--;
        size_t room = length + strlen(user) + strlen(repository) + 100;
        char *address = malloc(room);
        if (!address) {
            fprintf(stderr, "%s: not enough memory\n", program);
            good = 0;
            break;
        }
        snprintf(address, room, "%.*s/repos/%s/%s/commits?per_page=%d&page=%ld", (int)length, service, user, repository,
                 wanted < PAGE_SIZE ? (int)wanted : PAGE_SIZE, page);
        free(answer.text);
        answer = (struct answer){0};
        long code = 0;
        curl_easy_setopt(curl, CURLOPT_URL, address);
        CURLcode result = curl_easy_perform(curl);
        curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &code);
        free(address);
        if (result != CURLE_OK) {
            fprintf(stderr, "%s: cannot reach the service: %s\n", program, *error ? error : curl_easy_strerror(result));
            good = 0;
        } else if (code != 200) {
            complain(user, repository, code, &answer);
            good = 0;
        } else {
            more = answer.more;
            long printed = print_commits(&answer, left, &more);
            if (printed < 0) {
                fprintf(stderr, "%s: the answer of the service is not a list of commits\n", program);
                good = 0;
            } else if (printed == 0) {
                break;
            }
            left -= printed;
        }
    }
    if (good && fflush(stdout) != 0) {
        fprintf(stderr, "%s: cannot write: %s\n", program, strerror(errno));
        good = 0;
    }
    if (good && more && left == 0)
        fprintf(stderr, "%s: there are more commits, -n shows more than %ld\n", program, wanted);
    free(answer.text);
    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);
    return good ? EXIT_SUCCESS : EXIT_FAILURE;
}

int main(int count, char **word)
{
    long wanted = 30;
    int next = 1;
    program = word[0];
    if (count > 1 && (strcmp(word[1], "-h") == 0 || strcmp(word[1], "--help") == 0))
        return usage(stdout);
    if (count > 2 && strcmp(word[1], "-n") == 0) {
        char *end;
        errno = 0;
        wanted = strtol(word[2], &end, 10);
        if (!isdigit((unsigned char)word[2][0]) || *end || errno || wanted < 1) {
            fprintf(stderr, "%s: not a number of commits: %s\n", program, word[2]);
            return STATUS_USAGE;
        }
        next = 3;
    }
    if (count - next != 2)
        return usage(stderr);
    const char *user = word[next], *repository = word[next + 1];
    if (!is_name(user, "-_", 100)) {
        fprintf(stderr, "%s: not a possible name of a user: %s\n", program, user);
        return STATUS_USAGE;
    }
    if (!is_name(repository, "-_.", 100)) {
        fprintf(stderr, "%s: not a possible name of a repository: %s\n", program, repository);
        return STATUS_USAGE;
    }

    const char *service = getenv("GITHUB_API_URL");
    if (!service || !*service)
        service = "https://api.github.com";
    if (curl_global_init(CURL_GLOBAL_DEFAULT) != CURLE_OK) {
        fprintf(stderr, "%s: cannot start libcurl\n", program);
        return EXIT_FAILURE;
    }
    int status = list_commits(service, user, repository, wanted);
    curl_global_cleanup();
    return status;
}
