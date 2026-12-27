// The library must be usable from C++.
#include "k2v/k2v.h"

#include <string>

int main()
{
    const std::string file = "a = \"1\"\nb=[\"x\", \"y\"]\n";
    k2v_doc *doc = nullptr;
    k2v_error error;

    if (k2v_load(file.data(), file.size(), nullptr, &doc, &error) != K2V_OK)
        return 1;

    std::string keys;
    k2v_cursor cursor = K2V_CURSOR_INIT;
    k2v_entry entry;
    while (k2v_next(doc, &cursor, &entry))
        keys += entry.key;

    const bool good = keys == "ab" && k2v_int_or(doc, "a", 0) == 1;
    k2v_doc_free(doc);
    return good ? 0 : 1;
}
