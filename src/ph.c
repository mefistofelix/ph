// ph: everything else. Order: stencils, memory, values, arrays, slow paths, native functions,
// calls to C, lexer, parser, C headers, bytecode generation, JIT, AOT, main.
#define _GNU_SOURCE // in6_pktinfo
#define __APPLE_USE_RFC_3542 // the same, there
#include "ph.h"

#ifdef PH_STENCIL // ---------------------------------------------------------------- JIT stencils

#define STENCIL(name, op, cbase) CC int s_##name(Th *th, Value *r, Ins *pc) { \
    switch (op_##op(th, r, pc, AT(r, HA), AT(r, HB), AT(cbase, HC))) { \
    case 0: TAIL NEXT(th, r, pc + 1); \
    case 1: if (!jumps(O_##op)) __builtin_unreachable(); \
        TAIL JUMP(th, r, (Ins *)((char *)pc + (intptr_t)HJ)); \
    case 2: r = th->r; pc = th->pc; TAIL pc->fn(th, r, pc); \
    default: return 0; } }
#define X(n) STENCIL(n, n, r)
#define XK(n) X(n) STENCIL(n##_K, n, FRAME(r)->k)
OPS(X, XK)
#undef X
#undef XK


#else

#include <errno.h>
#include <math.h>
#include <pthread.h>
#include <setjmp.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef PH_X
#include <ctype.h>
#include <signal.h>
#include <uv.h> // here, before our names: Windows has a type INT
#undef ECHO // and the terminals of Linux this
#endif
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#include <winsock2.h>
#include <windows.h>
#else
#include <dlfcn.h>
#include <sys/mman.h>
#include <unistd.h>
#ifdef __APPLE__
#include <sys/event.h>
#else
#include <sys/epoll.h>
#include <sys/eventfd.h>
#include <sys/timerfd.h>
#endif
#endif

#define INT(x) ((Value){.i = (x), .t = T_INT})
#define FLT(x) ((Value){.d = (x), .t = T_FLT})
#define BOOL(x) ((Value){.i = (x), .t = T_BOOL})
#define STR(x) ((Value){.s = (x), .t = T_STR})
#define ARR(x) ((Value){.a = (x), .t = T_ARR})
#define FN(x) ((Value){.f = (x), .t = T_FN})
#define MEM(x) ((Value){.m = (x), .t = T_MEM})
#define NIL ((Value){0})

// -------------------------------------------------------------------------------------- memory

static void *mem(Th *th, void *p, size_t size) {
    if (!p) th->live++;
    p = realloc(p, size);
    if (!p) { fputs("ph: out of memory\n", stderr); exit(70); }
    return p;
}
static void unmem(Th *th, void *p) { if (p) { th->live--; free(p); } }
static void *keep(Th *th, size_t size);
#define WIDEN(th, p, n) do { if (!((n) & ((n) - 1))) { void *q_ = keep(th, ((n) ? (n) * 2 : 1) * sizeof *(p)); if (n) memcpy(q_, p, (n) * sizeof *(p)); __atomic_store_n(&(p), q_, __ATOMIC_RELEASE); } } while (0) // of the program: who is reading the old one can go on
#define GROW(th, p, n) (((n) & ((n) - 1)) ? (void)0 : (void)((p) = mem(th, p, ((n) ? (n) * 2 : 1) * sizeof *(p))))
static void *keep(Th *th, size_t size) { // zeroed, lives as long as the VM
    GROW(th, th->own, th->nown);
    return th->own[th->nown++] = memset(mem(th, NULL, size), 0, size);
}

// Small strings and array headers are born and die all the time: their blocks are kept for reuse.
#if __has_feature(address_sanitizer)
enum { SMALL = 0 }; // leave every block to the sanitizer
#else
enum { SMALL = 320 }; // up to a list of 16 elements
#endif
static void *take(Th *th, size_t size) {
    if (size > SMALL) return mem(th, NULL, size);
    Room **spare = th->spare + (size + 15) / 16, *p = *spare;
    if (!p && atomic_load_explicit(th->vm->spare + (size + 15) / 16, memory_order_relaxed)) p = atomic_exchange(th->vm->spare + (size + 15) / 16, NULL);
    if (!p) { // many at once: they are near each other, in order, and the next ones are taken without coming here
        enum { MANY = 1 << 14 };
        GROW(th, th->own, th->nown);
        u8 *all = th->own[th->nown++] = mem(th, NULL, MANY);
        size = (size + 15) & ~(size_t)15;
        for (size_t i = MANY / size; i--;) { Room *b = (Room *)(all + i * size); b->next = p; p = b; }
    }
    *spare = p->next;
    th->live++;
    return p;
}
static void give(Th *th, void *p, size_t size) {
    if (size > SMALL) { unmem(th, p); return; }
    Room *b = p;
    b->next = th->spare[(size + 15) / 16];
    th->spare[(size + 15) / 16] = b;
    th->live--;
}
static void give_all(Th *th, void *p, size_t size) { // of a value that other threads had. If one always makes them and another always ends them, it is the first that needs the memory
    if (size > SMALL) { unmem(th, p); return; }
    Room *b = p, *_Atomic *spare = th->vm->spare + (size + 15) / 16;
    b->next = atomic_load(spare);
    while (!atomic_compare_exchange_weak(spare, &b->next, b)) {} // they are taken all together: the first one cannot come back meanwhile
    th->live--;
}
typedef void Give(Th *, void *, size_t);
INL void put(char *d, const char *s, size_t n) { // memcpy without the call for short text
    if (n > 16) memcpy(d, s, n);
    else if (n >= 8) { u64 a, b; memcpy(&a, s, 8); memcpy(&b, s + n - 8, 8); memcpy(d, &a, 8); memcpy(d + n - 8, &b, 8); }
    else if (n >= 4) { u32 a, b; memcpy(&a, s, 4); memcpy(&b, s + n - 4, 4); memcpy(d, &a, 4); memcpy(d + n - 4, &b, 4); }
    else if (n) { char a = s[0], b = s[n / 2], c = s[n - 1]; d[0] = a; d[n / 2] = b; d[n - 1] = c; }
}

#define STR_SIZE(cap) (offsetof(Str, s) + (cap) + 1) // cap is chosen so that this is a multiple of 16
#define ARR_UNIT(a) ((a)->h ? sizeof(Entry) + 2 * sizeof(u32) : sizeof(Value)) // one block: the elements, then the index

static void mem_free(Th *th, Mem *m);
static void task_drop(Th *th, Task *t);
static void unname(Th *th, Names *k) {
    if (!rc_down(&k->rc)) return;
    for (u32 i = 0; i < k->n; i++) drop(th, STR(k->k[i]));
    (k->rc ? give_all : give)(th, k, sizeof *k);
}
API void ph_up(u32 *rc) { rc_up(rc); }
API void ph_less(u32 *rc) { rc_add(rc, -1u); }
API bool ph_many(u32 *rc) { return COUNT(*rc) - 2 < SHARED - 2; } // it cannot be the last one
API bool ph_down(u32 *rc) { return rc_down(rc); }
API void ph_free(Th *th, Value v) {
    Give *back = *v.rc ? give_all : give;
    if (v.t == T_STR) { back(th, v.s, STR_SIZE(v.s->cap)); return; }
    if (v.t == T_MEM) { mem_free(th, v.m); return; }
    if (v.t == T_ARR) {
        Arr *a = v.a;
        for (u32 i = 0; i < a->n; i++) {
            drop(th, a->h ? ENTRY(a)[i].v : a->v[i]);
            if (a->h && ENTRY(a)[i].k) drop(th, STR(ENTRY(a)[i].k));
        }
        if (a->v != FIRST(a)) back(th, a->v, a->cap * ARR_UNIT(a));
        if (a->names) unname(th, a->names);
        give(th, a, ARR_SIZE(a->room));
        return;
    }
    if (v.f->fn == th->vm->task) task_drop(th, (Task *)(intptr_t)v.f->cap[0].i);
    for (u32 i = 0; i < v.f->n; i++) drop(th, v.f->cap[i]);
    unmem(th, v.f);
}
API void ph_clear(Th *th, Value *v, u32 n) {
    for (u32 i = 0; i < n; i++) { Value old = v[i]; v[i].t = T_NULL; drop(th, old); }
}

// ------------------------------------------------------------------------------------- strings

static Str *str_new(Th *th, const char *s, size_t len) {
    if (len >= UINT32_MAX / 2) { fputs("ph: string too long\n", stderr); exit(70); }
    u32 cap = (u32)len | 15;
    Str *p = take(th, STR_SIZE(cap));
    p->rc = 1; p->len = (u32)len; p->cap = cap; p->hash = 0;
    if (s) put(p->s, s, len);
    p->s[len] = 0;
    return p;
}
[[maybe_unused]] static Str *str_made(Th *th, Str *p, size_t cap, size_t len) { // p comes from malloc, maybe of another thread, for a text of cap | 15, and has already the text. A small one is copied
    if (STR_SIZE(cap | 15) <= SMALL) { Str *s = str_new(th, p->s, len); free(p); return s; }
    th->live++;
    p->rc = 1; p->len = (u32)len; p->cap = (u32)cap | 15; p->hash = 0; p->s[len] = 0;
    return p;
}
static Str *str_add(Th *th, Str *p, const char *s, size_t len) { // only the caller may own p
    if (p->len + len > p->cap) {
        size_t cap = ((p->len + len) * 2) | 15;
        if (cap >= UINT32_MAX / 2) { fputs("ph: string too long\n", stderr); exit(70); }
        Str *old = p;
        size_t size = STR_SIZE(p->cap);
        if (size <= SMALL) { p = take(th, STR_SIZE(cap)); memcpy(p, old, size); give(th, old, size); }
        else p = mem(th, p, STR_SIZE(cap));
        p->cap = (u32)cap;
    }
    put(p->s + p->len, s, len);
    p->len += (u32)len;
    p->s[p->len] = 0;
    p->hash = 0;
    return p;
}
static Value str_lit(Th *th, const char *s) { return STR(str_new(th, s, strlen(s))); }

static u32 hash_bytes(const char *s, u32 len, bool room) { // room: 8 bytes can be read wherever there is one
    u64 h = 0x9E3779B97F4A7C15ull ^ len;
    for (u32 i = 0; i < len; i += 8) {
        u64 w = 0;
        if (room || len - i >= 8) { memcpy(&w, s + i, 8); if (len - i < 8) w &= (1ull << 8 * (len - i)) - 1; }
        else put((char *)&w, s + i, len - i);
        h = (h ^ w) * 0xD6E8FEB86659FD93ull;
        h ^= h >> 32;
    }
    return (u32)h ? (u32)h : 1;
}
static u32 str_hash(Str *s) { return s->hash ? s->hash : (s->hash = hash_bytes(s->s, s->len, true)); }
static bool str_eq(Str *a, Str *b) { return !differ(a, b); }

static bool is_space(char c) { return c == ' ' || (c >= 9 && c <= 13); }
// Numbers with a point and their text, both ways with one table: 10^k in 128 bits, the first one set, rounded up if it goes on.
enum { TEN_MIN = -348, TEN_MAX = 325 };
typedef unsigned __int128 u128;
static u128 tens[TEN_MAX - TEN_MIN + 1];
static int log2_ten(int k) { return (int)((k * 1741647ll) >> 19); } // of 10^k, rounded down
static void tens_make(void) { // 5^k, and 2^1279 / 5^k: the bits of 10^k are the same
    for (int way = 1; way >= -1; way -= 2) {
        u32 b[40] = {1}; // the last digit first
        int n = way > 0 ? 1 : 40;
        if (way < 0) { b[0] = 0; b[39] = 1u << 31; }
        for (int k = 0; k <= (way > 0 ? TEN_MAX : -TEN_MIN); k++) {
            if (k) {
                u64 rest = 0;
                if (way > 0) { for (int i = 0; i < n; i++) { rest += b[i] * 5ull; b[i] = (u32)rest; rest >>= 32; } if (rest) b[n++] = (u32)rest; }
                else for (int i = n - 1; i >= 0; i--) { rest = rest << 32 | b[i]; b[i] = (u32)(rest / 5); rest %= 5; }
                while (!b[n - 1]) n--;
            }
            u128 x = 0;
            int up = __builtin_clz(b[n - 1]);
            bool more = way < 0 && k;
            for (int i = 0; i < 4; i++) x = x << 32 | (n - 1 - i >= 0 ? b[n - 1 - i] : 0);
            u64 next = n >= 5 ? (u64)b[n - 5] << up : 0;
            for (int i = 0; i < n - 5; i++) more |= b[i] != 0;
            tens[way * k - TEN_MIN] = (x << up | next >> 32) + (more || (u32)next);
        }
    }
}
// The shortest digits that are read back as d, and among them the nearest to it: d = digits * 10^*ten. d is positive. Schubfach, by Raffaello Giulietti.
static u64 flt_digits(double d, int *ten) {
    u64 bits, c;
    memcpy(&bits, &d, 8);
    int q = (int)(bits >> 52);
    c = bits & ((1ull << 52) - 1);
    bool even = !(c & 1), close = !c && q > 1; // close: the number before is nearer than the one after
    if (q) c |= 1ull << 52; else q = 1;
    q -= 1075;
    int k = (int)((q * 1262611ll - (close ? 524031 : 0)) >> 22), h = q + log2_ten(-k) + 1;
    u128 g = tens[-k - TEN_MIN];
    u64 at[3] = {4 * c - 2 + close, 4 * c, 4 * c + 2}; // where the numbers that are read as d begin, d, where they end
    for (int i = 0; i < 3; i++) {
        u128 y = (u128)(u64)(g >> 64) * (at[i] << h) + (u64)((u128)(u64)g * (at[i] << h) >> 64);
        at[i] = (u64)(y >> 64) | ((u64)y > 1);
    }
    u64 from = at[0] + !even, to = at[2] - !even, s = at[1] / 4;
    if (s >= 10) { // one digit less
        u64 t = s / 10 * 40;
        bool down = from <= t, up = t + 40 <= to;
        if (down != up) { *ten = k + 1; return s / 10 + up; }
    }
    bool down = from <= 4 * s, up = 4 * s + 4 <= to;
    *ten = k;
    return down != up ? s + up : s + (at[1] > 4 * s + 2 || (at[1] == 4 * s + 2 && s & 1));
}
static double flt_near(u128 x, int e) { // x * 2^e, where x has its first bit in one of the first two
    if (!(x >> 127)) { x <<= 1; e--; }
    u64 m = (u64)(x >> 75), half = 1ull << 62, bits, rest = (u64)((x & (((u128)1 << 75) - 1)) >> 12) | ((x & 4095) != 0);
    m += rest > half || (rest == half && m & 1);
    bits = m + ((u64)(e + 127 + 1022) << 52);
    double d;
    memcpy(&d, &bits, 8);
    return d;
}
static double flt_read(const char *p) { // digits, maybe with a point and an exponent. What is between two numbers is given to who is slow and always right
    const char *all = p;
    u64 w = 0;
    int n = 0, e = 0;
    bool point = false, more = false;
    for (;; p++) {
        if (*p == '.' && !point) { point = true; continue; }
        if (*p < '0' || *p > '9') break;
        if (n < 19) { w = w * 10 + (u64)(*p - '0'); n += w != 0; e -= point; } else { more |= *p != '0'; e += !point; }
    }
    if ((*p | 32) == 'e') { bool neg = *++p == '-'; int x = 0; for (p += neg || *p == '+'; *p >= '0' && *p <= '9'; p++) if (x < 9999) x = x * 10 + *p - '0'; e += neg ? -x : x; }
    if (!w) return 0;
    static const double small[] = {1e0, 1e1, 1e2, 1e3, 1e4, 1e5, 1e6, 1e7, 1e8, 1e9, 1e10, 1e11, 1e12, 1e13, 1e14, 1e15, 1e16, 1e17, 1e18, 1e19, 1e20, 1e21, 1e22};
    if (!more && w < 1ull << 53 && abs(e) < 23) return e < 0 ? (double)w / small[-e] : (double)w * small[e];
    if (e < -307 || e > 288) return strtod(all, NULL); // near the ends
    int up = __builtin_clzll(w);
    u128 t = tens[e - TEN_MIN], x = (u128)(w << up) * (u64)(t >> 64) + ((u128)(w << up) * (u64)t >> 64);
    int two = log2_ten(e) - 63 - up;
    double a = flt_near(x - 1, two), b = flt_near(x + 1 + (more ? ((u128)(u64)(t >> 64) + 1) << up : 0), two);
    return a == b ? a : strtod(all, NULL);
}

// 0 not numeric, 1 a number followed by something else, 2 numeric. After the end there is something that is not a digit
static int num_read(const char *p, const char *end, Value *out) {
    const char *q;
    while (p < end && is_space(*p)) p++;
    q = p + (p < end && (*p == '-' || *p == '+'));
    const char *digits = q;
    while (q < end && *q >= '0' && *q <= '9') q++;
    size_t nd = q - digits;
    bool flt = false;
    if (q < end && *q == '.') {
        const char *f = q + 1;
        while (f < end && *f >= '0' && *f <= '9') f++;
        if (f - q - 1 + nd) { nd += f - q - 1; q = f; flt = true; }
    }
    if (!nd) return 0;
    if (q < end && (*q | 32) == 'e') {
        const char *e = q + 1;
        if (e < end && (*e == '-' || *e == '+')) e++;
        if (e < end && *e >= '0' && *e <= '9') { while (e < end && *e >= '0' && *e <= '9') e++; q = e; flt = true; }
    }
    i64 v = 0;
    if (!flt) for (const char *d = digits; d < q && !flt; d++)
        flt = __builtin_mul_overflow(v, 10, &v) || (*p == '-' ? __builtin_sub_overflow(v, *d - '0', &v)
                                                              : __builtin_add_overflow(v, *d - '0', &v));
    if (flt) { double d = flt_read(digits); *out = FLT(*p == '-' ? -d : d); } else *out = INT(v);
    while (q < end && is_space(*q)) q++;
    return q == end ? 2 : 1;
}
static int str_num(Str *s, Value *out) { return num_read(s->s, s->s + s->len, out); }

static const char *int_text(i64 i, char buf[40], u32 *len) {
    char *p = buf + 40;
    u64 v = i < 0 ? -(u64)i : (u64)i;
    static const char two[] = "00010203040506070809101112131415161718192021222324252627282930313233343536373839404142434445464748495051525354555657585960616263646566676869707172737475767778798081828384858687888990919293949596979899";
    for (; v > 9; v /= 100) { p -= 2; memcpy(p, two + v % 100 * 2, 2); }
    if (v || p == buf + 40) *--p = (char)('0' + v);
    if (i < 0) *--p = '-';
    *len = (u32)(buf + 40 - p);
    return p;
}
static const char *flt_text(double d, char buf[40], u32 *len) { // the shortest form that reads back as the same number: 0.0001, 1.0E-5, 1.0E+17
    if (fabs(d) < 1e15 && d == (double)(i64)d && (d != 0 || !signbit(d))) return int_text((i64)d, buf, len);
    char t[40], *p = buf;
    int ex = 0;
    u32 n;
    const char *digit = int_text(d ? (i64)flt_digits(fabs(d), &ex) : 0, t, &n);
    ex += (int)n - 1; // of the first digit
    while (n > 1 && digit[n - 1] == '0') n--;
    if (signbit(d)) *p++ = '-';
    #define PUT(s, k) (memcpy(p, s, (size_t)(k)), p += (k))
    if (ex < -4 || ex >= 17) {
        *p++ = *digit; *p++ = '.';
        if (n > 1) PUT(digit + 1, n - 1); else *p++ = '0';
        *p++ = 'E'; *p++ = ex < 0 ? '-' : '+';
        u32 m; char x[40]; const char *of = int_text(abs(ex), x, &m);
        PUT(of, m);
    } else if (ex < 0) { PUT("0.000", 1 - ex); PUT(digit, n); }
    else if ((int)n > ex + 1) { PUT(digit, ex + 1); *p++ = '.'; PUT(digit + ex + 1, (int)n - ex - 1); }
    else { PUT(digit, n); PUT("0000000000000000", ex + 1 - (int)n); }
    #undef PUT
    *len = (u32)(p - buf);
    return buf;
}
// Text of a value: scalars are written to buf, strings stay where they are.
static const char *text(Value *v, char buf[40], u32 *len) {
    switch (v->t) {
    case T_STR: *len = v->s->len; return v->s->s;
    case T_BOOL: *len = v->i != 0; return "1";
    case T_INT: return int_text(v->i, buf, len);
    case T_FLT:
        if (isnan(v->d)) { *len = 3; return "NAN"; }
        if (isinf(v->d)) { *len = v->d < 0 ? 4 : 3; return v->d < 0 ? "-INF" : "INF"; }
        return flt_text(v->d, buf, len);
    case T_ARR: *len = 5; return "Array";
    case T_FN: *len = 8; return "Function";
    case T_MEM: *len = 6; return "Struct";
    }
    *len = 0;
    return "";
}
static Str *to_str(Th *th, Value *v) { // new reference
    if (v->t == T_STR) return copy(*v).s;
    char buf[40]; u32 n;
    const char *s = text(v, buf, &n);
    return str_new(th, s, n);
}

// --------------------------------------------------------------------------------------- arrays

static Arr *arr_make(Th *th, u32 cap) { // with room for so many
    u32 room = cap <= 16 ? cap : 0;
    Arr *a = take(th, ARR_SIZE(room));
    memset(a, 0, offsetof(Arr, in));
    a->rc = 1; a->cap = cap; a->room = room;
    a->v = room == cap ? FIRST(a) : take(th, cap * sizeof(Value));
    return a;
}
static Arr *arr_new(Th *th) { return arr_make(th, 4); }
// The names of a are its first n, and s comes after them. If others have already gone on in the same way it is there; if they went on
// differently, or nobody began, a does as the last one who had these names and added s. So those made alike end up with the same names.
static void arr_name(Th *th, Arr *a, Str *s) {
    Names *k = a->names;
    u32 n = a->n;
    if (!k || (n < k->n && !str_eq(k->k[n], s)) || (n == k->n && COUNT(k->rc) >= FOREVER)) { // others read it: it does not get longer
        Names **last = th->names + (str_hash(s) + (n ? str_hash(k->k[n - 1]) * 31 : 0)) % 64, *o = *last;
        bool same = o && o->n > n && str_eq(o->k[n], s);
        for (u32 i = 0; i < n && same; i++) same = o->k[i] == k->k[i];
        if (!same) {
            if (o) unname(th, o);
            o = *last = take(th, sizeof *o);
            *o = (Names){.rc = 1, .n = n}; // and nothing after them: the optimizer may look there, on a way that is never taken
            for (u32 i = 0; i < n; i++) o->k[i] = copy(STR(k->k[i])).s;
        }
        rc_up(&o->rc);
        if (k) unname(th, k);
        a->names = k = o;
    }
    if (n == k->n) k->k[k->n++] = COUNT(s->rc) == KEPT ? str_new(th, "", 0) : copy(STR(s)).s; // the key of null
    a->keyed = true;
}

static void arr_link(Arr *a) { // rebuilds the index
    memset(a->h, 0xFF, a->cap * 2 * sizeof(u32));
    for (u32 i = 0; i < a->n; i++) {
        if (ENTRY(a)[i].v.t == T_UNDEF) continue;
        u32 *slot = chain_of(a, ENTRY(a)[i].i);
        ENTRY(a)[i].v.x = *slot;
        *slot = i;
    }
}
static void arr_room(Th *th, Arr *a) { // room for one more entry
    if (a->n < a->cap) return;
    if (a->h && a->count < a->n - a->n / 4) { // many deletions: compact
        u32 n = 0;
        for (u32 i = 0; i < a->n; i++) if (ENTRY(a)[i].v.t != T_UNDEF) ENTRY(a)[n++] = ENTRY(a)[i];
        a->n = n;
        arr_link(a);
        return;
    }
    size_t old = a->cap * ARR_UNIT(a);
    if (old > SMALL && a->v != FIRST(a)) a->v = mem(th, a->v, old * 2);
    else {
        Value *v = a->v;
        a->v = take(th, old * 2);
        memcpy(a->v, v, old);
        if (v != FIRST(a)) give(th, v, old);
    }
    a->cap *= 2;
    if (a->h) { a->h = (u32 *)(ENTRY(a) + a->cap); arr_link(a); }
}
static void arr_tohash(Th *th, Arr *a) {
    Value *v = a->v;
    Names *k = a->names;
    u32 cap = a->cap;
    for (a->cap = 4; a->cap <= a->n; a->cap *= 2) {}
    a->v = take(th, a->cap * (sizeof(Entry) + 2 * sizeof(u32)));
    a->h = (u32 *)(ENTRY(a) + a->cap); a->keyed = true; a->names = NULL;
    for (u32 i = 0; i < a->n; i++) ENTRY(a)[i] = (Entry){v[i], k ? str_hash(k->k[i]) : i, k ? copy(STR(k->k[i])).s : NULL};
    if (v != FIRST(a)) give(th, v, cap * sizeof(Value));
    if (k) unname(th, k);
    arr_link(a);
}
static Arr *arr_dup(Th *th, Arr *a, u32 cap) {
    Arr *b = arr_make(th, a->h ? 0 : cap);
    b->n = a->n; b->count = a->count; b->cap = cap; b->next = a->next; b->type = a->type; b->names = a->names; b->keyed = a->keyed;
    if (a->names) rc_up(&a->names->rc);
    if (a->h) b->v = take(th, cap * ARR_UNIT(a));
    memcpy(b->v, a->v, a->n * (a->h ? sizeof(Entry) : sizeof(Value)));
    if (a->h) { b->h = (u32 *)(ENTRY(b) + cap); memcpy(b->h, a->h, cap * 2 * sizeof(u32)); }
    for (u32 i = 0; i < a->n; i++) {
        copy(a->h ? ENTRY(a)[i].v : a->v[i]);
        if (a->h && ENTRY(a)[i].k) rc_up(&ENTRY(a)[i].k->rc);
    }
    return b;
}
// Keys as in PHP: "12" becomes 12, null "", floats and bools integers. False if the type cannot be a key.
static bool key_norm(Value *k, i64 *i, Str **s) {
    static Str empty = {.rc = KEPT, .s = {[15] = 0}};
    *s = NULL;
    switch (k->t) {
    case T_INT: case T_BOOL: *i = k->i; return true;
    case T_FLT: *i = k->d >= -9.2e18 && k->d <= 9.2e18 ? (i64)k->d : 0; return true;
    case T_NULL: *s = &empty; *i = str_hash(&empty); return true;
    case T_STR: {
        Str *t = k->s;
        const char *p = t->s;
        u32 neg = t->len > 1 && *p == '-', n = t->len - neg;
        if (n && n < 20 && p[neg] >= '0' && p[neg] <= '9' && (p[neg] != '0' || (n == 1 && !neg))) {
            i64 v = 0; u32 j = neg;
            for (; j < t->len && p[j] >= '0' && p[j] <= '9'; j++)
                if (__builtin_mul_overflow(v, 10, &v) || __builtin_sub_overflow(v, p[j] - '0', &v)) break;
            if (j == t->len && (neg || v != INT64_MIN)) { *i = neg ? v : -v; return true; }
        }
        *s = t; *i = str_hash(t);
        return true;
    }
    }
    return false;
}
static Entry *hash_at(Arr *a, i64 i, Str *s) {
    for (u32 at = *chain_of(a, i); at != UINT32_MAX; at = ENTRY(a)[at].v.x) {
        Entry *e = ENTRY(a) + at;
        if (e->i == i && (s ? e->k && str_eq(e->k, s) : !e->k)) return e;
    }
    return NULL;
}
static Value *arr_at(Arr *a, i64 i, Str *s) {
    if (a->h) { Entry *e = hash_at(a, i, s); return e ? &e->v : NULL; }
    if (a->names) {
        for (u32 j = 0; s && j < a->n; j++) if (a->names->k[j] == s || (str_hash(a->names->k[j]) == (u32)i && str_eq(a->names->k[j], s))) return a->v + j;
        return NULL;
    }
    return !s && (u64)i < a->n && a->v[i].t != T_UNDEF ? a->v + i : NULL;
}
static Value *arr_slot(Th *th, Arr *a, i64 i, Str *s) { // finds or creates
    Value *v = arr_at(a, i, s);
    if (v) return v;
    bool names = s && !a->h && a->n < FIELDS && !a->keyed == !a->n;
    if (!a->h && !names && (s || a->keyed || i != a->n || a->next != i)) arr_tohash(th, a);
    arr_room(th, a);
    if (!s && i >= a->next) a->next = i == INT64_MAX ? i : i + 1;
    a->count++;
    if (names) arr_name(th, a, s);
    if (!a->h) { v = a->v + a->n++; v->t = T_NULL; return v; }
    if (s && COUNT(s->rc) == KEPT) s = str_new(th, "", 0); // the key of null
    else if (s) rc_up(&s->rc);
    u32 *slot = chain_of(a, i);
    ENTRY(a)[a->n] = (Entry){{.t = T_NULL, .x = *slot}, i, s};
    *slot = a->n;
    return &ENTRY(a)[a->n++].v;
}
static Value *arr_get(Arr *a, const char *key) { // a can be null
    if (!a) return NULL;
    u32 len = (u32)strlen(key), hash = hash_bytes(key, len, false);
    for (u32 j = 0; a->names && j < a->n; j++) if (a->names->k[j]->len == len && !memcmp(a->names->k[j]->s, key, len)) return a->v + j;
    for (u32 at = a->h ? *chain_of(a, hash) : UINT32_MAX; at != UINT32_MAX; at = ENTRY(a)[at].v.x) {
        Entry *e = ENTRY(a) + at;
        if (e->k && e->i == hash && e->k->len == len && !memcmp(e->k->s, key, len)) return &e->v;
    }
    return NULL;
}
static void arr_push(Th *th, Arr *a, Value v) { set(th, arr_slot(th, a, a->next, NULL), v); }
static void arr_put(Th *th, Arr *a, const char *key, Value v) {
    Str *k = str_new(th, key, strlen(key));
    set(th, arr_slot(th, a, str_hash(k), k), v);
    drop(th, STR(k));
}
static void arr_del(Th *th, Arr *a, i64 i, Str *s) {
    Value *v = arr_at(a, i, s);
    if (!v) return;
    if (a->names) { arr_tohash(th, a); v = arr_at(a, i, s); } // it could not say that one of its names is missing
    Value old = *v; Str *k = NULL;
    if (a->h) {
        Entry *e = (Entry *)v;
        u32 at = (u32)(e - ENTRY(a)), *link = chain_of(a, i);
        while (*link != at) link = &ENTRY(a)[*link].v.x;
        *link = v->x;
        k = e->k; e->k = NULL;
    }
    v->t = T_UNDEF;
    a->count--;
    while (a->n && (a->h ? ENTRY(a)[a->n - 1].v.t : a->v[a->n - 1].t) == T_UNDEF) a->n--;
    drop(th, old);
    if (k) drop(th, STR(k));
}
#define EACH(arr, i, val) for (u32 i = 0; i < (arr)->n; i++) \
    for (Value *val = (arr)->h ? &ENTRY(arr)[i].v : (arr)->v + i; val && val->t != T_UNDEF; val = NULL)
static Value key_at(Arr *a, u32 i) { return !a->keyed ? INT(i) : a->names ? STR(a->names->k[i]) : ENTRY(a)[i].k ? STR(ENTRY(a)[i].k) : INT(ENTRY(a)[i].i); }
static i64 key_of(Arr *a, u32 i, Str **s) { Value k = key_at(a, i); *s = k.t == T_STR ? k.s : NULL; return *s ? str_hash(*s) : k.i; } // as key_norm()

// --------------------------------------------------------------------------------------- errors

// For now an error is an array with type, message, file, line: it becomes an object once there are classes.
static Value error_new(Th *th, const char *type, const char *fmt, ...) {
    char buf[400];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    Arr *a = arr_new(th);
    arr_put(th, a, "type", str_lit(th, type));
    arr_put(th, a, "message", str_lit(th, buf));
    return ARR(a);
}
#define THROW(type, ...) ph_throw(th, pc, error_new(th, type, __VA_ARGS__))
static const char *const type_names[] = {"null", "bool", "int", "float", "?", "string", "array", "function", "struct"};

static struct { bool on, failed; } dry; // a dry run: see dry_run
static bool error_is(Value *e, const char *type) { Value *t = e->t == T_ARR ? arr_get(e->a, "type") : NULL; return t && t->t == T_STR && !strcmp(t->s->s, type); }
static void where(Value *r, Ins *pc, const char **file, u32 *line) { // of an instruction, or of who called it if that is in the prelude
    for (;; r -= FRAME(r)->delta) {
        Fn *f = FRAME(r)->fn;
        *file = f->file; *line = f->line[pc - f->code];
        if (strcmp(f->file, "prelude") || !FRAME(r)->delta) return;
        pc = FRAME(r)->ret - 1;
    }
}
API int ph_throw(Th *th, Ins *pc, Value err) { // without pc it only leaves the error in th->err
    if (dry.on) { drop(th, err); dry.failed = true; th->pc = &th->halt; return 2; }
    if (!pc) { set(th, &th->err, err); return 3; }
    Fn *f = FRAME(th->r)->fn;
    th->raised = false;
    if (err.t == T_ARR && COUNT(err.a->rc) == 1 && !arr_get(err.a, "line")) {
        const char *file; u32 line;
        where(th->r, pc, &file, &line);
        arr_put(th, err.a, "file", str_lit(th, file));
        arr_put(th, err.a, "line", INT(line));
    }
    for (;;) {
        Value *r = th->r;
        u32 at = (u32)(pc - f->code);
        for (u32 i = 0; i < f->ntries; i++) {
            Try *t = f->tries + i;
            if (at < t->start || at >= t->end) continue;
            for (u32 j = t->reg; j < f->nregs; j++) set(th, r + j, NIL);
            set(th, r + t->reg, err);
            th->pc = f->code + t->target;
            return 2;
        }
        Frame fr = *FRAME(r);
        for (u32 i = 0; i < f->nregs; i++) if (!GIVEN_REF(&fr, i)) { drop(th, r[i]); r[i].t = T_NULL; }
        r[-1].t = r[-2].t = T_NULL;
        th->r = r - fr.delta;
        if (fr.ret == &th->halt) { th->err = err; th->failed = true; th->pc = fr.ret; return 2; }
        if (f->refs & (fr.nargs < 64 ? (1ull << fr.nargs) - 1 : ~0ull)) { r[-2] = err; th->raised = true; th->pc = fr.ret; return 2; } // the caller takes them back, then LAND
        pc = fr.ret - 1;
        f = FRAME(th->r)->fn;
    }
}
#define THING(v) (*(void **)DATA((v).m))
static Arr *mem_arr(Th *th, Mem *m);
API int ph_fail(Th *th, Ins *pc, int code, Value *v) {
    const char *t = type_names[v->t];
    if (code == E_FOREACH && v->t == T_MEM) {
        Type *k = v->m->type;
        Value x = k->each ? k->each(th, THING(*v)) : ARR(mem_arr(th, v->m));
        if (th->failed) { th->failed = false; return ph_throw(th, pc, x); }
        set(th, v, x);
        return ph_next(th, v, th->r + pc->c);
    }
    if (code == E_INDEX) return THROW("Error", "cannot write an element into %s", t);
    return THROW("TypeError", "foreach needs an array, not %s", t);
}

// --------------------------------------------------------------------------- types and layouts

enum { K_TYPE, K_MEMORY, K_FILE }; // typedef, memdef, the names of a file
#define X(n) O_##n,
#define XK(n) O_##n, O_##n,
enum { L_C = O_COUNT, L_SELF, L_AGAIN, L_CAST }; // only in loops: a call of a C function, of the function itself, the same before returning, to a number
static const u8 base_op[] = {OPS(X, XK) L_C, L_SELF, L_AGAIN, L_CAST}; // without _K
#undef X
#undef XK
#define TYPE(p) INT((i64)(intptr_t)(p))

static void names_lock(Th *th, bool on); // while it runs: of who adds functions or types to the program, or looks for them by name
static Type *type_new(Th *th, const char *name, u8 kind) {
    Type *t = keep(th, sizeof *t);
    *t = (Type){.name = name, .kind = kind, .id = th->vm->ntypes, .known = kind == K_FILE};
    WIDEN(th, th->vm->types, th->vm->ntypes);
    return th->vm->types[th->vm->ntypes++] = t;
}
static Value *type_method(Type *t, Str *name, int depth) { // the type itself, then its list in order
    if (!t || depth > 32) return NULL;
    Value *v = t->names.t == T_ARR ? arr_at(t->names.a, str_hash(name), name) : NULL;
    for (u32 i = 0; !v && i < t->nlist; i++) v = type_method(t->list[i], name, depth + 1);
    return v;
}
static bool type_is(Type *t, Type *what, int depth) {
    if (!t || t == what) return t;
    for (u32 i = 0; depth < 32 && i < t->nlist; i++) if (type_is(t->list[i], what, depth + 1)) return true;
    return false;
}
static bool same_layout(Ctype *a, Ctype *b) {
    if (a == b) return true;
    if (a->kind != b->kind || a->size != b->size || a->n != b->n) return false;
    return a->kind == C_STRUCT ? a->f == b->f : a->kind != C_ARRAY || same_layout(a->of, b->of);
}

static Mem *mem_new(Th *th, Type *type) {
    size_t size = MEM_SIZE(type->ct);
    Mem *m = memset(take(th, size), 0, size);
    m->rc = 1; m->type = type; m->shape = type->ct->shape;
    return m;
}
typedef struct { Ctype *t; u32 off; } Part;
static Part part(Ctype *t, u32 i) { return t->kind == C_ARRAY ? (Part){t->of, i * t->of->size} : (Part){t->f[i].t, t->f[i].off}; } // an element or a field
static void mem_values(Th *th, u8 *p, Ctype *t, bool add) { // counts the ph values inside, or releases them
    if (!t->any) return;
    if (t->kind == C_ANY) { if (add) copy(*(Value *)p); else drop(th, *(Value *)p); }
    else for (u32 i = 0; i < t->n; i++) { Part q = part(t, i); mem_values(th, p + q.off, q.t, add); }
}
static void mem_free(Th *th, Mem *m) {
    if (m->type->end) m->type->end(th, THING(MEM(m)));
    mem_values(th, m->data, m->type->ct, false);
    drop(th, m->extra);
    (m->rc ? give_all : give)(th, m, MEM_SIZE(m->type->ct));
}
static Mem *mem_copy(Th *th, u8 *p, Type *type, Value extra) {
    Mem *m = mem_new(th, type);
    memcpy(m->data, p, type->ct->size);
    mem_values(th, p, type->ct, true);
    m->extra = copy(extra);
    return m;
}
// ---- Things of C: a database, a connection, a document. The value holds what a library made. Who copies it has the same one, and it ends when nobody
// has it. Its methods are in the tables of the library, "PDO.exec". each: the array that foreach goes through, or an error with th->failed.
[[maybe_unused]] static Type *thing_type(Th *th, const char *name, void (*end)(Th *, void *), Value (*each)(Th *, void *), const char *(*cross)(Th *, void *)) {
    names_lock(th, true);
    for (u32 i = 0; i < th->vm->ntypes; i++) if (th->vm->types[i]->end == end && !strcmp(th->vm->types[i]->name, name)) { Type *t = th->vm->types[i]; names_lock(th, false); return t; } // another thread made it
    Type *t = type_new(th, name, K_MEMORY);
    t->known = true; t->each = each; t->cross = cross;
    t->ct = keep(th, sizeof(Ctype));
    *t->ct = (Ctype){.name = name, .shape = t->id + 1, .kind = C_STRUCT, .size = sizeof(void *), .align = sizeof(void *), .any = true, .type = t};
    t->end = end;
    names_lock(th, false);
    return t;
}
static Ctype ph_field = {.name = "field", .kind = C_VOID}; // of a thing of C that has get and put
[[maybe_unused]] static Value thing(Th *th, Type *t, void *p) { Value v = MEM(mem_new(th, t)); THING(v) = p; return v; }
static bool mem_field(u8 **p, Ctype **t, i64 i, Str *s) { // from a struct or an array to one of its elements
    if ((*t)->kind == C_ARRAY && !s && (u64)i < (*t)->n) { *t = (*t)->of; *p += i * (*t)->size; return true; }
    if ((*t)->kind == C_STRUCT && s) for (Field *f = (*t)->f, *end = f + (*t)->n; f < end; f++)
        if (f->name == s || str_eq(f->name, s)) { *p += f->off; *t = f->t; return true; }
    return false;
}
static Value mem_load(Th *th, u8 *p, Ctype *t) { // new reference
    if (t->kind < C_ANY) return c_get(p, t->kind);
    if (t->kind == C_ANY) return copy(*(Value *)p);
    if (t->kind == C_ARRAY && t->of->text) return STR(str_new(th, (char *)p, strnlen((char *)p, t->n)));
    return MEM(mem_copy(th, p, t->type, NIL));
}
static Arr *mem_arr(Th *th, Mem *m) { // the same content as an ordinary array
    Arr *a = arr_new(th);
    Ctype *t = m->type->ct;
    for (u32 i = 0; i < t->n; i++) {
        Part q = part(t, i);
        Str *s = t->kind == C_ARRAY ? NULL : t->f[i].name;
        set(th, arr_slot(th, a, s ? str_hash(s) : i, s), mem_load(th, m->data + q.off, q.t));
    }
    if (m->extra.t == T_ARR) EACH(m->extra.a, i, v) { Str *s; i64 k = key_of(m->extra.a, i, &s); set(th, arr_slot(th, a, k, s), copy(*v)); }
    return a;
}
static bool to_num(Value *v, Value *out);
static bool to_int(Value v, i64 *out);
static Arr *writable(Th *th, Value *p);
static const char *c_address(Th *th, Csig *s, Clo *f, void **at);
static int mem_store(Th *th, Ins *pc, u8 *p, Ctype *t, Value *v, Value *extra) { // extra: where unknown fields go, or null
    Value x; i64 i;
    if (t->kind == C_ANY) return set(th, (Value *)p, copy(*v));
    if (t->kind == C_BOOL) { *p = truth(v); return 0; }
    if (t->of && t->kind < C_ANY && v->t == T_FN) {
        const char *no = c_address(th, t->of->sig, v->f, (void **)p);
        return no ? THROW("TypeError", "%s", no) : 0;
    }
    if (t->kind < C_ANY) {
        if (!to_num(v, &x)) return THROW("TypeError", "%s cannot be made from %s", t->name, type_names[v->t]);
        if (c_put(p, t->kind, &x)) return 0;
        Value whole = INT(0); // a float into an integer field loses its fraction, as in PHP
        if (x.t == T_FLT && to_int(x, &whole.i) && c_put(p, t->kind, &whole)) return 0;
        char b[40]; u32 n; const char *s = text(&x, b, &n);
        return THROW("Error", "%.*s does not fit in %s", (int)n, s, t->name);
    }
    if (t->kind == C_ARRAY && t->of->text && v->t == T_STR) {
        if (v->s->len > t->n) return THROW("Error", "\"%.40s\" does not fit in %s", v->s->s, t->name);
        memset(p, 0, t->n);
        memcpy(p, v->s->s, v->s->len);
        return 0;
    }
    if (v->t == T_MEM && !same_layout(v->m->type->ct, t)) {
        x = ARR(mem_arr(th, v->m));
        int e = mem_store(th, pc, p, t, &x, extra);
        drop(th, x);
        return e;
    }
    if (v->t != T_NULL && v->t != T_ARR && v->t != T_MEM) return THROW("TypeError", "%s cannot be made from %s", t->name, type_names[v->t]);
    if (v->t == T_MEM && v->m->extra.t == T_ARR && !extra) return THROW("Error", "extra fields cannot be stored inside another layout");
    mem_values(th, p, t, false);
    memset(p, 0, t->size);
    if (v->t == T_MEM) {
        memcpy(p, v->m->data, t->size);
        mem_values(th, p, t, true);
        if (extra) set(th, extra, copy(v->m->extra));
    }
    if (v->t == T_ARR) EACH(v->a, at, from) { // by name; a list fills the fields in order
        Str *s;
        u8 *q = p; Ctype *ft = t;
        i = key_of(v->a, at, &s);
        if (t->kind == C_STRUCT && !s && (u64)i < t->n) { q += t->f[i].off; ft = t->f[i].t; }
        else if (!mem_field(&q, &ft, i, s)) {
            if (extra && t->kind == C_STRUCT) { set(th, arr_slot(th, writable(th, extra), i, s), copy(*from)); continue; }
            return s ? THROW("Error", "%s has no field %s", t->name, s->s) : THROW("Error", "%s has no element %lld", t->name, (long long)i);
        }
        int e = mem_store(th, pc, q, ft, from, NULL);
        if (e) return e;
    }
    return 0;
}
static bool same(Value *b, Value *c);
static bool mem_same(u8 *p, u8 *q, Ctype *t) {
    if (t->kind == C_ANY) return same((Value *)p, (Value *)q);
    if (!t->any) return !memcmp(p, q, t->size); // padding is always zero
    for (u32 i = 0; i < t->n; i++) {
        Part x = part(t, i);
        if (!mem_same(p + x.off, q + x.off, x.t)) return false;
    }
    return true;
}
// Moves th->at from th->ref to one of its elements. whole: the value it belongs to, null inside a nested layout.
static bool mem_enter(Th *th, Value *key, i64 i, Str *s, Mem **whole) {
    Value *v = th->ref;
    *whole = NULL;
    if (v != &th->cell) {
        if (v->m->type->end) { th->at.t = v->m->type->ct; return false; } // it has no fields
        if (COUNT(v->m->rc) > 1) set(th, v, MEM(mem_copy(th, v->m->data, v->m->type, v->m->extra)));
        *whole = v->m;
        th->at.p = v->m->data; th->at.t = v->m->type->ct;
    }
    return field(&th->at.p, &th->at.t, key) || mem_field(&th->at.p, &th->at.t, i, s);
}
static int mem_point(Th *th, bool load) { // th->ref becomes the field at th->at
    if (th->at.t->kind == C_ANY) { th->ref = (Value *)th->at.p; return 0; }
    th->ref = &th->cell;
    Value v = load ? mem_load(th, th->at.p, th->at.t) : NIL;
    if (v.t == T_STR) { // with room for all the field: it may be on its way to a C function that fills it
        Str *s = str_new(th, NULL, th->at.t->n);
        memset(s->s, 0, s->len + 1);
        memcpy(s->s, v.s->s, s->len = v.s->len);
        drop(th, v);
        v = STR(s);
    }
    return set(th, &th->cell, v);
}
#define HAS_FIELDS(v) ((v)->t == T_MEM && (v)->m->type->get)
static bool thing_point(Th *th, Str *s, bool load) { // th->ref becomes a field of the thing it is on: what is written there goes to its put. False: there is no such field
    Value v = load ? th->ref->m->type->get(th, th->ref, s) : NIL;
    bool there = v.t != T_UNDEF;
    set(th, th->owner, copy(*th->ref));
    rc_up(&s->rc); set(th, th->owner + 1, STR(s));
    th->at.t = &ph_field;
    th->ref = &th->cell;
    set(th, &th->cell, there ? v : NIL);
    return there;
}
API int ph_store(Th *th, Ins *pc, Value *v) {
    if (th->at.t != &ph_field) return mem_store(th, pc, th->at.p, th->at.t, v, NULL);
    Value e = th->owner->m->type->put(th, th->owner, th->owner[1].s, v);
    bool failed = th->failed;
    th->failed = 0;
    return failed ? ph_throw(th, pc, e) : 0;
}
static u32 base_of(Th *th, Type *t) { u32 i = 0; while (i < T_MEM && th->vm->base[i] != t) i++; return i; } // T_MEM: not a base type
static bool cast(Th *th, Value *a, u32 to) { // to a base type, by the rules of the fields of a layout
    Value x;
    if (a->t == to) return true;
    if (to == T_ARR && a->t == T_MEM) x = ARR(mem_arr(th, a->m));
    else if (to == T_BOOL) x = BOOL(truth(a));
    else if (to == T_STR && a->t <= T_FLT) x = STR(to_str(th, a));
    else if ((to != T_INT && to != T_FLT) || !to_num(a, &x)) return false;
    else if (to == T_FLT) x = FLT(number(&x));
    else { i64 i; if (!to_int(x, &i)) return false; x = INT(i); }
    set(th, a, x);
    return true;
}
static int as(Th *th, Ins *pc, Value *a, Value *type) { // $a: T
    Type *t = th->vm->types[type->i];
    if (type_of(a) == t) return 0;
    if (type->x) { // a base type
        if (cast(th, a, type->x - 1)) return 0;
        char b[40]; u32 n; const char *s = a->t == T_FLT ? text(a, b, &n) : "";
        return *s ? THROW("Error", "%.*s does not fit in %s", (int)n, s, t->name) : THROW("TypeError", "%s cannot be made from %s", t->name, type_names[a->t]);
    }
    if (!t->ct) {
        if (a->t == T_MEM) set(th, a, ARR(mem_arr(th, a->m)));
        if (!writable(th, a)) return THROW("TypeError", "%s cannot be made from %s", t->name, type_names[a->t]);
        a->a->type = t;
        return 0;
    }
    if (a->t == T_MEM && COUNT(a->m->rc) == 1 && same_layout(a->m->type->ct, t->ct)) { a->m->type = t; return 0; }
    Mem *m = mem_new(th, t);
    int e = mem_store(th, pc, m->data, t->ct, a, &m->extra);
    if (e) { drop(th, MEM(m)); return e; }
    return set(th, a, MEM(m));
}
API int ph_as(Th *th, Ins *pc, Value *a, Value *b, Value *type) {
    int e = as(th, pc, b, type);
    return e || a == b ? e : op_TAKE(th, NULL, pc, a, b, b);
}
API int ph_is(Th *th, Value *a, Value *b, Value *type) {
    Type *t = th->vm->types[type->i];
    return set_bool(th, a, type_is(type_of(b), t, 0) || th->vm->base[b->t] == t);
}
static void adopt(Th *th, Arr *a, Value *v, Str *s);
static Value *std_method(Th *th, Type *t, const char *name);
static Value *method_of(Th *th, Value *self, Str *name) {
    Value *f = type_method(type_of(self), name, 0);
    return f ? f : type_method(th->vm->base[self->t], name, 0);
}
API int ph_method(Th *th, Ins *pc, Value *base, Value *name) {
    Type *t = type_of(base + 2), *any = t ? t : th->vm->base[base[2].t];
    Found *known = found(th, any, name->s, base[2].t);
    bool hit = known->type == any && known->name == name->s && known->kind == base[2].t;
    names_lock(th, true);
    Value *f = hit ? NULL : method_of(th, base + 2, name->s);
    if (!f && t && (t->end || base[2].t == T_ARR)) f = std_method(th, t, name->s->s);
    Clo *m = f && f->t == T_FN ? f->f : NULL;
    names_lock(th, false);
    if (!f && base[2].t == T_ARR && ((f = named(base + 2, name)) || (f = arr_at(base[2].a, str_hash(name->s), name->s))) && f->t == T_FN && f->f->fn->c) { // $lib.f(): no $this
        *known = (Found){any, name->s, NULL, base[2].t}; // no such method
        adopt(th, base[2].a, f, name->s);
        base[0] = *f; // not counted: it is of the program
        set(th, base + 2, (Value){.t = T_UNDEF});
        return 1;
    }
    if (!m) return THROW("Error", "%s has no method %s", t ? t->name : type_names[base[2].t], name->s->s);
    *known = (Found){any, name->s, m, base[2].t}; // forgotten when a file adds names
    base[0] = FN(m); // not counted: methods are never freed
    return !(m->fn->refs & 1);
}

// ---------------------------------------------------------------------------------- slow paths

API bool ph_truth(Value *v) {
    switch (v->t) {
    case T_NULL: return false;
    case T_FLT: return v->d != 0;
    case T_STR: return v->s->len > 1 || (v->s->len == 1 && v->s->s[0] != '0');
    case T_ARR: return v->a->count != 0;
    case T_FN: case T_MEM: return true;
    }
    return v->i != 0;
}
static bool to_num(Value *v, Value *out) {
    switch (v->t) {
    case T_NULL: *out = INT(0); return true;
    case T_BOOL: *out = INT(v->i); return true;
    case T_INT: case T_FLT: *out = *v; return true;
    case T_STR: return str_num(v->s, out) != 0;
    }
    return false;
}
static double dbl(Value v) { return v.t == T_INT ? (double)v.i : v.d; }
static Value *twin(Arr *a, u32 i, Arr *in) { Str *s; i64 k = key_of(a, i, &s); return arr_at(in, k, s); } // the element of in with the key of element i of a
static bool to_int(Value v, i64 *out) {
    if (v.t == T_INT) { *out = v.i; return true; }
    if (!(v.d >= -9223372036854775808.0 && v.d < 9223372036854775808.0)) return false;
    *out = (i64)v.d;
    return true;
}
API int ph_arith(Th *th, Ins *pc, Value *a, Value *b, Value *c, int op) {
    Value x, y;
    Value *bad = !to_num(b, &x) ? b : !to_num(c, &y) ? c : NULL;
    if (bad && bad->t == T_STR) return THROW("TypeError", "the string \"%.40s\" is not a number", bad->s->s);
    if (bad) return THROW("TypeError", "arithmetic on %s", type_names[bad->t]);
    bool ints = x.t == T_INT && y.t == T_INT;
    i64 i, j, v;
    switch (op) {
    case O_ADD: return ints && !__builtin_add_overflow(x.i, y.i, &v) ? set_int(th, a, v) : set_flt(th, a, dbl(x) + dbl(y));
    case O_SUB: return ints && !__builtin_sub_overflow(x.i, y.i, &v) ? set_int(th, a, v) : set_flt(th, a, dbl(x) - dbl(y));
    case O_MUL: return ints && !__builtin_mul_overflow(x.i, y.i, &v) ? set_int(th, a, v) : set_flt(th, a, dbl(x) * dbl(y));
    case O_DIV:
        if (dbl(y) == 0) return THROW("DivisionByZeroError", "division by zero");
        return set_flt(th, a, dbl(x) / dbl(y));
    case O_POW:
        if (ints && y.i >= 0) {
            i64 base = x.i, n = y.i, to;
            for (v = 1; n; ) { // when it becomes too big it goes on with floats, in the order of PHP: 10 ** 23 is 1e23
                bool odd = n & 1;
                i64 with = odd ? v : base;
                n = odd ? n - 1 : n / 2;
                if (__builtin_mul_overflow(with, base, &to)) return set_flt(th, a, odd ? (double)v * (double)base * pow((double)base, (double)n) : (double)v * pow((double)base * (double)base, (double)n));
                if (odd) v = to; else base = to;
            }
            return set_int(th, a, v);
        }
        return set_flt(th, a, pow(dbl(x), dbl(y)));
    }
    if (!to_int(x, &i) || !to_int(y, &j)) return THROW("TypeError", "number out of integer range");
    switch (op) {
    case O_IDIV:
        if (!j) return THROW("DivisionByZeroError", "division by zero");
        return j == -1 && i == INT64_MIN ? set_flt(th, a, -(double)i) : set_int(th, a, i / j);
    case O_MOD:
        if (!j) return THROW("DivisionByZeroError", "modulo by zero");
        return set_int(th, a, j == -1 ? 0 : i % j);
    case O_AND: return set_int(th, a, i & j);
    case O_OR: return set_int(th, a, i | j);
    case O_XOR: return set_int(th, a, i ^ j);
    }
    if (j < 0) return THROW("ArithmeticError", "negative shift");
    if (op == O_SHL) return set_int(th, a, j > 63 ? 0 : (i64)((u64)i << j));
    return set_int(th, a, i >> (j > 63 ? 63 : j));
}

static bool same(Value *b, Value *c) { // ===
    if (b->t != c->t) return false;
    switch (b->t) {
    case T_NULL: return true;
    case T_FLT: return b->d == c->d;
    case T_STR: return str_eq(b->s, c->s);
    case T_ARR:
        if (b->a == c->a) return true;
        if (b->a->count != c->a->count) return false;
        u32 j = 0;
        EACH(b->a, i, v) {
            while ((c->a->h ? ENTRY(c->a)[j].v.t : c->a->v[j].t) == T_UNDEF) j++;
            Value k = key_at(b->a, i), l = key_at(c->a, j);
            if (!same(&k, &l) || !same(v, c->a->h ? &ENTRY(c->a)[j].v : c->a->v + j)) return false;
            j++;
        }
        return true;
    case T_MEM:
        return b->m == c->m || (!b->m->type->end && same_layout(b->m->type->ct, c->m->type->ct) && mem_same(b->m->data, c->m->data, b->m->type->ct)
            && same(&b->m->extra, &c->m->extra));
    }
    return b->i == c->i;
}
static int cmp_flt(double a, double b) { return a < b ? -1 : a > b ? 1 : a == b ? 0 : 2; }
static int cmp_str(Str *a, Str *b) {
    int d = memcmp(a->s, b->s, a->len < b->len ? a->len : b->len);
    return d ? (d < 0 ? -1 : 1) : (a->len > b->len) - (a->len < b->len);
}
static int compare(Value *b, Value *c) { // -1, 0, 1 as in PHP 8; 2 if not comparable
    Value x, y;
    if (b->t == T_MEM || c->t == T_MEM) return same(b, c) ? 0 : 2;
    if (b->t == T_STR && c->t == T_STR) {
        bool word = (u8)b->s->s[0] > '9' || (u8)c->s->s[0] > '9'; // no number starts like that
        if (word || str_num(b->s, &x) != 2 || str_num(c->s, &y) != 2) return cmp_str(b->s, c->s);
    } else if (b->t == T_NULL && c->t == T_STR) return c->s->len ? -1 : 0;
    else if (b->t == T_STR && c->t == T_NULL) return b->s->len ? 1 : 0;
    else if (b->t <= T_BOOL || c->t <= T_BOOL) return (int)truth(b) - (int)truth(c);
    else if (b->t == T_ARR && c->t == T_ARR) {
        if (b->a->count != c->a->count) return b->a->count < c->a->count ? -1 : 1;
        EACH(b->a, i, v) {
            Value *w = twin(b->a, i, c->a);
            int d = w ? compare(v, w) : 2;
            if (d) return d;
        }
        return 0;
    } else if (b->t == T_ARR || c->t == T_ARR) return b->t == T_ARR ? 1 : -1;
    else if (b->t == T_FN || c->t == T_FN) return b->t == c->t && b->f == c->f ? 0 : 2;
    else if ((b->t == T_STR && str_num(b->s, &x) != 2) || (c->t == T_STR && str_num(c->s, &y) != 2)) {
        char bb[40], cb[40]; u32 bn, cn; // number against text: compared as text
        const char *bs = text(b, bb, &bn), *cs = text(c, cb, &cn);
        int d = memcmp(bs, cs, bn < cn ? bn : cn);
        return d ? (d < 0 ? -1 : 1) : (bn > cn) - (bn < cn);
    }
    to_num(b, &x); to_num(c, &y);
    if (x.t == T_INT && y.t == T_INT) return (x.i > y.i) - (x.i < y.i);
    return cmp_flt(dbl(x), dbl(y));
}
static bool equal(Value *b, Value *c) { // ==
    if (b->t == T_STR && c->t == T_STR) return str_eq(b->s, c->s);
    if (b->t != T_ARR || c->t != T_ARR) return compare(b, c) == 0;
    if (b->a == c->a) return true;
    if (b->a->count != c->a->count) return false;
    EACH(b->a, i, v) {
        Value *w = twin(b->a, i, c->a);
        if (!w || !equal(v, w)) return false;
    }
    return true;
}
API int ph_compare(Value *b, Value *c) { int d = compare(b, c); return d == 2 ? 1 : d; }
API bool ph_test(Value *b, Value *c, int op) {
    if (op == O_ID || op == O_NID) return same(b, c) == (op == O_ID);
    if (op == O_EQ || op == O_NE) return equal(b, c) == (op == O_EQ);
    int d = compare(b, c);
    switch (op) {
    case O_LT: return d == -1;
    case O_LE: return d <= 0;
    case O_GT: return d == 1;
    }
    return d == 0 || d == 1; // GE
}
API bool ph_branch(Th *th, Value *b, Value *c, int op) {
    bool yes = op == O_BOOL ? truth(b) : ph_test(b, c, op);
    Value *temps = th->r + FRAME(th->r)->fn->nlocals, *end = th->r + FRAME(th->r)->fn->nregs;
    if (b >= temps && b < end) ph_clear(th, b, 1);
    if (c >= temps && c < end) ph_clear(th, c, 1);
    return yes;
}
API int ph_concat(Th *th, Value *a, Value *b, Value *c) {
    char bb[56], cb[56]; u32 bn, cn; // int_text ends at 40: 16 bytes can be read from wherever it starts
    const char *cs = text(c, cb, &cn);
    if (a == b && b->t == T_STR && COUNT(b->s->rc) == 1 && b != c) { // $s .= x grows in place
        a->s = str_add(th, b->s, cs, cn);
        return 0;
    }
    const char *bs = text(b, bb, &bn);
    Str *s = str_new(th, NULL, (size_t)bn + cn);
    if (bn + cn < 16 && (b->t == T_STR || b->t == T_INT) && (c->t == T_STR || c->t == T_INT)) { // short text is one number
        unsigned __int128 x, y;
        memcpy(&x, bs, 16); memcpy(&y, cs, 16);
        x &= ((unsigned __int128)1 << 8 * bn) - 1; y &= ((unsigned __int128)1 << 8 * cn) - 1;
        x |= y << 8 * bn;
        memcpy(s->s, &x, 16);
    } else { put(s->s, bs, bn); put(s->s + bn, cs, cn); }
    return set(th, a, STR(s));
}
static void flush(Th *th) { Str *s = th->screen->s; fwrite(s->s, 1, s->len, stdout); s->len = 0; }
static void finish(Th *th) { flush(th); fflush(stdout); }
static struct Page *page_of(Echo *o) { for (; o; o = o->up) if (o->page) return o->page; return NULL; }
static Echo *out_new(Th *th, Echo *up) { Echo *o = take(th, (sizeof *o + 15) & ~(size_t)15); *o = (Echo){1, str_new(th, "", 0), up}; return o; }
static void out_drop(Th *th, Echo *o) { // a buffer left open goes in the one before it
    for (Echo *up; !--o->rc; o = up) {
        up = o->up;
        if (up) up->s = str_add(th, up->s, o->s->s, o->s->len);
        drop(th, STR(o->s));
        give(th, o, (sizeof *o + 15) & ~(size_t)15);
        if (!up) return;
    }
}
API int ph_echo(Th *th, Value *c) {
    char buf[40]; u32 n;
    const char *s = text(c, buf, &n);
    Echo *o = th->out;
    Str *big = th->sheet;
    if (big && o->s->cap < SMALL && o->s->len + n > SMALL) { th->sheet = NULL; big = str_add(th, big, o->s->s, o->s->len); drop(th, STR(o->s)); o->s = big; }
    o->s = str_add(th, o->s, s, n);
    if (o == th->screen && o->s->len > 1 << 16) flush(th);
    return 0;
}
// The key found takes the address of the one used to look for it, so that next time named() finds it at once.
static void adopt(Th *th, Arr *a, Value *v, Str *s) {
    if (!v || !s || COUNT(s->rc) == 1 || COUNT(s->rc) == KEPT || COUNT(a->rc) >= FOREVER || (a->names && COUNT(a->names->rc) >= FOREVER)) return;
    Str **k = a->names ? a->names->k + (v - a->v) : &((Entry *)v)->k;
    if (*k == s) return;
    rc_up(&s->rc);
    drop(th, STR(*k));
    *k = s;
}
API int ph_get(Th *th, Ins *pc, Value *a, Value *b, Value *c) { // what is missing is null, never an error
    i64 i; Str *s;
    if (HAS_FIELDS(b)) {
        Value v = key_norm(c, &i, &s) && s ? b->m->type->get(th, b, s) : NIL;
        return set(th, a, v.t == T_UNDEF ? NIL : v);
    }
    if (b->t == T_MEM || b->t == T_UNDEF) {
        bool lent = b->t == T_UNDEF;
        u8 *p = lent ? b->p : b->m->data;
        Ctype *t = lent ? th->vm->types[b->x]->ct : b->m->type->ct;
        if (key_norm(c, &i, &s) && mem_field(&p, &t, i, s)) return set(th, a, mem_load(th, p, t));
        Value *v = !lent && b->m->extra.t == T_ARR && key_norm(c, &i, &s) ? arr_at(b->m->extra.a, i, s) : NULL;
        return set(th, a, v ? copy(*v) : NIL);
    }
    if (b->t == T_ARR && key_norm(c, &i, &s)) {
        Value *v = arr_at(b->a, i, s);
        adopt(th, b->a, v, s);
        return set(th, a, v ? copy(*v) : NIL);
    }
    if (b->t == T_STR && key_norm(c, &i, &s) && !s) {
        if (i < 0) i += b->s->len;
        if (i >= 0 && i < b->s->len) return set(th, a, STR(str_new(th, b->s->s + i, 1)));
    }
    return set(th, a, NIL);
}
static Arr *writable(Th *th, Value *p) { // null becomes an array, a shared array is copied
    if (p->t == T_NULL) set(th, p, ARR(arr_new(th)));
    if (p->t != T_ARR) return NULL;
    if (COUNT(p->a->rc) > 1) { Arr *a = arr_dup(th, p->a, p->a->cap); drop(th, *p); p->a = a; }
    return p->a;
}
API int ph_next(Th *th, Value *b, Value *c) { // foreach over deleted elements
    Arr *s = b->a;
    while (b[1].i < s->n) {
        Value *v = s->h ? &ENTRY(s)[b[1].i].v : s->v + b[1].i;
        b[1].i++;
        if (v->t != T_UNDEF) return set(th, c, copy(*v));
    }
    return 1;
}
API int ph_index(Th *th, Ins *pc, Value *key) {
    i64 i; Str *s;
    if (!key_norm(key, &i, &s)) return THROW("TypeError", "%s cannot be a key", type_names[key->t]);
    if (HAS_FIELDS(th->ref)) {
        u32 then = base_op[pc[1].op];
        if (!s) return THROW("Error", "%s has no element %lld", th->ref->m->type->name, (long long)i);
        thing_point(th, s, then != O_LPUT);
        return th->cell.t == T_ARR && (then == O_LIDX || then == O_LAPP) ? THROW("Error", "%s.%s gives an array: changing that would change nothing", th->owner->m->type->name, s->s) : 0;
    }
    if (th->ref->t == T_MEM || (th->ref == &th->cell && th->at.t != &ph_field)) {
        Mem *whole;
        if (mem_enter(th, key, i, s, &whole)) return mem_point(th, pc[1].op == O_LGET || pc[1].op == O_LPOP);
        if (!whole || th->at.t->kind != C_STRUCT) return s ? THROW("Error", "%s has no field %s", th->at.t->name, s->s)
                                                          : THROW("Error", "%s has no element %lld", th->at.t->name, (long long)i);
        th->ref = &whole->extra;
    }
    Value *known = th->ref->t == T_ARR && COUNT(th->ref->a->rc) == 1 && !th->ref->a->type ? arr_at(th->ref->a, i, s) : NULL;
    if (known) { th->ref = known; return 0; }
    Arr *a = writable(th, th->ref);
    if (!a) return ph_fail(th, pc, E_INDEX, th->ref);
    th->ref = arr_slot(th, a, i, s);
    adopt(th, a, th->ref, s);
    return 0;
}
API int ph_append(Th *th, Ins *pc) {
    Arr *a = writable(th, th->ref);
    if (!a) return ph_fail(th, pc, E_INDEX, th->ref);
    th->ref = arr_slot(th, a, a->next, NULL);
    return 0;
}
API int ph_find(Th *th, Value *key, bool del) {
    i64 i; Str *s;
    Value *p = th->ref;
    if (p && HAS_FIELDS(p)) {
        if (del || !key_norm(key, &i, &s) || !s || !thing_point(th, s, true)) th->ref = NULL;
        return 0;
    }
    if (p && key_norm(key, &i, &s) && (p->t == T_MEM || (p == &th->cell && th->at.t != &ph_field))) {
        Mem *whole;
        if (mem_enter(th, key, i, s, &whole)) {
            mem_point(th, !del);
            if (del && th->ref == &th->cell) { mem_values(th, th->at.p, th->at.t, false); memset(th->at.p, 0, th->at.t->size); }
            else if (del) set(th, th->ref, NIL);
            return 0;
        }
        p = whole ? &whole->extra : NULL;
    }
    th->ref = NULL;
    if (!p || p->t != T_ARR || !key_norm(key, &i, &s) || !arr_at(p->a, i, s)) return 0;
    Arr *a = writable(th, p);
    if (del) arr_del(th, a, i, s); else th->ref = arr_at(a, i, s);
    return 0;
}
API int ph_lit(Th *th, Value *a, Value *c) { return set(th, a, c->t == T_MEM ? MEM(mem_copy(th, c->m->data, c->m->type, NIL)) : ARR(arr_dup(th, c->a, c->a->n))); }
API int ph_newarr(Th *th, Value *a) { return set(th, a, ARR(arr_new(th))); }
API int ph_closure(Th *th, Value *a, Value *proto) {
    Fn *f = proto->f->fn;
    Clo *clo = mem(th, NULL, sizeof(Clo) + f->ncap * sizeof(Value));
    *clo = (Clo){.rc = 1, .n = f->ncap, .fn = f};
    for (u32 i = 0; i < f->ncap; i++) clo->cap[i] = copy(th->r[f->cap[i].from]);
    return set(th, a, FN(clo));
}
API int ph_isa(Th *th, Value *a, Value *err, Value *type) {
    Value *t = err->t == T_ARR ? arr_get(err->a, "type") : NULL;
    return set_bool(th, a, (!strcmp(type->s->s, "Error") && !error_is(err, "Cancelled") && !error_is(err, "Exit")) || (t && t->t == T_STR && str_eq(t->s, type->s))); // who catches all the errors still ends when it is cancelled, or at exit()
}
static Value n_type(Th *th, int n, Value *v);
enum { MARGIN = 32 }; // after the top of a stack. Arguments are in the registers of who calls: here go the defaults of a native function, see std_args
API int ph_grow(Th *th, Ins *pc, u32 need) {
    size_t size = th->top - th->stack, at = th->r - th->stack, old = size + MARGIN;
    if (size > 1 << 25) return THROW("Error", "recursion too deep");
    size = old * 2 + need;
    th->stack = mem(th, th->stack, size * sizeof(Value));
    memset(th->stack + old, 0, (size - old) * sizeof(Value)); // free registers never hold garbage
    th->top = th->stack + size - MARGIN;
    th->r = th->stack + at;
    th->pc = pc;
    return 2;
}
static int c_call(Th *th, Ins *pc, Fn *f, Value *a, u64 refs, u32 n);
static int call_error(Th *th, Ins *pc, Value *a, Value err) { // the variables passed with ref go back first, see LAND
    if (pc->op != O_CALLR && pc->op != O_CALLR_K) return ph_throw(th, pc, err);
    th->raised = true;
    return set(th, a, err);
}
static Value native_dry(Th *th, const Fn *f, int n, Value *v);
static int co_leave(Th *th, Ins *pc, Value *a, u32 nargs);
#define GAP ((Value){.t = T_UNDEF, .i = 1}) // an argument that is not there, before others that are: its default is needed
static Clo *fn_called(Th *th, const char *name);
static bool std_args(Th *th, Fn *f, u32 *n, Value *v);
static void gather(Th *th, Fn *f, Value *v, u32 *n) { // fn f(...$x): what is left goes in an array
    u32 last = f->nparams - 1u;
    if (*n <= last) return; // it is the default, see function()
    Arr *all = arr_make(th, *n - last);
    for (u32 i = last; i < *n; i++) { arr_push(th, all, v[i]); v[i].t = T_NULL; }
    v[last] = ARR(all);
    *n = f->nparams;
}
static Value spread(Th *th, Fn *f, Value *v, Arr *args, u32 *n) { // f(...$args): the values where a call wants them, those with a name at their place. An error, or null
    u32 used = 0, most = f->params ? f->nparams - f->more : 0;
    Arr *rest = NULL;
    Value err = NIL;
    for (u32 i = 0; i < most; i++) v[i] = (Value){.t = T_UNDEF};
    EACH(args, i, x) {
        Value k = key_at(args, i);
        u32 at = used;
        if (k.t == T_STR) for (at = 0; at < most && strcmp(f->params[at].name, k.s->s);) at++;
        if (k.t == T_INT) v[used++] = copy(*x);
        else if (at < most && v[at].t == T_UNDEF) { v[at] = copy(*x); }
        else if (at == most && f->more) { if (!rest) rest = arr_new(th); arr_put(th, rest, k.s->s, copy(*x)); }
        else if (!err.t) err = at < most ? error_new(th, "Error", "Named parameter $%s overwrites previous argument", k.s->s) : error_new(th, "Error", "Unknown named parameter $%s", k.s->s);
    }
    for (u32 i = most; i > used && used <= most; i--) if (v[i - 1].t != T_UNDEF) used = i; // up to the last one that is there
    for (u32 i = 0; i < most; i++) if (v[i].t == T_UNDEF) {
        bool has = i < used && f->params[i].has;
        if (i < used && !has && !err.t) err = error_new(th, "ArgumentCountError", "%s(): Argument #%u ($%s) not passed", f->name, i + 1, f->params[i].name);
        v[i] = has ? copy(f->params[i].def) : NIL;
    }
    if (rest) { // after those without a name
        for (u32 i = used; i < most; i++) { if (!f->params[i].has && !err.t) err = error_new(th, "ArgumentCountError", "%s(): Argument #%u ($%s) not passed", f->name, i + 1, f->params[i].name); v[i] = copy(f->params[i].def); }
        Arr *all = arr_new(th);
        for (u32 i = most; i < used; i++) arr_push(th, all, v[i]);
        EACH(rest, i, x) arr_put(th, all, key_at(rest, i).s->s, copy(*x));
        drop(th, ARR(rest));
        v[most] = ARR(all);
        used = most + 1;
    }
    *n = used;
    return err;
}
API int ph_call(Th *th, Ins *pc, Value *a, Value *c) {
    u32 n = pc->b;
    Value called = *c, args = NIL;
    if (called.t == T_FN && called.f->fn == th->vm->apply) {
        if (dry.on) { ph_clear(th, a + 2, n); return set(th, a, (Value){.t = T_UNDEF}); }
        called = a[2]; args = a[3];
        if (args.t != T_ARR) return call_error(th, pc, a, error_new(th, "Error", "Only arrays can be unpacked, %s given", type_names[args.t]));
    }
    if (called.t == T_STR) { // 'strtoupper'
        Clo *f = fn_called(th, called.s->s);
        if (!f) return call_error(th, pc, a, error_new(th, "Error", "Call to undefined function %s()", called.s->s));
        called = copy(FN(f));
        if (args.t) set(th, a + 2, called); else drop(th, called);
    }
    if (called.t != T_FN) return call_error(th, pc, a, error_new(th, "Error", "%s is not callable", type_names[called.t]));
    Clo *clo = called.f;
    Fn *f = clo->fn;
    u64 refs = pc->op == O_CALLR || pc->op == O_CALLR_K ? (u64)a[1].i : 0;
    bool loose = args.t == T_ARR; // the arguments are in registers that nobody else knows about: they are released here
    if (loose) {
        u32 need = args.a->count + f->nparams + 1;
        if (a + 2 + need > th->top) return ph_grow(th, pc, need); // the call runs again
        a[2].t = a[3].t = T_NULL;
        Value err = spread(th, f, a + 2, args.a, &n);
        drop(th, args);
        if (err.t) { ph_clear(th, a + 2, n > f->nparams ? n : f->nparams); drop(th, called); return ph_throw(th, pc, err); }
    }
    #define LOSE(...) do { Value err = error_new(th, __VA_ARGS__); if (loose) { ph_clear(th, a + 2, n); drop(th, called); } return call_error(th, pc, a, err); } while (0)
    if (f->c) { int e = c_call(th, pc, f, a, refs, n); if (loose) drop(th, called); return e; }
    u64 want = n < 64 ? f->refs & ((1ull << n) - 1) : f->refs;
    if (f->params && f->native) for (u32 i = 0; i < n && i < 64; i++) if (a[2 + i].t == T_UNDEF && a[2 + i].i == 1) want &= ~(1ull << i);
    if (refs != want) {
        int i = __builtin_ctzll(refs ^ want);
        LOSE("ArgumentError", refs >> i & 1 ? "%s(): argument %d is not ref" : "%s(): argument %d must be passed with ref", f->name, i + 1);
    }
    if (!f->params || !f->native) {
        if (n < f->nmin || (f->native && n > f->nparams)) LOSE("ArgumentCountError", "%s(): %u arguments, expected %u", f->name, n, n < f->nmin ? f->nmin : f->nparams);
    }
    if (!f->native) {
        if (a + 2 + f->nregs > th->top && !loose) return ph_grow(th, pc, f->nregs);
        if (f->more) gather(th, f, a + 2, &n);
        if (n > f->nparams) { ph_clear(th, a + 2 + f->nparams, n - f->nparams); n = f->nparams; }
        if (a + 2 + f->nregs > th->top) { // the instruction cannot run again
            u32 at = (u32)(a - th->r);
            ph_grow(th, pc, f->nregs);
            a = th->r + at;
        }
        if (!loose) copy(called); // the variable it was in may go
        int e = base_op[pc->op] == O_TCALL ? replace(th, th->r, pc, a, f, n) : enter(th, th->r, pc, a, f, n);
        for (u32 i = 0; i < f->ncap; i++) set(th, th->r + f->cap[i].to, copy(clo->cap[i]));
        drop(th, called);
        return e;
    }
    if (f->native != n_type) for (u32 i = 0; i < n; i++) if (a[2 + i].t == T_MEM && !a[2 + i].m->type->end) set(th, a + 2 + i, ARR(mem_arr(th, a[2 + i].m)));
    if (f->params && !std_args(th, f, &n, a + 2)) {
        for (u32 i = 0; i < n; i++) if (!(refs >> i & 1)) ph_clear(th, a + 2 + i, 1);
        if (loose) drop(th, called);
        Value err = th->err;
        th->err = NIL;
        return call_error(th, pc, a, err);
    }
    if (clo->n) a[2 + n] = clo->cap[0]; // a number
    Value v = dry.on ? native_dry(th, f, (int)n, a + 2) : f->native(th, (int)n, a + 2);
    if (loose) drop(th, called);
    if (UNLIKELY(th->failed)) {
        bool waits = th->failed != true;
        th->failed = 0;
        if (waits) return co_leave(th, pc, a, n);
        Value *m = f->params && v.t == T_ARR ? arr_get(v.a, "message") : NULL;
        if (m && m->t == T_STR && !strncmp(m->s->s, "()", 2)) { Str *s = str_lit(th, f->name).s; set(th, m, STR(str_add(th, s, m->s->s, m->s->len))); } // see stdlib.c
        for (u32 i = 0; i < n; i++) if (!(refs >> i & 1)) ph_clear(th, a + 2 + i, 1);
        return call_error(th, pc, a, v);
    }
    if (LIKELY(!refs)) ph_clear(th, a + 2, n);
    else for (u32 i = 0; i < n; i++) if (!(refs >> i & 1)) ph_clear(th, a + 2 + i, 1);
    return set(th, a, v);
    #undef LOSE
}

// A native function fails with RAISE: the value it returns is the error to throw.
#define RAISE(type, ...) return th->failed = true, error_new(th, type, __VA_ARGS__)
#define NEED(i, T) if (v[i].t != T) RAISE("TypeError", "%s(): argument %d: expected %s, got %s", \
    __func__ + 2, i + 1, type_names[T], type_names[v[i].t])
#define NATIVE(name) static Value n_##name(Th *th, int n, Value *v)

NATIVE(type) { return str_lit(th, type_of(v) ? type_of(v)->name : type_names[v[0].t]); }
#if defined PH_IRDEBUG && defined _WIN32
static void ir_mark(void);
#else
#define ir_mark()
#endif
NATIVE(clock) { ir_mark(); struct timespec t; timespec_get(&t, TIME_UTC); return FLT((double)t.tv_sec + t.tv_nsec / 1e9); }
NATIVE(apply) { return NIL; } // see ph_call
NATIVE(array) { // (array)$x
    if (v->t == T_ARR) return copy(*v);
    Arr *a = arr_new(th);
    if (v->t != T_NULL) arr_push(th, a, copy(*v));
    return ARR(a);
}
NATIVE(throw) { th->failed = true; return copy(v[0]); } // throw in an expression
NATIVE(unmatched) { char b[40]; u32 len; const char *s = v->t == T_STR ? "" : text(v, b, &len); if (v->t == T_STR) s = v->s->s, len = v->s->len; RAISE("UnhandledMatchError", v->t == T_STR ? "Unhandled match case '%.*s'" : v->t >= T_ARR ? "Unhandled match case of type %.*s" : "Unhandled match case %.*s", (int)len, s); }
NATIVE(error) {
    Value t = STR(to_str(th, v)), m = STR(to_str(th, v + 1));
    Value e = error_new(th, t.s->s, "%s", m.s->s);
    drop(th, t); drop(th, m);
    return e;
}
// ------------------------------------------------------------------------------ calls to C

// No generated code: one call with room for every argument fits all signatures, because the caller cleans up and a
// function reads only the arguments it knows.
typedef struct { u64 a, b; } Rii; typedef struct { double a, b; } Rff; typedef struct { u64 a; double b; } Rif; typedef struct { double a; u64 b; } Rfi;
static void c_jump(void *at, Regs *q, int kind, u8 *out) { // kind: two bits, set where a double comes back
    u32 stack = (1u << q->n[2]) - 1;
#ifdef _WIN32
    if (kind & 1) { double x = C_CALL(double, stack, C_REGS); memcpy(out, &x, 8); } else { u64 x = C_CALL(u64, stack, C_REGS); memcpy(out, &x, 8); }
#else
    if (kind == 0) { Rii x = C_CALL(Rii, stack, C_REGS); memcpy(out, &x, 16); }
    if (kind == 1) { Rfi x = C_CALL(Rfi, stack, C_REGS); memcpy(out, &x, 16); }
    if (kind == 2) { Rif x = C_CALL(Rif, stack, C_REGS); memcpy(out, &x, 16); }
    if (kind == 3) { Rff x = C_CALL(Rff, stack, C_REGS); memcpy(out, &x, 16); }
#endif
}
API u64 ph_jump(void *at, Regs *q, u32 ret, u32 used) { // ret: the kind of the result. A float comes back as a double. used: where there is an argument, a bit each
    if (ret != C_F32 && ret != C_F64) return C_CALL(u64, used >> C_STACK, C_REGS);
    double x = ret == C_F64 ? C_CALL(double, used >> C_STACK, C_REGS) : (double)(C_CALL(float, used >> C_STACK, C_REGS));
    u64 bits;
    memcpy(&bits, &x, 8);
    return bits;
}
static void c_set(Regs *q, u32 to, u64 w) { if (to < C_STACK + C_SLOTS) q->at[to] = w; } // too many: see c_call
static void c_push(Regs *q, u64 bits, bool f) {
    u32 to = c_next(q->n, f);
    c_set(q, to, bits);
#ifdef _WIN32
    if (to >= C_FLT && to < C_STACK) q->at[to < C_FLT + 2 ? C_FLT + 3 - to : to - C_FLT + 2] = bits; // a function with ... looks for it among the integers
#endif
}
#ifdef _WIN32
static bool c_whole(Ctype *t) { return t->size <= 8 && !(t->size & (t->size - 1)); } // does it come and go in registers?
#define C_KIND(t) 0
#else
static int c_floats(Ctype *t, u32 off) { // the halves of a struct of 16 bytes that hold only floats, as bits
    if (t->kind == C_F32 || t->kind == C_F64) return 3;
    if (t->kind < C_ANY) return off < 8 ? 2 : 1;
    int r = 3;
    for (u32 i = 0; i < t->n; i++) r &= c_floats(part(t, i).t, off + part(t, i).off);
    return r;
}
static bool c_aligned(Ctype *t, u32 off) {
    if (t->kind < C_ANY) return !(off & (t->size - 1));
    for (u32 i = 0; i < t->n; i++) if (!c_aligned(part(t, i).t, off + part(t, i).off)) return false;
    return true;
}
static bool c_whole(Ctype *t) { return t->size <= 16 && c_aligned(t, 0); }
#define C_KIND(t) c_floats(t, 0)
#endif
static u32 c_places(Ctype *t, u32 *n, u32 *to) { // where the words of a struct go, and how many they are: after the first two, one after the other. 0: only its address, in to[0]
#ifdef _WIN32
    to[0] = c_next(n, false);
    return c_whole(t);
#else
    int flt = c_floats(t, 0);
    u32 words = (t->size + 7) / 8, reals = (flt & 1) + (words > 1 && flt & 2);
    bool fits = c_whole(t) && n[1] + reals <= 8 && n[0] + words - reals <= C_INTS;
    if (!fits) { to[0] = C_STACK + n[2]; to[1] = to[0] + 1; n[2] += words; }
    for (u32 j = 0; fits && j < words; j++) to[j] = c_next(n, flt >> j & 1);
    return words;
#endif
}
static u64 c_word(u8 *p, Ctype *t) { // a number as it goes in a register: small integers are extended
    u64 w = 0;
    if (t->kind >= C_F32 || t->kind == C_U64) memcpy(&w, p, t->size); else w = (u64)c_get(p, t->kind).i;
    return w;
}

typedef struct { u8 *p; Ctype *t; u32 n; bool list, text; _Alignas(16) u8 small[16]; } Loan; // what a pointer argument points to, during the call
static u8 *c_loan(Th *th, Loan *l, Ctype *t, Value *v, bool many) { // many: a list may be several t. NULL: error in th->err
    Arr *a = many && v->t == T_ARR && v->a->n && !v->a->keyed ? v->a : NULL;
    l->list = a && (t->kind < C_ANY || a->v[0].t == T_ARR || a->v[0].t == T_MEM);
    l->n = l->list ? a->n : 1; l->t = t;
    size_t size = (size_t)l->n * t->size;
    l->p = memset(size > sizeof l->small ? mem(th, NULL, size) : l->small, 0, size);
    for (u32 i = 0; i < l->n; i++) if (mem_store(th, NULL, l->p + i * t->size, t, l->list ? a->v + i : v, NULL)) return NULL;
    return l->p;
}
#define C_FAIL(type, ...) do { set(th, &th->err, error_new(th, type, __VA_ARGS__)); return false; } while (0)
static bool c_pass(Th *th, Fn *f, Regs *q, Loan *l, Ctype *t, Value *v, u32 i, bool ref) { // false: error in th->err
    if (!t) { // after ...
        if (ref || v->t > T_STR) C_FAIL("TypeError", "%s(): argument %u cannot be %s here", f->name, i, ref ? "ref" : type_names[v->t]);
        c_push(q, v->t == T_STR ? (u64)(uintptr_t)v->s->s : v->t == T_NULL ? 0 : (u64)v->i, v->t == T_FLT);
        return true;
    }
    if (t->any) C_FAIL("TypeError", "%s(): argument %u: C cannot read ph values", f->name, i);
    if (!t->of || t->kind >= C_ANY) {
        if (ref) C_FAIL("ArgumentError", "%s(): argument %u is not ref", f->name, i);
        u64 word = 0;
        bool easy = t->kind < C_ANY && v->t >= T_BOOL && v->t <= T_FLT && c_put((u8 *)&word, t->kind, v);
        u8 *p = easy ? (u8 *)&word : c_loan(th, l, t, v, false);
        if (!p) return false;
        if (t->kind < C_ANY) { c_push(q, c_word(p, t), t->kind >= C_F32); return true; }
        u32 to[2], words = c_places(t, q->n, to);
        if (!words) c_set(q, to[0], (u64)(uintptr_t)p);
        for (u32 j = 0; j < words; j++) { u64 w = 0; memcpy(&w, p + 8 * j, j + 1 < words ? 8 : t->size - 8 * j); c_set(q, j < 2 ? to[j] : to[0] + j, w); }
        return true;
    }
    Ctype *to = t->of, *m = v->t == T_MEM ? v->m->type->ct : NULL;
    bool raw = (to->kind == C_VOID && !to->sig) || to->size == 1, address = !ref && (v->t == T_NULL || v->t == T_INT);
    u64 bits = 0;
    if (address) bits = v->t == T_INT ? (u64)v->i : 0;
    else if (v->t == T_FN) {
        void *at;
        const char *no = c_address(th, to->sig, v->f, &at);
        if (no) C_FAIL("TypeError", "%s(): argument %u: %s", f->name, i, no);
        bits = (u64)(uintptr_t)at;
    }
    else if (!ref && !t->fixed) C_FAIL("ArgumentError", "%s(): argument %u must be passed with ref: C may write there", f->name, i);
    else if (m && m->any) C_FAIL("TypeError", "%s(): argument %u: C cannot read ph values", f->name, i);
    else if (m && (raw || same_layout(m, to) || (m->kind == C_ARRAY && same_layout(m->of, to)))) { // in place
        if (ref && COUNT(v->m->rc) > 1) set(th, v, MEM(mem_copy(th, v->m->data, v->m->type, v->m->extra)));
        bits = (u64)(uintptr_t)v->m->data;
    } else if (v->t == T_STR && raw) {
        if (ref && COUNT(v->s->rc) > 1) set(th, v, STR(str_new(th, v->s->s, v->s->len)));
        if (ref) { v->s->hash = 0; l->text = to->text; }
        bits = (u64)(uintptr_t)v->s->s;
    } else if ((to->kind == C_VOID && !(ref && v->t <= T_FLT)) || (to->text && v->t <= T_FLT)) C_FAIL("TypeError", "%s(): argument %u: a pointer cannot be made from %s", f->name, i, type_names[v->t]);
    else {
        static Ctype word = {"pointer", C_U64, 8, 8};
        u8 *p = c_loan(th, l, to->kind == C_VOID ? &word : to, v, true);
        if (!p) return false;
        bits = (u64)(uintptr_t)p;
    }
    c_push(q, bits, false);
    return true;
}
API Str *ph_text(Th *th, u64 at) { return str_lit(th, (char *)(uintptr_t)at).s; }
static Value c_result(Th *th, Csig *c, u8 *p) {
    Ctype *t = c->ret;
    if (t->kind == C_VOID) return NIL;
    if (!t->of || t->kind != C_U64) return mem_load(th, p, t);
    char *s;
    memcpy(&s, p, sizeof s);
    return !s ? NIL : c->text ? str_lit(th, s) : INT((i64)(intptr_t)s); // text is copied, any other pointer is an address
}
typedef struct { // a call, while it lasts
    Th *th; Fn *f; Ins *pc; Value *a, *v;
    u64 refs, out[2]; u32 n, done; int kind; bool away; // done: how many arguments are ready
    Mem *back; PhTicket who, by; // of what it waits for, and its own
    Regs q; Loan loan[32];
    char *text; // what C gave on another thread, where it may be gone as soon as that one does something else
} Ccall;
static int c_away(Th *th, Ccall *k);
static bool co_late(Th *th);
static Box *co_globals(Th *th);
static API u64 c_nothing(void);
static int c_over(Th *th, Ccall *k, bool ok) { // the second half: C has returned
    Csig *c = k->f->c->sig;
    Value *v = k->v, *a = k->a, r = NIL;
    Ins *pc = k->pc;
    for (u32 i = 0; i < k->done; i++) {
        Loan *l = k->loan + i;
        if (l->text) v[i].s->len = (u32)strnlen(v[i].s->s, v[i].s->cap); // char * is text up to its zero, void * is all bytes
        if (!l->p) continue;
        if (ok && k->refs >> i & 1) {
            Value x = NIL;
            if (l->list) { x = ARR(arr_new(th)); for (u32 j = 0; j < l->n; j++) arr_push(th, x.a, mem_load(th, l->p + j * l->t->size, l->t)); }
            else x = mem_load(th, l->p, l->t);
            set(th, v + i, x);
        }
        if (l->p != l->small) unmem(th, l->p);
    }
    if (!ok) { if (k->back) drop(th, MEM(k->back)); }
    else if (k->back) { if (c_whole(c->ret)) memcpy(k->back->data, k->out, c->ret->size); r = MEM(k->back); }
    else r = c_result(th, c, (u8 *)k->out);
    for (u32 i = 0; i < k->n; i++) if (!(k->refs >> i & 1)) ph_clear(th, v + i, 1);
    free(k->text);
    if (k->away) unmem(th, k);
    if (ok && co_late(th)) { drop(th, r); ok = false; } // a function of ph that C called failed, or somebody cancelled us meanwhile
    if (ok) return set(th, a, r);
    r = th->err; th->err = NIL;
    return call_error(th, pc, a, r);
}
static int c_call(Th *th, Ins *pc, Fn *f, Value *a, u64 refs, u32 n) {
    Value *v = a + 2;
    if (c_easy(th, a, f->c, n, refs)) return 0;
    Csig *c = f->c->sig;
    if (n && v->t == T_UNDEF) { v++; n--; refs >>= 1; a->t = T_NULL; } // called as a field: see METHOD
    bool ok = true, away = f->c->apart && !dry.on;
    Ccall now, *k = away ? mem(th, NULL, sizeof *k) : &now; // the registers that no argument uses may hold anything
    k->th = th; k->f = f; k->pc = pc; k->a = a; k->v = v; k->refs = refs; k->n = n; k->done = 0; k->away = away; k->back = NULL; k->text = NULL;
    memset(k->q.n, 0, sizeof k->q.n);
    memset(k->out, 0, sizeof k->out);
    #define FAILS(...) (set(th, &th->err, error_new(th, __VA_ARGS__)), ok = false)
    if (!f->c->at) FAILS("Error", "%s() is only described: lib(\"name\", File).%s() calls it", f->name, f->name);
    else if (n < c->n || (n > c->n && !c->more) || n > 32) FAILS("ArgumentCountError", "%s(): %u arguments, expected %u", f->name, n, c->n);
    if (ok && c->ret->kind > C_ANY && c->ret->kind != C_VOID) {
        k->back = mem_new(th, c->ret->type);
        if (!c_whole(c->ret)) c_push(&k->q, (u64)(uintptr_t)k->back->data, false);
    }
    for (u32 i = 0; ok && i < n; i++) { Loan *l = k->loan + k->done++; l->p = NULL; l->text = false; ok = c_pass(th, f, &k->q, l, i < c->n ? c->arg[i] : NULL, v + i, i + 1, refs >> i & 1); }
    if (ok && k->q.n[2] > C_SLOTS) FAILS("Error", "%s(): too many arguments for a C call", f->name);
#if !defined(__x86_64__)
    for (u32 i = 0; ok && i <= c->n; i++) if ((i < c->n ? c->arg[i] : c->ret)->kind == C_STRUCT) FAILS("Error", "%s(): structs by value are not supported here yet", f->name);
#endif
    #undef FAILS
    k->kind = k->back ? C_KIND(c->ret) : c->ret->kind == C_F32 || c->ret->kind == C_F64 ? 1 : 0;
    if (ok && away) return c_away(th, k);
    if (ok) c_jump(f->c->at, &k->q, k->kind, (u8 *)k->out);
    return c_over(th, k, ok);
}
// C calls ph. It wants an address, and a function of ph has none: so there are many ready, all the same code. Each knows only its number, and says to
// ph_back who was called and with which registers. No code is made while running: iOS does not allow it.
enum { BACKS = 1024 };
extern u8 ph_backs[] __asm__("ph_backs");
[[gnu::used]] static void ph_back(u64 *at) __asm__("ph_back"); // the registers, as in Regs, that at the end hold the result; the number; where it returns; then the stack of who called
#ifdef __x86_64__
#ifdef _WIN32
#define C_ABOVE 6
#define C_ONLY "%rcx"
#else
#define C_ABOVE 2
#define C_ONLY "%rdi"
#endif
__asm__(".text\n.balign 16\nph_backs:\n.set back_n, 0\n.rept 1024\nmovl $back_n, %eax\njmp 1f\n.balign 16\n.set back_n, back_n + 1\n.endr\n"
    "1: subq $168, %rsp\n"
    "movq %rdi, 32(%rsp)\nmovq %rsi, 40(%rsp)\nmovq %rdx, 48(%rsp)\nmovq %rcx, 56(%rsp)\nmovq %r8, 64(%rsp)\nmovq %r9, 72(%rsp)\n"
    "movsd %xmm0, 96(%rsp)\nmovsd %xmm1, 104(%rsp)\nmovsd %xmm2, 112(%rsp)\nmovsd %xmm3, 120(%rsp)\n"
    "movsd %xmm4, 128(%rsp)\nmovsd %xmm5, 136(%rsp)\nmovsd %xmm6, 144(%rsp)\nmovsd %xmm7, 152(%rsp)\nmovq %rax, 160(%rsp)\n"
    "leaq 32(%rsp), " C_ONLY "\ncall ph_back\n"
    "movq 32(%rsp), %rax\nmovq 40(%rsp), %rdx\nmovsd 96(%rsp), %xmm0\nmovsd 104(%rsp), %xmm1\naddq $168, %rsp\nret\n");
#else // ARM64
#define C_ABOVE 2
__asm__(".text\n.balign 16\nph_backs:\n.set back_n, 0\n.rept 1024\nmov w16, #back_n\nb 1f\n.balign 16\n.set back_n, back_n + 1\n.endr\n"
    "1: sub sp, sp, #144\n"
    "stp x0, x1, [sp]\nstp x2, x3, [sp, #16]\nstp x4, x5, [sp, #32]\nstp x6, x7, [sp, #48]\n"
    "stp d0, d1, [sp, #64]\nstp d2, d3, [sp, #80]\nstp d4, d5, [sp, #96]\nstp d6, d7, [sp, #112]\nstp x16, x30, [sp, #128]\n"
    "mov x0, sp\nbl ph_back\n"
    "ldp x0, x1, [sp]\nldp d0, d1, [sp, #64]\nldr x30, [sp, #136]\nadd sp, sp, #144\nret\n");
#endif
static u64 *c_got(u64 *at, u32 to) { return at + (to < C_STACK ? to : to + C_ABOVE); } // where C put it
typedef struct { Th *_Atomic th; Clo *f; Csig *sig; Box *globals; } Back; // th: null if it is free. globals: of who gave it to C
static pthread_mutex_t back_lock = PTHREAD_MUTEX_INITIALIZER; static pthread_cond_t back_end = PTHREAD_COND_INITIALIZER; // for a thread that waits for what it asked
static Back backs[BACKS]; // of all the VMs
static _Atomic u32 nbacks;
static void box_drop(Th *th, Box *b);
static bool spent(Th *th, Clo *c) { // it is, or it has, the $done of a suspend, that has been called
    if (c->fn == th->vm->done) return !c->cap[1].t;
    for (u32 i = 0; i < c->n; i++) if (c->cap[i].t == T_FN && c->cap[i].f->fn == th->vm->done && spent(th, c->cap[i].f)) return true;
    return false;
}
static bool twins(Clo *a, Clo *b) { // the same function with the same values, that never change
    bool same = a->fn == b->fn && a->n == b->n;
    for (u32 i = 0; same && i < a->n; i++) same = a->cap[i].t == b->cap[i].t && a->cap[i].i == b->cap[i].i;
    return same;
}
static bool backs_left(Th *th, bool all) { // lets go of those that C has no more use for. Can it still call others?
    bool left = false;
    for (u32 i = 0; i < nbacks && i < BACKS; i++) {
        Back *b = backs + i;
        if (b->th != th) continue;
        if (!all && !spent(th, b->f)) { left = true; continue; }
        Clo *f = b->f; Box *globals = b->globals;
        b->th = NULL;
        drop(th, FN(f)); box_drop(th, globals);
    }
    return left;
}
static bool left_alone(Th *th, Box *globals) { // does nobody have them but the functions given to C?
    u32 n = 0;
    for (u32 i = 0; i < nbacks && i < BACKS; i++) n += backs[i].th == th && backs[i].globals == globals;
    return n == globals->rc;
}
// The address of a function of ph, for C. It is good until the end of the program, because nobody knows when C stops using it; one that has the $done of
// a suspend, until that is called. The same function has the same address; if it is given with other $globals too, those of a coroutine that is over leave their place. Gives what is wrong, or NULL.
static const char *c_address(Th *th, Csig *s, Clo *f, void **at) {
    if (f->fn->c) { *at = f->fn->c->at; return *at ? NULL : "it is only described, not loaded"; }
    if (!s || s->more) return "C does not say how it would call this function";
    if (f->fn->native && f->fn != th->vm->done) return "only functions of ph and of C can be given to C";
    if (s->n > 32) return "it has more than 32 arguments";
    if (f->fn->nmin > s->n) return "C gives this function fewer arguments than it wants";
#if !defined(__x86_64__)
    for (u32 i = 0; i <= s->n; i++) if ((i < s->n ? s->arg[i] : s->ret)->kind == C_STRUCT) return "structs by value are not supported here yet";
#endif
    if (dry.on) { *at = (void *)c_nothing; return NULL; }
    Box *globals = co_globals(th);
    u32 to = BACKS;
    backs_left(th, false);
    for (u32 i = 0; i < nbacks && i < BACKS; i++) {
        Back *b = backs + i;
        if (b->th == th && b->sig == s && twins(b->f, f) && (b->globals == globals || left_alone(th, b->globals))) {
            Box *old = b->globals;
            globals->rc++; b->globals = globals;
            box_drop(th, old);
            *at = ph_backs + i * 16;
            return NULL;
        }
        if (!b->th && to == BACKS) to = i;
    }
    Th *none = NULL;
    if (to == BACKS || !atomic_compare_exchange_strong(&backs[to].th, &none, th)) to = atomic_fetch_add(&nbacks, 1);
    if (to >= BACKS) return "too many functions given to C: give it the same one again, not a new one each time";
    copy(FN(f)); globals->rc++;
    backs[to].f = f; backs[to].sig = s; backs[to].globals = globals; backs[to].th = th;
    *at = ph_backs + to * 16;
    return NULL;
}
API Value *ph_named(Value *b, Value *c) { return named(b, c); }
static void *lib_open(const char *name) { // null: the program itself
#ifdef _WIN32
    if (!strcmp(name, "m") || !strcmp(name, "c")) name = "ucrtbase";
    return *name ? (void *)LoadLibraryA(name) : (void *)GetModuleHandleA(NULL);
#else
    char file[1024];
    if (!*name) return dlopen(NULL, RTLD_NOW);
    void *h = dlopen(name, RTLD_NOW);
    const char *lib = strchr(name, '/') ? "" : "lib"; // a path is taken as it is, but for the extension
#ifdef __APPLE__
    if (!h) { snprintf(file, sizeof file, "%s%s.dylib", lib, name); h = dlopen(file, RTLD_NOW); }
#else
    if (!h) { snprintf(file, sizeof file, "%s%s.so", lib, name); h = dlopen(file, RTLD_NOW); }
    for (int i = 9; i >= 0 && !h; i--) { snprintf(file, sizeof file, "%s%s.so.%d", lib, name, i); h = dlopen(file, RTLD_NOW); } // without the development package
#endif
    return h;
#endif
}
static void *lib_symbol(void *lib, const char *name) {
#ifdef _WIN32
    return (void *)GetProcAddress(lib, name);
#else
    return dlsym(lib, name);
#endif
}

// ---------------------------------------------------------------------------- tasks and the loop

// A task is something that will end with a value. A coroutine is a task with a stack: all that a call leaves is there, so to go from one to another
// it is enough to change th->r and th->pc, as calls and errors do. A promise has none: it ends when somebody says so, see ph_done.
struct Task {
    Value *stack, *top, *r; Ins *pc;  // while another runs
    u32 slot, id, to, nargs;          // to, nargs: of the call that waits. What it waited for goes in r[to]
    bool co, waits, threw, first;     // threw: what it got is an error. first: until it waits. If it ends before, who waits for it goes on before the others
    bool over, ended, failed, seen, cancelled, outside; // over: its code has ended, not yet its children. outside: only a library can end it
    Value got, value, late;           // what it waited for; how it ended; an error for the next time it waits
    u32 kids, up, up_id;              // children that have not ended; who made it
    Task *on, *waiters, *next;        // what it waits for; who waits for it; the next of the line it is in
    Clo *handle;                      // the value that stands for it in ph. Null: nobody has it
    Box *globals; Echo *out;
    Ccall *call;                      // of C, on another thread. Until it returns nothing can be thrown here
    struct Asked *asked;              // who called this function from another thread, and waits for its value
    void (*tell)(Th *, Task *); void *x; // C that has to know: that this coroutine has ended; or, if only C can end it, that who waits is cancelled, which will happen when it does
    struct Line *line;                // where it waits for a channel
    double until, timer;              // until when it waits, negative: no limit. When its timer rings, 0: it has none
};
struct Timer { double at; u32 slot, id; }; // a task has one, that is not taken back when it stops waiting: if it rings too early it is set again
enum { STACK = 65536 };               // of the first one, in values. The others begin small
enum { FAILED = 1, WAITS };           // th->failed: how a native function ended
#define TASK_SIZE ((sizeof(Task) + 15) & ~(size_t)15)

static double ph_now(void);
static void os_ring(Sys *s);
static PhTicket ticket(Th *th, Task *t) { return (PhTicket){t->slot, th->tasks[t->slot].turn}; }
static Task *task_at(Th *th, PhTicket k) { Task *t = k.slot < th->ntasks && th->tasks[k.slot].turn == k.turn ? th->tasks[k.slot].t : NULL; return t && !t->ended ? t : NULL; }
static Task *parent(Th *th, Task *t) { Task *up = t->up < th->ntasks ? th->tasks[t->up].t : NULL; return up && up->id == t->up_id ? up : NULL; }
static Task *task_new(Th *th) {
    Task *t = memset(take(th, TASK_SIZE), 0, TASK_SIZE);
    if (!th->hole) { GROW(th, th->tasks, th->ntasks); th->tasks[th->ntasks] = (Slot){0}; th->hole = ++th->ntasks; }
    t->slot = th->hole - 1; t->id = ++th->made; t->up = UINT32_MAX;
    th->hole = th->tasks[t->slot].next;
    th->tasks[t->slot].t = t;
    return t;
}
static Value task_value(Th *th, Task *t) {
    if (t->handle) return copy(FN(t->handle));
    Clo *c = t->handle = mem(th, NULL, sizeof(Clo) + sizeof(Value));
    *c = (Clo){.rc = 1, .n = 1, .fn = th->vm->task};
    c->cap[0] = INT((i64)(intptr_t)t);
    return FN(c);
}
static void box_drop(Th *th, Box *b) {
    if (--b->rc) return;
    if (th->globals == b) { b->v = th->state[0]; th->state[0] = NIL; th->globals = NULL; }
    drop(th, b->v);
    give(th, b, sizeof *b);
}
static void box_use(Th *th, Box *b) { // $globals is the first of the state variables, and becomes that of who runs
    if (th->globals == b) return;
    if (th->globals) th->globals->v = th->state[0];
    th->state[0] = b->v;
    b->v = NIL;
    th->globals = b;
}

static void go_next(Th *th, Task *t) { // it is the next one that runs
    if (!th->ready) th->last = &t->next;
    t->next = th->ready;
    th->ready = t;
}
static void wake(Th *th, Task *t, Value v, bool threw) { // it waited, and can go on
    if (t->late.t && !t->call) { drop(th, v); v = t->late; t->late = NIL; threw = true; } // it was cancelled, and what it waited for had to end first
    bool next = t->on && t->on->first;
    th->tasks[t->slot].turn++;
    t->waits = false; t->on = NULL; t->got = v; t->threw = threw; t->next = NULL;
    if (next) { go_next(th, t); return; }
    *th->last = t;
    th->last = &t->next;
}
static void line_left(Th *th, struct Line *l);
static void task_free(Th *th, Task *t) {
    if (t->line) line_left(th, t->line);
    Slot *s = th->tasks + t->slot;
    *s = (Slot){NULL, s->turn + 1, th->hole};
    th->hole = t->slot + 1;
    if (t->outside && !t->ended) th->outside--;
    drop(th, t->value);
    give(th, t, TASK_SIZE);
}
static void hurt(Th *th, Task *t, Value err);
static void report(Th *th, Value *e) { // an error that has nobody to go to
    Value null = NIL, *v[4] = {&null, &null, &null, &null};
    static const char *const name[] = {"file", "line", "type", "message"};
    if (e->t == T_ARR) { for (int i = 0; i < 4; i++) if (arr_get(e->a, name[i])) v[i] = arr_get(e->a, name[i]); } else v[3] = e;
    finish(th);
    for (int i = 0; i < 4; i++) { char b[40]; u32 n; const char *s = text(v[i], b, &n); fprintf(stderr, "%.*s%s", (int)n, s, i == 3 ? "\n" : i ? ": " : ":"); }
    th->vm->code = 1;
}
static void task_left(Th *th, Task *t) { // it ended, and nobody has it. An error that nobody saw goes to who made it
    Task *up = parent(th, t);
    if (t->failed && !t->seen) { if (up && !up->ended) hurt(th, up, copy(t->value)); else report(th, &t->value); }
    task_free(th, t);
}
static void task_drop(Th *th, Task *t) { // the last copy of its value is gone
    t->handle = NULL;
    if (t->ended) task_left(th, t); else if (!t->co) task_free(th, t);
}
static void task_cancel(Th *th, Task *t);
static void task_end(Th *th, Task *t, Value v, bool failed) {
    t->ended = true;
    if (t->outside) th->outside--;
    if (failed && t->cancelled && error_is(&v, "Cancelled")) { drop(th, v); v = error_new(th, "Error", "the task was cancelled"); t->seen = true; }
    if (failed && error_is(&v, "Exit")) { t->seen = true; for (u32 i = 0; i < th->ntasks; i++) if (th->tasks[i].t && th->tasks[i].t != t) task_cancel(th, th->tasks[i].t); } // all the others too
    t->value = v; t->failed = failed;
    for (Task *w = t->waiters, *next; w; w = next) { next = w->next; t->seen = true; wake(th, w, copy(v), failed); }
    t->waiters = NULL;
    if (t->co && t->tell) t->tell(th, t);
    if (t->co) th->alive--;
    Task *up = parent(th, t);
    if (!t->handle) task_left(th, t);
    if (up && !--up->kids && up->over) { v = up->value; up->value = NIL; task_end(th, up, v, up->failed); }
}
static void task_cancel(Th *th, Task *t) {
    if (t->ended || t->cancelled) return;
    t->cancelled = true;
    if (!t->co && t->tell) { t->tell(th, t); return; }
    Value e = error_new(th, "Cancelled", "the task was cancelled");
    if (t->co) hurt(th, t, e); else task_end(th, t, e, true);
}
static void kids_cancel(Th *th, Task *up) { for (u32 i = 0; up->kids && i < th->ntasks; i++) { Task *t = th->tasks[i].t; if (t && t->co && parent(th, t) == up) task_cancel(th, t); } }
static bool co_late(Th *th) { // is there an error for who runs? It goes in th->err
    Task *t = th->now;
    if (!t || !t->late.t) return false;
    set(th, &th->err, t->late);
    t->late = NIL;
    return true;
}
static Box *co_globals(Th *th) { return th->now ? th->now->globals : th->home; }
static void hurt(Th *th, Task *t, Value err) { // an error from outside is thrown where it waits, or the next time it does
    if (t->over && !t->failed) { drop(th, t->value); t->value = err; t->failed = true; kids_cancel(th, t); return; }
    if (t->over || t->late.t) { drop(th, err); return; }
    if (!t->waits || t->call) { t->late = err; return; }
    if (t->on && !t->on->co && t->on->tell) { t->late = err; t->on->tell(th, t->on); return; } // that ends first, as a child does
    if (t->on) {
        Task *on = t->on, **w = &on->waiters;
        while (*w != t) w = &(*w)->next;
        *w = t->next;
        t->on = NULL;
        if (!on->co && !on->handle && !on->waiters) task_free(th, on);
    }
    wake(th, t, err, true);
}

static void timer_add(Th *th, double at, Task *t) { // a heap: the first one comes first
    GROW(th, th->timers, th->ntimers);
    u32 i = th->ntimers++;
    for (; i && th->timers[(i - 1) / 2].at > at; i = (i - 1) / 2) th->timers[i] = th->timers[(i - 1) / 2];
    th->timers[i] = (Timer){t->timer = at, t->slot, t->id};
}
static void timer_take(Th *th) {
    Timer x = th->timers[--th->ntimers];
    u32 i = 0;
    for (u32 k; (k = 2 * i + 1) < th->ntimers; i = k) {
        k += k + 1 < th->ntimers && th->timers[k + 1].at < th->timers[k].at;
        if (th->timers[k].at >= x.at) break;
        th->timers[i] = th->timers[k];
    }
    th->timers[i] = x;
}
static void timers_ring(Th *th) { // wakes who has waited enough
    for (double now = th->ntimers ? ph_now() : 0; th->ntimers; ) {
        Timer x = *th->timers;
        Task *t = th->tasks[x.slot].t;
        if (t && (t->id != x.id || t->timer != x.at)) t = NULL;
        bool waits = t && t->waits && t->until >= 0;
        if (waits && x.at > now) return;
        timer_take(th);
        if (t) t->timer = 0;
        if (!waits) continue;
        if (t->until > now) timer_add(th, t->until, t);
        else if (t->on) hurt(th, t, error_new(th, "TimeoutError", "it took too long"));
        else wake(th, t, NIL, false);
    }
}
static Value waits(Th *th, Task *on, double seconds) { // for on to end, or for some time; negative: no limit. A native function ends with this
    Task *t = th->now;
    t->waits = true; t->first = false; t->on = on; t->next = NULL;
    if (on) { Task **w = &on->waiters; while (*w) w = &(*w)->next; *w = t; }
    t->until = seconds >= 0 ? ph_now() + seconds : -1;
    if (seconds >= 0 && (!t->timer || t->until < t->timer)) timer_add(th, t->until, t);
    th->failed = WAITS;
    return NIL;
}

static void put_away(Th *th) {
    Task *t = th->now;
    t->stack = th->stack; t->top = th->top; t->r = th->r; t->out = th->out;
    th->now = NULL;
}
static void take_up(Th *th, Task *t) {
    th->stack = t->stack; th->top = t->top; th->r = t->r; th->out = t->out;
    box_use(th, t->globals);
    th->now = t;
}
static int co_next(Th *th) { // the first that can goes on. If there is none, back to who called co_run
    Task *t = th->budget ? th->ready : NULL;
    if (!t) { th->pc = &th->halt; return 2; }
    th->budget--;
    if (!(th->ready = t->next)) th->last = &th->ready;
    take_up(th, t);
    Value v = t->got;
    t->got = NIL;
    if (t->call) { Ccall *k = t->call; t->call = NULL; th->pc = t->pc; int e = c_over(th, k, true); return e ? e : 2; }
    ph_clear(th, th->r + (int)t->to + 2, t->nargs);
    if (t->threw) return ph_throw(th, t->pc - 1, v);
    th->pc = t->pc;
    set(th, th->r + (int)t->to, v);
    return 2;
}
static int co_leave(Th *th, Ins *pc, Value *a, u32 nargs) { // the function that has just been called waits: another goes on
    Task *t = th->now;
    t->pc = pc + 1; t->to = (u32)(a - th->r); t->nargs = nargs;
    put_away(th);
    if (t->waits && t->late.t) { Value e = t->late; t->late = NIL; hurt(th, t, e); }
    return co_next(th);
}
static Task *co_new(Th *th, Clo *c, u32 size, Box *globals, Echo *out) { // it will run c. Arguments go in t->r
    Task *t = task_new(th);
    Fn *f = c->fn;
    if (size < f->nregs + 3u) size = f->nregs + 3;
    if (th->unused && size == 64) { t->stack = th->unused; th->unused = (Value *)(intptr_t)t->stack->i; th->nunused--; } // of one that ended: it is as a call leaves it
    else { th->live++; if (!(t->stack = calloc(size + MARGIN, sizeof(Value)))) { fputs("ph: out of memory\n", stderr); exit(70); } }
    t->top = t->stack + size;
    t->r = t->stack + 3; // the first one takes what a call would give, the others the frame
    t->to = (u32)-3;
    t->pc = f->code;
    *FRAME(t->r) = (Frame){f, &th->halt, f->k, 0, 0};
    for (u32 i = 0; i < f->ncap; i++) t->r[f->cap[i].to] = copy(c->cap[i]);
    t->co = true;
    t->globals = globals; globals->rc++;
    t->out = out; out->rc++;
    th->alive++;
    return t;
}
static void back_over(Th *th, struct Asked *a, Value *v, Value *err);
static void co_over(Th *th) { // the code of the one that runs has ended
    Task *t = th->now;
    bool failed = th->failed;
    Value v = failed ? th->err : th->r[-2];
    if (failed) th->err = NIL;
    th->failed = 0;
    if (t->late.t && !failed) { drop(th, v); v = t->late; failed = true; } else drop(th, t->late);
    t->late = NIL;
    put_away(th);
    if (th->nunused < 1024 && t->top - t->stack == 64) { t->stack->i = (intptr_t)th->unused; th->unused = t->stack; th->nunused++; } else unmem(th, t->stack);
    t->stack = NULL; th->stack = th->top = NULL;
    struct Page *page = failed && error_is(&v, "Exit") ? page_of(t->out) : NULL;
    if (page) { // in a request exit ends only that, also from a coroutine of it
        Task *up = parent(th, t);
        if (up && !up->over && page_of(up->out) == page) hurt(th, up, copy(v));
        drop(th, v);
        v = NIL; failed = false;
        kids_cancel(th, t);
    }
    out_drop(th, t->out);
    box_drop(th, t->globals);
    t->over = true;
    if (t->asked) { back_over(th, t->asked, failed ? NULL : &v, failed ? &v : NULL); failed = failed && v.t; }
    if (!t->kids) { task_end(th, t, v, failed); return; }
    t->value = v; t->failed = failed;
    if (failed) kids_cancel(th, t);
}
static void go(Th *th);
typedef struct { Task *was; u8 th[offsetof(Th, nstate)]; } Inside;
static void inside(Th *th, Inside *x) { // C goes back into ph. It may have been called by a compiled loop, that still needs what it left in th
    memcpy(x->th, th, sizeof x->th);
    x->was = th->now;
    th->cell = th->owner[0] = th->owner[1] = NIL;
    if (x->was) put_away(th);
}
static void outside(Th *th, Inside *x) {
    drop(th, th->cell); drop(th, th->owner[0]); drop(th, th->owner[1]);
    memcpy(th, x->th, sizeof x->th);
    if (x->was) take_up(th, x->was); else th->out = th->screen;
}
static void co_run(Th *th) { // those that can go on do, up to 512 times. Also from a C function called by a coroutine
    Inside x;
    inside(th, &x);
    th->budget = 512;
    for (co_next(th); th->now; co_next(th)) { go(th); if (th->now) co_over(th); }
    outside(th, &x);
}

NATIVE(runco) { // f, detached, globals. The child runs first, until it waits: who made it comes after
    NEED(0, T_FN);
    if (v[0].f->fn->native || v[0].f->fn->nmin) RAISE("ArgumentError", "runco: expected a function without arguments");
    if (n == 3 && v[2].t != T_ARR && v[2].t != T_NULL) RAISE("TypeError", "runco ... with: expected an array, got %s", type_names[v[2].t]);
    Task *up = th->now;
    Box *own = NULL;
    if (n == 3) { own = take(th, sizeof *own); *own = (Box){0, copy(v[2])}; }
    Task *t = co_new(th, v[0].f, 64, own ? own : up->globals, th->out);
    if (!truth(v + 1)) { t->up = up->slot; t->up_id = up->id; up->kids++; }
    up->got = task_value(th, t);
    up->threw = false;
    go_next(th, up);
    go_next(th, t);
    th->failed = WAITS;
    return NIL;
}
static Task *co_call(Th *th, Clo *f, u32 n, Value *v, Box *globals, Echo *out) { // a coroutine that calls f(v...)
    Task *t = co_new(th, f, 64, globals, out);
    u32 most = n < f->fn->nparams ? n : f->fn->nparams;
    for (u32 i = 0; i < most; i++) t->r[i] = copy(v[i]);
    if (f->fn->more && most == f->fn->nparams) { // the last one takes all that is left
        Arr *all = arr_new(th);
        for (u32 i = most - 1; i < n; i++) arr_push(th, all, copy(v[i]));
        set(th, t->r + most - 1, ARR(all));
    }
    FRAME(t->r)->nargs = most;
    return t;
}
static Value callback(Th *th, Clo *f, u32 n, Value *v, Box *globals) { // C calls ph, on the main thread. It runs now: if it waits it goes on later, and C gets null. An error goes to who called C, if any
    u32 budget = th->budget;
    Inside x;
    inside(th, &x);
    Task *was = x.was, *t = co_call(th, f, n, v, globals, was ? was->out : th->screen);
    if (was) { t->up = was->slot; t->up_id = was->id; was->kids++; }
    task_value(th, t);
    take_up(th, t);
    th->pc = t->pc;
    th->budget = 0;
    go(th);
    if (th->now) co_over(th);
    th->budget = budget;
    outside(th, &x);
    if (!was && th->ready) os_ring(th->sys); // the loop of a GUI has to come back to us
    Value r = t->ended && !t->failed ? copy(t->value) : NIL;
    drop(th, FN(t->handle));
    return r;
}
static Value ph_callback(Th *th, Value *f, int n, Value *v) { return f->t == T_FN && !f->f->fn->native && f->f->fn->nmin <= n ? callback(th, f->f, (u32)n, v, co_globals(th)) : NIL; }
static bool seconds(Value *v, double *s) { Value x; if (!to_num(v, &x)) return false; *s = dbl(x); return *s >= 0 || (*s = 0, true); }
NATIVE(sleep) {
    double s;
    if (!seconds(v, &s)) RAISE("TypeError", "sleep(): expected seconds, got %s", type_names[v[0].t]);
    if (s > 0 || th->now->late.t) return waits(th, NULL, s);
    wake(th, th->now, NIL, false); // after the others that can go on: no timer is needed
    th->failed = WAITS;
    return NIL;
}
static Value task_wait(Th *th, Value *v, double limit) {
    Task *t = (Task *)(intptr_t)v->i;
    if (t == th->now) RAISE("Error", "a task cannot wait for itself");
    if (!t->ended) return waits(th, t, limit);
    t->seen = true;
    if (t->failed) th->failed = FAILED;
    return copy(t->value);
}
#define NEED_TASK(what) if (v[0].t != T_FN || v[0].f->fn != th->vm->task) RAISE("TypeError", what "(): this function is not a task")
NATIVE(task_wait) {
    NEED_TASK("wait");
    double limit = -1;
    if (n > 1 && v[1].t != T_NULL && !seconds(v + 1, &limit)) RAISE("TypeError", "wait(): expected seconds, got %s", type_names[v[1].t]);
    return task_wait(th, v[0].f->cap, limit);
}
NATIVE(task_cancel) { NEED_TASK("cancel"); task_cancel(th, (Task *)(intptr_t)v[0].f->cap[0].i); return NIL; }
NATIVE(task) { return task_wait(th, v + n, -1); } // the value of a task, called
static void done(Th *th, Clo *c, Value v) { // the $done of a suspend has been called: its promise ends. Only once
    Task *t = c->cap[1].t ? task_at(th, (PhTicket){(u32)c->cap[1].i, (u32)(c->cap[1].i >> 32)}) : NULL;
    c->cap[1] = NIL;
    if (t) task_end(th, t, v, false); else drop(th, v);
}
NATIVE(done) { done(th, (Clo *)(intptr_t)v[n].i, n ? copy(v[0]) : NIL); return NIL; }
NATIVE(promise) { // the task, and the function that ends it
    Task *t = task_new(th);
    Arr *a = arr_new(th);
    PhTicket k = ticket(th, t);
    Clo *c = mem(th, NULL, sizeof(Clo) + 2 * sizeof(Value));
    *c = (Clo){.rc = 1, .n = 2, .fn = th->vm->done};
    c->cap[0] = INT((i64)(intptr_t)c); // what n_done gets
    c->cap[1] = INT((i64)((u64)k.turn << 32 | k.slot));
    arr_push(th, a, task_value(th, t));
    arr_push(th, a, FN(c));
    return ARR(a);
}

// The loop is one, from the terminal and with a GUI:
//     while (ph_run(th))      goes on with who can
//         wait(x, fd, n);     sleeps until something happens
// Only wait changes. ph_new gives that of the terminal, a GUI takes its place with ph_add.
//                 what wakes us, in fd                wait, terminal            wait, with a GUI
//     Windows     an event, a timer, other handles    WaitForMultipleObjects    MsgWaitForMultipleObjectsEx
//     Linux       one epoll, that holds the rest      epoll_wait                g_main_context_iteration, for GTK
//     macOS, iOS  one kqueue, that holds the rest     kevent                    CFRunLoopRunInMode
#ifdef _WIN32
typedef HANDLE PhFd;
#else
typedef int PhFd;
#endif
typedef struct {                             // something else that has a loop. Each part is optional
    PhFd *fd;                                // to look at while we sleep
    double (*step)(void *x);                 // goes on, without waiting. Gives after how many seconds it wants to be called again; negative: when fd is ready
    void (*wait)(void *x, PhFd *fd, int n);  // of a GUI: sleeps in its loop, for its events and for these
    void *x;
} PhLoop;
typedef struct { enum { PH_NULL, PH_BOOL, PH_INT, PH_FLOAT, PH_CALL, PH_JOB, PH_STOP, PH_TEXT, PH_ERROR } type; union { i64 i; double d; }; const char *s; size_t len; } PhValue; // text and errors are copied. PH_CALL: see Asked. PH_JOB: see ph_job(). PH_STOP: see Far
typedef struct Done { struct Done *next; PhTicket who; PhValue v; } Done; // the text comes after
typedef struct Work { struct Work *next; void (*f)(void *x); void *x; } Work; // for another thread
struct Sys {
    PhFd fd[62], bell, timer; int nfd;
    double until;                            // what the timer is set to. Negative: it is not
    _Atomic(Done *) in;                      // what happened, the last one first
    PhLoop *lib, gui; u32 nlib;
};
typedef struct Pool { // all the threads but the first, for calls that block and for functions of ph. Made when one is needed and no other is free; one that has nothing to do for REST seconds goes away
    pthread_mutex_t lock; pthread_cond_t more, gone; // for what follows
    Work *work, **last; u32 nwork, idle, threads, most; bool quit;
    Th *all, *free;                          // of those that ran ph. Who ends leaves its own to the next one, with the loop and the memory: other threads may have values from there
    pthread_mutex_t names;                   // see names_lock
} Pool;
enum { REST = 10 };
static void names_lock(Th *th, bool on) { if (on) pthread_mutex_lock(&th->vm->pool->names); else pthread_mutex_unlock(&th->vm->pool->names); }

#ifdef _WIN32
static double ph_now(void) { LARGE_INTEGER a, b; QueryPerformanceCounter(&a); QueryPerformanceFrequency(&b); return (double)a.QuadPart / (double)b.QuadPart; }
static void os_watch(Sys *s, PhFd fd) { s->fd[s->nfd++] = fd; }
static void os_new(Sys *s) { os_watch(s, s->bell = CreateEventA(0, 0, 0, 0)); os_watch(s, s->timer = CreateWaitableTimerExA(0, 0, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS)); }
static void os_free(Sys *s) { CloseHandle(s->bell); CloseHandle(s->timer); }
static void os_ring(Sys *s) { SetEvent(s->bell); }
static void os_drain(Sys *s) {}
static void os_timer(Sys *s, double after) { if (after < 0) CancelWaitableTimer(s->timer); else SetWaitableTimer(s->timer, &(LARGE_INTEGER){.QuadPart = -(i64)(after * 1e7) - 1}, 0, 0, 0, 0); }
static void os_wait(void *x, PhFd *fd, int n) { WaitForMultipleObjects((DWORD)n, fd, 0, INFINITE); }
#else
static double ph_now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec + (double)t.tv_nsec / 1e9; }
#ifdef __APPLE__
static void os_change(Sys *s, uintptr_t id, int filter, int flags, u32 more, intptr_t data) { struct kevent e; EV_SET(&e, id, filter, flags, more, data, 0); kevent(s->fd[0], &e, 1, 0, 0, 0); }
static void os_watch(Sys *s, PhFd fd) { os_change(s, (uintptr_t)fd, EVFILT_READ, EV_ADD, 0, 0); }
static void os_new(Sys *s) { s->nfd = 1; s->fd[0] = kqueue(); os_change(s, 1, EVFILT_USER, EV_ADD | EV_CLEAR, 0, 0); }
static void os_free(Sys *s) { close(s->fd[0]); }
static void os_ring(Sys *s) { os_change(s, 1, EVFILT_USER, 0, NOTE_TRIGGER, 0); }
static void os_drain(Sys *s) { struct kevent e[16]; kevent(s->fd[0], 0, 0, e, 16, &(struct timespec){0}); }
static void os_timer(Sys *s, double after) { // critical: or it comes when it is convenient for the battery, 20 ms become 66
    if (after < 0) os_change(s, 2, EVFILT_TIMER, EV_DELETE, 0, 0); else os_change(s, 2, EVFILT_TIMER, EV_ADD | EV_ONESHOT, NOTE_USECONDS | NOTE_CRITICAL, (intptr_t)(after * 1e6) + 1);
}
static void os_wait(void *x, PhFd *fd, int n) { struct kevent e[16]; kevent(*fd, 0, 0, e, 16, 0); }
#else
static void os_watch(Sys *s, PhFd fd) { epoll_ctl(s->fd[0], EPOLL_CTL_ADD, fd, &(struct epoll_event){.events = EPOLLIN}); }
static void os_new(Sys *s) { s->nfd = 1; s->fd[0] = epoll_create1(EPOLL_CLOEXEC); os_watch(s, s->bell = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC)); os_watch(s, s->timer = timerfd_create(CLOCK_MONOTONIC, TFD_NONBLOCK | TFD_CLOEXEC)); }
static void os_free(Sys *s) { close(s->bell); close(s->timer); close(s->fd[0]); }
static void os_ring(Sys *s) { (void)!write(s->bell, &(u64){1}, 8); }
static void os_drain(Sys *s) { u64 n; (void)!read(s->bell, &n, 8); (void)!read(s->timer, &n, 8); }
static void os_timer(Sys *s, double after) {
    struct itimerspec t = {0};
    if (after >= 0) { t.it_value.tv_sec = (time_t)after; t.it_value.tv_nsec = (long)((after - (double)(time_t)after) * 1e9) + 1; }
    timerfd_settime(s->timer, 0, &t, 0);
}
static void os_wait(void *x, PhFd *fd, int n) { struct epoll_event e[16]; epoll_wait(*fd, e, 16, -1); }
#endif
#endif
static void *pool_thread(void *x) {
    Pool *s = x;
    pthread_mutex_lock(&s->lock);
    for (Work *w;;) {
        struct timespec until;
        timespec_get(&until, TIME_UTC);
        until.tv_sec += REST;
        s->idle++;
        while (!s->work && !s->quit && pthread_cond_timedwait(&s->more, &s->lock, &until) != ETIMEDOUT) {}
        s->idle--;
        if (!(w = s->work)) break;
        if (!(s->work = w->next)) s->last = &s->work;
        s->nwork--;
        pthread_mutex_unlock(&s->lock);
        w->f(w->x);
        free(w);
        pthread_mutex_lock(&s->lock);
    }
    if (!--s->threads) pthread_cond_signal(&s->gone);
    pthread_mutex_unlock(&s->lock);
    return NULL;
}
static void os_until(Sys *s, double at) {
    if (at == s->until || (at < 0 && s->until < 0)) return;
    double after = at < 0 ? -1 : fmin(at - ph_now(), 1e9);
    if (at >= 0 && after <= 0) { os_ring(s); return; } // at once: a timer would lose half a millisecond
    os_timer(s, after);
    s->until = at;
}

// ---- What C sees: ph_new, ph_def, ph_start, ph_run or ph_loop, ph_end; and ph_add. Only ph_done can be called from any thread
typedef struct { const char *name; Native fn; int min, max; u32 gives; bool pure; } PhDef; // name: also of a method of a type, "Str.name", or inside a name, "loop.add"
static bool ph_add(Th *th, PhLoop l) { // false: too many descriptors
    Sys *s = th->sys;
    if (l.fd && s->nfd == 62) return false;
    if (l.fd) os_watch(s, *l.fd);
    if (l.wait) s->gui = l; // it can have a step too, that runs before the coroutines
    else if (l.step) { GROW(th, s->lib, s->nlib); s->lib[s->nlib++] = l; }
    return true;
}
static PhTicket ph_waits(Th *th, double seconds) { // in a native function, that then returns: its coroutine waits for ph_done. seconds: no more than that; negative: no limit
    Task *t = task_new(th);
    t->outside = true;
    th->outside++;
    waits(th, t, seconds);
    return ticket(th, t);
}
[[maybe_unused]] static PhTicket ph_ticket(Th *th) { return ph_waits(th, -1); }
[[maybe_unused]] static void ph_done(Th *th, PhTicket who, PhValue v) { // it happened. From any thread
    size_t len = v.type >= PH_TEXT ? v.len : 0;
    Done *d = malloc(sizeof *d + len + 1), *old = atomic_load(&th->sys->in);
    *d = (Done){NULL, who, v};
    if (len) memcpy(d + 1, v.s, len);
    do d->next = old; while (!atomic_compare_exchange_weak(&th->sys->in, &old, d));
    if (!old) os_ring(th->sys); // once for all that is there
}
static void ph_work(Th *th, void (*f)(void *x), void *x) { // f(x) on another thread; at the end it calls ph_done
    Pool *s = th->vm->pool;
    if (s->quit) { f(x); return; } // the program is ending: there are no threads any more
    Work *w = malloc(sizeof *w);
    *w = (Work){NULL, f, x};
    pthread_mutex_lock(&s->lock);
    *s->last = w; s->last = &w->next;
    pthread_t t;
    if (++s->nwork > s->idle && s->threads < s->most && !pthread_create(&t, NULL, pool_thread, s)) { s->threads++; pthread_detach(t); }
    pthread_cond_signal(&s->more);
    pthread_mutex_unlock(&s->lock);
}
typedef struct PhJob { void (*work)(struct PhJob *); Value (*after)(Th *, struct PhJob *); Th *th; PhTicket who; } PhJob; // work: on another thread. after: back on this one, gives the result and frees the job; T_UNDEF: it is not over
static void job_work(void *x) { PhJob *j = x; j->work(j); ph_done(j->th, (PhTicket){0}, (PhValue){PH_JOB, .i = (i64)(intptr_t)j}); }
[[maybe_unused]] static Value ph_job(Th *th, PhJob *j) { // how a native function ends, if it blocks: its coroutine waits, the others go on. If there is nobody else it is done here
    j->th = th;
    if (th->alive == 1 && !th->outside && th->sys->gui.wait == os_wait) { j->work(j); return j->after(th, j); }
    j->who = ph_waits(th, -1);
    ph_work(th, job_work, j);
    return NIL;
}
static void ends(Th *th, PhTicket who, Value v) { // it has this value, or, if th->failed, this error. Only from the main thread: the others have ph_done
    Task *t = task_at(th, who);
    bool failed = th->failed;
    th->failed = false;
    if (t) task_end(th, t, v, failed); else drop(th, v);
}
static _Thread_local Ccall *away; // the call of C that this thread is doing for a coroutine
static void c_work(void *x) {
    Ccall *k = away = x;
    Csig *c = k->f->c->sig;
    c_jump(k->f->c->at, &k->q, k->kind, (u8 *)k->out);
    if (c->text && !k->back && k->out[0]) k->out[0] = (u64)(uintptr_t)(k->text = strdup((char *)(uintptr_t)k->out[0]));
    away = NULL;
    ph_done(k->th, k->who, (PhValue){PH_NULL});
}
static int c_away(Th *th, Ccall *k) { // C is called on another thread, and this coroutine waits: see co_next
    k->who = ph_ticket(th); k->by = ticket(th, th->now);
    th->failed = 0;
    th->now->call = k;
    ph_work(th, c_work, k);
    return co_leave(th, k->pc, k->a, 0);
}

// ---- C calls a function of ph: see c_address
static _Thread_local char here;
typedef struct Asked { Back *b; Csig *sig; u64 *at; u8 *big; PhTicket who; bool waits, over; u64 copy[C_STACK + 1]; } Asked; // from another thread. who: the coroutine that called C there, if any, gets the errors
static u32 back_args(Th *th, Csig *s, u64 *at, Value *v, u8 **big) { // what C gave, as values. big: where it wants a struct that does not go in registers
    u32 n[3] = {0};
    *big = s->ret->kind == C_STRUCT && !c_whole(s->ret) ? (u8 *)(uintptr_t)*c_got(at, c_next(n, false)) : NULL;
    for (u32 i = 0; i < s->n; i++) {
        Ctype *t = s->arg[i];
        if (t->kind < C_ANY) {
            u64 w = *c_got(at, c_next(n, t->kind >= C_F32));
            v[i] = !t->of ? c_get((u8 *)&w, t->kind) : !w ? NIL : t->fixed && (t->of->text || !strcmp(t->of->name, "unsigned char")) ? str_lit(th, (char *)(uintptr_t)w) : INT((i64)w);
            continue;
        }
        u32 to[2], words = c_places(t, n, to);
        Mem *m = mem_new(th, t->type);
        if (!words) memcpy(m->data, (void *)(uintptr_t)*c_got(at, to[0]), t->size);
        for (u32 j = 0; j < words; j++) memcpy(m->data + 8 * j, c_got(at, j < 2 ? to[j] : to[0] + j), j + 1 < words ? 8 : t->size - 8 * j);
        v[i] = MEM(m);
    }
    return s->n;
}
static bool blame(Th *th, Task *t, Value err) { if (t) hurt(th, t, err); return t; } // who called C gets the error of what C called
static void back_give(Th *th, Csig *s, u64 *at, u8 *big, Value *v, Task *who) { // the result, for C. NULL: zero
    Ctype *t = s->ret;
    u64 w[2] = {0};
    u8 *p = big ? big : (u8 *)w;
    memset(at, 0, C_STACK * 8);
    if (big) { memset(big, 0, t->size); at[0] = (u64)(uintptr_t)big; }
    if (!v || !v->t || t->kind == C_VOID) return;
    if (mem_store(th, NULL, p, t, v, NULL)) {
        Value e = th->err;
        th->err = NIL;
        if (!blame(th, who, e)) { report(th, &e); drop(th, e); }
    } else if (t->kind < C_ANY) at[0] = at[C_FLT] = c_word(p, t);
    else for (u32 j = 0, i = 0, f = C_FLT; !big && j < (t->size + 7) / 8; j++) at[C_KIND(t) >> j & 1 ? f++ : i++] = w[j];
}
[[gnu::used]] static void ph_back(u64 *at) {
    Back *b = backs + at[C_STACK];
    Th *th = b->th;
    if (!th) { memset(at, 0, C_STACK * 8); return; } // there was a $done, called already, or that VM is over
    Csig *s = b->sig;
    if (th->here == &here) {
        Value v[32], r = NIL, f = copy(FN(b->f));
        u8 *big;
        u32 n = back_args(th, s, at, v, &big);
        if (f.f->fn == th->vm->done) done(th, f.f, n ? copy(v[0]) : NIL); else r = callback(th, f.f, n, v, b->globals);
        back_give(th, s, at, big, &r, th->now);
        for (u32 i = 0; i < n; i++) drop(th, v[i]);
        drop(th, r); drop(th, f);
        return;
    }
    bool waits = s->ret->kind != C_VOID; // it does if C wants a value, or gives an address, that may be good only until we return
    u32 n[3] = {0};
    for (u32 i = 0; i < s->n; i++) { waits |= s->arg[i]->of || s->arg[i]->kind > C_ANY; c_next(n, s->arg[i]->kind >= C_F32); }
    waits |= n[2] > 0;
    Asked own = {.b = b, .sig = s, .at = at, .waits = waits, .who = away ? away->by : (PhTicket){0}}, *a = waits ? &own : malloc(sizeof own);
    if (!waits) { *a = own; a->at = memcpy(a->copy, at, sizeof a->copy); }
    ph_done(th, (PhTicket){0}, (PhValue){PH_CALL, .i = (i64)(intptr_t)a});
    if (!waits) return;
    pthread_mutex_lock(&back_lock);
    while (!own.over) pthread_cond_wait(&back_end, &back_lock);
    pthread_mutex_unlock(&back_lock);
}
static void back_start(Th *th, Asked *a) { // asked by another thread: a coroutine like the others, that can also wait
    Value v[32];
    Clo *f = a->b->f;
    bool gone = a->b->th != th;
    u32 n = gone ? 0 : back_args(th, a->sig, a->at, v, &a->big);
    if (!gone && f->fn != th->vm->done) { Task *t = co_call(th, f, n, v, a->b->globals, th->screen); t->asked = a; wake(th, t, NIL, false); }
    else { if (!gone) done(th, f, n ? copy(v[0]) : NIL); back_over(th, a, NULL, NULL); }
    for (u32 i = 0; i < n; i++) drop(th, v[i]);
}
static void back_over(Th *th, Asked *a, Value *v, Value *err) { // err: becomes null if somebody takes it
    Task *who = task_at(th, a->who);
    back_give(th, a->sig, a->at, a->big, v, who);
    if (err && blame(th, who, *err)) *err = NIL;
    if (!a->waits) { free(a); return; }
    pthread_mutex_lock(&back_lock);
    a->over = true;
    pthread_cond_broadcast(&back_end);
    pthread_mutex_unlock(&back_lock);
}

static void done_take(Th *th) {
    Done *d = atomic_exchange(&th->sys->in, NULL), *first = NULL, *next;
    for (; d; d = next) { next = d->next; d->next = first; first = d; }
    for (d = first; d; d = next) {
        Task *t = task_at(th, d->who);
        PhValue *v = &d->v;
        const char *text = (char *)(d + 1);
        next = d->next;
        if (v->type == PH_CALL) back_start(th, (Asked *)(intptr_t)v->i);
        else if (v->type == PH_JOB) { PhJob *j = (PhJob *)(intptr_t)v->i; PhTicket who = j->who; Value r = j->after(th, j); if (r.t != T_UNDEF) ends(th, who, r); }
        else if (v->type == PH_STOP) { t = th->tasks[d->who.slot].t; if (t && t->id == d->who.turn) task_cancel(th, t); }
        else if (t) task_end(th, t, v->type == PH_ERROR ? error_new(th, "Error", "%.*s", (int)v->len, text) : v->type == PH_TEXT ? STR(str_new(th, text, v->len))
            : v->type == PH_FLOAT ? FLT(v->d) : v->type == PH_NULL ? NIL : v->type == PH_BOOL ? BOOL(v->i != 0) : INT(v->i), v->type == PH_ERROR);
        free(d);
    }
}
// ---- A function of ph on another thread, with a loop and coroutines of its own. Its arguments, and then its value, go from one to the other as they are,
// not copied: they are marked as shared, see SHARED, and who writes in them gets a copy, as always.
static const char *cross(Th *th, Value *v);
static const char *cross_in(Th *th, u8 *p, Ctype *t) { // the values in a layout
    if (!t->any) return NULL;
    if (t->kind == C_ANY) return cross(th, (Value *)p);
    const char *no = NULL;
    for (u32 i = 0; i < t->n && !no; i++) { Part q = part(t, i); no = cross_in(th, p + q.off, q.t); }
    return no;
}
static const char *cross(Th *th, Value *v) { // other threads will have it too, with what it holds. Or what cannot leave this one
    if (v->t < T_STR || COUNT(*v->rc) >= FOREVER) return NULL;
    const char *no = NULL;
    if (v->t == T_FN) {
        if (v->f->fn == th->vm->task || v->f->fn == th->vm->done) return "a task";
        for (u32 i = 0; i < v->f->n && !no; i++) no = cross(th, v->f->cap + i);
    } else if (v->t == T_MEM) {
        if (v->m->type->end) no = v->m->type->cross ? v->m->type->cross(th, THING(*v)) : v->m->type->name;
        if (!v->m->type->end && !(no = cross_in(th, v->m->data, v->m->type->ct))) no = cross(th, &v->m->extra);
    } else if (v->t == T_ARR) {
        Names *k = v->a->names;
        if (k && COUNT(k->rc) < FOREVER) { for (u32 i = 0; i < k->n; i++) cross(th, &STR(k->k[i])); k->rc |= SHARED; }
        for (u32 i = 0; i < v->a->n && !no; i++) {
            if (v->a->h && ENTRY(v->a)[i].k) cross(th, &STR(ENTRY(v->a)[i].k));
            no = cross(th, v->a->h ? &ENTRY(v->a)[i].v : v->a->v + i);
        }
    }
    if (!no) *v->rc |= SHARED;
    return no;
}
typedef struct Far { PhJob j; Value f, args, globals, r; bool failed; _Atomic bool stop; Th *_Atomic on; PhTicket who; } Far; // who: its task there, by id
static void far_stop(Far *a) {
    atomic_store(&a->stop, true);
    Th *on = atomic_load(&a->on);
    if (on) ph_done(on, a->who, (PhValue){PH_STOP});
}
static void far_tell(Th *th, Task *t) { far_stop(t->x); }
static void line_tell(Th *th, struct Line *l);
#ifdef PH_X
static void doors_leave(Th *th);
#endif
static Th *th_new(Vm *vm);
static Value *names_get(Type *t, const char *name);
static void ph_loop(Th *th);
static Th *th_take(Vm *vm) {
    Pool *s = vm->pool;
    pthread_mutex_lock(&s->lock);
    Th *th = s->free;
    if (th) s->free = th->free;
    pthread_mutex_unlock(&s->lock);
    return th ? th : th_new(vm);
}
static void far_work(void *x) {
    Far *a = x;
    Vm *vm = a->j.th->vm;
    Th *th = th_take(vm);
    atomic_store_explicit(&th->here, &here, memory_order_relaxed);
    Box *own = take(th, sizeof *own);
    *own = (Box){0, a->globals};
    Task *t = co_call(th, names_get(vm->root, "_apart")->f, 2, (Value[]){a->f, a->args}, own, th->screen);
    Value kept = task_value(th, t);
    drop(th, a->f); drop(th, a->args);
    a->who = (PhTicket){t->slot, t->id};
    wake(th, t, NIL, false);
    atomic_store(&a->on, th);
    if (atomic_load(&a->stop)) task_cancel(th, t);
    ph_loop(th);
    atomic_store(&a->on, NULL);
    a->r = copy(t->value); a->failed = t->failed; t->seen = true;
    const char *no = cross(th, &a->r);
    if (no) { drop(th, a->r); a->r = error_new(th, "TypeError", "runth: %s cannot leave its thread", no); a->failed = true; cross(th, &a->r); }
    drop(th, kept);
    finish(th);
#ifdef PH_X
    doors_leave(th);
#endif
    pthread_mutex_lock(&vm->pool->lock);
    th->free = vm->pool->free; vm->pool->free = th;
    pthread_mutex_unlock(&vm->pool->lock);
    ph_done(a->j.th, (PhTicket){0}, (PhValue){PH_JOB, .i = (i64)(intptr_t)a});
}
static Value far_after(Th *th, PhJob *j) {
    Far *a = (Far *)j;
    Value r = a->r;
    th->failed = a->failed;
    free(a);
    return r;
}
// ---- A channel: values that go from a coroutine to another, also on another thread. Who finds no place, or no value, gets in line. When there is one the first
// of the line is told, and takes it by itself, on its thread: only there one knows if it still waits.
typedef struct Line { PhJob j; struct Line *next; struct Channel *c; Value of, v; bool send; } Line; // v: what it wants to send. of: the channel, while it is told
typedef struct Channel { pthread_mutex_t lock; Value *v; u32 size, at, n; bool closed; Line *line[2]; } Channel; // line: who wants to receive, who wants to send
static Line *line_next(Channel *c, bool send) { // the one to tell, if there is one and it can go on
    Line *l = c->line[send];
    if (!l || !(c->closed || (send ? c->n < c->size : c->n))) return NULL;
    c->line[send] = l->next;
    return l;
}
static bool channel_go(Channel *c, bool send, Value *v) { // now, if there is a place or a value
    if (send ? c->closed || c->n == c->size : !c->n) return false;
    if (send) c->v[(c->at + c->n++) % c->size] = *v; else { *v = c->v[c->at]; c->at = (c->at + 1) % c->size; c->n--; }
    return true;
}
static Value line_told(Th *th, PhJob *j) { // it can go on, unless somebody else came first
    Line *l = (Line *)j, *next;
    Channel *c = l->c;
    Task *t = task_at(th, j->who);
    Value r = {.t = T_UNDEF}, of = l->of, v = l->v;
    pthread_mutex_lock(&c->lock);
    bool did = t && channel_go(c, l->send, &v), over = c->closed;
    if (t && !did && !over) { l->next = c->line[l->send]; c->line[l->send] = l; }
    next = line_next(c, did ? !l->send : l->send);
    if (next) next->of = copy(of);
    pthread_mutex_unlock(&c->lock);
    if (next) line_tell(th, next);
    if (t && !did && !over) { drop(th, of); return r; }
    if (t) t->line = NULL;
    if (t && l->send && !did) { r = error_new(th, "Error", "the channel is closed"); th->failed = true; } else if (t) r = did && !l->send ? v : NIL;
    if (l->send && !did) drop(th, v);
    drop(th, of);
    free(l);
    return r;
}
static void line_tell(Th *th, Line *l) {
    if (l->j.th != th) { ph_done(l->j.th, (PhTicket){0}, (PhValue){PH_JOB, .i = (i64)(intptr_t)l}); return; }
    PhTicket who = l->j.who;
    u8 failed = th->failed;
    th->failed = 0;
    Value r = line_told(th, &l->j);
    if (r.t != T_UNDEF) ends(th, who, r);
    th->failed = failed;
}
static void line_left(Th *th, Line *l) { // it does not wait any more. If it is not there somebody is telling it, and will see
    pthread_mutex_lock(&l->c->lock);
    Line **at = &l->c->line[l->send];
    while (*at && *at != l) at = &(*at)->next;
    bool there = *at;
    if (there) *at = l->next;
    pthread_mutex_unlock(&l->c->lock);
    if (there) { if (l->send) drop(th, l->v); free(l); }
}
[[maybe_unused]] static Value channel_do(Th *th, Value *self, bool send, Value v, double limit) { // takes v
    Channel *c = THING(*self);
    const char *no = send && COUNT(*self->rc) & SHARED ? cross(th, &v) : NULL;
    if (no) { drop(th, v); RAISE("TypeError", "send(): %s cannot leave its thread", no); }
    pthread_mutex_lock(&c->lock);
    bool did = channel_go(c, send, &v), over = !did && c->closed;
    Line *next = did ? line_next(c, !send) : NULL;
    if (next) next->of = copy(*self);
    if (!did && !over) {
        PhTicket who = ph_waits(th, limit);
        Task *t = task_at(th, who);
        if (!(COUNT(*self->rc) & SHARED)) { t->outside = false; th->outside--; } // only who is on this thread can help: if nobody does it is an error, see stuck
        Line *l = malloc(sizeof *l), **at = &c->line[send];
        *l = (Line){.j = {.after = line_told, .th = th, .who = who}, .c = c, .v = v, .send = send};
        while (*at) at = &(*at)->next;
        *at = t->line = l;
    }
    pthread_mutex_unlock(&c->lock);
    if (next) line_tell(th, next);
    if (over && send) { drop(th, v); RAISE("Error", "the channel is closed"); }
    return send || over ? NIL : did ? v : NIL;
}
[[maybe_unused]] static void channel_close(Th *th, Value *self) {
    Channel *c = THING(*self);
    pthread_mutex_lock(&c->lock);
    c->closed = true;
    Line *all = NULL, **end = &all;
    for (int i = 0; i < 2; i++) for (Line *l; (l = line_next(c, i)); end = &l->next) { l->next = NULL; l->of = copy(*self); *end = l; }
    pthread_mutex_unlock(&c->lock);
    for (Line *next; all; all = next) { next = all->next; line_tell(th, all); }
}
static void channel_end(Th *th, void *p) {
    Channel *c = p;
    for (Value v; channel_go(c, false, &v);) drop(th, v);
    unmem(th, c->v);
    pthread_mutex_destroy(&c->lock);
    unmem(th, c);
}
static const char *channel_cross(Th *th, void *p) { // with what is in it
    Channel *c = p;
    const char *no = NULL;
    pthread_mutex_lock(&c->lock);
    for (u32 i = 0; i < c->n && !no; i++) no = cross(th, c->v + (c->at + i) % c->size);
    for (Line *l = c->line[true]; l && !no; l = l->next) no = cross(th, &l->v);
    pthread_mutex_unlock(&c->lock);
    return no;
}
[[maybe_unused]] static Value channel_new(Th *th, i64 size) {
    Type *t = thing_type(th, "Channel", channel_end, NULL, channel_cross);
    Channel *c = memset(mem(th, NULL, sizeof *c), 0, sizeof *c);
    c->size = (u32)size; c->v = mem(th, NULL, (size_t)size * sizeof(Value));
    pthread_mutex_init(&c->lock, NULL);
    return thing(th, t, c);
}
NATIVE(apart) { // what runth gave, called
    Clo *c = (Clo *)(intptr_t)v[n].i;
    Value args = ARR(arr_new(th)), globals = copy(c->cap[2]);
    for (int i = 0; i < n; i++) arr_push(th, args.a, copy(v[i]));
    const char *no = cross(th, c->cap + 1);
    if (!no) no = cross(th, &args);
    if (!no) no = cross(th, &globals);
    if (no) { drop(th, args); drop(th, globals); RAISE("TypeError", "runth: %s cannot leave its thread", no); }
    Far *a = malloc(sizeof *a);
    *a = (Far){.j = {.after = far_after, .th = th, .who = ph_waits(th, -1)}, .f = copy(c->cap[1]), .args = args, .globals = globals};
    Task *t = task_at(th, a->j.who);
    t->tell = far_tell; t->x = a;
    ph_work(th, far_work, a);
    return NIL;
}
typedef struct { Th *th; Value step, wait; } Added;
static double added_step(void *x) {
    Added *l = x;
    Value v = ph_callback(l->th, &l->step, 0, NULL), n;
    double after = v.t != T_NULL && to_num(&v, &n) ? dbl(n) : -1;
    drop(l->th, v);
    return after;
}
static void added_wait(void *x, PhFd *fd, int n) {
    Added *l = x;
    Arr *a = arr_new(l->th);
    for (int i = 0; i < n; i++) arr_push(l->th, a, INT((i64)(intptr_t)fd[i]));
    drop(l->th, ph_callback(l->th, &l->wait, 1, &ARR(a)));
    drop(l->th, ARR(a));
}
NATIVE(loop_add) { // ph_add, with functions of ph
    if (v[0].t != T_ARR) RAISE("TypeError", "loop.add: expected an array, got %s", type_names[v[0].t]);
    static const char *const name[] = {"fd", "step", "wait"};
    Value *o[3];
    for (int i = 0; i < 3; i++) {
        if ((o[i] = arr_get(v[0].a, name[i])) && o[i]->t == T_NULL) o[i] = NULL;
        if (o[i] && o[i]->t != (i ? T_FN : T_INT)) RAISE("TypeError", "loop.add: %s cannot be %s", name[i], type_names[o[i]->t]);
    }
    if (th->kept.t != T_ARR) th->kept = ARR(arr_new(th));
    arr_push(th, th->kept.a, copy(v[0]));
    Added *x = keep(th, sizeof *x);
    *x = (Added){th, o[1] ? *o[1] : NIL, o[2] ? *o[2] : NIL};
    PhFd fd = o[0] ? (PhFd)(intptr_t)o[0]->i : (PhFd){0};
    if (!ph_add(th, (PhLoop){o[0] ? &fd : NULL, o[1] ? added_step : NULL, o[2] ? added_wait : NULL, x})) RAISE("Error", "loop.add: too many descriptors");
    return NIL;
}
static bool ph_run(Th *th) { // goes on with who can, never waits. False: no coroutine is left
    Sys *s = th->sys;
    atomic_store_explicit(&th->here, &here, memory_order_relaxed);
    double at;
    os_drain(s);
    if (s->until >= 0 && s->until <= ph_now()) s->until = -1; // it rang
    for (int turn = 0;; turn++) {
        done_take(th);
        timers_ring(th);
        if (s->gui.wait != os_wait) { // one of them may open a dialog, which is a loop inside this one: the others must go on
            if (s->gui.step) s->gui.step(s->gui.x);
            os_until(s, th->ready ? 0 : th->ntimers ? th->timers->at : -1);
        }
        co_run(th);
        at = th->ntimers ? th->timers->at : -1;
        for (u32 i = 0; i < s->nlib; i++) { double after = s->lib[i].step(s->lib[i].x), t = ph_now() + after; if (after >= 0 && (at < 0 || t < at)) at = t; } // after them: they may have asked for something new
        if (!th->ready && !atomic_load(&s->in)) break;
        if (turn == 3) { at = 0; break; } // also the others that are in this loop have to work
    }
    os_until(s, at);
    if (th->screen->s->len) finish(th);
    return th->alive > 0;
}
static void stuck(Th *th) { // nobody can go on, and nobody outside can help: the first one that waits gets an error
    char at[400]; int len = 0;
    Task *first = NULL;
    for (u32 i = 0; i < th->ntasks; i++) {
        Task *t = th->tasks[i].t;
        if (!t || !t->waits) continue;
        const char *file; u32 line;
        where(t->r, t->pc - 1, &file, &line);
        if (len < 300) len += snprintf(at + len, sizeof at - (size_t)len, "%s%s:%u", len ? ", " : "", file, line);
        if (!first || t->id < first->id) first = t;
    }
    if (first) hurt(th, first, error_new(th, "Error", "nobody can go on, all wait: %s", at));
}
static void ph_loop(Th *th) { // until no coroutine is left
    Sys *s = th->sys;
    while (ph_run(th)) {
        if (!th->ready && !th->ntimers && !th->outside && !s->nlib && s->gui.wait == os_wait && !backs_left(th, false) && !atomic_load(&s->in)) stuck(th);
        else {
            double from = ph_now();
            atomic_store_explicit(&th->asleep, from, memory_order_relaxed);
            s->gui.wait(s->gui.x, s->fd, s->nfd);
            atomic_store_explicit(&th->slept, th->slept + ph_now() - from, memory_order_relaxed);
            atomic_store_explicit(&th->asleep, 0, memory_order_relaxed);
        }
    }
}

static Value n_lib(Th *th, int n, Value *v), n_cstr(Th *th, int n, Value *v), n_cget(Th *th, int n, Value *v), n_cput(Th *th, int n, Value *v), n_runth(Th *th, int n, Value *v);
static const PhDef natives[] = {
#define N(name, min, max, gives, pure) {#name, n_##name, min, max, gives, pure}
    N(type, 1, 1, T_STR, true), N(clock, 0, 0, T_FLT, false), N(lib, 2, 2, T_UNDEF, true),
    N(cstr, 1, 2, T_STR, false), N(cget, 2, 2, T_UNDEF, false), N(cput, 2, 3, T_NULL, false), N(error, 2, 2, T_UNDEF, true),
    {"{runco}", n_runco, 2, 3, T_UNDEF, false}, {"{runth}", n_runth, 1, 2, T_FN, true}, {"{apart}", n_apart, 0, 60, T_UNDEF, false}, N(sleep, 1, 1, T_NULL, false), N(promise, 0, 0, T_UNDEF, false), {"Function.wait", n_task_wait, 1, 2, T_UNDEF, false},
    {"Function.cancel", n_task_cancel, 1, 1, T_NULL, false}, {"{task}", n_task, 0, 0, T_UNDEF, false}, {"{done}", n_done, 0, 1, T_NULL, false}, {"loop.add", n_loop_add, 1, 1, T_NULL, false},
    {"{apply}", n_apply, 2, 2, T_UNDEF, false}, {"{array}", n_array, 1, 1, T_UNDEF, true}, {"{throw}", n_throw, 1, 1, T_NULL, true}, {"{unmatched}", n_unmatched, 1, 1, T_NULL, true},
};
static bool known(const Value *v) { // also what is in it: in an array, what nobody knows would look like something that was taken away
    if (v->t != T_ARR) return v->t != T_UNDEF;
    u32 there = 0;
    for (u32 i = 0; i < v->a->n; i++) { const Value *x = v->a->h ? &ENTRY(v->a)[i].v : v->a->v + i; if (x->t == T_ARR && !known(x)) return false; there += x->t != T_UNDEF; }
    return there == v->a->count;
}
static Value native_dry(Th *th, const Fn *f, int n, Value *v) { // what a native function would give
    bool run = f->pure;
    for (int i = 0; i < n; i++) {
        run &= known(v + i);
        if (v[i].t == T_INT) v[i].i = v[i].i > 100 ? 100 : v[i].i < -100 ? -100 : v[i].i; // it is only an example
    }
    if (run) return f->native(th, n, v);
    u32 t = f->gives;
    return t == T_STR ? str_lit(th, "text") : t == T_FLT ? FLT(1.5) : (Value){.i = t == T_INT, .t = t > T_STR ? T_UNDEF : t};
}
static API u64 c_nothing(void) { static u64 none[8]; return (u64)(uintptr_t)none; } // in a dry run, all the functions of C
// Functions that call ph code are written in ph: no C frame in between.
static const char prelude[] =
    "fn _apart($f, $args) => $f(...$args);\n"
    "fn suspend($f) { $p = promise(); $f($p[1]); return $p[0].wait() }\n"; // until $f, or who it gives its argument to, calls it

static Value *names_get(Type *t, const char *name) { return arr_get(t->names.a, name); }
typedef struct { const char *name; Value v; const char *text; } StdConst;
static const StdConst *std_const(const char *name, size_t n);
static Value std_value(Th *th, const StdConst *c);
static Value *std_get(Th *th, const char *name); // of the library, or NULL
// Constants are of the program, and nobody counts them, or the threads would fight for their counters. At the end they are counted again, one for each
// place that has them, so that they can be released like anything else.
static void fix(Value *v, bool end);
static void fix_names(Names *k, bool end) {
    if (end != rc_ever(k->rc)) { k->rc += end; return; }
    k->rc = end ? 1 : FOREVER;
    for (u32 i = 0; i < k->n; i++) fix(&STR(k->k[i]), end);
}
static void fix_in(Arr *a, bool end) {
    if (a->names) fix_names(a->names, end);
    EACH(a, i, x) { if (a->h) { Value k = key_at(a, i); fix(&k, end); } fix(x, end); }
}
static void fix(Value *v, bool end) {
    if (v->t < T_STR || (rc_ever(COUNT(*v->rc)) && COUNT(*v->rc) >= KEPT)) return;
    if (end != rc_ever(COUNT(*v->rc))) { *v->rc += end; return; }
    *v->rc = end ? 1 : FOREVER;
    if (v->t == T_FN) for (u32 i = 0; i < v->f->n; i++) fix(v->f->cap + i, end);
    if (v->t == T_MEM) fix(&v->m->extra, end);
    if (v->t == T_ARR) fix_in(v->a, end);
}
static void fix_fns(Vm *vm, u32 from, bool end) {
    for (u32 i = from; i < vm->nfns; i++) {
        Fn *f = vm->fns[i];
        for (u32 j = 0; j < f->nk; j++) fix(f->k + j, end);
        for (u32 j = 0; j < f->nparams && f->params; j++) fix(&f->params[j].def, end);
    }
    if (vm->words.t) fix_in(vm->words.a, end);
}
static Clo *function_value(Th *th, Fn *f) { // freed with the program
    Clo *clo = keep(th, sizeof(Clo));
    *clo = (Clo){.rc = KEPT, .fn = f};
    return clo;
}
static void define(Th *th, Type *in, const char *name, Fn *f) { arr_put(th, writable(th, &in->names), name, FN(function_value(th, f))); }
static Fn *fn_new(Th *th, const char *name, const char *file) {
    Fn *f = mem(th, NULL, sizeof *f);
    *f = (Fn){.name = name, .file = file, .exact = 0xFFFF, .id = th->vm->nfns};
    WIDEN(th, th->vm->fns, th->vm->nfns);
    return th->vm->fns[th->vm->nfns++] = f;
}

// --------------------------------------------------------------------------------------- lexer

typedef struct Node Node;
enum { N_LIT, N_VAR, N_REG, N_ARR, N_IDX, N_BIN, N_NOT, N_ASSIGN, N_INC, N_AND, N_OR, N_COAL, N_TERN, N_CALL, N_FN, N_NAME, N_ISSET,
       N_STATE, N_IS, N_UNIT, S_AS, S_EXPR, S_ECHO, S_IF, S_WHILE, S_DO, S_FOR, S_FOREACH, S_RETURN, S_BREAK, S_CONTINUE, S_BLOCK, S_TRY, S_THROW, S_UNSET, S_SWITCH, N_MATCH, N_NAMED };
// Children in a, b, c, d; lists linked by next. op: operation, variable slot or another integer.
struct Node { u8 kind; bool post; int op; u32 line; Node *a, *b, *c, *d, *next; Value v; Fn *fn; const char *name; };

typedef struct Scope { // function being parsed
    struct Scope *up;
    Fn *fn;
    struct { const char *name; u32 line; bool assigned, optional; Type *type; } *vars; u32 nvars; // type: declared with $x: T
    bool method, writes;     // $this is the first parameter; it is modified
} Scope;
// A file, loaded once. Its variables come from whoever includes it, as an array in register 0.
typedef struct Unit { const char *file; Type *names; Clo *main; const char **vars; bool *needs; u32 nvars; bool loading, loose; } Unit;
typedef struct Chunk { struct Chunk *next; size_t used; char data[]; } Chunk;
typedef struct { Scope s; Node *body; } Todo;

// Tokens: symbols are their own characters ('<<8|'='...), the others are named below.
enum { T_END = 1, T_NAME, T_VAR, T_LIT, T_QUOTE, T_HTML, T_ECHO };
#define C2(a, b) ((a) << 8 | (b))
#define C3(a, b, c) ((a) << 16 | (b) << 8 | (c))

typedef struct {
    Th *th;
    const char *file, *src, *pos, *end;
    const char *at; u32 len, line, tline; // current token
    int tok; bool nl, code;               // nl: preceded by a newline; code: inside <? ?>
    int depth;                            // open parentheses: inside them newlines do not count
    Value lit;
    Scope *scope;
    Unit *unit;
    int nest;                             // blocks around the current statement
    bool fixed, ctype;                    // the C type just read is const; a field is being read, which can be a number
    int header, pack, pushed;             // reading a C header (2: an #if); #pragma pack
    Todo *todo; u32 ntodo, nhidden;
    Str **texts; u32 ntexts;              // those of the nodes, released at the end even after an error
    Chunk *mem;
    jmp_buf fail;
} Parser;

static _Noreturn void fail(Parser *p, u32 line, const char *fmt, ...) {
    int n = snprintf(p->th->msg, sizeof p->th->msg, "%s:%u: ", p->file, line);
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(p->th->msg + n, sizeof p->th->msg - n, fmt, ap);
    va_end(ap);
    longjmp(p->fail, 1);
}
static void *alloc(Parser *p, size_t n) { // lives as long as the parse
    n = (n + 15) & ~(size_t)15;
    if (!p->mem || p->mem->used + n > 1 << 16) {
        Chunk *c = mem(p->th, NULL, sizeof(Chunk) + (n > 1 << 16 ? n : 1 << 16) + 16);
        *c = (Chunk){p->mem, 0};
        p->mem = c;
    }
    void *r = p->mem->data + p->mem->used;
    p->mem->used += n;
    return memset(r, 0, n);
}

static bool is_name(char c) { return ((c | 32) >= 'a' && (c | 32) <= 'z') || c == '_' || (u8)c >= 128; }
static bool is_digit(char c) { return c >= '0' && c <= '9'; }

static void next(Parser *p) {
    const char *s = p->pos, *end = p->end;
    p->nl = false;
    if (!p->code) { // text up to <?
        const char *t = s;
        while (t < end && !(t[0] == '<' && t + 1 < end && t[1] == '?')) t++;
        p->tok = T_HTML; p->at = s; p->len = (u32)(t - s); p->tline = p->line; p->nl = true;
        for (const char *q = s; q < t; q++) p->line += *q == '\n';
        p->pos = t;
        if (t < end) { p->code = true; p->pos += 2; }
        else if (s == t) p->tok = T_END;
        return;
    }
    for (;; s++) { // spaces and comments
        if (s < end && *s == '\n') { p->line++; p->nl = true; }
        else if (s < end && (*s == ' ' || *s == '\t' || *s == '\r')) continue;
        else if (s < end && (*s == '#' || (*s == '/' && s + 1 < end && s[1] == '/'))) {
            while (s + 1 < end && s[1] != '\n' && !(s[1] == '?' && s + 2 < end && s[2] == '>')) s++;
        } else if (end - s > 1 && s[0] == '/' && s[1] == '*') {
            for (s += 2; s + 1 < end && !(s[0] == '*' && s[1] == '/'); s++) if (*s == '\n') { p->line++; p->nl = true; }
            s++;
        } else break;
    }
    p->at = s; p->tline = p->line;
    if (s >= end) { p->tok = T_END; p->len = 0; p->pos = end; return; }
    char c = *s;
    if (c == '?' && s + 1 < end && s[1] == '>') { // a newline right after ?> is not printed
        s += 2;
        if (s < end && *s == '\r') s++;
        if (s < end && *s == '\n') { s++; p->line++; }
        p->pos = s; p->code = false;
        next(p);
        return;
    }
    if (is_name(c) || (c == '$' && s + 1 < end && is_name(s[1]))) {
        p->tok = c == '$' ? T_VAR : T_NAME;
        if (c == '$') p->at = ++s;
        while (s < end && (is_name(*s) || is_digit(*s))) s++;
        p->len = (u32)(s - p->at); p->pos = s;
        return;
    }
    if (is_digit(c) || (c == '.' && s + 1 < end && is_digit(s[1]))) {
        char buf[64]; u32 n = 0;
        char kind = c == '0' && s + 1 < end ? s[1] | 32 : 0;
        if (kind == 'b' || kind == 'o') {
            u64 v = 0; u32 bits = kind == 'b' ? 1 : 3;
            for (s += 2; s < end && (*s == '_' || (*s >= '0' && *s < '0' + (1 << bits))); s++) if (*s != '_') { if (v >> (64 - bits)) break; v = v << bits | (u32)(*s - '0'); n++; }
            if (!n || (s < end && (is_name(*s) || is_digit(*s)))) fail(p, p->line, "invalid number");
            p->lit = INT((i64)v); p->tok = T_LIT; p->len = (u32)(s - p->at); p->pos = s;
            return;
        }
        bool hex = kind == 'x', flt = false;
        for (; s < end && n < 63; s++) {
            bool exp = !hex && n && (buf[n - 1] | 32) == 'e' && (*s == '+' || *s == '-');
            if (*s == '_') continue;
            if (!hex && *s == '.' && (flt || s + 1 >= end || !is_digit(s[1]))) break;
            if (!(is_digit(*s) || exp || (!hex && (*s == '.' || (*s | 32) == 'e')) ||
                  (hex && (n == 1 || ((*s | 32) >= 'a' && (*s | 32) <= 'f'))))) break;
            flt |= !hex && !is_digit(*s);
            buf[n++] = *s;
        }
        buf[n] = 0;
        if (n == 63 || (s < end && is_name(*s))) fail(p, p->line, "invalid number");
        if (n > 1 && !hex && !flt && *buf == '0') fail(p, p->line, "in base 8 numbers begin with 0o: 0o%s", buf + 1);
        Str *t = str_new(p->th, buf, n);
        bool ok = hex ? n > 2 : str_num(t, &p->lit) == 2;
        drop(p->th, STR(t));
        if (!ok) fail(p, p->line, "invalid number");
        if (hex) p->lit = INT((i64)strtoull(buf, NULL, 16));
        p->tok = T_LIT; p->len = (u32)(s - p->at); p->pos = s;
        return;
    }
    if (c == '"' || c == '\'') { p->tok = T_QUOTE; p->len = 1; p->pos = s + 1; return; }
    if (end - s > 3 && !memcmp(s, "<<<", 3)) { p->tok = T_QUOTE; p->len = 3; p->pos = s + 3; return; }
    static const char *const ops[] = {"===", "!==", "<=>", "**=", ("?" "?="), "...", "<<=", ">>=", "~/=", "~/", "==", "!=", "<=", ">=", "&&", "||",
        "??", "=>", "++", "--", "+=", "-=", "*=", "/=", "~=", "%=", "**", "<<", ">>", "&=", "|=", "^="};
    p->tok = c; p->len = 1;
    for (u32 i = 0; i < sizeof ops / sizeof *ops; i++) {
        size_t n = strlen(ops[i]);
        if ((size_t)(end - s) < n || memcmp(s, ops[i], n)) continue;
        p->tok = 0; p->len = (u32)n;
        for (u32 j = 0; j < n; j++) p->tok = p->tok << 8 | ops[i][j];
        break;
    }
    p->pos = s + p->len;
}

// --------------------------------------------------------------------------------------- parser

static bool is(Parser *p, const char *word) { return p->tok == T_NAME && p->len == strlen(word) && !memcmp(p->at, word, p->len); }
static bool eat(Parser *p, int tok) { if (p->tok != tok) return false; next(p); return true; }
static bool eat_word(Parser *p, const char *word) { if (!is(p, word)) return false; next(p); return true; }
static _Noreturn void unexpected(Parser *p, const char *wanted) {
    if (p->tok == T_END) fail(p, p->tline, "expected %s, found the end of the file", wanted);
    fail(p, p->tline, "expected %s, found '%.*s'", wanted, (int)(p->len > 30 ? 30 : p->len), p->at);
}
static void expect(Parser *p, int tok) {
    char s[4] = {0};
    for (int i = 0, t = tok; t; t >>= 8) { memmove(s + 1, s, i++); s[0] = (char)t; }
    if (!eat(p, tok)) unexpected(p, s);
}
static Node *node(Parser *p, int kind, Node *a, Node *b) {
    Node *n = alloc(p, sizeof *n);
    n->kind = (u8)kind; n->line = p->tline; n->a = a; n->b = b;
    return n;
}
static Node *literal(Parser *p, Value v) { // takes ownership of v
    if (v.t == T_STR) { GROW(p->th, p->texts, p->ntexts); p->texts[p->ntexts++] = v.s; }
    Node *n = node(p, N_LIT, NULL, NULL);
    n->v = v;
    return n;
}

static int local_find(Scope *s, const char *name, u32 len) {
    for (u32 i = 0; i < s->nvars; i++) if (strlen(s->vars[i].name) == len && !memcmp(s->vars[i].name, name, len)) return (int)i;
    return -1;
}
static int local(Parser *p, const char *name, u32 len) {
    Scope *s = p->scope;
    int i = local_find(s, name, len);
    if (i >= 0) return i;
    if (s->nvars >= 30000) fail(p, p->tline, "too many variables");
    char *copy = alloc(p, len + 1);
    memcpy(copy, name, len);
    u32 size = s->nvars * sizeof *s->vars;
    if (!(s->nvars & (s->nvars - 1))) s->vars = memcpy(alloc(p, size * 2 + sizeof *s->vars), s->vars ? (void *)s->vars : "", size); // doubles at every power of two
    s->vars[s->nvars].name = copy;
    s->vars[s->nvars].line = p->tline;
    return (int)s->nvars++;
}
static Node *var_node(Parser *p, const char *name, u32 len) { // a local, or a state of the file if no scope around has it
    Node *n = node(p, N_VAR, NULL, NULL);
    bool seen = false;
    for (Scope *s = p->scope; s && !seen; s = s->up) seen = local_find(s, name, len) >= 0;
    if (!seen) {
        char *key = alloc(p, len + 2);
        key[0] = '$';
        memcpy(key + 1, name, len);
        Value *v = names_get(p->unit->names, key);
        if (!v) v = names_get(p->th->vm->root, key);
        if (v) { n->kind = N_STATE; n->op = (int)v->i; return n; }
    }
    n->op = local(p, name, len);

    return n;
}
static Node *variable(Parser *p) {
    if (p->tok != T_VAR) unexpected(p, "a variable");
    Node *n = var_node(p, p->at, p->len);
    next(p);
    return n;
}
static Node *root(Node *n) { while (n->kind == N_IDX) n = n->a; return n; }
static void lvalue(Parser *p, Node *n) { // checks that it can be assigned and marks the variable
    if (n->kind == N_ARR) {
        for (Node *i = n->a; i; i = i->next) lvalue(p, i->b);
        return;
    }
    Node *all = n;
    n = root(n);
    if (n->kind == N_STATE || (n->kind == N_CALL && n != all)) return; // f().x = 1: f gives a thing of C, or it was for nothing
    if (n->kind != N_VAR) fail(p, n->line, "this expression cannot be assigned");
    p->scope->vars[n->op].assigned = true;
    if (n->op == 0) p->scope->writes = true;
}
static Node *expr(Parser *p, int min);
static Node *block(Parser *p);
static Node *statement(Parser *p);

// ---- names, types and layouts

static char *word(Parser *p, const char *wanted) {
    if (p->tok != T_NAME) unexpected(p, wanted);
    char *s = alloc(p, p->len + 1);
    memcpy(s, p->at, p->len);
    next(p);
    return s;
}
static Str *intern(Th *th, Str *s) { // one copy of each text: named() finds keys by address. Takes and gives a reference
    if (th->vm->words.t != T_ARR) { th->vm->words = ARR(arr_new(th)); arr_tohash(th, th->vm->words.a); }
    i64 hash = str_hash(s);
    arr_slot(th, th->vm->words.a, hash, s);
    Str *one = hash_at(th->vm->words.a, hash, s)->k;
    rc_up(&one->rc);
    drop(th, STR(s));
    return one;
}
static Type *as_type(Value *v) { return v && v->t == T_INT ? (Type *)(intptr_t)v->i : NULL; }
static Value *find(Parser *p, const char *name) { // A.B.c, from the names of the file or from those that every file sees
    Type *in = NULL;
    for (;;) {
        size_t n = strcspn(name, ".");
        char *part = alloc(p, n + 1);
        memcpy(part, name, n);
        Value *v = in ? names_get(in, part) : names_get(p->unit->names, part);
        if (!v && !in) v = names_get(p->th->vm->root, part);
        if (v && !name[n]) return v;
        Type *t = as_type(v);
        if (!t) return in ? NULL : (v = names_get(p->th->vm->root, name)) ? v : std_get(p->th, name); // XPath.quote is one name of the library
        in = t;
        name += n + 1;
    }
}
static Type *type_named(Parser *p, const char *name, Type *in, u32 line) { // creates it if in is null and it does not exist
    Value *v = in ? names_get(in, name) : find(p, name);
    if (v && !as_type(v)) fail(p, line, "%s is a function, not a type", name);
    if (v) return as_type(v);
    if (in) fail(p, line, "%s has no type %s", in->name, name);
    Type *t = type_new(p->th, strcpy(keep(p->th, strlen(name) + 1), name), K_TYPE);
    t->line = line;
    arr_put(p->th, writable(p->th, &p->unit->names->names), name, TYPE(t));
    return t;
}
static bool ahead(Parser *p, char c);
static Ctype *array_of(Parser *p, Ctype *of, i64 n) {
    Th *th = p->th;
    for (u32 i = 0; i < th->vm->ntypes; i++) {
        Ctype *c = th->vm->types[i]->ct;
        if (c && c->kind == C_ARRAY && c->of == of && c->n == n && th->vm->types[i]->kind == K_MEMORY) return c;
    }
    if (n <= 0 || n * of->size > INT32_MAX) fail(p, p->tline, "invalid array size");
    char *name = keep(th, strlen(of->name) + 24);
    sprintf(name, "%s[%lld]", of->name, (long long)n);
    Type *t = type_new(th, name, K_MEMORY);
    t->known = true;
    t->ct = keep(th, sizeof(Ctype));
    *t->ct = (Ctype){.name = name, .shape = t->id + 1, .kind = C_ARRAY, .size = (u32)n * of->size, .align = of->align, .any = of->any, .n = (u32)n, .of = of, .type = t};
    return t->ct;
}
static Value c_value(Parser *p, int min);
static Ctype *dimensions(Parser *p, Ctype *t) { // [2][3]
    u32 n = 0; i64 d[8];
    if (p->header && ahead(p, ']')) return t; // [] is for whoever called
    while (p->tok == '[' && !(p->nl && !p->depth)) {
        next(p);
        if (n == 8 || (!p->header && (p->tok != T_LIT || p->lit.t != T_INT))) unexpected(p, "a size");
        d[n++] = c_value(p, 0).i;
        expect(p, ']');
    }
    if (n && !t->size) unexpected(p, "elements with a known layout");
    while (n) t = array_of(p, t, d[--n]);
    return t;
}
static Type *type_name(Parser *p) { // Name, File.Name, Name[10]
    u32 line = p->tline;
    Type *t = type_named(p, word(p, "a type"), NULL, line);
    while (eat(p, '.')) t = type_named(p, word(p, "a type"), t, line);
    if (t->kind == K_FILE) fail(p, line, "%s is a file, not a type", t->name);
    if (p->tok == '[' && !(p->nl && !p->depth)) {
        if (!t->ct) fail(p, line, "%s has no layout here: its memdef must come first", t->name);
        t = dimensions(p, t->ct)->type;
    }
    if (t->ct && t->ct->kind != C_STRUCT && t->ct->kind != C_ARRAY && !p->ctype) fail(p, line, "%s is not a layout with fields", t->name);
    return t;
}
static Ctype *c_tagged(Parser *p);
static Ctype *layout(Parser *p, const char *name, bool joined);
static Ctype *basic_type(const char *name) {
    static Ctype basic[] = {
#define C_INT(type) (C_I8 + 2 * __builtin_ctz(sizeof(type)))
#define C_UINT(type) (C_U8 + 2 * __builtin_ctz(sizeof(type)))
#define T(name, kind, type) {name, kind, sizeof(type), _Alignof(type)},
#define C(name, kind, type) T(name, kind(type), type)
        C("int8_t", C_INT, int8_t) C("int16_t", C_INT, int16_t) C("int32_t", C_INT, int32_t) C("int64_t", C_INT, i64)
        C("uint8_t", C_UINT, u8) C("uint16_t", C_UINT, u16) C("uint32_t", C_UINT, u32) C("uint64_t", C_UINT, u64)
        C("size_t", C_UINT, size_t) C("intptr_t", C_INT, intptr_t) C("uintptr_t", C_UINT, uintptr_t)
        C("ptrdiff_t", C_INT, ptrdiff_t) C("ssize_t", C_INT, ptrdiff_t) {"void", C_VOID, 0, 1},
        {"wchar_t", (wchar_t)-1 < 0 ? C_INT(wchar_t) : C_UINT(wchar_t), sizeof(wchar_t), _Alignof(wchar_t)},
        T("float", C_F32, float) T("double", C_F64, double) T("bool", C_BOOL, bool) T("_Bool", C_BOOL, bool)
        C("signed char", C_INT, char) C("short", C_INT, short) C("int", C_INT, int) C("long", C_INT, long) C("long long", C_INT, long long)
        C("unsigned char", C_UINT, char) C("unsigned short", C_UINT, short) C("unsigned int", C_UINT, int)
        C("unsigned long", C_UINT, long) C("unsigned long long", C_UINT, long long)
        {"char", C_I8, 1, 1, .text = true}, {"any", C_ANY, sizeof(Value), _Alignof(Value), true},
#undef T
#undef C
    };
    for (u32 i = 0; i < sizeof basic / sizeof *basic; i++) if (!strcmp(basic[i].name, name)) return basic + i;
    return NULL;
}
static Ctype *ctype(Parser *p) { // the type at the start of a C declaration
    p->fixed = false;
    while (is(p, "const") || is(p, "volatile")) { p->fixed |= is(p, "const"); next(p); }
    if (p->header && (is(p, "struct") || is(p, "union") || is(p, "enum"))) {
        bool fixed = p->fixed;
        Ctype *t = c_tagged(p);
        p->fixed = eat_word(p, "const") || fixed;
        return t;
    }
    if (is(p, "struct") || is(p, "union")) {
        bool joined = is(p, "union");
        next(p);
        if (p->tok == '{') return layout(p, joined ? "union" : "struct", joined);
    }
    int sign = 0, longs = 0, sh = 0, words = 0;
    bool ch = false;
    for (;; words++) {
        if (eat_word(p, "unsigned")) sign = 1; else if (eat_word(p, "signed")) sign = -1;
        else if (eat_word(p, "long")) longs++; else if (eat_word(p, "short")) sh = 1;
        else if (!ch && eat_word(p, "char")) ch = true; else if (eat_word(p, "const")) p->fixed = true; else if (!eat_word(p, "int")) break;
    }
    if (words && is(p, "double")) fail(p, p->tline, "long double is not supported");
    char name[32] = "";
    if (words) {
        if (ch && !sign) strcpy(name, "char");
        else snprintf(name, sizeof name, "%s%s", sign == 1 ? "unsigned " : ch ? "signed " : "",
                      ch ? "char" : sh ? "short" : longs > 1 ? "long long" : longs ? "long" : "int");
    } else if (p->tok == T_NAME && p->len < sizeof name) memcpy(name, p->at, p->len);
    Ctype *b = basic_type(name);
    if (b) { if (!words) next(p); p->fixed |= eat_word(p, "const"); return b; }
    u32 line = p->tline;
    if (p->header) {
        const char *of = word(p, "a type");
        Type *t = as_type(names_get(p->unit->names, of));
        if (!t || !t->ct) fail(p, line, "%s is not a known type", of);
        p->fixed |= eat_word(p, "const");
        return t->ct;
    }
    p->ctype = true;
    Type *t = type_name(p);
    p->ctype = false;
    if (!t->ct) fail(p, line, "%s has no layout here: its memdef must come first", t->name);
    return t->ct;
}
static Ctype *pointer_to(Parser *p, Ctype *of, bool fixed) {
    Ctype *t = keep(p->th, sizeof *t);
    *t = (Ctype){.name = "pointer", .kind = C_U64, .size = sizeof(void *), .align = _Alignof(void *), .of = of, .fixed = fixed};
    return t;
}
static Csig *signature(Parser *p, Ctype *ret);
static Ctype *c_function(Parser *p, Ctype *ret) { // from the open parenthesis. One that makes no sense can stay, but no function can be given to it
    const char *from = p->at;
    int depth = p->depth;
    jmp_buf up;
    Ctype *t = keep(p->th, sizeof *t);
    *t = (Ctype){.name = "function", .kind = C_VOID};
    if (p->tok != '(') unexpected(p, "(");
    memcpy(up, p->fail, sizeof up);
    if (!setjmp(p->fail)) { t->sig = signature(p, ret); memcpy(p->fail, up, sizeof up); return t; }
    memcpy(p->fail, up, sizeof up);
    p->pos = from; p->depth = depth; next(p);
    do { depth += (p->tok == '(') - (p->tok == ')'); if (p->tok == T_END) unexpected(p, ")"); next(p); } while (depth > p->depth);
    return t;
}
static Ctype *declarator(Parser *p, Ctype *t, Str **name) { // *name[3], or a pointer to function
    bool fixed = p->fixed;
    while (p->tok == '*' || p->tok == C2('*', '*')) {
        t = pointer_to(p, t, fixed);
        if (p->tok != '*') t = pointer_to(p, t, false);
        next(p);
        fixed = eat_word(p, "const");
    }
    bool function = p->tok == '(' && ahead(p, '*');
    if (function) { next(p); next(p); eat_word(p, "const"); }
    if (p->tok == T_NAME) { *name = intern(p->th, str_new(p->th, p->at, p->len)); drop(p->th, STR(*name)); next(p); } // words owns it
    if (!function) return dimensions(p, t);
    expect(p, ')');
    return pointer_to(p, c_function(p, t), true);
}
static Ctype *layout(Parser *p, const char *name, bool joined) { // { fields }, of a struct or of a union
    enum { MAX = 1000 };
    Ctype *c = keep(p->th, sizeof *c);
    Field *f = alloc(p, MAX * sizeof *f);
    u32 n = 0; size_t size = 0;
    *c = (Ctype){.name = name, .kind = C_STRUCT, .align = 1};
    expect(p, '{');
    while (!eat(p, '}')) {
        Ctype *base = ctype(p);
        bool fixed = p->fixed;
        do {
            Str *field = NULL;
            p->fixed = fixed;
            Ctype *t = declarator(p, base, &field);
            u32 align = p->pack && (u32)p->pack < t->align ? (u32)p->pack : t->align;
            size_t off = joined ? 0 : (size + align - 1) & ~(size_t)(align - 1);
            if (!field && t->kind != C_STRUCT) unexpected(p, "a field name");
            if (t->kind == C_VOID) fail(p, p->tline, "field %s has no layout", field->s);
            if (joined && t->any) fail(p, p->tline, "a union cannot hold ph values");
            u32 from = n, add = field ? 1 : t->n; // without a name its fields enter this layout
            if (n + add > MAX) fail(p, p->tline, "too many fields");
            for (u32 i = 0; i < add; i++) f[n++] = field ? (Field){field, t, (u32)off} : (Field){t->f[i].name, t->f[i].t, (u32)off + t->f[i].off};
            for (u32 i = from; i < n; i++) for (u32 j = 0; j < from; j++) if (f[i].name == f[j].name) fail(p, p->tline, "field %s is repeated", f[i].name->s);
            if (off + t->size > size) size = off + t->size;
            if (size > INT32_MAX / 2) fail(p, p->tline, "layout too large");
            if (align > c->align) c->align = align;
            c->any |= t->any;
        } while (eat(p, ','));
        expect(p, ';');
    }
    if (!n) fail(p, p->tline, "a layout needs at least one field");
    c->size = (u32)((size + c->align - 1) & ~(size_t)(c->align - 1));
    c->n = n;
    c->f = memcpy(keep(p->th, n * sizeof *f), f, n * sizeof *f);
    c->type = type_new(p->th, name, K_MEMORY);
    c->type->ct = c; c->type->known = true; c->shape = c->type->id + 1;
    return c;
}
static void definition(Parser *p, bool memory) { // memdef Name { ... }, typedef Name = Memory: A, B
    u32 line = p->tline;
    Type *t = type_named(p, word(p, "a name"), NULL, line);
    if (memory) {
        if (t->known) fail(p, line, "%s already exists", t->name);
        t->ct = layout(p, t->name, false);
        t->ct->type->kind = K_TYPE; // only a step towards t
        t->kind = K_MEMORY; t->known = true;
        t->ct->type = t;
        return;
    }
    if (t->kind != K_TYPE) fail(p, line, "%s is not a typedef", t->name);
    t->known = true;
    if (eat(p, '=')) {
        Type *m = type_name(p);
        if (!m->ct) fail(p, line, "%s has no layout here: its memdef must come first", m->name);
        if (t->ct && !same_layout(t->ct, m->ct)) fail(p, line, "%s already has another layout", t->name);
        if (!t->ct) { t->ct = keep(p->th, sizeof(Ctype)); *t->ct = *m->ct; t->ct->type = t; t->ct->name = t->name; }
    }
    if (eat(p, ':')) do {
        Type *a = type_name(p);
        if (a->kind != K_TYPE) fail(p, line, "%s has no methods: use = for the memory", a->name);
        if (type_is(a, t, 0)) fail(p, line, "%s would contain itself", t->name);
        a->known = true;
        GROW(p->th, t->list, t->nlist);
        t->list[t->nlist++] = a;
    } while (eat(p, ','));
}

// ---- C headers. They only describe: layouts, constants, signatures. The preprocessor turns the header and what it
// includes into one text, then the declarations are read one at a time; one we do not understand is skipped, and using
// what it defines is an error. System headers are not needed: a missing <file> is ignored, the usual types are built in.

typedef struct { char *s; size_t n, cap; } Buf; // in the memory of the parser
typedef struct { const char *body, *end; int n; const char **param; bool more, busy; } Macro; // n: parameters, -1: no parentheses
typedef struct { Parser *p; Value macros, once; Buf text, out; int depth; } Cpp; // text: not expanded yet

static void put_buf(Parser *p, Buf *b, const char *s, size_t n) {
    if (b->n + n + 1 > b->cap) {
        char *old = b->s;
        b->s = alloc(p, b->cap = (b->n + n) * 2 + 64);
        if (b->n) memcpy(b->s, old, b->n);
    }
    memcpy(b->s + b->n, s, n);
    b->n += n;
}
static const char *c_token(const char *s, const char *e) { // the end of the token at s
    const char *q = s;
    if (s >= e) return e;
    if (is_name(*s)) { while (q < e && (is_name(*q) || is_digit(*q))) q++; return q; }
    if (is_digit(*s) || (*s == '.' && s + 1 < e && is_digit(s[1]))) {
        while (q < e && (is_name(*q) || is_digit(*q) || *q == '.' || ((*q == '+' || *q == '-') && strchr("eEpP", q[-1]) && (s[1] | 32) != 'x'))) q++;
        return q;
    }
    if (*s == '"' || *s == '\'') { for (q++; q < e && *q != *s; q++) if (*q == '\\' && q + 1 < e) q++; return q < e ? q + 1 : e; }
    if (*s == ' ' || *s == '\t') { while (q < e && (*q == ' ' || *q == '\t')) q++; return q; }
    return s + (*s == '#' && s + 1 < e && s[1] == '#' ? 2 : 1);
}
static const char *c_skip(const char *s, const char *e) { while (s < e && (*s == ' ' || *s == '\t' || *s == '\n' || *s == '\r')) s++; return s; }
static const char *c_group(const char *s, const char *e) { // s: an open parenthesis; after the one that closes it
    int depth = 0;
    while (s < e) { depth += (*s == '(') - (*s == ')'); s = c_token(s, e); if (!depth) break; }
    return s;
}
static char *c_copy(Parser *p, const char *s, const char *e) { return memcpy(alloc(p, (size_t)(e - s) + 1), s, (size_t)(e - s)); }
static int c_char(const char **s) { // one character of a literal
    const char *q = *s;
    int c = (u8)*q++;
    if (c == '\\') {
        static const char from[] = "ntrabfv", to[] = "\n\t\r\a\b\f\v";
        const char *at = strchr(from, c = (u8)*q++);
        if (at) c = to[at - from];
        else if (c == 'x') c = (int)strtoul(q, (char **)&q, 16);
        else if (is_digit((char)c)) for (c -= '0'; is_digit(*q); q++) c = c * 8 + *q - '0';
    }
    *s = q;
    return c;
}
static void define_macro(Cpp *c, const char *s, const char *e) { // after #define
    const char *name = s = c_skip(s, e);
    s = c_token(s, e);
    if (s == name) return;
    char *key = c_copy(c->p, name, s);
    Macro *m = alloc(c->p, sizeof *m);
    m->n = -1;
    if (s < e && *s == '(') {
        m->param = alloc(c->p, 32 * sizeof *m->param);
        for (m->n = 0, s = c_skip(s + 1, e); s < e && *s != ')'; s = c_skip(s, e)) {
            const char *q = c_token(s, e);
            if (*s == '.') { m->more = true; m->param[m->n++] = "__VA_ARGS__"; while (q < e && *q == '.') q++; }
            else if (is_name(*s) && m->n < 31) m->param[m->n++] = c_copy(c->p, s, q);
            s = q;
        }
        if (s < e) s++;
    }
    s = c_skip(s, e);
    while (e > s && (u8)e[-1] <= ' ') e--;
    m->body = c_copy(c->p, s, e); m->end = m->body + (e - s);
    arr_put(c->p->th, writable(c->p->th, &c->macros), key, TYPE(m));
}
static void expand(Cpp *c, const char *s, const char *e, Buf *o, bool test); // test: in an #if, where defined(X) counts
static void substitute(Cpp *c, Macro *m, const char **arg, int n, Buf *o) { // arg[2i], arg[2i+1]: from, to
    bool paste = false;
    for (const char *s = m->body, *e = m->end, *t; s < e; s = t) {
        t = c_token(s, e);
        if (s[0] == '#' && t == s + 2) { while (o->n && o->s[o->n - 1] == ' ') o->n--; paste = true; t = c_skip(t, e); continue; }
        bool quote = *s == '#';
        const char *w = quote ? c_skip(t, e) : s, *we = quote && w < e ? c_token(w, e) : t, *after = c_skip(we, e);
        int k = -1;
        if (is_name(*w)) for (int i = 0; i < m->n; i++) if (strlen(m->param[i]) == (size_t)(we - w) && !memcmp(m->param[i], w, (size_t)(we - w))) k = i;
        if (k < 0) put_buf(c->p, o, s, (size_t)(t - s));
        else {
            const char *from = k < n ? arg[2 * k] : "", *to = k < n ? arg[2 * k + 1] : from;
            if (quote) { put_buf(c->p, o, "\"", 1); put_buf(c->p, o, from, (size_t)(to - from)); put_buf(c->p, o, "\"", 1); t = we; }
            else if (paste || (after + 1 < e && after[0] == '#' && after[1] == '#')) put_buf(c->p, o, from, (size_t)(to - from));
            else expand(c, from, to, o, false);
        }
        paste = false;
    }
}
static void expand(Cpp *c, const char *s, const char *e, Buf *o, bool test) {
    Parser *p = c->p;
    if (++c->depth > 200) fail(p, p->line, "macros too deep");
    for (const char *t; s < e; s = t) {
        t = c_token(s, e);
        if (is_name(*s)) {
            char *name = c_copy(p, s, t);
            const char *q = c_skip(t, e);
            bool call = q < e && *q == '(';
            if (test && !strcmp(name, "defined")) {
                if (call) q = c_skip(q + 1, e);
                t = c_token(q, e);
                put_buf(p, o, arr_get(c->macros.a, c_copy(p, q, t)) ? "1" : "0", 1);
                if (call) { t = c_skip(t, e); t += t < e; }
                continue;
            }
            if (test && !strncmp(name, "__has_", 6)) { put_buf(p, o, "0", 1); if (call) t = c_group(q, e); continue; }
            if (call && (!strcmp(name, "__attribute__") || !strcmp(name, "__declspec") || !strncmp(name, "__asm", 5))) {
                t = c_group(q, e); // most say nothing about layouts; those that do make the declaration unreadable, never wrong
                char *what = c_copy(p, q, t);
                if (strstr(what, "packed") || strstr(what, "align(") || (strstr(what, "aligned") && !strstr(what, "assume"))) put_buf(p, o, " __odd ", 7);
                continue;
            }
            Value *v = arr_get(c->macros.a, name);
            Macro *m = v ? (Macro *)(intptr_t)v->i : NULL;
            if (!m || m->busy || (m->n >= 0 && !call)) { put_buf(p, o, s, (size_t)(t - s)); continue; }
            const char *from = m->body, *to = m->end;
            if (m->n >= 0) {
                const char *arg[66], *a = q + 1;
                int n = 0, depth = 0;
                t = c_group(q, e);
                for (const char *x = a; x < t; x = c_token(x, t)) {
                    bool last = x == t - 1;
                    if (last || (*x == ',' && !depth && n < 31 && !(m->more && n == m->n - 1))) { arg[2 * n] = c_skip(a, x); arg[2 * n++ + 1] = x; a = x + 1; }
                    if (last) break;
                    depth += (*x == '(') - (*x == ')');
                }
                Buf r = {0};
                substitute(c, m, arg, n, &r);
                from = r.s; to = r.s + r.n;
            }
            m->busy = true;
            put_buf(p, o, " ", 1); expand(c, from, to, o, test); put_buf(p, o, " ", 1);
            m->busy = false;
        } else if (is_digit(*s) || (*s == '.' && t > s + 1)) { // without suffixes, in decimal
            char *n = c_copy(p, s, t), b[40];
            bool hex = (n[1] | 32) == 'x', flt = !hex && strpbrk(n, ".eE");
            size_t len = strlen(n);
            while (len > 1 && strchr(flt ? "fFlL" : "uUlL", n[len - 1])) n[--len] = 0;
            if (flt) len = (size_t)snprintf(b, sizeof b, "%.17g%s", strtod(n, NULL), "");
            else { u64 x = strtoull(n, NULL, 0); len = (size_t)snprintf(b, sizeof b, x >> 63 ? "0x%llx" : "%llu", (unsigned long long)x); }
            if (flt && !strpbrk(b, ".en")) len += (size_t)snprintf(b + len, sizeof b - len, ".0");
            put_buf(p, o, b, len);
        } else if (*s == '\'') {
            char b[16];
            const char *q = c_copy(p, s + 1, t);
            put_buf(p, o, b, (size_t)snprintf(b, sizeof b, "%d", c_char(&q)));
        } else put_buf(p, o, s, (size_t)(t - s));
    }
    c->depth--;
}

// Constant expressions: enum values, sizes of arrays, #if, #define. Integers of 64 bits, or doubles.
static Value c_value(Parser *p, int min);
static bool c_type_here(Parser *p) {
    static const char *const words[] = {"const", "struct", "union", "enum", "unsigned", "signed"};
    for (u32 i = 0; i < sizeof words / sizeof *words; i++) if (is(p, words[i])) return true;
    if (p->tok != T_NAME) return false;
    const char *name = c_copy(p, p->at, p->at + p->len);
    return basic_type(name) || as_type(names_get(p->unit->names, name));
}
static char *c_key(Parser *p, const char *name) { char *key = alloc(p, strlen(name) + 2); *key = '#'; strcpy(key + 1, name); return key; } // of a constant
static Value c_unary(Parser *p) {
    Value v;
    if (p->tok == T_LIT) { v = p->lit; next(p); return v; }
    if (eat(p, '-')) { v = c_unary(p); return v.t == T_FLT ? FLT(-v.d) : INT((i64)(0 - (u64)v.i)); }
    if (eat(p, '+')) return c_unary(p);
    if (eat(p, '~')) return INT(~c_unary(p).i);
    if (eat(p, '!')) { v = c_unary(p); return INT(v.t == T_FLT ? !v.d : !v.i); }
    bool size = eat_word(p, "sizeof");
    if (eat(p, '(')) {
        if (!c_type_here(p)) { v = c_value(p, 0); expect(p, ')'); if (size) unexpected(p, "a type"); return v; }
        Str *name = NULL;
        Ctype *t = declarator(p, ctype(p), &name);
        expect(p, ')');
        if (size) { if (!t->size) unexpected(p, "a known type"); return INT(t->size); }
        v = c_unary(p);
        if (t->kind >= C_ANY) unexpected(p, "a number");
        if (t->kind >= C_F32) return FLT(number(&v));
        i64 i = v.t == T_FLT ? (i64)v.d : v.i;
        return t->of || t->kind == C_U64 ? INT(i) : c_get((u8 *)&i, t->kind);
    }
    if (p->tok != T_NAME || size) unexpected(p, "a constant");
    char *name = word(p, "a constant");
    Value *c = names_get(p->unit->names, c_key(p, name));
    if (c && c->t != T_STR) return *c;
    if (p->header != 2) fail(p, p->tline, "%s is not a constant", name);
    return INT(0); // in an #if
}
static bool compute(Th *th, int op, Value *v, Value *a, Value *b) { // *v = a op b, by the operation the program would run. False: it is an error
    Ins *pc = NULL;
    int e = 1;
    switch (op) {
#define F(name) case O_##name: e = op_##name(th, th->r, pc, v, a, b); break;
    F(ADD) F(SUB) F(MUL) F(DIV) F(IDIV) F(MOD) F(POW) F(AND) F(OR) F(XOR) F(SHL) F(SHR) F(CONCAT)
    F(EQ) F(NE) F(ID) F(NID) F(LT) F(LE) F(GT) F(GE) F(CMP)
#undef F
    }
    if (!e) return true;
    set(th, v, NIL);
    set(th, &th->err, NIL);
    return false;
}
static Value c_value(Parser *p, int min) {
    static const struct { int tok; u8 prec, op; } ops[] = {{'?', 1, 0}, {C2('|', '|'), 2, 0}, {C2('&', '&'), 3, 0}, {'|', 4, O_OR}, {'^', 5, O_XOR}, {'&', 6, O_AND},
        {C2('=', '='), 7, O_EQ}, {C2('!', '='), 7, O_NE}, {'<', 8, O_LT}, {'>', 8, O_GT}, {C2('<', '='), 8, O_LE}, {C2('>', '='), 8, O_GE},
        {C2('<', '<'), 9, O_SHL}, {C2('>', '>'), 9, O_SHR}, {'+', 10, O_ADD}, {'-', 10, O_SUB}, {'*', 11, O_MUL}, {'/', 11, O_DIV}, {'%', 11, O_MOD}};
    Value a = c_unary(p);
    for (;;) {
        int tok = p->tok, prec = 0, op = 0;
        for (u32 i = 0; i < sizeof ops / sizeof *ops; i++) if (ops[i].tok == tok) prec = ops[i].prec, op = ops[i].op;
        if (!prec || prec <= min) return a;
        next(p);
        Value b = c_value(p, tok == '?' ? 0 : prec), v = NIL;
        if (tok == '?') { expect(p, ':'); Value c = c_value(p, 0); a = truth(&a) ? b : c; continue; }
        if (!op) v = INT(tok == C2('|', '|') ? truth(&a) || truth(&b) : truth(&a) && truth(&b));
        else if (!compute(p->th, op == O_DIV && a.t == T_INT && b.t == T_INT ? O_IDIV : op, &v, &a, &b) && p->header != 2) unexpected(p, "a constant"); // in an #if it is 0
        a = v.t == T_FLT ? v : INT(v.i);
    }
}
static void c_begin(Parser *p, const char *s, size_t n) { p->pos = s; p->end = s + n; p->line = 1; p->depth = 1; next(p); }

static void c_flush(Cpp *c) { if (c->text.n) expand(c, c->text.s, c->text.s + c->text.n, &c->out, false); c->text = (Buf){0}; }
static bool c_test(Cpp *c, const char *s, const char *e) {
    Buf b = {0};
    expand(c, s, e, &b, true);
    c_begin(c->p, b.s, b.n);
    c->p->header = 2;
    Value v = c_value(c->p, 0);
    c->p->header = 1;
    return v.t == T_FLT ? v.d != 0 : v.i != 0;
}
static char *file_read(const char *file, size_t *len);
#ifdef PH_AOT
static char *disk_read(const char *file, size_t *len); // there file_read has only what is inside
#endif
static const char *path_from(Th *th, const char *file, const char *path);
static char *c_open(Parser *p, const char *file, size_t *len) { // and remembers the file: an executable needs it inside
    Th *th = p->th;
    char *src = file_read(file, len);
    if (!src) return NULL;
    char *text = c_copy(p, src, src + *len);
    free(src);
    for (u32 i = 0; i < th->vm->nunits; i++) if (!strcmp(th->vm->units[i]->file, file)) return text;
    Unit *u = keep(th, sizeof *u);
    *u = (Unit){.file = file, .names = p->unit->names};
    WIDEN(th, th->vm->units, th->vm->nunits);
    th->vm->units[th->vm->nunits++] = u;
    return text;
}
static void c_file(Cpp *c, const char *file, const char *src, size_t len) {
    Parser *p = c->p;
    char *text = alloc(p, len + 1), *w = text;
    for (const char *s = src, *e = src + len, *t; s < e;) { // joined lines, no comments
        if (*s == '\\' && s + 1 < e && s[1] == '\n') s += 2;
        else if (*s == '\\' && s + 2 < e && s[1] == '\r' && s[2] == '\n') s += 3;
        else if (*s == '\r') s++;
        else if (*s == '/' && s + 1 < e && s[1] == '/') { while (s < e && *s != '\n') s += *s == '\\' && s + 1 < e ? 2 : 1; }
        else if (*s == '/' && s + 1 < e && s[1] == '*') { for (s += 2; s + 1 < e && !(s[0] == '*' && s[1] == '/'); s++) {} s += 2; *w++ = ' '; }
        else if (*s == '"' || *s == '\'') { for (t = c_token(s, e); s < t && *s != '\n';) *w++ = *s++; }
        else *w++ = *s++;
    }
    struct { bool on, done, outer; } cond[64] = {{true, true, true}};
    int d = 0;
    if (++c->depth > 60) fail(p, 1, "%s: too many nested files", file);
    for (const char *s = text, *e, *t; s < w; s = e + 1) {
        for (e = s; e < w && *e != '\n';) e++;
        const char *q = c_skip(s, e);
        if (q >= e || *q != '#') { if (cond[d].on) put_buf(p, &c->text, s, (size_t)(e + (e < w) - s)); continue; }
        q = c_skip(q + 1, e);
        if (q >= e) continue;
        t = c_token(q, e);
        const char *what = c_copy(p, q, t), *rest = c_skip(t, e);
        if (!strncmp(what, "if", 2)) {
            if (++d == 64) fail(p, 1, "%s: too many nested #if", file);
            bool outer = cond[d - 1].on, on = false;
            if (outer) {
                if (what[2]) on = !arr_get(c->macros.a, c_copy(p, rest, rest < e ? c_token(rest, e) : e)) == (what[2] == 'n');
                else on = c_test(c, rest, e);
            }
            cond[d].on = cond[d].done = on; cond[d].outer = outer;
        } else if (!strcmp(what, "elif") && d) { cond[d].on = cond[d].outer && !cond[d].done && c_test(c, rest, e); cond[d].done |= cond[d].on; }
        else if (!strcmp(what, "else") && d) { cond[d].on = cond[d].outer && !cond[d].done; cond[d].done = true; }
        else if (!strcmp(what, "endif") && d) d--;
        else if (!cond[d].on) continue;
        else if (!strcmp(what, "define")) { c_flush(c); define_macro(c, rest, e); }
        else if (!strcmp(what, "undef")) { c_flush(c); Value *m = arr_get(c->macros.a, c_copy(p, rest, c_token(rest, e))); if (m) { Str *k = str_new(p->th, rest, (u32)(c_token(rest, e) - rest)); arr_del(p->th, c->macros.a, str_hash(k), k); drop(p->th, STR(k)); } }
        else if (!strcmp(what, "pragma")) {
            if (!strncmp(rest, "once", 4)) arr_put(p->th, writable(p->th, &c->once), file, BOOL(1));
            if (!strncmp(rest, "pack", 4)) { put_buf(p, &c->text, "\n__", 3); put_buf(p, &c->text, rest, (size_t)(e - rest)); put_buf(p, &c->text, ";\n", 2); }
        } else if (!strcmp(what, "include")) {
            c_flush(c);
            Buf b = {0};
            const char *stop = e;
            if (rest < e && *rest != '<' && *rest != '"') { expand(c, rest, e, &b, false); rest = c_skip(b.s, stop = b.s + b.n); }
            const char *end = rest + 1;
            while (end < stop && *end != '"' && *end != '>') end++;
            if (end >= stop) continue;
            char *path = c_copy(p, rest + 1, end), *found = NULL;
            const char *from = file, *full = NULL;
            size_t n = 0;
            for (int up = 0; up < 6 && !found; up++) { // next to this file, then in the folders above
                found = c_open(p, full = path_from(p->th, from, path), &n);
                const char *slash = strrchr(from, '/');
                if (!slash) break;
                from = c_copy(p, from, slash);
            }
            if (found) { if (!arr_get(c->once.t == T_ARR ? c->once.a : NULL, full)) c_file(c, full, found, n); }
            else if (*rest == '"') fail(p, 1, "%s: cannot open \"%s\"", file, path);
        }
    }
    c->depth--;
}

static Type *tag(Parser *p, const char *name) { // struct Name, which may not have fields yet
    char *key = keep(p->th, strlen(name) + 8);
    sprintf(key, "struct %s", name);
    Value *v = names_get(p->unit->names, key);
    if (v) return as_type(v);
    Type *t = type_new(p->th, key, K_MEMORY);
    t->known = true;
    t->ct = keep(p->th, sizeof(Ctype));
    *t->ct = (Ctype){.name = key, .kind = C_VOID, .type = t};
    arr_put(p->th, writable(p->th, &p->unit->names->names), key, TYPE(t));
    return t;
}
static void c_constant(Parser *p, const char *name, Value v) {
    arr_put(p->th, writable(p->th, &p->unit->names->names), c_key(p, name), v);
}
static Ctype *c_tagged(Parser *p) { // after struct, union or enum: Name, { ... }, or both
    bool enums = is(p, "enum"), joined = is(p, "union");
    next(p);
    const char *name = p->tok == T_NAME ? word(p, "a name") : NULL;
    if (enums) {
        static Ctype type = {"enum", C_I32, 4, 4};
        i64 i = 0;
        if (eat(p, '{')) while (!eat(p, '}')) {
            const char *one = word(p, "a name");
            if (eat(p, '=')) i = c_value(p, 0).i;
            c_constant(p, one, INT(i++));
            if (p->tok != '}') expect(p, ',');
        }
        return &type;
    }
    Type *t = name ? tag(p, name) : NULL;
    if (p->tok != '{') { if (!t) unexpected(p, "{"); return t->ct; }
    Ctype *c = layout(p, name ? t->name : joined ? "union" : "struct", joined);
    if (!t) return c;
    *t->ct = *c;
    t->ct->type = t;
    return t->ct;
}
static Csig *signature(Parser *p, Ctype *ret) { // from the open parenthesis
    enum { MAX = 32 };
    Csig *c = keep(p->th, sizeof *c);
    Ctype *arg[MAX];
    c->ret = ret;
    expect(p, '(');
    while (p->tok != ')') {
        if (eat(p, C3('.', '.', '.'))) { c->more = true; break; }
        Str *name = NULL;
        Ctype *t = ctype(p);
        bool fixed = p->fixed;
        t = declarator(p, t, &name);
        if (p->tok == '(') t = pointer_to(p, c_function(p, t), false); // a function is passed as a pointer
        while (eat(p, '[')) { if (p->tok != ']') c_value(p, 0); expect(p, ']'); t = pointer_to(p, t, fixed); } // [] first
        if (t->kind == C_ARRAY) t = pointer_to(p, t->of, fixed);
        if (t->kind == C_VOID && p->tok == ')' && !c->n && !name) break;
        if (c->n == MAX) unexpected(p, ")");
        arg[c->n++] = t;
        if (!eat(p, ',')) break;
    }
    expect(p, ')');
    c->arg = memcpy(keep(p->th, (c->n + 1) * sizeof *arg), arg, c->n * sizeof *arg);
    c->easy = !c->more && c->n <= C_SLOTS && !ret->any && (ret->kind < C_ANY || ret->kind == C_VOID);
    c->text = ret->of && ret->kind == C_U64 && (ret->of->text || (ret->fixed && !strcmp(ret->of->name, "unsigned char")));
    for (u32 i = 0; i < c->n; i++) c->easy &= arg[i]->kind < C_ANY && !arg[i]->any;
    return c;
}
static Value c_native(Th *th, int n, Value *v) { (void)th; (void)n; (void)v; return NIL; } // never called: see c_call
static const char *c_after(const char *s, const char *end);
static void c_declaration(Parser *p) {
    Th *th = p->th;
    if (eat(p, ';')) return;
    if (eat_word(p, "__pack")) { // (push, n) (pop) (n) (); what is pushed is one level
        int now = p->pack;
        bool push = false;
        for (expect(p, '('), p->pack = 0; !eat(p, ')'); next(p)) {
            if (p->tok == T_END) unexpected(p, ")");
            if (is(p, "push")) { push = true; p->pack = now; } else if (is(p, "pop")) p->pack = p->pushed; else if (p->tok == T_LIT) p->pack = (int)p->lit.i;
        }
        if (push) p->pushed = now;
        return;
    }
    bool def = false;
    for (;;) if (eat_word(p, "typedef")) def = true; else if (!eat_word(p, "extern") && !eat_word(p, "static") && !eat_word(p, "inline")) break;
    Ctype *base = ctype(p);
    bool fixed = p->fixed;
    if (eat(p, ';')) return;
    do {
        Str *id = NULL;
        p->fixed = fixed;
        Ctype *t = declarator(p, base, &id);
        if (!id) unexpected(p, "a name");
        char *name = strcpy(keep(th, id->len + 1), id->s);
        Csig *c = p->tok == '(' ? signature(p, t) : NULL;
        if (p->tok != ';' && p->tok != ',' && !(c && !def && p->tok == '{')) unexpected(p, ";");
        if (c && !def) {
            Fn *f = fn_new(th, name, p->file);
            f->native = c_native; f->c = keep(th, sizeof(Cfn)); f->c->sig = c;
            define(th, p->unit->names, name, f);
            if (p->tok == '{') { p->pos = c_after(p->at, p->end); next(p); return; } // its body is for a compiler
        } else if (def) {
            if (c) { t = keep(th, sizeof *t); *t = (Ctype){.name = "function", .kind = C_VOID, .sig = c}; }
            Type *type = t->type;
            if (!type) { type = type_new(th, name, K_MEMORY); type->ct = t; type->known = true; }
            else if (!strncmp(type->name, "struct", 6) || !strcmp(type->name, "union")) type->name = t->name = name;
            arr_put(th, writable(th, &p->unit->names->names), name, TYPE(type));
        }
    } while (eat(p, ','));
    expect(p, ';');
}
static bool c_text(Cpp *c, const char *known, size_t n, const char *src, size_t len) {
    if (setjmp(c->p->fail)) return false;
    c_file(c, c->p->file, known, n);
    c_file(c, c->p->file, src, len);
    c_flush(c);
    return true;
}
static bool c_declarations(Parser *p, const char **at, const char *end) { // false: the one at *at makes no sense
    if (setjmp(p->fail)) return false;
    c_begin(p, *at, (size_t)(end - *at));
    while (p->tok != T_END) { *at = p->at; c_declaration(p); }
    return true;
}
static const char *c_after(const char *s, const char *end) { // the end of a declaration: ; or the body of a function
    s = c_skip(s, end);
    bool body = strncmp(s, "typedef", 7) && strncmp(s, "struct", 6) && strncmp(s, "union", 5) && strncmp(s, "enum", 4);
    for (int depth = 0; s < end;) {
        char c = *s;
        s = c_token(s, end);
        depth += (c == '{') - (c == '}');
        if (depth <= 0 && (c == ';' || (c == '}' && body))) break;
    }
    return s;
}
static bool c_macro(Cpp *c, Entry *e) { // #define NAME constant
    Macro *m = (Macro *)(intptr_t)e->v.i;
    Parser *p = c->p;
    if (m->n >= 0 || m->body == m->end || setjmp(p->fail)) return false;
    Buf b = {0};
    c->depth = 0;
    expand(c, m->body, m->end, &b, false);
    const char *s = c_skip(b.s, b.s + b.n), *end = b.s + b.n;
    if (s < end && *s == '"') {
        Buf t = {0};
        put_buf(p, &t, "", 0);
        for (; s < end && *s == '"'; s = c_skip(s + 1, end)) for (s++; s < end && *s != '"';) { char x = (char)c_char(&s); put_buf(p, &t, &x, 1); }
        if (s >= end) c_constant(p, e->k->s, STR(str_new(p->th, t.s, (u32)t.n)));
        return true;
    }
    c_begin(p, b.s, b.n);
    Value v = c_value(p, 0);
    if (p->tok == T_END) c_constant(p, e->k->s, v);
    return true;
}
static bool header(Th *th, Unit *u, const char *src, size_t len) { // false: message in th->msg
    static const char known[] = "#define __STDC__ 1\n#define __STDC_VERSION__ 201112\n#define __GNUC__ 4\n#define __GNUC_MINOR__ 2\n"
#ifdef _WIN32
        "#define _WIN32 1\n#define _WIN64 1\n#define WIN32 1\n"
#elifdef __APPLE__
        "#define __APPLE__ 1\n#define __MACH__ 1\n"
#else
        "#define __linux__ 1\n#define __unix__ 1\n"
#endif
#ifdef __x86_64__
        "#define __x86_64__ 1\n"
#else
        "#define __aarch64__ 1\n"
#endif
        "#define inline\n#define __inline\n#define __inline__\n#define __forceinline\n#define __extension__\n#define _Noreturn\n#define restrict\n"
        "#define __restrict\n#define __restrict__\n#define __cdecl\n#define __stdcall\n#define __fastcall\n#define __const const\n#define __int64 long long\n"
        "typedef struct FILE FILE; typedef void *va_list; typedef long long intmax_t, time_t; typedef unsigned long long uintmax_t;";
    struct { Parser p; Cpp c; } *s = memset(mem(th, NULL, sizeof *s), 0, sizeof *s);
    Parser *p = &s->p;
    Cpp *c = &s->c;
    *p = (Parser){.th = th, .unit = u, .file = u->file, .line = 1, .code = true, .header = 1};
    *c = (Cpp){.p = p, .macros = ARR(arr_new(th))};
    arr_tohash(th, c->macros.a);
    bool ok = c_text(c, known, sizeof known - 1, src, len), strict = !strcmp(u->file, "lib");
    const char *at = c->out.s, *end = at + c->out.n;
    while (ok && at < end && !c_declarations(p, &at, end)) { if (strict) ok = false; else at = c_after(at, end); }
    Arr *all = c->macros.a;
    for (u32 i = 0; ok && i < all->n; i++) if (ENTRY(all)[i].v.t == T_INT) c_macro(c, ENTRY(all) + i);
    drop(th, c->macros); drop(th, c->once);
    for (Chunk *m = p->mem; m;) { Chunk *nx = m->next; unmem(th, m); m = nx; }
    unmem(th, s);
    return ok;
}
static Type *c_names(Th *th, Value *v) { Type *t = v->t == T_INT && (u64)v->i < th->vm->ntypes ? th->vm->types[v->i] : NULL; return t && t->kind == K_FILE ? t : NULL; } // of a file of C
// An ordinary array, name => function. t: what describes them, or it is the text. name: of the library, or null: C that has just been compiled, where who describes is also what there is
static Value c_functions(Th *th, const char *name, void *lib, void *(*symbol)(void *, const char *), Type *t, Str *text) {
    names_lock(th, true);
    if (text) {
        Unit u = {.file = name ? "lib" : "cc", .names = t = type_new(th, "lib", K_FILE)};
        if (!header(th, &u, text->s, text->len)) { names_lock(th, false); RAISE("Error", "%s", th->msg); }
    }
    Arr *a = arr_new(th), *from = t->names.t == T_ARR ? t->names.a : NULL;
    if (from) EACH(from, i, x) {
        if (x->t != T_FN || !x->f->fn->c) continue;
        Fn *f = x->f->fn;
        void *at = dry.on ? (void *)c_nothing : symbol(lib, f->name);
        if (!at) {
            if (!text || !name) continue; // headers describe more than each version of a library has
            drop(th, ARR(a));
            names_lock(th, false);
            RAISE("Error", "%s has no function %s", *name ? name : "the program", f->name);
        }
        for (u32 k = 0; !name && k <= f->c->sig->n; k++) { // TinyCC puts such a struct in other registers than all the others do
            Ctype *s = k < f->c->sig->n ? f->c->sig->arg[k] : f->c->sig->ret;
            if (s->kind != C_STRUCT || s->size <= 8 || !c_whole(s) || C_KIND(s) % 3 == 0) continue;
            drop(th, ARR(a));
            names_lock(th, false);
            RAISE("Error", "%s(): a struct with integers and floats cannot be given or returned by value here: use a pointer, or make the function static", f->name);
        }
        Fn *g = fn_new(th, f->name, f->file);
        g->native = f->native;
        g->c = keep(th, sizeof(Cfn));
        *g->c = *f->c;
        g->c->at = at;
        arr_put(th, a, f->name, FN(function_value(th, g)));
    }
    names_lock(th, false);
    return ARR(a);
}
static Value n_lib(Th *th, int n, Value *v) { // lib("SDL3", SDL), lib("m", "double hypot(double x, double y);")
    (void)n;
    if (v[0].t != T_NULL) NEED(0, T_STR);
    Type *t = c_names(th, v + 1);
    if (!t && v[1].t != T_STR) RAISE("TypeError", "lib(): argument 2: expected C declarations or the name of a header");
    const char *name = v[0].t == T_STR ? v[0].s->s : "";
    void *lib = dry.on ? (void *)c_nothing : lib_open(name);
    if (!lib) RAISE("Error", "cannot load the library %s", name);
    return c_functions(th, name, lib, lib_symbol, t, t ? NULL : v[1].s);
}
NATIVE(cstr) { // the text at an address that C returned
    if (v[0].t == T_NULL) return NIL;
    NEED(0, T_INT);
    if (n == 1) return str_lit(th, (const char *)(intptr_t)v[0].i);
    NEED(1, T_INT);
    return STR(str_new(th, (const char *)(intptr_t)v[0].i, (size_t)v[1].i)); // so many bytes, also zeros
}
static Ctype *c_named(Th *th, Value *v) { // a type of C given to a function: SDL.Point, or "int"
    Ctype *t = v->t == T_STR ? basic_type(v->s->s) : v->t == T_INT && (u64)v->i < th->vm->ntypes ? th->vm->types[v->i]->ct : NULL;
    return t && t->size && !t->any ? t : NULL;
}
NATIVE(cget) { // what is at an address that C gave
    NEED(0, T_INT);
    Ctype *t = c_named(th, v + 1);
    if (!t) RAISE("TypeError", "cget(): argument 2: expected a type of C");
    return mem_load(th, (u8 *)(intptr_t)v[0].i, t);
}
NATIVE(cput) { // writes there: a value of this type, or without one the bytes of a string
    NEED(0, T_INT);
    u8 *p = (u8 *)(intptr_t)v[0].i;
    if (n == 2) { NEED(1, T_STR); memcpy(p, v[1].s->s, v[1].s->len); return NIL; }
    Ctype *t = c_named(th, v + 2);
    if (!t) RAISE("TypeError", "cput(): argument 3: expected a type of C");
    if (!mem_store(th, NULL, p, t, v + 1, NULL)) return NIL;
    Value e = th->err;
    th->err = NIL;
    th->failed = FAILED;
    return e;
}
NATIVE(runth) { // the same function, that runs on another thread. With what $globals, if it is of ph
    if (v[0].t != T_FN) RAISE("TypeError", "runth: expected a function, got %s", type_names[v[0].t]);
    if (n > 1 && v[1].t != T_ARR && v[1].t != T_NULL) RAISE("TypeError", "runth ... with: expected an array, got %s", type_names[v[1].t]);
    Fn *f = v[0].f->fn;
    if (!f->c) {
        if (f->refs) RAISE("ArgumentError", "runth: %s() has ref arguments, that cannot go to another thread", f->name);
        Clo *c = mem(th, NULL, sizeof(Clo) + 3 * sizeof(Value));
        *c = (Clo){.rc = 1, .n = 3, .fn = th->vm->apart};
        c->cap[0] = INT((i64)(intptr_t)c); // what n_apart gets
        c->cap[1] = copy(v[0]); c->cap[2] = n > 1 ? copy(v[1]) : NIL;
        return FN(c);
    }
    names_lock(th, true);
    if (!f->c->twin) {
        Fn *g = fn_new(th, f->name, f->file);
        Csig *s = memcpy(keep(th, sizeof *s), f->c->sig, sizeof *s);
        s->easy = false; // it does not end at once
        g->native = f->native; g->c = keep(th, sizeof(Cfn));
        *g->c = (Cfn){f->c->at, s, true, NULL};
        f->c->twin = function_value(th, g);
    }
    names_lock(th, false);
    return copy(FN(f->c->twin));
}

// Links the variables the inner function uses and the outer one owns: copied by value.
static void capture(Parser *p, Scope *in) {
    Scope *out = in->up;
    for (u32 i = in->fn->nparams; out && i < in->nvars; i++) {
        bool known = false;
        for (Scope *s = out; s && !known; s = s->up) {
            int j = local_find(s, in->vars[i].name, (u32)strlen(in->vars[i].name));
            known = j >= 0 && s->vars[j].assigned;
            if (known && !in->vars[i].type) in->vars[i].type = s->vars[j].type;
            if (!s->up && p->unit->loose && s->fn == p->unit->main->fn) known = true; // it may come from whoever includes the file
        }
        if (!known) continue;
        Fn *f = in->fn;
        GROW(p->th, f->cap, f->ncap);
        f->cap[f->ncap++] = (Cap){(u16)local(p, in->vars[i].name, (u32)strlen(in->vars[i].name)), (u16)i};
        in->vars[i].assigned = true;
    }
}
static void scope_end(Parser *p, Scope *s, Node *body) {
    bool loose = p->unit->loose && s->fn == p->unit->main->fn;
    for (u32 i = 0; i < s->nvars && !loose; i++)
        if (!s->vars[i].assigned) fail(p, s->vars[i].line, "variable $%s is never assigned", s->vars[i].name);
    GROW(p->th, p->todo, p->ntodo);
    p->todo[p->ntodo++] = (Todo){*s, body};
}
static Node *function(Parser *p, const char *name, bool closure, bool method) {
    Scope s = {.up = p->scope, .fn = fn_new(p->th, name, p->file), .method = method};
    bool optional = false;
    Node *n = node(p, N_FN, NULL, NULL), *first = NULL, **tail = &first;
    int depth = p->depth;
    p->scope = &s;

    p->depth = 1;
    expect(p, '(');
    if (method) { local(p, "this", 4); s.vars[0].assigned = true; s.fn->nparams = s.fn->nmin = 1; }
    while (p->tok != ')') {
        bool ref = eat_word(p, "ref"), more = eat(p, C3('.', '.', '.'));
        if (p->tok != T_VAR) unexpected(p, "a variable");
        if (s.fn->more) fail(p, p->tline, "nothing goes after the parameter with ...");
        Node *v = node(p, N_VAR, NULL, NULL);
        if (local_find(&s, p->at, p->len) >= 0) fail(p, v->line, "duplicate parameter");
        v->op = local(p, p->at, p->len);
        next(p);
        s.vars[v->op].assigned = true;
        s.fn->nparams++;
        if (ref && v->op >= 64) fail(p, v->line, "too many parameters before a ref one");
        if (ref) s.fn->refs |= 1ull << v->op;
        if (eat(p, ':')) s.vars[v->op].type = type_name(p);
        if (more && (ref || s.vars[v->op].type)) fail(p, v->line, "a parameter with ... is an array: it has no type, and is not ref");
        s.fn->more = more;
        if (more || eat(p, '=')) {
            optional = s.vars[v->op].optional = true;
            Node *d = node(p, N_ASSIGN, v, more ? node(p, N_ARR, NULL, NULL) : expr(p, 0));
            d->post = true; // default value
            Node *st = node(p, S_EXPR, d, NULL);
            *tail = st; tail = &st->next;
            if (s.nvars != s.fn->nparams) fail(p, v->line, "a default value cannot use other variables");
        } else if (optional) fail(p, v->line, "required parameter after an optional one");
        else s.fn->nmin++;
        if (s.vars[v->op].type) { Node *as = node(p, S_AS, NULL, NULL); as->op = v->op; *tail = as; tail = &as->next; }
        if (!eat(p, ',')) break;
    }
    expect(p, ')');
    s.fn->params = keep(p->th, (s.fn->nparams + 1) * sizeof(Param));
    for (u32 i = 0; i < s.fn->nparams; i++) s.fn->params[i] = (Param){.name = strcpy(keep(p->th, strlen(s.vars[i].name) + 1), s.vars[i].name), .has = s.vars[i].optional, .def = GAP};
    if (eat(p, ':')) s.fn->ret = type_name(p);
    p->depth = depth;
    s.writes = false;
    if (eat(p, C2('=', '>'))) { Node *r = node(p, S_RETURN, NULL, NULL); r->a = expr(p, 0); *tail = r; }
    else { p->depth = 0; *tail = block(p); p->depth = depth; }
    if (method && s.writes) s.fn->refs |= 1;
    p->scope = s.up;
    if (closure) capture(p, &s);
    scope_end(p, &s, first);
    n->fn = s.fn;
    return n;
}
static Node *binary(Parser *p, int op, Node *a, Node *b);
// What is known is computed here, by the operation the program would run. If it is an error, it stays for the program to run.
static Node *fold(Parser *p, Node *n) {
    Node *a = n->a, *b = n->b;
    bool known = a->kind == N_LIT;
    if (n->kind == N_NOT) return known ? literal(p, BOOL(!truth(&a->v))) : n;
    if (n->kind == N_TERN || n->kind == N_COAL) { // only to a constant: a variable would become something to assign to
        Node *to = !known ? n : n->kind == N_COAL ? (a->v.t != T_NULL ? a : b) : truth(&a->v) ? (b ? b : a) : n->c;
        return to->kind == N_LIT ? to : n;
    }
    if (n->kind == N_AND || n->kind == N_OR) {
        if (known && truth(&a->v) == (n->kind == N_OR)) return literal(p, BOOL(n->kind == N_OR));
        return known && b->kind == N_LIT ? literal(p, BOOL(truth(&b->v))) : n;
    }
    if (n->op == O_CONCAT && b->kind == N_LIT && a->kind == N_BIN && a->op == O_CONCAT && a->b->kind == N_LIT) { // ($x ~ "a") ~ "b"
        n->b = binary(p, O_CONCAT, a->b, b);
        n->a = a->a;
        return n;
    }
    if (!known) return n;
    if (b->kind != N_LIT) { // the constant goes to the right, where instructions have room for it
        static const u8 turned[][2] = {{O_LT, O_GT}, {O_GT, O_LT}, {O_LE, O_GE}, {O_GE, O_LE}, {O_EQ, O_EQ}, {O_NE, O_NE}, {O_ID, O_ID},
            {O_NID, O_NID}, {O_ADD, O_ADD}, {O_MUL, O_MUL}, {O_AND, O_AND}, {O_OR, O_OR}, {O_XOR, O_XOR}};
        bool safe = a->v.t == T_INT || a->v.t == T_FLT || (n->op >= O_EQ && n->op <= O_NID); // an error of the constant would come second
        for (u32 i = 0; safe && i < sizeof turned / 2; i++) if (n->op == turned[i][0]) { n->op = turned[i][1]; n->a = b; n->b = a; break; }
        return n;
    }
    Value v = NIL;
    return compute(p->th, n->op, &v, &a->v, &b->v) ? literal(p, v) : n;
}
static Node *binary(Parser *p, int op, Node *a, Node *b) { Node *n = node(p, N_BIN, a, b); n->op = op; n->line = a->line; return fold(p, n); }

static int digit16(char c);
static u32 utf8_put(char *b, u32 c);
static Node *quoted(Parser *p) { // the current token is the quote; reads up to the closing one and advances
    char q = *p->at;
    const char *s = p->pos, *stop = NULL, *after_stop = NULL;
    u32 line = p->tline, indent = 0;
    if (q == '<') { // <<<END, or <<<'END' for text as it is. It goes on until a line that starts with END: the spaces before it are taken away from every line
        while (*s == ' ') s++;
        char k = *s == '"' || *s == '\'' ? *s++ : 0;
        const char *name = s;
        while (s < p->end && (is_name(*s) || is_digit(*s))) s++;
        size_t n = (size_t)(s - name);
        if (!n || (k && *s++ != k)) fail(p, line, "<<< needs a name");
        if (*s == '\r') s++;
        if (s >= p->end || *s != '\n') fail(p, line, "after <<<%.*s goes a new line", (int)n, name);
        for (const char *l = s; !stop; l = strchr(l + 1, '\n')) {
            if (!l || l >= p->end) fail(p, line, "%.*s is missing at the end of the text", (int)n, name);
            const char *e = l + 1 + strspn(l + 1, " \t");
            if ((size_t)(p->end - e) < n || memcmp(e, name, n) || is_name(e[n]) || is_digit(e[n])) continue;
            indent = (u32)(e - l - 1); after_stop = e + n;
            stop = l == s ? s + 1 : l[-1] == '\r' ? l - 1 : l;
        }
        p->line++; s++;
        q = k == '\'' ? 0 : '"';
        if (s < stop) for (u32 i = 0; i < indent && (*s == ' ' || *s == '\t'); i++) s++;
    }
    Str *part = str_new(p->th, "", 0);
    Node *n = NULL;
    for (;; s++) {
        if (s >= p->end) { drop(p->th, STR(part)); fail(p, line, "unterminated string"); }
        if (stop ? s >= stop : *s == q) break;
        if (*s == '\n') {
            p->line++;
            if (stop) {
                part = str_add(p->th, part, s, 1);
                for (u32 i = 0; i < indent && (s[1] == ' ' || s[1] == '\t'); i++) s++;
                continue;
            }
        }
        bool var = q == '"' && *s == '$' && s + 1 < p->end && is_name(s[1]);
        if (var || (q == '"' && *s == '{' && s + 1 < p->end && s[1] == '$')) {
            Node *text = literal(p, STR(part));
            n = n ? binary(p, O_CONCAT, n, text) : text;
            p->pos = var ? s : s + 1;
            Node *e;
            if (var) {
                next(p);
                const char *after = p->pos;
                e = var_node(p, p->at, p->len);
                s = after - 1;
            } else {
                p->depth++;
                next(p);
                e = expr(p, 0);
                if (p->tok != '}') unexpected(p, "}");
                p->depth--;
                s = p->at;
            }
            n = binary(p, O_CONCAT, n, e);
            part = str_new(p->th, "", 0);
            continue;
        }
        char c = *s;
        if (c == '\\' && s + 1 < p->end) {
            char e = s[1];
            if (stop && (!q || e == q)) {} // here quotes are like the others
            else if (e == q || e == '\\') { c = e; s++; }
            else if (q == '"') switch (e) {
                case 'n': c = '\n'; s++; break;
                case 'r': c = '\r'; s++; break;
                case 't': c = '\t'; s++; break;
                case 'e': c = 27; s++; break;
                case 'v': c = '\v'; s++; break;
                case 'f': c = '\f'; s++; break;
                case '$': case '{': c = e; s++; break;
                case '0' ... '7': for (c = 0, e = 0; e < 3 && s[1] >= '0' && s[1] <= '7'; e++) c = (char)(c * 8 + *++s - '0'); break;
                case 'x': if (digit16(s[2]) < 0) break; s += 2; c = (char)digit16(*s); if (digit16(s[1]) >= 0) c = (char)(c * 16 + digit16(*++s)); break;
                case 'u': if (s[2] == '{') { // a character, by its number
                    char *end, b[4];
                    unsigned long code = strtoul(s + 3, &end, 16);
                    if (end == s + 3 || *end != '}' || code > 0x10FFFF) fail(p, p->line, "wrong character number in \\u{...}");
                    part = str_add(p->th, part, b, utf8_put(b, (u32)code));
                    s = end;
                    continue;
                }
            }
        }
        part = str_add(p->th, part, &c, 1);
    }
    if (stop && stop < after_stop) p->line += *stop == '\n' || *stop == '\r';
    p->pos = stop ? after_stop : s + 1;
    next(p);
    Node *text = literal(p, STR(part));
    return n ? binary(p, O_CONCAT, n, text) : text;
}
static Node *joined(Parser *p, Node *n) { // [...$a, 1, 2]: array_merge($a, [1, 2])
    bool any = false;
    for (Node *it = n->a; it; it = it->next) any |= it->post;
    if (!any) return n;
    Node *c = node(p, N_CALL, NULL, NULL), **tail = &c->b, *into = NULL, *next;
    c->name = "array_merge"; c->post = true;
    for (Node *it = n->a; it; it = next) {
        next = it->next;
        it->next = NULL;
        if (!it->post && into) { into->next = it; into = it; continue; }
        Node *arg = *tail = node(p, S_EXPR, it->post ? it->b : node(p, N_ARR, it, NULL), NULL);
        into = it->post ? NULL : it;
        tail = &arg->next;
        c->op++;
    }
    return c;
}
static Node *array(Parser *p) {
    Node *n = node(p, N_ARR, NULL, NULL), **tail = &n->a;
    p->depth++;
    next(p);
    while (p->tok != ']') {
        bool all = eat(p, C3('.', '.', '.'));
        Node *item = node(p, N_ARR, NULL, expr(p, 0)); // a key, b value
        item->post = all;
        if (eat(p, ':')) { item->a = item->b; item->b = expr(p, 0); }
        if (all && item->a) unexpected(p, ", or ]");
        *tail = item; tail = &item->next;
        if (!eat(p, ',')) break;
    }
    p->depth--;
    expect(p, ']');
    return joined(p, n);
}
static Node *include(Parser *p, bool loose);
static Node *paren(Parser *p) { // ( expression )
    p->depth++;
    expect(p, '(');
    Node *n = expr(p, 0);
    p->depth--;
    expect(p, ')');
    return n;
}
static Node *arguments(Parser *p, Node *call), *postfix(Parser *p);
static Node *runco(Parser *p) { // in a coroutine. After the word: [detached] a call, or fn() {...} [with globals]. The call goes in a closure, that has its variables
    Node *n = node(p, N_CALL, literal(p, copy(*names_get(p->th->vm->root, "{runco}"))), NULL), *f = node(p, N_FN, NULL, NULL), *r = node(p, S_RETURN, NULL, NULL);
    Scope s = {.up = p->scope, .fn = fn_new(p->th, "{runco}", p->file)};
    bool alone = eat_word(p, "detached");
    p->scope = &s;
    r->a = postfix(p);
    if (r->a->kind == N_FN) { r->a = node(p, N_CALL, r->a, NULL); r->a->post = true; }
    if (r->a->kind != N_CALL) fail(p, n->line, "runco: expected a call");
    p->scope = s.up;
    capture(p, &s);
    scope_end(p, &s, r);
    f->fn = s.fn;
    n->post = true;
    n->op = 2;
    n->b = node(p, S_EXPR, f, NULL);
    n->b->next = node(p, S_EXPR, literal(p, BOOL(alone)), NULL);
    if (!(p->nl && !p->depth) && eat_word(p, "with")) { n->b->next->next = node(p, S_EXPR, expr(p, 1), NULL); n->op = 3; }
    return n;
}
static Node *runth(Parser *p) { // the call that follows, or fn() {...}, on another thread [with globals]: f(1) becomes {runth}(f)(1), $c.f(1) {runth}($c["f"])(1)
    Node *n = postfix(p);
    if (n->kind == N_FN) { n = node(p, N_CALL, n, NULL); n->post = true; }
    if (n->kind != N_CALL) fail(p, n->line, "runth: expected a call");
    if (n->name && !n->c) { n->a = node(p, N_NAME, NULL, NULL); n->a->name = n->name; }
    Node *f = node(p, N_CALL, literal(p, copy(*names_get(p->th->vm->root, "{runth}"))), node(p, S_EXPR, n->c ? node(p, N_IDX, n->c, literal(p, copy(n->v))) : n->a, NULL));
    f->post = true; f->op = 1;
    if (!(p->nl && !p->depth) && eat_word(p, "with")) { f->b->next = node(p, S_EXPR, expr(p, 1), NULL); f->op = 2; }
    n->a = f; n->c = NULL; n->name = NULL;
    return n;
}
static Node *call_of(Parser *p, const char *name, Node *arg) {
    Node *n = node(p, N_CALL, literal(p, copy(*names_get(p->th->vm->root, name))), arg ? node(p, S_EXPR, arg, NULL) : NULL);
    n->post = true; n->op = !!arg;
    return n;
}
static Node *hidden(Parser *p) { // a variable that has no name
    char *name = alloc(p, 16);
    Node *n = node(p, N_VAR, NULL, NULL);
    n->op = local(p, name, (u32)snprintf(name, 16, "=%u", p->nhidden++));
    p->scope->vars[n->op].assigned = true;
    return n;
}
static Node *method_call(Parser *p, Node *on, const char *name, Node *arg) {
    Node *n = node(p, N_CALL, NULL, arg ? node(p, S_EXPR, arg, NULL) : NULL);
    n->c = on; n->name = name; n->v = literal(p, str_lit(p->th, name))->v; n->op = !!arg;
    return n;
}
static bool calm(Node *n);
static bool yes_or_no(Node *n) { return n->kind == N_NOT || n->kind == N_AND || n->kind == N_OR || n->kind == N_ISSET || n->kind == N_IS || (n->kind == N_BIN && n->op >= O_EQ && n->op <= O_GE); }
static Node *match(Parser *p) { // match ($x) { 1, 2 => "a", default => "b" } is $x === 1 || $x === 2 ? "a" : "b"
    Node *on = paren(p), *first = NULL, **tail = &first, *other = NULL, *n = node(p, N_MATCH, NULL, NULL);
    bool plain = true, direct = on->kind == N_LIT && on->v.t == T_BOOL && on->v.i; // direct: match (true)
    p->depth++;
    expect(p, '{');
    while (p->tok != '}') { // an arm: b, or'ed, are the values, c the result
        Node *arm = node(p, N_TERN, NULL, NULL), **values = &arm->d;
        if (is(p, "default") && !other) { next(p); eat(p, ','); other = arm; }
        else do {
            if (p->tok == C2('=', '>')) break;
            *values = node(p, S_EXPR, expr(p, 0), NULL);
            plain &= calm((*values)->a);
            values = &(*values)->next;
        } while (eat(p, ','));
        expect(p, C2('=', '>'));
        arm->b = expr(p, 0);
        if (other != arm) { *tail = arm; tail = &arm->next; }
        if (!eat(p, ',')) break;
    }
    p->depth--;
    expect(p, '}');
    Node *x = on;
    if (on->kind != N_LIT && !(on->kind == N_VAR && plain)) { x = hidden(p); n->a = node(p, N_ASSIGN, x, on); }
    Node *turned = NULL, *chain = other ? other->b : call_of(p, "{unmatched}", x), *next;
    for (Node *arm = first; arm; arm = next) { next = arm->next; arm->next = turned; turned = arm; }
    for (Node *arm = turned; arm; arm = next) {
        next = arm->next;
        for (Node *v = arm->d; v; v = v->next) {
            Node *test = direct && yes_or_no(v->a) ? v->a : binary(p, O_ID, x, v->a);
            arm->a = arm->a ? fold(p, node(p, N_OR, arm->a, test)) : test;
        }
        arm->c = chain; arm->d = arm->next = NULL;
        chain = arm->a ? arm : chain;
    }
    n->b = chain;
    return n->a ? n : chain;
}
static Node *primary(Parser *p) {
    Node *n;
    if (p->tok == T_VAR) return variable(p);
    if (p->tok == T_LIT) { n = literal(p, p->lit); next(p); return n; }
    if (p->tok == T_QUOTE) return quoted(p);
    if (p->tok == '[') return array(p);
    if (p->tok == '(') return paren(p);
    if (p->tok != T_NAME) unexpected(p, "an expression");
    if (eat_word(p, "true")) return literal(p, BOOL(1));
    if (eat_word(p, "false")) return literal(p, BOOL(0));
    if (eat_word(p, "null")) return literal(p, NIL);
    if (eat_word(p, "fn")) return function(p, "{closure}", true, false);
    if (eat_word(p, "include")) return include(p, true);
    if (eat_word(p, "runco")) return runco(p);
    if (eat_word(p, "runth")) return runth(p);
    if (is(p, "match") && ahead(p, '(')) { next(p); return match(p); }
    if (eat_word(p, "throw")) return call_of(p, "{throw}", expr(p, 1));
    if (is(p, "isset") || is(p, "empty")) {
        bool isset = is(p, "isset");
        next(p);
        return node(p, isset ? N_ISSET : N_NOT, paren(p), NULL);
    }
    n = node(p, N_CALL, NULL, NULL);
    n->name = word(p, "a name");
    while (eat(p, '.')) {
        const char *part = word(p, "a name");
        char *whole = alloc(p, strlen(n->name) + strlen(part) + 2);
        sprintf(whole, "%s.%s", n->name, part);
        n->name = whole;
    }
    if ((p->tok != '(' || (p->nl && !p->depth)) && (!strcmp(n->name, "exit") || !strcmp(n->name, "die"))) { n->post = true; return n; }
    if (p->tok != '(') { // a constant, the header itself for lib(), or a type for cget()
        const char *dot = strrchr(n->name, '.');
        char *key = alloc(p, strlen(n->name) + 2);
        size_t at = dot ? (size_t)(dot - n->name) + 1 : 0;
        memcpy(key, n->name, at);
        key[at] = '#';
        strcpy(key + at + 1, n->name + at);
        Value *v = find(p, key);
        if (v) return literal(p, copy(*v));
        const StdConst *c = std_const(n->name, strlen(n->name));
        if (c && c->v.t == T_FN) { n->name = c->text; n->op = 0; return n; } // it is not known before the program runs: a call
        if (c) return literal(p, std_value(p->th, c));
        Type *t = as_type(find(p, n->name));
        if (t && (t->kind == K_FILE || t->ct)) return literal(p, INT(t->id));
        unexpected(p, "( after the function name");
    }
    return n;
}
static Node *arguments(Parser *p, Node *call) { // ( expressions )
    Node **tail = &call->b;
    call->post = true; // arguments already read
    p->depth++;
    next(p);
    if (p->tok == C3('.', '.', '.') && ahead(p, ')')) { // f(...) is f itself
        if (call->c) fail(p, call->line, "a method is not a value by itself");
        next(p); next(p);
        p->depth--;
        call->kind = N_NAMED;
        return call->name ? call : call->a;
    }
    while (p->tok != ')') {
        *tail = node(p, S_EXPR, NULL, NULL);
        if (eat(p, C3('.', '.', '.'))) (*tail)->op = 1, call->d = *tail; // for place_args()
        else if (p->tok == T_NAME && ahead(p, ':')) { (*tail)->name = word(p, "a name"); next(p); call->d = *tail; }
        (*tail)->post = eat_word(p, "ref");
        (*tail)->a = expr(p, 0);
        if ((*tail)->post) lvalue(p, (*tail)->a);
        tail = &(*tail)->next;
        call->op++;
        if (!eat(p, ',')) break;
    }
    if (call->op > 200) fail(p, call->line, "too many arguments");
    p->depth--;
    expect(p, ')');
    return call;
}
static Node *postfix(Parser *p) {
    Node *n = primary(p);
    for (;;) {
        if (eat(p, '.')) { // also at the start of a line; a field, or a method if ( follows
            Str *name = p->tok == T_NAME ? str_new(p->th, p->at, p->len) : NULL;
            const char *method = word(p, "a name");
            Node *key = literal(p, STR(name));
            if (p->tok != '(' || (p->nl && !p->depth)) { n = node(p, N_IDX, n, key); continue; }
            Node *call = node(p, N_CALL, NULL, NULL), *r = root(n);
            call->c = n; call->name = method; call->v = key->v;
            if (p->scope->method && r->kind == N_VAR && !r->op) p->scope->writes = true; // it may
            n = arguments(p, call);
            continue;
        }
        if (p->nl && !p->depth) return n; // [ or ( at the start of a line begins another statement
        if (p->tok == '[') {
            p->depth++;
            next(p);
            n = node(p, N_IDX, n, p->tok == ']' ? NULL : expr(p, 0));
            p->depth--;
            expect(p, ']');
        } else if (p->tok == '(') {
            n = arguments(p, n->kind == N_CALL && n->name && !n->post ? n : node(p, N_CALL, n, NULL));
        } else if (p->tok == C2('+', '+') || p->tok == C2('-', '-')) {
            lvalue(p, n);
            n = node(p, N_INC, n, NULL);
            n->op = p->tok == C2('+', '+') ? O_ADD : O_SUB;
            n->post = true;
            next(p);
        } else return n;
    }
}
// Precedence (higher binds tighter) and operation. Zero: not a binary operator.
static int prec(int tok, int *op) {
    switch (tok) {
#define P(tok, level, o) case tok: *op = o; return level;
    P(C2('?', '?'), 3, N_COAL) P('?', 2, N_TERN) P(C2('|', '|'), 4, N_OR) P(C2('&', '&'), 5, N_AND)
    P('|', 6, O_OR) P('^', 7, O_XOR) P('&', 8, O_AND)
    P(C2('=', '='), 9, O_EQ) P(C2('!', '='), 9, O_NE) P(C3('=', '=', '='), 9, O_ID) P(C3('!', '=', '='), 9, O_NID)
    P(C3('<', '=', '>'), 9, O_CMP)
    P('<', 10, O_LT) P(C2('<', '='), 10, O_LE) P('>', 10, O_GT) P(C2('>', '='), 10, O_GE)
    P('~', 11, O_CONCAT) P(C2('<', '<'), 12, O_SHL) P(C2('>', '>'), 12, O_SHR) P('+', 13, O_ADD) P('-', 13, O_SUB)
    P('*', 14, O_MUL) P('/', 14, O_DIV) P(C2('~', '/'), 14, O_IDIV) P('%', 14, O_MOD) P(C2('*', '*'), 16, O_POW)
#undef P
    }
    return 0;
}
static int assign_op(int tok) { // -1 not an assignment, 0 plain, otherwise the operation
    int op;
    if (tok == '=') return 0;
    if (tok == C3('?', '?', '=')) return N_COAL - 1000;
    if (tok < 256 || (tok & 255) != '=' || tok == C2('=', '=') || tok == C2('!', '=') || tok == C2('<', '=') || tok == C2('>', '=')
        || tok == C3('=', '=', '=') || tok == C3('!', '=', '=')) return -1;
    return prec(tok >> 8, &op) ? op : -1;
}
static const char *cast_name(Parser *p) { // (int)$x: the function that does it
    static const char *const names[] = {"int", "intval", "float", "floatval", "string", "strval", "bool", "boolval", "array", "{array}"};
    const char *s = p->pos + strspn(p->pos, " "), *e = s;
    while (is_name(*e)) e++;
    if (e[strspn(e, " ")] != ')') return NULL;
    for (u32 i = 0; i < sizeof names / sizeof *names; i += 2) if (strlen(names[i]) == (size_t)(e - s) && !memcmp(names[i], s, (size_t)(e - s))) return names[i + 1];
    return NULL;
}
static Node *unary(Parser *p) {
    int t = p->tok;
    if (t == '(' && cast_name(p)) {
        const char *name = cast_name(p);
        next(p); next(p); next(p);
        Node *n = node(p, N_CALL, NULL, node(p, S_EXPR, expr(p, 15), NULL));
        n->name = name; n->post = true; n->op = 1;
        return n;
    }
    if (t == '-' || t == '+') {
        next(p);
        Node *e = expr(p, 15);
        if (t == '-' && e->kind == N_LIT && e->v.t == T_INT && e->v.i != INT64_MIN) { e->v.i = -e->v.i; return e; }
        if (t == '-' && e->kind == N_LIT && e->v.t == T_FLT) { e->v.d = -e->v.d; return e; }
        return binary(p, O_MUL, e, literal(p, INT(t == '-' ? -1 : 1)));
    }
    if (t == '!') { next(p); return fold(p, node(p, N_NOT, expr(p, 15), NULL)); }
    if (t == C2('+', '+') || t == C2('-', '-')) {
        next(p);
        Node *n = node(p, N_INC, unary(p), NULL);
        lvalue(p, n->a);
        n->op = t == C2('+', '+') ? O_ADD : O_SUB;
        return n;
    }
    return postfix(p);
}
static Node *expr(Parser *p, int min) { // one loop for every precedence
    Node *a = unary(p);
    for (;;) {
        int op = 0, as = assign_op(p->tok), level = prec(p->tok, &op);
        if (as != -1) {
            if (as && a->kind == N_ARR) fail(p, a->line, "destructuring only works with =");
            lvalue(p, a);
            next(p);
            Node *n = node(p, N_ASSIGN, a, expr(p, 1));
            n->op = as; n->line = a->line;
            a = n;
            continue;
        }
        if (is(p, "is") && min <= 10 && !(p->nl && !p->depth)) {
            next(p);
            a = node(p, N_IS, a, NULL);
            a->op = (int)type_name(p)->id;
            continue;
        }
        // at the start of a line + and - may be unary, and & something else: the statement ended there
        if (!level || level < min || (p->nl && !p->depth && strchr("+-&*", p->tok & 127) && p->tok < 256)) return a;
        next(p);
        if (op == N_TERN && level == 2) {
            Node *n = node(p, N_TERN, a, NULL);
            p->depth++;
            if (p->tok != ':') n->b = expr(p, 1);
            p->depth--;
            expect(p, ':');
            n->c = expr(p, 3);
            a = fold(p, n);
        } else if (level <= 5) a = fold(p, node(p, op, a, expr(p, level == 3 ? 3 : level + 1)));
        else a = binary(p, op, a, expr(p, level == 16 ? 16 : level + 1));
    }
}
static void end_statement(Parser *p) {
    if (eat(p, ';') || p->nl || p->tok == '}' || p->tok == T_END || p->tok == T_HTML) return;
    unexpected(p, "; or a newline");
}
static Node *block(Parser *p) {
    Node *n = node(p, S_BLOCK, NULL, NULL), **tail = &n->a;
    expect(p, '{');
    p->nest++;
    while (p->tok != '}') {
        if (p->tok == T_END) unexpected(p, "}");
        if ((*tail = statement(p))) tail = &(*tail)->next;
    }
    p->nest--;
    next(p);
    return n;
}
static Node *body(Parser *p) { p->nest++; Node *n = statement(p); p->nest--; return n ? n : node(p, S_BLOCK, NULL, NULL); }
static bool ahead(Parser *p, char c) { // is c the first character after the current token?
    const char *s = p->pos;
    while (s < p->end && (*s == ' ' || *s == '\t')) s++;
    return s < p->end && *s == c;
}
static void top_level(Parser *p, const char *what) { if (p->nest || p->scope->up || p->scope->fn != p->unit->main->fn) fail(p, p->tline, "%s goes at file level", what); }

static Value constant_value(Parser *p, Node *n);
static Node *statement(Parser *p) {
    Node *n, **tail;
    if (eat(p, ';')) return NULL;
    if (p->tok == '{') return block(p);
    if (p->tok == T_HTML) {
        n = node(p, S_ECHO, literal(p, STR(str_new(p->th, p->at, p->len))), NULL);
        bool print = p->code && p->pos < p->end && *p->pos == '='; // <?= expression ?>
        if (print) p->pos++;
        next(p);
        if (!print) return n;
        Node *e = node(p, S_ECHO, expr(p, 0), NULL);
        end_statement(p);
        n->next = e;
        n = node(p, S_BLOCK, n, NULL);
        return n;
    }
    if (is(p, "echo") || is(p, "unset")) {
        bool echo = is(p, "echo");
        n = node(p, S_BLOCK, NULL, NULL); tail = &n->a;
        next(p);
        if (!echo) { p->depth++; expect(p, '('); }
        do {
            *tail = node(p, echo ? S_ECHO : S_UNSET, expr(p, 0), NULL);
            if (!echo) lvalue(p, (*tail)->a);
            tail = &(*tail)->next;
        } while (eat(p, ','));
        if (!echo) { p->depth--; expect(p, ')'); }
        end_statement(p);
        return n;
    }
    n = node(p, S_IF, NULL, NULL);
    if (eat_word(p, "if")) {
        n->a = paren(p); n->b = body(p);
        if (eat_word(p, "else")) n->c = body(p);
        else if (is(p, "elseif")) { p->at += 4; p->len = 2; n->c = statement(p); }
        return n;
    }
    if (eat_word(p, "while")) { n->kind = S_WHILE; n->a = paren(p); n->b = body(p); return n; }
    if (eat_word(p, "do")) {
        n->kind = S_DO; n->b = body(p);
        if (!eat_word(p, "while")) unexpected(p, "while");
        n->a = paren(p); end_statement(p);
        return n;
    }
    if (eat_word(p, "for")) {
        n->kind = S_FOR;
        p->depth++;
        expect(p, '(');
        if (p->tok != ';') n->a = expr(p, 0);
        expect(p, ';');
        if (p->tok != ';') n->b = expr(p, 0);
        expect(p, ';');
        if (p->tok != ')') n->c = expr(p, 0);
        p->depth--;
        expect(p, ')');
        n->d = body(p);
        return n;
    }
    if (eat_word(p, "foreach")) { // a array, b key, c value, d body
        n->kind = S_FOREACH;
        p->depth++;
        expect(p, '(');
        n->a = expr(p, 0);
        if (!eat_word(p, "as")) unexpected(p, "as");
        n->c = postfix(p);
        if (eat(p, ':')) { n->b = n->c; lvalue(p, n->b); n->c = postfix(p); }
        lvalue(p, n->c);
        p->depth--;
        expect(p, ')');
        n->d = body(p);
        return n;
    }
    if (eat_word(p, "return")) {
        n->kind = S_RETURN;
        if (p->tok != ';' && p->tok != '}' && p->tok != T_END && p->tok != T_HTML && !p->nl) n->a = expr(p, 0);
        end_statement(p);
        return n;
    }
    if (is(p, "break") || is(p, "continue")) {
        n->kind = is(p, "break") ? S_BREAK : S_CONTINUE; n->op = 1;
        next(p);
        if (p->tok == T_LIT && !p->nl) { if (p->lit.t != T_INT || p->lit.i < 1) unexpected(p, "how many loops"); n->op = (int)p->lit.i; next(p); }
        end_statement(p);
        return n;
    }
    if (is(p, "switch") && ahead(p, '(')) { // a value, b cases: a value, or null for default, b statements. c: the variable that has the value, and is to be freed
        next(p);
        n->kind = S_SWITCH; n->a = paren(p); tail = &n->b;
        bool plain = n->a->kind == N_VAR;
        expect(p, '{');
        p->nest++;
        while (p->tok != '}') {
            Node *c = *tail = node(p, S_BLOCK, NULL, NULL), **last = &c->b;
            tail = &c->next;
            if (eat_word(p, "case")) { c->a = expr(p, 0); plain &= calm(c->a); } else if (!eat_word(p, "default")) unexpected(p, "case, default or }");
            if (!eat(p, ';')) expect(p, ':');
            while (p->tok != '}' && !is(p, "case") && !is(p, "default")) { if (p->tok == T_END) unexpected(p, "}"); if ((*last = statement(p))) last = &(*last)->next; }
        }
        p->nest--;
        next(p);
        if (!plain) n->c = hidden(p);
        return n;
    }
    if (is(p, "const") && !ahead(p, '(')) {
        top_level(p, "const");
        next(p);
        char *key = alloc(p, p->len + 2);
        strcpy(key + 1, word(p, "a name"));
        *key = '#';
        if (names_get(p->unit->names, key) || std_const(key + 1, strlen(key + 1))) fail(p, p->tline, "%s already exists", key + 1);
        expect(p, '=');
        arr_put(p->th, writable(p->th, &p->unit->names->names), key, constant_value(p, expr(p, 0)));
        end_statement(p);
        return NULL;
    }
    if (is(p, "lock") && ahead(p, '(')) { // ($channel) {...}: takes a place in it, and gives it back at the end. channel() has one place: who comes next waits
        next(p); expect(p, '(');
        Node *x = hidden(p), *s = node(p, S_EXPR, node(p, N_ASSIGN, x, expr(p, 0)), NULL), *t = node(p, S_TRY, NULL, NULL);
        expect(p, ')');
        s->next = node(p, S_EXPR, method_call(p, x, "send", literal(p, NIL)), NULL);
        s->next->next = t;
        t->a = block(p);
        t->c = node(p, S_BLOCK, node(p, S_EXPR, method_call(p, x, "recv", NULL), NULL), NULL);
        n->kind = S_BLOCK; n->a = s;
        return n;
    }
    if (eat_word(p, "throw")) { n->kind = S_THROW; n->a = expr(p, 0); end_statement(p); return n; }
    if (eat_word(p, "try")) {
        n->kind = S_TRY; n->a = block(p); tail = &n->b;
        while (eat_word(p, "catch")) {
            Node *c = node(p, S_BLOCK, NULL, NULL);
            expect(p, '(');
            if (p->tok != T_NAME) unexpected(p, "the error type");
            c->v = literal(p, STR(str_new(p->th, p->at, p->len)))->v;
            next(p);
            c->a = variable(p); lvalue(p, c->a);
            expect(p, ')');
            c->b = block(p);
            *tail = c; tail = &c->next;
        }
        if (eat_word(p, "finally")) { // c. With catch too, it is around a try that has only those
            Node *last = block(p);
            if (n->b) { Node *in = node(p, S_TRY, n->a, n->b); n->a = in; n->b = NULL; }
            n->c = last;
        } else if (!n->b) unexpected(p, "catch or finally");
        return n;
    }
    if (is(p, "fn") && p->pos < p->end) { // fn name(...): declaration
        const char *s = p->pos;
        while (s < p->end && (*s == ' ' || *s == '\t')) s++;
        if (s < p->end && is_name(*s)) {
            if (p->scope->up) fail(p, p->tline, "named functions are declared at file level");
            next(p);
            u32 line = p->tline;
            Type *in = NULL; // fn A.B.name: name belongs to the type A.B
            char *part = word(p, "a name"), *full = part;
            while (eat(p, '.')) {
                in = type_named(p, part, in, line);
                part = word(p, "a name");
                full = strcat(strcat(strcpy(alloc(p, strlen(full) + strlen(part) + 2), full), "."), part);
            }
            if (in && in->kind != K_TYPE) fail(p, line, "%s cannot have methods: %s", in->name, in->kind == K_FILE ? "it is a file" : "give its memory a typedef");
            if (in) in->known = true;
            if (names_get(in ? in : p->unit->names, part)) fail(p, line, "%s already exists", full);
            Scope *up = p->scope;
            p->scope = NULL; // it does not see the file's variables
            Fn *f = function(p, strcpy(keep(p->th, strlen(full) + 1), full), false, in)->fn;
            p->scope = up;
            if (names_get(in ? in : p->unit->names, part)) fail(p, line, "%s already exists", full);
            define(p->th, in ? in : p->unit->names, part, f);
            return NULL;
        }
    }
    if ((is(p, "typedef") || is(p, "memdef")) && !ahead(p, '(')) {
        bool memory = is(p, "memdef");
        top_level(p, memory ? "memdef" : "typedef");
        next(p);
        definition(p, memory);
        end_statement(p);
        return NULL;
    }
    if (is(p, "require") && !ahead(p, '(')) { top_level(p, "require"); next(p); n = include(p, false); end_statement(p); return n; }
    if (is(p, "state") && ahead(p, '$')) fail(p, p->tline, "state is disabled for now: use $globals"); // it will be designed again, with threads in mind
    if (p->tok == T_VAR && ahead(p, ':')) { // $x: T = value
        Node *v = variable(p);
        expect(p, ':');
        if (v->kind != N_VAR) fail(p, v->line, "a state cannot have a type yet");
        Type *t = type_name(p), **known = &p->scope->vars[v->op].type;
        if (*known && *known != t) fail(p, v->line, "the variable is already a %s", (*known)->name);
        p->scope->vars[v->op].type = t;
        lvalue(p, v);
        n->kind = S_EXPR;
        n->a = node(p, N_ASSIGN, v, NULL);
        n->a->b = eat(p, '=') ? expr(p, 0) : literal(p, NIL);
        end_statement(p);

        return n;
    }
    n->kind = S_EXPR;
    n->a = expr(p, 0);
    end_statement(p);
    return n;
}

// ------------------------------------------------------------------------ bytecode generation

// Rule for temporaries: a register above the variables holds no memory once it is no longer needed.
typedef struct { Parser *p; Th *th; Fn *f; Scope *s; u32 nloc, top, line; struct In *in; bool guarded, tail; } Gen; // guarded: inside try. tail: the call generated next is all that is left to do

static u32 reserve(Gen *g, u32 n) {
    u32 r = g->top;
    g->top += n;
    if (g->top > 60000) fail(g->p, g->line, "function too large");
    if (g->top > g->f->nregs) g->f->nregs = (u16)g->top;
    return r;
}
static u32 emit(Gen *g, int op, u32 a, u32 b, u32 c) {
    Fn *f = g->f;
    if (f->ncode >= 65000) fail(g->p, g->line, "function too large");
    GROW(g->th, f->line, f->ncode);
    GROW(g->th, f->code, f->ncode);
    f->line[f->ncode] = g->line;
    f->code[f->ncode] = (Ins){.op = (u16)op, .a = (u16)a, .b = (u16)b, .c = (u16)c};
    return f->ncode++;
}
static u32 constant(Gen *g, Value v) { // takes ownership of v
    Fn *f = g->f;
    if (v.t == T_STR) v.s = intern(g->th, v.s);
    for (u32 i = f->nk > 64 ? f->nk - 64 : 0; i < f->nk; i++)
        if (v.t != T_ARR && f->k[i].t == v.t && (v.t == T_STR ? str_eq(v.s, f->k[i].s) : f->k[i].i == v.i)) { drop(g->th, v); return i; }
    if (f->nk >= 65000) drop(g->th, v), fail(g->p, g->line, "too many constants");
    GROW(g->th, f->k, f->nk);
    f->k[f->nk] = v;
    return f->nk++;
}
static void patch(Gen *g, u32 at, u32 target) {
    int d = (int)target - (int)at;
    if (d < -32768 || d > 32767) fail(g->p, g->line, "jump too long");
    g->f->code[at].a = (u16)d;
}
// What the code is inside of. A loop, or a switch if not turns: brk and cont are the jumps to complete, it is a register to free (or -1). Or a try, that began,
// or began again, at from: last is its finally, id is in place of the target of its Try until that is known.
typedef struct In { struct In *up; bool loop, turns; int brk, cont, it; Node *last; u32 from, id, err; } In;
#define HERE (g->f->ncode)
// Lists of jumps to complete, linked through field a.
static void chain(Gen *g, int op, u32 b, u32 c, int *list) { *list = (int)emit(g, op, (u16)*list, b, c); }
static void patch_all(Gen *g, int list, u32 target) {
    while (list != 0xFFFF) { int prev = g->f->code[list].a; patch(g, (u32)list, target); list = prev; }
}

static bool heapy(Node *n) { // may the result hold memory?
    switch (n->kind) {
    case N_LIT: return n->v.t >= T_STR;
    case N_BIN: return n->op == O_CONCAT;
    case N_NOT: case N_AND: case N_OR: case N_ISSET: case N_IS: case N_REG: return false;
    }
    return true;
}
static bool literal_key(Gen *g, Node *n, i64 *i, Str **s) { // text is the one that named() will look for
    if (n->kind != N_LIT || !key_norm(&n->v, i, s)) return false;
    if (*s && (*s)->rc != KEPT) { rc_up(&(*s)->rc); *s = intern(g->th, *s); drop(g->th, STR(*s)); } // words owns it
    return true;
}
static bool folded(Gen *g, Node *n, Value *out) { // literals and arrays of literals become constants
    if (n->kind == N_LIT) { *out = copy(n->v); return true; }
    if (n->kind != N_ARR) return false;
    Arr *a = arr_new(g->th);
    for (Node *it = n->a; it; it = it->next) {
        Value v; i64 i = a->next; Str *s = NULL;
        bool ok = !it->a || literal_key(g, it->a, &i, &s);
        if (!ok || !folded(g, it->b, &v)) { drop(g->th, ARR(a)); return false; }
        set(g->th, arr_slot(g->th, a, i, s), v);
    }
    *out = ARR(a);
    return true;
}
static u32 ex(Gen *g, Node *n, int dst);
static void release_reg(Gen *g, Node *n, u32 reg) { if (reg >= g->nloc && heapy(n)) emit(g, O_FREE, reg, 0, 0); }
static u32 operand(Gen *g, Node *n, int *k);
static void free_operand(Gen *g, Node *n, u32 reg, int k);
// A record, a short list, or a literal for a variable with a layout, is a constant with holes: it is copied, then the holes are
// filled. Nothing if this is not one, or if it could fail in another order than usual: nothing was emitted.
static bool calm(Node *n) { // it changes nothing
    if (!n || n->kind == N_LIT || n->kind == N_VAR) return true;
    return (n->kind == N_BIN || n->kind == N_IDX || n->kind == N_NOT) && calm(n->a) && calm(n->b);
}
static int record(Gen *g, Node *n, Ctype *t, Type *type, u32 d, int dst) { // where it is, or -1. dst: the variable it is for, or -1
    Th *th = g->th;
    if (n->kind != N_ARR || !n->a) return -1;
    Arr *a = arr_new(th);
    u32 items = 0, holes = 0;
    bool ok = true;
    for (Node *it = n->a; ok && it; it = it->next, items++) {
        Value v = NIL; i64 i = a->next; Str *s = NULL;
        ok = !it->a == !n->a->a && (!it->a || (literal_key(g, it->a, &i, &s) && (s || !t || t->kind == C_ARRAY)));
        if (ok && !folded(g, it->b, &v)) { holes++; if (t) ok = calm(it->b); }
        if (ok) set(th, arr_slot(th, a, i, s), v); else drop(th, v);
    }
    Value made = ARR(a);
    ok = ok && a->count == items && holes <= 32 && (t || a->keyed || a->n <= 16);
    if (ok && t) {
        Mem *m = mem_new(th, type);
        ok = !mem_store(th, NULL, m->data, t, &made, NULL);
        if (ok) { drop(th, made); made = MEM(m); } else { drop(th, MEM(m)); set(th, &th->err, NIL); }
    }
    if (!ok) { drop(th, made); return -1; }
    u32 top = g->top, reg[32], at = 0;
    int k[32];
    bool small = !t && !a->h && a->n <= 16, whole = small && dst >= 0 && dst < (int)g->nloc;
    for (Node *it = n->a; whole && it; it = it->next) whole = calm(it->b) && (it->b->kind != N_VAR || it->b->op != dst);
    if (whole) d = (u32)dst; // the variable takes the new one when all the values are there
    whole |= t != NULL; // a layout converts what it is given, and that may fail: only after all the values
    for (int fill = !whole; fill < 2; fill++) {
        if (fill) emit(g, small || (t && PLAIN(t)) ? O_LIT_K : O_MOV_K, d, 0, constant(g, made));
        at = items = 0;
        for (Node *it = n->a; it; it = it->next, items++) {
            Value v, key = it->a ? it->a->v : t && t->kind == C_STRUCT ? STR(t->f[items].name) : INT(items);
            if (folded(g, it->b, &v)) { drop(th, v); continue; }
            if (!fill || !whole) reg[at] = operand(g, it->b, k + at);
            if (small && fill) { emit(g, O_FILL + k[at], d, items, reg[at]); free_operand(g, it->b, reg[at], k[at]); }
            else if (fill) {
                emit(g, O_LREF, d, 0, 0);
                emit(g, O_LIDX_K, 0, 0, constant(g, copy(key)));
                emit(g, O_LPUT + k[at], 0, 0, reg[at]);
                free_operand(g, it->b, reg[at], k[at]);
            }
            if (!whole) g->top = top;
            at++;
        }
    }
    g->top = top;
    return (int)d;
}
static u32 operand(Gen *g, Node *n, int *k) { // a constant if possible: *k = 1
    Value v;
    if ((*k = folded(g, n, &v))) return constant(g, v);
    return ex(g, n, -1);
}
static void free_operand(Gen *g, Node *n, u32 reg, int k) { if (!k) release_reg(g, n, reg); }
static u32 left(Gen *g, Node *n, u32 d) { return n->kind == N_VAR ? (u32)n->op : ex(g, n, d >= g->nloc ? (int)d : -1); }
// Jumps, through list, if the truth of n is want.
static void branch(Gen *g, Node *n, bool want, int *list) {
    u32 top = g->top;
    int k, op = n->op;
    if (n->line) g->line = n->line;
    if (n->kind == N_NOT) { branch(g, n->a, !want, list); return; }
    if (n->kind == N_LIT) { if (truth(&n->v) == want) chain(g, O_JMP, 0, 0, list); return; }
    if (n->kind == N_AND || n->kind == N_OR) {
        bool stop = n->kind == N_OR; // the value of the left side that decides on its own
        int skip = 0xFFFF;
        branch(g, n->a, stop, want == stop ? list : &skip);
        branch(g, n->b, want, list);
        patch_all(g, skip, HERE);
        return;
    }
    if (n->kind == N_BIN && op >= O_EQ && op <= O_GE) {
        u32 b = ex(g, n->a, -1), c = operand(g, n->b, &k);
        if (want) op += O_JEQ - O_EQ;
        else if (op >= O_LT) op += O_JNLT - O_LT;
        else op += O_JEQ - O_EQ + (op == O_EQ || op == O_ID ? 2 : -2); // the opposite
        chain(g, op + k, b, c, list);
    } else {
        chain(g, want ? O_JT : O_JF, ex(g, n, -1), 0, list);
    }
    g->top = top;
}

typedef struct { u32 slot, n; bool state, own; Node *key[32]; u32 reg[32]; int k[32]; } Path; // own: the slot is a temporary, with what a call gave
static void path_keys(Gen *g, Node *n, Path *p) { // evaluates the keys, left to right
    if (n->kind == N_VAR || n->kind == N_STATE) { p->slot = (u32)n->op; p->state = n->kind == N_STATE; p->own = false; p->n = 0; return; }
    if (n->kind == N_CALL) { p->slot = ex(g, n, (int)reserve(g, 1)); p->state = false; p->own = true; p->n = 0; return; }
    path_keys(g, n->a, p);
    if (p->n == 32) fail(g->p, n->line, "path too deep");
    p->key[p->n] = n->b;
    if (n->b) p->reg[p->n] = operand(g, n->b, &p->k[p->n]);
    p->n++;
}
static void path_ref(Gen *g, Path *p, int last) { // last: O_LIDX creates, O_LFIND looks up, O_LDEL deletes
    if (p->state) emit(g, O_SREF_K, 0, 0, constant(g, INT(p->slot)));
    else emit(g, O_LREF, p->slot, 0, 0);
    for (u32 i = 0; i < p->n; i++) {
        int op = last == O_LIDX ? O_LIDX : i + 1 == p->n ? last : O_LFIND;
        if (p->key[i]) emit(g, op + p->k[i], 0, 0, p->reg[i]);
        else if (last == O_LIDX) emit(g, O_LAPP, 0, 0, 0);
        else fail(g->p, g->line, "[] cannot be read");
    }
}
static void path_free(Gen *g, Path *p) {
    for (u32 i = 0; i < p->n; i++) if (p->key[i]) free_operand(g, p->key[i], p->reg[i], p->k[i]);
    if (p->own) emit(g, O_FREE, p->slot, 0, 0);
}

static void assign_from(Gen *g, Node *target, u32 reg) { // reg holds the value and still belongs to the caller
    Node value = {.kind = N_REG, .op = (int)reg, .line = target->line};
    Node as = {.kind = N_ASSIGN, .a = target, .b = &value, .line = target->line};
    u32 top = g->top;
    ex(g, &as, -2);
    g->top = top;
}

static void convert(Gen *g, Type *t, u32 reg, u32 to) {
    u32 k = constant(g, INT(t->id)), base = base_of(g->th, t);
    g->f->k[k].x = base < T_MEM ? base + 1 : 0; // op_AS looks at this first
    emit(g, O_AS_K, to, reg, k);
}

static void converted(Gen *g, Node *n, Type *t, u32 reg, u32 to) { // the value of n as a t. In reg until it is one
    Value v;

    if (t->ct && record(g, n, t->ct, t, reg, -1) >= 0) { if (to != reg) emit(g, O_TAKE, to, reg, 0); return; }
    if (n->kind == N_LIT && base_of(g->th, t) < T_MEM) { // now, if it can be
        v = copy(n->v);
        bool done = cast(g->th, &v, base_of(g->th, t));
        emit(g, O_MOV_K, done ? to : reg, 0, constant(g, v));
        if (done) return;
    } else if (n->kind == N_REG) emit(g, O_MOV, reg, 0, (u32)n->op);
    else ex(g, n, (int)reg);
    convert(g, t, reg, to);
}

static u32 assign(Gen *g, Node *n, int dst) {
    Node *t = n->a, *v = n->b;
    Type *type = t->kind == N_VAR ? g->s->vars[t->op].type : NULL;
    if (type) { // converted apart: if it cannot be, the variable keeps its value
        u32 tmp = reserve(g, 1);
        Node old = *t, *value = v;
        if (n->op == N_COAL - 1000) value = &(Node){.kind = N_COAL, .a = &old, .b = v, .line = n->line};
        else if (n->op) value = &(Node){.kind = N_BIN, .op = n->op, .a = &old, .b = v, .line = n->line};
        converted(g, value, type, tmp, (u32)t->op);
        return (u32)t->op;
    }
    if (t->kind == N_ARR) { // [$a, $b] = ...
        u32 src = ex(g, v, (int)reserve(g, 1)), i = 0;
        for (Node *it = t->a; it; it = it->next, i++) {
            u32 top = g->top, tmp = reserve(g, 1);
            Node index = {.kind = N_LIT, .v = INT(i)};
            int k;
            u32 key = operand(g, it->a ? it->a : &index, &k);
            emit(g, O_GET + k, tmp, src, key);
            if (it->a) free_operand(g, it->a, key, k);
            assign_from(g, it->b, tmp);
            emit(g, O_FREE, tmp, 0, 0);
            g->top = top;
        }
        if (dst == -2) emit(g, O_FREE, src, 0, 0);
        return src;
    }
    if (t->kind == N_VAR) {
        u32 slot = (u32)t->op;
        if (n->op == N_COAL - 1000) { u32 j = emit(g, O_JNN, 0, slot, 0); ex(g, v, (int)slot); patch(g, j, HERE); }
        else if (!n->op) { if (v->kind == N_REG) emit(g, O_MOV, slot, 0, (u32)v->op); else ex(g, v, (int)slot); }
        else {
            int k;
            u32 r = operand(g, v, &k);
            emit(g, n->op + k, slot, slot, r);
            free_operand(g, v, r, k);
        }
        return slot;
    }
    Path path;
    path_keys(g, t, &path);
    int k;
    if (n->op == N_COAL - 1000) {
        u32 tmp = reserve(g, 1);
        path_ref(g, &path, O_LFIND);
        emit(g, O_LGET, tmp, 0, 0);
        u32 j = emit(g, O_JNN, 0, tmp, 0);
        ex(g, v, (int)tmp);
        path_ref(g, &path, O_LIDX);
        emit(g, O_LPUT, 0, 0, tmp);
        patch(g, j, HERE);
        path_free(g, &path);
        if (dst == -2) emit(g, O_FREE, tmp, 0, 0);
        return tmp;
    }
    Node own = {.kind = N_REG};
    if (v->kind == N_VAR && !path.state && (u32)v->op == path.slot) { own.op = (int)ex(g, v, (int)reserve(g, 1)); v = &own; } // $l[] = $l: counted first, or it would contain itself
    u32 tmp = n->op || dst != -2 ? reserve(g, 1) : 0, r = v->kind == N_REG ? (k = 0, (u32)v->op) : operand(g, v, &k);
    path_ref(g, &path, O_LIDX);
    if (n->op) {
        emit(g, n->op == O_CONCAT ? O_LPOP : O_LGET, tmp, 0, 0); // concatenation grows in place
        emit(g, n->op + k, tmp, tmp, r);
        emit(g, O_LPUT, 0, 0, tmp);
        if (dst == -2) emit(g, O_FREE, tmp, 0, 0);
    } else {
        emit(g, O_LPUT + k, 0, 0, r);
        if (dst != -2) emit(g, O_MOV + k, tmp, 0, r);
    }
    if (v == &own) emit(g, O_FREE, r, 0, 0); else free_operand(g, v, r, k);
    path_free(g, &path);
    return tmp;
}

// A ref argument, or the object of a method: the value moves to a register of the call and back.
static void ref_take(Gen *g, Path *p, u32 reg) {
    if (!p->n && !p->state) { emit(g, O_TAKE, reg, p->slot, 0); return; }
    path_ref(g, p, O_LIDX);
    emit(g, O_LPOP, reg, 0, 0);
}
static void ref_back(Gen *g, Path *p, u32 reg) {
    if (!p->n && !p->state) {
        if (g->s->vars[p->slot].type) convert(g, g->s->vars[p->slot].type, reg, reg);
        emit(g, O_TAKE, p->slot, reg, 0);
        return;
    }
    path_ref(g, p, O_LIDX);
    emit(g, O_LPUT, 0, 0, reg);
    emit(g, O_FREE, reg, 0, 0);
}
enum { MAX_REFS = 8 };
static void call_refs(Gen *g, u32 base, u32 nargs, u32 op, u32 fn, u64 mask, Path **refs, Path *self) {
    u64 all = mask | (self != NULL);
    for (u32 i = 0; i < 64; i++) if (mask >> i & 1) ref_take(g, refs[i], base + 2 + i);
    emit(g, O_MOV_K, base + 1, 0, constant(g, INT((i64)all)));
    emit(g, op, base, nargs, fn);
    for (u32 i = 64; i--;) if (mask >> i & 1) ref_back(g, refs[i], base + 2 + i);
}
static void call(Gen *g, Node *n, u32 d, bool tail) { // with ref arguments, or of a method
    Path *paths = alloc(g->p, (MAX_REFS + 1) * sizeof *paths), **refs = alloc(g->p, 64 * sizeof *refs), *self = NULL;
    u32 used = 0, i = n->c ? 1 : 0, nargs = (u32)n->op + i, fr = 0;
    u64 mask = 0;
    int k = 0;
    if (n->c && (root(n->c)->kind == N_VAR || root(n->c)->kind == N_STATE)) path_keys(g, n->c, self = &paths[used++]);
    for (Node *arg = n->b; arg; arg = arg->next, i++) {
        if (!arg->post) continue;
        if (used > MAX_REFS || i >= 64) fail(g->p, n->line, "too many ref arguments");
        path_keys(g, arg->a, refs[i] = &paths[used]);
        for (u32 j = 0; j < used; j++) if (paths[j].slot == paths[used].slot && paths[j].state == paths[used].state)
            fail(g->p, n->line, "the same variable is passed twice with ref");
        mask |= 1ull << i;
        used++;
    }
    if (!n->c && n->name) {
        Value *f = find(g->p, n->name);
        if (!f || f->t != T_FN) fail(g->p, n->line, "function %s does not exist", n->name);
        fr = constant(g, copy(*f)); k = 1;
    } else if (!n->c) fr = ex(g, n->a, -1);

    u32 base = reserve(g, 2);
    if (n->c) {
        u32 r = reserve(g, 1);
        if (!self) ex(g, n->c, (int)r);
        else if (!self->n && !self->state) emit(g, O_MOV, r, 0, self->slot);
        else {
            u32 from = self->slot;
            if (self->state) { emit(g, O_SREF_K, 0, 0, constant(g, INT(self->slot))); emit(g, O_LGET, r, 0, 0); from = r; }
            for (u32 j = 0; j < self->n; j++, from = r) {
                if (!self->key[j]) fail(g->p, n->line, "[] cannot be read");
                emit(g, O_GET + self->k[j], r, from, self->reg[j]);
            }
        }
    }
    for (Node *arg = n->b; arg; arg = arg->next) { u32 r = reserve(g, 1); if (!arg->post) ex(g, arg->a, (int)r); g->top = r + 1; }
    if (n->c) {
        u32 self_reg = base + 2, reader = emit(g, O_METHOD_K, 0, base, constant(g, copy(n->v)));
        if (self) { emit(g, O_FREE, self_reg, 0, 0); ref_take(g, self, self_reg); }
        call_refs(g, base, nargs, O_CALLR, base, mask, refs, self ? self : &paths[0]);
        if (self) ref_back(g, self, self_reg); else emit(g, O_FREE, self_reg, 0, 0);
        emit(g, O_LAND, base, 0, 0);
        u32 end = emit(g, O_JMP, 0, 0, 0);
        patch(g, reader, HERE);
        if (mask) { call_refs(g, base, nargs, O_CALLR, base, mask, refs, NULL); emit(g, O_LAND, base, 0, 0); }
        else emit(g, tail ? O_TCALL : O_CALL, base, nargs, base);
        patch(g, end, HERE);
    } else {
        call_refs(g, base, nargs, O_CALLR + k, fr, mask, refs, NULL);
        emit(g, O_LAND, base, 0, 0);
        if (!k && fr >= g->nloc) emit(g, O_FREE, fr, 0, 0);
    }
    for (u32 j = 0; j < used; j++) path_free(g, &paths[j]);
    emit(g, O_TAKE, d, base, 0);
}

// Generates n. dst >= 0: writes there; -1: picks the register (a variable stays where it is); -2: result unused.
static bool still(Node *n) { return n->kind == N_LIT || n->kind == N_VAR; }
static void place_args(Gen *g, Node *n) { // f(...$x) and f(name: $x). When f is known and nothing is spread the values go in their places, otherwise it is {apply}(f, [...$x, "name": $x])
    Value *f = n->name && !n->c ? find(g->p, n->name) : NULL;
    Fn *fn = f && f->t == T_FN ? f->f->fn : NULL;
    if (n->name && !n->c && !fn) fail(g->p, n->line, "function %s does not exist", n->name);
    Node *at[200] = {0};
    u32 used = 0;
    bool all = !fn || !fn->params, mess = false, named = false;
    int before = -1;
    for (Node *arg = n->b; arg; arg = arg->next) {
        int i = (int)used;
        if (arg->name) for (i = 0; fn && fn->params && i < (int)(fn->nparams - fn->more) && strcmp(fn->params[i].name, arg->name);) i++;
        if (named && !arg->name) fail(g->p, n->line, "after an argument with a name they all have one");
        named |= arg->name != NULL;
        if (arg->op || (arg->name && fn && fn->params && i == (int)(fn->nparams - fn->more))) { all = true; continue; }
        mess |= i < before && !still(arg->a); // they are computed in the order they were written
        before = i;
        if (!all && at[i]) fail(g->p, n->line, "argument $%s is given twice", arg->name);
        at[i] = arg;
        used = (u32)i + 1 > used ? (u32)i + 1 : used;
    }
    n->d = NULL;
    if (!all && !mess) {
        Node **tail = &n->b;
        for (u32 i = 0; i < used; i++) {
            if (!at[i]) {
                if (!fn->params[i].has) fail(g->p, n->line, "%s(): argument $%s is missing", n->name, fn->params[i].name);
                bool ref = IS_REF(fn, i);
                if (ref && !fn->native) fail(g->p, n->line, "%s(): $%s is ref: it is given together with those after it", n->name, fn->params[i].name);
                at[i] = node(g->p, S_EXPR, literal(g->p, ref ? GAP : copy(fn->params[i].def)), NULL);
            }
            *tail = at[i];
            tail = &at[i]->next;
        }
        *tail = NULL;
        n->op = (int)used;
        return;
    }
    Node *args = node(g->p, N_ARR, NULL, NULL), **tail = &args->a, *only = n->b->op && !n->b->next ? n->b->a : NULL;
    for (Node *arg = n->b; arg; arg = arg->next) {
        if (arg->post) fail(g->p, n->line, "ref and ... do not go together yet");
        Node *it = *tail = node(g->p, N_ARR, arg->name ? literal(g->p, str_lit(g->th, arg->name)) : NULL, arg->a);
        it->post = arg->op;
        tail = &it->next;
    }
    if (n->c) fail(g->p, n->line, "a method does not take ... or names yet");
    Node *what = fn ? literal(g->p, copy(*f)) : n->a, *first = node(g->p, S_EXPR, what, NULL);
    first->next = node(g->p, S_EXPR, only ? only : joined(g->p, args), NULL);
    n->a = literal(g->p, copy(*names_get(g->th->vm->root, "{apply}")));
    n->name = NULL; n->b = first; n->op = 2;
}
static u32 ex(Gen *g, Node *n, int dst) {
    u32 save = g->top, d = 0, line = g->line;
    int want = dst, k;
    Node one = {.kind = N_LIT, .v = INT(1)}, plus = {.kind = N_ASSIGN, .op = n->op, .a = n->a, .b = &one, .line = n->line};
    if (n->line) g->line = n->line;
    if (n->kind == N_VAR && dst < 0) return (u32)n->op;
    if (n->kind == N_REG) return (u32)n->op;
    if (n->kind == N_INC && (!n->post || dst == -2)) n = &plus; // ++$x is $x += 1
    if (n->kind == N_ASSIGN) {
        u32 r = assign(g, n, dst), to = dst >= 0 ? (u32)dst : dst == -1 && r >= g->nloc ? save : r;
        if (r != to) { emit(g, r >= g->nloc ? O_TAKE : O_MOV, to, r, r); r = to; }
        g->top = dst < 0 && r >= g->nloc ? r + 1 : save;
        g->line = line;
        return r;
    }
    // Whatever writes its result before it has finished reading uses a temporary when dst is a variable.
    bool early = n->kind == N_AND || n->kind == N_OR || n->kind == N_COAL || n->kind == N_TERN || n->kind == N_ARR || n->kind == N_CALL || n->kind == N_UNIT || n->kind == N_MATCH;
    d = dst >= 0 && !(early && (u32)dst < g->nloc) ? (u32)dst : reserve(g, 1);
    switch (n->kind) {
    case N_LIT: emit(g, O_MOV_K, d, 0, constant(g, copy(n->v))); break;
    case N_VAR: if (d != (u32)n->op) emit(g, O_MOV, d, 0, (u32)n->op); break;
    case N_ARR: {
        Value v;
        if (folded(g, n, &v)) { emit(g, O_MOV_K, d, 0, constant(g, v)); break; }
        int in = record(g, n, NULL, NULL, d, dst);
        if (in >= 0) { d = (u32)in; break; }
        emit(g, O_NEWARR, d, 0, 0);
        for (Node *it = n->a; it; it = it->next) {
            u32 top = g->top, key = it->a ? ex(g, it->a, -1) : 0, r = operand(g, it->b, &k);
            emit(g, (it->a ? O_PUT : O_PUSH) + k, d, key, r);
            free_operand(g, it->b, r, k);
            if (it->a) release_reg(g, it->a, key);
            g->top = top;
        }
        break;
    }
    case N_IDX: case N_BIN: {
        if (!n->b) fail(g->p, n->line, "[] cannot be read");
        u32 l = left(g, n->a, d), r = operand(g, n->b, &k);
        emit(g, (n->kind == N_IDX ? O_GET : n->op) + k, d, l, r);
        free_operand(g, n->b, r, k);
        if (l != d) release_reg(g, n->a, l);
        break;
    }
    case N_NOT: case N_ISSET: case N_IS: {
        u32 r = left(g, n->a, d);
        if (n->kind == N_NOT) emit(g, O_NOT, d, r, 0);
        else emit(g, n->kind == N_IS ? O_IS_K : O_NID_K, d, r, constant(g, n->kind == N_IS ? INT(n->op) : NIL));
        if (r != d) release_reg(g, n->a, r);
        break;
    }
    case N_INC: { // $x++ whose result is used: the old value, then the increment
        u32 r = left(g, n->a, d);
        if (r != d) emit(g, O_MOV, d, 0, r);
        ex(g, &plus, -2);
        break;
    }
    case N_AND: case N_OR: {
        for (int side = 0; side < 2; side++) {
            Node *s = side ? n->b : n->a;
            u32 r = left(g, s, d);
            emit(g, O_BOOL, d, r, 0);
            if (r != d) release_reg(g, s, r);
            if (!side) k = (int)emit(g, n->kind == N_AND ? O_JF : O_JT, 0, d, 0);
        }
        patch(g, (u32)k, HERE);
        break;
    }
    case N_COAL: { ex(g, n->a, (int)d); u32 j = emit(g, O_JNN, 0, d, 0); ex(g, n->b, (int)d); patch(g, j, HERE); break; }
    case N_TERN: {
        if (!n->b) { ex(g, n->a, (int)d); u32 yes = reserve(g, 1); emit(g, O_BOOL, yes, d, 0); u32 j = emit(g, O_JT, 0, yes, 0); emit(g, O_FREE, d, 0, 0); ex(g, n->c, (int)d); patch(g, j, HERE); break; }
        int no = 0xFFFF;
        branch(g, n->a, false, &no);
        ex(g, n->b, (int)d);
        u32 end = emit(g, O_JMP, 0, 0, 0);
        patch_all(g, no, HERE);
        ex(g, n->c, (int)d);
        patch(g, end, HERE);
        break;
    }
    case N_STATE: emit(g, O_SREF_K, 0, 0, constant(g, INT(n->op))); emit(g, O_LGET, d, 0, 0); break;

    case N_UNIT: { // runs a file: as a function that receives the variables around it
        Unit *u = g->th->vm->units[n->op];
        u32 base = d + 1 == g->top ? d : reserve(g, 1);
        reserve(g, 1);
        if (u->loose) {
            for (u32 i = 0; i < u->nvars; i++) {
                int slot = u->needs[i] ? -1 : local_find(g->s, u->vars[i], (u32)strlen(u->vars[i]));
                if (slot <= 0 && !(slot == 0 && *u->vars[i])) continue;
                Node *item = node(g->p, N_ARR, literal(g->p, str_lit(g->th, u->vars[i])), node(g->p, N_VAR, NULL, NULL));
                item->b->op = slot; item->next = n->a->a; n->a->a = item;
            }
            ex(g, n->a, (int)reserve(g, 1));
        }
        emit(g, O_CALL_K, base, u->loose, constant(g, copy(FN(u->main))));
        if (base != d) emit(g, O_TAKE, d, base, 0);
        break;
    }
    case N_MATCH: ex(g, n->a, -2); ex(g, n->b, (int)d); emit(g, O_FREE, (u32)n->a->a->op, 0, 0); break;
    case N_NAMED: {
        Value *f = find(g->p, n->name);
        if (!f || f->t != T_FN) fail(g->p, n->line, "function %s does not exist", n->name);
        emit(g, O_MOV_K, d, 0, constant(g, copy(*f)));
        break;
    }
    case N_NAME: { // a function, as a value
        Value *f = find(g->p, n->name);
        if (!f || f->t != T_FN) fail(g->p, n->line, "function %s does not exist", n->name);
        emit(g, O_MOV_K, d, 0, constant(g, copy(*f)));
        break;
    }
    case N_CALL: {
        u32 fr = 0; k = 0;
        if (n->d) place_args(g, n);
        bool refs = n->c, tail = g->tail;
        g->tail = false;
        for (Node *arg = n->b; arg; arg = arg->next) refs |= arg->post;
        Type *type = n->name && !n->c ? as_type(find(g->p, n->name)) : NULL;
        if (type) { // T(value) converts
            if (type->kind == K_FILE || n->op > 1 || refs) fail(g->p, n->line, "%s(): expected one value to convert", n->name);
            converted(g, n->b ? n->b->a : &(Node){.kind = N_LIT}, type, d, d);
            break;
        }
        if (refs) { call(g, n, d, tail); break; }
        if (n->name) {
            Value *f = find(g->p, n->name);
            if (!f) fail(g->p, n->line, "function %s does not exist", n->name);
            fr = constant(g, copy(*f)); k = 1;
        } else fr = ex(g, n->a, -1);
        u32 base = d + 1 == g->top ? d : reserve(g, 1), at = base + 2;
        reserve(g, 1);
        for (Node *arg = n->b; arg; arg = arg->next) { ex(g, arg->a, (int)reserve(g, 1)); g->top = ++at; }
        emit(g, (tail ? O_TCALL : O_CALL) + k, base, (u32)n->op, fr);
        if (!k) release_reg(g, n->a, fr);
        if (base != d) emit(g, O_TAKE, d, base, 0);
        break;
    }
    case N_FN: {
        Clo *proto = mem(g->th, NULL, sizeof(Clo));
        *proto = (Clo){.rc = 1, .fn = n->fn};
        emit(g, n->fn->ncap ? O_CLOSURE_K : O_MOV_K, d, 0, constant(g, FN(proto)));
        break;
    }
    }
    if (dst >= 0 && d != (u32)dst) { emit(g, O_TAKE, (u32)dst, d, 0); d = (u32)dst; }
    if (want == -2) release_reg(g, n, d);
    g->top = dst < 0 ? d + 1 : save;
    g->line = line;
    return d;
}

static Value constant_value(Parser *p, Node *n) { // of const
    Gen g = {.p = p, .th = p->th};
    Value v = NIL;
    if (!folded(&g, n, &v)) fail(p, n->line, "a constant has a value that is known when compiling");
    return v;
}
static void st(Gen *g, Node *n);
static void list(Gen *g, Node *n) { for (; n; n = n->next) st(g, n); }
// Body of a loop: returns the list of breaks; continues go to cont, or to the current point if -1.
static int loop_body(Gen *g, Node *body, int cont, int it) {
    In in = {.up = g->in, .loop = true, .turns = true, .brk = 0xFFFF, .cont = 0xFFFF, .it = it};
    g->in = &in;
    st(g, body);
    patch_all(g, in.cont, cont < 0 ? HERE : (u32)cont);
    g->in = in.up;
    return in.brk;
}
static void try_pause(Gen *g, In *in) { // what comes next is not inside it
    if (in->loop || in->from == ~0u) return;
    if (in->from < HERE) { GROW(g->th, g->f->tries, g->f->ntries); g->f->tries[g->f->ntries++] = (Try){in->from, HERE, in->id, in->err}; }
    in->from = ~0u;
}
static bool go_out(Gen *g, In *to, bool frees) { // before a jump out of all that is inside to: runs each finally. True: call back() after the jump
    bool any = false;
    for (In *in = g->in, *was = in; in != to; in = in->up) {
        if (in->loop && frees && in->it >= 0) emit(g, O_FREE, (u32)in->it, 0, 0);
        if (in->loop || !in->last) continue;
        for (In *i = was; i != in->up; i = i->up) try_pause(g, i);
        g->in = in->up;
        st(g, in->last);
        g->in = was;
        any = true;
    }
    return any;
}
static void back(Gen *g, In *to) { for (In *i = g->in; i != to; i = i->up) if (!i->loop && i->from == ~0u) i->from = HERE; }
static void returns(Gen *g, Node *n) { // return n
    u32 top = g->top, r;
    if (n->kind == N_TERN && n->b) {
        int no = 0xFFFF;
        branch(g, n->a, false, &no);
        returns(g, n->b);
        patch_all(g, no, HERE);
        returns(g, n->c);
        return;
    }
    Type *ret = g->f->ret;
    Value *f = n->kind == N_CALL && n->name && !n->c ? find(g->p, n->name) : NULL;
    Fn *to = f && f->t == T_FN ? f->f->fn : NULL;
    if (to && to->ret == ret) ret = NULL; // it converts the value itself
    g->tail = n->kind == N_CALL && !ret && g->f != g->p->unit->main->fn && !g->guarded && !g->f->refs && !(to && to->native); // the variables of a file are not only its own
    bool last = false; // the value is ready before the finally
    for (In *in = g->in; in; in = in->up) last |= in->last != NULL;
    if (ret) r = reserve(g, 1), converted(g, n, ret, r, r); else r = ex(g, n, last ? (int)reserve(g, 1) : -1);
    g->tail = false;
    if (g->top > g->f->nheld) g->f->nheld = (u16)g->top;
    last = go_out(g, NULL, false);
    emit(g, g->f->refs ? O_RETR : O_RET, r, 0, 0);
    if (last) back(g, NULL);
    g->top = top;
}
static void st(Gen *g, Node *n) {
    u32 top = g->top, r, j;
    int k;
    g->line = n->line;
    switch (n->kind) {
    case N_UNIT: ex(g, n, -2); break;
    case S_AS: convert(g, g->s->vars[n->op].type, (u32)n->op, (u32)n->op); break;
    case S_BLOCK: list(g, n->a); break;
    case S_EXPR:
        if (n->a->kind == N_ASSIGN && n->a->post) { // optional parameter
            j = emit(g, O_JARG, 0, (u32)n->a->a->op, 0);
            ex(g, n->a, -2);
            patch(g, j, HERE);
        } else ex(g, n->a, -2);
        break;
    case S_ECHO: r = operand(g, n->a, &k); emit(g, O_ECHO + k, 0, 0, r); free_operand(g, n->a, r, k); break;
    case S_UNSET:
        if (n->a->kind == N_VAR) {
            Type *t = g->s->vars[n->a->op].type;
            emit(g, O_FREE, (u32)n->a->op, 0, 0);
            if (t && base_of(g->th, t) < T_MEM) convert(g, t, (u32)n->a->op, (u32)n->a->op);
            break;
        }
        Path path;
        path_keys(g, n->a, &path);
        path_ref(g, &path, O_LDEL);
        path_free(g, &path);
        break;
    case S_IF: {
        int no = 0xFFFF;
        branch(g, n->a, false, &no);
        st(g, n->b);
        if (!n->c) { patch_all(g, no, HERE); break; }
        j = emit(g, O_JMP, 0, 0, 0);
        patch_all(g, no, HERE);
        st(g, n->c);
        patch(g, j, HERE);
        break;
    }
    case S_WHILE: case S_FOR: case S_DO: { // the condition is at the bottom: a single jump per iteration
        if (n->kind == S_FOR && n->a) ex(g, n->a, -2);
        Node forever = {.kind = N_LIT, .v = BOOL(1)}, *test = n->kind == S_FOR ? n->b : n->a;
        int enter = 0xFFFF, again = 0xFFFF;
        if (n->kind != S_DO) chain(g, O_JMP, 0, 0, &enter);
        u32 start = HERE;
        int brk = loop_body(g, n->kind == S_FOR ? n->d : n->b, -1, -1);
        if (n->kind == S_FOR && n->c) ex(g, n->c, -2);
        patch_all(g, enter, HERE);
        g->line = n->line;
        branch(g, test ? test : &forever, true, &again);
        patch_all(g, again, start);
        patch_all(g, brk, HERE);
        break;
    }
    case S_FOREACH: {
        u32 it = reserve(g, 2), start;
        bool simple = n->c->kind == N_VAR && !g->s->vars[n->c->op].type;
        u32 val = simple ? (u32)n->c->op : reserve(g, 1);
        ex(g, n->a, (int)it);
        emit(g, O_MOV_K, it + 1, 0, constant(g, INT(0)));
        start = emit(g, O_FE, 0, it, val);
        if (n->b && n->b->kind == N_VAR && !g->s->vars[n->b->op].type) emit(g, O_FKEY, (u32)n->b->op, it, 0);
        else if (n->b) { u32 t = reserve(g, 1); emit(g, O_FKEY, t, it, 0); assign_from(g, n->b, t); emit(g, O_FREE, t, 0, 0); }
        if (!simple) { assign_from(g, n->c, val); emit(g, O_FREE, val, 0, 0); }
        int brk = loop_body(g, n->d, (int)start, (int)it);
        patch(g, emit(g, O_JMP, 0, 0, 0), start);
        patch(g, start, HERE);
        patch_all(g, brk, HERE);
        emit(g, O_FREE, it, 0, 0);
        break;
    }
    case S_RETURN: {
        Node null = {.kind = N_LIT};
        if (g->top > g->f->nheld) g->f->nheld = (u16)g->top;
        returns(g, n->a ? n->a : &null);
        break;
    }
    case S_BREAK: case S_CONTINUE: {
        In *to = g->in;
        for (int left = n->op; to; to = to->up) if (to->loop && !--left) break;
        if (!to) fail(g->p, n->line, n->op == 1 ? "break or continue outside a loop" : "there are not so many loops here");
        if (n->kind == S_CONTINUE && !to->turns) fail(g->p, n->line, "a switch does not go on: for the loop around it, continue %d", n->op + 1);
        bool any = go_out(g, to, true);
        chain(g, O_JMP, 0, 0, n->kind == S_BREAK ? &to->brk : &to->cont);
        if (any) back(g, to);
        break;
    }
    case S_SWITCH: {
        In in = {.up = g->in, .loop = true, .brk = 0xFFFF, .cont = 0xFFFF, .it = n->c ? n->c->op : -1};
        int other = 0xFFFF;
        bool some = false;
        if (n->c) ex(g, n->a, n->c->op);
        for (Node *c = n->b; c; c = c->next) if (c->a) { c->op = 0xFFFF; Node test = {.kind = N_BIN, .op = O_EQ, .a = n->c ? n->c : n->a, .b = c->a, .line = c->line}; branch(g, &test, true, &c->op); }
        chain(g, O_JMP, 0, 0, &other);
        g->in = &in;
        for (Node *c = n->b; c; c = c->next) { some |= !c->a; patch_all(g, c->a ? c->op : other, HERE); list(g, c->b); }
        g->in = in.up;
        if (!some) patch_all(g, other, HERE);
        patch_all(g, in.brk, HERE);
        if (n->c) emit(g, O_FREE, (u32)n->c->op, 0, 0);
        break;
    }
    case S_THROW: r = ex(g, n->a, (int)reserve(g, 1)); emit(g, O_THROW, r, 0, 0); break;
    case S_TRY: {
        u32 err = reserve(g, 2);
        In in = {.up = g->in, .last = n->c, .from = HERE, .id = 1u << 31 | g->f->ncode, .err = err};
        int end = 0xFFFF;
        bool outer = g->guarded;
        g->top = top;
        g->in = &in; g->guarded = true;
        st(g, n->a);
        try_pause(g, &in);
        g->in = in.up; g->guarded = outer;
        if (n->c) st(g, n->c);
        chain(g, O_JMP, 0, 0, &end);
        for (u32 i = 0; i < g->f->ntries; i++) if (g->f->tries[i].target == in.id) g->f->tries[i].target = HERE;
        g->top = err + 2;
        if (n->c) st(g, n->c);
        for (Node *c = n->b; c; c = c->next) {
            g->line = c->line;
            emit(g, O_ISA_K, err + 1, err, constant(g, copy(c->v)));
            j = emit(g, O_JF, 0, err + 1, 0);
            emit(g, O_TAKE, (u32)c->a->op, err, 0);
            st(g, c->b);
            chain(g, O_JMP, 0, 0, &end);
            patch(g, j, HERE);
        }
        emit(g, O_THROW, err, 0, 0);
        patch_all(g, end, HERE);
        break;
    }
    }
    g->top = top;
}


// --------------------------------------------------------------------------------- interpreter

#define X(n) static CC int i_##n(Th *th, Value *r, Ins *pc) { STEP(n, op_##n(th, r, pc, r + pc->a, r + pc->b, r + pc->c)) }
#define XK(n) X(n) static CC int i_##n##_K(Th *th, Value *r, Ins *pc) { \
    STEP(n, op_##n(th, r, pc, r + pc->a, r + pc->b, FRAME(r)->k + pc->c)) }
#define STEP(n, call) switch (call) { \
    case 0: pc++; TAIL pc->fn(th, r, pc); \
    case 1: if (!jumps(O_##n)) __builtin_unreachable(); \
        pc += (int16_t)pc->a; TAIL pc->fn(th, r, pc); \
    case 2: r = th->r; pc = th->pc; TAIL pc->fn(th, r, pc); \
    default: return 0; }
OPS(X, XK)
#undef X
#undef XK
#define X(n) i_##n,
#define XK(n) i_##n, i_##n##_K,
static const Op interp[] = {OPS(X, XK)};
#undef X
#undef XK
#define X(n) #n,
#define XK(n) #n, #n "_K",
static const char *const op_names[] = {OPS(X, XK)};
#undef X
#undef XK

// ------------------------------------------------------------------------------------- regions

// What is worth compiling as a whole: a loop; a function, or what comes after a call, up to the next loop. A region has a version for
// each kind of data it met, and Ins.fn of its first instruction says who runs it. Interpreter, JIT and executables call each other
// without knowing it: they all do pc->fn(th, r, pc).
typedef struct Past { struct Past *next; Fn *f; struct Ways *w; } Past; // what the instructions of a function did, by the time this version was made
enum { VARIES = 254, ANY };
typedef struct { Op made; Past *past, *first; u64 *kinds; u32 tries; bool dry; } Version; // of a region, for one kind of data: see ir_kind; ANY: nobody knows, VARIES: from one turn to the next. dry: from a dry run, where first is all that happened and past what did after the first turn
typedef struct Loop { u32 start, end; Op normal; Version ver[4]; u32 nver, heat, met; bool once, asked; } Loop; // once: not a loop. asked: for an executable
static Loop *loop_find(Fn *f, Ins *pc) {
    for (u32 i = 0; i < f->nloops; i++) if (f->code + f->loops[i].start == pc) return f->loops + i;
    return NULL;
}
static bool calls(int op) { op = base_op[op]; return op == O_CALL || op == O_CALLR || op == O_METHOD; } // is there more to do when it returns?
[[maybe_unused]] static void loops_find(Fn *f) { // from the end: the first jump back seen is the last of its loop
    for (u32 i = f->ncode; i--;) {
        int a = (int16_t)f->code[i].a;
        if (!jumps(f->code[i].op) || a >= 0 || loop_find(f, f->code + i + a)) continue;
        f->loops = realloc(f->loops, (f->nloops + 1) * sizeof(Loop));
        f->loops[f->nloops++] = (Loop){.start = i + (u32)a, .end = i};
    }
    for (u32 i = 0, n = f->nloops; i < f->ncode; i++) if ((!i || calls(f->code[i - 1].op)) && !loop_find(f, f->code + i)) {
        Loop o = {.start = i, .end = f->ncode - 1, .once = true};
        for (u32 j = 0; j < n; j++) {
            Loop *l = f->loops + j;
            if (l->start > i ? l->start <= o.end : l->end >= i && l->end < o.end) o.end = l->start > i ? l->start - 1 : l->end;
        }
        f->loops = realloc(f->loops, (f->nloops + 1) * sizeof(Loop));
        f->loops[f->nloops++] = o;
    }
}
static bool ir_reads(const Ins *in, u32 k, const Fn *f) { // may it read register k? If in doubt, yes. The last one is the cursor
    u32 op = base_op[in->op];
    if (k == f->nregs) return (op > O_LREF && op <= O_LPOP) || op == O_AS;
    bool b = k == in->b, c = k == in->c && op == in->op;
    switch (op) {
    case O_JMP: case O_LAPP: case O_LGET: case O_NEWARR: case O_LIT: return false;
    case O_FILL: return k == in->a || c;
    case O_FREE: case O_RET: case O_LREF: case O_THROW: case O_LAND: return k == in->a;
    case O_MOV: case O_LIDX: case O_LPUT: case O_LFIND: case O_LDEL: case O_ECHO: return c;
    case O_TAKE: case O_BOOL: case O_NOT: case O_JF: case O_JT: case O_JNN: return b;
    case O_CALL: case O_CALLR: case O_TCALL: return c || (k >= in->a && k < in->a + 2u + in->b);
    case O_FE: return b || c || k == in->b + 1u;
    case O_FKEY: return b || k == in->b + 1u;
    case O_METHOD: return b || c || (k > in->b && k < in->b + 4u);
    case O_RETR: case O_CLOSURE: return k < f->nlocals || k == in->a || c;
    case O_CMP: case O_CONCAT: case O_GET: return b || c;
    default: return ((op >= O_ADD && op <= O_SHR) || (op >= O_EQ && op <= O_GE) || jumps((int)op) ? false : k == in->a) || b || c;
    }
}
static bool ir_writes(const Ins *in, u32 k, const Fn *f) { // does it certainly replace register k?
    u32 op = base_op[in->op];
    if (k == f->nregs) return op == O_LREF || op == O_SREF || op == O_PUSH || op == O_PUT;
    return k == in->a && op != O_FILL && (op == O_MOV || op == O_TAKE || op == O_BOOL || op == O_NOT || (op >= O_ADD && op <= O_GET) || op == O_LGET || op == O_FKEY || op == O_LIT) && op != O_ECHO;
}
static bool *ir_alive(Fn *f, u32 ins) {
    u32 n = f->nregs + 1u;
    if (!f->alive) {
        bool *a = calloc(f->ncode + 1, n);
        for (bool more = true; more; ) {
            more = false;
            for (u32 i = f->ncode; i--; ) for (u32 k = 0; k < n; k++) {
                const Ins *in = f->code + i;
                u32 to = jumps(in->op) ? i + (u32)(int)(int16_t)in->a : f->ncode, op = base_op[in->op];
                bool ends = op == O_JMP || op == O_RET || op == O_RETR || op == O_THROW || op == O_HALT;
                bool v = (!ends && a[(i + 1) * n + k]) || a[to * n + k];
                v = ir_reads(in, k, f) || (k >= f->nlocals && k < f->nheld) || (v && !ir_writes(in, k, f)) || (f->ntries && k < f->nlocals);
                if (v && !a[i * n + k]) more = a[i * n + k] = true;
            }
        }
        __atomic_store_n(&f->alive, a, __ATOMIC_RELEASE); // if two threads do it, it is the same
    }
    return f->alive + ins * n;
}

static u64 ir_kind(Value *v) { // what a loop was compiled for: an array, packed or not, or an object of this type, this function, a number
    return v->t | (v->t == T_ARR ? (u64)(v->a->names ? 1 : v->a->h ? 2 : 0) << 4 | (u64)(uintptr_t)v->a->type << 8 : v->t == T_MEM ? (u64)(uintptr_t)v->m->type << 8 : v->t == T_FN ? (u64)(uintptr_t)v->f->fn << 8 : 0);
}
[[maybe_unused]] static bool ir_fits(Fn *f, const Loop *l, const Version *v, Value *r) {
    bool *alive = ir_alive(f, l->start);
    for (u32 i = 0; i < f->nregs; i++) if (alive[i] && v->kinds[i] != ANY && v->kinds[i] != VARIES && ir_kind(r + i) != v->kinds[i]) return false;
    return true;
}

// ----------------------------------------------------------------------------------------- JIT

// The JIT copies the stencil of each instruction, fills in the operands and puts the native address in Ins.fn.
#ifdef PH_JIT
#ifndef __x86_64__
#error "JIT is only available on x86-64"
#endif
static const u8 jit_elf[] = {
#embed "stencil.o"
}, jit_micro_elf[] = {
#embed "micro.o"
};
typedef struct { u8 id[16]; u16 type, mach; u32 ver; u64 entry, ph, sh; u32 flags; u16 ehs, phs, phn, shs, shn, strx; } Ehdr;
typedef struct { u32 name, type; u64 flags, addr, off, size; u32 link, info; u64 align, ent; } Shdr;
typedef struct { u32 name; u8 info, other; u16 sec; u64 val, size; } Sym;
typedef struct { u64 off; u32 type, sym; i64 add; } Rela;
typedef struct { const Sym *sym; const char *str; u64 *sec; } Elf;
typedef struct { const u8 *code; u32 size, off, nrel; const Rela *rel; const Elf *elf; } Stencil;
enum { R_ABS64 = 1, R_PC32 = 2, R_PLT32 = 4, R_ABS32 = 10, R_ABS32S = 11, R_ABS8 = 14 };

static struct { u8 *mem, *at; Stencil st[O_COUNT], micro[6000]; u8 *go; Elf elf[2]; } jit;
enum { JIT_SIZE = 64 << 20 };

static void jit_ready(u8 *from) { // from here to jit.at it is written, and can run. What comes next goes on other pages: nobody ever writes where others run
    jit.at = (u8 *)(((uintptr_t)jit.at + 4095) & ~(uintptr_t)4095);
#ifdef _WIN32
    DWORD old;
    VirtualProtect(from, (size_t)(jit.at - from), PAGE_EXECUTE_READ, &old);
#else
    mprotect(from, (size_t)(jit.at - from), PROT_READ | PROT_EXEC);
#endif
}
// One thread compiles at a time: the others do not wait, they go on with the code there is. When it is ready pc->fn changes, a single write. Nothing that
// was published is changed or freed, and each version looks at its data when it is entered: so it does not matter who finds which.
static _Atomic bool ir_busy;
static bool ir_alone(void) { return !atomic_exchange(&ir_busy, true); }
static bool ir_all; // --ir: everything goes through ir_step
static CC int loop_head(Th *, Value *, Ins *), ir_left(Th *, Value *, Ins *);
static void *jit_helper(const char *name) {
    if (!strcmp(name, "ir_left")) return (void *)ir_left;
#define H(ret, fn, args) if (!strcmp(name, #fn)) return (void *)fn;
    HELPERS(H)
#undef H
    return NULL;
}
static _Noreturn void jit_broken(const char *what, const char *name) { fprintf(stderr, "ph: stencil: %s %s\n", what, name); exit(70); }

static u8 *jit_stub(const char *name);
typedef struct { i64 a, b, c, j; const u8 *next, *jump, *leave, *fn; } Holes;
static void jit_put(u8 *to, const Stencil *t, const Holes *h);
static void jit_load(Elf *e, const u8 *elf) {
    const Ehdr *eh = (const Ehdr *)elf;
    const Shdr *sh = (const Shdr *)(elf + eh->sh);
    e->sec = calloc(eh->shn, sizeof(u64));
    u32 nsym = 0;
    const Shdr **rela = calloc(eh->shn, sizeof *rela);
    for (u32 i = 0; i < eh->shn; i++) {
        const Shdr *s = sh + i;
        if (s->type == 4) rela[s->info] = s;
        if (s->type == 2) { e->sym = (const Sym *)(elf + s->off); nsym = (u32)(s->size / sizeof(Sym)); e->str = (const char *)elf + sh[s->link].off; }
        if (s->type == 1 && (s->flags & 7) == 2) { // constants used by the stencils
            jit.at = (u8 *)(((uintptr_t)jit.at + 63) & ~(uintptr_t)63);
            memcpy(jit.at, elf + s->off, s->size);
            e->sec[i] = (u64)jit.at;
            jit.at += s->size;
        }
    }
    for (u32 i = 0; i < nsym; i++) {
        const Sym *s = e->sym + i;
        const char *name = e->str + s->name;
        if (!s->sec || name[1] != '_') continue;
        Stencil t = {elf + sh[s->sec].off + s->val, (u32)s->size, (u32)s->val, .elf = e};
        const Shdr *rel = rela[s->sec];
        if (rel) { // sorted by position: those of this function
            const Rela *all = (const Rela *)(elf + rel->off);
            u32 n = (u32)(rel->size / sizeof(Rela)), lo = 0;
            for (u32 step = 1u << 20; step; step >>= 1) if (lo + step <= n && all[lo + step - 1].off < t.off) lo += step;
            t.rel = all + lo;
            while (lo + t.nrel < n && t.rel[t.nrel].off < t.off + t.size) t.nrel++;
        }
        if (name[0] == 'u') { jit.micro[atoi(name + 2)] = t; continue; }
        for (u32 j = 0; j < t.nrel; j++) // the final jump to the next instruction just falls through
            if (t.rel[j].off == t.off + t.size - 4 && !strcmp(e->str + e->sym[t.rel[j].sym].name, "NEXT") && t.code[t.size - 5] == 0xE9) t.size -= 5;
        for (u32 op = 0; op < O_COUNT; op++) if (!strcmp(name + 2, op_names[op])) jit.st[op] = t;
    }
    free(rela);
}
static u8 *jit_stub(const char *name) { // helpers may be more than 2 GB away: jmp [address]
    static struct { const char *name; u8 *at; } made[64];
    static u32 n;
    for (u32 i = 0; i < n; i++) if (!strcmp(made[i].name, name)) return made[i].at;
    void *fn = jit_helper(name);
    if (!fn || n == 64) jit_broken("unknown symbol", name);
    u8 *p = jit.at;
    memcpy(p, "\xFF\x25\0\0\0\0", 6);
    memcpy(p + 6, &fn, 8);
    jit.at += 16;
    made[n].name = name;
    return made[n++].at = p;
}
static void jit_put(u8 *to, const Stencil *t, const Holes *h) { // copies a stencil and fills it in
    memcpy(to, t->code, t->size);
    for (u32 j = 0; j < t->nrel; j++) {
        const Rela *rel = t->rel + j;
        if (rel->off - t->off >= t->size) continue;
        const Sym *sym = t->elf->sym + rel->sym;
        const char *name = t->elf->str + sym->name;
        u8 *x = to + (rel->off - t->off);
        i64 v = !strcmp(name, "HA") ? h->a : !strcmp(name, "HB") ? h->b : !strcmp(name, "HC") ? h->c : !strcmp(name, "HJ") ? h->j
              : !strcmp(name, "NEXT") ? (i64)h->next : !strcmp(name, "JUMP") ? (i64)h->jump : !strcmp(name, "LEAVE") ? (i64)h->leave : !strcmp(name, "FN") ? (i64)h->fn :
              sym->sec && t->elf->sec[sym->sec] ? (i64)(t->elf->sec[sym->sec] + sym->val) : (i64)jit_stub(name);
        v += rel->add;
        if (rel->type == R_ABS64) { memcpy(x, &v, 8); continue; }
        if (rel->type == R_ABS8) { *x = (u8)v; continue; }
        if (rel->type == R_PC32 || rel->type == R_PLT32) v -= (i64)x;
        else if (rel->type != R_ABS32 && rel->type != R_ABS32S) jit_broken("relocation", name);
        int32_t v32 = (int32_t)v;
        if (v32 != v) jit_broken("operand too large", name);
        memcpy(x, &v32, 4);
    }
}
#include "ir.h"
static void jit_init(void) {
#ifdef _WIN32
    jit.mem = VirtualAlloc(NULL, JIT_SIZE, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
#else
    jit.mem = mmap(NULL, JIT_SIZE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (jit.mem == MAP_FAILED) jit.mem = NULL;
#endif
    if (!jit.mem) jit_broken("memory", "");
    jit.at = jit.mem;
    jit_load(jit.elf, jit_elf);
    jit_load(jit.elf + 1, jit_micro_elf);
    jit_stub("ir_left");
#define H(ret, fn, args) jit_stub(#fn);
    HELPERS(H)
#undef H
    jit.go = jit.at;
    jit.at += 16;
    jit_put(jit.go, jit.micro + ir_first(U_DYN) + 9, &(Holes){0});
}
static struct { Fn *f; Loop *l; Version *v; Value *r; Ins *at; Op was; Th *th; } ir_until; // for a loop inside this one to end
static CC int ir_wake(Th *, Value *, Ins *);
static void ir_forget(void) { if (ir_until.l) ir_until.at->fn = ir_until.was; ir_until.l = NULL; }
static void ir_compile(Th *th, Value **r, Ins **pc, Fn *f, Loop *l, Version *v, int turns) { // runs a little to see what happens, then the loop is compiled for that
    Ins *head = f->code + l->start;
    Value *at = *r;
#ifdef PH_IRDEBUG
    u64 tr = __builtin_ia32_rdtsc();
#endif
    ir_past = &v->past;
    u32 n = 0;
    Task *now = th->now;
    for (; n < 5000 && turns && ir_step(th, r, pc, NULL) && th->now == now && *pc != &th->halt; n++) { // another coroutine, or the end of this one: there is no frame
        turns -= *r < at || (*r == at && (*pc <= head || *pc > f->code + l->end));
        Fn *in = turns && *r >= at ? FRAME(*r)->fn : NULL;
        Loop *x = in ? loop_find(in, *pc) : NULL;
        if (!x || x->once || !x->nver || (*r == at && (x->start <= l->start || x->end > l->end)) || ++x->met < 3) continue;
        x->met = 0; // made already, and seen turning: there is no need to go through it all
        Ins *then = in->code + x->end + 1;
        for (Value *q = *r; q > at; q -= FRAME(q)->delta) then = FRAME(q)->ret; // or through what it calls
        ir_forget();
        ir_until = (__typeof(ir_until)){f, l, v, at, then, then->fn, th};
        ir_until.at->fn = ir_wake;
        return;
    }
#ifdef PH_IRDEBUG
    tr = __builtin_ia32_rdtsc() - tr;
#endif
    Op made = NULL;
    for (int peel = 1; peel >= 0 && !made; peel--) {
#ifdef PH_IRDEBUG
        u64 t0 = __builtin_ia32_rdtsc();
#endif
        bool ok = ir_analyze(th, f, l, peel);
#ifdef PH_IRDEBUG
        u64 t1 = __builtin_ia32_rdtsc();
#endif
#ifdef PH_IRDEBUG
        if (ok && getenv("PH_IRLOG")) { printf("%s:%u\n", f->name, l->start); ir_show(); }
        static int count; if (getenv("PH_IRMAX") && ++count > atoi(getenv("PH_IRMAX"))) ok = false;
#endif
        if (ok) made = ir_code_of(v);
#ifdef PH_IRDEBUG
        if (getenv("PH_IRWHY")) fprintf(stderr, "ir: %s:%u %s version %u try %u, %u blocks, %u stencils, %u spots, %u steps, ran %u, %u optimizer %u code %u kcycles\n", f->name, l->start, made ? "made" : g.why, (u32)(v - l->ver), v->tries, m.nb, m.no, g.ns, g.steps, n, (u32)(tr / 1000), (u32)((t1 - t0) / 1000), (u32)((__builtin_ia32_rdtsc() - t1) / 1000));
#endif
        ir_free();
    }
    if (!made) v->tries = 12; // not again
    if (made) {
        v->made = made;
        for (u32 i = 0; i < ir_nback; i++) { // calls it does not contain: when they return
            Loop *b = loop_find(ir_back[i].f, ir_back[i].pc);
            if (b && b->once && ir_back[i].pc->fn == b->normal && !b->nver) ir_back[i].pc->fn = loop_head;
        }
    }
    head->fn = v->made ? v->made : l->normal;
}
static void ir_loop(Th *th, Value **r, Ins **pc, Fn *f, Loop *l, Version *v, int turns) { ir_compile(th, r, pc, f, l, v, turns); atomic_store(&ir_busy, false); } // after ir_alone
static CC int ir_wake(Th *th, Value *r, Ins *pc) { // it did: now the rest of the turn. Or it is another thread that comes by
    if (ir_alone()) {
        __typeof(ir_until) w = ir_until;
        if (w.th == th) ir_forget();
        if (w.l && w.th == th && r == w.r && FRAME(r)->fn == w.f) { ir_loop(th, &r, &pc, w.f, w.l, w.v, 1); if (!pc) return 0; TAIL pc->fn(th, r, pc); }
        atomic_store(&ir_busy, false);
    }
    TAIL FRAME(r)->fn->base[pc - FRAME(r)->fn->code](th, r, pc);
}
static CC int ir_left(Th *th, Value *r, Ins *exit) { // the code of a loop leaves here: what comes now it had not seen
    Exit *x = (Exit *)exit;
    Ins *pc = x->pc;
    Version *v = x->v;
    if (x->first && x->l->nver < 4 && !ir_fits(x->f, x->l, v, r)) { // just entered, with other data
        x->f->code[x->l->start].fn = loop_head;
        r = (Value *)((char *)r + x->off);
    } else {
        r = (Value *)((char *)r + x->off);
        if (++x->count >= 10u << v->tries && v->tries < 12 && ir_alone()) {
            x->count = 0;
            v->tries++;
            ir_loop(th, &r, &pc, x->f, x->l, v, 1);
            if (!pc) return 0;
        }
    }
    Loop *h = pc != &th->halt && pc >= FRAME(r)->fn->code && pc < FRAME(r)->fn->code + FRAME(r)->fn->ncode ? loop_find(FRAME(r)->fn, pc) : NULL;
    TAIL (h ? h->normal : pc->fn)(th, r, pc);
}
static Op ir_head(Th *th, Value **r, Ins **pc, Fn *f, Loop *l) { // the version for this data, or a new one if it comes often
    for (Version *v = l->ver; v < l->ver + l->nver; v++) if (v->made && ir_fits(f, l, v, *r)) return (*pc)->fn = v->made;
    u32 heat = __atomic_load_n(&l->heat, __ATOMIC_RELAXED) + 1; // other threads count too: if one is lost it does not matter
    __atomic_store_n(&l->heat, heat, __ATOMIC_RELAXED);
    if (heat < 50 || !ir_alone()) return l->normal;
    __atomic_store_n(&l->heat, 0, __ATOMIC_RELAXED);
    for (Version *v = l->ver; v < l->ver + l->nver; v++) if (!v->made) { // it still waits: with what was seen so far
        ir_forget();
        ir_loop(th, r, pc, f, l, v, 0);
        return (*pc)->fn;
    }
    if (l->nver == 4) { atomic_store(&ir_busy, false); return (*pc)->fn = l->ver[3].made ? l->ver[3].made : l->normal; }
    Version *v = l->ver + l->nver++;
    v->kinds = malloc(f->nregs * sizeof(u64));
    bool *alive = ir_alive(f, l->start);
    for (u32 i = 0; i < f->nregs; i++) v->kinds[i] = alive[i] ? ir_kind(*r + i) : 0;
    ir_loop(th, r, pc, f, l, v, 2);
    return *pc ? (*pc)->fn : NULL;
}
static CC int loop_head(Th *th, Value *r, Ins *pc) { // also reached when the data is not of the kind compiled for
    Fn *f = FRAME(r)->fn;
    Op next = ir_head(th, &r, &pc, f, loop_find(f, pc));
    if (!next) return 0;
    TAIL next(th, r, pc);
}

static void jit_fn(Fn *f) {
    size_t size = 0;
    for (u32 i = 0; i < f->ncode; i++) size += jit.st[f->code[i].op].size;
    if (jit.at + size + 2048 > jit.mem + JIT_SIZE) return; // full: stay with the interpreter
    u8 **at = malloc((f->ncode + 1) * sizeof *at), *p;
    for (u32 i = 0; i < f->ncode; i++) if (!jit.st[f->code[i].op].code) jit_broken("missing", op_names[f->code[i].op]);
    p = jit.at;
    for (u32 i = 0; i < f->ncode; i++) { at[i] = p; p += jit.st[f->code[i].op].size; }
    at[f->ncode] = p;
    jit.at = p;
    loops_find(f);
    for (u32 i = 0; i < f->ncode; i++) {
        Ins *in = f->code + i;
        u32 to = jumps(in->op) ? i + (int16_t)in->a : i + 1;
        bool back = to <= i && loop_find(f, f->code + to);
        jit_put(at[i], jit.st + in->op, &(Holes){in->a * 16, in->b * 16, in->c * 16, (int16_t)in->a * 16, at[i + 1], back ? jit.go : at[to], NULL});
        in->fn = (Op)at[i];
    }
    for (u32 i = 0; i < f->nloops; i++) {
        Loop *l = f->loops + i;
        l->normal = (Op)at[l->start];
        if (!l->once || !l->start) f->code[l->start].fn = loop_head;
    }
    f->base = (Op *)at;
}
#endif

// ----------------------------------------------------------------------------------------- AOT

// `ph build` writes C that embeds the source: at startup it is parsed again to get constants and tables, then Ins.fn points to the
// functions compiled here. Each ph function becomes one of C with the same operations one after the other, and so does each version of a
// region. `ph build --run` runs the program once to see which regions matter and what happens in them; without it that is a guess.
#ifdef PH_JIT
static bool is_entry(Fn *f, u32 i) { // where execution comes in, besides the regions: start, after a call, error handlers
    for (u32 at = i ? i - 1 : 0; at <= i; at++) { // the call itself is repeated if the stack grows
        int op = base_op[f->code[at].op];
        if (!i || op == O_CALL || op == O_CALLR || op == O_TCALL) return true;
    }
    for (u32 j = 0; j < f->ntries; j++) if (f->tries[j].target == i) return true;
    return false;
}
static bool aot_made(const Loop *l) { for (u32 i = 0; l && i < l->nver; i++) if (l->ver[i].made) return true; return false; }
static bool aot_guess(Fn *f, const Ins *pc) { // a region the run did not find worth a version, or there was no run
    Loop *l = loop_find(f, f->code + (pc - f->code));
    if (!l || l->asked || aot_made(l) || (l->once && !strcmp(f->name, "{main}"))) return false; // what is there runs once
    if (!l->nver) { l->ver[l->nver++] = (Version){.dry = true, .kinds = malloc(f->nregs * sizeof(u64))}; for (u32 i = 0; i < f->nregs; i++) l->ver->kinds[i] = ANY; }
    for (Version *v = l->ver; v < l->ver + l->nver; v++) v->made = f->code->fn;
    return l->asked = true;
}
static bool aot_region(Th *th, Fn *f, Loop *l, u32 n, u32 at) { // its versions, in functions fn<n>_<at>_<version>
    bool any = false;
    for (Version *v = l->ver; v < l->ver + l->nver; v++) {
        bool done = false;
        ir_guessing = v->dry;
        ir_past = v->past ? &v->past : &ir_guesses;
        ir_turn1 = v->first ? &v->first : NULL;
        for (int peel = 1; peel >= 0 && v->made && !done; peel--) {
            char name[64];
            snprintf(name, sizeof name, "fn%u_%u_%u", n, at, (u32)(v - l->ver));
            long start = ftell(w.o);
            fputs("#if 1\n", w.o);
            done = ir_analyze(th, f, l, peel) && ir_write_c(v, name);
#ifdef PH_IRDEBUG
            if (getenv("PH_IRHIST")) { u32 h[O_COUNT] = {0}, n[O_COUNT] = {0}; for (u32 i = 0; i < g.ns; i++) if (g.s[i]->live) h[g.s[i]->at->w->fn->code[g.s[i]->at->ins].op]++; for (u32 i = 0; i < g.ns; i++) if (g.s[i]->live && !g.s[i]->bi && g.s[i]->at == g.s[i]->at->first) n[g.s[i]->at->w->fn->code[g.s[i]->at->ins].op]++; for (u32 i = 0; i < O_COUNT; i++) if (h[i]) fprintf(stderr, "hist %s %u %u\n", op_names[i], h[i], n[i]); }
            if (getenv("PH_IRHISB")) for (u32 i = 0; i < g.ns; i++) if (g.s[i]->live && !strcmp(op_names[g.s[i]->at->w->fn->code[g.s[i]->at->ins].op], getenv("PH_IRHISB"))) fprintf(stderr, "b %u at %u np %u ins %u\n", g.s[i]->b ? g.s[i]->b->text : 9999, g.s[i]->at->id, g.s[i]->at->np, g.s[i]->at->ins);
            if (getenv("PH_IRWHY")) fprintf(stderr, "%s %s:%u-%u peel %d %s (%s:%u %s): %u instructions, %u blocks, %u steps, %u nodes, %ld kbytes\n", name, f->name, l->start, l->end, peel, done ? "made" : g.why, g.at->w->fn->name, g.at->ins, op_names[g.at->w->fn->code[g.at->ins].op], g.nat, g.ns, g.steps, g.nn, (ftell(w.o) - start) / 1024);
            static int made; if (done && getenv("PH_IRMAX")) { if (made++ >= atoi(getenv("PH_IRMAX"))) done = false; else if (made == atoi(getenv("PH_IRMAX"))) fprintf(stderr, "last: %s %s:%u-%u peel %d\n", name, f->name, l->start, l->end, peel); }
#endif
            fputs("#endif\n", w.o);
            if (!done) { fseek(w.o, start, SEEK_SET); fputs("#if 0\n", w.o); fseek(w.o, 0, SEEK_END); }
            ir_free();
            peel += g.again;
        }
        if (!done) v->made = NULL;
        for (u32 i = 0; done && i < ir_nback; i++) aot_guess(ir_back[i].f, ir_back[i].pc); // calls it leaves out: when they return
        any |= done;
    }
    return any;
}
static void aot_name(int at) { // how to find an address when the program begins
    const Name *n = ir_names.n + at;
    fprintf(w.o, "    at[%d] = ", at);
    if (n->what == AT_LOADED) fprintf(w.o, "*(u8_ *)(at[%u] + %lld);\n", n->id, (long long)n->off);
    else fprintf(w.o, "(u64)th->vm->%s[%u]%s;\n", n->what == AT_TYPE ? "types" : "fns", n->id, n->what == AT_K ? "->k" : n->what == AT_CODE ? "->code" : n->what == AT_SIG ? "->c->sig" : "");
}
static void aot_write(Th *th, FILE *o, u32 nfns, u32 ntypes) { // functions and types there were before it ran
    u32 num[nfns + 1], n = 0;
    bool *enter[nfns + 1];
    w.o = o; w.num = num; w.enter = enter;
    ir_names.on = true; ir_names.fns = nfns; ir_names.types = ntypes; ir_names.nn = 1;
    fprintf(o, "#define PH_C\n#include \"ph.h\"\n");
    for (u32 i = 0; i < th->vm->nunits; i++) fprintf(o, "static const char src%u[] = {\n#embed \"%s\" suffix(,)\n0};\n", i, th->vm->units[i]->file);
    fprintf(o, "const File ph_files[] = {");
    for (u32 i = 0; i < th->vm->nunits; i++) fprintf(o, "{\"%s\", src%u, sizeof src%u - 1}, ", th->vm->units[i]->file, i, i);
    fprintf(o, "};\nconst u32 ph_nfiles = %u;\n", th->vm->nunits);
    for (u32 fi = 0; fi < nfns; fi++) {
        Fn *f = th->vm->fns[fi];
        num[fi] = n;
        if (!f->loops && !f->native) loops_find(f);
        for (Loop *l = f->loops; l < f->loops + f->nloops; l++) if (!l->once || !l->start) aot_guess(f, f->code + l->start);
        enter[fi] = calloc(f->ncode + 1, 1);
        if (!f->native) fprintf(o, "static CC int fn%u(Th *, Value *, Ins *); // %s\n", n++, f->name);
    }
    long size = ftell(o);
    fprintf(o, "static u64 at[%10u]; // where things are in this process\n", 1);
    bool **done = calloc(nfns, sizeof *done);
    for (bool more = true; more; ) { // one may ask for others
        more = false;
        for (u32 fi = 0; fi < nfns; fi++) for (u32 i = 0; i < th->vm->fns[fi]->nloops; i++) {
            Loop *l = th->vm->fns[fi]->loops + i;
            if (!done[fi]) done[fi] = calloc(th->vm->fns[fi]->nloops, 1);
            if (!aot_made(l) || done[fi][i]) continue;
            more = done[fi][i] = true;
            enter[fi][l->start] |= aot_region(th, th->vm->fns[fi], l, num[fi], i);
        }
    }
    for (u32 fi = 0; fi < nfns; fi++) {
        Fn *f = th->vm->fns[fi];
        if (f->native) continue;
        n = num[fi];
        fprintf(o, "\n// %s\nstatic const Value k%u[] = {{0}", f->name, n); // numbers, where clang can see them
        for (u32 i = 0; i < f->nk; i++) fprintf(o, ", {.i = (i64)%lluull, .t = %u, .x = %u}", f->k[i].t <= T_FLT ? (unsigned long long)f->k[i].i : 0ull, f->k[i].t <= T_FLT ? f->k[i].t : 0, f->k[i].t <= T_FLT ? f->k[i].x : 0);
        fprintf(o, "};\nstatic CC int fn%u(Th *th, Value *r, Ins *pc) {\n    Ins *p = FRAME(r)->fn->code; Value *k = FRAME(r)->k; (void)k;\n    switch (pc - p) {\n", n);
        for (u32 i = 0; i < f->ncode; i++) if (enter[fi][i] || is_entry(f, i)) fprintf(o, "    case %u: goto L%u;\n", i, i);
        fprintf(o, "    default: __builtin_unreachable();\n    }\n");
        for (u32 i = 0; i < f->ncode; i++) {
            Ins *in = f->code + i;
            const char *name = op_names[in->op];
            int len = (int)strlen(name);
            bool k = len > 2 && !strcmp(name + len - 2, "_K");
            fprintf(o, "L%u: AOT(op_%.*s(th, r, p + %u, r + %u, r + %u, ", i, k ? len - 2 : len, name, i, in->a, in->b);
            if (k && f->k[in->c].t <= T_FLT) fprintf(o, "(Value *)k%u + %u", n, in->c + 1);
            else fprintf(o, "%s + %u", k ? "k" : "r", in->c);
            u32 to = jumps(in->op) ? i + (int16_t)in->a : i + 1;
            Loop *l = to <= i ? loop_find(f, f->code + to) : NULL;
            fprintf(o, "), L%u, %c%u)\n", i + 1, aot_made(l) ? 'B' : 'L', to);
        }
        for (Loop *l = f->loops; l < f->loops + f->nloops; l++) if (!l->once && aot_made(l)) fprintf(o, "B%u:; pc = p + %u; TAIL pc->fn(th, r, pc);\n", l->start, l->start);
        fprintf(o, "L%u: __builtin_unreachable();\n}\n", f->ncode);
    }
    fprintf(o, "\nvoid ph_begin(Th *th) {\n");
    memset(&g, 0, sizeof g); g.th = th; // only for the names
    for (u32 fi = 0; fi < nfns; fi++) for (u32 i = 0; i < th->vm->fns[fi]->nloops; i++) {
        Fn *f = th->vm->fns[fi];
        Loop *l = f->loops + i;
        for (Version *v = l->ver; v < l->ver + l->nver; v++) if (v->made) {
            for (u32 j = 0; j < f->nregs; j++) if (v->kinds[j] >> 8 && !ir_guessed(v->kinds[j] >> 8)) v->kinds[j] = ANY; // gives it a name. Without, it is a type that only exists later
        }
    }
    for (u32 i = 1; i < ir_names.nn; i++) aot_name((int)i);
    for (u32 fi = 0; fi < nfns; fi++) {
        Fn *f = th->vm->fns[fi];
        if (!f->native) fprintf(o, "    for (u32 i = 0; i < th->vm->fns[%u]->ncode; i++) th->vm->fns[%u]->code[i].fn = fn%u;\n", fi, fi, num[fi]);
        for (Loop *l = f->loops; l < f->loops + f->nloops; l++) for (Version *v = l->ver; v < l->ver + l->nver; v++) if (v->made) {
            fprintf(o, "    ph_made(th, %u, %u, fn%u_%u_%u, (const u64[]){", fi, l->start, num[fi], (u32)(l - f->loops), (u32)(v - l->ver));
            for (u32 j = 0; j < f->nregs; j++) {
                u64 k = v->kinds[j];
                u32 at = 1;
                while (at < ir_names.nn && ir_names.n[at].at != k >> 8) at++;
                if (k >> 8) fprintf(o, "at[%u] << 8 | ", at);
                fprintf(o, "%u, ", (u32)(k & 255));
            }
            fprintf(o, "});\n");
        }
        free(enter[fi]);
    }
    fprintf(o, "}\n");
    fseek(o, size, SEEK_SET);
    fprintf(o, "static u64 at[%10u];", ir_names.nn);
    fseek(o, 0, SEEK_END);
}
#elif defined PH_AOT
CC int loop_head(Th *th, Value *r, Ins *pc) { // the version for this data
    Fn *f = FRAME(r)->fn;
    Loop *l = loop_find(f, pc);
    Op next = l->normal;
    for (Version *v = l->ver; v < l->ver + l->nver; v++) if (ir_fits(f, l, v, r)) next = pc->fn = v->made;
    TAIL next(th, r, pc);
}
void ph_made(Th *th, u32 fn, u32 start, Op made, const u64 *kinds) {
    Fn *f = th->vm->fns[fn];
    if (!f->loops) loops_find(f);
    Ins *pc = f->code + start;
    Loop *l = loop_find(f, pc);
    if (!l->nver) l->normal = pc->fn;
    l->ver[l->nver++] = (Version){.made = made, .kinds = memcpy(malloc(f->nregs * sizeof(u64)), kinds, f->nregs * sizeof(u64))};
    pc->fn = l->nver == 1 ? made : loop_head;
}
#endif

// ------------------------------------------------------------------------------ loading and VM

static bool load(Th *th, Unit *u, const char *src, size_t len, bool text) { // false: message in th->msg
    Parser *p = mem(th, NULL, sizeof *p);
    *p = (Parser){.th = th, .unit = u, .file = u->file, .src = src, .pos = src, .end = src + len, .line = 1, .code = !text};
    Scope top = {.fn = fn_new(th, "{main}", u->file)};
    bool ok = false;
    u->main = function_value(th, top.fn);
    u->loading = true;
    if (!setjmp(p->fail)) {
        p->scope = &top;
        local(p, "argv", u->loose ? 0 : 4); // the variables of whoever includes the file; of the first one, what the program was called with
        top.vars[0].assigned = true;
        top.fn->nparams = 1;
        next(p);
        Node *n = node(p, S_BLOCK, NULL, NULL), **tail = &n->a;
        while (p->tok != T_END) if ((*tail = statement(p))) tail = &(*tail)->next;
        scope_end(p, &top, n);
        if (u->names->names.a) EACH(u->names->names.a, i, v) {
            const char *name = key_at(u->names->names.a, i).s->s;
            if (*name != '$' && *name != '#' && as_type(v) && !as_type(v)->known) fail(p, as_type(v)->line, "type %s is never defined", name);
        }
        if (u->loose) {
            u->nvars = top.nvars - 1;
            u->vars = keep(th, u->nvars * sizeof *u->vars + 1);
            u->needs = keep(th, u->nvars + 1);
            for (u32 i = 0; i < u->nvars; i++) {
                u->vars[i] = strcpy(keep(th, strlen(top.vars[i + 1].name) + 1), top.vars[i + 1].name);
                u->needs[i] = !top.vars[i + 1].assigned;
            }
        }
        for (u32 i = 0; i < p->ntodo; i++) {
            Todo *t = &p->todo[i];
            Fn *f = t->s.fn;
            Gen g = {.p = p, .th = th, .f = f, .s = &t->s, .nloc = t->s.nvars, .top = t->s.nvars};
            f->nregs = f->nlocals = f->nheld = (u16)t->s.nvars;
            if (f->nmin == f->nparams && !f->ncap) f->exact = f->nparams | (f->refs ? REFS : 0);
            if (f == top.fn) for (u32 j = 0; j < u->nvars; j++) emit(&g, O_GET_K, j + 1, 0, constant(&g, str_lit(th, u->vars[j])));
            list(&g, t->body);
            bool end = !f->ncode || (base_op[f->code[f->ncode - 1].op] != O_RET && base_op[f->code[f->ncode - 1].op] != O_RETR); // can it get there?
            for (u32 j = 0; j < f->ncode; j++) end |= jumps(f->code[j].op) && j + (u32)(int)(int16_t)f->code[j].a == f->ncode;
            for (u32 j = 0; j < f->ntries; j++) end |= f->tries[j].target == f->ncode;
            u32 r = reserve(&g, 1);
            if (end && f->ret) converted(&g, &(Node){.kind = N_LIT}, f->ret, r, r);
            else if (end) emit(&g, O_MOV_K, r, 0, constant(&g, NIL));
            if (end) emit(&g, f->refs ? O_RETR : O_RET, r, 0, 0);
            for (u32 j = 0; j < f->ncode; j++) f->code[j].fn = interp[f->code[j].op];
        }
        ok = true;
    }
    u->loading = false;
    fix_fns(th->vm, top.fn->id, false);
    if (u->names->names.t) fix_in(u->names->names.a, false);
    memset(th->found, 0, sizeof th->found);
    for (u32 i = 0; i < p->ntexts; i++) drop(th, STR(p->texts[i]));
    unmem(th, p->texts);
    unmem(th, p->todo);
    for (Chunk *c = p->mem; c;) { Chunk *nx = c->next; unmem(th, c); c = nx; }
    unmem(th, p);
    return ok;
}
// ---- the library. A function made in C is described as in the manual of PHP, and gets values that are already of those types; one made in ph is its source.
// Each comes into being when a program names it.
typedef struct { const char *sig; Native fn; } Std; // a sig that starts with ! is of a function that is not pure: it waits, or looks at or changes something else than its arguments. The others are also run while a program is compiled, to see what they give
#include "stdlib.c"
#ifdef PH_X
#include "stdlibx.c"
#endif
static const struct { const Std *fns; u32 nfns; const StdConst *consts; u32 nconsts; } std_sets[] = {
#define SET(name) {name##_fns, sizeof name##_fns / sizeof *name##_fns, name##_consts, sizeof name##_consts / sizeof *name##_consts}
    SET(std),
#ifdef PH_X
    SET(stdx),
#endif
#undef SET
};
#define EACH_STD(kind, x) for (u32 s_ = 0; s_ < sizeof std_sets / sizeof *std_sets; s_++) for (const __typeof__(*std_sets->kind) *x = std_sets[s_].kind; x < std_sets[s_].kind + std_sets[s_].n##kind; x++)

static const StdConst *std_const(const char *name, size_t n) {
    EACH_STD(consts, c) if (!strncmp(c->name, name, n) && !c->name[n]) return c;
#ifdef PH_X
    return curl_const(name, n);
#else
    return NULL;
#endif
}
static Value std_value(Th *th, const StdConst *c) { return c->text ? str_lit(th, c->text) : c->v; }
enum { K_PATH = 1 << (T_MEM + 1) }; // text that C sees as a name: no zeros inside
static u32 std_kinds(const char *s, size_t n) { // int|string, ?array
    static const struct { const char *name; u32 bits; } kinds[] = {{"int", 1 << T_INT}, {"float", 1 << T_FLT}, {"string", 1 << T_STR}, {"bool", 1 << T_BOOL}, {"false", 1 << T_BOOL}, {"true", 1 << T_BOOL}, {"null", 1 << T_NULL}, {"void", 1 << T_NULL},
        {"array", 1 << T_ARR}, {"callable", 1 << T_FN | 1 << T_STR}, {"object", 1 << T_MEM}, {"resource", 1 << T_MEM | 1 << T_INT}, {"path", 1 << T_STR | K_PATH}, {"mixed", (1 << (T_MEM + 1)) - 1}};
    u32 bits = 0;
    if (n && *s == '?') { bits = 1 << T_NULL; s++; n--; }
    for (size_t k; n; s += k, n -= k) {
        for (k = 0; k < n && s[k] != '|';) k++;
        u32 one = 0;
        for (u32 i = 0; i < sizeof kinds / sizeof *kinds; i++) if (strlen(kinds[i].name) == k && !memcmp(kinds[i].name, s, k)) one = kinds[i].bits;
        if (!one) { fprintf(stderr, "ph: %.*s is not a type\n", (int)k, s); exit(70); }
        bits |= one;
        k += k < n;
    }
    return bits;
}
static Fn *std_make(Th *th, const Std *std) {
    const char *s = std->sig;
    bool pure = *s != '!';
    s += !pure;
    size_t n = strcspn(s, "(");
    Fn *f = fn_new(th, memcpy(keep(th, n + 1), s, n), "");
    f->native = std->fn; f->pure = pure;
    s += n + 1;
    u32 room = 1;
    for (const char *c = s; *c && *c != ')'; c++) room += *c == '$';
    f->params = keep(th, room * sizeof(Param));
    while (*s != ')') { // ?int &$name = 1,
        Param *p = f->params + f->nparams;
        n = strcspn(s, " ");
        p->kinds = std_kinds(s, n);
        p->type = memcpy(keep(th, n + 1), s, n);
        s += n + 1;
        if (*s == '&') { f->refs |= 1ull << f->nparams; s++; }
        if (*s == '.') { f->more = true; s += 3; }
        n = strcspn(++s, " ,)");
        p->name = memcpy(keep(th, n + 1), s, n);
        s += n;
        if ((p->has = !strncmp(s, " = ", 3))) {
            s += 3;
            if (*s == '"') {
                Str *t = str_new(th, "", 0);
                for (s++; *s != '"'; s++) {
                    char k = *s == '\\' ? *++s : 0, c = !k ? *s : k == 'n' ? '\n' : k == 'r' ? '\r' : k == 't' ? '\t' : k == 'v' ? '\v' : k == 'f' ? '\f' : k == '0' ? 0 : k;
                    t = str_add(th, t, &c, 1);
                }
                s++;
                p->def = STR(t);
            }
            else if (*s == '[') { p->def = ARR(arr_new(th)); s += 2; }
            else {
                n = strcspn(s, ",)");
                const StdConst *c = std_const(s, n);
                p->def = c ? std_value(th, c) : !strncmp(s, "undef", 5) ? (Value){.t = T_UNDEF} : !strncmp(s, "null", 4) ? NIL : !strncmp(s, "true", 4) ? BOOL(1) : !strncmp(s, "false", 5) ? BOOL(0) : memchr(s, '.', n) ? FLT(strtod(s, NULL)) : INT(strtoll(s, NULL, 0));
                s += n;
            }
        } else if (!f->more) f->nmin = (u16)(f->nparams + 1);
        fix(&p->def, false); // threads can be here already
        f->nparams++;
        if (*s == ',') s += 2;
    }
    u32 gives = std_kinds(s + 3, strlen(s + 3));
    f->gives = gives == 1 << T_STR ? T_STR : gives == 1 << T_INT ? T_INT : gives == 1 << T_FLT ? T_FLT : gives == 1 << T_BOOL ? T_BOOL : gives == 1 << T_NULL ? T_NULL : T_UNDEF;
    return f;
}
static void std_load(Th *th, const char *s) { // what is in ph
    Unit *u = keep(th, sizeof *u);
    *u = (Unit){.file = "prelude", .names = th->vm->root};
    if (!load(th, u, s, strlen(s), false)) { fprintf(stderr, "%s\n", th->msg); exit(70); }
}
static Value *std_get(Th *th, const char *name) { // it comes into being now
    size_t n = strlen(name);
    if (!n) return NULL;
    EACH_STD(fns, std) {
        const char *s = std->sig + (*std->sig == '!');
        if (!std->fn) s += 3; // fn name(
        if (*s != *name || strncmp(s, name, n) || s[n] != '(' || !strncmp(s + n, "(object $this", 13)) continue; // a method is only of its things
        if (std->fn) define(th, th->vm->root, strcpy(keep(th, n + 1), name), std_make(th, std));
        else std_load(th, s - 3);
        return names_get(th->vm->root, name);
    }
    return NULL;
}
static Value *std_method(Th *th, Type *t, const char *name) { // of a thing of C, or of an array of a type of the library, whose methods are in ph
    size_t n = strlen(t->name), m = strlen(name);
    EACH_STD(fns, std) {
        const char *s = std->fn ? std->sig + (*std->sig == '!') : std->sig + 3; // fn name(
        if (!std->fn == !!t->end || strncmp(s, t->name, n) || s[n] != '.' || strncmp(s + n + 1, name, m) || s[n + 1 + m] != '(') continue;
        if (std->fn) define(th, t, strcpy(keep(th, m + 1), name), std_make(th, std)); else std_load(th, s - 3);
        memset(th->found, 0, sizeof th->found); // the names may have moved
        return names_get(t, name);
    }
    return NULL;
}
static Clo *fn_called(Th *th, const char *name) { // a function given by its name, as a text
    names_lock(th, true);
    Value *v = names_get(th->vm->root, name);
    if (!v) v = std_get(th, name);
    for (u32 i = 0; i < th->vm->nunits && !v; i++) v = names_get(th->vm->units[i]->names, name);
    Clo *f = v && v->t == T_FN ? v->f : NULL;
    names_lock(th, false);
    return f;
}
static bool std_as(Th *th, u32 kinds, Value *v) { // converts as PHP does
    enum { I = 1 << T_INT, F = 1 << T_FLT, S = 1 << T_STR, B = 1 << T_BOOL, RESOURCE = 1 << T_MEM | I };
    Value x = *v;
    u32 t = v->t;
    if (t == T_NULL && !(kinds & (I | F | S | B))) return false;
    if (t > T_STR || (kinds & ~(1u << T_NULL)) == RESOURCE) return false; // or the false of an fopen that failed would be 0, that is STDIN
    if (t != T_NULL && kinds & (I | F)) {
        bool good = t != T_STR || str_num(v->s, &x) == 2;
        if (x.t == T_BOOL) x.t = T_INT;
        if (good && x.t == T_FLT && !(kinds & F)) {
            i64 i;
            good = to_int(x, &i) && !(kinds & S && (double)i != x.d);
            x = INT(i);
        }
        if (good && x.t == T_INT && !(kinds & I)) x = FLT((double)x.i);
        if (good) return set(th, v, x), true;
    }
    if (t == T_NULL) x = kinds & S ? STR(str_new(th, "", 0)) : kinds & I ? INT(0) : kinds & F ? FLT(0) : BOOL(0);
    else if (kinds & S) x = STR(to_str(th, v));
    else if (kinds & B) x = BOOL(ph_truth(v));
    else return false;
    set(th, v, x);
    return true;
}
static bool std_args(Th *th, Fn *f, u32 *count, Value *v) { // the arguments of a native function, as it wants them. False: the error is in th->err
    u32 n = *count, most = f->nparams, self = most && !strcmp(f->params->name, "this"); // is not counted
    if (n < f->nmin || (n > most && !f->more)) {
        u32 want = n < f->nmin ? f->nmin : most;
        set(th, &th->err, error_new(th, "ArgumentCountError", "%s() expects %s %u argument%s, %u given", f->name, f->nmin == most && !f->more ? "exactly" : n < f->nmin ? "at least" : "at most", want - self, want - self == 1 ? "" : "s", n - self));
        return false;
    }
    for (u32 i = 0; i < n; i++) {
        Param *p = f->params + (i < most ? i : most - 1);
        if (v[i].t == T_UNDEF && v[i].i == 1) { v[i] = copy(p->def); continue; }
        if (LIKELY(p->kinds >> v[i].t & 1) || std_as(th, p->kinds, v + i)) {
            if (LIKELY(!(p->kinds & K_PATH)) || !memchr(v[i].s->s, 0, v[i].s->len)) continue;
            set(th, &th->err, error_new(th, "ValueError", "%s(): Argument #%u ($%s) must not contain any null bytes", f->name, i + 1 - self, p->name));
            return false;
        }
        bool named = !(f->more && i >= most - 1);
        set(th, &th->err, error_new(th, "TypeError", "%s(): Argument #%u%s%s%s must be of type %s, %s given", f->name, i + 1 - self, named ? " ($" : "", named ? p->name : "", named ? ")" : "", p->kinds & K_PATH ? "string" : p->type, v[i].t == T_MEM ? v[i].m->type->name : v[i].t == T_BOOL ? v[i].i ? "true" : "false" : type_names[v[i].t]));
        return false;
    }
    for (; n < most - f->more; n++) v[n] = copy(f->params[n].def);
    *count = n;
    return true;
}
#ifdef PH_AOT
extern const File ph_files[]; // the first one is the program
extern const u32 ph_nfiles;
static char *file_read(const char *file, size_t *len) {
    for (u32 i = 0; i < ph_nfiles; i++) if (!strcmp(ph_files[i].name, file))
        return *len = ph_files[i].len, memcpy(malloc(*len + 1), ph_files[i].src, *len);
    return NULL;
}
#else
#define disk_read file_read
#endif
static char *disk_read(const char *file, size_t *len) {
    FILE *in = fopen(file, "rb");
    if (!in) return NULL;
    size_t cap = 1 << 16;
    char *src = malloc(cap);
    *len = 0;
    for (size_t got; (got = fread(src + *len, 1, cap - *len, in)) > 0;) if ((*len += got) == cap) src = realloc(src, cap *= 2);
    fclose(in);
    return src;
}
static Unit *unit_load(Th *th, const char *file, bool loose) { // NULL: message in th->msg
    size_t len, n = strlen(file);
    char *src = file_read(file, &len);
    if (!src) { snprintf(th->msg, sizeof th->msg, "ph: cannot open %s", file); return NULL; }
    Unit *u = keep(th, sizeof *u);
    *u = (Unit){.file = file, .names = type_new(th, file, K_FILE), .loose = loose};
    WIDEN(th, th->vm->units, th->vm->nunits);
    th->vm->units[th->vm->nunits++] = u;
    bool ok = n > 2 && (!strcmp(file + n - 2, ".h") || !strcmp(file + n - 2, ".c")) ? header(th, u, src, len) : load(th, u, src, len, n > 6 && !strcmp(file + n - 6, ".phtml"));
    free(src);
    return ok ? u : NULL;
}
static const char *path_from(Th *th, const char *file, const char *path) { // path as written in file; one form for each file
    const char *slash = strrchr(file, '/');
    bool whole = path[0] == '/' || (path[0] && path[1] == ':');
    size_t dir = whole || !slash ? 0 : (size_t)(slash - file) + 1, n = 0;
    char *r = keep(th, dir + strlen(path) + 1);
    memcpy(r, file, dir);
    strcpy(r + dir, path);
    for (char *s = r; *s; s++) if (*s == '\\') *s = '/';
    for (char *s = r; *s;) { // a/./b, a/../b
        size_t part = strcspn(s, "/"), next = part + (s[part] == '/');
        bool up = part == 2 && !memcmp(s, "..", 2) && n && !(n >= 3 && !memcmp(r + n - 3, "../", 3)) && !(n == 1 && r[0] == '/');
        if (up) for (n--; n && r[n - 1] != '/';) n--;
        else if (part != 1 || *s != '.') { memmove(r + n, s, next); n += next; }
        s += next;
    }
    r[n] = 0;
    return r;
}
static Node *include(Parser *p, bool loose) { // after the word: "path" as Name
    Th *th = p->th;
    u32 line = p->tline;
    if (p->tok != T_QUOTE) unexpected(p, "a path in quotes");
    Node *path = quoted(p), *n = node(p, N_UNIT, NULL, NULL);
    if (path->kind != N_LIT) fail(p, line, "the path must be known when compiling, for now");
    const char *file = path_from(th, p->file, path->v.s->s);
    Unit *u = NULL;
    for (u32 i = 0; i < th->vm->nunits; i++) if (!strcmp(th->vm->units[i]->file, file)) u = th->vm->units[i];
    if (u && u->loading) fail(p, line, "%s requires a file that is already requiring it", file);
    if (u && u->loose != loose) fail(p, line, "%s is used both with include and with require", file);
    bool first = !u;
    if (first && !(u = unit_load(th, file, loose))) {
        if (!strncmp(th->msg, "ph:", 3)) fail(p, line, "cannot open %s", file);
        longjmp(p->fail, 1); // the message is about the other file
    }
    for (n->op = 0; th->vm->units[n->op] != u;) n->op++;
    Arr *from = u->names->names.a;
    if (is(p, "as") && !ahead(p, '$') && !ahead(p, '[')) {
        next(p);
        const char *name = word(p, "a name");
        Value *old = names_get(p->unit->names, name);
        if (old && as_type(old) != u->names) fail(p, line, "%s already exists", name);
        arr_put(th, writable(th, &p->unit->names->names), name, TYPE(u->names));
    } else if (from) EACH(from, i, v) {
        const char *name = key_at(from, i).s->s;
        Value *old = names_get(p->unit->names, name);
        if (*name == '$') continue;
        if (old && (old->t != v->t || old->i != v->i)) fail(p, line, "%s already exists: use require \"...\" as Name", name);
        arr_put(th, writable(th, &p->unit->names->names), name, copy(*v));
    }
    if (!u->main && loose) fail(p, line, "a C header goes with require");
    if (!loose) return first && u->main ? n : NULL;
    n->a = node(p, N_ARR, NULL, NULL);
    for (u32 i = 0; i < u->nvars; i++) if (u->needs[i]) {
        Node *item = node(p, N_ARR, literal(p, str_lit(th, u->vars[i])), var_node(p, u->vars[i], (u32)strlen(u->vars[i])));
        item->next = n->a->a; n->a->a = item;
    }
    return n;
}
#ifdef PH_IRDEBUG
#define IRSHOW if (getenv("PH_IROP")) ir_print((u32)atoi(getenv("PH_IROP")));
#else
#define IRSHOW
#endif
static void go(Th *th) { // until a coroutine ends, or all wait
#if defined PH_JIT && !defined PH_AOT
    IRSHOW
    Value *r = th->r;
    Ins *pc = th->pc;
    while (ir_all && ir_step(th, &r, &pc, NULL)) {}
    if (ir_all && pc) { fprintf(stderr, "cannot: %s\n", op_names[pc->op]); exit(70); }
    if (ir_all) return;
#endif
    th->pc->fn(th, th->r, th->pc);
}
static void ph_def(Th *th, PhDef d) { // a function made in C
    Fn *f = fn_new(th, d.name, "");
    f->native = d.fn; f->gives = d.gives; f->pure = d.pure;
    f->nmin = (u16)d.min; f->nparams = (u16)d.max;
    const char *dot = strchr(d.name, '.');
    Type *in = th->vm->root;
    if (dot) {
        char *name = memcpy(memset(keep(th, (size_t)(dot - d.name) + 1), 0, (size_t)(dot - d.name) + 1), d.name, (size_t)(dot - d.name));
        Value *v = names_get(th->vm->root, name);
        if (!v) { arr_put(th, writable(th, &th->vm->root->names), name, TYPE(type_new(th, name, K_FILE))); v = names_get(th->vm->root, name); }
        in = as_type(v);
    }
    define(th, in, dot ? dot + 1 : d.name, f);
}
static Fn *ph_load(Th *th, const char *file) { Unit *u = unit_load(th, path_from(th, "", file), false); return u && u->main ? u->main->fn : NULL; } // NULL: message in th->msg
static void ph_start(Th *th, Fn *f) { Task *t = co_new(th, &(Clo){.fn = f}, STACK, th->home, th->screen); t->r[0] = copy(th->vm->argv); wake(th, t, NIL, false); } // the program: it goes on with ph_run or ph_loop
static Th *th_new(Vm *vm) { // for a thread that is going to run ph
    Th *th = calloc(1, sizeof *th);
    th->vm = vm;
    th->halt = (Ins){.fn = i_HALT, .op = O_HALT};
    th->last = &th->ready;
    th->sys = calloc(1, sizeof *th->sys);
    th->sys->until = -1;
    os_new(th->sys);
    atomic_store_explicit(&th->here, &here, memory_order_relaxed);
    ph_add(th, (PhLoop){.wait = os_wait});
    th->out = th->screen = out_new(th, NULL);
    GROW(th, th->state, th->nstate);
    th->state[th->nstate++] = NIL;
    th->globals = th->home = take(th, sizeof(Box));
    *th->home = (Box){1, NIL};
    pthread_mutex_lock(&vm->pool->lock);
    th->next = vm->pool->all; vm->pool->all = th;
    pthread_mutex_unlock(&vm->pool->lock);
    return th;
}
static Th *ph_new(void) { // a program without functions, yet, and its first thread
#ifdef _WIN32
    _setmode(_fileno(stdout), _O_BINARY);
    _setmode(_fileno(stderr), _O_BINARY);
#endif
    static pthread_once_t once = PTHREAD_ONCE_INIT;
    pthread_once(&once, tens_make);
    Vm *vm = calloc(1, sizeof *vm);
    Pool *s = vm->pool = calloc(1, sizeof *s);
    s->last = &s->work;
    s->most = 256;
    pthread_mutexattr_t again;
    pthread_mutexattr_init(&again);
    pthread_mutexattr_settype(&again, PTHREAD_MUTEX_RECURSIVE);
    pthread_mutex_init(&s->names, &again); pthread_mutexattr_destroy(&again);
    pthread_mutex_init(&s->lock, NULL); pthread_cond_init(&s->more, NULL); pthread_cond_init(&s->gone, NULL);
    Th *th = th_new(vm);
    vm->root = type_new(th, "ph", K_FILE);
    arr_put(th, writable(th, &vm->root->names), "$globals", INT(0));
    static const char *const base[] = {"Null", "Bool", "Int", "Float", NULL, "Str", "Array", "Function"};
    for (u32 i = 0; i < sizeof base / sizeof *base; i++) if (base[i]) {
        vm->base[i] = type_new(th, base[i], K_TYPE);
        vm->base[i]->known = true;
        arr_put(th, writable(th, &vm->root->names), base[i], TYPE(vm->base[i]));
    }
    for (u32 i = 0; i < sizeof natives / sizeof *natives; i++) ph_def(th, natives[i]);
    vm->task = names_get(vm->root, "{task}")->f->fn;
    vm->done = names_get(vm->root, "{done}")->f->fn;
    vm->apply = names_get(vm->root, "{apply}")->f->fn;
    vm->apart = names_get(vm->root, "{apart}")->f->fn;
    Unit *u = keep(th, sizeof *u);
    *u = (Unit){.file = "prelude", .names = vm->root};
    if (!load(th, u, prelude, sizeof prelude - 1, false)) { fputs(th->msg, stderr); exit(70); }
    return th;
}
static void th_end(Th *th) { // what a thread had, but for the memory: other values may be there
    drop(th, th->err);
    drop(th, th->cell); drop(th, th->owner[0]); drop(th, th->owner[1]);
    drop(th, th->kept);
    backs_left(th, true);
    while (atomic_load(&th->sys->in)) done_take(th); // who asked something gets zero, and goes on; the jobs that nobody waited for
    box_drop(th, th->home);
    for (Value *p; (p = th->unused); unmem(th, p)) th->unused = (Value *)(intptr_t)p->i;
    if (th->sheet) drop(th, STR(th->sheet));
    for (u32 i = 0; i < th->nstate; i++) drop(th, th->state[i]);
    unmem(th, th->state);
#ifdef PH_X
    stdx_end(th);
#endif
    out_drop(th, th->screen);
    unmem(th, th->tasks);
    unmem(th, th->timers);
    unmem(th, th->sys->lib);
    os_free(th->sys);
    free(th->sys);
    for (u32 i = 0; i < 64; i++) if (th->names[i]) unname(th, th->names[i]);
    unmem(th, th->stack);
}
static i64 ph_end(Th *th) { // returns the blocks left: zero if the reference counts are right
    Vm *vm = th->vm;
    Pool *s = vm->pool;
    backs_left(th, true);
    done_take(th); // or a thread would wait for us
    pthread_mutex_lock(&s->lock);
    s->quit = true;
    pthread_cond_broadcast(&s->more);
    while (s->threads) pthread_cond_wait(&s->gone, &s->lock);
    pthread_mutex_unlock(&s->lock);
    for (Th *t = s->all; t; t = t->next) th_end(t);
    for (int end = 0; end < 2; end++) { // the program
        fix_fns(vm, 0, end);
        for (u32 i = 0; i < vm->ntypes; i++) if (vm->types[i]->names.t) fix_in(vm->types[i]->names.a, end);
        for (u32 i = 0; i < vm->nheld; i++) fix_names(vm->held[i], end);
    }
    for (u32 i = 0; i < vm->nfns; i++) {
        Fn *f = vm->fns[i];
        for (u32 j = 0; j < f->nk; j++) drop(th, f->k[j]);
        for (u32 j = 0; j < f->nparams && f->params; j++) drop(th, f->params[j].def);
        unmem(th, f->k); unmem(th, f->code); unmem(th, f->line); unmem(th, f->cap); unmem(th, f->tries);
        free(f->loops); free(f->base);
        unmem(th, f);
    }
    for (u32 i = 0; i < vm->ntypes; i++) { drop(th, vm->types[i]->names); unmem(th, vm->types[i]->list); }
    drop(th, vm->words); drop(th, vm->argv);
    for (u32 i = 0; i < vm->nheld; i++) unname(th, vm->held[i]);
    unmem(th, vm->held);
    i64 live = 0;
    for (Th *t = s->all, *next; t; t = next) {
        next = t->next;
        for (u32 i = 0; i < t->nown; i++) unmem(t, t->own[i]);
        unmem(t, t->own);
        live += t->live;
        free(t);
    }
    pthread_mutex_destroy(&s->lock); pthread_mutex_destroy(&s->names); pthread_cond_destroy(&s->more); pthread_cond_destroy(&s->gone);
    free(s);
    free(vm);
    return live;
}
static void dump(Th *th) {
    for (u32 i = 0; i < th->vm->nfns; i++) {
        Fn *f = th->vm->fns[i];
        if (f->native || !strcmp(f->file, "prelude")) continue;
        printf("%s: %u registers\n", f->name, f->nregs);
        for (u32 j = 0; j < f->ncode; j++) printf("%5u  %-10s %5d %5u %5u   ; line %u\n", j, op_names[f->code[j].op], jumps(f->code[j].op) ? (int16_t)f->code[j].a : f->code[j].a, f->code[j].b, f->code[j].c, f->line[j]);
    }
}

#ifdef PH_AOT
void ph_begin(Th *th); // in the C written by aot_write
#endif

#ifndef PH_HOST // who includes this file has its own
int main(int argc, char **argv) {
    [[maybe_unused]] bool use_jit = true, show = false, build = false, try = false;
    int i = 1;
    for (; i < argc; i++) {
        if (!strcmp(argv[i], "--nojit")) use_jit = false;
#ifdef PH_JIT
        else if (!strcmp(argv[i], "--ir")) ir_all = true;
#endif
        else if (!strcmp(argv[i], "--dump")) show = true;
        else if (!strcmp(argv[i], "build")) build = true;
        else if (!strcmp(argv[i], "--run")) try = true;
        else break;
    }
#ifdef PH_AOT
    const char *file = ph_files[0].name;
    (void)use_jit; (void)show; (void)build; (void)try;
#else
    if (i >= argc || (build && i + 1 >= argc)) {
        fputs("usage: ph [--nojit] [--dump] file.ph\n     ph build [--run] file.ph output.c\n", stderr);
        return 64;
    }
    const char *file = argv[i];
#endif
    Th *th = ph_new();
    Fn *f = ph_load(th, file);
    int code = 0;
    if (!f) { fprintf(stderr, "%s\n", th->msg); code = 65; }
    Arr *args = arr_new(th);
    arr_push(th, args, str_lit(th, file));
#ifdef PH_AOT
    i = 0;
#endif
    for (int k = i + 1 + build; k < argc; k++) arr_push(th, args, str_lit(th, argv[k])); // of build, the first is what to write
    th->vm->argv = ARR(args);
#ifdef PH_AOT
    if (f) ph_begin(th);
#else
    [[maybe_unused]] u32 nfns = th->vm->nfns, ntypes = th->vm->ntypes;
    if (f && build && !try) use_jit = false;
#ifdef PH_JIT
    if (f && use_jit) {
        jit_init();
        for (u32 j = 0; j < th->vm->nfns; j++) if (!th->vm->fns[j]->native) jit_fn(th->vm->fns[j]);
        jit_ready(jit.mem);
    }
#endif
    if (f && show) { dump(th); return 0; }
#ifdef PH_JIT
    if (f && build) {
        FILE *o = fopen(argv[i + 1], "wb");
        if (!o) { fprintf(stderr, "ph: cannot write %s\n", argv[i + 1]); return 73; }
        if (try) { ph_start(th, f); ph_loop(th); }
        finish(th);
        dry_program(th, f, nfns);
        aot_write(th, o, nfns, ntypes);
        fclose(o);
        return 0;
    }
#else
    if (build) { fputs("ph: build is only for x86-64, for now\n", stderr); return 69; }
#endif
#endif
    if (f) { ph_start(th, f); ph_loop(th); }
    if (th->vm->code) code = th->vm->code;
    i64 live = ph_end(th);
    if (live) { fprintf(stderr, "ph: %lld blocks not released\n", (long long)live); code = code ? code : 70; }
    return code;
}
#endif
#endif
