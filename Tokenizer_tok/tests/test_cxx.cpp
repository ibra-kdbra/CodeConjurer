// The library must be usable from C++.
#include "tok/tok.h"

#include <string>

int main()
{
    const std::string source = "f(1);";
    tok_rules *rules = nullptr;
    tok_list *list = nullptr;
    char *text = nullptr;

    if (tok_rules_new(tok_language_by_name("cpp"), nullptr, &rules, nullptr) != TOK_OK ||
        tok_tokenize(rules, source.data(), source.size(), nullptr, &list) != TOK_OK ||
        tok_write_string(list, &text, nullptr) != TOK_OK)
        return 1;

    const bool good = tok_count(list) == 5 && source == text;
    tok_free(text);
    tok_list_free(&list);
    tok_rules_free(&rules);
    return good ? 0 : 1;
}
