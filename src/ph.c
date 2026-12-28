// ph: everything else. Order: stencils, memory, values, arrays, slow paths, native functions,
// calls to C, lexer, parser, C headers, bytecode generation, JIT, AOT, main.
#include "ph.h"

#ifdef PH_STENCIL // ---------------------------------------------------------------- JIT stencils

#define STENCIL(name, op, cbase) CC int s_##name(Vm *vm, Value *r, Ins *pc) { \
    switch (op_##op(vm, r, pc, AT(r, HA), AT(r, HB), AT(cbase, HC))) { \
    case 0: TAIL NEXT(vm, r, pc + 1); \
    case 1: TAIL JUMP(vm, r, (Ins *)((char *)pc + (intptr_t)HJ)); \
    case 2: r = vm->r; pc = vm->pc; TAIL pc->fn(vm, r, pc); \
    default: return 0; } }
#define X(n) STENCIL(n, n, r)
#define XK(n) X(n) STENCIL(n##_K, n, FRAME(r)->k)
OPS(X, XK)
#undef X
#undef XK


#else

#include <math.h>
#include <setjmp.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#include <windows.h>
#else
#include <dlfcn.h>
#include <sys/mman.h>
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

static void *mem(Vm *vm, void *p, size_t size) {
    if (!p) vm->live++;
    p = realloc(p, size);
    if (!p) { fputs("ph: out of memory\n", stderr); exit(70); }
    return p;
}
static void unmem(Vm *vm, void *p) { if (p) { vm->live--; free(p); } }
#define GROW(vm, p, n) (((n) & ((n) - 1)) ? (void)0 : (void)((p) = mem(vm, p, ((n) ? (n) * 2 : 1) * sizeof *(p))))
static void *keep(Vm *vm, size_t size) { // zeroed, lives as long as the VM
    GROW(vm, vm->own, vm->nown);
    return vm->own[vm->nown++] = memset(mem(vm, NULL, size), 0, size);
}

// Small strings and array headers are born and die all the time: their blocks are kept for reuse.
#if __has_feature(address_sanitizer)
enum { SMALL = 0 }; // leave every block to the sanitizer
#else
enum { SMALL = 160 }; // up to a record of 4 fields
#endif
static void *take(Vm *vm, size_t size) { // size is a multiple of 16
    void **p = size <= SMALL ? vm->spare[size / 16] : NULL;
    if (!p) return mem(vm, NULL, size);
    vm->spare[size / 16] = *p;
    vm->live++;
    return p;
}
static void give(Vm *vm, void *p, size_t size) {
    if (size > SMALL) { unmem(vm, p); return; }
    *(void **)p = vm->spare[size / 16];
    vm->spare[size / 16] = p;
    vm->live--;
}
INL void put(char *d, const char *s, size_t n) { // memcpy without the call for short text
    if (n > 16) memcpy(d, s, n);
    else if (n >= 8) { u64 a, b; memcpy(&a, s, 8); memcpy(&b, s + n - 8, 8); memcpy(d, &a, 8); memcpy(d + n - 8, &b, 8); }
    else if (n >= 4) { u32 a, b; memcpy(&a, s, 4); memcpy(&b, s + n - 4, 4); memcpy(d, &a, 4); memcpy(d + n - 4, &b, 4); }
    else if (n) { char a = s[0], b = s[n / 2], c = s[n - 1]; d[0] = a; d[n / 2] = b; d[n - 1] = c; }
}

#define STR_SIZE(cap) (sizeof(Str) + (cap) + 1) // cap is chosen so that this is a multiple of 16
#define ARR_SIZE ((sizeof(Arr) + 15) & ~(size_t)15)
#define ARR_UNIT(a) ((a)->h ? sizeof(Entry) + 2 * sizeof(u32) : sizeof(Value)) // one block: the elements, then the index

static void mem_free(Vm *vm, Mem *m);
API void ph_free(Vm *vm, Value v) {
    if (v.t == T_STR) { give(vm, v.s, STR_SIZE(v.s->cap)); return; }
    if (v.t == T_MEM) { mem_free(vm, v.m); return; }
    if (v.t == T_ARR) {
        Arr *a = v.a;
        for (u32 i = 0; i < a->n; i++) {
            drop(vm, a->h ? a->e[i].v : a->v[i]);
            if (a->h && a->e[i].k) drop(vm, STR(a->e[i].k));
        }
        if (a->cap) give(vm, a->v, a->cap * ARR_UNIT(a));
        give(vm, a, ARR_SIZE);
        return;
    }
    for (u32 i = 0; i < v.f->n; i++) drop(vm, v.f->cap[i]);
    unmem(vm, v.f);
}
API void ph_clear(Vm *vm, Value *v, u32 n) {
    for (u32 i = 0; i < n; i++) { Value old = v[i]; v[i].t = T_NULL; drop(vm, old); }
}

// ------------------------------------------------------------------------------------- strings

static Str *str_new(Vm *vm, const char *s, size_t len) {
    if (len >= UINT32_MAX / 2) { fputs("ph: string too long\n", stderr); exit(70); }
    u32 cap = (u32)len | 15;
    Str *p = take(vm, STR_SIZE(cap));
    *p = (Str){.rc = 1, .len = (u32)len, .cap = cap};
    if (s) put(p->s, s, len);
    p->s[len] = 0;
    return p;
}
static Str *str_add(Vm *vm, Str *p, const char *s, size_t len) { // only the caller may own p
    if (p->len + len > p->cap) {
        size_t cap = ((p->len + len) * 2) | 15;
        if (cap >= UINT32_MAX / 2) { fputs("ph: string too long\n", stderr); exit(70); }
        Str *old = p;
        size_t size = STR_SIZE(p->cap);
        if (size <= SMALL) { p = take(vm, STR_SIZE(cap)); memcpy(p, old, size); give(vm, old, size); }
        else p = mem(vm, p, STR_SIZE(cap));
        p->cap = (u32)cap;
    }
    put(p->s + p->len, s, len);
    p->len += (u32)len;
    p->s[p->len] = 0;
    p->hash = 0;
    return p;
}
static Value str_lit(Vm *vm, const char *s) { return STR(str_new(vm, s, strlen(s))); }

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
// 0 not numeric, 1 a number followed by something else, 2 numeric
static int str_num(Str *s, Value *out) {
    const char *p = s->s, *end = p + s->len, *q;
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
    *out = flt ? FLT(strtod(p, NULL)) : INT(v);
    while (q < end && is_space(*q)) q++;
    return q == end ? 2 : 1;
}

static const char *int_text(i64 i, char buf[40], u32 *len) {
    char *p = buf + 40;
    u64 v = i < 0 ? -(u64)i : (u64)i;
    do *--p = (char)('0' + v % 10); while (v /= 10);
    if (i < 0) *--p = '-';
    *len = (u32)(buf + 40 - p);
    return p;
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
        for (int p = 15; p <= 17; p++) { // the shortest form that reads back as the same number
            *len = (u32)snprintf(buf, 40, "%.*g", p, v->d);
            if (strtod(buf, NULL) == v->d) break;
        }
        return buf;
    case T_ARR: *len = 5; return "Array";
    case T_FN: *len = 8; return "Function";
    case T_MEM: *len = 6; return "Struct";
    }
    *len = 0;
    return "";
}
static Str *to_str(Vm *vm, Value *v) { // new reference
    if (v->t == T_STR) return copy(*v).s;
    char buf[40]; u32 n;
    const char *s = text(v, buf, &n);
    return str_new(vm, s, n);
}

// --------------------------------------------------------------------------------------- arrays

static Arr *arr_new(Vm *vm) { Arr *a = take(vm, ARR_SIZE); *a = (Arr){.rc = 1}; return a; }

static void arr_link(Arr *a) { // rebuilds the index
    memset(a->h, 0xFF, a->cap * 2 * sizeof(u32));
    for (u32 i = 0; i < a->n; i++) {
        if (a->e[i].v.t == T_UNDEF) continue;
        u32 *slot = chain_of(a, a->e[i].i);
        a->e[i].v.x = *slot;
        *slot = i;
    }
}
static void arr_room(Vm *vm, Arr *a) { // room for one more entry
    if (a->n < a->cap) return;
    if (a->h && a->count < a->n - a->n / 4) { // many deletions: compact
        u32 n = 0;
        for (u32 i = 0; i < a->n; i++) if (a->e[i].v.t != T_UNDEF) a->e[n++] = a->e[i];
        a->n = n;
        arr_link(a);
        return;
    }
    size_t old = a->cap * ARR_UNIT(a), size = old ? old * 2 : 4 * sizeof(Value);
    if (old > SMALL) a->v = mem(vm, a->v, size);
    else {
        Value *v = a->v;
        a->v = take(vm, size);
        if (old) memcpy(a->v, v, old), give(vm, v, old);
    }
    a->cap = a->cap ? a->cap * 2 : 4;
    if (a->h) { a->h = (u32 *)(a->e + a->cap); arr_link(a); }
}
static void arr_tohash(Vm *vm, Arr *a) {
    Value *v = a->v;
    u32 cap = a->cap;
    if (!cap) a->cap = 4;
    a->e = take(vm, a->cap * (sizeof(Entry) + 2 * sizeof(u32)));
    a->h = (u32 *)(a->e + a->cap);
    for (u32 i = 0; i < a->n; i++) a->e[i] = (Entry){v[i], i, NULL};
    if (cap) give(vm, v, cap * sizeof(Value));
    arr_link(a);
}
static Arr *arr_dup(Vm *vm, Arr *a) {
    Arr *b = arr_new(vm);
    *b = *a;
    b->rc = 1;
    size_t size = a->h ? sizeof(Entry) : sizeof(Value);
    if (a->cap) { b->v = take(vm, a->cap * ARR_UNIT(a)); memcpy(b->v, a->v, a->n * size); }
    if (a->h) { b->h = (u32 *)(b->e + a->cap); memcpy(b->h, a->h, a->cap * 2 * sizeof(u32)); }
    for (u32 i = 0; i < a->n; i++) {
        copy(a->h ? a->e[i].v : a->v[i]);
        if (a->h && a->e[i].k) a->e[i].k->rc++;
    }
    return b;
}
// Keys as in PHP: "12" becomes 12, null "", floats and bools integers. False if the type cannot be a key.
static bool key_norm(Value *k, i64 *i, Str **s) {
    static Str empty = {.rc = 1u << 30, .s = {[15] = 0}};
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
    for (u32 at = *chain_of(a, i); at != UINT32_MAX; at = a->e[at].v.x) {
        Entry *e = a->e + at;
        if (e->i == i && (s ? e->k && str_eq(e->k, s) : !e->k)) return e;
    }
    return NULL;
}
static Value *arr_at(Arr *a, i64 i, Str *s) {
    if (a->h) { Entry *e = hash_at(a, i, s); return e ? &e->v : NULL; }
    return !s && (u64)i < a->n && a->v[i].t != T_UNDEF ? a->v + i : NULL;
}
static Value *arr_slot(Vm *vm, Arr *a, i64 i, Str *s) { // finds or creates
    Value *v = arr_at(a, i, s);
    if (v) return v;
    if (!a->h && (s || i != a->n || a->next != i)) arr_tohash(vm, a);
    arr_room(vm, a);
    if (!s && i >= a->next) a->next = i == INT64_MAX ? i : i + 1;
    a->count++;
    if (!a->h) { v = a->v + a->n++; v->t = T_NULL; return v; }
    if (s && s->rc == 1u << 30) s = str_new(vm, "", 0); // the key of null
    else if (s) s->rc++;
    u32 *slot = chain_of(a, i);
    a->e[a->n] = (Entry){{.t = T_NULL, .x = *slot}, i, s};
    *slot = a->n;
    return &a->e[a->n++].v;
}
static Value *arr_get(Arr *a, const char *key) { // a can be null
    if (!a) return NULL;
    u32 len = (u32)strlen(key), hash = hash_bytes(key, len, false);
    for (u32 at = a->h ? *chain_of(a, hash) : UINT32_MAX; at != UINT32_MAX; at = a->e[at].v.x) {
        Entry *e = a->e + at;
        if (e->k && e->i == hash && e->k->len == len && !memcmp(e->k->s, key, len)) return &e->v;
    }
    return NULL;
}
static void arr_push(Vm *vm, Arr *a, Value v) { set(vm, arr_slot(vm, a, a->next, NULL), v); }
static void arr_put(Vm *vm, Arr *a, const char *key, Value v) {
    Str *k = str_new(vm, key, strlen(key));
    set(vm, arr_slot(vm, a, str_hash(k), k), v);
    drop(vm, STR(k));
}
static void arr_del(Vm *vm, Arr *a, i64 i, Str *s) {
    Value *v = arr_at(a, i, s);
    if (!v) return;
    Value old = *v; Str *k = NULL;
    if (a->h) {
        Entry *e = (Entry *)v;
        u32 at = (u32)(e - a->e), *link = chain_of(a, i);
        while (*link != at) link = &a->e[*link].v.x;
        *link = v->x;
        k = e->k; e->k = NULL;
    }
    v->t = T_UNDEF;
    a->count--;
    while (a->n && (a->h ? a->e[a->n - 1].v.t : a->v[a->n - 1].t) == T_UNDEF) a->n--;
    drop(vm, old);
    if (k) drop(vm, STR(k));
}
#define EACH(arr, i, val) for (u32 i = 0; i < (arr)->n; i++) \
    for (Value *val = (arr)->h ? &(arr)->e[i].v : (arr)->v + i; val && val->t != T_UNDEF; val = NULL)
static Value key_at(Arr *a, u32 i) { return !a->h ? INT(i) : a->e[i].k ? STR(a->e[i].k) : INT(a->e[i].i); }

// --------------------------------------------------------------------------------------- errors

// For now an error is an array with type, message, file, line: it becomes an object once there are classes.
static Value error_new(Vm *vm, const char *type, const char *fmt, ...) {
    char buf[400];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    Arr *a = arr_new(vm);
    arr_put(vm, a, "type", str_lit(vm, type));
    arr_put(vm, a, "message", str_lit(vm, buf));
    return ARR(a);
}
#define THROW(type, ...) ph_throw(vm, pc, error_new(vm, type, __VA_ARGS__))
static const char *const type_names[] = {"null", "bool", "int", "float", "?", "string", "array", "function", "struct"};

#define IS_REF(f, i) ((i) < 64 && (f)->refs >> (i) & 1)
API int ph_throw(Vm *vm, Ins *pc, Value err) { // without pc it only leaves the error in vm->err
    if (!pc) { set(vm, &vm->err, err); return 3; }
    Fn *f = FRAME(vm->r)->fn;
    vm->raised = false;
    if (err.t == T_ARR && err.a->rc == 1 && !arr_get(err.a, "line")) {
        arr_put(vm, err.a, "file", str_lit(vm, f->file));
        arr_put(vm, err.a, "line", INT(f->line[pc - f->code]));
    }
    for (;;) {
        Value *r = vm->r;
        u32 at = (u32)(pc - f->code);
        for (u32 i = 0; i < f->ntries; i++) {
            Try *t = f->tries + i;
            if (at < t->start || at >= t->end) continue;
            for (u32 j = t->reg; j < f->nregs; j++) set(vm, r + j, NIL);
            set(vm, r + t->reg, err);
            vm->pc = f->code + t->target;
            return 2;
        }
        Frame fr = *FRAME(r);
        for (u32 i = 0; i < f->nregs; i++) if (!IS_REF(f, i)) { drop(vm, r[i]); r[i].t = T_NULL; }
        r[-1].t = r[-2].t = T_NULL;
        vm->r = r - fr.delta;
        if (fr.ret == &vm->halt) { vm->err = err; vm->failed = true; vm->pc = fr.ret; return 2; }
        if (f->refs) { r[-2] = err; vm->raised = true; vm->pc = fr.ret; return 2; } // the caller takes them back, then LAND
        pc = fr.ret - 1;
        f = FRAME(vm->r)->fn;
    }
}
static Arr *mem_arr(Vm *vm, Mem *m);
API int ph_fail(Vm *vm, Ins *pc, int code, Value *v) {
    const char *t = type_names[v->t];
    if (code == E_FOREACH && v->t == T_MEM) { set(vm, v, ARR(mem_arr(vm, v->m))); return ph_next(vm, v, vm->r + pc->c); }
    if (code == E_INDEX) return THROW("Error", "cannot write an element into %s", t);
    return THROW("TypeError", "foreach needs an array, not %s", t);
}

// --------------------------------------------------------------------------- types and layouts

enum { K_TYPE, K_MEMORY, K_FILE }; // typedef, memdef, the names of a file
#define X(n) O_##n,
#define XK(n) O_##n, O_##n,
static const u8 base_op[] = {OPS(X, XK)}; // without _K
#undef X
#undef XK
struct Type {
    const char *name;
    u8 kind; bool known; // known: something defined it, it was not only mentioned
    u32 id, line;
    Value names;         // methods, or for a file everything it defines: functions, types as TYPE(), states as "$name"
    Type **list; u32 nlist;
    struct Ctype *ct;    // null: no layout
};
#define TYPE(p) INT((i64)(intptr_t)(p))

typedef struct { Str *name; struct Ctype *t; u32 off; } Field;
typedef struct Ctype {
    const char *name; u8 kind; u32 size, align;
    bool any, text;      // holds ph values; char, whose arrays are text
    bool fixed;          // a pointer to const. Pointers have `of`: what they point to
    u32 shape;           // see Mem
    u32 n; struct Ctype *of; Field *f; // n elements, or n fields
    Type *type;          // of a struct or an array read as a value
} Ctype;

static Type *type_new(Vm *vm, const char *name, u8 kind) {
    Type *t = keep(vm, sizeof *t);
    *t = (Type){.name = name, .kind = kind, .id = vm->ntypes, .known = kind == K_FILE};
    GROW(vm, vm->types, vm->ntypes);
    return vm->types[vm->ntypes++] = t;
}
typedef struct Found Found;
static Type *type_of(Value *v) { return v->t == T_ARR ? v->a->type : v->t == T_MEM ? v->m->type : NULL; }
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

#define MEM_SIZE(t) ((sizeof(Mem) + (t)->size + 15) & ~(size_t)15)
static Mem *mem_new(Vm *vm, Type *type) {
    size_t size = MEM_SIZE(type->ct);
    Mem *m = memset(take(vm, size), 0, size);
    m->rc = 1; m->type = type; m->shape = type->ct->shape;
    return m;
}
static void mem_values(Vm *vm, u8 *p, Ctype *t, bool add) { // counts the ph values inside, or releases them
    if (!t->any) return;
    if (t->kind == C_ANY) { if (add) copy(*(Value *)p); else drop(vm, *(Value *)p); }
    else if (t->kind == C_ARRAY) for (u32 i = 0; i < t->n; i++) mem_values(vm, p + i * t->of->size, t->of, add);
    else for (u32 i = 0; i < t->n; i++) mem_values(vm, p + t->f[i].off, t->f[i].t, add);
}
static void mem_free(Vm *vm, Mem *m) {
    mem_values(vm, m->data, m->type->ct, false);
    drop(vm, m->extra);
    give(vm, m, MEM_SIZE(m->type->ct));
}
static Mem *mem_copy(Vm *vm, u8 *p, Type *type, Value extra) {
    Mem *m = mem_new(vm, type);
    memcpy(m->data, p, type->ct->size);
    mem_values(vm, p, type->ct, true);
    m->extra = copy(extra);
    return m;
}
static bool mem_field(u8 **p, Ctype **t, i64 i, Str *s) { // from a struct or an array to one of its elements
    if ((*t)->kind == C_ARRAY && !s && (u64)i < (*t)->n) { *t = (*t)->of; *p += i * (*t)->size; return true; }
    if ((*t)->kind == C_STRUCT && s) for (Field *f = (*t)->f, *end = f + (*t)->n; f < end; f++)
        if (f->name == s || str_eq(f->name, s)) { *p += f->off; *t = f->t; return true; }
    return false;
}
static bool mem_known(u8 **p, Ctype **t, Value *key) { // the usual keys: a literal, which exists only once like the names of fields, or an index
    if (key->t == T_INT) return (*t)->kind == C_ARRAY && mem_field(p, t, key->i, NULL);
    if (key->t == T_STR && (*t)->kind == C_STRUCT) for (Field *f = (*t)->f, *end = f + (*t)->n; f < end; f++)
        if (f->name == key->s) { *p += f->off; *t = f->t; return true; }
    return false;
}
static Value mem_load(Vm *vm, u8 *p, Ctype *t) { // new reference
    if (t->kind < C_ANY) return c_get(p, t->kind);
    if (t->kind == C_ANY) return copy(*(Value *)p);
    if (t->kind == C_ARRAY && t->of->text) return STR(str_new(vm, (char *)p, strnlen((char *)p, t->n)));
    return MEM(mem_copy(vm, p, t->type, NIL));
}
static Arr *mem_arr(Vm *vm, Mem *m) { // the same content as an ordinary array
    Arr *a = arr_new(vm);
    Ctype *t = m->type->ct;
    for (u32 i = 0; i < t->n; i++) {
        if (t->kind == C_ARRAY) { arr_push(vm, a, mem_load(vm, m->data + i * t->of->size, t->of)); continue; }
        Str *s = t->f[i].name;
        set(vm, arr_slot(vm, a, str_hash(s), s), mem_load(vm, m->data + t->f[i].off, t->f[i].t));
    }
    if (m->extra.t == T_ARR) EACH(m->extra.a, i, v) { Entry *e = m->extra.a->e + i; set(vm, arr_slot(vm, a, m->extra.a->h ? e->i : i, m->extra.a->h ? e->k : NULL), copy(*v)); }
    return a;
}
static bool to_num(Value *v, Value *out);
static bool to_int(Value v, i64 *out);
static Arr *writable(Vm *vm, Value *p);
static int mem_store(Vm *vm, Ins *pc, u8 *p, Ctype *t, Value *v, Value *extra) { // extra: where unknown fields go, or null
    Value x; i64 i;
    if (t->kind == C_ANY) return set(vm, (Value *)p, copy(*v));
    if (t->kind == C_BOOL) { *p = truth(v); return 0; }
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
        x = ARR(mem_arr(vm, v->m));
        int e = mem_store(vm, pc, p, t, &x, extra);
        drop(vm, x);
        return e;
    }
    if (v->t != T_NULL && v->t != T_ARR && v->t != T_MEM) return THROW("TypeError", "%s cannot be made from %s", t->name, type_names[v->t]);
    if (v->t == T_MEM && v->m->extra.t == T_ARR && !extra) return THROW("Error", "extra fields cannot be stored inside another layout");
    mem_values(vm, p, t, false);
    memset(p, 0, t->size);
    if (v->t == T_MEM) {
        memcpy(p, v->m->data, t->size);
        mem_values(vm, p, t, true);
        if (extra) set(vm, extra, copy(v->m->extra));
    }
    if (v->t == T_ARR) EACH(v->a, at, from) { // by name; a list fills the fields in order
        Str *s = v->a->h ? v->a->e[at].k : NULL;
        u8 *q = p; Ctype *ft = t;
        i = v->a->h ? v->a->e[at].i : at;
        if (t->kind == C_STRUCT && !s && (u64)i < t->n) { q += t->f[i].off; ft = t->f[i].t; }
        else if (!mem_field(&q, &ft, i, s)) {
            if (extra && t->kind == C_STRUCT) { set(vm, arr_slot(vm, writable(vm, extra), i, s), copy(*from)); continue; }
            return s ? THROW("Error", "%s has no field %s", t->name, s->s) : THROW("Error", "%s has no element %lld", t->name, (long long)i);
        }
        int e = mem_store(vm, pc, q, ft, from, NULL);
        if (e) return e;
    }
    return 0;
}
static bool same(Value *b, Value *c);
static bool mem_same(u8 *p, u8 *q, Ctype *t) {
    if (t->kind == C_ANY) return same((Value *)p, (Value *)q);
    if (!t->any) return !memcmp(p, q, t->size); // padding is always zero
    for (u32 i = 0; i < t->n; i++) {
        u32 off = t->kind == C_ARRAY ? i * t->of->size : t->f[i].off;
        if (!mem_same(p + off, q + off, t->kind == C_ARRAY ? t->of : t->f[i].t)) return false;
    }
    return true;
}
// Moves vm->at from vm->ref to one of its elements. whole: the value it belongs to, null inside a nested layout.
static bool mem_enter(Vm *vm, Value *key, i64 i, Str *s, Mem **whole) {
    Value *v = vm->ref;
    *whole = NULL;
    if (v != &vm->cell) {
        if (v->m->rc > 1) set(vm, v, MEM(mem_copy(vm, v->m->data, v->m->type, v->m->extra)));
        *whole = v->m;
        vm->at.p = v->m->data; vm->at.t = v->m->type->ct;
    }
    return mem_known(&vm->at.p, &vm->at.t, key) || mem_field(&vm->at.p, &vm->at.t, i, s);
}
static int mem_point(Vm *vm, bool load) { // vm->ref becomes the field at vm->at
    if (vm->at.t->kind == C_ANY) { vm->ref = (Value *)vm->at.p; return 0; }
    vm->ref = &vm->cell;
    Value v = load ? mem_load(vm, vm->at.p, vm->at.t) : NIL;
    if (v.t == T_STR) { // with room for all the field: it may be on its way to a C function that fills it
        Str *s = str_new(vm, NULL, vm->at.t->n);
        memset(s->s, 0, s->len + 1);
        memcpy(s->s, v.s->s, s->len = v.s->len);
        drop(vm, v);
        v = STR(s);
    }
    return set(vm, &vm->cell, v);
}
API int ph_store(Vm *vm, Ins *pc, Value *v) {
    if (vm->at.t->kind < C_ANY && v->t >= T_BOOL && v->t <= T_FLT && vm->at.t->kind != C_BOOL && c_put(vm->at.p, vm->at.t->kind, v)) return 0;
    return mem_store(vm, pc, vm->at.p, vm->at.t, v, NULL);
}
static u32 base_of(Vm *vm, Type *t) { u32 i = 0; while (i < T_MEM && vm->base[i] != t) i++; return i; } // T_MEM: not a base type
static bool cast(Vm *vm, Value *a, u32 to) { // to a base type, by the rules of the fields of a layout
    Value x;
    if (a->t == to) return true;
    if (to == T_ARR && a->t == T_MEM) x = ARR(mem_arr(vm, a->m));
    else if (to == T_BOOL) x = BOOL(truth(a));
    else if (to == T_STR && a->t <= T_FLT) x = STR(to_str(vm, a));
    else if ((to != T_INT && to != T_FLT) || !to_num(a, &x)) return false;
    else if (to == T_FLT) x = FLT(number(&x));
    else { i64 i; if (!to_int(x, &i)) return false; x = INT(i); }
    set(vm, a, x);
    return true;
}
static int as(Vm *vm, Ins *pc, Value *a, Value *type) { // $a: T
    Type *t = vm->types[type->i];
    if (type_of(a) == t) return 0;
    if (type->x) { // a base type
        if (cast(vm, a, type->x - 1)) return 0;
        char b[40]; u32 n; const char *s = a->t == T_FLT ? text(a, b, &n) : "";
        return *s ? THROW("Error", "%.*s does not fit in %s", (int)n, s, t->name) : THROW("TypeError", "%s cannot be made from %s", t->name, type_names[a->t]);
    }
    if (!t->ct) {
        if (a->t == T_MEM) set(vm, a, ARR(mem_arr(vm, a->m)));
        if (!writable(vm, a)) return THROW("TypeError", "%s cannot be made from %s", t->name, type_names[a->t]);
        a->a->type = t;
        return 0;
    }
    if (a->t == T_MEM && a->m->rc == 1 && same_layout(a->m->type->ct, t->ct)) { a->m->type = t; return 0; }
    Mem *m = mem_new(vm, t);
    int e = mem_store(vm, pc, m->data, t->ct, a, &m->extra);
    if (e) { drop(vm, MEM(m)); return e; }
    return set(vm, a, MEM(m));
}
API int ph_as(Vm *vm, Ins *pc, Value *a, Value *b, Value *type) {
    int e = as(vm, pc, b, type);
    return e || a == b ? e : op_TAKE(vm, NULL, pc, a, b, b);
}
API int ph_is(Vm *vm, Value *a, Value *b, Value *type) {
    Type *t = vm->types[type->i];
    return set_bool(vm, a, type_is(type_of(b), t, 0) || vm->base[b->t] == t);
}
static void adopt(Vm *vm, Arr *a, Value *v, Str *s);
static Value *method_of(Vm *vm, Value *self, Str *name) {
    Value *f = type_method(type_of(self), name, 0);
    return f ? f : type_method(vm->base[self->t], name, 0);
}
API int ph_method(Vm *vm, Ins *pc, Value *base, Value *name) {
    Type *t = type_of(base + 2), *b = vm->base[base[2].t];
    Found *known = vm->found + ((((uintptr_t)t ^ (uintptr_t)name->s) >> 4) + base[2].t) % 32;
    bool hit = known->type == (t ? t : b) && known->name == name->s && known->kind == base[2].t;
    if (hit && known->f) {
        base[0] = *known->f;
        return !(base[0].f->fn->refs & 1);
    }
    Value *f = hit ? NULL : method_of(vm, base + 2, name->s);
    if (!f && base[2].t == T_ARR && ((f = named(base + 2, name)) || (f = arr_at(base[2].a, str_hash(name->s), name->s))) && f->t == T_FN && f->f->fn->c) { // $lib.f(): no $this
        *known = (Found){t ? t : b, name->s, NULL, base[2].t}; // no such method
        adopt(vm, base[2].a, f, name->s);
        base[0] = copy(*f);
        set(vm, base + 2, (Value){.t = T_UNDEF});
        return 1;
    }
    if (!f || f->t != T_FN) return THROW("Error", "%s has no method %s", t ? t->name : type_names[base[2].t], name->s->s);
    *known = (Found){t ? t : b, name->s, f, base[2].t}; // forgotten when a file adds names
    base[0] = *f; // not counted: methods are never freed
    return !(f->f->fn->refs & 1);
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
static bool to_int(Value v, i64 *out) {
    if (v.t == T_INT) { *out = v.i; return true; }
    if (!(v.d >= -9223372036854775808.0 && v.d < 9223372036854775808.0)) return false;
    *out = (i64)v.d;
    return true;
}
API int ph_arith(Vm *vm, Ins *pc, Value *a, Value *b, Value *c, int op) {
    Value x, y;
    Value *bad = !to_num(b, &x) ? b : !to_num(c, &y) ? c : NULL;
    if (bad && bad->t == T_STR) return THROW("TypeError", "the string \"%.40s\" is not a number", bad->s->s);
    if (bad) return THROW("TypeError", "arithmetic on %s", type_names[bad->t]);
    bool ints = x.t == T_INT && y.t == T_INT;
    i64 i, j, v;
    switch (op) {
    case O_ADD: return ints && !__builtin_add_overflow(x.i, y.i, &v) ? set_int(vm, a, v) : set_flt(vm, a, dbl(x) + dbl(y));
    case O_SUB: return ints && !__builtin_sub_overflow(x.i, y.i, &v) ? set_int(vm, a, v) : set_flt(vm, a, dbl(x) - dbl(y));
    case O_MUL: return ints && !__builtin_mul_overflow(x.i, y.i, &v) ? set_int(vm, a, v) : set_flt(vm, a, dbl(x) * dbl(y));
    case O_DIV:
        if (dbl(y) == 0) return THROW("DivisionByZeroError", "division by zero");
        return set_flt(vm, a, dbl(x) / dbl(y));
    case O_POW:
        if (ints && y.i >= 0) {
            i64 base = x.i, n = y.i;
            bool over = false;
            for (v = 1; n && !over; n >>= 1) {
                if (n & 1) over = __builtin_mul_overflow(v, base, &v);
                if (n > 1) over |= __builtin_mul_overflow(base, base, &base);
            }
            if (!over) return set_int(vm, a, v);
        }
        return set_flt(vm, a, pow(dbl(x), dbl(y)));
    }
    if (!to_int(x, &i) || !to_int(y, &j)) return THROW("TypeError", "number out of integer range");
    switch (op) {
    case O_IDIV:
        if (!j) return THROW("DivisionByZeroError", "division by zero");
        return j == -1 && i == INT64_MIN ? set_flt(vm, a, -(double)i) : set_int(vm, a, i / j);
    case O_MOD:
        if (!j) return THROW("DivisionByZeroError", "modulo by zero");
        return set_int(vm, a, j == -1 ? 0 : i % j);
    case O_AND: return set_int(vm, a, i & j);
    case O_OR: return set_int(vm, a, i | j);
    case O_XOR: return set_int(vm, a, i ^ j);
    }
    if (j < 0) return THROW("ArithmeticError", "negative shift");
    if (op == O_SHL) return set_int(vm, a, j > 63 ? 0 : (i64)((u64)i << j));
    return set_int(vm, a, i >> (j > 63 ? 63 : j));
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
            while ((c->a->h ? c->a->e[j].v.t : c->a->v[j].t) == T_UNDEF) j++;
            Value k = key_at(b->a, i), l = key_at(c->a, j);
            if (!same(&k, &l) || !same(v, c->a->h ? &c->a->e[j].v : c->a->v + j)) return false;
            j++;
        }
        return true;
    case T_MEM:
        return b->m == c->m || (same_layout(b->m->type->ct, c->m->type->ct) && mem_same(b->m->data, c->m->data, b->m->type->ct)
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
            Entry *e = b->a->h ? b->a->e + i : NULL;
            Value *w = arr_at(c->a, e ? e->i : i, e ? e->k : NULL);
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
        Entry *e = b->a->h ? b->a->e + i : NULL;
        Value *w = arr_at(c->a, e ? e->i : i, e ? e->k : NULL);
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
API bool ph_branch(Vm *vm, Value *b, Value *c, int op) {
    bool yes = op == O_BOOL ? truth(b) : ph_test(b, c, op);
    Value *temps = vm->r + FRAME(vm->r)->fn->nlocals, *end = vm->r + FRAME(vm->r)->fn->nregs;
    if (b >= temps && b < end) ph_clear(vm, b, 1);
    if (c >= temps && c < end) ph_clear(vm, c, 1);
    return yes;
}
API int ph_concat(Vm *vm, Value *a, Value *b, Value *c) {
    char bb[56], cb[56]; u32 bn, cn; // int_text ends at 40: 16 bytes can be read from wherever it starts
    const char *cs = text(c, cb, &cn);
    if (a == b && b->t == T_STR && b->s->rc == 1 && b != c) { // $s .= x grows in place
        a->s = str_add(vm, b->s, cs, cn);
        return 0;
    }
    const char *bs = text(b, bb, &bn);
    Str *s = str_new(vm, NULL, (size_t)bn + cn);
    if (bn + cn < 16 && (b->t == T_STR || b->t == T_INT) && (c->t == T_STR || c->t == T_INT)) { // short text is one number
        unsigned __int128 x, y;
        memcpy(&x, bs, 16); memcpy(&y, cs, 16);
        x &= ((unsigned __int128)1 << 8 * bn) - 1; y &= ((unsigned __int128)1 << 8 * cn) - 1;
        x |= y << 8 * bn;
        memcpy(s->s, &x, 16);
    } else { put(s->s, bs, bn); put(s->s + bn, cs, cn); }
    return set(vm, a, STR(s));
}
static void flush(Vm *vm) { if (!vm->nob) { fwrite(vm->out->s, 1, vm->out->len, stdout); vm->out->len = 0; } }
API int ph_echo(Vm *vm, Value *c) {
    char buf[40]; u32 n;
    const char *s = text(c, buf, &n);
    vm->out = str_add(vm, vm->out, s, n);
    if (vm->out->len > 1 << 16) flush(vm);
    return 0;
}
// The key found takes the address of the one used to look for it, so that next time named() finds it at once.
static void adopt(Vm *vm, Arr *a, Value *v, Str *s) {
    if (!v || !a->h || !s || s->rc == 1 || s->rc == 1u << 30) return;
    Entry *e = (Entry *)v;
    if (e->k == s) return;
    s->rc++;
    drop(vm, STR(e->k));
    e->k = s;
}
API int ph_get(Vm *vm, Ins *pc, Value *a, Value *b, Value *c) { // what is missing is null, never an error
    i64 i; Str *s;
    if (b->t == T_MEM || b->t == T_UNDEF) {
        bool lent = b->t == T_UNDEF;
        u8 *p = lent ? b->p : b->m->data;
        Ctype *t = lent ? vm->types[b->x]->ct : b->m->type->ct;
        if (mem_known(&p, &t, c) || (key_norm(c, &i, &s) && mem_field(&p, &t, i, s))) {
            if (t->kind < C_ANY) return set(vm, a, c_get(p, t->kind));
            // $a.b.c: b is not copied if the next instruction takes c. What it is lent belongs to a variable, or it would be freed here
            bool lend = t->kind > C_ANY && !(t->kind == C_ARRAY && t->of->text) && (lent || a != b) && base_op[pc[1].op] == O_GET && pc[1].b == pc->a;
            if (!lend) return set(vm, a, mem_load(vm, p, t));
            a->x = t->type->id; // set() leaves it alone
            return set(vm, a, (Value){.p = p, .t = T_UNDEF});
        }
        Value *v = !lent && b->m->extra.t == T_ARR && key_norm(c, &i, &s) ? arr_at(b->m->extra.a, i, s) : NULL;
        return set(vm, a, v ? copy(*v) : NIL);
    }
    if (b->t == T_ARR && key_norm(c, &i, &s)) {
        Value *v = arr_at(b->a, i, s);
        adopt(vm, b->a, v, s);
        return set(vm, a, v ? copy(*v) : NIL);
    }
    if (b->t == T_STR && key_norm(c, &i, &s) && !s) {
        if (i < 0) i += b->s->len;
        if (i >= 0 && i < b->s->len) return set(vm, a, STR(str_new(vm, b->s->s + i, 1)));
    }
    return set(vm, a, NIL);
}
static Arr *writable(Vm *vm, Value *p) { // null becomes an array, a shared array is copied
    if (p->t == T_NULL) set(vm, p, ARR(arr_new(vm)));
    if (p->t != T_ARR) return NULL;
    if (p->a->rc > 1) { Arr *a = arr_dup(vm, p->a); p->a->rc--; p->a = a; }
    return p->a;
}
API int ph_next(Vm *vm, Value *b, Value *c) { // foreach over deleted elements
    Arr *s = b->a;
    while (b[1].i < s->n) {
        Value *v = s->h ? &s->e[b[1].i].v : s->v + b[1].i;
        b[1].i++;
        if (v->t != T_UNDEF) return set(vm, c, copy(*v));
    }
    return 1;
}
API int ph_index(Vm *vm, Ins *pc, Value *key) {
    i64 i; Str *s;
    if (!key_norm(key, &i, &s)) return THROW("TypeError", "%s cannot be a key", type_names[key->t]);
    if (vm->ref->t == T_MEM || vm->ref == &vm->cell) {
        Mem *whole;
        if (mem_enter(vm, key, i, s, &whole)) return mem_point(vm, pc[1].op == O_LGET || pc[1].op == O_LPOP);
        if (!whole || vm->at.t->kind != C_STRUCT) return s ? THROW("Error", "%s has no field %s", vm->at.t->name, s->s)
                                                          : THROW("Error", "%s has no element %lld", vm->at.t->name, (long long)i);
        vm->ref = &whole->extra;
    }
    Value *known = vm->ref->t == T_ARR && vm->ref->a->rc == 1 && !vm->ref->a->type ? arr_at(vm->ref->a, i, s) : NULL;
    if (known) { vm->ref = known; return 0; }
    Arr *a = writable(vm, vm->ref);
    if (!a) return ph_fail(vm, pc, E_INDEX, vm->ref);
    vm->ref = arr_slot(vm, a, i, s);
    adopt(vm, a, vm->ref, s);
    return 0;
}
API int ph_append(Vm *vm, Ins *pc) {
    Arr *a = writable(vm, vm->ref);
    if (!a) return ph_fail(vm, pc, E_INDEX, vm->ref);
    vm->ref = arr_slot(vm, a, a->next, NULL);
    return 0;
}
API int ph_find(Vm *vm, Value *key, bool del) {
    i64 i; Str *s;
    Value *p = vm->ref;
    if (p && key_norm(key, &i, &s) && (p->t == T_MEM || p == &vm->cell)) {
        Mem *whole;
        if (mem_enter(vm, key, i, s, &whole)) {
            mem_point(vm, !del);
            if (del && vm->ref == &vm->cell) { mem_values(vm, vm->at.p, vm->at.t, false); memset(vm->at.p, 0, vm->at.t->size); }
            else if (del) set(vm, vm->ref, NIL);
            return 0;
        }
        p = whole ? &whole->extra : NULL;
    }
    vm->ref = NULL;
    if (!p || p->t != T_ARR || !key_norm(key, &i, &s) || !arr_at(p->a, i, s)) return 0;
    Arr *a = writable(vm, p);
    if (del) arr_del(vm, a, i, s); else vm->ref = arr_at(a, i, s);
    return 0;
}
API int ph_newarr(Vm *vm, Value *a) { return set(vm, a, ARR(arr_new(vm))); }
API int ph_closure(Vm *vm, Value *a, Value *proto) {
    Fn *f = proto->f->fn;
    Clo *clo = mem(vm, NULL, sizeof(Clo) + f->ncap * sizeof(Value));
    *clo = (Clo){.rc = 1, .n = f->ncap, .fn = f};
    for (u32 i = 0; i < f->ncap; i++) clo->cap[i] = copy(vm->r[f->cap[i].from]);
    return set(vm, a, FN(clo));
}
API int ph_isa(Vm *vm, Value *a, Value *err, Value *type) {
    Value *t = err->t == T_ARR ? arr_get(err->a, "type") : NULL;
    return set_bool(vm, a, !strcmp(type->s->s, "Error") || (t && t->t == T_STR && str_eq(t->s, type->s)));
}
static Value n_type(Vm *vm, int n, Value *v);
API int ph_grow(Vm *vm, Ins *pc, u32 need) {
    size_t size = vm->top - vm->stack, at = vm->r - vm->stack, old = size + 300;
    if (size > 1 << 25) return THROW("Error", "recursion too deep");
    size = size * 2 + need;
    vm->stack = mem(vm, vm->stack, size * sizeof(Value));
    memset(vm->stack + old, 0, (size - old) * sizeof(Value)); // free registers never hold garbage
    vm->top = vm->stack + size - 300; // margin: call arguments always fit in the stack
    vm->r = vm->stack + at;
    vm->pc = pc;
    return 2;
}
API int ph_return(Vm *vm, Value *a) { // like RET, but the ref parameters stay where the caller put them
    Value *r = vm->r;
    Frame fr = *FRAME(r);
    Value v = IS_REF(fr.fn, a - r) ? copy(*a) : *a;
    if (!IS_REF(fr.fn, a - r)) a->t = T_NULL;
    for (u32 i = 0; i < fr.fn->nheld; i++) if (!IS_REF(fr.fn, i)) ph_clear(vm, r + i, 1);
    r[-2] = v; r[-1].t = T_NULL;
    vm->r = r - fr.delta;
    vm->pc = fr.ret;
    return 2;
}
static int c_call(Vm *vm, Ins *pc, Fn *f, Value *a, u64 refs);
static int call_error(Vm *vm, Ins *pc, Value *a, Value err) { // the variables passed with ref go back first, see LAND
    if (pc->op != O_CALLR && pc->op != O_CALLR_K) return ph_throw(vm, pc, err);
    vm->raised = true;
    return set(vm, a, err);
}
API int ph_call(Vm *vm, Ins *pc, Value *a, Value *c) {
    if (c->t != T_FN) return call_error(vm, pc, a, error_new(vm, "Error", "%s is not callable", type_names[c->t]));
    Clo *clo = c->f;
    Fn *f = clo->fn;
    u32 n = pc->b;
    u64 refs = pc->op == O_CALLR || pc->op == O_CALLR_K ? (u64)a[1].i : 0;
    if (f->c) return c_call(vm, pc, f, a, refs);
    if (n < f->nmin || (f->native && n > f->nparams))
        return call_error(vm, pc, a, error_new(vm, "ArgumentCountError", "%s(): %u arguments, expected %u", f->name, n, n < f->nmin ? f->nmin : f->nparams));
    if (refs != f->refs) {
        int i = __builtin_ctzll(refs ^ f->refs);
        return call_error(vm, pc, a, error_new(vm, "ArgumentError", refs >> i & 1 ? "%s(): argument %d is not ref" : "%s(): argument %d must be passed with ref", f->name, i + 1));
    }
    if (!f->native) {
        if (n > f->nparams) ph_clear(vm, a + 2 + f->nparams, n - f->nparams);
        if (a + 2 + f->nregs > vm->top) return ph_grow(vm, pc, f->nregs); // the call runs again
        Value hold = copy(*c); // the variable it was in may go
        int e = base_op[pc->op] == O_TCALL ? replace(vm, vm->r, pc, a, f) : enter(vm, vm->r, pc, a, f);
        for (u32 i = 0; i < f->ncap; i++) set(vm, vm->r + f->cap[i].to, copy(clo->cap[i]));
        drop(vm, hold);
        return e;
    }
    if (f->native != n_type) for (u32 i = 0; i < n; i++) if (a[2 + i].t == T_MEM) set(vm, a + 2 + i, ARR(mem_arr(vm, a[2 + i].m)));
    Value v = f->native(vm, (int)n, a + 2);
    ph_clear(vm, a + 2, n);
    if (vm->failed) { vm->failed = false; return ph_throw(vm, pc, v); }
    return set(vm, a, v);
}

// ---------------------------------------------------------------------------- native functions

// Returns an error from a native function.
#define RAISE(type, ...) return vm->failed = true, error_new(vm, type, __VA_ARGS__)
#define NEED(i, T) if (v[i].t != T) RAISE("TypeError", "%s(): argument %d: expected %s, got %s", \
    __func__ + 2, i + 1, type_names[T], type_names[v[i].t])
#define NATIVE(name) static Value n_##name(Vm *vm, int n, Value *v)

NATIVE(count) { NEED(0, T_ARR); return INT(v[0].a->count); }
NATIVE(strlen) { char b[40]; u32 len; text(v, b, &len); return INT(len); }
NATIVE(type) { return str_lit(vm, type_of(v) ? type_of(v)->name : type_names[v[0].t]); }
NATIVE(clock) { struct timespec t; timespec_get(&t, TIME_UTC); return FLT((double)t.tv_sec + t.tv_nsec / 1e9); }
NATIVE(keys) { NEED(0, T_ARR); Arr *a = arr_new(vm); EACH(v[0].a, i, x) arr_push(vm, a, copy(key_at(v[0].a, i))); return ARR(a); }
NATIVE(values) { NEED(0, T_ARR); Arr *a = arr_new(vm); EACH(v[0].a, i, x) arr_push(vm, a, copy(*x)); return ARR(a); }
NATIVE(range) {
    NEED(0, T_INT); NEED(1, T_INT);
    Arr *a = arr_new(vm);
    int step = v[0].i <= v[1].i ? 1 : -1;
    for (i64 i = v[0].i;; i += step) { arr_push(vm, a, INT(i)); if (i == v[1].i) break; }
    return ARR(a);
}
NATIVE(join) {
    NEED(0, T_STR); NEED(1, T_ARR);
    Str *s = str_new(vm, "", 0);
    char b[40]; u32 len; bool first = true;
    EACH(v[1].a, i, x) {
        if (!first) s = str_add(vm, s, v[0].s->s, v[0].s->len);
        const char *t = text(x, b, &len);
        s = str_add(vm, s, t, len);
        first = false;
    }
    return STR(s);
}
NATIVE(html) {
    char b[40]; u32 len;
    const char *t = text(v, b, &len);
    Str *s = str_new(vm, "", 0);
    for (u32 i = 0; i < len; i++) {
        const char *e = t[i] == '&' ? "&amp;" : t[i] == '<' ? "&lt;" : t[i] == '>' ? "&gt;"
                      : t[i] == '"' ? "&quot;" : t[i] == '\'' ? "&#39;" : NULL;
        s = str_add(vm, s, e ? e : t + i, e ? strlen(e) : 1);
    }
    return STR(s);
}
static Str *json(Vm *vm, Str *s, Value *v) {
    char b[40]; u32 len;
    if (v->t == T_MEM) {
        Value a = ARR(mem_arr(vm, v->m));
        s = json(vm, s, &a);
        drop(vm, a);
        return s;
    }
    if (v->t == T_NULL || v->t == T_BOOL) {
        const char *t = v->t == T_NULL ? "null" : v->i ? "true" : "false";
        return str_add(vm, s, t, strlen(t));
    }
    if (v->t == T_ARR) {
        bool list = true, first = true;
        u32 at = 0;
        EACH(v->a, i, x) { Value k = key_at(v->a, i); list &= k.t == T_INT && k.i == at++; }
        s = str_add(vm, s, list ? "[" : "{", 1);
        EACH(v->a, i, x) {
            if (!first) s = str_add(vm, s, ",", 1);
            first = false;
            if (!list) {
                Value k = key_at(v->a, i), t = STR(to_str(vm, &k));
                s = str_add(vm, json(vm, s, &t), ":", 1);
                drop(vm, t);
            }
            s = json(vm, s, x);
        }
        return str_add(vm, s, list ? "]" : "}", 1);
    }
    const char *t = text(v, b, &len);
    if (v->t == T_INT || (v->t == T_FLT && isfinite(v->d))) return str_add(vm, s, t, len);
    if (v->t == T_FLT) return str_add(vm, s, "null", 4);
    s = str_add(vm, s, "\"", 1);
    for (u32 i = 0; i < len; i++) {
        u8 c = (u8)t[i];
        const char *at = c < 32 || c == '"' || c == '\\' ? strchr("\"\"\\\\\nn\rr\tt", c) : NULL;
        char e[8];
        if (c && at) { e[0] = '\\'; e[1] = at[1]; s = str_add(vm, s, e, 2); }
        else if (c < 32) { snprintf(e, 8, "\\u%04x", c); s = str_add(vm, s, e, 6); }
        else s = str_add(vm, s, t + i, 1);
    }
    return str_add(vm, s, "\"", 1);
}
NATIVE(json) { return STR(json(vm, str_new(vm, "", 0), v)); }
NATIVE(error) {
    Value t = STR(to_str(vm, v)), m = STR(to_str(vm, v + 1));
    Value e = error_new(vm, t.s->s, "%s", m.s->s);
    drop(vm, t); drop(vm, m);
    return e;
}
NATIVE(ob_start) {
    flush(vm);
    GROW(vm, vm->ob, vm->nob);
    vm->ob[vm->nob++] = vm->out;
    vm->out = str_new(vm, "", 0);
    return NIL;
}
NATIVE(ob_get_clean) {
    if (!vm->nob) return NIL;
    Str *s = vm->out;
    vm->out = vm->ob[--vm->nob];
    return STR(s);
}
// ------------------------------------------------------------------------------ calls to C

// No generated code: one call with room for every argument fits all signatures, because the caller cleans up and a
// function reads only the arguments it knows. Windows: a variadic call passes the first four both as integers and as
// doubles, the others in order. Elsewhere integers and doubles have their own registers, the others follow in order.
typedef struct Cfn { void *at; Ctype *ret, **arg; u32 n; bool more; } Cfn;
typedef struct { u64 a, b; } Rii; typedef struct { double a, b; } Rff; typedef struct { u64 a; double b; } Rif; typedef struct { double a; u64 b; } Rfi;
static void c_jump(void *at, Regs *q, int kind, u8 *out) { // kind: two bits, set where a double comes back
#ifdef _WIN32
    if (kind & 1) { double x = C_CALL(double, q->ns <= C_FEW); memcpy(out, &x, 8); } else { u64 x = C_CALL(u64, q->ns <= C_FEW); memcpy(out, &x, 8); }
#else
    if (kind == 0) { Rii x = C_CALL(Rii, q->ns <= C_FEW); memcpy(out, &x, 16); }
    if (kind == 1) { Rfi x = C_CALL(Rfi, q->ns <= C_FEW); memcpy(out, &x, 16); }
    if (kind == 2) { Rif x = C_CALL(Rif, q->ns <= C_FEW); memcpy(out, &x, 16); }
    if (kind == 3) { Rff x = C_CALL(Rff, q->ns <= C_FEW); memcpy(out, &x, 16); }
#endif
}
static void *c_place(Regs *q, bool f) { // where the next argument goes; null: too many
    if (f && q->nf < C_FLTS) return q->f + q->nf++;
    if (!f && q->ni < C_INTS) return q->i + q->ni++;
    return q->ns++ < C_SLOTS ? q->s + q->ns - 1 : NULL;
}
static void c_push(Regs *q, u64 bits, bool f) {
    void *to = c_place(q, f);
    if (to) memcpy(to, &bits, 8);
}
static int c_floats(Ctype *t, u32 off) { // the halves of a struct of 16 bytes that hold only floats, as bits
    if (t->kind == C_F32 || t->kind == C_F64) return 3;
    if (t->kind < C_ANY) return off < 8 ? 2 : 1;
    int r = 3;
    for (u32 i = 0; i < t->n; i++) r &= c_floats(t->kind == C_ARRAY ? t->of : t->f[i].t, off + (t->kind == C_ARRAY ? i * t->of->size : t->f[i].off));
    return r;
}
#ifdef _WIN32
static bool c_whole(Ctype *t) { return t->size <= 8 && !(t->size & (t->size - 1)); } // does it come and go in registers?
#define C_KIND(t) 0
#else
static bool c_aligned(Ctype *t, u32 off) {
    if (t->kind < C_ANY) return !(off & (t->size - 1));
    for (u32 i = 0; i < t->n; i++) if (!c_aligned(t->kind == C_ARRAY ? t->of : t->f[i].t, off + (t->kind == C_ARRAY ? i * t->of->size : t->f[i].off))) return false;
    return true;
}
static bool c_whole(Ctype *t) { return t->size <= 16 && c_aligned(t, 0); }
#define C_KIND(t) c_floats(t, 0)
#endif

typedef struct { u8 *p; Ctype *t; u32 n; bool list, text; _Alignas(16) u8 small[16]; } Loan; // what a pointer argument points to, during the call
static u8 *c_loan(Vm *vm, Loan *l, Ctype *t, Value *v, bool many) { // many: a list may be several t. NULL: error in vm->err
    Arr *a = many && v->t == T_ARR && v->a->n && !v->a->h ? v->a : NULL;
    l->list = a && (t->kind < C_ANY || a->v[0].t == T_ARR || a->v[0].t == T_MEM);
    l->n = l->list ? a->n : 1; l->t = t;
    size_t size = (size_t)l->n * t->size;
    l->p = memset(size > sizeof l->small ? mem(vm, NULL, size) : l->small, 0, size);
    for (u32 i = 0; i < l->n; i++) if (mem_store(vm, NULL, l->p + i * t->size, t, l->list ? a->v + i : v, NULL)) return NULL;
    return l->p;
}
#define C_FAIL(type, ...) do { set(vm, &vm->err, error_new(vm, type, __VA_ARGS__)); return false; } while (0)
static bool c_pass(Vm *vm, Fn *f, Regs *q, Loan *l, Ctype *t, Value *v, u32 i, bool ref) { // false: error in vm->err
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
        u8 *p = easy ? (u8 *)&word : c_loan(vm, l, t, v, false);
        if (!p) return false;
        if (t->kind < C_ANY) { // small integers are extended
            Value x = c_get(p, t->kind);
            u64 bits = 0;
            if (t->kind >= C_F32 || t->kind == C_U64) memcpy(&bits, p, t->size); else bits = (u64)x.i;
            c_push(q, bits, t->kind >= C_F32);
            return true;
        }
        int flt = c_floats(t, 0);
        u32 words = (t->size + 7) / 8;
        u64 w[2] = {0};
        if (!c_whole(t)) {
#ifdef __x86_64__
#ifndef _WIN32
            for (u32 j = 0; j < words; j++) { u64 x = 0; memcpy(&x, p + 8 * j, j + 1 == words ? t->size - 8 * j : 8); if (q->ns < C_SLOTS) q->s[q->ns] = x; q->ns++; }
            return true;
#endif
#endif
            c_push(q, (u64)(uintptr_t)p, false);
            return true;
        }
        memcpy(w, p, t->size);
#ifdef _WIN32
        c_push(q, w[0], false);
#else
        u32 nf = (flt & 1) + (words > 1 && flt & 2), ni = words - nf;
        bool fits = q->nf + nf <= C_FLTS && q->ni + ni <= C_INTS;
        for (u32 j = 0; j < words; j++) if (fits) c_push(q, w[j], flt >> j & 1); else { if (q->ns < C_SLOTS) q->s[q->ns] = w[j]; q->ns++; }
#endif
        (void)flt; (void)words;
        return true;
    }
    Ctype *to = t->of, *m = v->t == T_MEM ? v->m->type->ct : NULL;
    bool raw = to->kind == C_VOID || to->size == 1, address = !ref && (v->t == T_NULL || v->t == T_INT);
    u64 bits = 0;
    if (address) bits = v->t == T_INT ? (u64)v->i : 0;
    else if (v->t == T_FN) C_FAIL("TypeError", "%s(): argument %u: C cannot call ph functions yet", f->name, i);
    else if (!ref && !t->fixed) C_FAIL("ArgumentError", "%s(): argument %u must be passed with ref: C may write there", f->name, i);
    else if (m && m->any) C_FAIL("TypeError", "%s(): argument %u: C cannot read ph values", f->name, i);
    else if (m && (raw || same_layout(m, to) || (m->kind == C_ARRAY && same_layout(m->of, to)))) { // in place
        if (ref && v->m->rc > 1) set(vm, v, MEM(mem_copy(vm, v->m->data, v->m->type, v->m->extra)));
        bits = (u64)(uintptr_t)v->m->data;
    } else if (v->t == T_STR && raw) {
        if (ref && v->s->rc > 1) set(vm, v, STR(str_new(vm, v->s->s, v->s->len)));
        if (ref) { v->s->hash = 0; l->text = to->text; }
        bits = (u64)(uintptr_t)v->s->s;
    } else if ((to->kind == C_VOID && !(ref && v->t <= T_FLT)) || (to->text && v->t <= T_FLT)) C_FAIL("TypeError", "%s(): argument %u: a pointer cannot be made from %s", f->name, i, type_names[v->t]);
    else {
        static Ctype word = {"pointer", C_U64, 8, 8};
        u8 *p = c_loan(vm, l, to->kind == C_VOID ? &word : to, v, true);
        if (!p) return false;
        bits = (u64)(uintptr_t)p;
    }
    c_push(q, bits, false);
    return true;
}
static Value c_result(Vm *vm, Ctype *t, u8 *p) {
    if (t->kind == C_VOID) return NIL;
    if (!t->of || t->kind != C_U64) return mem_load(vm, p, t);
    char *s;
    memcpy(&s, p, sizeof s);
    return !s ? NIL : t->of->text || (t->fixed && !strcmp(t->of->name, "unsigned char")) ? str_lit(vm, s) : INT((i64)(intptr_t)s); // text is copied, any other pointer is an address
}
static int c_call(Vm *vm, Ins *pc, Fn *f, Value *a, u64 refs) {
    Value *v = a + 2;
    u32 n = pc->b;
    Cfn *c = f->c;
    if (n && v->t == T_UNDEF) { v++; n--; refs >>= 1; } // called as a field: see ph_method
    Regs q; // the registers that no argument uses may hold anything
    q.ni = q.nf = q.ns = 0;
    Loan loan[32];
    u64 out[2] = {0};
    Mem *back = NULL;
    bool ok = true;
    if (!c->at) { set(vm, &vm->err, error_new(vm, "Error", "%s() is only described: lib(\"name\", File).%s() calls it", f->name, f->name)); ok = false; }
    else if (n < c->n || (n > c->n && !c->more) || n > 32) { set(vm, &vm->err, error_new(vm, "ArgumentCountError", "%s(): %u arguments, expected %u", f->name, n, c->n)); ok = false; }
    if (ok && c->ret->kind > C_ANY && c->ret->kind != C_VOID) {
        back = mem_new(vm, c->ret->type);
        if (!c_whole(c->ret)) c_push(&q, (u64)(uintptr_t)back->data, false);
    }
    u32 done = 0;
    for (; ok && done < n; done++) { loan[done].p = NULL; loan[done].text = false; ok = c_pass(vm, f, &q, loan + done, done < c->n ? c->arg[done] : NULL, v + done, done + 1, refs >> done & 1); }
    if (ok && q.ns > C_SLOTS) { set(vm, &vm->err, error_new(vm, "Error", "%s(): too many arguments for a C call", f->name)); ok = false; }
#if !defined(__x86_64__)
    for (u32 i = 0; ok && i <= c->n; i++) if ((i < c->n ? c->arg[i] : c->ret)->kind == C_STRUCT) { set(vm, &vm->err, error_new(vm, "Error", "%s(): structs by value are not supported here yet", f->name)); ok = false; }
#endif
    if (ok) c_jump(c->at, &q, back ? C_KIND(c->ret) : c->ret->kind == C_F32 || c->ret->kind == C_F64 ? 1 : 0, (u8 *)out);
    for (u32 i = 0; i < done; i++) {
        Loan *l = loan + i;
        if (l->text) v[i].s->len = (u32)strnlen(v[i].s->s, v[i].s->cap); // char * is text up to its zero, void * is all bytes
        if (!l->p) continue;
        if (ok && refs >> i & 1) {
            Value x = NIL;
            if (l->list) { x = ARR(arr_new(vm)); for (u32 j = 0; j < l->n; j++) arr_push(vm, x.a, mem_load(vm, l->p + j * l->t->size, l->t)); }
            else x = mem_load(vm, l->p, l->t);
            set(vm, v + i, x);
        }
        if (l->p != l->small) unmem(vm, l->p);
    }
    Value r = NIL;
    if (!ok) { if (back) drop(vm, MEM(back)); }
    else if (back) { if (c_whole(c->ret)) memcpy(back->data, out, c->ret->size); r = MEM(back); }
    else r = c_result(vm, c->ret, (u8 *)out);
    for (u32 i = 0; i < n; i++) if (!(refs >> i & 1)) ph_clear(vm, v + i, 1);
    if (ok) return set(vm, a, r);
    r = vm->err; vm->err = NIL;
    return call_error(vm, pc, a, r);
}
API Value *ph_named(Value *b, Value *c) { return named(b, c); }
static u32 c_hash(Fn *f) { // of what the loops know about a C function
    u32 h = 2166136261u;
    #define MIX(s) for (const char *p = (s); *p; p++) h = (h ^ (u8)*p) * 16777619u
    MIX(f->name);
    for (u32 i = 0; i <= f->c->n; i++) {
        Ctype *t = i < f->c->n ? f->c->arg[i] : f->c->ret;
        for (u32 q = 0; t && q < 3; q++, t = t->of) { h = (h ^ (t->kind | t->fixed << 8 | t->size << 9)) * 16777619u; if (t->name) MIX(t->name); }
    }
    #undef MIX
    return h;
}
API bool ph_same_c(Value *v, Value *k) { // native executable: the constant k is the first function found that is declared like the one of the run
    if (k->t == T_FN || !v->f->fn->c || !v->f->fn->c->at || (i64)c_hash(v->f->fn) != k->i) return false;
    *k = *v;
    return true;
}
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

static Value n_lib(Vm *vm, int n, Value *v), n_cstr(Vm *vm, int n, Value *v);
static const struct { const char *name; Native fn; int min, max; } natives[] = {
#define N(name, min, max) {#name, n_##name, min, max}
    N(count, 1, 1), N(strlen, 1, 1), N(type, 1, 1), N(clock, 0, 0), N(keys, 1, 1), N(values, 1, 1), N(range, 2, 2),
    N(lib, 2, 2), N(cstr, 1, 1), N(join, 2, 2), N(html, 1, 1), N(json, 1, 1), N(error, 2, 2), N(ob_start, 0, 0), N(ob_get_clean, 0, 0),
};
// Functions that call ph code are written in ph: no C frame in between.
static const char prelude[] =
    "fn array_map($f, $a) { $r = []; foreach ($a as $k => $v) $r[$k] = $f($v); return $r }\n"
    "fn array_filter($a, $f) { $r = []; foreach ($a as $k => $v) if ($f($v)) $r[$k] = $v; return $r }\n"
    "fn array_reduce($a, $f, $r = null) { foreach ($a as $v) $r = $f($r, $v); return $r }\n";

static Value *names_get(Type *t, const char *name) { return arr_get(t->names.a, name); }
static Clo *function_value(Vm *vm, Fn *f) { // freed with the VM: its counter never gets to zero
    Clo *clo = keep(vm, sizeof(Clo));
    *clo = (Clo){.rc = 1u << 30, .fn = f};
    return clo;
}
static void define(Vm *vm, Type *in, const char *name, Fn *f) { arr_put(vm, writable(vm, &in->names), name, FN(function_value(vm, f))); }
static Fn *fn_new(Vm *vm, const char *name, const char *file) {
    Fn *f = mem(vm, NULL, sizeof *f);
    *f = (Fn){.name = name, .file = file, .exact = 0xFFFF, .id = vm->nfns};
    GROW(vm, vm->fns, vm->nfns);
    return vm->fns[vm->nfns++] = f;
}

// --------------------------------------------------------------------------------------- lexer

typedef struct Node Node;
enum { N_LIT, N_VAR, N_REG, N_ARR, N_IDX, N_BIN, N_NOT, N_ASSIGN, N_INC, N_AND, N_OR, N_COAL, N_TERN, N_CALL, N_FN, N_ISSET,
       N_STATE, N_IS, N_UNIT, S_AS, S_EXPR, S_ECHO, S_IF, S_WHILE, S_DO, S_FOR, S_FOREACH, S_RETURN, S_BREAK, S_CONTINUE, S_BLOCK, S_TRY, S_THROW, S_UNSET };
// Children in a, b, c, d; lists linked by next. op: operation, variable slot or another integer.
struct Node { u8 kind; bool post, sure; int op; u32 line; Node *a, *b, *c, *d, *next; Value v; Fn *fn; const char *name; };

typedef struct Scope { // function being parsed
    struct Scope *up;
    Fn *fn;
    const char **names; u32 nnames;
    bool *assigned; u32 *line;
    Type **types;            // declared with $x: T
    bool *sure; int nest;    // and not inside a block, deeper than nest: from there on it is always a T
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
    Vm *vm;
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
    Todo *todo; u32 ntodo;
    Str **texts; u32 ntexts;              // those of the nodes, released at the end even after an error
    Chunk *mem;
    jmp_buf fail;
} Parser;

static _Noreturn void fail(Parser *p, u32 line, const char *fmt, ...) {
    int n = snprintf(p->vm->msg, sizeof p->vm->msg, "%s:%u: ", p->file, line);
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(p->vm->msg + n, sizeof p->vm->msg - n, fmt, ap);
    va_end(ap);
    longjmp(p->fail, 1);
}
static void *alloc(Parser *p, size_t n) { // lives as long as the parse
    n = (n + 15) & ~(size_t)15;
    if (!p->mem || p->mem->used + n > 1 << 16) {
        Chunk *c = mem(p->vm, NULL, sizeof(Chunk) + (n > 1 << 16 ? n : 1 << 16) + 16);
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
        } else if (s + 1 < end && s[0] == '/' && s[1] == '*') {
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
        bool hex = c == '0' && s + 1 < end && (s[1] | 32) == 'x', flt = false;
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
        Str *t = str_new(p->vm, buf, n);
        bool ok = hex ? n > 2 : str_num(t, &p->lit) == 2;
        drop(p->vm, STR(t));
        if (!ok) fail(p, p->line, "invalid number");
        if (hex) p->lit = INT((i64)strtoull(buf, NULL, 16));
        p->tok = T_LIT; p->len = (u32)(s - p->at); p->pos = s;
        return;
    }
    if (c == '"' || c == '\'') { p->tok = T_QUOTE; p->len = 1; p->pos = s + 1; return; }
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
    if (v.t == T_STR) { GROW(p->vm, p->texts, p->ntexts); p->texts[p->ntexts++] = v.s; }
    Node *n = node(p, N_LIT, NULL, NULL);
    n->v = v;
    return n;
}

static int local_find(Scope *s, const char *name, u32 len) {
    for (u32 i = 0; i < s->nnames; i++) if (strlen(s->names[i]) == len && !memcmp(s->names[i], name, len)) return (int)i;
    return -1;
}
static int local(Parser *p, const char *name, u32 len) {
    Scope *s = p->scope;
    int i = local_find(s, name, len);
    if (i >= 0) return i;
    if (s->nnames >= 30000) fail(p, p->tline, "too many variables");
    char *copy = alloc(p, len + 1);
    memcpy(copy, name, len);
    if (!(s->nnames & (s->nnames - 1))) { // doubles at every power of two
        u32 cap = s->nnames ? s->nnames * 2 : 1;
        const char **names = alloc(p, cap * sizeof *names); bool *as = alloc(p, cap); u32 *line = alloc(p, cap * sizeof *line);
        Type **types = alloc(p, cap * sizeof *types);
        bool *sure = alloc(p, cap);
        if (s->nnames) {
            memcpy(sure, s->sure, s->nnames);
            memcpy(types, s->types, s->nnames * sizeof *types);
            memcpy(names, s->names, s->nnames * sizeof *names); memcpy(as, s->assigned, s->nnames);
            memcpy(line, s->line, s->nnames * sizeof *line);
        }
        s->names = names; s->assigned = as; s->line = line; s->types = types; s->sure = sure;
    }
    s->names[s->nnames] = copy;
    s->line[s->nnames] = p->tline;
    return (int)s->nnames++;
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
        if (v) { n->kind = N_STATE; n->op = (int)v->i; return n; }
    }
    n->op = local(p, name, len);
    n->sure = p->scope->sure[n->op];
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
    n = root(n);
    if (n->kind == N_STATE) return;
    if (n->kind != N_VAR) fail(p, n->line, "this expression cannot be assigned");
    p->scope->assigned[n->op] = true;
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
static Str *intern(Vm *vm, Str *s) { // one copy of each text: named() finds keys by address. Takes and gives a reference
    if (vm->words.t != T_ARR) vm->words = ARR(arr_new(vm));
    i64 hash = str_hash(s);
    arr_slot(vm, vm->words.a, hash, s);
    Str *one = hash_at(vm->words.a, hash, s)->k;
    one->rc++;
    drop(vm, STR(s));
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
        if (!v && !in) v = names_get(p->vm->root, part);
        if (!v || !name[n]) return v;
        if (!(in = as_type(v))) return NULL;
        name += n + 1;
    }
}
static Type *type_named(Parser *p, const char *name, Type *in, u32 line) { // creates it if in is null and it does not exist
    Value *v = in ? names_get(in, name) : find(p, name);
    if (v && !as_type(v)) fail(p, line, "%s is a function, not a type", name);
    if (v) return as_type(v);
    if (in) fail(p, line, "%s has no type %s", in->name, name);
    Type *t = type_new(p->vm, strcpy(keep(p->vm, strlen(name) + 1), name), K_TYPE);
    t->line = line;
    arr_put(p->vm, writable(p->vm, &p->unit->names->names), name, TYPE(t));
    return t;
}
static bool ahead(Parser *p, char c);
static Ctype *array_of(Parser *p, Ctype *of, i64 n) {
    Vm *vm = p->vm;
    for (u32 i = 0; i < vm->ntypes; i++) {
        Ctype *c = vm->types[i]->ct;
        if (c && c->kind == C_ARRAY && c->of == of && c->n == n && vm->types[i]->kind == K_MEMORY) return c;
    }
    if (n <= 0 || n * of->size > INT32_MAX) fail(p, p->tline, "invalid array size");
    char *name = keep(vm, strlen(of->name) + 24);
    sprintf(name, "%s[%lld]", of->name, (long long)n);
    Type *t = type_new(vm, name, K_MEMORY);
    t->known = true;
    t->ct = keep(vm, sizeof(Ctype));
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
    Ctype *t = keep(p->vm, sizeof *t);
    *t = (Ctype){.name = "pointer", .kind = C_U64, .size = sizeof(void *), .align = _Alignof(void *), .of = of, .fixed = fixed};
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
    if (p->tok == T_NAME) { *name = intern(p->vm, str_new(p->vm, p->at, p->len)); drop(p->vm, STR(*name)); next(p); } // words owns it
    if (!function) return dimensions(p, t);
    expect(p, ')'); expect(p, '(');
    for (int depth = 1; depth; next(p)) { depth += (p->tok == '(') - (p->tok == ')'); if (p->tok == T_END) unexpected(p, ")"); if (!depth) break; }
    expect(p, ')');
    static Ctype code = {"function", C_VOID};
    return pointer_to(p, &code, true);
}
static Ctype *layout(Parser *p, const char *name, bool joined) { // { fields }, of a struct or of a union
    enum { MAX = 1000 };
    Ctype *c = keep(p->vm, sizeof *c);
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
    c->f = memcpy(keep(p->vm, n * sizeof *f), f, n * sizeof *f);
    c->type = type_new(p->vm, name, K_MEMORY);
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
        if (!t->ct) { t->ct = keep(p->vm, sizeof(Ctype)); *t->ct = *m->ct; t->ct->type = t; t->ct->name = t->name; }
    }
    if (eat(p, ':')) do {
        Type *a = type_name(p);
        if (a->kind != K_TYPE) fail(p, line, "%s has no methods: use = for the memory", a->name);
        if (type_is(a, t, 0)) fail(p, line, "%s would contain itself", t->name);
        a->known = true;
        GROW(p->vm, t->list, t->nlist);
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
    arr_put(c->p->vm, writable(c->p->vm, &c->macros), key, TYPE(m));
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
static Value c_value(Parser *p, int min) {
    static const struct { int tok, prec; } ops[] = {{'?', 1}, {C2('|', '|'), 2}, {C2('&', '&'), 3}, {'|', 4}, {'^', 5}, {'&', 6}, {C2('=', '='), 7}, {C2('!', '='), 7},
        {'<', 8}, {'>', 8}, {C2('<', '='), 8}, {C2('>', '='), 8}, {C2('<', '<'), 9}, {C2('>', '>'), 9}, {'+', 10}, {'-', 10}, {'*', 11}, {'/', 11}, {'%', 11}};
    Value a = c_unary(p);
    for (;;) {
        int op = p->tok, prec = 0;
        for (u32 i = 0; i < sizeof ops / sizeof *ops; i++) if (ops[i].tok == op) prec = ops[i].prec;
        if (!prec || prec <= min) return a;
        next(p);
        if (op == '?') { Value b = c_value(p, 0); expect(p, ':'); Value c = c_value(p, 0); a = (a.t == T_FLT ? a.d != 0 : a.i != 0) ? b : c; continue; }
        Value b = c_value(p, prec);
        if (a.t == T_FLT || b.t == T_FLT) {
            double x = number(&a), y = number(&b);
            if (op == '<' || op == '>') a = INT(op == '<' ? x < y : x > y);
            else if (op == '+' || op == '-' || op == '*' || op == '/') a = FLT(op == '+' ? x + y : op == '-' ? x - y : op == '*' ? x * y : x / y);
            else unexpected(p, "an integer");
            continue;
        }
        i64 x = a.i, y = b.i;
        if ((op == '/' || op == '%') && (!y || y == -1)) { if (!y && p->header != 2) unexpected(p, "a divisor"); a.i = op == '%' || !y ? 0 : (i64)(0 - (u64)x); continue; }
        switch (op) {
        case C2('|', '|'): a.i = x || y; break;
        case C2('&', '&'): a.i = x && y; break;
        case C2('=', '='): a.i = x == y; break;
        case C2('!', '='): a.i = x != y; break;
        case C2('<', '='): a.i = x <= y; break;
        case C2('>', '='): a.i = x >= y; break;
        case C2('<', '<'): a.i = (i64)((u64)x << (y & 63)); break;
        case C2('>', '>'): a.i = x >> (y & 63); break;
        case '|': a.i = x | y; break;
        case '^': a.i = x ^ y; break;
        case '&': a.i = x & y; break;
        case '<': a.i = x < y; break;
        case '>': a.i = x > y; break;
        case '+': a.i = (i64)((u64)x + (u64)y); break;
        case '-': a.i = (i64)((u64)x - (u64)y); break;
        case '*': a.i = (i64)((u64)x * (u64)y); break;
        case '/': a.i = x / y; break;
        case '%': a.i = x % y; break;
        }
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
static const char *path_from(Vm *vm, const char *file, const char *path);
static char *c_open(Parser *p, const char *file, size_t *len) { // and remembers the file: an executable needs it inside
    Vm *vm = p->vm;
    char *src = file_read(file, len);
    if (!src) return NULL;
    char *text = c_copy(p, src, src + *len);
    free(src);
    for (u32 i = 0; i < vm->nunits; i++) if (!strcmp(vm->units[i]->file, file)) return text;
    Unit *u = keep(vm, sizeof *u);
    *u = (Unit){.file = file, .names = p->unit->names};
    GROW(vm, vm->units, vm->nunits);
    vm->units[vm->nunits++] = u;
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
        else if (!strcmp(what, "undef")) { c_flush(c); Value *m = arr_get(c->macros.a, c_copy(p, rest, c_token(rest, e))); if (m) { Str *k = str_new(p->vm, rest, (u32)(c_token(rest, e) - rest)); arr_del(p->vm, c->macros.a, str_hash(k), k); drop(p->vm, STR(k)); } }
        else if (!strcmp(what, "pragma")) {
            if (!strncmp(rest, "once", 4)) arr_put(p->vm, writable(p->vm, &c->once), file, BOOL(1));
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
                found = c_open(p, full = path_from(p->vm, from, path), &n);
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
    char *key = keep(p->vm, strlen(name) + 8);
    sprintf(key, "struct %s", name);
    Value *v = names_get(p->unit->names, key);
    if (v) return as_type(v);
    Type *t = type_new(p->vm, key, K_MEMORY);
    t->known = true;
    t->ct = keep(p->vm, sizeof(Ctype));
    *t->ct = (Ctype){.name = key, .kind = C_VOID, .type = t};
    arr_put(p->vm, writable(p->vm, &p->unit->names->names), key, TYPE(t));
    return t;
}
static void c_constant(Parser *p, const char *name, Value v) {
    arr_put(p->vm, writable(p->vm, &p->unit->names->names), c_key(p, name), v);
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
static Cfn *signature(Parser *p, Ctype *ret) { // from the open parenthesis
    enum { MAX = 32 };
    Cfn *c = keep(p->vm, sizeof *c);
    Ctype *arg[MAX];
    c->ret = ret;
    expect(p, '(');
    while (p->tok != ')') {
        if (eat(p, C3('.', '.', '.'))) { c->more = true; break; }
        Str *name = NULL;
        Ctype *t = ctype(p);
        bool fixed = p->fixed;
        t = declarator(p, t, &name);
        if (p->tok == '(') { signature(p, t); t = pointer_to(p, t, false); } // a function is passed as a pointer
        while (eat(p, '[')) { if (p->tok != ']') c_value(p, 0); expect(p, ']'); t = pointer_to(p, t, fixed); } // [] first
        if (t->kind == C_ARRAY) t = pointer_to(p, t->of, fixed);
        if (t->kind == C_VOID && p->tok == ')' && !c->n && !name) break;
        if (c->n == MAX) unexpected(p, ")");
        arg[c->n++] = t;
        if (!eat(p, ',')) break;
    }
    expect(p, ')');
    c->arg = memcpy(keep(p->vm, (c->n + 1) * sizeof *arg), arg, c->n * sizeof *arg);
    return c;
}
static Value c_native(Vm *vm, int n, Value *v) { (void)vm; (void)n; (void)v; return NIL; } // never called: see c_call
static void c_declaration(Parser *p) {
    Vm *vm = p->vm;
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
        char *name = strcpy(keep(vm, id->len + 1), id->s);
        Cfn *c = p->tok == '(' ? signature(p, t) : NULL;
        if (p->tok != ';' && p->tok != ',') unexpected(p, ";");
        if (c && !def) {
            Fn *f = fn_new(vm, name, p->file);
            f->native = c_native; f->c = c;
            define(vm, p->unit->names, name, f);
        } else if (def) {
            static Ctype function = {"function", C_VOID};
            if (c) t = &function;
            Type *type = t->type;
            if (!type) { type = type_new(vm, name, K_MEMORY); type->ct = t; type->known = true; }
            else if (!strncmp(type->name, "struct", 6) || !strcmp(type->name, "union")) type->name = t->name = name;
            arr_put(vm, writable(vm, &p->unit->names->names), name, TYPE(type));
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
        if (s >= end) c_constant(p, e->k->s, STR(str_new(p->vm, t.s, (u32)t.n)));
        return true;
    }
    c_begin(p, b.s, b.n);
    Value v = c_value(p, 0);
    if (p->tok == T_END) c_constant(p, e->k->s, v);
    return true;
}
static bool header(Vm *vm, Unit *u, const char *src, size_t len) { // false: message in vm->msg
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
    struct { Parser p; Cpp c; } *s = memset(mem(vm, NULL, sizeof *s), 0, sizeof *s);
    Parser *p = &s->p;
    Cpp *c = &s->c;
    *p = (Parser){.vm = vm, .unit = u, .file = u->file, .line = 1, .code = true, .header = 1};
    *c = (Cpp){.p = p, .macros = ARR(arr_new(vm))};
    bool ok = c_text(c, known, sizeof known - 1, src, len), strict = !strcmp(u->file, "lib");
    const char *at = c->out.s, *end = at + c->out.n;
    while (ok && at < end && !c_declarations(p, &at, end)) { if (strict) ok = false; else at = c_after(at, end); }
    Arr *all = c->macros.a;
    for (u32 i = 0; ok && all->h && i < all->n; i++) if (all->e[i].v.t == T_INT) c_macro(c, all->e + i);
    drop(vm, c->macros); drop(vm, c->once);
    for (Chunk *m = p->mem; m;) { Chunk *nx = m->next; unmem(vm, m); m = nx; }
    unmem(vm, s);
    return ok;
}
// lib("SDL3", SDL), lib("m", "double hypot(double x, double y);"): an ordinary array, name => function.
static Value n_lib(Vm *vm, int n, Value *v) {
    (void)n;
    if (v[0].t != T_NULL) NEED(0, T_STR);
    Type *t = v[1].t == T_INT && (u64)v[1].i < vm->ntypes ? vm->types[v[1].i] : NULL;
    bool text = v[1].t == T_STR;
    if (!text && (!t || t->kind != K_FILE)) RAISE("TypeError", "lib(): argument 2: expected C declarations or the name of a header");
    const char *name = v[0].t == T_STR ? v[0].s->s : "";
    void *lib = lib_open(name);
    if (!lib) RAISE("Error", "cannot load the library %s", name);
    if (text) {
        Unit u = {.file = "lib", .names = t = type_new(vm, "lib", K_FILE)};
        if (!header(vm, &u, v[1].s->s, v[1].s->len)) RAISE("Error", "%s", vm->msg);
    }
    Arr *a = arr_new(vm), *from = t->names.t == T_ARR ? t->names.a : NULL;
    for (u32 i = 0; from && i < from->n; i++) {
        Value *x = &from->e[i].v;
        if (x->t != T_FN || !x->f->fn->c) continue;
        Fn *f = x->f->fn;
        void *at = lib_symbol(lib, f->name);
        if (!at) {
            if (!text) continue; // headers describe more than each version of a library has
            drop(vm, ARR(a));
            RAISE("Error", "%s has no function %s", *name ? name : "the program", f->name);
        }
        Fn *g = fn_new(vm, f->name, f->file);
        g->native = f->native;
        g->c = keep(vm, sizeof(Cfn));
        *g->c = *f->c;
        g->c->at = at;
        arr_put(vm, a, f->name, FN(function_value(vm, g)));
    }
    return ARR(a);
}
NATIVE(cstr) { // the text at an address that C returned
    if (v[0].t == T_NULL) return NIL;
    NEED(0, T_INT);
    return str_lit(vm, (const char *)(intptr_t)v[0].i);
}

// Links the variables the inner function uses and the outer one owns: copied by value.
static void capture(Parser *p, Scope *in) {
    Scope *out = in->up;
    for (u32 i = in->fn->nparams; out && i < in->nnames; i++) {
        bool known = false;
        for (Scope *s = out; s && !known; s = s->up) {
            int j = local_find(s, in->names[i], (u32)strlen(in->names[i]));
            known = j >= 0 && s->assigned[j];
            if (known && !in->types[i]) in->types[i] = s->types[j];
            if (!s->up && p->unit->loose && s->fn == p->unit->main->fn) known = true; // it may come from whoever includes the file
        }
        if (!known) continue;
        Fn *f = in->fn;
        GROW(p->vm, f->cap, f->ncap);
        f->cap[f->ncap++] = (Cap){(u16)local(p, in->names[i], (u32)strlen(in->names[i])), (u16)i};
        in->assigned[i] = true;
    }
}
static void scope_end(Parser *p, Scope *s, Node *body) {
    bool loose = p->unit->loose && s->fn == p->unit->main->fn;
    for (u32 i = 0; i < s->nnames && !loose; i++)
        if (!s->assigned[i]) fail(p, s->line[i], "variable $%s is never assigned", s->names[i]);
    GROW(p->vm, p->todo, p->ntodo);
    p->todo[p->ntodo++] = (Todo){*s, body};
}
static Node *function(Parser *p, const char *name, bool closure, bool method) {
    Scope s = {.up = p->scope, .fn = fn_new(p->vm, name, p->file), .method = method};
    bool optional = false;
    Node *n = node(p, N_FN, NULL, NULL), *first = NULL, **tail = &first;
    int depth = p->depth;
    p->scope = &s;
    s.nest = p->nest + 1;
    p->depth = 1;
    expect(p, '(');
    if (method) { local(p, "this", 4); s.assigned[0] = true; s.fn->nparams = s.fn->nmin = 1; }
    while (p->tok != ')') {
        bool ref = eat_word(p, "ref");
        if (p->tok != T_VAR) unexpected(p, "a variable");
        Node *v = node(p, N_VAR, NULL, NULL);
        if (local_find(&s, p->at, p->len) >= 0) fail(p, v->line, "duplicate parameter");
        v->op = local(p, p->at, p->len);
        next(p);
        s.assigned[v->op] = true;
        s.fn->nparams++;
        if (ref && v->op >= 64) fail(p, v->line, "too many parameters before a ref one");
        if (ref) s.fn->refs |= 1ull << v->op;
        if (eat(p, ':')) s.types[v->op] = type_name(p);
        if (!ref && eat(p, '=')) {
            optional = true;
            Node *d = node(p, N_ASSIGN, v, expr(p, 0));
            d->post = true; // default value
            Node *st = node(p, S_EXPR, d, NULL);
            *tail = st; tail = &st->next;
            if (s.nnames != s.fn->nparams) fail(p, v->line, "a default value cannot use other variables");
        } else if (optional) fail(p, v->line, "required parameter after an optional one");
        else s.fn->nmin++;
        if (s.types[v->op]) { Node *as = node(p, S_AS, NULL, NULL); as->op = v->op; *tail = as; tail = &as->next; s.sure[v->op] = true; }
        if (!eat(p, ',')) break;
    }
    expect(p, ')');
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
    Vm *vm = p->vm;
    Ins *volatile none = NULL; // not a piece of a loop: the slow paths are needed
    Ins *pc = none;
    Value v = NIL;
    int e = 1;
    switch (n->op) {
#define F(name) case O_##name: e = op_##name(vm, vm->r, pc, &v, &a->v, &b->v); break;
    F(ADD) F(SUB) F(MUL) F(DIV) F(IDIV) F(MOD) F(POW) F(AND) F(OR) F(XOR) F(SHL) F(SHR) F(CONCAT)
    F(EQ) F(NE) F(ID) F(NID) F(LT) F(LE) F(GT) F(GE) F(CMP)
#undef F
    }
    if (!e) return literal(p, v);
    drop(vm, v);
    set(vm, &vm->err, NIL);
    return n;
}
static Node *binary(Parser *p, int op, Node *a, Node *b) { Node *n = node(p, N_BIN, a, b); n->op = op; n->line = a->line; return fold(p, n); }

static Node *quoted(Parser *p) { // the current token is the quote; reads up to the closing one and advances
    char q = *p->at;
    const char *s = p->pos;
    u32 line = p->tline;
    Str *part = str_new(p->vm, "", 0);
    Node *n = NULL;
    for (;; s++) {
        if (s >= p->end) { drop(p->vm, STR(part)); fail(p, line, "unterminated string"); }
        if (*s == q) break;
        if (*s == '\n') p->line++;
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
                int depth = p->depth;
                p->depth = 1;
                next(p);
                e = expr(p, 0);
                if (p->tok != '}') unexpected(p, "}");
                p->depth = depth;
                s = p->at;
            }
            n = binary(p, O_CONCAT, n, e);
            part = str_new(p->vm, "", 0);
            continue;
        }
        char c = *s;
        if (c == '\\' && s + 1 < p->end) {
            char e = s[1];
            if (e == q || e == '\\') { c = e; s++; }
            else if (q == '"') switch (e) {
                case 'n': c = '\n'; s++; break;
                case 'r': c = '\r'; s++; break;
                case 't': c = '\t'; s++; break;
                case 'e': c = 27; s++; break;
                case '0': c = 0; s++; break;
                case '$': case '{': c = e; s++; break;
            }
        }
        part = str_add(p->vm, part, &c, 1);
    }
    p->pos = s + 1;
    next(p);
    Node *text = literal(p, STR(part));
    return n ? binary(p, O_CONCAT, n, text) : text;
}
static Node *array(Parser *p) {
    Node *n = node(p, N_ARR, NULL, NULL), **tail = &n->a;
    int depth = p->depth;
    p->depth = 1;
    next(p);
    while (p->tok != ']') {
        Node *item = node(p, N_ARR, NULL, expr(p, 0)); // a key, b value
        if (eat(p, C2('=', '>'))) { item->a = item->b; item->b = expr(p, 0); }
        *tail = item; tail = &item->next;
        if (!eat(p, ',')) break;
    }
    p->depth = depth;
    expect(p, ']');
    return n;
}
static Node *include(Parser *p, bool loose);
static Node *primary(Parser *p) {
    Node *n;
    if (p->tok == T_VAR) return variable(p);
    if (p->tok == T_LIT) { n = literal(p, p->lit); next(p); return n; }
    if (p->tok == T_QUOTE) return quoted(p);
    if (p->tok == '[') return array(p);
    if (p->tok == '(') {
        int depth = p->depth;
        p->depth = 1;
        next(p);
        n = expr(p, 0);
        p->depth = depth;
        expect(p, ')');
        return n;
    }
    if (p->tok != T_NAME) unexpected(p, "an expression");
    if (eat_word(p, "true")) return literal(p, BOOL(1));
    if (eat_word(p, "false")) return literal(p, BOOL(0));
    if (eat_word(p, "null")) return literal(p, NIL);
    if (eat_word(p, "fn")) return function(p, "{closure}", true, false);
    if (eat_word(p, "include")) return include(p, true);
    if (is(p, "isset") || is(p, "empty")) {
        bool isset = is(p, "isset");
        next(p); expect(p, '(');
        n = node(p, isset ? N_ISSET : N_NOT, expr(p, 0), NULL);
        expect(p, ')');
        return n;
    }
    n = node(p, N_CALL, NULL, NULL);
    n->name = word(p, "a name");
    while (eat(p, '.')) {
        const char *part = word(p, "a name");
        char *whole = alloc(p, strlen(n->name) + strlen(part) + 2);
        sprintf(whole, "%s.%s", n->name, part);
        n->name = whole;
    }
    if (p->tok != '(') { // a constant of a header, or the header itself for lib()
        const char *dot = strrchr(n->name, '.');
        char *key = alloc(p, strlen(n->name) + 2);
        size_t at = dot ? (size_t)(dot - n->name) + 1 : 0;
        memcpy(key, n->name, at);
        key[at] = '#';
        strcpy(key + at + 1, n->name + at);
        Value *v = find(p, key);
        if (v) return literal(p, copy(*v));
        Type *t = as_type(find(p, n->name));
        if (t && t->kind == K_FILE) return literal(p, INT(t->id));
        unexpected(p, "( after the function name");
    }
    return n;
}
static Node *arguments(Parser *p, Node *call) {
    Node **tail = &call->b;
    int depth = p->depth;
    call->post = true; // arguments already read
    p->depth = 1;
    next(p);
    while (p->tok != ')') {
        *tail = node(p, S_EXPR, NULL, NULL);
        (*tail)->post = eat_word(p, "ref");
        (*tail)->a = expr(p, 0);
        if ((*tail)->post) lvalue(p, (*tail)->a);
        tail = &(*tail)->next;
        call->op++;
        if (!eat(p, ',')) break;
    }
    if (call->op > 200) fail(p, call->line, "too many arguments");
    p->depth = depth;
    expect(p, ')');
    return call;
}
static Node *postfix(Parser *p) {
    Node *n = primary(p);
    for (;;) {
        if (eat(p, '.')) { // also at the start of a line; a field, or a method if ( follows
            Str *name = p->tok == T_NAME ? str_new(p->vm, p->at, p->len) : NULL;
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
            int depth = p->depth;
            p->depth = 1;
            next(p);
            n = node(p, N_IDX, n, p->tok == ']' ? NULL : expr(p, 0));
            p->depth = depth;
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
static Node *unary(Parser *p) {
    int t = p->tok;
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
            int depth = p->depth;
            p->depth = 1;
            if (p->tok != ':') n->b = expr(p, 1);
            p->depth = depth;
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
static Node *paren(Parser *p) { // ( expression )
    p->depth++;
    expect(p, '(');
    Node *n = expr(p, 0);
    p->depth--;
    expect(p, ')');
    return n;
}
static Node *body(Parser *p) { p->nest++; Node *n = statement(p); p->nest--; return n ? n : node(p, S_BLOCK, NULL, NULL); }
static bool ahead(Parser *p, char c) { // is c the first character after the current token?
    const char *s = p->pos;
    while (s < p->end && (*s == ' ' || *s == '\t')) s++;
    return s < p->end && *s == c;
}
static void top_level(Parser *p, const char *what) { if (p->nest || p->scope->up || p->scope->fn != p->unit->main->fn) fail(p, p->tline, "%s goes at file level", what); }

static Node *statement(Parser *p) {
    Node *n, **tail;
    if (eat(p, ';')) return NULL;
    if (p->tok == '{') return block(p);
    if (p->tok == T_HTML) {
        n = node(p, S_ECHO, literal(p, STR(str_new(p->vm, p->at, p->len))), NULL);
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
        if (eat(p, C2('=', '>'))) { n->b = n->c; lvalue(p, n->b); n->c = postfix(p); }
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
    if (is(p, "break") || is(p, "continue")) { n->kind = is(p, "break") ? S_BREAK : S_CONTINUE; next(p); end_statement(p); return n; }
    if (eat_word(p, "throw")) { n->kind = S_THROW; n->a = expr(p, 0); end_statement(p); return n; }
    if (eat_word(p, "try")) {
        n->kind = S_TRY; n->a = block(p); tail = &n->b;
        while (eat_word(p, "catch")) {
            Node *c = node(p, S_BLOCK, NULL, NULL);
            expect(p, '(');
            if (p->tok != T_NAME) unexpected(p, "the error type");
            c->v = literal(p, STR(str_new(p->vm, p->at, p->len)))->v;
            next(p);
            c->a = variable(p); lvalue(p, c->a);
            expect(p, ')');
            c->b = block(p);
            *tail = c; tail = &c->next;
        }
        if (!n->b) unexpected(p, "catch");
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
            Fn *f = function(p, strcpy(keep(p->vm, strlen(full) + 1), full), false, in)->fn;
            p->scope = up;
            if (names_get(in ? in : p->unit->names, part)) fail(p, line, "%s already exists", full);
            define(p->vm, in ? in : p->unit->names, part, f);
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
    if (is(p, "state") && ahead(p, '$')) {
        top_level(p, "state");
        next(p);
        if (local_find(p->scope, p->at, p->len) >= 0) fail(p, p->tline, "$%.*s is already used: declare the state before", (int)p->len, p->at);
        char *name = alloc(p, p->len + 2);
        name[0] = '$';
        memcpy(name + 1, p->at, p->len);
        if (names_get(p->unit->names, name)) fail(p, p->tline, "%s already exists", name);
        GROW(p->vm, p->vm->state, p->vm->nstate);
        p->vm->state[p->vm->nstate] = NIL;
        arr_put(p->vm, writable(p->vm, &p->unit->names->names), name, INT(p->vm->nstate++));
        n->kind = S_EXPR;
        n->a = node(p, N_ASSIGN, variable(p), NULL);
        n->a->b = eat(p, '=') ? expr(p, 0) : literal(p, NIL);
        end_statement(p);
        return n;
    }
    if (p->tok == T_VAR && ahead(p, ':')) { // $x: T = value
        Node *v = variable(p);
        expect(p, ':');
        if (v->kind != N_VAR) fail(p, v->line, "a state cannot have a type yet");
        Type *t = type_name(p), **known = &p->scope->types[v->op];
        if (*known && *known != t) fail(p, v->line, "the variable is already a %s", (*known)->name);
        p->scope->types[v->op] = t;
        lvalue(p, v);
        n->kind = S_EXPR;
        n->a = node(p, N_ASSIGN, v, NULL);
        n->a->b = eat(p, '=') ? expr(p, 0) : literal(p, NIL);
        end_statement(p);
        p->scope->sure[v->op] |= p->nest == p->scope->nest;
        return n;
    }
    n->kind = S_EXPR;
    n->a = expr(p, 0);
    end_statement(p);
    return n;
}

// ------------------------------------------------------------------------ bytecode generation

// Rule for temporaries: a register above the variables holds no memory once it is no longer needed.
typedef struct { Parser *p; Vm *vm; Fn *f; Scope *s; u32 nloc, top, line; int brk, cont; bool loop, guarded, tail; } Gen; // guarded: inside try. tail: the call generated next is all that is left to do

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
    GROW(g->vm, f->line, f->ncode);
    GROW(g->vm, f->code, f->ncode);
    f->line[f->ncode] = g->line;
    f->code[f->ncode] = (Ins){.op = (u16)op, .a = (u16)a, .b = (u16)b, .c = (u16)c};
    return f->ncode++;
}
static u32 constant(Gen *g, Value v) { // takes ownership of v
    Fn *f = g->f;
    if (v.t == T_STR) v.s = intern(g->vm, v.s);
    for (u32 i = f->nk > 64 ? f->nk - 64 : 0; i < f->nk; i++)
        if (v.t != T_ARR && f->k[i].t == v.t && (v.t == T_STR ? str_eq(v.s, f->k[i].s) : f->k[i].i == v.i)) { drop(g->vm, v); return i; }
    if (f->nk >= 65000) drop(g->vm, v), fail(g->p, g->line, "too many constants");
    GROW(g->vm, f->k, f->nk);
    f->k[f->nk] = v;
    return f->nk++;
}
static void patch(Gen *g, u32 at, u32 target) {
    int d = (int)target - (int)at;
    if (d < -32768 || d > 32767) fail(g->p, g->line, "jump too long");
    g->f->code[at].a = (u16)d;
}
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
    if (*s && (*s)->rc != 1u << 30) { (*s)->rc++; *s = intern(g->vm, *s); drop(g->vm, STR(*s)); } // words owns it
    return true;
}
static bool folded(Gen *g, Node *n, Value *out) { // literals and arrays of literals become constants
    if (n->kind == N_LIT) { *out = copy(n->v); return true; }
    if (n->kind != N_ARR) return false;
    Arr *a = arr_new(g->vm);
    for (Node *it = n->a; it; it = it->next) {
        Value v; i64 i = a->next; Str *s = NULL;
        bool ok = !it->a || literal_key(g, it->a, &i, &s);
        if (!ok || !folded(g, it->b, &v)) { drop(g->vm, ARR(a)); return false; }
        set(g->vm, arr_slot(g->vm, a, i, s), v);
    }
    *out = ARR(a);
    return true;
}
static u32 ex(Gen *g, Node *n, int dst);
static void release_reg(Gen *g, Node *n, u32 reg) { if (reg >= g->nloc && heapy(n)) emit(g, O_FREE, reg, 0, 0); }
static u32 operand(Gen *g, Node *n, int *k);
static void free_operand(Gen *g, Node *n, u32 reg, int k);
// A literal with string keys, or for a variable with a layout, is a constant with holes: it is copied, then the holes are
// filled. False if this is not one, or if it could fail in another order than usual: nothing was emitted.
static bool calm(Node *n) { // it changes nothing
    if (!n || n->kind == N_LIT || n->kind == N_VAR) return true;
    return (n->kind == N_BIN || n->kind == N_IDX || n->kind == N_NOT) && calm(n->a) && calm(n->b);
}
static bool record(Gen *g, Node *n, Ctype *t, Type *type, u32 d) {
    Vm *vm = g->vm;
    if (n->kind != N_ARR || !n->a) return false;
    Arr *a = arr_new(vm);
    u32 items = 0, holes = 0;
    bool ok = true;
    for (Node *it = n->a; ok && it; it = it->next, items++) {
        Value v = NIL; i64 i = a->next; Str *s = NULL;
        ok = !it->a == !n->a->a && (!it->a || (literal_key(g, it->a, &i, &s) && (s || !t || t->kind == C_ARRAY)));
        if (ok && !folded(g, it->b, &v)) { holes++; if (t) ok = calm(it->b); }
        if (ok) set(vm, arr_slot(vm, a, i, s), v); else drop(vm, v);
    }
    Value made = ARR(a);
    ok = ok && a->count == items && holes <= 32 && (t || a->h);
    if (ok && t) {
        Mem *m = mem_new(vm, type);
        ok = !mem_store(vm, NULL, m->data, t, &made, NULL);
        if (ok) { drop(vm, made); made = MEM(m); } else { drop(vm, MEM(m)); set(vm, &vm->err, NIL); }
    }
    if (!ok) { drop(vm, made); return false; }
    u32 top = g->top, reg[32], at = 0;
    int k[32];
    if (!t) emit(g, O_MOV_K, d, 0, constant(g, made));
    for (int fill = t ? 0 : 1; fill < 2; fill++) { // a layout converts what it is given, and that may fail: only after all the values
        if (fill && t) emit(g, O_MOV_K, d, 0, constant(g, made));
        at = items = 0;
        for (Node *it = n->a; it; it = it->next, items++) {
            Value v, key = it->a ? it->a->v : t && t->kind == C_STRUCT ? STR(t->f[items].name) : INT(items);
            if (folded(g, it->b, &v)) { drop(vm, v); continue; }
            if (!fill || !t) reg[at] = operand(g, it->b, k + at);
            if (fill) {
                emit(g, O_LREF, d, 0, 0);
                emit(g, O_LIDX_K, 0, 0, constant(g, copy(key)));
                emit(g, O_LPUT + k[at], 0, 0, reg[at]);
                free_operand(g, it->b, reg[at], k[at]);
                if (!t) g->top = top;
            }
            at++;
        }
    }
    g->top = top;
    return true;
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

typedef struct { u32 slot, n; bool state; Node *key[32]; u32 reg[32]; int k[32]; } Path;
static void path_keys(Gen *g, Node *n, Path *p) { // evaluates the keys, left to right
    if (n->kind == N_VAR || n->kind == N_STATE) { p->slot = (u32)n->op; p->state = n->kind == N_STATE; p->n = 0; return; }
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
static void path_free(Gen *g, Path *p) { for (u32 i = 0; i < p->n; i++) if (p->key[i]) free_operand(g, p->key[i], p->reg[i], p->k[i]); }

static void assign_from(Gen *g, Node *target, u32 reg) { // reg holds the value and still belongs to the caller
    Node value = {.kind = N_REG, .op = (int)reg, .line = target->line};
    Node as = {.kind = N_ASSIGN, .a = target, .b = &value, .line = target->line};
    u32 top = g->top;
    ex(g, &as, -2);
    g->top = top;
}

static void convert(Gen *g, Type *t, u32 reg, u32 to) {
    u32 k = constant(g, INT(t->id)), base = base_of(g->vm, t);
    g->f->k[k].x = base < T_MEM ? base + 1 : 0; // op_AS looks at this first
    emit(g, O_AS_K, to, reg, k);
}
static u32 surely(Gen *g, Node *n) { // the tag its value always has, if that is easy to see, or T_NULL
    if (n->kind == N_LIT) return n->v.t;
    if (n->kind == N_VAR) { u32 b = n->sure ? base_of(g->vm, g->s->types[n->op]) : T_NULL; return b < T_MEM ? b : T_NULL; }
    if (n->kind != N_BIN || !n->b) return T_NULL;
    u32 a = surely(g, n->a), b = surely(g, n->b);
    if ((a != T_INT && a != T_FLT) || (b != T_INT && b != T_FLT)) return T_NULL;
    if (n->op == O_ADD || n->op == O_SUB || n->op == O_MUL) return a == T_FLT || b == T_FLT ? T_FLT : T_NULL; // two ints may overflow
    return n->op >= O_AND && n->op <= O_SHR && a == T_INT && b == T_INT ? T_INT : T_NULL;
}
static void converted(Gen *g, Node *n, Type *t, u32 reg, u32 to) { // the value of n as a t. In reg until it is one
    Value v;
    u32 has = surely(g, n);
    if (n->kind == N_BIN && has && has == base_of(g->vm, t)) { ex(g, n, (int)to); return; }
    if (t->ct && record(g, n, t->ct, t, reg)) { if (to != reg) emit(g, O_TAKE, to, reg, 0); return; }
    if (n->kind == N_LIT && base_of(g->vm, t) < T_MEM) { // now, if it can be
        v = copy(n->v);
        bool done = cast(g->vm, &v, base_of(g->vm, t));
        emit(g, O_MOV_K, done ? to : reg, 0, constant(g, v));
        if (done) return;
    } else if (n->kind == N_REG) emit(g, O_MOV, reg, 0, (u32)n->op);
    else ex(g, n, (int)reg);
    convert(g, t, reg, to);
}

static u32 assign(Gen *g, Node *n, int dst) {
    Node *t = n->a, *v = n->b;
    Type *type = t->kind == N_VAR ? g->s->types[t->op] : NULL;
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
        if (g->s->types[p->slot]) convert(g, g->s->types[p->slot], reg, reg);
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
    bool early = n->kind == N_AND || n->kind == N_OR || n->kind == N_COAL || n->kind == N_TERN || n->kind == N_ARR || n->kind == N_CALL || n->kind == N_UNIT;
    d = dst >= 0 && !(early && (u32)dst < g->nloc) ? (u32)dst : reserve(g, 1);
    switch (n->kind) {
    case N_LIT: emit(g, O_MOV_K, d, 0, constant(g, copy(n->v))); break;
    case N_VAR: if (d != (u32)n->op) emit(g, O_MOV, d, 0, (u32)n->op); break;
    case N_ARR: {
        Value v;
        if (folded(g, n, &v)) { emit(g, O_MOV_K, d, 0, constant(g, v)); break; }
        if (record(g, n, NULL, NULL, d)) break;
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
    case N_NOT: { u32 r = left(g, n->a, d); emit(g, O_NOT, d, r, 0); if (r != d) release_reg(g, n->a, r); break; }
    case N_ISSET: { u32 r = left(g, n->a, d); emit(g, O_NID_K, d, r, constant(g, NIL)); if (r != d) release_reg(g, n->a, r); break; }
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
    case N_IS: { u32 r = left(g, n->a, d); emit(g, O_IS_K, d, r, constant(g, INT(n->op))); if (r != d) release_reg(g, n->a, r); break; }
    case N_UNIT: { // runs a file: as a function that receives the variables around it
        Unit *u = g->vm->units[n->op];
        u32 base = d + 1 == g->top ? d : reserve(g, 1);
        reserve(g, 1);
        if (u->loose) {
            for (u32 i = 0; i < u->nvars; i++) {
                int slot = u->needs[i] ? -1 : local_find(g->s, u->vars[i], (u32)strlen(u->vars[i]));
                if (slot <= 0 && !(slot == 0 && *u->vars[i])) continue;
                Node *item = node(g->p, N_ARR, literal(g->p, str_lit(g->vm, u->vars[i])), node(g->p, N_VAR, NULL, NULL));
                item->b->op = slot; item->next = n->a->a; n->a->a = item;
            }
            ex(g, n->a, (int)reserve(g, 1));
        }
        emit(g, O_CALL_K, base, u->loose, constant(g, copy(FN(u->main))));
        if (base != d) emit(g, O_TAKE, d, base, 0);
        break;
    }
    case N_CALL: {
        u32 fr = 0; k = 0;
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
        Clo *proto = mem(g->vm, NULL, sizeof(Clo));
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

static void st(Gen *g, Node *n);
static void list(Gen *g, Node *n) { for (; n; n = n->next) st(g, n); }
// Body of a loop: returns the list of breaks; continues go to cont, or to the current point if -1.
static int loop_body(Gen *g, Node *body, int cont) {
    Gen old = *g;
    g->brk = g->cont = 0xFFFF; g->loop = true;
    st(g, body);
    patch_all(g, g->cont, cont < 0 ? HERE : (u32)cont);
    int brk = g->brk;
    g->brk = old.brk; g->cont = old.cont; g->loop = old.loop;
    return brk;
}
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
    if (ret) r = reserve(g, 1), converted(g, n, ret, r, r); else r = ex(g, n, -1);
    g->tail = false;
    emit(g, g->f->refs ? O_RETR : O_RET, r, 0, 0);
    g->top = top;
}
static void st(Gen *g, Node *n) {
    u32 top = g->top, r, j;
    int k;
    g->line = n->line;
    switch (n->kind) {
    case N_UNIT: ex(g, n, -2); break;
    case S_AS: convert(g, g->s->types[n->op], (u32)n->op, (u32)n->op); break;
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
            Type *t = g->s->types[n->a->op];
            emit(g, O_FREE, (u32)n->a->op, 0, 0);
            if (t && base_of(g->vm, t) < T_MEM) convert(g, t, (u32)n->a->op, (u32)n->a->op);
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
        int brk = loop_body(g, n->kind == S_FOR ? n->d : n->b, -1);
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
        bool simple = n->c->kind == N_VAR && !g->s->types[n->c->op];
        u32 val = simple ? (u32)n->c->op : reserve(g, 1);
        ex(g, n->a, (int)it);
        emit(g, O_MOV_K, it + 1, 0, constant(g, INT(0)));
        start = emit(g, O_FE, 0, it, val);
        if (n->b && n->b->kind == N_VAR && !g->s->types[n->b->op]) emit(g, O_FKEY, (u32)n->b->op, it, 0);
        else if (n->b) { u32 t = reserve(g, 1); emit(g, O_FKEY, t, it, 0); assign_from(g, n->b, t); emit(g, O_FREE, t, 0, 0); }
        if (!simple) { assign_from(g, n->c, val); emit(g, O_FREE, val, 0, 0); }
        int brk = loop_body(g, n->d, (int)start);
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
    case S_BREAK: case S_CONTINUE:
        if (!g->loop) fail(g->p, n->line, "break or continue outside a loop");
        chain(g, O_JMP, 0, 0, n->kind == S_BREAK ? &g->brk : &g->cont);
        break;
    case S_THROW: r = ex(g, n->a, (int)reserve(g, 1)); emit(g, O_THROW, r, 0, 0); break;
    case S_TRY: {
        u32 start = HERE, err = reserve(g, 2), stop;
        int end = 0xFFFF;
        bool outer = g->guarded;
        g->top = top;
        g->guarded = true;
        st(g, n->a);
        g->guarded = outer;
        stop = HERE;
        chain(g, O_JMP, 0, 0, &end);
        if (stop > start) {
            GROW(g->vm, g->f->tries, g->f->ntries);
            g->f->tries[g->f->ntries++] = (Try){start, stop, HERE, err};
        }
        g->top = err + 2;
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

#define X(n) static CC int i_##n(Vm *vm, Value *r, Ins *pc) { STEP(op_##n(vm, r, pc, r + pc->a, r + pc->b, r + pc->c)) }
#define XK(n) X(n) static CC int i_##n##_K(Vm *vm, Value *r, Ins *pc) { \
    STEP(op_##n(vm, r, pc, r + pc->a, r + pc->b, FRAME(r)->k + pc->c)) }
#define STEP(call) switch (call) { \
    case 0: pc++; TAIL pc->fn(vm, r, pc); \
    case 1: pc += (int16_t)pc->a; TAIL pc->fn(vm, r, pc); \
    case 2: r = vm->r; pc = vm->pc; TAIL pc->fn(vm, r, pc); \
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
static bool jumps(int op) { return op >= O_JMP && op < O_FKEY; } // the others never return 1
static const char *const op_names[] = {OPS(X, XK)};
#undef X
#undef XK

// ----------------------------------------------------------------------------------------- JIT

typedef struct { u16 id; bool swap; i64 a, b, c, j; u32 to, leave; } Rec; // a piece. a: register, c: constant, j: type or distance
typedef struct { Rec *rec; u32 n, first, nk; Value *k; Known *how; u8 *types; Op made; } List; // the pieces of a loop: `first` is where they begin, the last is followed by 0. types: of the variables
enum { VERSIONS = 4 };
typedef struct Loop { u32 start, end; Op normal; List list[VERSIONS]; u32 nlist, heat, tries, left, late; bool plain, whole; } Loop; // whole: a function, see there. one list for each way the data was. Where the last cannot get in, the one before it tries. late: times the types came one turn later
static void loop_forget(Loop *l) {
    while (l->nlist) { List *q = l->list + --l->nlist; free(q->rec); free(q->k); free(q->how); free(q->types); }
}
static bool list_same(const List *a, const List *b) {
    if (a->n != b->n || a->nk != b->nk) return false;
    for (u32 i = 0; i < a->nk; i++) if (a->k[i].t != b->k[i].t || a->k[i].i != b->k[i].i) return false;
    for (u32 i = 0; i < a->n; i++) {
        const Rec *p = a->rec + i, *q = b->rec + i;
        if (p->id != P_K && (p->id != q->id || p->swap != q->swap || p->a != q->a || p->b != q->b || p->c != q->c || p->j != q->j || p->to != q->to || p->leave != q->leave)) return false;
    }
    return true;
}

// The JIT copies the stencil of each instruction, fills in the operands and puts the native address in Ins.fn.
// Interpreter, JIT and AOT call each other without knowing it: they all do pc->fn(vm, r, pc).
#ifdef PH_JIT
#ifndef __x86_64__
#error "JIT is only available on x86-64"
#endif
static const u8 elf[] = {
#embed "../build/stencil.o"
};
typedef struct { u8 id[16]; u16 type, mach; u32 ver; u64 entry, ph, sh; u32 flags; u16 ehs, phs, phn, shs, shn, strx; } Ehdr;
typedef struct { u32 name, type; u64 flags, addr, off, size; u32 link, info; u64 align, ent; } Shdr;
typedef struct { u32 name; u8 info, other; u16 sec; u64 val, size; } Sym;
typedef struct { u64 off; u32 type, sym; i64 add; } Rela;
typedef struct { const u8 *code; u32 size, off, nrel; const Rela *rel; } Stencil;
enum { R_ABS32 = 10, R_ABS32S = 11, R_PC32 = 2, R_PLT32 = 4 };

static struct { u8 *mem, *at; Stencil st[O_COUNT], pieces[P_COUNT]; u8 *go; const Shdr *sh; const Sym *sym; const char *str; u64 *sec; } jit;
enum { JIT_SIZE = 64 << 20 };

static void jit_protect(bool write) {
#ifdef _WIN32
    DWORD old;
    VirtualProtect(jit.mem, jit.at - jit.mem + 1, write ? PAGE_READWRITE : PAGE_EXECUTE_READ, &old);
#else
    mprotect(jit.mem, JIT_SIZE, write ? PROT_READ | PROT_WRITE : PROT_READ | PROT_EXEC);
#endif
}
static CC int loop_head(Vm *, Value *, Ins *), loop_left(Vm *, Value *, Ins *);
static void *jit_helper(const char *name) {
    if (!strcmp(name, "loop_head")) return (void *)loop_head;
    if (!strcmp(name, "loop_left")) return (void *)loop_left;
#define H(ret, fn, args) if (!strcmp(name, #fn)) return (void *)fn;
    HELPERS(H)
#undef H
    return NULL;
}
static _Noreturn void jit_broken(const char *what, const char *name) { fprintf(stderr, "ph: stencil: %s %s\n", what, name); exit(70); }

// Read-only after jit_init except for the cursor: one VM per process until there are threads.
static u8 *jit_stub(const char *name);
typedef struct { i64 a, b, c, j; const u8 *next, *jump, *leave, *head; } Holes; // head: the version to try if this one cannot get in
static void jit_put(u8 *to, const Stencil *t, const Holes *h);
static void jit_init(void) {
    const Ehdr *eh = (const Ehdr *)elf;
    jit.sh = (const Shdr *)(elf + eh->sh);
#ifdef _WIN32
    jit.mem = VirtualAlloc(NULL, JIT_SIZE, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
#else
    jit.mem = mmap(NULL, JIT_SIZE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (jit.mem == MAP_FAILED) jit.mem = NULL;
#endif
    if (!jit.mem) jit_broken("memory", "");
    jit.at = jit.mem;
    jit.sec = calloc(eh->shn, sizeof(u64));
    u32 nsym = 0;
    const Shdr **rela = calloc(eh->shn, sizeof *rela);
    for (u32 i = 0; i < eh->shn; i++) {
        const Shdr *s = jit.sh + i;
        if (s->type == 4) rela[s->info] = s;
        if (s->type == 2) { jit.sym = (const Sym *)(elf + s->off); nsym = (u32)(s->size / sizeof(Sym)); jit.str = (const char *)elf + jit.sh[s->link].off; }
        if (s->type == 1 && (s->flags & 7) == 2) { // constants used by the stencils
            jit.at = (u8 *)(((uintptr_t)jit.at + 63) & ~(uintptr_t)63);
            memcpy(jit.at, elf + s->off, s->size);
            jit.sec[i] = (u64)jit.at;
            jit.at += s->size;
        }
    }
    for (u32 i = 0; i < nsym; i++) {
        const Sym *s = jit.sym + i;
        const char *name = jit.str + s->name;
        if (!s->sec || name[1] != '_') continue;
        Stencil t = {elf + jit.sh[s->sec].off + s->val, (u32)s->size, (u32)s->val};
        const Shdr *rel = rela[s->sec];
        if (rel) { // sorted by position: those of this function
            const Rela *all = (const Rela *)(elf + rel->off);
            u32 n = (u32)(rel->size / sizeof(Rela)), lo = 0;
            for (u32 step = 1u << 20; step; step >>= 1) if (lo + step <= n && all[lo + step - 1].off < t.off) lo += step;
            t.rel = all + lo;
            while (lo + t.nrel < n && t.rel[t.nrel].off < t.off + t.size) t.nrel++;
        }
        if (name[0] == 'p') { jit.pieces[atoi(name + 2)] = t; continue; }
        for (u32 j = 0; j < t.nrel; j++) // the final jump to the next instruction just falls through
            if (t.rel[j].off == t.off + t.size - 4 && !strcmp(jit.str + jit.sym[t.rel[j].sym].name, "NEXT") && t.code[t.size - 5] == 0xE9) t.size -= 5;
        for (u32 op = 0; op < O_COUNT; op++) if (!strcmp(name + 2, op_names[op])) jit.st[op] = t;
    }
    free(rela);
    jit_stub("loop_head"); jit_stub("loop_left");
    jit.go = jit.at;
    jit.at += 16;
    jit_put(jit.go, jit.pieces + P_GO, &(Holes){0});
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
        const Sym *sym = jit.sym + rel->sym;
        const char *name = jit.str + sym->name;
        u8 *x = to + (rel->off - t->off);
        i64 v = !strcmp(name, "HA") ? h->a : !strcmp(name, "HB") ? h->b : !strcmp(name, "HC") ? h->c : !strcmp(name, "HJ") ? h->j
              : !strcmp(name, "NEXT") ? (i64)h->next : !strcmp(name, "JUMP") ? (i64)h->jump : !strcmp(name, "LEAVE") ? (i64)h->leave : h->head && !strcmp(name, "loop_head") ? (i64)h->head
              : sym->sec && jit.sec[sym->sec] ? (i64)(jit.sec[sym->sec] + sym->val) : (i64)jit_stub(name);
        v += rel->add;
        if (rel->type == R_PC32 || rel->type == R_PLT32) v -= (i64)x;
        else if (rel->type != R_ABS32 && rel->type != R_ABS32S) jit_broken("relocation", name);
        int32_t v32 = (int32_t)v;
        if (v32 != v) jit_broken("operand too large", name);
        memcpy(x, &v32, 4);
    }
}
#endif
#ifndef PH_AOT

// ---- Loops on numbers. A loop made only of operations on numbers gets a second version while it runs, for the types it
// has at that moment. It is made of pieces: the same op_X, on values that stay in machine registers. Whatever a piece
// cannot do writes the registers back and lets the normal version run that same instruction. The loop is entered only
// from its jump back, through Ins.fn of the first instruction, which is the only thing that changes.
// A small function called in the loop is copied into it. Nothing needs renaming: the registers of a call are already a window
// above those of the caller, so its instructions only shift by where the window begins, arguments are in place and `return`
// writes the result. Its frame exists only if the loop is left inside it. What a copied function cannot do leaves there.
// Arrays are not copied: the register says of which variable it is a copy, or that it holds its value for a while (ref).
enum { S_NONE = 0xFF, S_MIXED = 0xFE, S_DEAD = 0xFD, S_HOME = 16, S_COPY = 32, S_MOVE = 128, VARS = 96 }; // not reached yet; of more than one type; read no more
enum { WINDOWS = 16, DEPTH = 4, SMALL_FN = 64, MORE = 512 };
typedef struct { Fn *fn; u32 base, k, parent, call, at; } Window; // k: its constants, after the function itself; at: a of the call
typedef struct { u32 src, root, win; } Origin; // instruction in its function; variable behind the array it uses

// An access: $root[key][key]... that ends on a number, maybe inside a layout (after `outer` keys). What is found along the way is
// a view, made from the one before it. All the accesses that begin with the same keys share it, so it is checked once: on the
// way in if its keys do not change in the loop, otherwise where it is first needed, again after one of its keys is written.
// Where views do not reach, vm->ref moves over the other keys. An access that cannot go on begins again from `first`.
// A variable that the loop sets only to arrays or layouts found that way ($p = $l[$i], foreach) is a name for them: a view with no
// keys, whose element changes. It is not counted: nobody may write to it or to what it comes from. It gets its value on the way out.
// A view cannot go stale: no piece allocates, frees or separates anything. Whatever needs that leaves, and comes back through
// the way in. Inside, numbers replace numbers and arrays grow within their room, which a view does not see: it leaves too.
enum { V_SLOT = 1, V_PACKED, V_LAYOUT, V_HASH, V_INDEX, KEYS = 8 }; // V_SLOT: whatever is there. V_INDEX: an element inside a layout
typedef struct {
    bool write, append, both, layout; u8 type, field, kind[KEYS]; // both: reads, then writes the same element. kind: what each key looks into
    u32 first, last, root, n, seen, outer, key[KEYS], at[KEYS], name, view; // name: the variable set to what is found, or NO_KEY. // view: the last one, after `seen` keys; VIEWS if none
    u32 index, off, stride, count, shape; // in a layout: the key that varies, or NO_KEY
} Access;
typedef struct { u8 kind, held; bool write; u32 root, n, key[KEYS], shape, count, from; } Seen; // from: the view before, VIEWS if made on the way in. held: 1 valid now, 2 to write too. count: also the place of the last key in a record
typedef struct {
    Vm *vm; Fn *f; u32 start, n, nregs, nrec;
    Ins *code; Origin *from; Window win[WINDOWS]; u32 nwin; Value *k; Known *how; u32 nk, room; // the loop with the functions copied into it
    struct { u32 var, k, name, fn; } kind[VIEWS]; u32 nkind; // variables whose type chose a method; or the C function found under a name
    u32 *same;     // the key a temporary stands for, if it is only ever that constant or that variable, or is always taken at once
    u8 *st, *now; bool *wr, *land; // type of each register before each instruction, and now; registers written; targets of jumps
    bool calls;    // C functions
    bool each;     // it is a foreach on a packed array: its position is in a register, the elements in view 0
    u32 sure, at; // the view and the register of an element just read: writing it needs no checks
    struct { u32 key, reg; int last; } held[2][VARS]; u32 nheld[2]; // where each register or constant is: ints, floats. last: where it is needed last
    u32 *lab; Rec *rec; bool ok, retry, plain;
    Access *acc; u32 nacc, *of; Seen view[VIEWS]; u32 nview; // of: access of each instruction, plus one
    u8 (*meet)[VIEWS]; // held, the least among the jumps to each instruction
    struct { bool lent, other; u32 view; Value *like; } *var; // of each register. lent: something in it has a name. other: set in ways that names are not. view: of a name, plus one. like: what it holds
    Value *r; u32 chain, until, at_ins; // variables, to know what to expect; the access being generated; the instruction
    bool whole, *home; u8 ret; int *last; // a function: instructions whose result goes straight to the frame; type of the result; the last instruction that mentions each register
} Lc;
enum { K_CONST = 1 << 16, K_TEMP = 2 << 16, NO_KEY = 3 << 16, K_COPY = 4 << 16, K_INTO = 8 << 16 }; // the last two only in `same`

static Loop *loop_find(Fn *f, Ins *pc) {
    for (u32 i = 0; i < f->nloops; i++) if (f->code + f->loops[i].start == pc) return f->loops + i;
    return NULL;
}
static bool loop_op(int op) {
    return op <= O_FREE || (op >= O_ADD && op <= O_SHR_K) || op == O_JMP || op == O_JF || op == O_JT
        || (op >= O_JEQ && op <= O_JNGE_K) || op == O_RET || op == O_JNN || op == O_FE || op == O_FKEY || op == O_GET || op == O_GET_K
        || (op >= O_LREF && op <= O_LAPP) || op == O_LPUT || op == O_LPUT_K || op == O_LGET
        || op == O_CALL_K || op == O_CALL || op == O_TCALL_K || op == O_TCALL || op == O_CALLR || op == O_CALLR_K || op == O_LAND || op == O_METHOD_K || op == O_AS_K;
}
static bool loop_own(Lc *c, Ins *in) { // a call of the function to itself
    return c->whole && in->op == O_CALL_K && !c->from[in - c->code].win && c->k[in->c].f->fn == c->f;
}
static bool loop_tail(Lc *c, Ins *in) { return loop_own(c, in) && in[1].op == O_RET && in[1].a == in->a; } // it begins again
static u32 loop_const(Lc *c, const Value *v, u32 n, Known how) { // how the native executable will find it
    c->k = realloc(c->k, (c->nk + n) * sizeof(Value));
    c->how = realloc(c->how, (c->nk + n) * sizeof(Known));
    memcpy(c->k + c->nk, v, n * sizeof(Value));
    for (u32 i = 0; i < n; i++) c->how[c->nk + i] = (Known){how.how, how.a, how.b + i};
    return (c->nk += n) - n;
}
static bool loop_kind(Lc *c, u32 var) { // the way in checks that the variable still has this type
    Value *v = c->r + var;
    if (var >= VARS || var >= c->f->nlocals || c->nkind == VIEWS) return false;
    c->kind[c->nkind].var = var;
    c->kind[c->nkind].fn = 0;
    c->kind[c->nkind++].k = loop_const(c, &(Value){.i = (i64)type_of(v), .t = v->t, .x = c->vm->epoch}, 1, (Known){K_KIND, type_of(v) ? type_of(v)->id : NO_TYPE, v->t});
    return true;
}
static bool loop_copy(Lc *c, u32 w, u32 from, u32 end, u32 depth, u32 *root) { // root: the variable behind each register
    Window *win = c->win + w;
    Fn *f = win->fn;
    Value *fn = NULL; // the method in register holder, which is called in one of two ways, by whether it writes $this
    u32 first = c->n, base = win->base, *at = malloc((end - from) * sizeof *at), nlocals = c->f->nlocals, holder = 0, way = 0, lib = 0;
    bool ok = true;
    for (u32 j = from; j < end && ok; j++) {
        Ins in = f->code[j];
        if (base_op[in.op] == O_TCALL) in.op -= O_TCALL - O_CALL; // here it is the same
        u32 op = in.op, plain = base_op[op], back = 0;
        at[j - from] = c->n;
        if (c->n + 2 > c->room) { ok = false; break; }
        if (w && (op == O_RET || op == O_RETR)) {
            c->from[c->n] = (Origin){j, root[base + in.a], w};
            root[base - 2] = root[base + in.a];
            c->code[c->n++] = (Ins){.op = O_TAKE, .a = (u16)(base - 2), .b = (u16)(base + in.a), .c = (u16)w}; // c: the window ends
            c->from[c->n] = (Origin){j, 0, w};
            c->code[c->n++] = (Ins){.op = O_JMP};
            continue;
        }
        if (!jumps(op)) in.a += base;
        in.b += base;
        in.c += plain != op ? win->k : base;
        if (op == O_JARG) in = (Ins){.op = O_JMP}; // every argument is given
        if (op == O_TAKE) in.c = 0;
        if (op == O_LREF) back = root[in.a];
        if (plain == O_GET || op == O_TAKE) back = root[in.b];
        if (op == O_MOV) back = root[in.c];
        if (op == O_MOV_K && j + 1 < end && base_op[f->code[j + 1].op] == O_CALLR && f->code[j + 1].a + 1 == f->code[j].a) in.op = O_LAND; // the mask
        if (op == O_METHOD_K) {
            Str *name = c->k[in.c].s;
            u32 key = in.c;
            fn = loop_kind(c, back = root[in.b + 2]) ? method_of(c->vm, c->r + back, name) : NULL;
            if (!fn && back < nlocals && c->r[back].t == T_ARR && (fn = arr_at(c->r[back].a, str_hash(name), name))) { // $lib.f()
                adopt(c->vm, c->r[back].a, fn, name);
                if (fn->t != T_FN || !fn->f->fn->c) fn = NULL;
                else c->kind[c->nkind - 1].name = key, c->kind[c->nkind - 1].fn = lib = loop_const(c, fn, 1, (Known){K_LIB, 0, c_hash(fn->f->fn)});
            }
            if (!fn || fn->t != T_FN) { ok = false; break; }
            way = 0; holder = in.b;
            in.op = O_METHOD; in.c = in.b + 2; in.b = !fn->f->fn->c && fn->f->fn->refs & 1; // b: it writes $this
        }
        u32 as = in.a;
        if (op == O_AS_K) in.a = in.b; // here it converts in place, then the value moves
        if (op == O_AS_K && (back = root[in.a]) < nlocals && type_of(c->r + back) == c->vm->types[c->k[in.c].i]) loop_kind(c, back);
        u32 to = plain == O_FE ? in.c : in.a;
        if ((op < O_LREF || op == O_LGET || op == O_FE || op == O_FKEY) && to >= nlocals) root[to] = op == O_MOV || op == O_TAKE ? back : to;
        c->from[c->n] = (Origin){j, back, w};
        c->code[c->n++] = in;
        if (op == O_AS_K && as != in.a) {
            c->from[c->n] = (Origin){j, root[in.a], w};
            c->code[c->n++] = (Ins){.op = O_TAKE, .a = (u16)as, .b = in.a};
            if (as >= nlocals) root[as] = root[in.a];
        }
        if (plain != O_CALL && plain != O_CALLR) continue;
        bool method = plain == op;
        if (!method) fn = f->k + f->code[j].c; else if (holder != in.c) fn = NULL;
        if (!fn || fn->t != T_FN) { ok = false; break; }
        Fn *g = fn->f->fn;
        if (loop_own(c, c->code + c->n - 1)) { root[in.a] = in.a; continue; }
        if (method && way++ == (!g->c && g->refs & 1)) continue; // the other way
        if (method && g->c) {
            c->code[c->n - 1] = (Ins){.op = plain == O_CALL ? O_CALL_K : O_CALLR_K, .a = in.a, .b = (u16)(in.b - base), .c = (u16)lib};
            root[in.a] = in.a;
            continue;
        }
        u64 refs = plain == O_CALLR ? (u64)f->k[f->code[j - 1].c].i : 0;
        u32 start = in.a + 2;
        if (g->native || g->c || !g->code || g->ntries || g->ncap || in.b - base != g->nparams || g->refs != refs || g->ncode > SMALL_FN
            || depth == DEPTH || c->nwin == WINDOWS || start + g->nregs > 1000 || (c->whole && g == c->f)) {
            if (!c->whole) { ok = false; break; }
            c->code[c->n - 1].op = O_HALT; // it leaves here
            continue;
        }
        c->win[c->nwin] = (Window){g, start, loop_const(c, fn, 1, (Known){K_FUNCTION, g->id}) + 1, w, j, f->code[j].a};
        loop_const(c, g->k, g->nk, (Known){K_CONSTANT, g->id});
        if (start + g->nregs > c->nregs) c->nregs = start + g->nregs;
        ok = loop_copy(c, c->nwin++, 0, g->ncode, depth + 1, root);
    }
    for (u32 i = first; i < c->n && ok; i++) {
        Ins *in = c->code + i, *old = f->code + c->from[i].src;
        if (c->from[i].win != w || !jumps(in->op)) continue;
        u32 to = !jumps(old->op) ? end : in->op == O_METHOD && in->b ? c->from[i].src + 1 : c->from[i].src + (int16_t)old->a;
        in->a = (u16)((to >= from && to < end ? at[to - from] : c->n) - i); // out of the loop: past its end
    }
    free(at);
    return ok && c->nk < 65000;
}
static bool loop_local(Lc *c, u32 i, u32 reg) { // a variable, for the function of instruction i or for those that called it
    for (u32 w = c->from[i].win;; w = c->win[w].parent) {
        if (reg >= c->win[w].base && reg < c->win[w].base + c->win[w].fn->nlocals) return true;
        if (!w) return false;
    }
}
static bool uses(Ins *in, u32 key) { // may the instruction read or write this register?
    u32 op = base_op[in->op];
    bool a = key == in->a, b = key == in->b, c = op == in->op && key == in->c;
    switch (op) {
    case O_JMP: case O_LAND: case O_LAPP: return false;
    case O_FREE: case O_RET: case O_LREF: case O_LGET: return a;
    case O_MOV: return a || c;
    case O_TAKE: case O_AS: return a || b;
    case O_LIDX: case O_LPUT: return c;
    case O_JF: case O_JT: case O_JNN: return b;
    case O_CALL: case O_CALLR: return key >= in->a && key < in->a + 2u + in->b;
    case O_FE: return b || c || key == in->b + 1u;
    case O_METHOD: return b || c;
    default: return (a && !jumps(op)) || b || c;
    }
}
static void loop_lasts(Lc *c) { // code goes forward, but for loops: what one of them mentions is needed up to its end
    c->last = malloc(c->nregs * sizeof *c->last);
    for (u32 key = 0; key < c->nregs; key++) {
        int *last = c->last + key;
        *last = -1;
        for (u32 i = 0; i < c->n; i++) if (uses(c->code + i, key)) *last = (int)i;
        for (int i = 0; i < (int)c->n; i++) {
            int to = i + (int16_t)c->code[i].a;
            if (jumps(c->code[i].op) && to <= i && *last >= to && *last < i) *last = i, i = -1;
        }
    }
}
static void loop_homes(Lc *c) { // arguments of a call of the function to itself: nobody needs them before
    c->home = calloc(c->n, 1);
    bool *land = calloc(c->n + 1, 1);
    for (u32 i = 0; i < c->n; i++) if (jumps(c->code[i].op)) land[i + (int16_t)c->code[i].a] = true;
    for (u32 j = 0; j < c->n; j++) for (u32 k = 0; loop_own(c, c->code + j) && k < c->f->nparams; k++) {
        u32 key = c->code[j].a + 2 + k, i = j;
        if (loop_tail(c, c->code + j)) { // it needs a register of its own: that of the variable it copies may have changed hands
            if (c->same[key] != (K_COPY | k) && !(c->same[key] & K_CONST)) c->same[key] = 0;
            continue;
        }
        while (i && !land[i] && !jumps(c->code[i - 1].op) && !uses(c->code + i - 1, key)) i--;
        Ins *in = c->code + i - 1;
        if (!i || land[i] || in->a != key || !(base_op[in->op] == O_MOV || in->op == O_TAKE || (in->op >= O_ADD && in->op <= O_SHR_K) || loop_own(c, in))) continue;
        c->home[i - 1] = true;
        c->same[key] = 0;
    }
    free(land);
}
static void loops_find(Fn *f) { // from the end: the first jump back seen is the last of its loop
    for (u32 i = f->ncode; i--;) {
        int a = (int16_t)f->code[i].a;
        if (!jumps(f->code[i].op) || a >= 0 || loop_find(f, f->code + i + a)) continue;
        u32 s = i + a, j = s;
        while (j <= i && loop_op(f->code[j].op)) j++;
        if (j <= i) continue;
        f->loops = realloc(f->loops, (f->nloops + 1) * sizeof(Loop));
        f->loops[f->nloops++] = (Loop){.start = s, .end = i};
    }
    bool own = false;
    for (u32 i = 0; i < f->ncode; i++) own |= (f->code[i].op == O_CALL_K || f->code[i].op == O_TCALL_K) && f->k[f->code[i].c].t == T_FN && f->k[f->code[i].c].f->fn == f && f->code[i].b == f->nparams;
    if (!own || !f->nparams || f->exact != f->nparams || f->ntries || f->ncode > MORE || loop_find(f, f->code)) return;
    f->loops = realloc(f->loops, (f->nloops + 1) * sizeof(Loop));
    f->loops[f->nloops++] = (Loop){.end = f->ncode - 1, .plain = true, .whole = true};
}
static bool num(u32 t) { return t == T_INT || t == T_FLT; }
static bool loop_cast(Lc *c, Ins *in) { // to a number. Not if it is already known to be one
    if (in->op != O_AS_K) return false;
    u32 same = c->same[in->a], to = c->k[in->c].x - 1;
    return num(to) && !(same != NO_KEY && same & (K_CONST | K_COPY) && (same & K_CONST ? c->k : c->r)[same & 0xFFFF].t == to);
}
static bool held(u32 t) { return num(t) || t == T_BOOL || t == T_STR; } // in a machine register
static Value *sample(Value *p) { // an element from the middle on: a guess, the pieces check
    if (!p || p->t != T_ARR) return NULL;
    Arr *a = p->a;
    for (u32 i = a->n / 2; i < a->n; i++) { Value *v = a->h ? &a->e[i].v : a->v + i; if (v->t != T_UNDEF) return v; }
    return NULL;
}
#define VIEW_AT(i) ((i64)(offsetof(Vm, view) + (i) * sizeof(View)))
#define BY(t, piece) ((t) == T_FLT ? piece##F : piece##I)
static Rec *piece(Lc *c, u32 id, i64 a, i64 k, i64 j);
static int loop_slot(Lc *c, u32 key, u32 t, bool add), loop_double(Lc *c, u32 key, u32 t, u32 temp);
static u32 loop_view(Lc *c, Seen want) { // VIEWS: no room
    Seen *s = c->view, *end = s + c->nview;
    while (s < end && (s->kind != want.kind || s->root != want.root || s->n != want.n || s->shape != want.shape || s->count != want.count
        || memcmp(s->key, want.key, want.n * sizeof(u32)))) s++;
    if (s == end) {
        if (c->nview == VIEWS || c->plain) return VIEWS;
        c->nview++;
        *s = want;
    }
    s->write |= want.write;
    return (u32)(s - c->view);
}
static Fn *loop_c(Lc *c, Ins *in) { // the C function an instruction calls, or null
    Value *k = in->op == O_CALL_K || in->op == O_CALLR_K ? c->k + in->c : NULL;
    return k && k->t == T_FN && k->f->fn->c ? k->f->fn : NULL;
}
static bool loop_writes(Lc *c, Ins *in) { // its result goes to a. Not so foreach, which writes c
    int op = base_op[in->op];
    return (op < O_LREF && op != O_FREE) || op == O_FKEY || op == O_LGET || loop_c(c, in) || loop_own(c, in) || loop_cast(c, in);
}
// A call to C, of $lib.f(): the type of the result, or -1 if an argument needs memory or a conversion made elsewhere.
static int loop_call(Lc *c, Ins *in, u8 *s, bool emit, u32 leave) {
    Cfn *f = loop_c(c, in)->c;
    Ctype *ret = f->ret;
    u64 refs = in->op == O_CALLR_K ? (u64)c->k[in[-1].c].i >> 1 : 0;
    Regs q = {0};
    if (!f->at || f->more || in->b != f->n + 1 || ret->of || ret->kind == C_U64 || (ret->kind >= C_ANY && ret->kind != C_VOID)) return -1;
    for (u32 j = 0; j < f->n; j++) {
        Ctype *t = f->arg[j], *to = t->of;
        u32 reg = in->a + 3 + j, id = P_CARGK, has = s[reg];
        bool ref = refs >> j & 1, flt = t->kind == C_F32 || t->kind == C_F64, raw = to && (to->kind == C_VOID || to->size == 1);
        Value *k = c->same[reg] & K_CONST ? c->k + (c->same[reg] & 0xFFFF) : NULL;
        i64 from = 0, bits = 0;
        if (t->kind >= C_ANY || t->any) return -1;
        if (has >= S_COPY && has < S_DEAD) { // the memory of a layout
            u32 root = has - (ref ? S_MOVE : S_COPY);
            if (c->var[root].view || (ref && c->var[root].lent)) return -1;
            if (!to || ref != (has >= S_MOVE) || (!ref && !t->fixed) || c->r[root].t != T_MEM) return -1;
            for (u32 i = 0; ref && i < c->nregs; i++) if (s[i] == S_COPY + root) return -1;
            Mem *m = c->r[root].m;
            Ctype *mt = m->type->ct;
            if (mt->any || !(raw || same_layout(mt, to) || (mt->kind == C_ARRAY && same_layout(mt->of, to)))) return -1;
            u32 view = loop_view(c, (Seen){.kind = V_LAYOUT, .root = root, .shape = m->shape, .write = ref, .from = VIEWS});
            if (view == VIEWS) return -1;
            id = P_CARGV; from = VIEW_AT(view);
        } else if (ref || (to && !t->fixed && has != T_INT && has != T_NULL)) return -1;
        else if (to) {
            if (has == T_STR && raw && k) id = P_CARGT, from = (k - c->k) * 16;
            else if (has == T_STR && raw) id = P_CARGS;
            else if (has == T_INT && k) bits = k->i;
            else if (has == T_INT) id = P_CARGI + C_I64 * LI;
            else if (has != T_NULL) return -1;
        } else if (has != T_INT && has != T_BOOL && !(flt && has == T_FLT)) return -1;
        else if (k) { if (!c_put((u8 *)&bits, t->kind, k)) return -1; if (!flt && t->kind != C_BOOL) bits = k->i; }
        else id = flt ? P_CARGF + (t->kind - C_F32) * LF : P_CARGI + t->kind * LI;
        u8 *at = c_place(&q, flt);
        if (!at) return -1;
        if (!emit) continue;
        if (id == P_CARGK) from = loop_const(c, &INT(bits), 1, (Known){K_NUMBER}) * 16;
        else if (id != P_CARGV && id != P_CARGT) id += (u32)(flt ? loop_double(c, reg, has, K_TEMP) : loop_slot(c, reg, has, true));
        piece(c, id, from, (i64)offsetof(Vm, regs) + (at - (u8 *)&q), 0)->leave = leave;
    }
    int type = ret->kind == C_VOID ? T_NULL : ret->kind == C_BOOL ? T_BOOL : ret->kind < C_BOOL ? T_INT : T_FLT;
    if (!emit) return type;
    c->calls = true;
    u32 i = (u32)(in - c->code);
    piece(c, P_JMP, 0, 0, 0)->to = 3 * c->n + 2 + i; // the call itself is written when it is known what is in the registers
    c->rec[c->nrec - 1].c = P_CCALL + (q.ns > C_FEW) + 2 * (ret->kind == C_F32 || ret->kind == C_F64);
    c->lab[4 * c->n + 2 + i] = c->nrec;
    if (type != T_NULL) piece(c, (type == T_FLT ? P_MGETF + (ret->kind - C_F32) * LF : P_MGETI + ret->kind * LI) + loop_slot(c, in->a, type, true), VIEW_AT(VIEWS), 0, type);
    return type;
}
// Type written by an instruction; T_UNDEF: it writes nothing; -1: not for us; -2: leave the loop here.
static int loop_type(Lc *c, Ins *in, u8 *s) {
    int op = base_op[in->op];
    bool k = op != in->op;
    Value *kv = k ? c->k + in->c : NULL;
    u32 at = (u32)(in - c->code), b = s[in->b], y = k ? kv->t : in->c < c->nregs ? s[in->c] : S_DEAD, root = c->from[at].root;
    bool key = y == T_INT || y == T_STR;
    if (c->of[at]) {
        Access *a = c->acc + c->of[at] - 1;
        if (at == a->first) { // the array is that of a variable; whoever writes to it must be the only one to have it
            u32 reg = a->write ? in->a : in->b;
            if (reg != root && s[reg] != S_MOVE + root && (a->write || s[reg] != S_COPY + root)) return -1;
            for (u32 i = 0; a->write && i < c->nregs; i++) if (s[i] == S_COPY + root) return -1;
            if (c->var[root].view ? a->write || (s[root] != T_ARR && s[root] != T_MEM) : a->write && c->var[root].lent) return -1;
            for (u32 i = 0; a->name != NO_KEY && i < c->nregs; i++) if (s[i] == S_COPY + a->name) return -1;
        }
        if (y == T_STR && !k && c->wr[in->c]) { // where an index is expected, not a name?
            if (a->layout && a->index == in->c) return -1;
            for (u32 v = a->view; v < VIEWS; v = c->view[v].n ? c->view[v].from : VIEWS) if (c->view[v].kind == V_PACKED && a->key[c->view[v].n] == in->c) return -1;
        }
        switch (op) {
        case O_GET: return !key ? -1 : at == a->last ? (int)a->type : T_ARR; // halfway: any type that is not a number
        case O_LREF: case O_LAPP: return T_UNDEF;
        case O_LIDX: return key ? T_UNDEF : -1;
        case O_LGET: return a->type;
        }
        return held(y) && y != T_STR && !(a->layout && a->field <= C_BOOL && y == T_FLT) ? T_UNDEF : -1; // LPUT
    }
    bool ints = b == T_INT && y == T_INT;
    switch (op) {
    case O_MOV: case O_TAKE: {
        u32 v = op == O_MOV ? y : b, reg = op == O_MOV ? in->c : in->b;
        if (c->whole && v == T_STR) return -1;
        if (held(v) || (v == T_NULL && in->a >= c->f->nlocals && (k || reg >= c->f->nlocals))) return v;
        if (op == O_TAKE && root == in->a && v == S_MOVE + root) return T_UNDEF; // the value never went away
        if (in->a >= c->f->nlocals && !k) {
            if (v >= S_COPY && v < S_DEAD) return op == O_MOV && v >= S_MOVE ? v - S_MOVE + S_COPY : v; // one owner
            if (reg == root && root < VARS && root < c->f->nlocals && (op == O_MOV || !c->var[root].view) && (v == T_ARR || v == T_MEM)) return (op == O_MOV ? S_COPY : S_MOVE) + root;
        }
        return op == O_MOV && !loop_local(c, at, in->a) && in[1].op == O_RET ? -2 : -1;
    }
    case O_CALL: case O_CALLR:
        if (loop_c(c, in)) return loop_call(c, in, s, false, 0);
        for (u32 i = 0; loop_own(c, in) && i < c->f->nparams; i++) if ((s[in->a + 2 + i] & ~S_HOME) != c->r[i].t) return -1;
        if (loop_tail(c, in)) return -3;
        if (loop_own(c, in)) return c->ret ? c->ret : -2; // -2: not known yet
        // fallthrough
    case O_LAND: return T_UNDEF;
    case O_METHOD: return s[in->c] == S_COPY + root ? T_UNDEF : -1;
    case O_AS: // of the right type already?
        if (kv->x) { // a base type
            u32 v = s[in->a], to = kv->x - 1;
            if (v == S_COPY + root || v == S_MOVE + root) v = s[root];
            return v == to ? T_UNDEF : num(v) && num(to) && loop_cast(c, in) ? (int)to : -1;
        }
        if (s[in->a] != S_COPY + root && s[in->a] != S_MOVE + root) return -1;
        for (u32 i = 0; i < c->nkind; i++) if (c->kind[i].var == root) return c->k[c->kind[i].k].i == (i64)c->vm->types[kv->i] ? T_UNDEF : -1;
        return -1;
    case O_FREE: return loop_local(c, at, in->a) ? -1 : T_UNDEF;
    case O_ADD: case O_SUB: case O_MUL: return !num(b) || !num(y) ? -1 : ints ? T_INT : T_FLT;
    case O_DIV: return num(b) && num(y) ? T_FLT : -1;
    case O_POW: return num(b) && k && y == T_INT && kv->i == 2 ? (int)b : -1;
    case O_IDIV: case O_MOD: case O_AND: case O_OR: case O_XOR: case O_SHL: case O_SHR: return ints ? T_INT : -1;
    case O_JMP: return T_UNDEF;
    case O_JF: case O_JT: return b == T_INT || b == T_BOOL ? T_UNDEF : -1;
    case O_JNN: return held(b) ? T_UNDEF : -1;
    case O_FE: {
        Value *v = sample(c->r + in->b);
        for (u32 i = 0; i < c->nregs; i++) if (s[i] == S_COPY + in->c) return -1;
        return v && (held(v->t) || (c->each && !at && c->var[in->c].view)) ? (int)v->t : -1;
    }
    case O_FKEY: {
        Value *v = c->r + in->b;
        if (v->t != T_ARR) return -1;
        return v->a->h && v->a->n && v->a->e[v->a->n / 2].k ? T_STR : T_INT;
    }
    case O_JEQ: case O_JNE: case O_JID: case O_JNID:
        if (b == T_STR && y == T_STR) return T_UNDEF;
        if (op == O_JEQ || op == O_JNE) return num(b) && num(y) ? T_UNDEF : -1;
        return num(b) && b == y ? T_UNDEF : -1;
    case O_RET:
        if (!c->whole) return s[in->a] >= S_DEAD ? -1 : -2;
        if (!c->ret && (num(s[in->a]) || s[in->a] == T_BOOL)) c->ret = s[in->a];
        return c->ret && s[in->a] == c->ret ? -3 : -2;
    default: return op >= O_JEQ && op <= O_JNGE && num(b) && num(y) ? T_UNDEF : -1;
    }
}
// ---- accesses
typedef struct { Value *v; Ctype *t; bool fixed; } Walk; // where the keys lead, following today's values
static bool loop_step(Lc *c, Access *a, Walk *w, Ins *in, const bool *wr) { // one key further. False: not for us
    bool k = base_op[in->op] != in->op;
    Value *kv = k ? c->k + in->c : in->c < c->f->nlocals && !wr[in->c] ? c->r + in->c : NULL; // known: it does not change
    u8 *kind = a->kind + a->n;
    u32 *at = a->at + a->n;
    if (a->n == KEYS || !w->v) return false;
    a->key[a->n++] = k ? K_CONST | in->c : in->c;
    if (!w->t && w->v->t == T_MEM) {
        w->t = w->v->m->type->ct;
        *kind = V_LAYOUT;
        a->layout = true; a->outer = a->n - 1; a->index = NO_KEY; a->shape = w->v->m->shape;
    }
    if (w->t) { // in memory: constants are part of the offset, one index can vary
        u8 *to = NULL; i64 i; Str *s;
        if (k && key_norm(kv, &i, &s) && mem_field(&to, &w->t, i, s)) { a->off += (u32)(uintptr_t)to; return true; }
        if (k || w->t->kind != C_ARRAY || a->index != NO_KEY) return false;
        a->index = in->c; a->count = w->t->n; w->t = w->t->of; a->stride = w->t->size;
        return true;
    }
    if (w->v->t != T_ARR) return false;
    Value *e = kv ? element(w->v, kv) : NULL;
    if (kv && !e) e = named(w->v, kv);
    a->seen += w->fixed &= e != NULL;
    if (kv && !e) *kind = V_SLOT;
    else if (w->v->a->h) *kind = k && kv->t == T_STR ? V_HASH : V_SLOT;
    else *kind = !kv || (kv->t == T_INT && kv->i == (int32_t)kv->i) ? V_PACKED : V_SLOT;
    *at = *kind == V_HASH ? (u32)((Entry *)e - w->v->a->e) : 0;
    w->v = e || kv ? e : sample(w->v);
    return w->v || a->write; // what is written may be new
}
static bool loop_name(Lc *c, u32 var, Value *like) { // var is a name for things like this one
    u32 kind = like->t == T_MEM ? V_LAYOUT : like->a->h ? V_HASH : V_PACKED;
    if (c->var[var].other) return false;
    c->var[var].like = like;
    if (c->var[var].view) return true;
    if (c->nview == VIEWS) return false;
    c->view[c->nview] = (Seen){.kind = (u8)kind, .root = var, .from = c->nview, .shape = kind == V_LAYOUT ? like->m->shape : 0};
    c->var[var].view = ++c->nview;
    return true;
}
static void loop_path(Lc *c, Access *a) { // the views of an access, from the last one that can be made on the way in
    Seen s = {.root = a->root, .write = a->write};
    memcpy(s.key, a->key, sizeof s.key);
    if (c->var[a->root].view) {
        a->view = c->var[a->root].view - 1;
        if (a->kind[0] != c->view[a->view].kind) return;
        s.n = 1;
    }
    for (s.n += a->seen; s.n <= (a->layout ? a->outer : a->n); s.n++) {
        s.from = a->view;
        s.kind = s.n < a->n ? a->kind[s.n] : V_SLOT;
        if (s.kind == V_SLOT && !s.n) return;
        if (s.n == a->n && (a->append || a->name != NO_KEY || (s.from < VIEWS && c->view[s.from].kind == V_PACKED && !(a->key[s.n - 1] & K_CONST)))) return; // read from there
        s.shape = s.kind == V_LAYOUT ? a->shape : 0;
        s.count = s.n ? a->at[s.n - 1] : 0;
        u32 view = loop_view(c, s);
        if (view == VIEWS) return;
        a->view = view; a->seen = s.n;
        if (s.kind == V_SLOT) return;
    }
    if (a->layout && a->index != NO_KEY) {
        s.key[a->outer] = a->index;
        s.kind = V_INDEX; s.shape = a->stride; s.count = a->count; s.from = a->view;
        u32 view = loop_view(c, s);
        if (view < VIEWS) a->view = view;
    }
}
static void loop_access(Lc *c, u32 i, const bool *wr) { // the access that begins with instruction i
    Ins *code = c->code;
    Access a = {.first = i, .write = code[i].op == O_LREF, .view = VIEWS, .root = c->from[i].root, .name = NO_KEY};
    Walk w = {.v = c->var[a.root].like, .fixed = !wr[a.root]};
    u32 j = i;
    if (!w.v || (wr[a.root] && ((w.v->t != T_ARR && w.v->t != T_MEM) || !loop_name(c, a.root, w.v)))) return;
    if (a.write) {
        for (j++; j < c->n && base_op[code[j].op] == O_LIDX; j++) if (!loop_step(c, &a, &w, code + j, wr)) return;
        if (j < c->n && code[j].op == O_LAPP) { a.append = true; j++; }
        else if (j < c->n && code[j].op == O_LGET) { a.both = true; while (++j < c->n && code[j].op >= O_ADD && code[j].op <= O_SHR_K) {} }
        if (j >= c->n || base_op[code[j].op] != O_LPUT) return;
    } else for (;;) {
        if (!loop_step(c, &a, &w, code + j, wr)) return;
        if (w.t ? w.t->kind < C_ANY : held(w.v->t)) break;
        u32 from = j, reg = code[j].a; // which instruction uses it; what is in between can be done again
        if (loop_local(c, j, reg)) {
            if (w.t || !w.v || (w.v->t != T_ARR && w.v->t != T_MEM) || !loop_name(c, reg, w.v)) return;
            a.name = reg;
            c->var[a.root].lent = true;
            break;
        }
        while (++j < c->n && !(base_op[code[j].op] == O_GET && code[j].b == reg)) {
            if (j - from > 12 || code[j].op < O_ADD || code[j].op > O_SHR_K || loop_local(c, j, code[j].a)) return;
            for (u32 q = 0; q < a.n; q++) if (a.key[q] == code[j].a) return;
        }
        if (j >= c->n) return;
    }
    if (a.name != NO_KEY) {}
    else if (w.t ? w.t->kind >= C_ANY || a.append : (!a.write || a.both) && (!w.v || !held(w.v->t) || (a.both && w.v->t == T_STR))) return;
    a.last = j;
    a.field = w.t ? w.t->kind : 0;
    a.type = !w.t ? w.v ? (u8)w.v->t : T_UNDEF : w.t->kind == C_BOOL ? T_BOOL : w.t->kind < C_BOOL ? T_INT : T_FLT;
    loop_path(c, &a);
    c->acc[c->nacc++] = a;
    for (; i <= a.last; i++) {
        int op = base_op[code[i].op];
        if (op == O_GET || (op >= O_LREF && op <= O_LGET)) c->of[i] = c->nacc;
    }
}
static void loop_accesses(Lc *c) {
    Ins *code = c->code;
    bool *wr = calloc(c->nregs, 1);
    for (u32 i = 0; i < c->n; i++) {
        int op = base_op[code[i].op];
        u32 to = op == O_FE ? code[i].c : code[i].a, *same = c->same + to;
        bool writes = loop_writes(c, code + i);
        if (op == O_FE || writes) {
            bool taken = i + 1 < c->n && code[i + 1].op == O_TAKE && code[i + 1].b == to && !code[i + 1].c && code[i + 1].a < to;
            u32 is = NO_KEY, src = code[i].c;
            if (taken) is = K_INTO | code[i + 1].a;
            else if (code[i].op == O_MOV_K && held(c->k[src].t)) {
                is = K_CONST | src;
                if (*same & K_CONST && *same != NO_KEY && c->k[*same & 0xFFFF].t == c->k[src].t && c->k[*same & 0xFFFF].i == c->k[src].i) is = *same;
            } else if (code[i].op == O_MOV && src < c->f->nlocals && held(c->r[src].t)) is = K_COPY | src;
            *same = to < c->f->nlocals || (*same && *same != is) ? NO_KEY : is;
        }
        writes |= op == O_FREE;
        if (op == O_TAKE && c->from[i].root == to) continue; // it comes back
        if (op != O_GET && writes) c->var[to].other = true;
        if (op == O_FE || writes) wr[to] = true;
    }
    for (u32 i = 0; i < c->n; i++) {
        Value *v = c->each && !i ? sample(c->r + code[i].b) : NULL;
        if (v && (v->t == T_ARR || v->t == T_MEM)) loop_name(c, code[i].c, v);
        if (!c->of[i] && (code[i].op == O_LREF || base_op[code[i].op] == O_GET)) loop_access(c, i, wr);
    }
    for (u32 i = 0; i < c->nregs; i++) { // a variable that the loop writes is another value later
        if (c->same[i] == NO_KEY || (c->same[i] & K_COPY && wr[c->same[i] & 0xFFFF])) c->same[i] = 0;
    }
    free(wr);
}
static bool loop_merge(Lc *c, u32 to, const u8 *s) { // true: something changed
    if (to >= c->n) return false;
    u8 *d = c->st + to * c->nregs;
    bool changed = false;
    for (u32 i = 0; i < c->nregs; i++) {
        bool dead = c->last && c->last[i] < (int)to; // nobody will look
        u8 now = dead ? S_DEAD : d[i] == S_NONE ? s[i] : d[i] == S_DEAD || s[i] == S_DEAD ? S_DEAD : S_MIXED;
        if ((d[i] == s[i] && !dead) || d[i] == now) continue;
        if (d[i] != S_NONE && loop_local(c, to, i) && !dead) {
            c->ok = false;
            if (!to) { d[i] = s[i]; c->retry = true; continue; } // settles after the first turn: compile for that
        }
        d[i] = now;
        changed = true;
    }
    return changed;
}
static void loop_spent(Lc *c, Ins *in, u8 *s) { // temporaries whose string the instruction releases
    u32 op = base_op[in->op], i = (u32)(in - c->code);
    bool test = op == O_JEQ || op == O_JNE || op == O_JID || op == O_JNID;
    if (op == O_FREE) s[in->a] = S_DEAD;
    if (((test || op == O_TAKE) && !loop_local(c, i, in->b)) || (op == O_TAKE && s[in->b] >= S_MOVE)) s[in->b] = S_DEAD;
    if (test && op == in->op && !loop_local(c, i, in->c)) s[in->c] = S_DEAD;
    if (loop_c(c, in) || loop_own(c, in)) { for (u32 q = 1; q < in->b + 2u; q++) if (s[in->a + q] < S_MOVE) s[in->a + q] = S_DEAD; } // ref ones are taken back
    else if (op == O_CALL || op == O_CALLR || (op == O_TAKE && in->c)) { // a window begins: variables are null. Or it ends
        Window *w = c->win + (op == O_TAKE ? in->c : c->from[i + 1].win);
        s[w->base - 1] = s[w->base - 2] = S_DEAD;
        for (u32 q = 0; w->base + q < c->nregs; q++) {
            bool stays = op == O_TAKE ? q < 64 && w->fn->refs >> q & 1 : q < w->fn->nparams;
            if (!stays) s[w->base + q] = op != O_TAKE && q < w->fn->nlocals ? T_NULL : S_DEAD;
        }
    }
}
static void loop_types(Lc *c) {
    u8 *s = malloc(c->nregs);
    for (bool again = true; again && c->ok;) {
        u8 ret = c->ret;
        again = false;
        for (u32 i = 0; i < c->n && c->ok; i++) {
            Ins *in = c->code + i;
            memcpy(s, c->st + i * c->nregs, c->nregs);
            if (s[0] == S_NONE) continue;
            int t = loop_type(c, in, s);
            if (t == -1 && !c->from[i].win && !c->whole) c->ok = false;
            if (t < 0) continue;
            loop_spent(c, in, s);
            if (jumps(in->op)) { u32 to = i + (int16_t)in->a; if (to < c->n) c->land[to] = true; again |= loop_merge(c, to, s); }
            u32 to = in->op == O_FE ? in->c : in->a;
            if (t != T_UNDEF) { s[to] = (u8)(c->whole && c->home[i] && t != T_NULL ? t | S_HOME : t); c->wr[to] = true; }
            if (in->op != O_JMP && in->op != O_JNN && in->op != O_METHOD) again |= loop_merge(c, i + 1, s);
        }
        again |= ret != c->ret;
    }
    free(s);
}
static u32 loop_same(Lc *c, u32 key) { while (key < K_CONST && c->same[key]) key = c->same[key] & K_CONST ? c->same[key] : c->same[key] & 0xFFFF; return key; }
static int loop_slot(Lc *c, u32 key, u32 t, bool add) { // the machine register for key; -1: none
    key = loop_same(c, key);
    bool f = t == T_FLT;
    int now = (int)(c->at_ins <= c->until ? c->chain : c->at_ins);
    u32 used = 0, at = c->nheld[f];
    for (u32 i = 0; i < c->nheld[f]; i++) {
        if (c->held[f][i].key == key) {
            if (key < K_CONST || !c->whole || c->held[f][i].last == (int)c->at_ins) return (int)c->held[f][i].reg;
            at = i;
        } else if (c->held[f][i].last >= now) used |= 1u << c->held[f][i].reg;
    }
    if (!add) return -1;
    u32 reg = (u32)__builtin_ctz(~used);
    if (at == VARS || reg >= (f ? LF : LI)) { c->ok = false; return 0; }
    c->nheld[f] += at == c->nheld[f];
    c->held[f][at].key = key; c->held[f][at].reg = reg;
    c->held[f][at].last = !c->whole ? INT32_MAX : key < K_CONST ? c->last[key] : (int)c->at_ins; // a function loads its constants each time
    if (c->whole && key >> 16 == 1) piece(c, (f ? P_KF : P_KI) + reg, (key & 0xFFFF) * 16, 0, 0);
    return (int)reg;
}
static Rec *piece(Lc *c, u32 id, i64 a, i64 k, i64 j) {
    if (!(c->nrec & (c->nrec - 1))) c->rec = realloc(c->rec, (c->nrec ? c->nrec * 2 : 1) * sizeof(Rec));
    c->rec[c->nrec] = (Rec){.id = (u16)id, .a = a, .b = a, .c = k, .j = j};
    return c->rec + c->nrec++;
}
static void loop_mov(Lc *c, u32 t, int to, int from) {
    if (to != from) piece(c, t == T_FLT ? P_FLT + to * (LF + 1) + from : P_INT + to * (LI + 1) + from, 0, 0, 0);
}
static int loop_double(Lc *c, u32 key, u32 t, u32 temp) { // the register with key as a double
    if (t == T_FLT || (loop_same(c, key) & K_CONST)) return loop_slot(c, key, T_FLT, true);
    int to = loop_slot(c, temp, T_FLT, true);
    piece(c, P_CONV + to * LI + loop_slot(c, key, T_INT, true), 0, 0, 0);
    return to;
}
static int loop_operand(Lc *c, u32 key, u32 t, u32 temp, i64 *imm) { // like loop_double; LF: a constant of the function, not in a register
    key = loop_same(c, key);
    if (!(key & K_CONST)) return loop_double(c, key, t, temp);
    Value *k = c->k + (key & 0xFFFF);
    *imm = (k->t == T_FLT ? k - c->k : loop_const(c, &FLT(number(k)), 1, (Known){K_NUMBER})) * 16;
    return LF;
}
static void loop_enter(Lc *c, u32 w) { // the frames up to window w, as the calls would have made them
    if (!w) return;
    Window *in = c->win + w;
    loop_enter(c, in->parent);
    piece(c, P_ENTER, in->at * 16, (in->k - 1) * 16, ((i64)in->call - (in->parent ? 0 : c->start)) * 16);
}
static void loop_store(Lc *c, const u8 *s, u32 w) { // writes the registers back to the frame
    for (int store = 0; store < 2; store++) for (u32 i = 0; i < c->nregs; i++) {
        if ((w || c->whole) && s[i] == S_MIXED) c->ok = false; // someone may still read it, but what is it?
        if (c->whole && s[i] == T_NULL) { if (store && (c->wr[i] || i < c->f->nlocals)) piece(c, P_RSTI, i * 16, 0, T_NULL); continue; }
        if (c->same[i] & (K_CONST | K_COPY) && held(s[i])) { if (store) piece(c, c->same[i] & K_CONST ? P_PUTK : P_COPY, i * 16, (c->same[i] & 0xFFFF) * 16, 0); continue; }
        if (c->var[i].view && (s[i] == T_ARR || s[i] == T_MEM)) piece(c, store ? P_NAMED : P_COUNTED, i * 16, VIEW_AT(c->var[i].view - 1), 0);
        if (s[i] >= S_COPY && s[i] < S_DEAD && (s[i] >= S_MOVE || c->var[s[i] - S_COPY].view) == store)
            piece(c, s[i] >= S_MOVE ? P_MOVE : P_COPY, i * 16, (s[i] - (s[i] >= S_MOVE ? S_MOVE : S_COPY)) * 16, 0);
        if (store && s[i] == T_NULL && c->wr[i] && i >= c->f->nlocals) piece(c, P_STI, i * 16, 0, T_NULL); // whatever the register holds
        int m = c->wr[i] && held(s[i]) ? loop_slot(c, i, s[i], false) : -1;
        if (m >= 0 && (store || s[i] == T_STR)) piece(c, (!store ? P_KEEP : c->whole ? BY(s[i], P_RST) : s[i] == T_FLT ? P_STF : P_STI) + m, i * 16, 0, s[i]);
    }
}
static void loop_exit(Lc *c, u32 at, u32 id, u32 to) { // from instruction at: writes the registers back and continues at to, in its function
    u8 *s = memcpy(malloc(c->nregs), c->st + at * c->nregs, c->nregs);
    u32 w = c->from[at].win;
    if (id == P_OUT) loop_spent(c, c->code + at, s); // otherwise the instruction will be repeated
    piece(c, P_PC, 0, 0, 0);
    loop_enter(c, w);
    loop_store(c, s, w);
    free(s);
    Rec *q = piece(c, c->whole ? P_QUIT : id, 0, id == P_LEFT && !loop_own(c, c->code + at) ? 2 : 1, ((i64)to - (w ? 0 : c->start)) * 16);
    q->a = c->win[w].fn->id; q->b = to; // no holes: where the native executable must have an entry
}
static int loop_int(Lc *c, u32 key, Value *k, i64 *imm) { // register or, as LI, a constant in the piece
    key = loop_same(c, key);
    if (key & K_CONST) k = c->k + (key & 0xFFFF);
    if (k && k->i == (int32_t)k->i) { *imm = k->i; return LI; }
    return loop_slot(c, key, T_INT, true);
}
static int loop_key(Lc *c, u32 key, i64 *imm) { // like loop_int; LI + 1: a constant of the function; LI + 2: a string, in vm->name
    key = loop_same(c, key);
    if (!(key & K_CONST) && c->now[key] == T_STR) {
        piece(c, P_NAME + (c->wr[key] ? loop_slot(c, key, T_STR, true) : LI), 0, key * 16, 0);
        return LI + 2;
    }
    Value *k = key & K_CONST ? c->k + (key & 0xFFFF) : NULL;
    if (k && (k->t == T_STR || k->i != (int32_t)k->i)) { *imm = (k - c->k) * 16; return LI + 1; }
    return loop_int(c, key, k, imm);
}
static void loop_hold(Lc *c, u32 view, bool write, u32 leave) { // makes a view valid here, if it is not
    Seen *s = c->view + view;
    if (s->held > write) return;
    if (s->from != view) loop_hold(c, s->from, write, leave);
    i64 imm = 0;
    u32 key = s->n ? s->key[s->n - 1] : 0, on = c->view[s->from].kind;
    if (s->from == view) piece(c, P_SLOT + s->kind - V_SLOT, VIEW_AT(view), s->shape, INT32_MAX)->leave = leave;
    else if (s->held) { if (s->kind != V_SLOT && s->kind != V_INDEX) piece(c, P_OWN, VIEW_AT(view), 0, 0)->leave = leave; }
    else if (s->kind == V_INDEX) {
        Rec *q = piece(c, P_INDEX + loop_slot(c, key, T_INT, true), VIEW_AT(s->from), s->count, s->shape);
        q->a = VIEW_AT(view); q->leave = leave;
    } else {
        u32 id = on == V_HASH ? (u32)P_KSTEP : P_VSTEP + (u32)loop_int(c, key, NULL, &imm);
        Rec *q = piece(c, id, VIEW_AT(s->from), on == V_HASH ? (key & 0xFFFF) * 16 : imm, VIEW_AT(view));
        q->a = s->count * (i64)sizeof(Entry); q->leave = leave;
        if (s->kind != V_SLOT) piece(c, P_SLOT + s->kind - V_SLOT, VIEW_AT(view), s->shape, write ? 1 : INT32_MAX)->leave = leave;
    }
    s->held = 1 + write;
}
static void loop_wrote(Lc *c, u32 reg) { // the views that depend on it are not valid any more
    if (c->same[reg] & (K_CONST | K_COPY)) return;
    for (u32 i = 0; i < c->nview; i++) for (u32 j = 0; c->view[i].from < VIEWS && j < c->view[i].n; j++) {
        if (c->view[i].key[j] & K_CONST || loop_same(c, c->view[i].key[j]) != loop_same(c, reg)) continue;
        c->view[i].held = 0;
        if (c->sure == i) c->sure = VIEWS;
    }
}
static void loop_named(Lc *c, u32 var, u32 leave) { // it has just been set
    u32 view = c->var[var].view - 1;
    for (u32 i = 0; i < c->nview; i++) if (c->view[i].root == var && c->view[i].from < VIEWS) { c->view[i].held = 0; if (c->sure == i) c->sure = VIEWS; }
    loop_hold(c, view, false, leave);
    for (u32 i = 0; i < c->nkind; i++) if (c->kind[i].var == var) {
        piece(c, P_FROM, VIEW_AT(view), 0, 0);
        piece(c, P_KIND, 0, c->kind[i].k * 16, 0)->leave = leave;
    }
}
static void loop_reach(Lc *c, Access *a, u32 upto) { // moves vm->ref over the first keys
    u32 leave = c->n + a->first, j = 0;
    i64 imm = 0;
    if (a->view == VIEWS) piece(c, P_ROOT, a->root * 16, 0, 0);
    else if ((j = a->seen) < upto && c->view[a->view].kind == V_PACKED && a->kind[j] == V_PACKED) {
        u32 key = (u32)loop_int(c, a->key[j++], NULL, &imm);
        piece(c, P_VSTEP + key, VIEW_AT(a->view), imm, offsetof(Vm, ref))->leave = leave;
    } else piece(c, P_FROM, VIEW_AT(a->view), 0, 0);
    for (; j < upto; j++) {
        u32 key = (u32)loop_key(c, a->key[j], &imm);
        piece(c, (a->write ? P_LIDX : P_STEP) + key, 0, imm, INT32_MAX)->leave = leave;
    }
}
static void loop_number(Lc *c, Access *a, u32 reg, u32 t, bool put) { // reads or writes the number
    bool f = t == T_FLT, seen = a->view < VIEWS;
    u32 leave = c->n + a->first, id;
    i64 imm = 0, from = VIEW_AT(a->view);
    if (seen) loop_hold(c, a->view, a->write, leave);
    if (put && a->layout && a->field >= C_F32 && !f) { reg = (u32)loop_double(c, reg, t, K_TEMP); f = true; }
    else reg = (u32)loop_slot(c, reg, t, true);
    if (a->layout) {
        if (!seen || c->view[a->view].kind < V_LAYOUT || c->view[a->view].kind == V_HASH) {
            loop_reach(c, a, a->outer);
            piece(c, P_SLOT, from = VIEW_AT(VIEWS), 0, 0);
            piece(c, P_LAYOUT, from, a->shape, a->write ? 1 : INT32_MAX)->leave = leave;
        }
        if (a->index != NO_KEY && !(seen && c->view[a->view].kind == V_INDEX)) {
            Rec *q = piece(c, P_INDEX + loop_slot(c, a->index, T_INT, true), from, a->count, a->stride);
            q->a = from = VIEW_AT(VIEWS); q->leave = leave;
        }
        id = (put ? f ? P_MPUTF : P_MPUTI : f ? P_MGETF : P_MGETI) + (f ? (a->field - C_F32) * LF : a->field * LI) + reg;
        imm = a->off;
    } else if (seen && a->n == a->seen + 1 && c->view[a->view].kind == V_PACKED && a->kind[a->seen] == V_PACKED && !(a->key[a->seen] & K_CONST)) {
        u32 key = a->key[a->seen];
        bool sure = put && c->sure == a->view && c->at == key;
        id = (sure ? f ? P_VSETF : P_VSETI : put ? f ? P_VPUTF : P_VPUTI : f ? P_VGETF : P_VGETI) + reg * LI + loop_slot(c, key, T_INT, true);
        if (t != T_STR) { c->sure = a->view; c->at = key; }
    } else if (!a->write && t != T_STR && !(seen && a->n == a->seen)) { // op_GET would count the string
        loop_reach(c, a, a->n - 1);
        id = (f ? P_KGETF : P_KGETI) + reg * (LI + 3) + loop_key(c, a->key[a->n - 1], &imm);
    } else {
        if (!seen || a->n > a->seen) {
            if (!put || !a->both) loop_reach(c, a, a->n); // otherwise reading it has brought vm->ref there
            from = offsetof(Vm, ref);
        }
        if (a->append) piece(c, P_LAPP, 0, 0, 0)->leave = leave;
        bool whole = seen && a->n == a->seen && !a->append;
        id = (put && whole && c->sure == a->view ? f ? P_SSETF : P_SSETI : put ? f ? P_SPUTF : P_SPUTI : f ? P_SGETF : P_SGETI) + reg;
        if (whole && t != T_STR) { c->sure = a->view; c->at = NO_KEY; }
    }
    piece(c, id, from, imm, t)->leave = leave;
}
static void loop_again(Lc *c, u32 i, u32 t, u32 leave) { // the function calls itself: what is needed later goes to the frame and back
    Ins *in = c->code + i;
    u8 *s = c->st + (i + 1) * c->nregs;
    loop_store(c, c->st + i * c->nregs, 0);
    int to = loop_slot(c, c->home[i] ? K_TEMP + 2 : in->a, t, true);
    Rec *q = piece(c, BY(t, P_CALL) + (u32)to, (in->a + 2) * 16, in->c * 16, c->from[i].src * 16);
    q->to = 3 * c->n + 1; q->leave = leave;
    if (c->home[i]) piece(c, BY(t, P_RST) + (u32)to, in->a * 16, 0, t);
    for (u32 k = 0; k < c->nregs; k++) {
        int m = k != in->a && held(s[k]) && !c->same[k] ? loop_slot(c, k, s[k], false) : -1;
        if (m >= 0) piece(c, BY(s[k], P_RAW) + (u32)m, k * 16, 0, 0);
    }
}
static u32 loop_target(Lc *c, u32 i) { u32 to = i + (int16_t)c->code[i].a; return to < c->n ? to : 2 * c->n + i; } // or the way out
static void loop_ins_to(Lc *c, u32 i, u32 dst) {
    enum { MOV, ADD, SUB, MUL, MOD, AND, OR, XOR, SHL, SHR, IDIV, F_DIV = 4 };
    Ins *in = c->code + i;
    u8 *s = c->st + i * c->nregs;
    int op = base_op[in->op], t = loop_type(c, in, s), d, x, y, to;
    bool k = op != in->op;
    Value *kv = k ? c->k + in->c : NULL;
    u32 tb = s[in->b], tc = k ? kv->t : in->c < c->nregs ? s[in->c] : S_DEAD, ck = k ? K_CONST | in->c : in->c, leave = c->n + (c->until && i <= c->until ? c->chain : i);
    i64 imm = 0;
    c->at_ins = i;
    if (t == -3 && op == O_CALL) { // the arguments become the variables, which are read again at the start
        for (u32 j = 0; j < c->f->nparams; j++) {
            u32 key = in->a + 2 + j;
            if (!(c->same[key] & K_COPY)) piece(c, BY(s[key], P_RST) + (u32)loop_slot(c, key, s[key], true), j * 16, 0, s[key]);
        }
        piece(c, P_JMP, 0, 0, 0)->to = 3 * c->n + 1;
        return;
    }
    if (t == -3) { bool f = s[in->a] == T_FLT; x = loop_slot(c, in->a, s[in->a], true); piece(c, (f ? P_RETF : P_RETI) + x, 0, 0, 0); return; }
    if (t >= 0 && loop_own(c, in)) { loop_again(c, i, t, leave); return; }
    if (loop_c(c, in)) { // leaving begins again from METHOD, which finds the function; nothing was computed since
        for (leave = i; c->code[leave].op != O_METHOD || c->code[leave].c != in->a + 2;) leave--;
        leave += c->n;
    }
    if (t == -2) { // not at the start of a loop, or it would come back here
        if (!c->whole && loop_find(c->f, c->f->code + c->from[i].src)) c->ok = false;
        piece(c, P_JMP, 0, 0, 0)->to = 2 * c->n + i; // written back later, when it is known what is in the registers
        return;
    }
    if (t == -1) { piece(c, P_JMP, 0, 0, 0)->to = leave; return; } // in a copied function: the normal version does it
    if (loop_c(c, in)) { loop_call(c, in, s, true, leave); return; }
    if (op == O_MOV && c->same[in->a] & (K_CONST | K_COPY)) return;
    if (op == O_AS && num(t)) {
        x = loop_slot(c, in->a, T_INT, true); y = loop_slot(c, in->a, T_FLT, true);
        piece(c, (t == T_FLT ? P_CONV : P_CUT) + y * LI + x, 0, 0, 0)->leave = leave;
        return;
    }
    if (op == O_FREE || op == O_LAND || op == O_AS || op == O_CALL || op == O_CALLR || t == T_NULL || t >= S_COPY || (op == O_TAKE && t == T_UNDEF)) return;
    if (c->of[i]) {
        Access *a = c->acc + c->of[i] - 1;
        c->chain = a->first; c->until = a->last; // leaving halfway begins again from the first instruction
        if (a->name != NO_KEY) {
            if (i != a->last) return;
            if (a->view < VIEWS) loop_hold(c, a->view, false, c->n + a->first);
            loop_reach(c, a, a->n);
            piece(c, P_SLOT, VIEW_AT(c->var[a->name].view - 1), 0, 0);
            loop_named(c, a->name, c->n + a->first);
            return;
        }
        if (op == O_LGET || (op == O_GET && i == a->last)) loop_number(c, a, in->a, t, false);
        if (op == O_LPUT) loop_number(c, a, ck, tc, true);
        return;
    }
    if (op == O_TAKE) { ck = in->b; tc = tb; }
    if (op == O_FE && c->each) {
        int pos = loop_slot(c, in->b + 1, T_INT, true);
        piece(c, P_VEND + pos, VIEW_AT(0), 0, 0)->to = loop_target(c, i);
        if (c->var[in->c].view) {
            piece(c, P_VSTEP + pos, VIEW_AT(0), 0, VIEW_AT(c->var[in->c].view - 1))->leave = leave;
            loop_named(c, in->c, leave);
        } else piece(c, BY(t, P_VGET) + loop_slot(c, in->c, t, true) * LI + pos, VIEW_AT(0), 0, t)->leave = leave;
        piece(c, P_INT + (ADD * LI + pos) * (LI + 1) + LI, 0, 1, 0)->leave = leave;
        return;
    }
    if (op == O_FKEY && c->each) {
        d = loop_slot(c, in->a, T_INT, true);
        loop_mov(c, T_INT, d, loop_slot(c, in->b + 1, T_INT, true));
        piece(c, P_INT + (SUB * LI + d) * (LI + 1) + LI, 0, 1, 0)->leave = leave;
        return;
    }
    if (op == O_FKEY) { piece(c, P_FKEY + loop_slot(c, in->a, t, true), in->b * 16, 0, t)->leave = leave; return; }
    if (op == O_FE) {
        Rec *q = piece(c, (t == T_FLT ? P_FEF : t == T_STR ? P_FES : P_FEI) + loop_slot(c, in->c, t, true), in->b * 16, 0, t);
        q->leave = leave;
        q->to = loop_target(c, i);
        return;
    }
    if (op >= O_JMP) {
        u32 id;
        bool swap = false;
        if (op == O_JMP || op == O_JNN || op == O_METHOD) id = P_JMP;
        else if (tb == T_STR) {
            x = c->wr[in->b] ? loop_slot(c, in->b, T_STR, true) : LI; // what the loop does not write stays in the frame
            y = k ? LI : c->wr[in->c] ? loop_slot(c, in->c, T_STR, true) : LI + 1;
            Rec *q = piece(c, P_SAME + x * (LI + 2) + y, in->b * 16, in->c * 16, 0);
            q->swap = op == O_JNE || op == O_JNID;
            q->to = loop_target(c, i);
            q->leave = leave;
            return;
        } else if (op == O_JF || op == O_JT) { id = P_TRUE + loop_slot(c, in->b, T_INT, true); swap = op == O_JF; }
        else {
            enum { EQ, LT, LE };
            bool ints = tb == T_INT && tc == T_INT, turn = false;
            int test = EQ;
            switch (op) {
            case O_JNE: case O_JNID: swap = true; break;
            case O_JNLT: swap = true; // fallthrough
            case O_JLT: test = LT; break;
            case O_JNLE: swap = true; // fallthrough
            case O_JLE: test = LE; break;
            case O_JNGT: swap = true; // fallthrough
            case O_JGT: test = LT; turn = true; break;
            case O_JNGE: swap = true; // fallthrough
            case O_JGE: test = LE; turn = true; break;
            }
            if (ints) {
                if (turn) { test = LT + LE - test; swap = !swap; } // b > c is !(b <= c): the constant stays on the right
                y = loop_int(c, ck, kv, &imm);
                id = P_TI + test * LI * (LI + 1) + loop_slot(c, in->b, T_INT, true) * (LI + 1) + y;
            } else {
                x = loop_double(c, in->b, tb, K_TEMP);
                y = loop_operand(c, ck, tc, K_TEMP, &imm);
                id = P_TF + test * (LF + 1) * (LF + 1) + (turn ? y * (LF + 1) + x : x * (LF + 1) + y);
            }
        }
        Rec *q = piece(c, id, 0, imm, 0);
        q->swap = swap;
        q->to = loop_target(c, i);
        return;
    }
    d = to = loop_slot(c, dst, t, true);
    if (t != T_FLT) {
        y = loop_int(c, ck, kv, &imm);
        if (op == O_MOV || op == O_TAKE) { if (y != d) piece(c, P_INT + d * (LI + 1) + y, 0, imm, 0); return; }
        x = loop_slot(c, in->b, T_INT, true);
        int row = op == O_ADD ? ADD : op == O_SUB ? SUB : op == O_MUL ? MUL : op == O_MOD ? MOD : op == O_AND ? AND : op == O_OR ? OR
                : op == O_XOR ? XOR : op == O_SHL ? SHL : op == O_SHR ? SHR : IDIV;
        // The result goes through a temporary if it would overwrite c, or if the operation can fail: a must stay as it was.
        if (x != d && (y == d || row == MOD || row >= SHL || s[loop_same(c, in->a)] == T_STR)) to = loop_slot(c, K_TEMP, T_INT, true);
        loop_mov(c, T_INT, to, x);
        piece(c, op == O_POW ? (u32)(P_SQI + to) : (u32)(P_INT + (row * LI + to) * (LI + 1) + y), 0, imm, 0)->leave = leave;
    } else {
        if (op == O_MOV || op == O_TAKE) {
            y = loop_operand(c, ck, T_FLT, K_TEMP, &imm);
            if (y != d) piece(c, P_FLT + d * (LF + 1) + y, 0, imm, 0);
            return;
        }
        if (op == O_POW) { loop_mov(c, T_FLT, d, loop_slot(c, in->b, T_FLT, true)); piece(c, P_SQF + d, 0, 0, 0); return; }
        y = loop_operand(c, ck, tc, K_TEMP, &imm);
        bool same = tb == T_FLT && in->b == in->a;
        if (!same && (y == d || op == O_DIV)) to = loop_slot(c, K_TEMP + 1, T_FLT, true);
        if (tb == T_FLT) loop_mov(c, T_FLT, to, loop_slot(c, in->b, T_FLT, true));
        else piece(c, P_CONV + to * LI + loop_slot(c, in->b, T_INT, true), 0, 0, 0);
        int row = op == O_ADD ? ADD : op == O_SUB ? SUB : op == O_MUL ? MUL : F_DIV;
        piece(c, P_FLT + (row * LF + to) * (LF + 1) + y, 0, imm, 0)->leave = leave;
    }
    loop_mov(c, t, d, to);
}
static void loop_ins(Lc *c, u32 i) {
    if (!c->whole || !c->home[i]) { loop_ins_to(c, i, c->code[i].a); return; }
    int t = loop_type(c, c->code + i, c->st + i * c->nregs);
    loop_ins_to(c, i, K_TEMP + 2);
    if (t > T_NULL && !loop_own(c, c->code + i)) piece(c, BY(t, P_RST) + (u32)loop_slot(c, K_TEMP + 2, t, true), c->code[i].a * 16, 0, t);
}
#ifdef PH_JIT
static const char *jit_tail(const Stencil *t) { // where the last instruction jumps to
    for (u32 j = 0; j < t->nrel; j++)
        if (t->rel[j].off == t->off + t->size - 4 && t->code[t->size - 5] == 0xE9) return jit.str + jit.sym[t->rel[j].sym].name;
    return "";
}
static Op loop_place(const Rec *rec, u32 n, u32 first, Op before) { // in memory, from `first` on; the last is followed by 0
    u8 **at = malloc((n + 1) * sizeof *at), *p = (u8 *)(((uintptr_t)jit.at + 15) & ~(uintptr_t)15), *start = p;
    size_t size = 0;
    for (u32 i = 0; i < n; i++) size += jit.pieces[rec[i].id].size;
    if (p + size >= jit.mem + JIT_SIZE) { free(at); return NULL; }
    for (u32 q = 0; q < n; q++) { // a jump to what follows is dropped
        u32 i = (q + first) % n;
        const Stencil *t = jit.pieces + rec[i].id;
        at[i] = p;
        p += t->size - (!strcmp(jit_tail(t), rec[i].swap ? "JUMP" : "NEXT") ? 5 : 0);
    }
    at[n] = at[0];
    jit_protect(true);
    jit.at = p;
    for (u32 i = 0; i < n; i++) {
        const Rec *q = rec + i;
        Stencil t = jit.pieces[q->id];
        if (!strcmp(jit_tail(&t), q->swap ? "JUMP" : "NEXT")) t.size -= 5;
        const u8 *next = at[i + 1], *jump = at[q->to];
        jit_put(at[i], &t, &(Holes){q->a, q->b, q->c, q->j, q->swap ? jump : next, q->swap ? next : jump, at[q->leave], (const u8 *)before});
    }
    jit_protect(false);
    free(at);
    return (Op)start;
}
#endif
static Op loop_late(Loop *l) { l->tries--; l->late += l->late < 6; return l->list[l->nlist - 1].made; } // the list was there: wait longer next time
static Op loop_compile(Vm *vm, Fn *f, Loop *l, Value *r) { // for the types now in r, or those they become; NULL: not possible
    Lc c = {.vm = vm, .f = f, .start = l->start, .nregs = f->nregs, .room = l->end - l->start + 1 + MORE, .r = r, .nwin = 1, .win = {{.fn = f}}, .whole = l->whole};
    c.code = malloc(c.room * sizeof(Ins)); c.from = malloc(c.room * sizeof(Origin));
    u32 root[1024], body;
    for (u32 i = 0; i < 1024; i++) root[i] = i;
    loop_const(&c, f->k, f->nk, (Known){K_CONSTANT, f->id});
    if (f->nregs > 1000 || !loop_copy(&c, 0, l->start, l->end + 1, 0, root) || r + c.nregs > vm->top) {
        free(c.code); free(c.from); free(c.k); free(c.how);
        return NULL;
    }
    u32 n = c.n, nregs = c.nregs;
    c.st = c.now = malloc((size_t)n * nregs); c.wr = calloc(nregs, 1); c.land = calloc(n, 1); c.sure = VIEWS; c.lab = calloc(5 * n + 2, sizeof(u32)); // from 3 * n: could not get in; where a function begins; calls to C; what follows them
    c.acc = malloc(n * sizeof *c.acc); c.of = calloc(n, sizeof *c.of);
    for (u32 i = 0; i < nregs; i++) c.st[i] = i < f->nlocals ? (u8)r[i].t : S_DEAD; // here temporaries are dead
    u8 *head = c.st;
    if (l->whole) loop_lasts(&c);
    for (u32 i = 0; l->whole && i < f->nlocals; i++) { // only numbers for now
        if (i < f->nparams ? !num(head[i]) && head[i] != T_BOOL : head[i] != T_NULL) c.whole = false;
        if (c.last[i] < 0) head[i] = S_DEAD;
    }
    Op made = NULL;
    bool again = false; // the list there already is
    bool blocked = false; // the types are right and yet it could not get in
    for (u32 i = 0; i < l->nlist; i++) blocked |= !memcmp(l->list[i].types, head, f->nlocals);
    c.plain = l->plain;
    Ins *in = f->code + l->start;
    if (in->op == O_FE && !c.plain && r[in->b].t == T_ARR && !r[in->b].a->h) {
        c.each = c.wr[in->b + 1] = true;
        c.st[in->b + 1] = T_INT;
        c.view[c.nview++] = (Seen){.kind = V_PACKED, .root = in->b, .from = VIEWS};
    }
    c.same = calloc(nregs, sizeof *c.same);
    c.var = calloc(nregs, sizeof *c.var);
    if (l->whole && !c.whole) goto end;
    for (u32 i = 0; i < f->nlocals; i++) c.var[i].like = r + i;
    loop_accesses(&c);
    if (l->whole) loop_homes(&c);
    for (u32 i = 0; i < c.nkind; i++) if (c.kind[i].fn && c.var[c.kind[i].var].view) goto end;
    for (int i = 0; i < 4; i++) {
        memset(c.st + nregs, S_NONE, (size_t)(n - 1) * nregs);
        c.ok = true; c.retry = false;
        loop_types(&c);
        if (!c.retry) break;
    }
    for (u32 i = 0; i < l->nlist && c.ok && !blocked; i++) if (!memcmp(l->list[i].types, head, f->nlocals)) { // just late
        made = loop_late(l);
        goto end;
    }
    for (u32 i = 0; i < f->nlocals; i++) if (c.wr[i] && head[i] > T_STR && !c.var[i].view) c.ok = false;
    c.meet = memset(malloc(n * sizeof *c.meet), 2, n * sizeof *c.meet);
    for (u32 i = 0; i < n; i++) { // nothing is known where a jump back arrives
        u32 to = i + (int16_t)c.code[i].a;
        if (jumps(c.code[i].op) && to <= i) memset(c.meet[to], 0, VIEWS);
    }
    if (l->whole && !c.ret) c.ok = false;
    for (u32 i = 0; l->whole && i < f->nparams; i++) if (held(head[i])) piece(&c, BY(head[i], P_RAW) + loop_slot(&c, i, head[i], true), i * 16, 0, 0);
    for (u32 i = 0; i < n && c.ok; i++) {
        Ins *in = c.code + i;
        u32 to = i + (int16_t)in->a, op = base_op[in->op];
        c.lab[i] = c.nrec;
        c.now = c.st + i * nregs;
        if (c.land[i]) c.sure = VIEWS;
        for (u32 j = 0; j < c.nview; j++) {
            Seen *s = c.view + j;
            if (s->from == VIEWS) s->held = 2;
            else if (!i) s->held = 0;
            else if (c.code[i - 1].op == O_JMP || s->held > c.meet[i][j]) s->held = c.meet[i][j];
        }
        if (*c.now == S_NONE) continue;
        loop_ins(&c, i);
        u32 reg = op == O_FE ? in->c : in->a;
        if ((op == O_FE || loop_writes(&c, in)) && !c.var[reg].view) loop_wrote(&c, reg);
        if (op == O_FE || (reg == c.at && op != O_LPUT && !jumps(op))) c.sure = VIEWS;
        for (u32 j = 0; jumps(op) && to < n && j < c.nview; j++) if (c.meet[to][j] > c.view[j].held) c.meet[to][j] = c.view[j].held;
    }
    c.now = c.st;
    if (!c.ok) goto end;
    if (!l->whole && f->code[l->end].op != O_JMP) loop_exit(&c, n - 1, P_OUT, l->end + 1);
    body = c.nrec;
    for (u32 i = 0; i < 2 * body; i++) { // the ways out, one of each kind per instruction
        u32 at = i & 1 ? c.rec[i / 2].leave : c.rec[i / 2].to, from = at % n;
        if (at < n || at > 3 * n || c.lab[at]) continue;
        c.lab[at] = c.nrec;
        Ins *in = c.win[c.from[from].win].fn->code + c.from[from].src;
        loop_exit(&c, from, at < 2 * n ? P_LEFT : P_OUT, c.from[from].src + (at >= 2 * n && jumps(in->op) ? (int16_t)in->a : 0));
    }
    for (u32 i = 0; i < c.nview; i++) for (u32 j = 0; c.view[i].kind && j < c.view[i].n && c.view[i].from == VIEWS; j++) { i64 imm; loop_key(&c, c.view[i].key[j], &imm); }
    if (!c.ok) goto end;
    for (u32 i = 0; i < body && c.calls; i++) {
        u32 at = c.rec[i].to, kind = (u32)c.rec[i].c;
        if (at < 3 * n + 2) continue;
        c.lab[at] = c.nrec;
        for (int back = 0; back < 2; back++) {
            u32 seen[2] = {0};
            for (u32 q = 0; q < 2; q++) for (u32 j = 0; j < c.nheld[q]; j++) {
                u32 m = c.held[q][j].reg;
                if (c.held[q][j].key >> 16 == 2 || seen[q] >> m & 1) continue;
                seen[q] |= 1u << m;
                piece(&c, (back ? q ? P_RAWF : P_RAWI : q ? P_RSTF : P_RSTI) + m, (nregs + q * LI + m) * 16, 0, T_INT)->b = 1;
            }
            if (!back) piece(&c, kind, 0, c.code[at - 3 * n - 2].c * 16, 0);
        }
        piece(&c, P_JMP, 0, 0, 0)->to = at + n;
    }
    c.lab[3 * n] = c.nrec;
    if (!l->whole) piece(&c, P_HEAD, 0, 0, 0);
    body = c.nrec; // the way in is generated last and placed first
    piece(&c, P_K, 0, (int32_t)(uintptr_t)c.k, (int32_t)((uintptr_t)c.k >> 32));
    if (c.nwin > 1 || l->whole || c.calls) piece(&c, P_ROOM, (nregs + LI + LF) * 16, 0, 0);
    for (u32 i = 0; i < c.nkind; i++) {
        piece(&c, P_ROOT, c.kind[i].var * 16, 0, 0);
        piece(&c, P_KIND, 0, c.kind[i].k * 16, 0)->leave = 3 * n;
        if (!c.kind[i].fn) continue;
        piece(&c, P_STEP + LI + 1, 0, c.kind[i].name * 16, INT32_MAX)->leave = 3 * n;
        piece(&c, P_ISFN, 0, c.kind[i].fn * 16, 0)->leave = 3 * n;
    }
    for (u32 i = 0; i < nregs; i++) {
        int m = held(head[i]) ? loop_slot(&c, i, head[i], false) : -1;
        if (m >= 0) piece(&c, BY(head[i], P_LD) + m, i * 16, 0, head[i]);
    }
    for (u32 q = 0; !l->whole && q < 2; q++) for (u32 i = 0; i < c.nheld[q]; i++)
        if (c.held[q][i].key >> 16 == 1) piece(&c, (q ? P_KF : P_KI) + c.held[q][i].reg, (c.held[q][i].key & 0xFFFF) * 16, 0, 0);
    if (l->whole) {
        piece(&c, P_RUN, 0, nregs * 16, c.ret)->to = 3 * n + 1;
        c.lab[3 * n] = c.nrec;
        piece(&c, P_HEAD, 0, 0, 0);
    }
    for (u32 i = 0; i < c.nview; i++) {
        Seen *w = c.view + i;
        i64 most = w->write ? 1 : INT32_MAX, imm = 0;
        if (w->from < VIEWS && w->n) continue;
        piece(&c, P_ROOT, w->root * 16, 0, 0);
        for (u32 j = 0; j < w->n; j++) {
            u32 key = (u32)loop_key(&c, w->key[j], &imm);
            piece(&c, P_STEP + key, 0, imm, most)->leave = 3 * n;
        }
        piece(&c, P_SLOT, VIEW_AT(i), 0, 0);
        if (w->kind != V_SLOT && w->from == VIEWS) piece(&c, P_SLOT + w->kind - V_SLOT, VIEW_AT(i), w->shape, most)->leave = 3 * n;
    }
    for (u32 i = 0; i < c.nrec; i++) { c.rec[i].to = c.lab[c.rec[i].to]; c.rec[i].leave = c.lab[c.rec[i].leave]; }
    List list = {c.rec, c.nrec, body, c.nk, c.k, c.how, memcpy(malloc(f->nlocals + 1), head, f->nlocals)};
    for (u32 i = 0; i < l->nlist && !again; i++) if ((again = list_same(&list, l->list + i)) && !blocked) { // late too: only variables it does not use differ
        memcpy(l->list[i].types, head, f->nlocals);
        made = loop_late(l);
    }
    if (again || l->nlist == VERSIONS) { free(list.types); again &= blocked; goto end; }
#ifdef PH_JIT
    if (jit.mem) made = list.made = loop_place(c.rec, c.nrec, body, l->nlist ? l->list[l->nlist - 1].made : NULL);
    if (jit.mem && !made) { free(list.types); goto end; }
#endif
    l->list[l->nlist++] = list;
    c.rec = NULL; c.how = NULL; c.k = NULL;
end:
    free(c.acc); free(c.of); free(c.var); free(c.code); free(c.from); free(c.k); free(c.same);
    free(c.last); free(c.home); free(c.st); free(c.wr); free(c.land); free(c.lab); free(c.rec); free(c.meet); free(c.how);
    if (again && !l->plain) { l->plain = true; loop_forget(l); return loop_compile(vm, f, l, r); } // it is the views that cannot be made: without
    return made;
}
#endif
#ifdef PH_JIT
static CC int loop_head(Vm *vm, Value *r, Ins *pc) { // also reached when the types are not the ones compiled for
    Fn *f = FRAME(r)->fn;
    Loop *l = loop_find(f, pc);
    if (++l->heat >= 50u << l->late) {
        l->heat = 0;
        Op made = l->tries < VERSIONS ? l->tries++, loop_compile(vm, f, l, r) : l->nlist ? NULL : l->normal;
        if (made) { pc->fn = made; TAIL made(vm, r, pc); }
    }
    TAIL l->normal(vm, r, pc);
}
static CC int loop_left(Vm *vm, Value *r, Ins *pc) { // the loop at pc could not go on: vm->r and vm->pc say where the normal version does
    Loop *l = loop_find(FRAME(r)->fn, pc), *here = loop_find(FRAME(vm->r)->fn, vm->pc);
    if (++l->left == (l->plain ? 20000 : 1000)) { // it leaves all the time: once more without views, then not worth it
        pc->fn = l->plain ? l->normal : loop_head;
        loop_forget(l);
        l->left = 0; l->plain = true;
    }
    TAIL (here ? here->normal : vm->pc->fn)(vm, vm->r, vm->pc);
}

static void jit_fn(Fn *f) {
    size_t size = 0;
    for (u32 i = 0; i < f->ncode; i++) size += jit.st[f->code[i].op].size;
    if (jit.at + size + 2048 > jit.mem + JIT_SIZE) return; // full: stay with the interpreter
    u8 **at = malloc((f->ncode + 1) * sizeof *at), *p;
    for (u32 i = 0; i < f->ncode; i++) { // helpers first, then the contiguous code
        Stencil *t = jit.st + f->code[i].op;
        if (!t->code) jit_broken("missing", op_names[f->code[i].op]);
        for (u32 j = 0; j < t->nrel; j++) {
            const char *name = jit.str + jit.sym[t->rel[j].sym].name;
            if (t->rel[j].off - t->off < t->size && !strncmp(name, "ph_", 3)) jit_stub(name);
        }
    }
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
        f->code[l->start].fn = loop_head;
    }
    free(at);
}
#endif

// ----------------------------------------------------------------------------------------- AOT

// `ph build` writes C that embeds the source: at startup it is parsed again to get constants and tables,
// then the entry instructions point to the native functions already compiled.
// A loop in registers is written from the same list of pieces the JIT would put in memory. Which types it is for comes from a
// run of the program (`ph build --run`), or without one from what is declared and what is assigned before the loop.
#ifndef PH_AOT
static bool is_entry(Fn *f, u32 i, const bool *left) { // where execution re-enters: start, after a call, error handlers, where loops are left
    if (left[i]) return true;
    for (u32 at = i ? i - 1 : 0; at <= i; at++) { // the call itself is repeated if the stack grows
        int op = f->code[at].op;
        if (!i || base_op[op] == O_CALL || base_op[op] == O_CALLR || base_op[op] == O_TCALL) return true;
    }
    for (u32 j = 0; j < f->ntries; j++) if (f->tries[j].target == i) return true;
    return false;
}
static Value example(Vm *vm, Type *t) { // a value of this type, which the loops will be for
    static const Value base[] = {[T_BOOL] = {.t = T_BOOL}, [T_INT] = {.i = 1, .t = T_INT}, [T_FLT] = {.d = 1, .t = T_FLT}};
    u32 b = base_of(vm, t);
    if (b == T_STR) return copy(STR(intern(vm, str_new(vm, "", 0))));
    if (b == T_ARR) return ARR(arr_new(vm));
    return t->ct ? MEM(mem_new(vm, t)) : b <= T_FLT ? base[b] : (Value){.t = T_UNDEF};
}
static void guess(Vm *vm, Fn *f, u32 end, Value *r) { // the variables at instruction end. If it is wrong the loop is not entered
    for (u32 i = 0; i < f->nregs; i++) r[i] = (Value){.t = i >= f->nparams ? T_NULL : end ? T_UNDEF : T_INT}; // a function that calls itself: ints, unless it says otherwise
    for (u32 i = 0; !end && f->code[i].op == O_AS_K; i++) set(vm, r + f->code[i].b, example(vm, vm->types[f->k[f->code[i].c].i]));
    for (u32 i = 0; i < end; i++) {
        Ins *in = f->code + i;
        u32 op = base_op[in->op];
        Value *c = op != in->op ? f->k + in->c : r + in->c, *b = r + in->b, v = {.t = T_UNDEF};
        if (op == O_FREE || (op > O_LREF && op != O_AS && op != O_LGET && op != O_CALL && op != O_CALLR)) { if (op == O_FREE) set(vm, r + in->a, NIL); continue; }
        if (op == O_MOV) v = copy(*c);
        else if (op == O_TAKE) v = copy(*b);
        else if (op == O_AS) v = example(vm, vm->types[c->i]);
        else if (op >= O_ADD && op <= O_POW && num(b->t) && num(c->t)) v = op != O_DIV && b->t == T_INT && c->t == T_INT ? INT(1) : FLT(1);
        else if (op >= O_AND && op <= O_SHR) v = INT(1);
        set(vm, r + in->a, v);
    }
}
static void guess_loops(Vm *vm, Fn *f) { // those that have no list yet
    Value *r = vm->stack + 2;
    for (u32 i = 0; i < f->nloops; i++) {
        if (f->loops[i].nlist) continue;
        guess(vm, f, f->loops[i].start, r);
        *FRAME(r) = (Frame){f, &vm->halt, f->k, 0, 0};
        loop_compile(vm, f, f->loops + i, r);
        for (u32 j = 0; j < f->nregs; j++) set(vm, r + j, NIL);
    }
}
static bool list_fits(const List *l, u32 nfns, u32 ntypes) { // it depends only on what the sources say
    for (u32 i = 0; i < l->nk; i++) {
        const Known *h = l->how + i;
        if ((h->how == K_KIND && h->a != NO_TYPE && h->a >= ntypes) || ((h->how == K_CONSTANT || h->how == K_FUNCTION) && h->a >= nfns)) return false;
    }
    for (u32 i = 0; i < l->n; i++) if (l->rec[i].id == P_LAYOUT && l->rec[i].c > ntypes) return false;
    return true;
}
static void rec_write(FILE *o, const List *l, u32 i, u32 next, u32 from, u32 end, const char *how) { // piece i, in the C function that has those from `from` to `end`
    const Rec *q = l->rec + i;
    #define LABEL(x) ((x) >= from && (x) < end ? (x) : i) // the others are never used
    if (q->id == P_K) fprintf(o, "L%u: goto L%u;\n", i, next);
    else fprintf(o, "L%u: %s%u, %lld, %lld, %lld, %lld, L%u, L%u, L%u)\n", i, how, q->id, (long long)q->a, (long long)q->b, (long long)q->c, (long long)q->j,
        LABEL(q->swap ? q->to : next), LABEL(q->swap ? next : q->to), LABEL(q->leave));
    #undef LABEL
}
static void list_write(FILE *o, const List *l, u32 n, u32 at, bool first, bool whole) { // of function n; at: number among its lists. first: no version before it
    fprintf(o, "\nstatic Value lk%u_%u[%u];\nstatic const Known lh%u_%u[] = {", n, at, l->nk, n, at);
    for (u32 i = 0; i < l->nk; i++) fprintf(o, "{%u, %u, %u}, ", l->how[i].how, l->how[i].a, l->how[i].b);
    fprintf(o, "};\nstatic const Value ln%u_%u[] = {", n, at);
    for (u32 i = 0; i < l->nk; i++) {
        bool number = l->k[i].t <= T_FLT && l->how[i].how != K_KIND;
        fprintf(o, "{.i = (i64)%lluull, .t = %u}, ", number ? (unsigned long long)l->k[i].i : 0ull, number ? l->k[i].t : 0);
    }
    fprintf(o, "};\n");
    if (whole) {
        fprintf(o, "static CC Back in%u_%u(Vm *vm, Value *r, Ins *pc) {\n    Machine m;\n    m.k = lk%u_%u; m.n = ln%u_%u; m.body = in%u_%u;\n", n, at, n, at, n, at, n, at);
        for (u32 i = 0; i < l->first; i++) rec_write(o, l, i, i + 1, 0, l->first, "DO_IN(");
        fprintf(o, "}\n");
    }
    fprintf(o, "static CC int fn%u_%u(Vm *vm, Value *r, Ins *pc) {\n    static u32 left;\n    Machine m;\n    m.k = lk%u_%u; m.n = ln%u_%u;\n", n, at, n, at, n, at);
    if (whole) fprintf(o, "    m.body = in%u_%u;\n", n, at);
    char before[32], how[40];
    snprintf(before, sizeof before, first ? "fn%u" : "fn%u_%u", n, at - 1);
    fprintf(o, "    if (UNLIKELY(left > 20000)) TAIL %s(vm, r, pc);\n", before); // it never works out
    snprintf(how, sizeof how, "DO(%s, ", before);
    for (u32 j = 0; j < (whole ? l->n - l->first : l->n); j++) {
        u32 i = (j + l->first) % l->n;
        rec_write(o, l, i, (i + 1) % l->n, whole ? l->first : 0, l->n, how);
    }
    fprintf(o, "}\n");
}
static void aot_write(Vm *vm, FILE *o, u32 nfns, u32 ntypes) { // functions and types there were before it ran
    u32 n = 0;
    bool **left = calloc(nfns, sizeof *left);
    fprintf(o, "#define PH_PIECES\n#include \"ph.h\"\n");
    for (u32 fi = 0; fi < nfns; fi++) {
        Fn *f = vm->fns[fi];
        left[fi] = calloc(f->ncode + 1, sizeof **left);
        if (f->native) continue;
        guess_loops(vm, f);
    }
    for (u32 fi = 0; fi < nfns; fi++) for (u32 i = 0; i < vm->fns[fi]->nloops; i++) {
        Loop *l = vm->fns[fi]->loops + i;
        for (u32 v = 0; v < l->nlist; v++) {
            const List *a = l->list + v;
            if (!list_fits(a, nfns, ntypes)) { loop_forget(l); break; }
            left[fi][l->start] = true;
            for (u32 j = 0; j < a->n; j++) if (a->rec[j].id == P_OUT || a->rec[j].id == P_LEFT || a->rec[j].id == P_QUIT) left[a->rec[j].a][a->rec[j].b] = true;
        }
    }
    for (u32 i = 0; i < vm->nunits; i++) fprintf(o, "static const char src%u[] = {\n#embed \"%s\" suffix(,)\n0};\n", i, vm->units[i]->file);
    fprintf(o, "const File ph_files[] = {");
    for (u32 i = 0; i < vm->nunits; i++) fprintf(o, "{\"%s\", src%u, sizeof src%u - 1}, ", vm->units[i]->file, i, i);
    fprintf(o, "};\nconst u32 ph_nfiles = %u;\n", vm->nunits);
    for (u32 fi = 0; fi < nfns; fi++) {
        Fn *f = vm->fns[fi];
        if (f->native) continue;
        fprintf(o, "\n// %s\nstatic CC int fn%u(Vm *, Value *, Ins *);", f->name, n);
        for (u32 i = 0, at = 0; i < f->nloops; i++) for (u32 v = 0; v < f->loops[i].nlist; v++) list_write(o, f->loops[i].list + v, n, at++, !v, f->loops[i].whole);
        fprintf(o, "\nstatic const Value k%u[] = {{0}", n); // numbers, where clang can see them
        for (u32 i = 0; i < f->nk; i++) fprintf(o, ", {.i = (i64)%lluull, .t = %u, .x = %u}", f->k[i].t <= T_FLT ? (unsigned long long)f->k[i].i : 0ull, f->k[i].t <= T_FLT ? f->k[i].t : 0, f->k[i].t <= T_FLT ? f->k[i].x : 0);
        fprintf(o, "};\n");
        fprintf(o, "static CC int fn%u(Vm *vm, Value *r, Ins *pc) {\n    Ins *p = FRAME(r)->fn->code; Value *k = FRAME(r)->k; (void)k;\n    switch (pc - p) {\n", n);
        for (u32 i = 0; i < f->ncode; i++) if (is_entry(f, i, left[fi])) fprintf(o, "    case %u: goto L%u;\n", i, i);
        fprintf(o, "    default: __builtin_unreachable();\n    }\n");
        for (u32 i = 0; i < f->ncode; i++) {
            Ins *in = f->code + i;
            const char *name = op_names[in->op];
            int len = (int)strlen(name);
            bool k = len > 2 && !strcmp(name + len - 2, "_K");

            fprintf(o, "L%u: AOT(op_%.*s(vm, r, p + %u, r + %u, r + %u, ", i, k ? len - 2 : len, name, i, in->a, in->b);
            if (k && f->k[in->c].t <= T_FLT) fprintf(o, "(Value *)k%u + %u", n, in->c + 1);
            else fprintf(o, "%s + %u", k ? "k" : "r", in->c);
            u32 to = jumps(in->op) ? i + (int16_t)in->a : i + 1;
            Loop *l = to <= i ? loop_find(f, f->code + to) : NULL;
            fprintf(o, "), L%u, %c%u)\n", i + 1, l && l->nlist ? 'B' : 'L', to);
        }
        for (u32 i = 0, at = 0; i < f->nloops; i++) {
            at += f->loops[i].nlist;
            if (f->loops[i].nlist && !f->loops[i].whole) fprintf(o, "B%u:; TAIL fn%u_%u(vm, r, p + %u);\n", f->loops[i].start, n, at - 1, f->loops[i].start);
        }
        fprintf(o, "L%u: __builtin_unreachable();\n}\n", f->ncode);
        n++;
    }
    fprintf(o, "\nconst Consts ph_loops[] = {");
    n = 0;
    for (u32 fi = 0; fi < nfns; fi++) {
        Fn *f = vm->fns[fi];
        for (u32 i = 0, at = 0; i < f->nloops; i++) for (u32 v = 0; v < f->loops[i].nlist; v++, at++)
            fprintf(o, "{lk%u_%u, ln%u_%u, lh%u_%u, %u}, ", n, at, n, at, n, at, f->loops[i].list[v].nk);
        free(left[fi]);
        n += !f->native;
    }
    free(left);
    fprintf(o, "{0}};");
    fprintf(o, "\nconst Op ph_aot[] = {");
    for (u32 fi = 0, i = 0; fi < nfns; fi++) { // for each function its code and where a call goes
        Fn *f = vm->fns[fi];
        if (f->native) continue;
        Loop *l = f->nloops && f->loops[f->nloops - 1].whole ? f->loops + f->nloops - 1 : NULL;
        u32 at = 0;
        for (u32 j = 0; j < f->nloops; j++) at += f->loops[j].nlist;
        if (l && l->nlist) fprintf(o, "fn%u, fn%u_%u, ", i, i, at - 1); else fprintf(o, "fn%u, fn%u, ", i, i);
        i++;
    }
    fprintf(o, "};\n");
}
#else
extern const Consts ph_loops[];
static void aot_consts(Vm *vm) { // of the loops
    for (const Consts *l = ph_loops; l->k; l++) for (u32 i = 0; i < l->nk; i++) {
        const Known *h = l->how + i;
        l->k[i] = h->how == K_CONSTANT ? vm->fns[h->a]->k[h->b] : h->how == K_FUNCTION ? FN(function_value(vm, vm->fns[h->a]))
                : h->how == K_KIND ? (Value){.i = h->a == NO_TYPE ? 0 : (i64)(intptr_t)vm->types[h->a], .t = h->b, .x = vm->epoch} : h->how == K_LIB ? (Value){.i = h->b, .t = T_NULL} : l->n[i];
    }
}
#endif

// ------------------------------------------------------------------------------ loading and VM

static bool load(Vm *vm, Unit *u, const char *src, size_t len, bool text) { // false: message in vm->msg
    Parser *p = mem(vm, NULL, sizeof *p);
    *p = (Parser){.vm = vm, .unit = u, .file = u->file, .src = src, .pos = src, .end = src + len, .line = 1, .code = !text};
    Scope top = {.fn = fn_new(vm, "{main}", u->file)};
    bool ok = false;
    u->main = function_value(vm, top.fn);
    u->loading = true;
    if (!setjmp(p->fail)) {
        p->scope = &top;
        local(p, "", 0); // the variables of whoever includes the file
        top.assigned[0] = true;
        top.fn->nparams = 1;
        next(p);
        Node *n = node(p, S_BLOCK, NULL, NULL), **tail = &n->a;
        while (p->tok != T_END) if ((*tail = statement(p))) tail = &(*tail)->next;
        scope_end(p, &top, n);
        if (u->names->names.a) for (u32 i = 0; i < u->names->names.a->n; i++) {
            Entry *e = u->names->names.a->e + i;
            if (e->k && e->k->s[0] != '$' && as_type(&e->v) && !as_type(&e->v)->known) fail(p, as_type(&e->v)->line, "type %s is never defined", e->k->s);
        }
        if (u->loose) {
            u->nvars = top.nnames - 1;
            u->vars = keep(vm, u->nvars * sizeof *u->vars + 1);
            u->needs = keep(vm, u->nvars + 1);
            for (u32 i = 0; i < u->nvars; i++) {
                u->vars[i] = strcpy(keep(vm, strlen(top.names[i + 1]) + 1), top.names[i + 1]);
                u->needs[i] = !top.assigned[i + 1];
            }
        }
        for (u32 i = 0; i < p->ntodo; i++) {
            Todo *t = &p->todo[i];
            Fn *f = t->s.fn;
            Gen g = {.p = p, .vm = vm, .f = f, .s = &t->s, .nloc = t->s.nnames, .top = t->s.nnames};
            f->nregs = f->nlocals = f->nheld = (u16)t->s.nnames;
            if (f->nmin == f->nparams && !f->ncap && !f->refs) f->exact = f->nparams;
            if (f == top.fn) for (u32 j = 0; j < u->nvars; j++) emit(&g, O_GET_K, j + 1, 0, constant(&g, str_lit(vm, u->vars[j])));
            list(&g, t->body);
            u32 r = reserve(&g, 1);
            if (f->ret) converted(&g, &(Node){.kind = N_LIT}, f->ret, r, r);
            else emit(&g, O_MOV_K, r, 0, constant(&g, NIL));
            emit(&g, f->refs ? O_RETR : O_RET, r, 0, 0);
            for (u32 j = 0; j < f->ncode; j++) f->code[j].fn = interp[f->code[j].op];
        }
        ok = true;
    }
    u->loading = false;
    memset(vm->found, 0, sizeof vm->found);
    vm->epoch++;
    for (u32 i = 0; i < p->ntexts; i++) drop(vm, STR(p->texts[i]));
    unmem(vm, p->texts);
    unmem(vm, p->todo);
    for (Chunk *c = p->mem; c;) { Chunk *nx = c->next; unmem(vm, c); c = nx; }
    unmem(vm, p);
    return ok;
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
static char *file_read(const char *file, size_t *len) {
    FILE *in = fopen(file, "rb");
    if (!in) return NULL;
    size_t cap = 1 << 16;
    char *src = malloc(cap);
    *len = 0;
    for (size_t got; (got = fread(src + *len, 1, cap - *len, in)) > 0;) if ((*len += got) == cap) src = realloc(src, cap *= 2);
    fclose(in);
    return src;
}
#endif
static Unit *unit_load(Vm *vm, const char *file, bool loose) { // NULL: message in vm->msg
    size_t len, n = strlen(file);
    char *src = file_read(file, &len);
    if (!src) { snprintf(vm->msg, sizeof vm->msg, "ph: cannot open %s", file); return NULL; }
    Unit *u = keep(vm, sizeof *u);
    *u = (Unit){.file = file, .names = type_new(vm, file, K_FILE), .loose = loose};
    GROW(vm, vm->units, vm->nunits);
    vm->units[vm->nunits++] = u;
    bool ok = n > 2 && !strcmp(file + n - 2, ".h") ? header(vm, u, src, len) : load(vm, u, src, len, n > 6 && !strcmp(file + n - 6, ".phtml"));
    free(src);
    return ok ? u : NULL;
}
static const char *path_from(Vm *vm, const char *file, const char *path) { // path as written in file; one form for each file
    const char *slash = strrchr(file, '/');
    bool whole = path[0] == '/' || (path[0] && path[1] == ':');
    size_t dir = whole || !slash ? 0 : (size_t)(slash - file) + 1, n = 0;
    char *r = keep(vm, dir + strlen(path) + 1);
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
    Vm *vm = p->vm;
    u32 line = p->tline;
    if (p->tok != T_QUOTE) unexpected(p, "a path in quotes");
    Node *path = quoted(p), *n = node(p, N_UNIT, NULL, NULL);
    if (path->kind != N_LIT) fail(p, line, "the path must be known when compiling, for now");
    const char *file = path_from(vm, p->file, path->v.s->s);
    Unit *u = NULL;
    for (u32 i = 0; i < vm->nunits; i++) if (!strcmp(vm->units[i]->file, file)) u = vm->units[i];
    if (u && u->loading) fail(p, line, "%s requires a file that is already requiring it", file);
    if (u && u->loose != loose) fail(p, line, "%s is used both with include and with require", file);
    bool first = !u;
    if (first && !(u = unit_load(vm, file, loose))) {
        if (!strncmp(vm->msg, "ph:", 3)) fail(p, line, "cannot open %s", file);
        longjmp(p->fail, 1); // the message is about the other file
    }
    for (n->op = 0; vm->units[n->op] != u;) n->op++;
    Arr *from = u->names->names.a;
    if (is(p, "as") && !ahead(p, '$') && !ahead(p, '[')) {
        next(p);
        const char *name = word(p, "a name");
        Value *old = names_get(p->unit->names, name);
        if (old && as_type(old) != u->names) fail(p, line, "%s already exists", name);
        arr_put(vm, writable(vm, &p->unit->names->names), name, TYPE(u->names));
    } else for (u32 i = 0; from && i < from->n; i++) {
        const char *name = from->e[i].k->s;
        Value *v = &from->e[i].v, *old = names_get(p->unit->names, name);
        if (*name == '$') continue;
        if (old && (old->t != v->t || old->i != v->i)) fail(p, line, "%s already exists: use require \"...\" as Name", name);
        arr_put(vm, writable(vm, &p->unit->names->names), name, copy(*v));
    }
    if (!u->main && loose) fail(p, line, "a C header goes with require");
    if (!loose) return first && u->main ? n : NULL;
    n->a = node(p, N_ARR, NULL, NULL);
    for (u32 i = 0; i < u->nvars; i++) if (u->needs[i]) {
        Node *item = node(p, N_ARR, literal(p, str_lit(vm, u->vars[i])), var_node(p, u->vars[i], (u32)strlen(u->vars[i])));
        item->next = n->a->a; n->a->a = item;
    }
    return n;
}
static bool run(Vm *vm, Fn *f) { // false: unhandled error in vm->err
    Value *r = vm->stack + 2;
    for (u32 i = 0; i < f->nregs; i++) r[i].t = T_NULL;
    *FRAME(r) = (Frame){f, &vm->halt, f->k, 0, 0};
    vm->r = r;
    vm->failed = false;
    f->code->fn(vm, r, f->code);
    if (!vm->failed) { drop(vm, vm->stack[0]); return true; }
    vm->failed = false;
    return false;
}
static Vm *vm_new(void) {
    Vm *vm = calloc(1, sizeof *vm);
    vm->halt = (Ins){.fn = i_HALT, .op = O_HALT};
    vm->stack = mem(vm, NULL, 65536 * sizeof(Value));
    memset(vm->stack, 0, 65536 * sizeof(Value));
    vm->top = vm->stack + 65536 - 300;
    vm->out = str_new(vm, "", 0);
    vm->root = type_new(vm, "ph", K_FILE);
    static const char *const base[] = {"Null", "Bool", "Int", "Float", NULL, "Str", "Array", "Function"};
    for (u32 i = 0; i < sizeof base / sizeof *base; i++) if (base[i]) {
        vm->base[i] = type_new(vm, base[i], K_TYPE);
        vm->base[i]->known = true;
        arr_put(vm, writable(vm, &vm->root->names), base[i], TYPE(vm->base[i]));
    }
    for (u32 i = 0; i < sizeof natives / sizeof *natives; i++) {
        Fn *f = fn_new(vm, natives[i].name, "");
        f->native = natives[i].fn;
        f->nmin = (u16)natives[i].min; f->nparams = (u16)natives[i].max;
        define(vm, vm->root, f->name, f);
    }
    Unit *u = keep(vm, sizeof *u);
    *u = (Unit){.file = "prelude", .names = vm->root};
    if (!load(vm, u, prelude, sizeof prelude - 1, false)) { fputs(vm->msg, stderr); exit(70); }
    return vm;
}
static i64 vm_free(Vm *vm) { // returns the blocks left: zero if the reference counts are right
    drop(vm, vm->err);
    drop(vm, vm->cell);
    for (u32 i = 0; i < vm->nstate; i++) drop(vm, vm->state[i]);
    unmem(vm, vm->state);
    while (vm->nob) unmem(vm, vm->ob[--vm->nob]);
    unmem(vm, vm->ob);
    unmem(vm, vm->out);
    for (u32 i = 0; i < vm->nfns; i++) {
        Fn *f = vm->fns[i];
        for (u32 j = 0; j < f->nk; j++) drop(vm, f->k[j]);
        unmem(vm, f->k); unmem(vm, f->code); unmem(vm, f->line); unmem(vm, f->cap); unmem(vm, f->tries);
        for (u32 j = 0; j < f->nloops; j++) loop_forget(f->loops + j);
        free(f->loops);
        unmem(vm, f);
    }
    for (u32 i = 0; i < vm->ntypes; i++) { drop(vm, vm->types[i]->names); unmem(vm, vm->types[i]->list); }
    drop(vm, vm->words);
    unmem(vm, vm->types);
    unmem(vm, vm->units);
    for (u32 i = 0; i < vm->nown; i++) unmem(vm, vm->own[i]);
    unmem(vm, vm->own);
    unmem(vm, vm->fns);
    unmem(vm, vm->stack);
    i64 live = vm->live;
    for (u32 i = 0; i < 11; i++) for (void **p = vm->spare[i], **nx; p; p = nx) { nx = *p; free(p); }
    free(vm);
    return live;
}
static void finish(Vm *vm) { // flushes the buffers left open
    while (vm->nob) { Str *s = vm->out; vm->out = str_add(vm, vm->ob[--vm->nob], s->s, s->len); unmem(vm, s); }
    flush(vm);
    fflush(stdout);
}
static void dump(Vm *vm) {
    for (u32 i = 0; i < vm->nfns; i++) {
        Fn *f = vm->fns[i];
        if (f->native || !strcmp(f->file, "prelude")) continue;
        printf("%s: %u registers\n", f->name, f->nregs);
        for (u32 j = 0; j < f->ncode; j++) printf("%5u  %-10s %5d %5u %5u   ; line %u\n", j, op_names[f->code[j].op], jumps(f->code[j].op) ? (int16_t)f->code[j].a : f->code[j].a, f->code[j].b, f->code[j].c, f->line[j]);
    }
}

#ifdef PH_AOT
extern const Op ph_aot[];
#endif

int main(int argc, char **argv) {
#ifdef _WIN32
    _setmode(_fileno(stdout), _O_BINARY);
#endif
    bool use_jit = true, show = false, build = false, try = false;
    int i = 1;
    for (; i < argc; i++) {
        if (!strcmp(argv[i], "--nojit")) use_jit = false;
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
    Vm *vm = vm_new();
    Unit *u = unit_load(vm, path_from(vm, "", file), false);
    Fn *f = u && u->main ? u->main->fn : NULL;
    int code = 0;
    if (!f) { fprintf(stderr, "%s\n", vm->msg); code = 65; }
#ifdef PH_AOT
    for (u32 j = 0, n = 0; f && j < vm->nfns; j++) {
        Fn *g = vm->fns[j];
        if (g->native) continue;
        for (u32 at = 0; at < g->ncode; at++) g->code[at].fn = ph_aot[n + !at]; // used only for the entries
        n += 2;
    }
    if (f) aot_consts(vm);
#else
    u32 nfns = vm->nfns, ntypes = vm->ntypes;
    if (f && build && !try) use_jit = false;
#ifdef PH_JIT
    if (f && use_jit) {
        jit_init();
        for (u32 j = 0; j < vm->nfns; j++) if (!vm->fns[j]->native) jit_fn(vm->fns[j]);
        jit_protect(false);
    }
#endif
    if (f && show) { dump(vm); return 0; }
    if (f && build) {
        FILE *o = fopen(argv[i + 1], "wb");
        if (!o) { fprintf(stderr, "ph: cannot write %s\n", argv[i + 1]); return 73; }
        if (try && !run(vm, f)) fputs("ph: the run ended with an error\n", stderr);
        finish(vm);
        for (u32 j = 0; j < nfns && !use_jit; j++) if (!vm->fns[j]->native) loops_find(vm->fns[j]);
        aot_write(vm, o, nfns, ntypes);
        fclose(o);
        return 0;
    }
#endif
    if (f && !run(vm, f)) {
        finish(vm);
        Value *e = &vm->err, null = NIL, *t = &null, *m = &null, *fi = &null, *l = &null;
        if (e->t == T_ARR) {
            if (arr_get(e->a, "type")) t = arr_get(e->a, "type");
            if (arr_get(e->a, "message")) m = arr_get(e->a, "message");
            if (arr_get(e->a, "file")) fi = arr_get(e->a, "file");
            if (arr_get(e->a, "line")) l = arr_get(e->a, "line");
        } else m = e;
        Str *a = to_str(vm, fi), *b = to_str(vm, l), *c = to_str(vm, t), *d = to_str(vm, m);
        fprintf(stderr, "%s:%s: %s: %s\n", a->s, b->s, c->s, d->s);
        drop(vm, STR(a)); drop(vm, STR(b)); drop(vm, STR(c)); drop(vm, STR(d));
        code = 1;
    }
    finish(vm);
    i64 live = vm_free(vm);
    if (live) { fprintf(stderr, "ph: %lld blocks not released\n", (long long)live); code = code ? code : 70; }
    return code;
}
#endif
