/*
 * libFuzzer target: whatever the bytes are, loading works, writing gives them
 * back, and every change that is accepted can be read again.
 */
#include "k2v/k2v.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);

static void require(int condition)
{
    if (!condition)
        abort();
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    k2v_cursor cursor = K2V_CURSOR_INIT;
    k2v_doc *doc, *again;
    k2v_entry entry;
    size_t length;
    char *text, *key;

    require(k2v_load(data, size, NULL, &doc, NULL) == K2V_OK);
    require(k2v_write(doc, &text, &length) == K2V_OK);
    require(length == size && (size == 0 || memcmp(text, data, size) == 0));
    k2v_free(text);

    if (k2v_next(doc, &cursor, &entry)) {
        const char *value;

        key = malloc(strlen(entry.key) + 1);
        require(key != NULL);
        strcpy(key, entry.key);
        require(k2v_set_string(doc, key, "new") == K2V_OK);
        require(k2v_set_string(doc, "added key", "1") == K2V_OK);
        require(k2v_write(doc, &text, &length) == K2V_OK);
        require(k2v_load(text, length, NULL, &again, NULL) == K2V_OK);
        require(k2v_get_string(again, "added key", &value, NULL) == K2V_OK);
        if (strcmp(key, "added key") != 0) {
            require(strcmp(value, "1") == 0);
            require(k2v_get_string(again, key, &value, NULL) == K2V_OK);
            require(strcmp(value, "new") == 0);
        }
        require(k2v_key_count(again) == k2v_key_count(doc));
        k2v_doc_free(again);
        k2v_free(text);
        free(key);
    }
    k2v_doc_free(doc);
    return 0;
}
