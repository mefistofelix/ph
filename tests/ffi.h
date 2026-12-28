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

#ifdef __cplusplus
}
#endif
#endif
