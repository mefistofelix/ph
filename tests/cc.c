/* C compiled by ph itself: see cc.ph */
#include <stdint.h>
#include "cc.h"
static int hidden(int x) { return x + SHIFT; }
int twice(int x) { return 2 * hidden(x); }
struct pair swap(struct pair p) { return (struct pair){p.b, p.a}; }
void fill(double *to, int n) { for (int i = 0; i < n; i++) to[i] = i / 2.0; }
int64_t each(int n, int (*f)(int)) { int64_t sum = 0; for (int i = 0; i < n; i++) sum += f(i); return sum; }
const char *name(void) { return "C " LETTERS; }
double half(uint64_t x) { return (double)x / 2; }
