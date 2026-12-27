/* Every construct of the C rules, with a second
   line in the first comment. */
#include <stdio.h>  // not in <a//b.h>
#include "a//b.h"
#define MAX(a, b) \
    ((a) > (b) ? (a) : (b)) /* two
    lines */ + 0

typedef struct point { double x, y; } point;
static const uint8_t table[] = {0x1F, 1'000, 0b101, 017};
enum { A = 'a', NL = '\n', Q = '\'' };

int sum(int count, ...)
{
	size_t n = sizeof(point) - 1; // goes \
on
	float f = 3.14f, g = 1e-5, h = 0x1.8p-3, i = .5;
	const char *s = L"wide" "a \"b\" \\", *t = u8"x";
	if (n >= 10ULL && !(count != 0) || ~n)
		goto end;
	p->x = a[i]++ + --b * *c / d % e;
	n <<= 2, n >>= 1; n ^= n & 1 | 2;
#ifdef DEBUG
	printf /* call */ ("%d//\n", n);
#endif
end:
	return caf\u00e9 + größe;
}
char *open = "no end;
int x = 08 @ 1;
/* no end