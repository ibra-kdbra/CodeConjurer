/* The public header must compile without any other header before it. */
#include "k2v/k2v.h"

int main(void)
{
    k2v_doc *doc;

    if (k2v_new(NULL, &doc) != K2V_OK)
        return 1;
    k2v_doc_free(doc);
    return 0;
}
