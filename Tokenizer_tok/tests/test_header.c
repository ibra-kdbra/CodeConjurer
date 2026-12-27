/* The public header must compile without any other header before it. */
#include "tok/tok.h"

int main(void)
{
    tok_list *list;

    if (tok_list_new(NULL, &list) != TOK_OK)
        return 1;
    tok_list_free(&list);
    return 0;
}
