/* Memory allocation that reports failure to the caller instead of ending the program.
 * Tests can let any single allocation fail. */
#ifndef MOJAN_MEM_H
#define MOJAN_MEM_H

#include "platform.h"

void *mem_alloc(size_t size);
void *mem_resize(void *block, size_t size);
void mem_free(void *block);

/* Makes room for `need` elements of `size` bytes in `*block`, which has room for `*room`.
 * Grows in proportion, so that many small additions cost little. The old block stays valid
 * when false is returned. */
bool mem_reserve(void *block, size_t *room, size_t need, size_t size);

/* Tests only: the allocation after `count` further ones fails, and all later ones too when
 * `forever` is set. A negative count switches this off. */
void mem_fail_after(long count, bool forever);
/* Has an allocation failed in this way since the last call of mem_fail_after()? */
bool mem_has_failed(void);

#endif
