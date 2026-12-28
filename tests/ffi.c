// the library of ffi.ph
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define FFI_LIB
#include "ffi.h"
struct Hidden { int v; };
int sum_ints(int8_t a, uint8_t b, int16_t c, uint16_t d, int e, unsigned f, long long g, int h) { return (int)(a + b * 2 + c * 3 + d * 4 + e * 5 + f * 6 + g * 7 + h * 8); }
double mix(int a, double b, float c, int64_t d, double e, float f, int g, double h, double i, double j, double k, double l, double m) {
    return a + 2 * b + 3 * c + 4 * (double)d + 5 * e + 6 * f + 7 * g + 8 * h + 9 * i + 10 * j + 11 * k + 12 * l + 13 * m; }
Point middle(Point a, Point b) { return (Point){(a.x + b.x) / 2, (a.y + b.y) / 2}; }
Vec scale(Vec v, float by) { return (Vec){v.x * by, v.y * by}; }
Rgba invert(Rgba c) { return (Rgba){(uint8_t)~c.r, (uint8_t)~c.g, (uint8_t)~c.b, c.a}; }
Mixed mixed(Mixed m, int n) { return (Mixed){m.id + n, m.w * 2, m.d + m.w}; }
Big big(Big b, int64_t n) { for (int i = 0; i < 5; i++) b.v[i] += n; return b; }
void move(Point *p, double dx, double dy) { p->x += dx; p->y += dy; }
double total(const Point *p, int n) { double t = 0; for (int i = 0; i < n; i++) t += p[i].x * p[i].y; return t; }
float sum(const float list[], int n) { float t = 0; for (int i = 0; i < n; i++) t += list[i]; return t; }
void twice(int *list, int n) { for (int i = 0; i < n; i++) list[i] *= 2; }
void divide(int a, int b, int *q, int *r) { *q = a / b; *r = a % b; }
int fill(char *to, int size) { return snprintf(to, (size_t)size, "filled %d", size); }
const char *greet(const char *name) { static char b[64]; if (!name) return NULL; snprintf(b, sizeof b, "hello %s", name); return b; }
int length(const Node *n) { return n->value + (int)strlen(n->name); }
int letters(const char *text, int from) { int n = 0; if (text) while (text[n]) n++; return n - from; }
float half(float x, bool minus) { return minus ? -x / 2 : x / 2; }
Hidden *hidden_new(int v) { Hidden *h = malloc(sizeof *h); h->v = v; return h; }
int hidden_get(const Hidden *h) { return h->v; }
void hidden_free(Hidden *h) { free(h); }
int hidden_out(int v, Hidden **h) { *h = hidden_new(v); return 0; }
Color next_color(Color c) { return c == RED ? GREEN : BLUE; }
bool flip(bool b) { return !b; }
unsigned long long huge(void) { return 1ull << 63; }
int8_t tiny(int x) { return (int8_t)x; }
int tight(Tight t) { return t.c + t.i; }
int many(int n, ...) { va_list a; va_start(a, n); double t = 0; for (int i = 0; i < n; i++) t += i & 1 ? va_arg(a, double) : va_arg(a, int); va_end(a); return (int)t; }
int with_callback(Callback f, void *data) { return f(data, 1); }
