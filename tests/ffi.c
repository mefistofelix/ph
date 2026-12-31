// the library of ffi.ph
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <unistd.h>
#define FFI_LIB
typedef struct Unknown Unknown;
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

void sort(void *base, size_t n, size_t size, Compare *f) { qsort(base, n, size, f); }
double apply(double (*f)(int8_t, double, float, const char *, bool, int64_t, uint8_t, double, int, float, double, short), int n) { double t = 0; for (int i = 0; i < n; i++) t += f((int8_t)-i, i / 2.0, 1.5f, "text", i & 1, -(1ll << 40), 200, 0.25, 7, 0.5f, 2.5, -3); return t; }
Point turn(Point (*f)(Point, Vec, Rgba, Mixed), Point p) { return f(p, (Vec){1.5f, 2.5f}, (Rgba){1, 2, 3, 4}, (Mixed){7, 0.5f, 8.25}); }
Big grow(Big (*f)(Big, int), Big b) { return f(b, 3); }
float halve(float (*f)(float), float x) { return f(x); }
static Handlers handlers;
void on_event(const Handlers *h) { handlers = *h; }
int emit(int kind) { Event e = {kind, {kind, kind / 2.0}, "event"}; if (handlers.event) handlers.event(handlers.data, &e); return handlers.ask ? handlers.ask(kind) : -1; }
void any_way(void (*f)(Unknown *, int)) { f(NULL, 1); }
typedef struct { int ms, n; char text[40]; void (*done)(int); void (*say)(const char *); int (*ask)(int); void (*total)(long long); } Job;
static void *job(void *x) {
    Job j = *(Job *)x;
    free(x);
    usleep((useconds_t)j.ms * 1000);
    if (j.done) j.done(j.n);
    if (j.say) { j.say(j.text); memset(j.text, '?', sizeof j.text); }
    if (j.ask) { long long t = 0; for (int i = 0; i < j.n; i++) t += j.ask(i); j.total(t); }
    return NULL;
}
static void start(Job j) { Job *x = malloc(sizeof j); *x = j; pthread_t t; pthread_create(&t, NULL, job, x); pthread_detach(t); }
void later(int ms, int value, void (*done)(int)) { start((Job){.ms = ms, .n = value, .done = done}); }
const char *mine(int n) { static _Thread_local char b[32]; snprintf(b, sizeof b, "text %d", n); return b; }
void say_later(int ms, const char *text, void (*done)(const char *)) { Job j = {.ms = ms, .say = done}; snprintf(j.text, sizeof j.text, "%s", text); start(j); }
void survey(int n, int (*ask)(int), void (*done)(long long)) { start((Job){.n = n, .ask = ask, .total = done}); }
int slow(int ms, int x) { usleep((useconds_t)ms * 1000); return x * 2; }
int slow_out(int ms, int *out, char *text) { usleep((useconds_t)ms * 1000); *out = ms; strcpy(text, "out"); return 1; }
int slow_ask(int (*ask)(int), int x) { return ask(x) + ask(x + 1); }
