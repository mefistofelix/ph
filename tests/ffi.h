// for ffi.ph: what real headers do
#ifndef FFI_H
#define FFI_H
#include <stdint.h>
#ifndef FFI_LIB
#include <missing/on/purpose.h>
#endif
#if defined(__cplusplus) && !defined(NOT_THERE)
extern "C" {
#endif

#ifdef _WIN32
#define API __declspec(dllexport)
#else
#define API __attribute__((visibility("default")))
#endif
#define PASTE(a, b) a##b
#define MAKE(name, ...) API int PASTE(sum_, name)(__VA_ARGS__)
#define VERSION "ffi " "1." \
    "2\n"
#define FLAG(n) (1u << (n))
#define FLAG_A FLAG(3)
#define FLAGS (FLAG_A | FLAG(31))
#define LETTER 'a'
#define HALF 0.5f
#define NEGATIVE ((int8_t)0xFF)
#define SIZE (sizeof(Point) * 2)
#define NOTHING
#define NOT_CONSTANT some_variable
#if FLAGS > 100 && (LETTER == 97 || UNKNOWN) && VERSION_NUMBER + 1 == 1
#define GOOD 1
#elif 1
#define GOOD 2
#else
#define GOOD 3
#endif

typedef enum Color { RED, GREEN = 5, BLUE, LAST = BLUE * 2 + 1 } Color;
typedef struct Point { double x, y; } Point;
typedef struct { float x, y; } Vec;
typedef struct { uint8_t r, g, b, a; } Rgba;
typedef struct { int32_t id; float w; double d; } Mixed;
typedef struct Big { int64_t v[5]; } Big;
typedef struct Node Node;
struct Node { int value; Node *next; char name[16]; const char *text; void (*call)(int); };
typedef struct Hidden Hidden;
#pragma pack(push, 1)
typedef struct { char c; int i; } Tight;
#pragma pack(pop)
typedef struct { unsigned a : 3, b : 5; } Bits; /* no bit fields yet: skipped,
   like what uses it by value */
typedef struct __attribute__((packed)) { char c; int i; } Odd;
typedef int (*Callback)(void *data, int n);

static inline int skipped(int x) { if (x) { return x; } return 0; }

MAKE(ints, int8_t a, uint8_t b, int16_t c, uint16_t d, int e, unsigned f, long long g, int h);
API double mix(int a, double b, float c, int64_t d, double e, float f, int g, double h, double i, double j, double k, double l, double m);
API Point middle(Point a, Point b);
API Vec scale(Vec v, float by);
API Rgba invert(Rgba c);
API Mixed mixed(Mixed m, int n);
API Big big(Big b, int64_t n);
API int bits(Bits b);
API void move(Point *p, double dx, double dy);
API double total(const Point *p, int n);
API float sum(const float list[], int n);
API void twice(int *list, int n);
API void divide(int a, int b, int *q, int *r);
API int fill(char *to, int size);
API const char *greet(const char *name);
API int length(const Node *n);
API int letters(const char *text, int from);
API float half(float x, bool minus);
API Hidden *hidden_new(int v);
API int hidden_get(const Hidden *h);
API void hidden_free(Hidden *h);
API int hidden_out(int v, Hidden **h);
API Color next_color(Color c);
API bool flip(bool b);
API unsigned long long huge(void);
API int8_t tiny(int x);
API int tight(Tight t);
API int many(int n, ...);
API int with_callback(Callback f, void *data);
API int absent(int x);

// for back.ph: C calls ph
typedef struct { int kind; Point at; const char *name; } Event;
typedef struct Handlers { void (*event)(void *data, const Event *e); int (*ask)(int x); void *data; } Handlers;
typedef int Compare(const void *a, const void *b);
API void sort(void *base, size_t n, size_t size, Compare *f);
API double apply(double (*f)(int8_t a, double b, float c, const char *d, bool e, int64_t f, uint8_t g, double h, int i, float j, double k, short l), int n);
API Point turn(Point (*f)(Point p, Vec v, Rgba c, Mixed m), Point p);
API Big grow(Big (*f)(Big b, int n), Big b);
API float halve(float (*f)(float x), float x);
API void on_event(const Handlers *h); // keeps them
API int emit(int kind);              // calls them
API void any_way(void (*f)(Unknown *x, int n)); // we cannot tell how it is called
API void later(int ms, int value, void (*done)(int value));                // from a thread of its own
API const char *mine(int n);                                             // text in the memory of the thread, that the next call there writes again
API void say_later(int ms, const char *text, void (*done)(const char *text)); // the same, and waits: the text is gone when it returns
API void survey(int n, int (*ask)(int i), void (*done)(long long total));
API int slow(int ms, int x);
API int slow_out(int ms, int *out, char *text);
API int slow_ask(int (*ask)(int x), int x);

#ifdef __cplusplus
}
#endif
#endif
