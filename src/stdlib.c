// The functions of PHP, with its names, prototypes and behaviour, and nothing that is not in this file: what needs the libraries of others
// is in stdlibx.c. The tables are at the end; ph.c includes this file, turns a prototype into a function when a program names it, and
// calls it with arguments that already are of those types.

#define STD(name) static Value f_##name(Th *th, int n, Value *v)
#define TXT(s, len) STR(str_new(th, s, len))
#define YES BOOL(1)
#define NO BOOL(0)

struct Std { u32 mt[624], at; bool seeded; int json; struct Stdx *x; }; // of each Th. x: see stdlibx.c
static struct Std *std_of(Th *th) { return th->std ? th->std : (th->std = keep(th, sizeof(struct Std))); }
static u8 low(u8 c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static u8 up(u8 c) { return c >= 'a' && c <= 'z' ? c - 32 : c; }
static int order(Value *a, Value *b) { int d = compare(a, b); return d == 2 ? 1 : d; }
static Str *str_text(Th *th, Str *s, Value *v) { char b[40]; u32 len; const char *t = text(v, b, &len); return str_add(th, s, t, len); }
static Str *str_puts(Th *th, Str *s, const char *t) { return str_add(th, s, t, strlen(t)); }
static Str *str_fill(Th *th, Str *s, char c, i64 n) { while (n-- > 0) s = str_add(th, s, &c, 1); return s; }
static Str *str_lower(Th *th, Str *s) { Str *t = str_new(th, s->s, s->len); for (u32 i = 0; i < t->len; i++) t->s[i] = (char)low((u8)t->s[i]); return t; }
static Value echo(Th *th, Str *s) { Value v = STR(s); ph_echo(th, &v); drop(th, v); return NIL; }
static Value *val_at(Arr *a, u32 i) { return a->h ? &ENTRY(a)[i].v : a->v + i; } // T_UNDEF: a hole
static void arr_keep(Th *th, Arr *to, Arr *from, u32 at) { Str *s; i64 k = key_of(from, at, &s); set(th, arr_slot(th, to, k, s), copy(*val_at(from, at))); } // the same key and value
static bool arr_plain(Arr *a) { return !a->keyed && a->n == a->count; } // a list without holes

// -------------------------------------------------------------------------------------- numbers

static double ten(int n) {
    static const double t[] = {1e0, 1e1, 1e2, 1e3, 1e4, 1e5, 1e6, 1e7, 1e8, 1e9, 1e10, 1e11, 1e12, 1e13, 1e14, 1e15, 1e16, 1e17, 1e18, 1e19, 1e20, 1e21, 1e22};
    return n < 23 ? t[n] : pow(10, n);
}
static double round_to(double x, i64 digits, i64 mode) { // the nearest candidate that, brought back, is on the right side of x
    if (!isfinite(x) || x == 0) return x;
    int places = digits > 400 ? 400 : digits < -400 ? -400 : (int)digits;
    double e = ten(abs(places));
    #define BACK(t) (places > 0 ? (t) / e : (t) * e)
    double t = places > 0 ? x * e : x / e, m = fabs(x);
    t = x > 0 ? floor(t) : ceil(t);
    if (BACK(t + copysign(1, x)) == x) t += copysign(1, x);
    if (!(fabs(t) < 1e16)) return x;
    double half = fabs(BACK(t + copysign(0.5, t))), here = fabs(BACK(t)), away = t + copysign(1, t);
    switch (mode) {
    case 1: if (m >= half) t = away; break;
    case 2: if (m > half) t = away; break;
    case 3: if (m > half || (m == half && fmod(t, 2) != 0)) t = away; break;
    case 4: if (m > half || (m == half && fmod(t, 2) == 0)) t = away; break;
    case 5: if (x > 0 && m > here) t += 1; break;
    case 6: if (x < 0 && m > here) t -= 1; break;
    case 8: if (m > here) t = away; break;
    }
    if (abs(places) < 23) return BACK(t);
    char b[60];
    snprintf(b, sizeof b, "%.0fe%d", t, -places);
    double to = strtod(b, NULL);
    return isfinite(to) ? to : x;
}
STD(abs) { return v->t == T_FLT ? FLT(fabs(v->d)) : v->i == INT64_MIN ? FLT(9223372036854775808.0) : INT(v->i < 0 ? -v->i : v->i); }
STD(ceil) { return FLT(ceil(dbl(v[0]))); }
STD(floor) { return FLT(floor(dbl(v[0]))); }
STD(round) {
    if (v[2].i < 1 || v[2].i > 8) RAISE("ValueError", "(): Argument #3 ($mode) must be a valid rounding mode (RoundingMode::*)");
    return FLT(v->t == T_INT && v[1].i >= 0 ? (double)v->i : round_to(dbl(v[0]), v[1].i, v[2].i));
}
#define OF_FLOAT(X) X(sqrt) X(sin) X(cos) X(tan) X(asin) X(acos) X(atan) X(sinh) X(cosh) X(tanh) X(asinh) X(acosh) X(atanh) X(exp) X(expm1) X(log10) X(log1p)
#define X(name) STD(name) { return FLT(name(v->d)); }
OF_FLOAT(X)
#undef X
STD(atan2) { return FLT(atan2(v[0].d, v[1].d)); }
STD(hypot) { return FLT(hypot(v[0].d, v[1].d)); }
STD(fmod) { return FLT(fmod(v[0].d, v[1].d)); }
STD(fdiv) { return FLT(v[0].d / v[1].d); }
STD(pi) { return FLT(3.14159265358979323846); }
STD(deg2rad) { return FLT(v->d / 180 * 3.14159265358979323846); }
STD(rad2deg) { return FLT(v->d / 3.14159265358979323846 * 180); }
STD(is_nan) { return BOOL(isnan(v->d)); }
STD(is_finite) { return BOOL(isfinite(v->d)); }
STD(is_infinite) { return BOOL(isinf(v->d) != 0); }
STD(log) {
    double b = v[1].d;
    if (b == 1 || b <= 0) { if (b == 1) return FLT(NAN); RAISE("ValueError", "(): Argument #2 ($base) must be greater than 0"); }
    return FLT(b == 2.718281828459045 ? log(v->d) : b == 2 ? log2(v->d) : b == 10 ? log10(v->d) : log(v->d) / log(b));
}
STD(pow) { Value r = NIL; if (ph_arith(th, NULL, &r, v, v + 1, O_POW)) { th->failed = true; r = th->err; th->err = NIL; } return r; }
STD(fpow) { return FLT(pow(v[0].d, v[1].d)); }
STD(intdiv) {
    if (!v[1].i) RAISE("DivisionByZeroError", "Division by zero");
    if (v[1].i == -1 && v->i == INT64_MIN) RAISE("ArithmeticError", "Division of PHP_INT_MIN by -1 is not an integer");
    return INT(v->i / v[1].i);
}
static Value best(Th *th, int n, Value *v, int want) { // max and min
    Value *b = NULL;
    if (n == 1) {
        if (v->t != T_ARR) RAISE("TypeError", "(): Argument #1 ($value) must be of type array, %s given", type_names[v->t]);
        EACH(v->a, i, x) if (!b || order(x, b) == want) b = x;
        if (!b) RAISE("ValueError", "(): Argument #1 ($value) must contain at least one element");
    } else for (int i = 0; i < n; i++) if (!b || order(v + i, b) == want) b = v + i;
    return copy(*b);
}
STD(max) { return best(th, n, v, 1); }
STD(min) { return best(th, n, v, -1); }
STD(clamp) {
    if ((v[1].t == T_FLT && isnan(v[1].d)) || (v[2].t == T_FLT && isnan(v[2].d))) RAISE("ValueError", "(): Argument #%d ($%s) must not be NAN", v[1].t == T_FLT && isnan(v[1].d) ? 2 : 3, v[1].t == T_FLT && isnan(v[1].d) ? "min" : "max");
    if (order(v + 1, v + 2) > 0) RAISE("ValueError", "(): Argument #2 ($min) must be smaller than or equal to argument #3 ($max)");
    return copy(order(v, v + 2) > 0 ? v[2] : order(v + 1, v) > 0 ? v[1] : v[0]);
}
static Value total(Th *th, Arr *a, i64 from, int op) {
    Value r = INT(from), x;
    EACH(a, i, e) if (e->t != T_ARR && e->t != T_FN) { if (!to_num(e, &x) && !(e->t == T_STR && str_num(e->s, &x))) x = INT(0); ph_arith(th, NULL, &r, &r, &x, op); }
    return r;
}
STD(array_sum) { return total(th, v->a, 0, O_ADD); }
STD(array_product) { return total(th, v->a, 1, O_MUL); }
static Value from_base(Str *s, int base) {
    u32 i = 0;
    if (s->len > 1 && *s->s == '0' && ((base == 16 && low((u8)s->s[1]) == 'x') || (base == 8 && low((u8)s->s[1]) == 'o') || (base == 2 && low((u8)s->s[1]) == 'b'))) i = 2;
    i64 whole = 0; double d = 0; bool big = false;
    for (; i < s->len; i++) {
        u8 c = low((u8)s->s[i]);
        int k = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'z' ? c - 'a' + 10 : 99;
        if (k >= base) continue;
        i64 next;
        if (!big && (__builtin_mul_overflow(whole, base, &next) || __builtin_add_overflow(next, k, &next))) { big = true; d = (double)whole; }
        if (big) d = d * base + k; else whole = next;
    }
    return big ? FLT(d) : INT(whole);
}
static Value to_base(Th *th, u64 x, u32 base) {
    char b[65], *p = b + 65;
    do *--p = "0123456789abcdefghijklmnopqrstuvwxyz"[x % base]; while (x /= base);
    return TXT(p, (size_t)(b + 65 - p));
}
STD(bindec) { return from_base(v->s, 2); }
STD(hexdec) { return from_base(v->s, 16); }
STD(octdec) { return from_base(v->s, 8); }
STD(decbin) { return to_base(th, (u64)v->i, 2); }
STD(dechex) { return to_base(th, (u64)v->i, 16); }
STD(decoct) { return to_base(th, (u64)v->i, 8); }
STD(base_convert) {
    for (int i = 1; i < 3; i++) if (v[i].i < 2 || v[i].i > 36) RAISE("ValueError", "(): Argument #%d ($%s) must be between 2 and 36 (inclusive)", i + 1, i == 1 ? "from_base" : "to_base");
    Value x = from_base(v->s, (int)v[1].i);
    if (x.t == T_INT) return to_base(th, (u64)x.i, (u32)v[2].i);
    if (isinf(x.d)) return TXT("", 0);
    char b[1100], *p = b + sizeof b;
    double d = floor(x.d);
    do { *--p = "0123456789abcdefghijklmnopqrstuvwxyz"[(int)fmod(d, (double)v[2].i)]; d /= (double)v[2].i; } while (p > b && fabs(d) >= 1);
    return TXT(p, (size_t)(b + sizeof b - p));
}
STD(number_format) {
    i64 dec = v[1].i > 400 ? 400 : v[1].i;
    bool minus = v->t == T_INT ? v->i < 0 : v->d < 0, whole_number = v->t == T_INT && dec >= 0;
    double d = round_to(fabs(dbl(*v)), dec, 1);
    if (dec < 0) dec = 0;
    if (!isfinite(d)) return str_lit(th, isnan(d) ? "nan" : "inf");
    char b[800];
    int len = whole_number ? snprintf(b, sizeof b, "%llu%s", v->i < 0 ? -(unsigned long long)v->i : (unsigned long long)v->i, dec ? "." : "") : snprintf(b, sizeof b, "%.*f", (int)dec, d), whole = whole_number ? len - (dec > 0) : dec ? len - (int)dec - 1 : len;
    if (whole_number) memset(b + len, '0', (size_t)dec);
    Str *s = str_new(th, minus && d != 0 ? "-" : "", minus && d != 0), *point = v[2].t == T_STR ? v[2].s : NULL, *comma = v[3].t == T_STR ? v[3].s : NULL;
    for (int i = 0; i < whole; i++) { if (i && (whole - i) % 3 == 0) s = comma ? str_add(th, s, comma->s, comma->len) : str_add(th, s, ",", 1); s = str_add(th, s, b + i, 1); }
    if (dec) { s = point ? str_add(th, s, point->s, point->len) : str_add(th, s, ".", 1); s = str_add(th, s, b + whole + 1, (size_t)dec); }
    return STR(s);
}

// ---- random numbers: the same sequence as PHP from the same seed
#ifdef _WIN32
extern int rand_s(unsigned *);
static void chance(void *to, size_t n) { for (u8 *p = to; n--; p++) { unsigned x; rand_s(&x); *p = (u8)x; } }
#else
extern int getentropy(void *, size_t);
static void chance(void *to, size_t n) { for (u8 *p = to; n; ) { size_t k = n < 256 ? n : 256; if (getentropy(p, k)) abort(); p += k; n -= k; } }
#endif
static void mt_seed(struct Std *s, u32 seed) {
    s->seeded = true; s->at = 624; s->mt[0] = seed;
    for (u32 i = 1; i < 624; i++) s->mt[i] = 1812433253u * (s->mt[i - 1] ^ s->mt[i - 1] >> 30) + i;
}
static u32 mt_next(struct Std *s) {
    if (!s->seeded) { u32 seed; chance(&seed, 4); mt_seed(s, seed); }
    if (s->at == 624) {
        for (u32 i = 0; i < 624; i++) { u32 y = (s->mt[i] & 0x80000000u) | (s->mt[(i + 1) % 624] & 0x7FFFFFFFu); s->mt[i] = s->mt[(i + 397) % 624] ^ y >> 1 ^ (y & 1 ? 0x9908B0DFu : 0); }
        s->at = 0;
    }
    u32 y = s->mt[s->at++];
    y ^= y >> 11; y ^= y << 7 & 0x9D2C5680u; y ^= y << 15 & 0xEFC60000u;
    return y ^ y >> 18;
}
static u64 mt_bits(struct Std *s, bool wide) { u64 x = mt_next(s); return wide ? x | (u64)mt_next(s) << 32 : x; }
static u64 safe_bits(struct Std *s, bool wide) { u64 x = 0; chance(&x, wide ? 8 : 4); return x; }
static i64 rand_in(struct Std *s, i64 min, i64 max, u64 (*bits)(struct Std *, bool)) {
    u64 span = (u64)max - (u64)min;
    bool wide = span > UINT32_MAX;
    u64 most = wide ? UINT64_MAX : UINT32_MAX, x = bits(s, wide);
    if (span == most) return (i64)((u64)min + x);
    span++;
    if (!(span & (span - 1))) return (i64)((u64)min + (x & (span - 1)));
    for (u64 limit = most - most % span - 1; x > limit; ) x = bits(s, wide);
    return (i64)((u64)min + x % span);
}
STD(mt_srand) { if (v->t == T_NULL) { u32 seed; chance(&seed, 4); mt_seed(std_of(th), seed); } else mt_seed(std_of(th), (u32)v->i); return NIL; }
STD(mt_rand) {
    if (v->t == T_NULL && v[1].t == T_NULL) return INT(mt_next(std_of(th)) >> 1);
    if (v[1].t == T_NULL || v->t == T_NULL) RAISE("ArgumentCountError", "() expects exactly 2 arguments, 1 given");
    if (v[1].i < v->i) RAISE("ValueError", "(): Argument #2 ($max) must be greater than or equal to argument #1 ($min)");
    return INT(rand_in(std_of(th), v->i, v[1].i, mt_bits));
}
STD(rand) {
    if (v->t == T_NULL && v[1].t == T_NULL) return INT(mt_next(std_of(th)) >> 1);
    if (v[1].t == T_NULL || v->t == T_NULL) RAISE("ArgumentCountError", "() expects exactly 2 arguments, 1 given");
    return INT(v[1].i < v->i ? rand_in(std_of(th), v[1].i, v->i, mt_bits) : rand_in(std_of(th), v->i, v[1].i, mt_bits));
}
STD(mt_getrandmax) { return INT(2147483647); }
STD(random_int) {
    if (v->i > v[1].i) RAISE("ValueError", "(): Argument #1 ($min) must be less than or equal to argument #2 ($max)");
    return INT(rand_in(NULL, v->i, v[1].i, safe_bits));
}
STD(random_bytes) {
    if (v->i < 1) RAISE("ValueError", "(): Argument #1 ($length) must be greater than 0");
    Str *s = str_new(th, NULL, (size_t)v->i);
    chance(s->s, s->len);
    return STR(s);
}
STD(lcg_value) { u64 x; chance(&x, 8); return FLT((double)(x >> 11) / 9007199254740992.0); }

// ------------------------------------------------------------------------------- types and text

STD(gettype) { static const char *const t[] = {"NULL", "boolean", "integer", "double", "", "string", "array", "object", "object"}; return str_lit(th, t[v->t]); }
STD(get_debug_type) { return str_lit(th, v->t == T_FN ? "Closure" : v->t == T_MEM ? v->m->type->name : type_names[v->t]); }
STD(is_object) { return BOOL(v->t == T_MEM || v->t == T_FN); }
STD(is_int) { return BOOL(v->t == T_INT); }
STD(is_float) { return BOOL(v->t == T_FLT); }
STD(is_string) { return BOOL(v->t == T_STR); }
STD(is_bool) { return BOOL(v->t == T_BOOL); }
STD(is_array) { return BOOL(v->t == T_ARR); }
STD(is_null) { return BOOL(v->t == T_NULL); }
STD(is_scalar) { return BOOL(v->t && v->t <= T_STR); }
STD(is_numeric) { Value x; return BOOL(v->t == T_INT || v->t == T_FLT || (v->t == T_STR && str_num(v->s, &x) == 2)); }
STD(is_callable) { return BOOL(v->t == T_FN || (v->t == T_STR && fn_called(th, v->s->s))); }
STD(function_exists) { return BOOL(fn_called(th, v->s->s) != NULL); }
STD(boolval) { return BOOL(truth(v)); }
STD(floatval) { Value x; return v->t == T_ARR ? FLT(v->a->count != 0) : to_num(v, &x) || (v->t == T_STR && str_num(v->s, &x)) ? FLT(dbl(x)) : FLT(0); }
STD(strval) { return STR(to_str(th, v)); }
static i64 int_of(Value *v) { // (int)$x
    Value x = INT(0);
    if (v->t == T_ARR) return v->a->count != 0;
    if (v->t == T_STR ? !str_num(v->s, &x) : !to_num(v, &x)) return 0;
    if (x.t == T_INT) return x.i;
    if (v->t == T_STR && isfinite(x.d)) return x.d >= 9223372036854775808.0 ? INT64_MAX : x.d < -9223372036854775808.0 ? INT64_MIN : (i64)x.d;
    if (!isfinite(x.d)) return 0;
    if (x.d >= -9223372036854775808.0 && x.d < 9223372036854775808.0) return (i64)x.d;
    double m = fmod(x.d, 18446744073709551616.0);
    return (i64)(m < 0 ? -(u64)-m : (u64)m);
}
STD(intval) {
    i64 base = v[1].i;
    if (v->t != T_STR || base == 10) return INT(int_of(v));
    const char *s = v->s->s;
    while (is_space(*s)) s++;
    bool minus = *s == '-';
    s += minus || *s == '+';
    u8 k = *s == '0' ? low((u8)s[1]) : 0;
    if (k == 'x' && (base == 16 || !base)) s += 2, base = 16;
    else if (k == 'b' && (base == 2 || !base)) s += 2, base = 2;
    else if (k == 'o' && (base == 8 || !base)) s += 2, base = 8;
    else if (!base) base = *s == '0' ? 8 : 10;
    if (base < 2 || base > 36) return INT(0);
    i64 r = 0;
    for (;; s++) {
        u8 c = low((u8)*s);
        int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'z' ? c - 'a' + 10 : 99;
        if (d >= base) break;
        if (__builtin_mul_overflow(r, base, &r) || __builtin_sub_overflow(r, d, &r)) return INT(minus ? INT64_MIN : INT64_MAX);
    }
    return INT(minus ? r : r == INT64_MIN ? INT64_MAX : -r);
}

static const char *seek(const char *h, size_t hn, const char *n, size_t nn) { // the first n in h, or NULL
    if (!nn) return h;
    for (const char *end = h + hn; (size_t)(end - h) >= nn; h++) {
        if (!(h = memchr(h, *n, (size_t)(end - h) - nn + 1))) return NULL;
        if (!memcmp(h, n, nn)) return h;
    }
    return NULL;
}
static const char *seek_last(const char *h, size_t hn, const char *n, size_t nn) {
    if (nn > hn) return NULL;
    for (const char *p = h + hn - nn; p >= h; p--) if (!memcmp(p, n, nn)) return p;
    return NULL;
}
static void mask_of(Str *s, bool *m) { // a..z is a range
    memset(m, 0, 256);
    for (u32 i = 0; i < s->len; i++) {
        u8 c = (u8)s->s[i];
        if (i + 3 < s->len && s->s[i + 1] == '.' && s->s[i + 2] == '.' && (u8)s->s[i + 3] >= c) { for (u32 k = c; k <= (u8)s->s[i + 3]; k++) m[k] = true; i += 3; }
        else m[c] = true;
    }
}
static Value trimmed(Th *th, Value *v, int sides) {
    bool m[256];
    mask_of(v[1].s, m);
    const char *a = v->s->s, *b = a + v->s->len;
    if (sides & 1) while (a < b && m[(u8)*a]) a++;
    if (sides & 2) while (b > a && m[(u8)b[-1]]) b--;
    return b - a == v->s->len ? copy(*v) : TXT(a, (size_t)(b - a));
}
STD(trim) { return trimmed(th, v, 3); }
STD(ltrim) { return trimmed(th, v, 1); }
STD(rtrim) { return trimmed(th, v, 2); }
STD(strlen) { return INT(v->s->len); }
STD(strtolower) { return STR(str_lower(th, v->s)); }
STD(strtoupper) { Str *s = str_new(th, v->s->s, v->s->len); for (u32 i = 0; i < s->len; i++) s->s[i] = (char)up((u8)s->s[i]); return STR(s); }
STD(ucfirst) { Str *s = str_new(th, v->s->s, v->s->len); *s->s = (char)up((u8)*s->s); return STR(s); }
STD(lcfirst) { Str *s = str_new(th, v->s->s, v->s->len); *s->s = (char)low((u8)*s->s); return STR(s); }
STD(ucwords) {
    bool m[256];
    mask_of(v[1].s, m);
    Str *s = str_new(th, v->s->s, v->s->len);
    for (u32 i = 0; i < s->len; i++) if (!i || m[(u8)s->s[i - 1]]) s->s[i] = (char)up((u8)s->s[i]);
    return STR(s);
}
static bool piece(u32 len, i64 from, Value *length, u32 *at, u32 *size) { // the piece that substr() and the others talk about. False: it begins after the end
    bool in = from <= (i64)len;
    i64 a = from > (i64)len ? len : from < 0 ? (from < -(i64)len ? 0 : len + from) : from, left = len - a, n = length->t == T_NULL ? left : length->i;
    n = n < 0 ? (n < -left ? 0 : left + n) : n > left ? left : n;
    *at = (u32)a; *size = (u32)n;
    return in;
}
STD(substr) { u32 a, k; piece(v->s->len, v[1].i, v + 2, &a, &k); return k == v->s->len ? copy(*v) : TXT(v->s->s + a, k); }
STD(str_repeat) {
    if (v[1].i < 0) RAISE("ValueError", "(): Argument #2 ($times) must be greater than or equal to 0");
    if (v->s->len && v[1].i > (i64)(UINT32_MAX / 2) / v->s->len) RAISE("Error", "(): the text would be too long");
    Str *s = str_new(th, NULL, (size_t)v[1].i * v->s->len);
    if (v->s->len == 1) memset(s->s, *v->s->s, s->len); else for (i64 i = 0; i < v[1].i; i++) memcpy(s->s + i * v->s->len, v->s->s, v->s->len);
    return STR(s);
}
STD(strrev) { u32 k = v->s->len; Str *s = str_new(th, NULL, k); for (u32 i = 0; i < k; i++) s->s[i] = v->s->s[k - 1 - i]; return STR(s); }
static Str *padded(Th *th, const char *t, u32 len, u32 chars, i64 want, Str *pad, u32 (*step)(const char *, const char *), i64 side) {
    i64 all = want - chars, left = side == 0 ? all : side == 2 ? all / 2 : 0;
    Str *s = str_new(th, "", 0);
    for (int half = 0; half < 2; half++) {
        const char *p = pad->s, *end = p + pad->len;
        for (i64 i = half ? all - left : left; i > 0; i--) { if (p == end) p = pad->s; u32 k = step ? step(p, end) : 1; s = str_add(th, s, p, k); p += k; }
        if (!half) s = str_add(th, s, t, len);
    }
    return s;
}
STD(str_pad) {
    if (v[1].i > INT32_MAX) RAISE("Error", "() would give a text that is too long");
    if (v[1].i < 0 || v[1].i <= v->s->len) return copy(*v);
    if (!v[2].s->len) RAISE("ValueError", "(): Argument #3 ($pad_string) must not be empty");
    if (v[3].i < 0 || v[3].i > 2) RAISE("ValueError", "(): Argument #4 ($pad_type) must be STR_PAD_LEFT, STR_PAD_RIGHT, or STR_PAD_BOTH");
    return STR(padded(th, v->s->s, v->s->len, v->s->len, v[1].i, v[2].s, NULL, v[3].i));
}

// ---- where something is
static Value index_of(Th *th, Value *v, bool fold, bool last) {
    i64 len = v->s->len, from = v[2].i, k = v[1].s->len;
    if (from > len || from < -len) RAISE("ValueError", "(): Argument #3 ($offset) must be contained in argument #1 ($haystack)");
    Str *h = fold ? str_lower(th, v->s) : v->s, *x = fold ? str_lower(th, v[1].s) : v[1].s;
    i64 a = from >= 0 ? from : last ? 0 : len + from, b = last && from < 0 && -from >= k ? len + from + k : len;
    const char *p = (last ? seek_last : seek)(h->s + a, (size_t)(b - a), x->s, x->len);
    Value r = p ? INT(p - h->s) : NO;
    if (fold) { drop(th, STR(h)); drop(th, STR(x)); }
    return r;
}
STD(strpos) { return index_of(th, v, false, false); }
STD(stripos) { return index_of(th, v, true, false); }
STD(strrpos) { return index_of(th, v, false, true); }
STD(strripos) { return index_of(th, v, true, true); }
static Value around(Th *th, Value *v, Value at) { return at.t != T_INT ? at : v[2].i ? TXT(v->s->s, (size_t)at.i) : TXT(v->s->s + at.i, v->s->len - (size_t)at.i); }
STD(strstr) { return around(th, v, index_of(th, (Value[]){v[0], v[1], INT(0)}, false, false)); }
STD(stristr) { return around(th, v, index_of(th, (Value[]){v[0], v[1], INT(0)}, true, false)); }
STD(strrchr) { const char *p = seek_last(v->s->s, v->s->len, v[1].s->s, 1); return around(th, v, p ? INT(p - v->s->s) : NO); }
STD(str_contains) { return BOOL(seek(v->s->s, v->s->len, v[1].s->s, v[1].s->len) != NULL); }
STD(str_starts_with) { return BOOL(v->s->len >= v[1].s->len && !memcmp(v->s->s, v[1].s->s, v[1].s->len)); }
STD(str_ends_with) { return BOOL(v->s->len >= v[1].s->len && !memcmp(v->s->s + v->s->len - v[1].s->len, v[1].s->s, v[1].s->len)); }
STD(substr_count) {
    i64 len = v->s->len, from = v[2].i < 0 ? v[2].i + len : v[2].i, size = v[3].t == T_NULL ? len - from : v[3].i < 0 ? v[3].i + len - from : v[3].i, k = 0;
    if (!v[1].s->len) RAISE("ValueError", "(): Argument #2 ($needle) must not be empty");
    if (from < 0 || from > len) RAISE("ValueError", "(): Argument #3 ($offset) must be contained in argument #1 ($haystack)");
    if (size < 0 || size > len - from) RAISE("ValueError", "(): Argument #4 ($length) must be contained in argument #1 ($haystack)");
    for (const char *p = v->s->s + from, *end = p + size; (p = seek(p, (size_t)(end - p), v[1].s->s, v[1].s->len)); p += v[1].s->len) k++;
    return INT(k);
}
static Value spans(Value *v, bool in) {
    bool m[256] = {0};
    for (u32 i = 0; i < v[1].s->len; i++) m[(u8)v[1].s->s[i]] = true;
    u32 a, k, i = 0;
    piece(v->s->len, v[2].i, v + 3, &a, &k);
    while (i < k && m[(u8)v->s->s[a + i]] == in) i++;
    return INT(i);
}
STD(strspn) { return spans(v, true); }
STD(strcspn) { return spans(v, false); }
STD(strpbrk) {
    if (!v[1].s->len) RAISE("ValueError", "(): Argument #2 ($characters) must be a non-empty string");
    for (u32 i = 0; i < v->s->len; i++) if (memchr(v[1].s->s, v->s->s[i], v[1].s->len)) return TXT(v->s->s + i, v->s->len - i);
    return NO;
}

// ---- comparisons
static int sign(i64 d) { return (d > 0) - (d < 0); }
static int cmp_text(const char *a, size_t an, const char *b, size_t bn, bool fold) {
    size_t n = an < bn ? an : bn;
    for (size_t i = 0; i < n; i++) { int d = fold ? low((u8)a[i]) - low((u8)b[i]) : sign((u8)a[i] - (u8)b[i]); if (d) return d; }
    return sign((i64)an - (i64)bn);
}
static int cmp_natural(const char *x, u32 n, const char *y, u32 m, bool fold) { // numbers inside the text count as numbers
    const u8 *a = (const u8 *)x, *b = (const u8 *)y, *ae = a + n, *be = b + m;
    if (!n || !m) return sign((i64)n - (i64)m);
    #define NUM(p, end) ((p) < (end) && is_digit((char)*(p)))
    while (*a == '0' && NUM(a + 1, ae)) a++;
    while (*b == '0' && NUM(b + 1, be)) b++;
    for (;;) {
        while (is_space((char)*a)) a++;
        while (is_space((char)*b)) b++;
        if (NUM(a, ae) && NUM(b, be)) {
            bool fraction = *a == '0' || *b == '0';
            int d = 0;
            for (; NUM(a, ae) && NUM(b, be); a++, b++) if (!d) { d = sign(*a - *b); if (d && fraction) return d; }
            if (NUM(a, ae)) return 1;
            if (NUM(b, be)) return -1;
            if (d) return d;
            if (a == ae || b == be) return (b == be) - (a == ae);
        }
        int d = fold ? up(*a) - up(*b) : *a - *b;
        if (d) return sign(d);
        a++; b++;
        if (a >= ae || b >= be) return (b >= be) - (a >= ae);
    }
}
#define FIRST_N(s) ((s)->len < (u64)v[2].i ? (s)->len : (size_t)v[2].i)
STD(strcmp) { return INT(cmp_text(v->s->s, v->s->len, v[1].s->s, v[1].s->len, false)); }
STD(strcasecmp) { return INT(cmp_text(v->s->s, v->s->len, v[1].s->s, v[1].s->len, true)); }
static Value cmp_first(Th *th, Value *v, bool fold) {
    if (v[2].i < 0) RAISE("ValueError", "(): Argument #3 ($length) must be greater than or equal to 0");
    return INT(cmp_text(v->s->s, FIRST_N(v->s), v[1].s->s, FIRST_N(v[1].s), fold));
}
STD(strncmp) { return cmp_first(th, v, false); }
STD(strncasecmp) { return cmp_first(th, v, true); }
STD(strnatcmp) { return INT(cmp_natural(v->s->s, v->s->len, v[1].s->s, v[1].s->len, false)); }
STD(strnatcasecmp) { return INT(cmp_natural(v->s->s, v->s->len, v[1].s->s, v[1].s->len, true)); }
STD(substr_compare) {
    i64 len = v->s->len, from = v[2].i < 0 ? (v[2].i + len < 0 ? 0 : v[2].i + len) : v[2].i;
    if (v[3].t == T_INT && !v[3].i) return INT(0);
    if (v[3].t == T_INT && v[3].i < 0) RAISE("ValueError", "(): Argument #4 ($length) must be greater than or equal to 0");
    if (from > len) RAISE("ValueError", "(): Argument #3 ($offset) must be contained in argument #1 ($haystack)");
    i64 a = len - from, b = v[1].s->len, k = v[3].t == T_INT ? v[3].i : (a > b ? a : b);
    return INT(cmp_text(v->s->s + from, (size_t)(a < k ? a : k), v[1].s->s, (size_t)(b < k ? b : k), v[4].i));
}
static size_t alike(const char *a, size_t an, const char *b, size_t bn) {
    size_t max = 0, at = 0, bt = 0, times = 0;
    for (size_t i = 0; i < an; i++) for (size_t j = 0; j < bn; j++) {
        size_t k = 0;
        while (i + k < an && j + k < bn && a[i + k] == b[j + k]) k++;
        if (k > max) { max = k; at = i; bt = j; times++; }
    }
    if (!max) return 0;
    return max + (at && bt && times > 1 ? alike(a, at, b, bt) : 0) + (at + max < an && bt + max < bn ? alike(a + at + max, an - at - max, b + bt + max, bn - bt - max) : 0);
}
STD(similar_text) {
    size_t all = (size_t)v->s->len + v[1].s->len, k = alike(v->s->s, v->s->len, v[1].s->s, v[1].s->len);
    set(th, v + 2, FLT(all ? (double)k * 2 * 100 / (double)all : 0));
    return INT((i64)k);
}
STD(levenshtein) {
    i64 a = v->s->len, b = v[1].s->len, ins = v[2].i, rep = v[3].i, del = v[4].i;
    if (!a) return INT(b * ins);
    if (!b) return INT(a * del);
    i64 *row = mem(th, NULL, (size_t)(b + 1) * 2 * sizeof *row), *next = row + b + 1;
    for (i64 j = 0; j <= b; j++) row[j] = j * ins;
    i64 *p = row, *q = next;
    for (i64 i = 0; i < a; i++) {
        q[0] = p[0] + del;
        for (i64 j = 0; j < b; j++) {
            i64 c = p[j] + (v->s->s[i] == v[1].s->s[j] ? 0 : rep);
            if (p[j + 1] + del < c) c = p[j + 1] + del;
            if (q[j] + ins < c) c = q[j] + ins;
            q[j + 1] = c;
        }
        i64 *t = p; p = q; q = t;
    }
    i64 r = p[b];
    unmem(th, row);
    return INT(r);
}
STD(soundex) {
    static const char code[] = "01230120022455012623010202"; // of each letter; 0: a vowel
    char b[5] = "0000", last = 0;
    u32 k = 0;
    for (u32 i = 0; i < v->s->len && k < 4; i++) {
        u8 c = up((u8)v->s->s[i]);
        if (c < 'A' || c > 'Z') continue;
        char d = code[c - 'A'];
        if (!k) { b[k++] = (char)c; last = d; }
        else if (c != 'H' && c != 'W') { if (d != last && d != '0') b[k++] = d; last = d; } // h and w do not separate
    }
    return TXT(b, 4);
}

// ---- pieces
STD(explode) {
    Str *sep = v->s, *s = v[1].s;
    i64 limit = v[2].i ? v[2].i : 1;
    if (!sep->len) RAISE("ValueError", "(): Argument #1 ($separator) must not be empty, use str_split() to split a string into characters");
    Arr *a = arr_new(th);
    if (!s->len) { if (limit >= 0) arr_push(th, a, copy(v[1])); return ARR(a); }
    const char *p = s->s, *end = p + s->len, *q;
    while ((limit < 0 || a->count + 1 < limit) && (q = seek(p, (size_t)(end - p), sep->s, sep->len))) { arr_push(th, a, TXT(p, (size_t)(q - p))); p = q + sep->len; }
    arr_push(th, a, TXT(p, (size_t)(end - p)));
    while (limit < 0 && limit++ && a->count) arr_del(th, a, --a->next, NULL);
    return ARR(a);
}
STD(implode) {
    Value *a = v + 1, *sep = v;
    if (v->t == T_ARR && a->t == T_NULL) { a = v; sep = NULL; }
    else if (v->t == T_ARR) RAISE("TypeError", "(): Argument #1 ($separator) must be of type string, array given");
    else if (a->t == T_NULL) RAISE("TypeError", "(): If argument #1 ($separator) is of type string, argument #2 ($array) must be of type array, null given");
    Str *s = str_new(th, "", 0);
    bool first = true;
    EACH(a->a, i, x) { if (!first && sep) s = str_add(th, s, sep->s->s, sep->s->len); s = str_text(th, s, x); first = false; }
    return STR(s);
}
STD(str_split) {
    if (v[1].i < 1) RAISE("ValueError", "(): Argument #2 ($length) must be greater than 0");
    Arr *a = arr_new(th);
    for (u32 i = 0, k; i < v->s->len; i += k) { k = v->s->len - i; if (k > v[1].i) k = (u32)v[1].i; arr_push(th, a, TXT(v->s->s + i, k)); }
    return ARR(a);
}
STD(chunk_split) {
    if (v[1].i < 1) RAISE("ValueError", "(): Argument #2 ($length) must be greater than 0");
    Str *s = str_new(th, "", 0);
    for (u32 i = 0, k; i < v->s->len; i += k) { k = v->s->len - i; if (k > v[1].i) k = (u32)v[1].i; s = str_add(th, str_add(th, s, v->s->s + i, k), v[2].s->s, v[2].s->len); }
    return STR(v->s->len ? s : str_add(th, s, v[2].s->s, v[2].s->len));
}
STD(wordwrap) {
    Str *t = v->s, *br = v[2].s;
    i64 width = v[1].i, start = 0, space = 0, i = 0;
    if (!t->len) return TXT("", 0);
    if (!br->len) RAISE("ValueError", "(): Argument #3 ($break) must not be empty");
    if (!width && v[3].i) RAISE("ValueError", "(): Argument #4 ($cut_long_words) cannot be true when argument #2 ($width) is 0");
    Str *s = str_new(th, "", 0);
    #define UPTO(to) s = str_add(th, s, t->s + start, (size_t)((to) - start))
    for (; i < t->len; i++) {
        if (t->s[i] == *br->s && (br->len == 1 || i + br->len < t->len) && !memcmp(t->s + i, br->s, br->len)) { UPTO(i + br->len); i += br->len - 1; start = space = i + 1; }
        else if (t->s[i] == ' ') { if (i - start >= width) { UPTO(i); s = str_add(th, s, br->s, br->len); start = i + 1; } space = i; }
        else if (i - start >= width && v[3].i && start >= space) { UPTO(i); s = str_add(th, s, br->s, br->len); start = space = i; }
        else if (i - start >= width && start < space) { UPTO(space); s = str_add(th, s, br->s, br->len); start = space = space + 1; }
    }
    UPTO(i);
    return STR(s);
}
STD(str_word_count) {
    if (v[1].i < 0 || v[1].i > 2) RAISE("ValueError", "(): Argument #2 ($format) must be a valid format value");
    bool m[256] = {0};
    if (v[2].t == T_STR) mask_of(v[2].s, m);
    for (int c = 'a'; c <= 'z'; c++) m[c] = m[c - 32] = true;
    m['\''] = m['-'] = true;
    const char *b = v->s->s, *p = b, *end = p + v->s->len;
    if (p < end && ((*p == '\'' && !(v[2].t == T_STR && strchr(v[2].s->s, '\''))) || (*p == '-' && !(v[2].t == T_STR && strchr(v[2].s->s, '-'))))) p++;
    if (end > p && end[-1] == '-' && !(v[2].t == T_STR && strchr(v[2].s->s, '-'))) end--;
    Arr *a = arr_new(th);
    i64 k = 0;
    for (const char *s; p < end; p++) {
        for (s = p; p < end && m[(u8)*p]; ) p++;
        if (p == s) continue;
        k++;
        if (v[1].i) set(th, arr_slot(th, a, v[1].i == 1 ? a->next : s - b, NULL), TXT(s, (size_t)(p - s)));
    }
    if (v[1].i) return ARR(a);
    drop(th, ARR(a));
    return INT(k);
}
STD(count_chars) {
    i64 k[256] = {0};
    if (v[1].i < 0 || v[1].i > 4) RAISE("ValueError", "(): Argument #2 ($mode) must be between 0 and 4 (inclusive)");
    for (u32 i = 0; i < v->s->len; i++) k[(u8)v->s->s[i]]++;
    Arr *a = arr_new(th); Str *s = str_new(th, "", 0);
    for (int i = 0; i < 256; i++) {
        char c = (char)i;
        if (v[1].i == 0 || (v[1].i == 1 && k[i]) || (v[1].i == 2 && !k[i])) set(th, arr_slot(th, a, i, NULL), INT(k[i]));
        if ((v[1].i == 3 && k[i]) || (v[1].i == 4 && !k[i])) s = str_add(th, s, &c, 1);
    }
    if (v[1].i < 3) { drop(th, STR(s)); return ARR(a); }
    drop(th, ARR(a));
    return STR(s);
}

// ---- replacements
static Str *replaced(Th *th, Str *in, Str *from, Str *to, bool fold, i64 *times) { // new reference
    if (!from->len || from->len > in->len) { rc_up(&in->rc); return in; }
    Str *h = fold ? str_lower(th, in) : in, *x = fold ? str_lower(th, from) : from, *s = NULL;
    const char *p = h->s, *end = p + h->len, *q;
    for (; (q = seek(p, (size_t)(end - p), x->s, x->len)); p = q + x->len, ++*times) {
        if (!s) s = str_new(th, "", 0);
        s = str_add(th, str_add(th, s, in->s + (p - h->s), (size_t)(q - p)), to->s, to->len);
    }
    if (s) s = str_add(th, s, in->s + (p - h->s), (size_t)(end - p)); else rc_up(&in->rc), s = in;
    if (fold) { drop(th, STR(h)); drop(th, STR(x)); }
    return s;
}
static Value replace_in(Th *th, Value *v, Value *in, bool fold, i64 *times) {
    Str *s = to_str(th, in);
    Value one = v[0], none = TXT("", 0);
    Arr *with = v[1].t == T_ARR ? v[1].a : NULL;
    u32 at = 0;
    for (u32 i = 0, k = v->t == T_ARR ? v->a->n : 1; i < k; i++) {
        Value *from = v->t == T_ARR ? val_at(v->a, i) : &one, *to = with ? &none : v + 1;
        if (from->t == T_UNDEF) continue;
        if (with) { while (at < with->n && val_at(with, at)->t == T_UNDEF) at++; if (at < with->n) to = val_at(with, at++); }
        Str *f = to_str(th, from), *t = to_str(th, to), *r = replaced(th, s, f, t, fold, times);
        drop(th, STR(f)); drop(th, STR(t)); drop(th, STR(s));
        s = r;
    }
    drop(th, none);
    return STR(s);
}
static Value replace_all(Th *th, Value *v, bool fold) {
    i64 times = 0;
    if (v->t == T_STR && v[1].t == T_ARR) RAISE("TypeError", "(): Argument #2 ($replace) must be of type string when argument #1 ($search) is a string");
    Value r;
    if (v[2].t == T_ARR) { r = ARR(arr_new(th)); EACH(v[2].a, i, x) { Str *s; i64 k = key_of(v[2].a, i, &s); set(th, arr_slot(th, r.a, k, s), replace_in(th, v, x, fold, &times)); } }
    else r = replace_in(th, v, v + 2, fold, &times);
    set(th, v + 3, INT(times));
    return r;
}
STD(str_replace) { return replace_all(th, v, false); }
STD(str_ireplace) { return replace_all(th, v, true); }
STD(substr_replace) {
    if (v->t == T_STR) for (int i = 2; i < 4; i++) if (v[i].t == T_ARR) RAISE("TypeError", "(): Argument #%d ($%s) cannot be an array when working on a single string", i + 1, i == 2 ? "offset" : "length");
    Value one = v[0], none = TXT("", 0);
    Arr *r = arr_new(th);
    u32 at[4] = {0};
    for (u32 i = 0, k = v->t == T_ARR ? v->a->n : 1; i < k; i++) {
        Value *in = v->t == T_ARR ? val_at(v->a, i) : &one, *w[4];
        if (in->t == T_UNDEF) continue;
        for (int j = 1; j < 4; j++) { // the next of each array, or what stands for all
            w[j] = v + j;
            if (v[j].t != T_ARR) continue;
            Arr *a = v[j].a;
            while (at[j] < a->n && val_at(a, at[j])->t == T_UNDEF) at[j]++;
            w[j] = at[j] < a->n ? val_at(a, at[j]++) : NULL;
        }
        Str *s = to_str(th, in), *t = to_str(th, w[1] ? w[1] : &none), *to;
        Value size = !w[3] || (w[3]->t == T_NULL && w[3] == v + 3) ? NIL : INT(int_of(w[3]));
        u32 a, len;
        piece(s->len, w[2] ? int_of(w[2]) : 0, &size, &a, &len);
        to = str_add(th, str_add(th, str_new(th, s->s, a), t->s, t->len), s->s + a + len, s->len - a - len);
        drop(th, STR(s)); drop(th, STR(t));
        Str *key = NULL; i64 n = 0;
        if (v->t == T_ARR) n = key_of(v->a, i, &key);
        set(th, arr_slot(th, r, n, key), STR(to));
    }
    drop(th, none);
    if (v->t == T_ARR) return ARR(r);
    Value s = copy(*arr_at(r, 0, NULL));
    drop(th, ARR(r));
    return s;
}
typedef struct { Str *from, *to; } Pair;
static int longer(const void *a, const void *b) { u32 x = ((const Pair *)a)->from->len, y = ((const Pair *)b)->from->len; return (x < y) - (x > y); }
STD(strtr) {
    if (v[2].t == T_NULL && v[1].t != T_ARR) RAISE("TypeError", "(): Argument #2 ($from) must be of type array, string given");
    if (v[2].t != T_NULL && v[1].t == T_ARR) RAISE("TypeError", "(): Argument #2 ($from) must be of type string, array given");
    if (v[1].t == T_STR) {
        u32 k = v[1].s->len < v[2].s->len ? v[1].s->len : v[2].s->len;
        char m[256];
        for (int i = 0; i < 256; i++) m[i] = (char)i;
        for (u32 i = 0; i < k; i++) m[(u8)v[1].s->s[i]] = v[2].s->s[i];
        Str *s = str_new(th, v->s->s, v->s->len);
        for (u32 i = 0; i < s->len; i++) s->s[i] = m[(u8)s->s[i]];
        return STR(s);
    }
    Pair *p = mem(th, NULL, (v[1].a->count + 1) * sizeof *p);
    u32 k = 0;
    bool first[256] = {0};
    EACH(v[1].a, i, x) {
        Value key = key_at(v[1].a, i);
        Str *from = to_str(th, &key);
        if (!from->len) { drop(th, STR(from)); continue; }
        first[(u8)*from->s] = true;
        p[k++] = (Pair){from, to_str(th, x)};
    }
    qsort(p, k, sizeof *p, longer);
    Str *s = str_new(th, "", 0);
    u32 done = 0, i = 0;
    while (i < v->s->len) {
        u32 j = 0;
        if (first[(u8)v->s->s[i]]) while (j < k && (p[j].from->len > v->s->len - i || memcmp(v->s->s + i, p[j].from->s, p[j].from->len))) j++; else j = k;
        if (j == k) { i++; continue; }
        s = str_add(th, str_add(th, s, v->s->s + done, i - done), p[j].to->s, p[j].to->len);
        done = i += p[j].from->len;
    }
    s = str_add(th, s, v->s->s + done, i - done);
    for (u32 j = 0; j < k; j++) { drop(th, STR(p[j].from)); drop(th, STR(p[j].to)); }
    unmem(th, p);
    return STR(s);
}
STD(nl2br) {
    Str *s = str_new(th, "", 0);
    const char *t = v->s->s, *tag = v[1].i ? "<br />" : "<br>";
    for (u32 i = 0; i < v->s->len; i++) {
        bool two = (t[i] == '\r' && t[i + 1] == '\n') || (t[i] == '\n' && t[i + 1] == '\r');
        if (t[i] == '\n' || t[i] == '\r') s = str_puts(th, s, tag);
        s = str_add(th, s, t + i, 1 + two);
        i += two;
    }
    return STR(s);
}
STD(addslashes) {
    Str *s = str_new(th, "", 0);
    for (u32 i = 0; i < v->s->len; i++) { char c = v->s->s[i]; if (!c) s = str_add(th, s, "\\0", 2); else { if (c == '\'' || c == '"' || c == '\\') s = str_add(th, s, "\\", 1); s = str_add(th, s, &c, 1); } }
    return STR(s);
}
STD(stripslashes) {
    Str *s = str_new(th, "", 0);
    for (u32 i = 0; i < v->s->len; i++) { char c = v->s->s[i]; if (c == '\\') { if (++i >= v->s->len) break; c = v->s->s[i] == '0' ? 0 : v->s->s[i]; } s = str_add(th, s, &c, 1); }
    return STR(s);
}
STD(quotemeta) {
    Str *s = str_new(th, "", 0);
    for (u32 i = 0; i < v->s->len; i++) { if (v->s->s[i] && strchr(".\\+*?[^]$()", v->s->s[i])) s = str_add(th, s, "\\", 1); s = str_add(th, s, v->s->s + i, 1); }
    return STR(s);
}

// ---- UTF-8: the length of the character at p, 0 if that is not one
static u32 utf8(const char *p, const char *end, u32 *code) {
    const u8 *s = (const u8 *)p;
    size_t left = (size_t)(end - p);
    #define MORE(i) ((s[i] & 0xC0) == 0x80)
    if (*s < 0x80) { *code = *s; return 1; }
    if (*s >= 0xC2 && *s < 0xE0 && left > 1 && MORE(1)) { *code = (s[0] & 31u) << 6 | (s[1] & 63); return 2; }
    if (*s >= 0xE0 && *s < 0xF0 && left > 2 && MORE(1) && MORE(2)) { *code = (s[0] & 15u) << 12 | (s[1] & 63u) << 6 | (s[2] & 63); return *code < 0x800 || (*code >= 0xD800 && *code < 0xE000) ? 0 : 3; }
    if (*s >= 0xF0 && *s < 0xF5 && left > 3 && MORE(1) && MORE(2) && MORE(3)) { *code = (s[0] & 7u) << 18 | (s[1] & 63u) << 12 | (s[2] & 63u) << 6 | (s[3] & 63); return *code < 0x10000 || *code > 0x10FFFF ? 0 : 4; }
    return 0;
}
static u32 utf8_bad(const char *p, const char *end) { // the bytes of a wrong character
    u8 c = (u8)*p;
    u32 k = 1, want = c >= 0xC2 && c < 0xE0 ? 2 : c >= 0xE0 && c < 0xF0 ? 3 : c >= 0xF0 && c < 0xF5 ? 4 : 1;
    while (k < want && p + k < end) { c = (u8)p[k]; if (c < 0x80 || (c >= 0xC2 && c < 0xF5)) break; k++; }
    return k;
}
static u32 utf8_put(char *b, u32 c) {
    if (c < 0x80) { b[0] = (char)c; return 1; }
    if (c < 0x800) { b[0] = (char)(0xC0 | c >> 6); b[1] = (char)(0x80 | (c & 63)); return 2; }
    if (c < 0x10000) { b[0] = (char)(0xE0 | c >> 12); b[1] = (char)(0x80 | (c >> 6 & 63)); b[2] = (char)(0x80 | (c & 63)); return 3; }
    b[0] = (char)(0xF0 | c >> 18); b[1] = (char)(0x80 | (c >> 12 & 63)); b[2] = (char)(0x80 | (c >> 6 & 63)); b[3] = (char)(0x80 | (c & 63));
    return 4;
}
static u32 char_len(const char *p, const char *end) { u32 c, k = utf8(p, end, &c); return k ? k : 1; } // a wrong byte is a character by itself
static u32 chars(Str *s) { u32 k = 0; for (const char *p = s->s, *end = p + s->len; p < end; p += char_len(p, end)) k++; return k; }
static u32 char_at(Str *s, u32 k) { const char *p = s->s, *end = p + s->len; while (k-- && p < end) p += char_len(p, end); return (u32)(p - s->s); } // where the k-th begins
STD(mb_strlen) { return INT(chars(v->s)); }
STD(mb_check_encoding) { u32 c, k; for (const char *p = v->s->s, *end = p + v->s->len; p < end; p += k) if (!(k = utf8(p, end, &c))) return NO; return YES; }
STD(mb_substr) { u32 a, k; piece(chars(v->s), v[1].i, v + 2, &a, &k); a = char_at(v->s, a); const char *p = v->s->s + a, *q = p, *end = v->s->s + v->s->len; while (k--) q += char_len(q, end); return TXT(p, (size_t)(q - p)); }
STD(mb_str_split) {
    if (v[1].i < 1) RAISE("ValueError", "(): Argument #2 ($length) must be greater than 0");
    Arr *a = arr_new(th);
    for (const char *p = v->s->s, *end = p + v->s->len, *q; p < end; p = q) { q = p; for (i64 i = 0; i < v[1].i && q < end; i++) q += char_len(q, end); arr_push(th, a, TXT(p, (size_t)(q - p))); }
    return ARR(a);
}
STD(mb_strpos) {
    i64 len = chars(v->s), from = v[2].i < 0 ? v[2].i + len : v[2].i;
    if (from < 0 || from > len) RAISE("ValueError", "(): Argument #3 ($offset) must be contained in argument #1 ($haystack)");
    u32 a = char_at(v->s, (u32)from);
    const char *q = seek(v->s->s + a, v->s->len - a, v[1].s->s, v[1].s->len), *p = v->s->s + a, *end = v->s->s + v->s->len;
    if (!q) return NO;
    for (; p < q; from++) p += char_len(p, end);
    return INT(from);
}
STD(mb_str_pad) {
    if (v[1].i > INT32_MAX) RAISE("Error", "() would give a text that is too long");
    u32 k = chars(v->s);
    if (!v[2].s->len) RAISE("ValueError", "(): Argument #3 ($pad_string) must not be empty");
    if (v[3].i < 0 || v[3].i > 2) RAISE("ValueError", "(): Argument #4 ($pad_type) must be STR_PAD_LEFT, STR_PAD_RIGHT, or STR_PAD_BOTH");
    return v[1].i <= k ? copy(*v) : STR(padded(th, v->s->s, v->s->len, k, v[1].i, v[2].s, char_len, v[3].i));
}

// ---- other alphabets
STD(chr) { char c = (char)(v->i & 255); return TXT(&c, 1); }
STD(ord) { return INT((u8)*v->s->s); }
static Value hex(Th *th, const void *p, size_t len) { Str *s = str_new(th, NULL, len * 2); for (size_t i = 0; i < len; i++) { u8 c = ((const u8 *)p)[i]; s->s[i * 2] = "0123456789abcdef"[c >> 4]; s->s[i * 2 + 1] = "0123456789abcdef"[c & 15]; } return STR(s); }
static int digit16(char c) { c = (char)low((u8)c); return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1; }
STD(bin2hex) { return hex(th, v->s->s, v->s->len); }
STD(hex2bin) {
    if (v->s->len & 1) return NO;
    Str *s = str_new(th, NULL, v->s->len / 2);
    for (u32 i = 0; i < s->len; i++) { int a = digit16(v->s->s[i * 2]), b = digit16(v->s->s[i * 2 + 1]); if (a < 0 || b < 0) { drop(th, STR(s)); return NO; } s->s[i] = (char)(a << 4 | b); }
    return STR(s);
}
static const char b64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
STD(base64_encode) {
    const u8 *p = (const u8 *)v->s->s;
    u32 len = v->s->len, i = 0;
    Str *s = str_new(th, NULL, ((size_t)len + 2) / 3 * 4);
    for (char *q = s->s; i < len; i += 3, q += 4) {
        u32 x = (u32)p[i] << 16 | (i + 1 < len ? (u32)p[i + 1] << 8 : 0) | (i + 2 < len ? p[i + 2] : 0);
        q[0] = b64[x >> 18]; q[1] = b64[x >> 12 & 63]; q[2] = i + 1 < len ? b64[x >> 6 & 63] : '='; q[3] = i + 2 < len ? b64[x & 63] : '=';
    }
    return STR(s);
}
STD(base64_decode) {
    Str *s = str_new(th, "", 0);
    u32 x = 0, k = 0, pad = 0;
    for (u32 i = 0; i < v->s->len; i++) {
        char c = v->s->s[i];
        if (c == '=') { pad++; continue; }
        const char *at = c ? strchr(b64, c) : NULL;
        if (!at) { if (v[1].i && !strchr(" \t\r\n", c)) { drop(th, STR(s)); return NO; } continue; }
        if (pad && v[1].i) { drop(th, STR(s)); return NO; }
        x = x << 6 | (u32)(at - b64);
        if (++k % 4) { char o = (char)(x >> (8 - k % 4 * 2)); if (k % 4 > 1) s = str_add(th, s, &o, 1); } else { char o = (char)x; s = str_add(th, s, &o, 1); }
    }
    if (v[1].i && (k % 4 == 1 || (pad && (pad > 2 || (k + pad) % 4)))) { drop(th, STR(s)); return NO; }
    return STR(s);
}
static Str *url_add(Th *th, Str *s, const char *t, size_t len, bool raw) {
    for (size_t i = 0; i < len; i++) {
        u8 c = (u8)t[i];
        char b[4] = {'%', "0123456789ABCDEF"[c >> 4], "0123456789ABCDEF"[c & 15]};
        bool plain = is_digit((char)c) || (low(c) >= 'a' && low(c) <= 'z') || c == '-' || c == '_' || c == '.' || (raw && c == '~');
        s = plain ? str_add(th, s, t + i, 1) : c == ' ' && !raw ? str_add(th, s, "+", 1) : str_add(th, s, b, 3);
    }
    return s;
}
static Str *url_plain(Th *th, const char *t, size_t len, bool raw) {
    Str *s = str_new(th, NULL, len);
    char *to = s->s;
    for (size_t i = 0; i < len; i++) {
        char c = t[i];
        if (c == '%' && i + 2 < len && digit16(t[i + 1]) >= 0 && digit16(t[i + 2]) >= 0) { c = (char)(digit16(t[i + 1]) << 4 | digit16(t[i + 2])); i += 2; }
        else if (c == '+' && !raw) c = ' ';
        *to++ = c;
    }
    *to = 0;
    s->len = (u32)(to - s->s);
    return s;
}
STD(urlencode) { return STR(url_add(th, str_new(th, "", 0), v->s->s, v->s->len, false)); }
STD(rawurlencode) { return STR(url_add(th, str_new(th, "", 0), v->s->s, v->s->len, true)); }
STD(urldecode) { return STR(url_plain(th, v->s->s, v->s->len, false)); }
STD(rawurldecode) { return STR(url_plain(th, v->s->s, v->s->len, true)); }
static Str *query(Th *th, Str *s, Arr *a, Str *up, Value *v) {
    Str *sep = v[2].t == T_STR ? v[2].s : NULL;
    bool raw = v[3].i == 2;
    EACH(a, i, x) {
        Value k = key_at(a, i);
        if (x->t == T_NULL || x->t == T_FN) continue;
        Str *name = up ? str_add(th, str_new(th, up->s, up->len), "%5B", 3) : k.t == T_INT ? str_add(th, str_new(th, "", 0), v[1].s->s, v[1].s->len) : str_new(th, "", 0);
        char b[40]; u32 len; const char *t = text(&k, b, &len);
        name = url_add(th, name, t, len, raw);
        if (up) name = str_add(th, name, "%5D", 3);
        if (x->t == T_ARR) s = query(th, s, x->a, name, v);
        else {
            if (s->len) s = sep ? str_add(th, s, sep->s, sep->len) : str_add(th, s, "&", 1);
            s = str_add(th, str_add(th, s, name->s, name->len), "=", 1);
            t = text(x, b, &len);
            s = x->t == T_BOOL ? str_add(th, s, x->i ? "1" : "0", 1) : url_add(th, s, t, len, raw);
        }
        drop(th, STR(name));
    }
    return s;
}
STD(http_build_query) { return STR(query(th, str_new(th, "", 0), v->a, NULL, v)); }
static void form_put(Th *th, Value *form, Str *name, Value x) { // name: a[b][], as in a form. It takes both
    char *s = name->s;
    while (*s == ' ') s++;
    char *b = strchr(s, '[');
    if (b == s) b = NULL;
    if (b && !strchr(b, ']')) { *b = '_'; b = NULL; }
    size_t len = b ? (size_t)(b - s) : strlen(s);
    for (size_t i = 0; i < len; i++) if (s[i] == '.' || s[i] == ' ') s[i] = '_';
    Value *at = form;
    for (bool more = len > 0; more; ) {
        Arr *a = at->t == T_ARR || at->t == T_NULL ? writable(th, at) : (set(th, at, ARR(arr_new(th))), at->a);
        Value key = TXT(s, len);
        i64 i; Str *ks;
        if (len || s == name->s) { key_norm(&key, &i, &ks); at = arr_slot(th, a, i, ks); } else at = arr_slot(th, a, a->next, NULL);
        drop(th, key);
        char *close = b && *b == '[' ? strchr(b, ']') : NULL;
        if ((more = close != NULL)) { s = b + 1; len = (size_t)(close - s); b = close + 1; }
    }
    if (len || at != form) set(th, at, x); else drop(th, x);
    drop(th, STR(name));
}
STD(parse_str) { // a[b][]=1&c=2
    set(th, v + 1, ARR(arr_new(th)));
    const char *p = v->s->s, *end = p + v->s->len, *e;
    for (; p < end; p = e + 1) {
        if (!(e = memchr(p, '&', (size_t)(end - p)))) e = end;
        const char *eq = memchr(p, '=', (size_t)(e - p));
        if (e == p || eq == p) continue;
        form_put(th, v + 1, url_plain(th, p, (size_t)((eq ? eq : e) - p), false), eq ? STR(url_plain(th, eq + 1, (size_t)(e - eq - 1), false)) : TXT("", 0));
    }
    return NIL;
}
STD(parse_url) {
    static const char *const names[] = {"scheme", "host", "port", "user", "pass", "path", "query", "fragment"};
    const char *s = v->s->s, *end = s + v->s->len, *p = s, *q, *part_at[8] = {0};
    size_t len[8] = {0};
    i64 port = -1;
    #define PART(i, from, to) (part_at[i] = (from), len[i] = (size_t)((to) - (from)))
    while (p < end && ((low((u8)*p) >= 'a' && low((u8)*p) <= 'z') || is_digit(*p) || strchr("+-.", *p))) p++;
    bool host = false;
    if (p > s && p < end && *p == ':') {
        const char *d = p + 1;
        while (d < end && is_digit(*d)) d++;
        if (p + 2 < end && p[1] == '/' && p[2] == '/') { PART(0, s, p); s = p + 3; host = true; if (s < end && *s == '/' && len[0] == 4 && !cmp_text(part_at[0], 4, "file", 4, true)) host = false; }
        else if (d > p + 1 && d - p < 7 && (d == end || *d == '/')) { host = true; } // name:port
        else { PART(0, s, p); s = p + 1; }
    } else if (end - s > 1 && s[0] == '/' && s[1] == '/') { s += 2; host = true; }
    if (host) {
        for (p = s; p < end && !strchr("/?#", *p); ) p++;
        if ((q = seek_last(s, (size_t)(p - s), "@", 1))) {
            const char *c = memchr(s, ':', (size_t)(q - s));
            PART(3, s, c ? c : q);
            if (c) PART(4, c + 1, q);
            s = q + 1;
        }
        const char *c = s < p && *s == '[' && p[-1] == ']' ? NULL : seek_last(s, (size_t)(p - s), ":", 1);
        if (c) {
            port = 0;
            for (q = c + 1; q < p; q++) { if (!is_digit(*q)) break; port = port * 10 + *q - '0'; if (port > 65535) return NO; }
            if (c + 1 == p) port = -1; else if (q == c + 1) return NO;
        }
        PART(1, s, c ? c : p);
        if (!len[1]) return NO;
        s = p;
    }
    if ((q = memchr(s, '#', (size_t)(end - s)))) { PART(7, q + 1, end); end = q; }
    if ((q = memchr(s, '?', (size_t)(end - s)))) { PART(6, q + 1, end); end = q; }
    if (s < end || (!host && !part_at[0] && !part_at[6] && !part_at[7])) PART(5, s, end);
    Arr *a = arr_new(th);
    Value one = NIL;
    for (int i = 0; i < 8; i++) {
        if (i == 2 ? port < 0 : !part_at[i]) continue;
        Str *t = i == 2 ? NULL : str_new(th, part_at[i], len[i]);
        for (u32 k = 0; t && k < t->len; k++) if ((u8)t->s[k] < 32 || t->s[k] == 127) t->s[k] = '_';
        Value x = t ? STR(t) : INT(port);
        if (v[1].i == i) one = copy(x);
        arr_put(th, a, names[i], x);
    }
    if (v[1].i < 0) return ARR(a);
    drop(th, ARR(a));
    if (v[1].i > 7) RAISE("ValueError", "(): Argument #2 ($component) must be a valid URL component identifier, %lld given", (long long)v[1].i);
    return one;
}
enum { ENT_COMPAT_ = 2, ENT_SINGLE = 1, ENT_IGNORE_ = 4, ENT_SUBSTITUTE_ = 8, ENT_HTML5_ = 48 };
STD(htmlspecialchars) {
    i64 f = v[1].i;
    Str *s = str_new(th, "", 0);
    for (const char *p = v->s->s, *end = p + v->s->len; p < end; ) {
        u32 c, k = utf8(p, end, &c);
        if (!k) {
            if (f & ENT_SUBSTITUTE_) s = str_add(th, s, "\xEF\xBF\xBD", 3); else if (!(f & ENT_IGNORE_)) { drop(th, STR(s)); return TXT("", 0); }
            p += utf8_bad(p, end);
            continue;
        }
        const char *e = c == '<' ? "&lt;" : c == '>' ? "&gt;" : c == '&' ? "&amp;" : c == '"' && f & ENT_COMPAT_ ? "&quot;" : c == '\'' && f & ENT_SINGLE ? (f & ENT_HTML5_ ? "&apos;" : "&#039;") : NULL;
        if (c == '&' && !v[3].i) { // is it already the start of an entity?
            const char *q = p + 1;
            bool number = q < end && *q == '#';
            q += number;
            const char *from = q;
            while (q < end && (is_digit(*q) || (low((u8)*q) >= 'a' && low((u8)*q) <= 'z'))) q++;
            if (q > from && q < end && *q == ';') e = NULL;
        }
        s = e ? str_puts(th, s, e) : str_add(th, s, p, k);
        p += k;
    }
    return STR(s);
}
STD(htmlspecialchars_decode) {
    static const struct { const char *from; char to; int need; } all[] = {{"&lt;", '<', 0}, {"&gt;", '>', 0}, {"&quot;", '"', ENT_COMPAT_}, {"&#039;", '\'', ENT_SINGLE}, {"&#39;", '\'', ENT_SINGLE}, {"&#x27;", '\'', ENT_SINGLE}, {"&amp;", '&', 0}};
    Str *s = str_new(th, "", 0);
    for (u32 i = 0; i < v->s->len; ) {
        u32 k = 0;
        if (v->s->s[i] == '&') while (k < 7 && ((all[k].need & v[1].i) != all[k].need || strncmp(v->s->s + i, all[k].from, strlen(all[k].from)))) k++; else k = 7;
        s = str_add(th, s, k < 7 ? &all[k].to : v->s->s + i, 1);
        i += k < 7 ? (u32)strlen(all[k].from) : 1;
    }
    return STR(s);
}

// ---- hashes
typedef struct { u32 h[8]; u32 k; void (*step)(u32 *h, const u8 *p); } Digest;
#define ROL(x, n) ((x) << (n) | (x) >> (32 - (n)))
static u32 be32(const u8 *p) { return (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3]; }
static void md5_step(u32 *h, const u8 *p) {
    static const u8 r[] = {7, 12, 17, 22, 5, 9, 14, 20, 4, 11, 16, 23, 6, 10, 15, 21};
    static _Thread_local u32 k[64];
    if (!k[63]) for (int i = 0; i < 64; i++) k[i] = (u32)(i64)(fabs(sin(i + 1)) * 4294967296.0);
    u32 w[16], a = h[0], b = h[1], c = h[2], d = h[3];
    memcpy(w, p, 64);
    for (u32 i = 0; i < 64; i++) {
        u32 f = i < 16 ? (b & c) | (~b & d) : i < 32 ? (d & b) | (~d & c) : i < 48 ? b ^ c ^ d : c ^ (b | ~d), g = i < 16 ? i : i < 32 ? (5 * i + 1) & 15 : i < 48 ? (3 * i + 5) & 15 : 7 * i & 15;
        f += a + k[i] + w[g];
        a = d; d = c; c = b; b += ROL(f, r[i / 16 * 4 + i % 4]);
    }
    h[0] += a; h[1] += b; h[2] += c; h[3] += d;
}
static void sha1_step(u32 *h, const u8 *p) {
    u32 w[80], a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
    for (int i = 0; i < 80; i++) w[i] = i < 16 ? be32(p + i * 4) : ROL(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
    for (int i = 0; i < 80; i++) {
        u32 f = i < 20 ? ((b & c) | (~b & d)) + 0x5A827999 : i < 40 ? (b ^ c ^ d) + 0x6ED9EBA1 : i < 60 ? ((b & c) | (b & d) | (c & d)) + 0x8F1BBCDC : (b ^ c ^ d) + 0xCA62C1D6;
        f += ROL(a, 5) + e + w[i];
        e = d; d = c; c = ROL(b, 30); b = a; a = f;
    }
    h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e;
}
static void sha256_step(u32 *h, const u8 *p) {
    static _Thread_local u32 k[64];
    if (!k[63]) for (u32 i = 2, j = 0; j < 64; i++) { bool prime = true; for (u32 q = 2; q * q <= i; q++) prime &= i % q != 0; if (prime) { double c = cbrt(i); k[j++] = (u32)((c - floor(c)) * 4294967296.0); } }
    u32 w[64], s[8];
    memcpy(s, h, 32);
    #define ROR(x, n) ROL(x, 32 - (n))
    for (int i = 0; i < 64; i++) w[i] = i < 16 ? be32(p + i * 4) : (ROR(w[i - 2], 17) ^ ROR(w[i - 2], 19) ^ w[i - 2] >> 10) + w[i - 7] + (ROR(w[i - 15], 7) ^ ROR(w[i - 15], 18) ^ w[i - 15] >> 3) + w[i - 16];
    for (int i = 0; i < 64; i++) {
        u32 t = s[7] + (ROR(s[4], 6) ^ ROR(s[4], 11) ^ ROR(s[4], 25)) + ((s[4] & s[5]) ^ (~s[4] & s[6])) + k[i] + w[i], u = (ROR(s[0], 2) ^ ROR(s[0], 13) ^ ROR(s[0], 22)) + ((s[0] & s[1]) ^ (s[0] & s[2]) ^ (s[1] & s[2]));
        memmove(s + 1, s, 28); s[4] += t; s[0] = t + u;
    }
    for (int i = 0; i < 8; i++) h[i] += s[i];
}
static void digest(Digest *d, const u8 *p, size_t len, bool big, u8 *out) { // k words, in the order of its bytes
    u8 last[128] = {0};
    size_t i = 0, left;
    for (; len - i >= 64; i += 64) d->step(d->h, p + i);
    left = len - i;
    memcpy(last, p + i, left);
    last[left] = 0x80;
    size_t end = left < 56 ? 64 : 128;
    for (int k = 0; k < 8; k++) last[big ? end - 1 - (size_t)k : end - 8 + (size_t)k] = (u8)((u64)len * 8 >> (8 * k));
    for (size_t k = 0; k < end; k += 64) d->step(d->h, last + k);
    for (u32 k = 0; k < d->k * 4; k++) out[k] = (u8)(d->h[k / 4] >> (big ? 24 - k % 4 * 8 : k % 4 * 8));
}
static u32 crc(Str *s) { u32 c = ~0u; for (u32 i = 0; i < s->len; i++) { c ^= (u8)s->s[i]; for (int k = 0; k < 8; k++) c = c >> 1 ^ (c & 1 ? 0xEDB88320u : 0); } return ~c; }
static Value hashed(Th *th, const char *name, Str *s, bool raw) {
    Digest d = !strcmp(name, "md5") ? (Digest){{0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476}, 4, md5_step} : !strcmp(name, "sha1") ? (Digest){{0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0}, 5, sha1_step}
        : (Digest){{0x6A09E667, 0xBB67AE85, 0x3C6EF372, 0xA54FF53A, 0x510E527F, 0x9B05688C, 0x1F83D9AB, 0x5BE0CD19}, 8, sha256_step};
    u8 out[32];
    if (!strcmp(name, "crc32b")) { u32 c = crc(s); for (int i = 0; i < 4; i++) out[i] = (u8)(c >> (24 - 8 * i)); d.k = 1; }
    else digest(&d, (const u8 *)s->s, s->len, d.step != md5_step, out);
    return raw ? TXT((char *)out, d.k * 4) : hex(th, out, d.k * 4);
}
STD(md5) { return hashed(th, "md5", v->s, v[1].i); }
STD(sha1) { return hashed(th, "sha1", v->s, v[1].i); }
STD(crc32) { return INT(crc(v->s)); }
STD(hash) {
    Str *a = str_lower(th, v->s);
    bool ok = !strcmp(a->s, "md5") || !strcmp(a->s, "sha1") || !strcmp(a->s, "sha256") || !strcmp(a->s, "crc32b");
    Value r = ok ? hashed(th, a->s, v[1].s, v[2].i) : NIL;
    drop(th, STR(a));
    if (!ok) RAISE("ValueError", "(): Argument #1 ($algo) must be a valid hashing algorithm");
    return r;
}
STD(uniqid) {
    struct timespec t; timespec_get(&t, TIME_UTC);
    char b[60];
    Str *s = str_new(th, v->s->s, v->s->len);
    s = str_add(th, s, b, (size_t)snprintf(b, sizeof b, "%08llx%05lx", (long long)t.tv_sec, (long)(t.tv_nsec / 1000)));
    if (v[1].i) { u32 x; chance(&x, 4); s = str_add(th, s, b, (size_t)snprintf(b, sizeof b, "%.8f", x / 4294967296.0 * 10)); }
    return STR(s);
}
STD(str_shuffle) {
    Str *s = str_new(th, v->s->s, v->s->len);
    for (i64 left = (i64)s->len - 1; left > 0; left--) { i64 k = rand_in(std_of(th), 0, left, mt_bits); char c = s->s[left]; s->s[left] = s->s[k]; s->s[k] = c; }
    return STR(s);
}
static bool every(Value *v, const char *set, bool alpha, bool upper, bool lower) {
    if (v->t != T_STR || !v->s->len) return false;
    for (u32 i = 0; i < v->s->len; i++) { u8 c = (u8)v->s->s[i]; if (!((c && strchr(set, c)) || ((alpha || upper) && c >= 'A' && c <= 'Z') || ((alpha || lower) && c >= 'a' && c <= 'z'))) return false; }
    return true;
}
static bool between(Value *v, u8 a, u8 b, const char *extra, int not_alnum) {
    if (v->t != T_STR || !v->s->len) return false;
    for (u32 i = 0; i < v->s->len; i++) { u8 c = (u8)v->s->s[i]; if (!((c >= a && c <= b) || (c && strchr(extra, c))) || (not_alnum && (is_digit((char)c) || (low(c) >= 'a' && low(c) <= 'z')))) return false; }
    return true;
}
static Value *one_char(Th *th, Value *v) { // a small integer is a character
    if (v->t == T_INT) { char c = (char)v->i; set(th, v, v->i >= -128 && v->i < 256 ? TXT(&c, 1) : STR(to_str(th, v))); }
    return v;
}
STD(ctype_digit) { return BOOL(every(one_char(th, v), "0123456789", 0, 0, 0)); }
STD(ctype_alpha) { return BOOL(every(one_char(th, v), "", 1, 0, 0)); }
STD(ctype_alnum) { return BOOL(every(one_char(th, v), "0123456789", 1, 0, 0)); }
STD(ctype_upper) { return BOOL(every(one_char(th, v), "", 0, 1, 0)); }
STD(ctype_lower) { return BOOL(every(one_char(th, v), "", 0, 0, 1)); }
STD(ctype_space) { return BOOL(every(one_char(th, v), " \t\n\r\v\f", 0, 0, 0)); }
STD(ctype_xdigit) { return BOOL(every(one_char(th, v), "0123456789abcdefABCDEF", 0, 0, 0)); }
STD(ctype_punct) { return BOOL(between(one_char(th, v), 33, 126, "", 1)); }
STD(ctype_print) { return BOOL(between(one_char(th, v), 32, 126, "", 0)); }
STD(ctype_graph) { return BOOL(between(one_char(th, v), 33, 126, "", 0)); }
STD(ctype_cntrl) { return BOOL(between(one_char(th, v), 0, 31, "\x7F", 0)); }
STD(str_getcsv) {
    for (int i = 1; i < 4; i++) if (v[i].s->len != 1 && !(i == 3 && !v[i].s->len)) RAISE("ValueError", "(): Argument #%d ($%s) must be %s", i + 1, i == 1 ? "separator" : i == 2 ? "enclosure" : "escape", i == 3 ? "empty or a single character" : "a single character");
    char sep = *v[1].s->s, q = *v[2].s->s, esc = v[3].s->len ? *v[3].s->s : 0;
    const char *p = v->s->s, *end = p + v->s->len;
    Arr *a = arr_new(th);
    if (p == end) { arr_push(th, a, NIL); return ARR(a); }
    for (;; p++) {
        const char *s = p;
        while (s < end && is_space(*s) && *s != sep) s++;
        Str *t = str_new(th, "", 0);
        if (s < end && *s == q) {
            for (p = s + 1; p < end; p++) {
                if (esc && esc != q && *p == esc && p + 1 < end) { t = str_add(th, t, p++, 2); continue; }
                if (*p == q) { if (p + 1 < end && p[1] == q) p++; else { p++; break; } }
                t = str_add(th, t, p, 1);
            }
            for (s = p; p < end && *p != sep; ) p++;
        } else for (s = p; p < end && *p != sep; ) p++;
        const char *to = p;
        if (p == end) while (to > s && (to[-1] == '\n' || to[-1] == '\r')) to--;
        t = str_add(th, t, s, (size_t)(to - s));
        arr_push(th, a, STR(t));
        if (p >= end) return ARR(a);
    }
}

// ---- sprintf
static u32 shortest(double x, int digits, char e, char *b) { // as %g, but 1.0e+25 and not 1e+25
    char t[64];
    snprintf(t, sizeof t, "%.*e", digits - 1, x);
    char *at = strchr(t, 'e');
    int ex = atoi(at + 1);
    if (ex >= -4 && ex < digits) return (u32)snprintf(b, 64, "%.*g", digits, x);
    while (at[-1] == '0') at--;
    if (at[-1] == '.') at--;
    *at = 0;
    return (u32)snprintf(b, 64, "%s%s%c%+d", t, strchr(t, '.') ? "" : ".0", e, ex);
}
static Str *aligned(Th *th, Str *s, const char *t, size_t len, i64 width, char pad, bool left, bool sign) { // sign: goes before the zeros
    i64 more = width - (i64)len;
    if (!left && more > 0) { if (sign && pad == '0' && len) { s = str_add(th, s, t++, 1); len--; } s = str_fill(th, s, pad, more); }
    s = str_add(th, s, t, len);
    return left ? str_fill(th, s, pad, more) : s;
}
static Value formatted(Th *th, Str *f, u32 n, Value *v) {
    Str *s = str_new(th, "", 0);
    u32 next = 0;
    #define BAD(...) do { drop(th, STR(s)); RAISE(__VA_ARGS__); } while (0)
    for (const char *p = f->s, *end = p + f->len; p < end; p++) {
        if (*p != '%') { const char *q = memchr(p, '%', (size_t)(end - p)); if (!q) q = end; s = str_add(th, s, p, (size_t)(q - p)); p = q - 1; continue; }
        if (p[1] == '%') { s = str_add(th, s, p++, 1); continue; }
        i64 at = -1, width = 0, digits = -1;
        char pad = ' ', *q;
        bool left = false, plus = false;
        p++;
        if (is_digit(*p)) { i64 k = strtoll(p, &q, 10); if (*q == '$') { if (k < 1) BAD("ValueError", "Argument number specifier must be greater than zero and less than 2147483647"); at = k - 1; p = q + 1; } }
        for (;; p++) { if (*p == '-') left = true; else if (*p == '+') plus = true; else if (*p == ' ' || *p == '0') pad = *p; else if (*p == '\'' && p + 1 < end) pad = *++p; else break; }
        for (int i = 0; i < 2; i++) { // the width, then . and the precision
            i64 *to = i ? &digits : &width;
            if (i) { if (*p != '.') break; p++; *to = 0; }
            if (*p == '*') {
                if (next >= n) BAD("ArgumentCountError", "%u arguments are required, %u given", next + 2, n + 1);
                if (v[next].t != T_INT) BAD("ValueError", "%s must be an integer", i ? "Precision" : "Width");
                *to = v[next++].i; p++;
            } else if (is_digit(*p)) { *to = strtoll(p, &q, 10); p = q; }
            if (*to < (i ? -1 : 0) || *to > INT32_MAX) BAD("ValueError", "%s must be %s", i ? "Precision" : "Width", i ? "greater than zero and less than 2147483647" : "greater than zero and less than 2147483647");
        }
        if (*p == 'l') p++;
        if (p >= end) BAD("ValueError", "Missing format specifier at end of string");
        if (*p == '%') { s = str_add(th, s, p, 1); continue; }
        if (!strchr("bcdeEfFgGhHosuxX", *p)) BAD("ValueError", "Unknown format specifier \"%c\"", *p);
        if (at < 0) at = next++;
        if (at >= n) { u32 need = (u32)at + 2; for (const char *r = p + 1; r < end && next == at + 1; r++) if (*r == '%') { if (r[1] == '%') r++; else if (!is_digit(r[1]) || !strchr(r, '$')) need++; } BAD("ArgumentCountError", "%u arguments are required, %u given", need, n + 1); }
        Value *x = v + at;
        char b[1200]; u32 len = 0;
        double d;
        switch (*p) {
        case 's': { char tb[40]; const char *t = text(x, tb, &len); if (digits >= 0 && len > digits) len = (u32)digits; s = aligned(th, s, t, len, width, pad, left, false); break; }
        case 'c': b[0] = (char)int_of(x); s = str_add(th, s, b, 1); break;
        case 'd': {
            i64 i = int_of(x);
            len = (u32)snprintf(b, sizeof b, plus ? "%+lld" : "%lld", (long long)i);
            s = aligned(th, s, b, len, width, left && pad == '0' ? ' ' : pad, left, i < 0 || plus);
            break;
        }
        case 'u': len = (u32)snprintf(b, sizeof b, "%llu", (unsigned long long)int_of(x)); s = aligned(th, s, b, len, width, left && pad == '0' ? ' ' : pad, left, false); break;
        case 'b': case 'o': case 'x': case 'X': {
            Value t = to_base(th, (u64)int_of(x), *p == 'b' ? 2 : *p == 'o' ? 8 : 16);
            if (*p == 'X') for (u32 i = 0; i < t.s->len; i++) t.s->s[i] = (char)up((u8)t.s->s[i]);
            s = aligned(th, s, t.s->s, t.s->len, width, pad, left, false);
            drop(th, t);
            break;
        }
        default:
            d = f_floatval(th, 1, x).d;
            if (isnan(d) || isinf(d)) { s = str_puts(th, s, isnan(d) ? "NaN" : d < 0 ? "-INF" : plus ? "+INF" : "INF"); break; }
            if (digits < 0) digits = digits == -1 && strchr("gGhH", *p) && p[-1] == '*' ? 17 : 6;
            if (digits > 500) digits = 500;
            if (plus && d >= 0) b[len++] = '+';
            if (strchr("gGhH", *p)) len += shortest(d, digits ? (digits > 40 ? 40 : (int)digits) : 1, *p == 'g' || *p == 'h' ? 'e' : 'E', b + len);
            else if (*p == 'e' || *p == 'E') { len += (u32)snprintf(b + len, sizeof b - len, "%.*e", (int)digits, d); char *e = strchr(b, 'e'); len = (u32)(e - b) + (u32)snprintf(e, 10, "%c%+d", *p, atoi(e + 1)); }
            else len += (u32)snprintf(b + len, sizeof b - len, "%.*f", (int)digits, d);
            s = aligned(th, s, b, len, width, pad, left, d < 0 || plus);
        }
    }
    return STR(s);
}
static Value formatted_list(Th *th, Value *v) {
    Arr *a = v[1].a;
    Value *list = mem(th, NULL, (a->count + 1) * sizeof *list), r;
    u32 k = 0;
    EACH(a, i, x) list[k++] = *x;
    r = formatted(th, v->s, k, list);
    unmem(th, list);
    if (th->failed && error_is(&r, "ArgumentCountError")) { drop(th, r); return error_new(th, "ValueError", "The arguments array must contain %u items, %u given", k + 1, k); }
    return r;
}
static Value printed(Th *th, Value s) { if (th->failed) return s; Value len = INT(s.s->len); echo(th, s.s); return len; }
STD(sprintf) { return formatted(th, v->s, (u32)n - 1, v + 1); }
STD(printf) { return printed(th, formatted(th, v->s, (u32)n - 1, v + 1)); }
STD(vsprintf) { return formatted_list(th, v); }
STD(vprintf) { return printed(th, formatted_list(th, v)); }

// ------------------------------------------------------------------------- values seen as text

STD(print) { ph_echo(th, v); return INT(1); }
STD(ob_start) { th->out = out_new(th, th->out); return YES; }
static Value ob(Th *th, bool text, bool show, bool end) { // what is in the buffer: given, sent to the one outside, closed
    Echo *o = th->out;
    if (!o->up) return NO;
    Value s = STR(o->s);
    o->s = str_new(th, "", 0);
    if (end) { th->out = o->up; o->up->rc++; out_drop(th, o); }
    if (show) { Echo *in = th->out; if (!end) th->out = o->up; ph_echo(th, &s); th->out = in; }
    if (text) return s;
    drop(th, s);
    return YES;
}
STD(ob_get_clean) { return ob(th, true, false, true); }
STD(ob_get_flush) { return ob(th, true, true, true); }
STD(ob_end_clean) { return ob(th, false, false, true); }
STD(ob_end_flush) { return ob(th, false, true, true); }
STD(ob_clean) { return ob(th, false, false, false); }
STD(ob_flush) { return ob(th, false, true, false); }
STD(ob_get_contents) { return th->out->up ? TXT(th->out->s->s, th->out->s->len) : NO; }
STD(ob_get_length) { return th->out->up ? INT(th->out->s->len) : NO; }
STD(ob_get_level) { i64 k = 0; for (Echo *o = th->out; o->up; o = o->up) k++; return INT(k); }
#ifdef PH_X
static Value page_flush(Th *th, struct Page *page); // of a server, see stdlibx.c
#else
#define page_flush(th, page) NIL
#endif
STD(flush) { struct Page *page = page_of(th->out); if (page) return page_flush(th, page); finish(th); return NIL; }

static Str *shown(Th *th, Str *s, Value *v, u32 in) { // print_r
    if (v->t == T_MEM && !v->m->type->end) { Value a = ARR(mem_arr(th, v->m)); s = shown(th, s, &a, in); drop(th, a); return s; }
    if (v->t == T_MEM) return str_puts(th, str_puts(th, s, v->m->type->name), " Object\n");
    if (v->t != T_ARR) return str_text(th, s, v);
    s = str_fill(th, str_puts(th, s, "Array\n"), ' ', in);
    s = str_puts(th, s, "(\n");
    EACH(v->a, i, x) { Value k = key_at(v->a, i); s = str_puts(th, str_fill(th, s, ' ', in + 4), "["); s = str_puts(th, str_text(th, s, &k), "] => "); s = str_puts(th, shown(th, s, x, in + 8), "\n"); }
    return str_puts(th, str_fill(th, s, ' ', in), ")\n");
}
STD(print_r) { Str *s = shown(th, str_new(th, "", 0), v, 0); if (v[1].i) return STR(s); echo(th, s); return YES; }
static Str *dumped(Th *th, Str *s, Value *v, u32 in) { // var_dump
    char b[80];
    if (v->t == T_MEM && !v->m->type->end) { Value a = ARR(mem_arr(th, v->m)); s = dumped(th, s, &a, in); drop(th, a); return s; }
    s = str_fill(th, s, ' ', in);
    if (v->t == T_MEM) return str_puts(th, str_puts(th, str_puts(th, s, "object("), v->m->type->name), ")\n");
    if (v->t == T_ARR) {
        s = str_add(th, s, b, (size_t)snprintf(b, sizeof b, "array(%u) {\n", v->a->count));
        EACH(v->a, i, x) {
            Value k = key_at(v->a, i);
            s = str_puts(th, str_fill(th, s, ' ', in + 2), k.t == T_STR ? "[\"" : "[");
            s = str_puts(th, str_text(th, s, &k), k.t == T_STR ? "\"]=>\n" : "]=>\n");
            s = dumped(th, s, x, in + 2);
        }
        return str_puts(th, str_fill(th, s, ' ', in), "}\n");
    }
    if (v->t == T_NULL) return str_puts(th, s, "NULL\n");
    if (v->t == T_BOOL) return str_puts(th, s, v->i ? "bool(true)\n" : "bool(false)\n");
    if (v->t == T_STR) { s = str_add(th, s, b, (size_t)snprintf(b, sizeof b, "string(%u) \"", v->s->len)); return str_puts(th, str_text(th, s, v), "\"\n"); }
    if (v->t == T_FN) return str_puts(th, str_puts(th, str_puts(th, s, "function("), v->f->fn->name), ")\n");
    return str_puts(th, str_text(th, str_puts(th, s, v->t == T_INT ? "int(" : "float("), v), ")\n");
}
STD(var_dump) { for (int i = 0; i < n; i++) echo(th, dumped(th, str_new(th, "", 0), v + i, 0)); return NIL; }
static Str *source(Th *th, Str *s, Value *v, u32 in) { // var_export: in the syntax of ph
    if (v->t == T_MEM) { Value a = ARR(mem_arr(th, v->m)); s = source(th, s, &a, in); drop(th, a); return s; }
    if (v->t == T_NULL || v->t == T_BOOL) return str_puts(th, s, !v->t ? "null" : v->i ? "true" : "false");
    if (v->t == T_STR) {
        s = str_add(th, s, "'", 1);
        for (u32 i = 0; i < v->s->len; i++) { if (v->s->s[i] == '\'' || v->s->s[i] == '\\') s = str_add(th, s, "\\", 1); s = str_add(th, s, v->s->s + i, 1); }
        return str_add(th, s, "'", 1);
    }
    if (v->t == T_FLT) { u32 at = s->len; s = str_text(th, s, v); return isfinite(v->d) && !strpbrk(s->s + at, ".N") ? str_puts(th, s, ".0") : s; }
    if (v->t != T_ARR) return str_text(th, s, v);
    if (!v->a->count) return str_puts(th, s, "[]");
    s = str_puts(th, s, "[\n");
    bool list = arr_plain(v->a);
    EACH(v->a, i, x) { Value k = key_at(v->a, i); s = str_fill(th, s, ' ', in + 2); if (!list) s = str_puts(th, source(th, s, &k, 0), ": "); s = str_puts(th, source(th, s, x, in + 2), ",\n"); }
    return str_puts(th, str_fill(th, s, ' ', in), "]");
}
STD(var_export) { Str *s = source(th, str_new(th, "", 0), v, 0); if (v[1].i) return STR(s); return echo(th, s); }

// ---- JSON
enum { J_TAG = 1, J_AMP = 2, J_APOS = 4, J_QUOT = 8, J_OBJECT = 16, J_NUMERIC = 32, J_SLASHES = 64, J_PRETTY = 128, J_UNICODE = 256, J_PARTIAL = 512, J_FRACTION = 1024, J_BIGINT = 2, J_IGNORE = 1 << 20, J_SUBSTITUTE = 1 << 21, J_THROW = 1 << 22 };
enum { J_DEPTH = 1, J_STATE = 2, J_CTRL = 3, J_SYNTAX = 4, J_UTF8 = 5, J_INF = 7, J_TYPE = 8, J_UTF16 = 10 };
static const char *json_message(int e) {
    static const char *const m[] = {"No error", "Maximum stack depth exceeded", "State mismatch (invalid or malformed JSON)", "Control character error, possibly incorrectly encoded", "Syntax error", "Malformed UTF-8 characters, possibly incorrectly encoded",
        "Recursion detected", "Inf and NaN cannot be JSON encoded", "Type is not supported", "The decoded property name is invalid", "Single unpaired high surrogate in Unicode escape"};
    return m[e];
}
typedef struct { Th *th; Str *s; i64 flags; int error; i64 depth, in; const char *p, *end; Str *of; } Json; // of: where p is
typedef u8 Bytes __attribute__((ext_vector_type(16)));
typedef bool Bits __attribute__((ext_vector_type(16)));
static u32 json_odd(Str *t, u32 at, u8 also) { // the first byte from at that is not an ASCII character that stays as it is, or the end. A text has always room for 16 bytes more
    for (u32 i = at & ~15u; i < t->len; i += 16) {
        Bytes b;
        memcpy(&b, t->s + i, 16);
        u32 m = __builtin_bit_cast(u16, __builtin_convertvector((b < 32) | (b > 127) | (b == '"') | (b == '\\') | (b == also), Bits));
        if (i < at) m &= ~0u << (at - i);
        if (m) { i += (u32)__builtin_ctz(m); return i < t->len ? i : t->len; }
    }
    return t->len;
}
static void json_puts(Json *j, const char *t) { j->s = str_puts(j->th, j->s, t); }
static void json_line(Json *j) { if (j->flags & J_PRETTY) { json_puts(j, "\n"); j->s = str_fill(j->th, j->s, ' ', j->in * 4); } }
static void json_put(Json *j, Value *v);
static void json_text(Json *j, Str *t, const char *bad) { // bad: what a wrong text becomes
    Value x;
    if (j->flags & J_NUMERIC && str_num(t, &x) == 2 && isfinite(dbl(x))) { json_put(j, &x); return; }
    u32 start = j->s->len;
    bool fast = !(j->flags & (J_TAG | J_AMP | J_APOS));
    json_puts(j, "\"");
    for (const char *p = t->s, *end = p + t->len; p < end; ) {
        if (fast) {
            u32 at = (u32)(p - t->s), to = json_odd(t, at, j->flags & J_SLASHES ? '"' : '/');
            if (to > at) { j->s = str_add(j->th, j->s, p, to - at); p = t->s + to; continue; }
        }
        u32 c, k = utf8(p, end, &c);
        char b[16];
        if (!k) {
            p += utf8_bad(p, end);
            if (j->flags & J_IGNORE) continue;
            if (j->flags & J_SUBSTITUTE) { json_puts(j, j->flags & J_UNICODE ? "\xEF\xBF\xBD" : "\\ufffd"); continue; }
            j->error = J_UTF8;
            j->s->len = start;
            json_puts(j, bad);
            return;
        }
        const char *e = c == '"' ? (j->flags & J_QUOT ? "\\u0022" : "\\\"") : c == '\\' ? "\\\\" : c == '/' && !(j->flags & J_SLASHES) ? "\\/" : c == '\b' ? "\\b" : c == '\f' ? "\\f" : c == '\n' ? "\\n" : c == '\r' ? "\\r" : c == '\t' ? "\\t"
            : c == '<' && j->flags & J_TAG ? "\\u003C" : c == '>' && j->flags & J_TAG ? "\\u003E" : c == '&' && j->flags & J_AMP ? "\\u0026" : c == '\'' && j->flags & J_APOS ? "\\u0027" : NULL;
        if (e) json_puts(j, e);
        else if (c < 32 || (c > 127 && (!(j->flags & J_UNICODE) || ((c == 0x2028 || c == 0x2029) && !(j->flags & 2048))))) {
            if (c > 0xFFFF) snprintf(b, sizeof b, "\\u%04x\\u%04x", 0xD7C0 + (c >> 10), 0xDC00 + (c & 1023)); else snprintf(b, sizeof b, "\\u%04x", c);
            json_puts(j, b);
        } else j->s = str_add(j->th, j->s, p, k);
        p += k;
    }
    json_puts(j, "\"");
}
static void json_put(Json *j, Value *v) {
    if (v->t == T_NULL || v->t == T_BOOL) { json_puts(j, !v->t ? "null" : v->i ? "true" : "false"); return; }
    if (v->t == T_INT) { j->s = str_text(j->th, j->s, v); return; }
    if (v->t == T_FLT) {
        if (!isfinite(v->d)) { j->error = J_INF; json_puts(j, "0"); return; }
        u32 at = j->s->len;
        j->s = str_text(j->th, j->s, v);
        char *e = strchr(j->s->s + at, 'E');
        if (e) *e = 'e';
        if (j->flags & J_FRACTION && !strpbrk(j->s->s + at, ".N")) json_puts(j, ".0");
        return;
    }
    if (v->t == T_STR) { json_text(j, v->s, "null"); return; }
    if (v->t == T_MEM) { Value a = ARR(mem_arr(j->th, v->m)); json_put(j, &a); drop(j->th, a); return; }
    if (v->t != T_ARR) { j->error = J_TYPE; json_puts(j, "null"); return; }
    bool list = !(j->flags & J_OBJECT), first = true;
    i64 at = 0;
    if (list && !arr_plain(v->a)) EACH(v->a, i, x) { Value k = key_at(v->a, i); list &= k.t == T_INT && k.i == at++; }
    if (++j->in > j->depth) j->error = J_DEPTH;
    json_puts(j, list ? "[" : "{");
    EACH(v->a, i, x) {
        if (!first) json_puts(j, ",");
        first = false;
        json_line(j);
        if (!list) {
            Value k = key_at(v->a, i), t = STR(to_str(j->th, &k));
            i64 flags = j->flags;
            j->flags &= ~(i64)J_NUMERIC;
            json_text(j, t.s, "\"\"");
            j->flags = flags;
            json_puts(j, flags & J_PRETTY ? ": " : ":");
            drop(j->th, t);
        }
        json_put(j, x);
        if (j->error && !(j->flags & J_PARTIAL)) break;
    }
    j->in--;
    if (!first) json_line(j);
    json_puts(j, list ? "]" : "}");
}
static Value json_failed(Th *th, Json *j, Value otherwise) {
    if (j->flags & J_THROW) RAISE("JsonException", "%s", json_message(j->error));
    std_of(th)->json = j->error;
    return otherwise;
}
STD(json_encode) {
    Json j = {.th = th, .s = str_new(th, "", 0), .flags = v[1].i, .depth = v[2].i};
    json_put(&j, v);
    if (!(j.flags & J_THROW)) std_of(th)->json = j.error;
    if (!j.error || (j.flags & J_PARTIAL && !(j.flags & J_THROW))) return STR(j.s);
    drop(th, STR(j.s));
    return json_failed(th, &j, NO);
}
static u32 json_hex(Json *j) { u32 c = 0; for (int i = 0; i < 4; i++) { int d = j->p < j->end ? digit16(*j->p) : -1; if (d < 0) { j->error = J_SYNTAX; return 0; } c = c << 4 | (u32)d; j->p++; } return c; }
static Str *json_string(Json *j) { // after the quote
    Str *s = NULL;
    while (!j->error) {
        const char *from = j->p;
        u32 c = 0, k = 1;
        while ((j->p = j->of->s + json_odd(j->of, (u32)(j->p - j->of->s), '"')) < j->end && (u8)*j->p > 127 && (k = utf8(j->p, j->end, &c))) j->p += k;
        s = s ? str_add(j->th, s, from, (size_t)(j->p - from)) : str_new(j->th, from, (size_t)(j->p - from));
        if (j->p >= j->end) { j->error = J_SYNTAX; break; }
        if (!k) {
            if (!(j->flags & (J_IGNORE | J_SUBSTITUTE))) { j->error = J_UTF8; break; }
            j->p++; // one for each byte, here
            if (!(j->flags & J_IGNORE)) s = str_add(j->th, s, "\xEF\xBF\xBD", 3);
            continue;
        }
        if (*j->p == '"') { j->p++; break; }
        if ((u8)*j->p < 32) { j->error = J_CTRL; break; }
        char e = ++j->p < j->end ? *j->p++ : 0, b[4];
        static const char pairs[] = "\"\"\\\\//b\bf\fn\nr\rt\t";
        const char *known = (u8)e >= 32 ? strchr(pairs, e) : NULL;
        if (e == 'u') {
            c = json_hex(j);
            if (c >= 0xD800 && c < 0xDC00) { if (j->end - j->p > 5 && j->p[0] == '\\' && j->p[1] == 'u') { j->p += 2; u32 d = json_hex(j); if (d >= 0xDC00 && d < 0xE000) c = 0x10000 + ((c & 1023) << 10) + (d & 1023); else j->error = J_UTF16; } else j->error = J_UTF16; }
            else if (c >= 0xDC00 && c < 0xE000) j->error = J_UTF16;
            if (!j->error) s = str_add(j->th, s, b, utf8_put(b, c));
        } else if (known) s = str_add(j->th, s, known + 1, 1);
        else j->error = J_SYNTAX;
    }
    return s;
}
static void json_space(Json *j) { while (j->p < j->end && (*j->p == ' ' || *j->p == '\t' || *j->p == '\n' || *j->p == '\r')) j->p++; }
static void json_wrong(Json *j, char other) { // what comes here cannot be here: it says why, as PHP. other: the closing of the other kind, where one can be
    json_space(j);
    char c = j->p < j->end ? *j->p : ' ';
    if (c == '"') { j->p++; drop(j->th, STR(json_string(j))); }
    if (!j->error) j->error = (u8)c < 32 ? J_CTRL : other && c == other ? J_STATE : (u8)c < 128 || utf8(j->p, j->end, &(u32){0}) ? J_SYNTAX : J_UTF8;
}
static Value json_get(Json *j) {
    Th *th = j->th;
    json_space(j);
    const char *p = j->p;
    if (p >= j->end) { j->error = J_SYNTAX; return NIL; }
    if (*p == '"') { j->p++; return STR(json_string(j)); }
    if (*p == '[' || *p == '{') {
        bool list = *p == '[';
        Value a = ARR(arr_new(th));
        if (++j->in > j->depth) { j->error = J_DEPTH; return a; }
        j->p++;
        json_space(j);
        if (j->p < j->end && *j->p == (list ? ']' : '}')) { j->p++; j->in--; return a; }
        if (j->p < j->end && *j->p == (list ? '}' : ']')) { j->error = J_STATE; return a; }
        while (!j->error) {
            Value k = NIL;
            if (!list) {
                json_space(j);
                if (j->p >= j->end || *j->p != '"') { json_wrong(j, 0); break; }
                j->p++;
                k = STR(json_string(j));
                json_space(j);
                if (!j->error) { if (j->p < j->end && *j->p == ':') j->p++; else json_wrong(j, 0); }
            }
            Value x = j->error ? NIL : json_get(j);
            if (list) arr_push(th, a.a, x);
            else { i64 i; Str *s; key_norm(&k, &i, &s); set(th, arr_slot(th, a.a, i, s), x); drop(th, k); }
            json_space(j);
            char c = j->error || j->p >= j->end ? 0 : *j->p;
            j->p += c == ',' || c == (list ? ']' : '}');
            if (j->error || c == (list ? ']' : '}')) break;
            if (c != ',') json_wrong(j, list ? '}' : ']');
        }
        j->in--;
        return a;
    }
    size_t left = (size_t)(j->end - p);
    #define IS(word) (left >= sizeof word - 1 && !cmp_text(p, sizeof word - 1, word, sizeof word - 1, true))
    if (IS("true")) { j->p += 4; return YES; }
    if (IS("false")) { j->p += 5; return NO; }
    if (IS("null")) { j->p += 4; return NIL; }
    const char *q = p + (*p == '-');
    bool whole = true;
    if (*q == '0') q++; else if (is_digit(*q)) while (is_digit(*q)) q++; else { json_wrong(j, 0); return NIL; }
    if (*q == '.' && is_digit(q[1])) { whole = false; for (q++; is_digit(*q); ) q++; }
    if (low((u8)*q) == 'e') { const char *e = q + 1; e += *e == '+' || *e == '-'; if (is_digit(*e)) { whole = false; while (is_digit(*e)) e++; q = e; } }
    j->p = q;
    Value x = NIL;
    num_read(p, q, &x);
    if (whole && x.t == T_FLT && j->flags & J_BIGINT) return TXT(p, (size_t)(q - p));
    return x;
}
static Value json_read(Json *j) { // the whole text
    Value x = json_get(j);
    json_space(j);
    if (!j->error && j->p < j->end) json_wrong(j, 0);
    if (j->error) { drop(j->th, x); x = NIL; }
    return x;
}
STD(json_decode) { // objects are arrays, as everywhere
    if (v[2].i < 1) RAISE("ValueError", "(): Argument #3 ($depth) must be greater than 0");
    Json j = {.th = th, .flags = v[3].i, .depth = v[2].i, .p = v->s->s, .end = v->s->s + v->s->len, .of = v->s};
    Value x = json_read(&j);
    if (!(j.flags & J_THROW)) std_of(th)->json = j.error;
    return j.error ? json_failed(th, &j, NIL) : x;
}
STD(json_validate) {
    if (v[2].i && v[2].i != J_IGNORE) RAISE("ValueError", "(): Argument #3 ($flags) must be a valid flag (allowed flags: JSON_INVALID_UTF8_IGNORE)");
    if (v[1].i < 1) RAISE("ValueError", "(): Argument #2 ($depth) must be greater than 0");
    Json j = {.th = th, .flags = v[2].i, .depth = v[1].i, .p = v->s->s, .end = v->s->s + v->s->len, .of = v->s};
    drop(th, json_read(&j));
    std_of(th)->json = j.error;
    return BOOL(!j.error);
}
STD(json_last_error) { return INT(std_of(th)->json); }
STD(json_last_error_msg) { return str_lit(th, json_message(std_of(th)->json)); }

// ---- serialize
static Str *packed(Th *th, Str *s, Value *v) {
    char b[80];
    #define PUT(...) s = str_add(th, s, b, (size_t)snprintf(b, sizeof b, __VA_ARGS__))
    if (v->t == T_MEM) { Value a = ARR(mem_arr(th, v->m)); s = packed(th, s, &a); drop(th, a); return s; }
    if (v->t == T_NULL || v->t == T_FN) return str_puts(th, s, "N;");
    if (v->t == T_BOOL || v->t == T_INT) { PUT("%c:%lld;", v->t == T_INT ? 'i' : 'b', (long long)v->i); return s; }
    if (v->t == T_FLT) return str_puts(th, str_text(th, str_puts(th, s, "d:"), v), ";");
    if (v->t == T_STR) { PUT("s:%u:\"", v->s->len); return str_puts(th, str_text(th, s, v), "\";"); }
    PUT("a:%u:{", v->a->count);
    EACH(v->a, i, x) { Value k = key_at(v->a, i); s = packed(th, packed(th, s, &k), x); }
    return str_puts(th, s, "}");
}
#undef PUT
STD(serialize) { return STR(packed(th, str_new(th, "", 0), v)); }
static bool unpacked(Th *th, const char **at, const char *end, Value *to) {
    const char *p = *at;
    char *q, t = *p;
    if (end - p < 2) return false;
    if (t == 'N') { if (p[1] != ';') return false; *at = p + 2; return true; }
    if (p[1] != ':') return false;
    p += 2;
    if (t == 'd') {
        *to = FLT(!strncmp(p, "NAN", 3) ? NAN : !strncmp(p, "INF", 3) ? INFINITY : !strncmp(p, "-INF", 4) ? -INFINITY : strtod(p, NULL));
        if (!(p = memchr(p, ';', (size_t)(end - p)))) return false;
        *at = p + 1;
        return true;
    }
    i64 k = strtoll(p, &q, 10);
    if (q == p) return false;
    if (t == 'i' || t == 'b') { *to = t == 'i' ? INT(k) : BOOL(k != 0); *at = q + 1; return *q == ';'; }
    if (*q != ':' || k < 0) return false;
    if (t == 's') {
        if (q[1] != '"' || k > end - q - 4 || q[2 + k] != '"' || q[3 + k] != ';') return false;
        *to = TXT(q + 2, (size_t)k);
        *at = q + 4 + k;
        return true;
    }
    if (t != 'a' || q[1] != '{') return false;
    *to = ARR(arr_new(th));
    p = q + 2;
    while (k--) {
        Value key = NIL, x = NIL; i64 i; Str *s;
        bool ok = unpacked(th, &p, end, &key) && (key.t == T_INT || key.t == T_STR) && unpacked(th, &p, end, &x);
        if (ok) { key_norm(&key, &i, &s); set(th, arr_slot(th, to->a, i, s), x); } else drop(th, x);
        drop(th, key);
        if (!ok) return false;
    }
    *at = p + 1;
    return p < end && *p == '}';
}
STD(unserialize) { const char *p = v->s->s; Value x = NIL; if (unpacked(th, &p, p + v->s->len, &x)) return x; drop(th, x); return NO; }

// ------------------------------------------------------------------------------------- arrays

static i64 deep(Arr *a) { i64 k = a->count; EACH(a, i, x) if (x->t == T_ARR) k += deep(x->a); return k; }
STD(count) {
    if (v[1].i != 0 && v[1].i != 1) RAISE("ValueError", "(): Argument #2 ($mode) must be either COUNT_NORMAL or COUNT_RECURSIVE");
    return INT(v[1].i ? deep(v->a) : v->a->count);
}
STD(array_keys) {
    Arr *a = arr_new(th);
    bool all = v[1].t == T_UNDEF;
    EACH(v->a, i, x) if (all || (v[2].i ? same(x, v + 1) : equal(x, v + 1))) arr_push(th, a, copy(key_at(v->a, i)));
    return ARR(a);
}
STD(array_values) { if (arr_plain(v->a)) return copy(*v); Arr *a = arr_make(th, v->a->count); EACH(v->a, i, x) arr_push(th, a, copy(*x)); return ARR(a); }
static void add_all(Th *th, Arr *to, Arr *a) { EACH(a, i, x) { Str *s; i64 k = key_of(a, i, &s); set(th, arr_slot(th, to, s ? k : to->next, s), copy(*x)); } } // integer keys start again
STD(array_merge) {
    if (!n) return ARR(arr_new(th));
    Arr *r = arr_plain(v->a) ? arr_dup(th, v->a, v->a->n + 4) : arr_new(th);
    if (!arr_plain(v->a)) add_all(th, r, v->a);
    for (int i = 1; i < n; i++) add_all(th, r, v[i].a);
    return ARR(r);
}
static void merge_deep(Th *th, Arr *to, Arr *a, bool keep_keys) { // array_merge_recursive, array_replace_recursive
    EACH(a, i, x) {
        Str *s; i64 k = key_of(a, i, &s);
        Value *old = s || keep_keys ? arr_at(to, k, s) : NULL;
        if (!old) { set(th, arr_slot(th, to, s || keep_keys ? k : to->next, s), copy(*x)); continue; }
        if (keep_keys && (old->t != T_ARR || x->t != T_ARR)) { set(th, old, copy(*x)); continue; }
        if (old->t != T_ARR) { Arr *one = arr_new(th); arr_push(th, one, copy(*old)); set(th, old, ARR(one)); }
        Arr *in = writable(th, old);
        if (x->t == T_ARR) merge_deep(th, in, x->a, keep_keys); else arr_push(th, in, copy(*x));
    }
}
static Value merged_deep(Th *th, int n, Value *v, bool keep_keys) { Arr *r = arr_new(th); for (int i = 0; i < n; i++) merge_deep(th, r, v[i].a, keep_keys); return ARR(r); }
STD(array_merge_recursive) { return merged_deep(th, n, v, false); }
STD(array_replace_recursive) { return merged_deep(th, n, v, true); }
STD(array_replace) { Arr *r = arr_dup(th, v->a, v->a->cap); for (int j = 1; j < n; j++) EACH(v[j].a, i, x) arr_keep(th, r, v[j].a, i); return ARR(r); }
STD(array_combine) {
    if (v->a->count != v[1].a->count) RAISE("ValueError", "(): Argument #1 ($keys) and argument #2 ($values) must have the same number of elements");
    Arr *r = arr_new(th);
    u32 j = 0;
    EACH(v->a, i, k) { while (val_at(v[1].a, j)->t == T_UNDEF) j++; Value key = STR(to_str(th, k)); i64 at; Str *s; key_norm(&key, &at, &s); set(th, arr_slot(th, r, at, s), copy(*val_at(v[1].a, j++))); drop(th, key); }
    return ARR(r);
}
STD(array_flip) { Arr *r = arr_new(th); EACH(v->a, i, x) if (x->t == T_INT || x->t == T_STR) { i64 at; Str *s; key_norm(x, &at, &s); set(th, arr_slot(th, r, at, s), copy(key_at(v->a, i))); } return ARR(r); }
STD(array_fill) {
    if (v[1].i < 0) RAISE("ValueError", "(): Argument #2 ($count) must be greater than or equal to 0");
    if (v[1].i > 1 << 28) RAISE("ValueError", "(): Argument #2 ($count) is too large");
    if (v->i > INT64_MAX - v[1].i) RAISE("Error", "Cannot add element to the array as the next element is already occupied");
    Arr *r = arr_new(th);
    for (i64 i = 0; i < v[1].i; i++) set(th, arr_slot(th, r, v->i + i, NULL), copy(v[2]));
    return ARR(r);
}
STD(array_fill_keys) { Arr *r = arr_new(th); EACH(v->a, i, x) { Value key = x->t == T_INT ? *x : STR(to_str(th, x)); i64 at; Str *s; key_norm(&key, &at, &s); set(th, arr_slot(th, r, at, s), copy(v[1])); if (x->t != T_INT) drop(th, key); } return ARR(r); }
STD(array_pad) {
    i64 more = llabs(v[1].i) - v->a->count;
    if (more > 1048576) RAISE("ValueError", "(): Argument #2 ($length) must not exceed the maximum allowed array size");
    if (more <= 0) return copy(*v);
    Arr *r = arr_new(th);
    for (i64 i = 0; v[1].i < 0 && i < more; i++) arr_push(th, r, copy(v[2]));
    add_all(th, r, v->a);
    for (i64 i = 0; v[1].i > 0 && i < more; i++) arr_push(th, r, copy(v[2]));
    return ARR(r);
}
STD(range) {
    Value from = v[0], to = v[1], step = v[2];
    bool down = step.t == T_INT ? step.i < 0 : step.d < 0;
    if (step.t == T_FLT && !isfinite(step.d)) RAISE("ValueError", "(): Argument #3 ($step) must be a finite number, %s provided", isnan(step.d) ? "NAN" : "INF");
    if (step.t == T_INT && step.i == INT64_MIN) RAISE("ValueError", "(): Argument #3 ($step) must be greater than %lld", (long long)step.i);
    if (dbl(step) == 0) RAISE("ValueError", "(): Argument #3 ($step) cannot be 0");
    if (step.t == T_FLT && step.d == floor(step.d) && fabs(step.d) < 9e18) step = INT((i64)step.d);
    if (down) step = step.t == T_INT ? INT(-step.i) : FLT(-step.d);
    bool text = true;
    for (int i = 0; i < 2; i++) {
        Value *x = i ? &to : &from, num;
        if (x->t == T_FLT && !isfinite(x->d)) RAISE("ValueError", "(): Argument #%d ($%s) must be a finite number, %s provided", i + 1, i ? "end" : "start", isnan(x->d) ? "NAN" : x->d < 0 ? "-INF" : "INF");
        text &= x->t == T_STR && x->s->len > 0 && (x->s->len == 1 || str_num(x->s, &num) != 2);
    }
    if (text && step.t == T_FLT) text = false;
    Arr *a = arr_new(th);
    if (text) { from = INT((u8)*from.s->s); to = INT((u8)*to.s->s); }
    for (int i = 0; i < 2; i++) { Value *x = i ? &to : &from; if (x->t == T_STR && str_num(x->s, x) != 2) *x = INT(0); }
    bool real = from.t == T_FLT || to.t == T_FLT || step.t == T_FLT;
    double span = dbl(to) - dbl(from), by = dbl(step);
    u64 dist = from.t == T_INT && to.t == T_INT ? (from.i < to.i ? (u64)to.i - (u64)from.i : (u64)from.i - (u64)to.i) : 0;
    const char *no = span > 0 && down ? "must be greater than 0 for increasing ranges" : span != 0 && (real ? fabs(span) < by : dist < (u64)step.i) ? "must be less than the range spanned by argument #1 ($start) and argument #2 ($end)" : NULL;
    if (no) { drop(th, ARR(a)); RAISE("ValueError", "(): Argument #3 ($step) %s", no); }
    double many = real ? floor(fabs(span) / by + 1e-9) + 1 : (double)(dist / (u64)step.i) + 1;
    if (many > 1 << 28) { drop(th, ARR(a)); RAISE("ValueError", "The supplied range exceeds the maximum array size by %.1f elements: start=%.1f, end=%.1f, step=%.1f", many - (1 << 28), dbl(from), dbl(to), by); }
    if (real) for (u32 i = 0; i < many; i++) { double x = span < 0 ? dbl(from) - i * by : dbl(from) + i * by; if (span < 0 ? x < dbl(to) : x > dbl(to) && i) break; arr_push(th, a, FLT(x)); }
    else for (u64 i = 0; i <= dist / (u64)step.i; i++) { i64 x = (i64)(span < 0 ? (u64)from.i - i * (u64)step.i : (u64)from.i + i * (u64)step.i); arr_push(th, a, text ? TXT(&(char){(char)x}, 1) : INT(x)); }
    return ARR(a);
}
static i64 look_for(Value *v) { EACH(v[1].a, i, x) if (v[2].i ? same(x, v) : equal(x, v)) return i; return -1; }
STD(in_array) { return BOOL(look_for(v) >= 0); }
STD(array_search) { i64 i = look_for(v); return i < 0 ? NO : copy(key_at(v[1].a, (u32)i)); }
STD(array_key_exists) { if (v->t == T_ARR) RAISE("TypeError", "Cannot access offset of type array on array"); i64 i; Str *s; return BOOL(key_norm(v, &i, &s) && arr_at(v[1].a, i, s)); }
static i64 edge(Arr *a, bool last) { // the first element, or the last
    if (!a->count) return -1;
    u32 i = last ? a->n - 1 : 0;
    while (val_at(a, i)->t == T_UNDEF) i += last ? -1u : 1;
    return i;
}
STD(array_key_first) { i64 i = edge(v->a, false); return i < 0 ? NIL : copy(key_at(v->a, (u32)i)); }
STD(array_key_last) { i64 i = edge(v->a, true); return i < 0 ? NIL : copy(key_at(v->a, (u32)i)); }
STD(array_first) { i64 i = edge(v->a, false); return i < 0 ? NIL : copy(*val_at(v->a, (u32)i)); }
STD(array_last) { i64 i = edge(v->a, true); return i < 0 ? NIL : copy(*val_at(v->a, (u32)i)); }
STD(reset) { i64 i = edge(v->a, false); return i < 0 ? NO : copy(*val_at(v->a, (u32)i)); }
STD(end) { i64 i = edge(v->a, true); return i < 0 ? NO : copy(*val_at(v->a, (u32)i)); }
STD(array_push) { Arr *a = writable(th, v); for (int i = 1; i < n; i++) arr_push(th, a, copy(v[i])); return INT(a->count); }
STD(array_pop) {
    i64 i = edge(v->a, true);
    if (i < 0) return NIL;
    Arr *a = writable(th, v);
    Value x = copy(*val_at(a, (u32)i));
    Str *s; i64 k = key_of(a, (u32)i, &s);
    bool back = !s && k == a->next - 1;
    arr_del(th, a, k, s);
    if (back) a->next = k;
    return x;
}
STD(array_shift) {
    i64 i = edge(v->a, false);
    if (i < 0) return NIL;
    if (arr_plain(v->a)) {
        Arr *a = writable(th, v);
        Value x = a->v[0];
        memmove(a->v, a->v + 1, (a->n - 1) * sizeof *a->v);
        a->n--; a->count--; a->next = a->n;
        return x;
    }
    Value x = copy(*val_at(v->a, (u32)i));
    Arr *r = arr_new(th);
    EACH(v->a, j, e) if (j != i) { Str *s; i64 k = key_of(v->a, j, &s); set(th, arr_slot(th, r, s ? k : r->next, s), copy(*e)); }
    set(th, v, ARR(r));
    return x;
}
STD(array_unshift) { Arr *r = arr_new(th); for (int i = 1; i < n; i++) arr_push(th, r, copy(v[i])); add_all(th, r, v->a); set(th, v, ARR(r)); return INT(r->count); }
STD(array_slice) {
    u32 a, k, at = 0;
    piece(v->a->count, v[1].i, v + 2, &a, &k);
    Arr *r = arr_new(th);
    EACH(v->a, i, x) {
        if (at >= a && at < a + k) { Str *s; i64 key = key_of(v->a, i, &s); set(th, arr_slot(th, r, s || v[3].i ? key : r->next, s), copy(*x)); }
        at++;
    }
    return ARR(r);
}
STD(array_splice) {
    u32 a, k, at = 0;
    piece(v->a->count, v[1].i, v + 2, &a, &k);
    Arr *left = arr_new(th), *gone = arr_new(th);
    Value one = v[3].t == T_ARR ? copy(v[3]) : ARR(arr_new(th));
    if (v[3].t != T_ARR && v[3].t != T_NULL) arr_push(th, one.a, copy(v[3]));
    EACH(v->a, i, x) {
        if (at == a) EACH(one.a, j, y) arr_push(th, left, copy(*y));
        Arr *to = at >= a && at < a + k ? gone : left;
        Str *s; i64 key = key_of(v->a, i, &s);
        set(th, arr_slot(th, to, s ? key : to->next, s), copy(*x));
        at++;
    }
    if (at <= a) EACH(one.a, j, y) arr_push(th, left, copy(*y));
    drop(th, one);
    set(th, v, ARR(left));
    return ARR(gone);
}
STD(array_reverse) {
    Arr *r = arr_new(th);
    for (u32 i = v->a->n; i--; ) { if (val_at(v->a, i)->t == T_UNDEF) continue; Str *s; i64 k = key_of(v->a, i, &s); set(th, arr_slot(th, r, s || v[1].i ? k : r->next, s), copy(*val_at(v->a, i))); }
    return ARR(r);
}
static Arr *texts(Th *th, Arr *a) { Arr *r = arr_new(th); EACH(a, i, x) { Value t = STR(to_str(th, x)); Str *s; i64 k; key_norm(&t, &k, &s); set(th, arr_slot(th, r, k, s), YES); drop(th, t); } return r; } // the values, as keys
static bool has_text(Th *th, Arr *in, Value *x) { Value t = STR(to_str(th, x)); Str *s; i64 k; key_norm(&t, &k, &s); bool yes = arr_at(in, k, s); drop(th, t); return yes; }
static bool same_text(Value *a, Value *b) { char x[40], y[40]; u32 n, m; const char *s = text(a, x, &n), *t = text(b, y, &m); return n == m && !memcmp(s, t, n); }
static int naturally(Value *a, Value *b, bool fold);
STD(array_unique) {
    Arr *r = arr_new(th), *seen = arr_new(th);
    EACH(v->a, i, x) {
        bool old = false;
        if (v[1].i == 2) { old = has_text(th, seen, x); if (!old) { Value t = STR(to_str(th, x)); Str *s; i64 k; key_norm(&t, &k, &s); set(th, arr_slot(th, seen, k, s), YES); drop(th, t); } }
        else EACH(r, j, y) old |= v[1].i == 1 ? dbl(f_floatval(th, 1, x)) == dbl(f_floatval(th, 1, y)) : (v[1].i & ~8) == 6 ? !naturally(x, y, v[1].i & 8) : equal(x, y);
        if (!old) arr_keep(th, r, v->a, i);
    }
    drop(th, ARR(seen));
    return ARR(r);
}
STD(array_count_values) { Arr *r = arr_new(th); EACH(v->a, i, x) if (x->t == T_INT || x->t == T_STR) { Str *s; i64 k; key_norm(x, &k, &s); Value *c = arr_slot(th, r, k, s); set(th, c, INT(c->t == T_INT ? c->i + 1 : 1)); } return ARR(r); }
STD(array_column) {
    Arr *r = arr_new(th);
    EACH(v->a, i, row) {
        if (v[1].t != T_NULL && row->t != T_ARR && row->t != T_MEM) continue;
        Value in = row->t == T_MEM ? ARR(mem_arr(th, row->m)) : copy(*row);
        Str *s; i64 k;
        Value *x = &in, *key = NULL;
        if (in.t != T_ARR) { arr_push(th, r, in); continue; }
        if (v[1].t != T_NULL) { key_norm(v + 1, &k, &s); x = arr_at(in.a, k, s); }
        if (v[2].t != T_NULL) { key_norm(v + 2, &k, &s); key = arr_at(in.a, k, s); }
        if (x) { k = r->next; s = NULL; if (key) key_norm(key, &k, &s); set(th, arr_slot(th, r, k, s), copy(*x)); }
        drop(th, in);
    }
    return ARR(r);
}
STD(array_chunk) {
    if (v[1].i < 1) RAISE("ValueError", "(): Argument #2 ($length) must be greater than 0");
    Arr *r = arr_new(th), *now = NULL;
    EACH(v->a, i, x) {
        if (!now || now->count >= v[1].i) { now = arr_new(th); arr_push(th, r, ARR(now)); }
        if (v[2].i) arr_keep(th, now, v->a, i); else arr_push(th, now, copy(*x));
    }
    return ARR(r);
}
static Value sieve(Th *th, int n, Value *v, bool keys, bool values, bool common) { // array_diff, array_intersect and those with _key and _assoc
    Arr *r = arr_new(th), **sets = mem(th, NULL, (size_t)n * sizeof *sets);
    for (int j = 1; j < n && !keys; j++) sets[j] = texts(th, v[j].a);
    EACH(v->a, i, x) {
        bool all = true, any = false;
        for (int j = 1; j < n; j++) {
            Value *w = keys ? twin(v->a, i, v[j].a) : NULL;
            bool in = keys ? w && (!values || same_text(x, w)) : has_text(th, sets[j], x);
            all &= in; any |= in;
        }
        if (common ? all : !any) arr_keep(th, r, v->a, i);
    }
    for (int j = 1; j < n && !keys; j++) drop(th, ARR(sets[j]));
    unmem(th, sets);
    return ARR(r);
}
STD(array_diff) { return sieve(th, n, v, false, true, false); }
STD(array_diff_key) { return sieve(th, n, v, true, false, false); }
STD(array_diff_assoc) { return sieve(th, n, v, true, true, false); }
STD(array_intersect) { return sieve(th, n, v, false, true, true); }
STD(array_intersect_key) { return sieve(th, n, v, true, false, true); }
STD(array_intersect_assoc) { return sieve(th, n, v, true, true, true); }
STD(array_is_list) { i64 at = 0; EACH(v->a, i, x) { Value k = key_at(v->a, i); if (k.t != T_INT || k.i != at++) return NO; } return YES; }
STD(array_change_key_case) {
    if (v[1].i != 0 && v[1].i != 1) RAISE("ValueError", "(): Argument #2 ($case) must be either CASE_LOWER or CASE_UPPER");
    Arr *r = arr_new(th);
    EACH(v->a, i, x) {
        Str *s; i64 k = key_of(v->a, i, &s);
        if (!s) { set(th, arr_slot(th, r, k, NULL), copy(*x)); continue; }
        Str *t = str_new(th, s->s, s->len);
        for (u32 j = 0; j < t->len; j++) t->s[j] = (char)(v[1].i ? up : low)((u8)t->s[j]);
        set(th, arr_slot(th, r, str_hash(t), t), copy(*x));
        drop(th, STR(t));
    }
    return ARR(r);
}
STD(array_rand) {
    u32 all = v->a->count, k = 0;
    i64 want = v[1].i;
    if (!all) RAISE("ValueError", "(): Argument #1 ($array) must not be empty");
    if (want == 1) for (;;) { u32 i = (u32)rand_in(std_of(th), 0, v->a->n - 1, mt_bits); if (val_at(v->a, i)->t != T_UNDEF) return copy(key_at(v->a, i)); }
    if (want < 1 || want > all) RAISE("ValueError", "(): Argument #2 ($num) must be between 1 and the number of elements in argument #1 ($array)");
    bool out = want > all >> 1; // it is shorter to choose those that stay out
    u8 *in = mem(th, NULL, all);
    memset(in, 0, all);
    for (i64 left = out ? all - want : want; left; ) { i64 i = rand_in(std_of(th), 0, all - 1, mt_bits); if (!in[i]) { in[i] = 1; left--; } }
    Arr *r = arr_new(th);
    EACH(v->a, i, x) if (in[k++] != out) arr_push(th, r, copy(key_at(v->a, i)));
    unmem(th, in);
    return ARR(r);
}
STD(shuffle) {
    Arr *r = arr_make(th, v->a->count);
    EACH(v->a, i, x) arr_push(th, r, copy(*x));
    for (i64 left = (i64)r->count - 1; left > 0; left--) { i64 k = rand_in(std_of(th), 0, left, mt_bits); Value t = r->v[left]; r->v[left] = r->v[k]; r->v[k] = t; }
    set(th, v, ARR(r));
    return YES;
}

// ---- sort: a merge sort, that leaves equals as they were
typedef struct { Value v; Value key; } Item; // v: what is compared
typedef int (*Cmp)(Value *a, Value *b);
static int by_text(Value *a, Value *b) { char x[40], y[40]; u32 n, m; const char *s = text(a, x, &n), *t = text(b, y, &m); return cmp_text(s, n, t, m, false); }
static int by_text_fold(Value *a, Value *b) { char x[40], y[40]; u32 n, m; const char *s = text(a, x, &n), *t = text(b, y, &m); return cmp_text(s, n, t, m, true); }
static int by_number(Value *a, Value *b) { Value x, y; if (!to_num(a, &x)) x = INT(0); if (!to_num(b, &y)) y = INT(0); return x.t == T_INT && y.t == T_INT ? (x.i > y.i) - (x.i < y.i) : cmp_flt(dbl(x), dbl(y)); }
static int naturally(Value *a, Value *b, bool fold) { char s[40], t[40]; u32 n, m; const char *p = text(a, s, &n), *q = text(b, t, &m); return cmp_natural(p, n, q, m, fold); }
static int by_nature(Value *a, Value *b) { return naturally(a, b, false); }
static int by_nature_fold(Value *a, Value *b) { return naturally(a, b, true); }
static int by_int(Value *a, Value *b) { return (a->i > b->i) - (a->i < b->i); }
static int by_word(Value *a, Value *b) { return cmp_str(a->s, b->s); }
#define MERGE(name, before) static void name(Item *a, Item *tmp, u32 n, Cmp cmp, bool down) { /* before(x, y): y, that comes later, has to go first */ \
    for (u32 i = 0; i < n; i += 8) for (u32 j = i + 1; j < n && j < i + 8; j++) { Item x = a[j]; u32 k = j; for (; k > i && before(a[k - 1].v, x.v); k--) a[k] = a[k - 1]; a[k] = x; } \
    Item *from = a, *to = tmp; \
    for (u32 w = 8; w < n; w *= 2) { \
        for (u32 i = 0; i < n; i += 2 * w) { \
            u32 l = i, m = i + w < n ? i + w : n, r = m, e = i + 2 * w < n ? i + 2 * w : n, k = i; \
            while (l < m && r < e) if (before(from[l].v, from[r].v)) to[k++] = from[r++]; else to[k++] = from[l++]; \
            while (l < m) to[k++] = from[l++]; \
            while (r < e) to[k++] = from[r++]; \
        } \
        Item *t = from; from = to; to = t; \
    } \
    if (from != a) memcpy(a, from, n * sizeof *a); }
#define INT_UP(x, y) ((x).i > (y).i)
#define INT_DOWN(x, y) ((x).i < (y).i)
#define ANY_WAY(x, y) ((down ? cmp(&(y), &(x)) : cmp(&(x), &(y))) > 0)
MERGE(merge_up, INT_UP) MERGE(merge_down, INT_DOWN) MERGE(merge_by, ANY_WAY)
static Value sorted(Th *th, Value *v, bool by_key, bool keeps, bool down, i64 flags) { // flags: SORT_*
    Arr *a = v->a;
    u32 k = 0, n = a->count;
    if (n < 2 && (keeps || arr_plain(a))) return YES;
    Item *all = mem(th, NULL, (n * 2 + 1) * sizeof *all);
    bool ints = true, words = true;
    EACH(a, i, x) { Value key = key_at(a, i); all[k++] = (Item){by_key ? key : *x, by_key ? *x : key}; ints &= all[k - 1].v.t == T_INT; words &= all[k - 1].v.t == T_STR; }
    i64 how = flags & ~8;
    Cmp cmp = how == 1 ? by_number : how == 2 || how == 5 ? (flags & 8 ? by_text_fold : words ? by_word : by_text) : how == 6 ? (flags & 8 ? by_nature_fold : by_nature) : ints ? by_int : order;
    if (cmp == by_int) (down ? merge_down : merge_up)(all, all + n, n, cmp, down); else merge_by(all, all + n, n, cmp, down);
    Arr *r = arr_make(th, n);
    for (u32 i = 0; i < n; i++) {
        Value *key = by_key ? &all[i].v : &all[i].key, *x = by_key ? &all[i].key : &all[i].v;
        if (keeps) { Str *s = key->t == T_STR ? key->s : NULL; set(th, arr_slot(th, r, s ? str_hash(s) : key->i, s), copy(*x)); } else arr_push(th, r, copy(*x));
    }
    if (keeps) r->next = a->next;
    unmem(th, all);
    set(th, v, ARR(r));
    return YES;
}
STD(sort) { return sorted(th, v, false, false, false, v[1].i); }
STD(rsort) { return sorted(th, v, false, false, true, v[1].i); }
STD(asort) { return sorted(th, v, false, true, false, v[1].i); }
STD(arsort) { return sorted(th, v, false, true, true, v[1].i); }
STD(ksort) { return sorted(th, v, true, true, false, v[1].i); }
STD(krsort) { return sorted(th, v, true, true, true, v[1].i); }
STD(natsort) { return sorted(th, v, false, true, false, 6); }
STD(natcasesort) { return sorted(th, v, false, true, false, 6 | 8); }
STD(takes_ref) { Clo *f = v->t == T_FN ? v->f : v->t == T_STR ? fn_called(th, v->s->s) : NULL; return BOOL(f && f->fn->refs & 1); }

// ---------------------------------------------------------------------------------------- time

STD(time) { struct timespec t; timespec_get(&t, TIME_UTC); return INT(t.tv_sec); }
STD(microtime) {
    struct timespec t; timespec_get(&t, TIME_UTC);
    if (v->i) return FLT((double)t.tv_sec + (double)(t.tv_nsec / 1000) / 1e6);
    char b[60];
    return TXT(b, (size_t)snprintf(b, sizeof b, "%.8f %lld", (double)(t.tv_nsec / 1000) / 1e6, (long long)t.tv_sec));
}
STD(hrtime) {
    struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t);
    if (v->i) return INT((i64)t.tv_sec * 1000000000 + t.tv_nsec);
    Arr *a = arr_new(th);
    arr_push(th, a, INT(t.tv_sec)); arr_push(th, a, INT(t.tv_nsec));
    return ARR(a);
}

STD(exit) { // an error that only finally sees: the coroutines end, then the program
    if (v->t == T_STR) ph_echo(th, v); else if (!page_of(th->out)) th->vm->code = (int)v->i;
    RAISE("Exit", "the program ended");
}

// ------------------------------------------------------------------------------------ the tables

static const StdConst std_consts[] = {
#define K(name, value) {#name, value, NULL}
    {"PHP_EOL", {.t = T_STR}, "\n"}, K(PHP_INT_MAX, INT(INT64_MAX)), K(PHP_INT_MIN, INT(INT64_MIN)), K(PHP_INT_SIZE, INT(8)), K(PHP_FLOAT_EPSILON, FLT(2.220446049250313e-16)), K(PHP_FLOAT_MAX, FLT(1.7976931348623157e308)),
    K(PHP_FLOAT_MIN, FLT(2.2250738585072014e-308)), K(PHP_FLOAT_DIG, INT(15)), K(NAN, FLT(__builtin_nan(""))), K(INF, FLT(__builtin_inf())),
    K(M_PI, FLT(3.14159265358979323846)), K(M_E, FLT(2.7182818284590452354)), K(M_LOG2E, FLT(1.4426950408889634074)), K(M_LOG10E, FLT(0.43429448190325182765)), K(M_LN2, FLT(0.69314718055994530942)), K(M_LN10, FLT(2.30258509299404568402)),
    K(M_PI_2, FLT(1.57079632679489661923)), K(M_PI_4, FLT(0.78539816339744830962)), K(M_1_PI, FLT(0.31830988618379067154)), K(M_2_PI, FLT(0.63661977236758134308)), K(M_SQRTPI, FLT(1.77245385090551602729)), K(M_2_SQRTPI, FLT(1.12837916709551257390)),
    K(M_LNPI, FLT(1.14472988584940017414)), K(M_EULER, FLT(0.57721566490153286061)), K(M_SQRT2, FLT(1.41421356237309504880)), K(M_SQRT1_2, FLT(0.70710678118654752440)), K(M_SQRT3, FLT(1.73205080756887729352)),
    K(PHP_ROUND_HALF_UP, INT(1)), K(PHP_ROUND_HALF_DOWN, INT(2)), K(PHP_ROUND_HALF_EVEN, INT(3)), K(PHP_ROUND_HALF_ODD, INT(4)), K(PHP_ROUND_CEILING, INT(5)), K(PHP_ROUND_FLOOR, INT(6)), K(PHP_ROUND_TOWARD_ZERO, INT(7)), K(PHP_ROUND_AWAY_FROM_ZERO, INT(8)),
    K(SORT_REGULAR, INT(0)), K(SORT_NUMERIC, INT(1)), K(SORT_STRING, INT(2)), K(SORT_DESC, INT(3)), K(SORT_ASC, INT(4)), K(SORT_LOCALE_STRING, INT(5)), K(SORT_NATURAL, INT(6)), K(SORT_FLAG_CASE, INT(8)),
    K(COUNT_NORMAL, INT(0)), K(COUNT_RECURSIVE, INT(1)), K(CASE_LOWER, INT(0)), K(CASE_UPPER, INT(1)), K(ARRAY_FILTER_USE_VALUE, INT(0)), K(ARRAY_FILTER_USE_KEY, INT(2)), K(ARRAY_FILTER_USE_BOTH, INT(1)),
    K(STR_PAD_LEFT, INT(0)), K(STR_PAD_RIGHT, INT(1)), K(STR_PAD_BOTH, INT(2)), K(PHP_QUERY_RFC1738, INT(1)), K(PHP_QUERY_RFC3986, INT(2)),
    K(ENT_NOQUOTES, INT(0)), K(ENT_COMPAT, INT(2)), K(ENT_QUOTES, INT(3)), K(ENT_IGNORE, INT(4)), K(ENT_SUBSTITUTE, INT(8)), K(ENT_HTML401, INT(0)), K(ENT_XML1, INT(16)), K(ENT_XHTML, INT(32)), K(ENT_HTML5, INT(48)),
    K(PHP_URL_SCHEME, INT(0)), K(PHP_URL_HOST, INT(1)), K(PHP_URL_PORT, INT(2)), K(PHP_URL_USER, INT(3)), K(PHP_URL_PASS, INT(4)), K(PHP_URL_PATH, INT(5)), K(PHP_URL_QUERY, INT(6)), K(PHP_URL_FRAGMENT, INT(7)),
    K(JSON_HEX_TAG, INT(1)), K(JSON_HEX_AMP, INT(2)), K(JSON_HEX_APOS, INT(4)), K(JSON_HEX_QUOT, INT(8)), K(JSON_FORCE_OBJECT, INT(16)), K(JSON_NUMERIC_CHECK, INT(32)), K(JSON_UNESCAPED_SLASHES, INT(64)), K(JSON_PRETTY_PRINT, INT(128)),
    K(JSON_UNESCAPED_UNICODE, INT(256)), K(JSON_PARTIAL_OUTPUT_ON_ERROR, INT(512)), K(JSON_PRESERVE_ZERO_FRACTION, INT(1024)), K(JSON_UNESCAPED_LINE_TERMINATORS, INT(2048)), K(JSON_OBJECT_AS_ARRAY, INT(1)), K(JSON_BIGINT_AS_STRING, INT(2)),
    K(JSON_INVALID_UTF8_IGNORE, INT(1 << 20)), K(JSON_INVALID_UTF8_SUBSTITUTE, INT(1 << 21)), K(JSON_THROW_ON_ERROR, INT(1 << 22)),
    K(JSON_ERROR_NONE, INT(0)), K(JSON_ERROR_DEPTH, INT(1)), K(JSON_ERROR_STATE_MISMATCH, INT(2)), K(JSON_ERROR_CTRL_CHAR, INT(3)), K(JSON_ERROR_SYNTAX, INT(4)), K(JSON_ERROR_UTF8, INT(5)), K(JSON_ERROR_INF_OR_NAN, INT(7)), K(JSON_ERROR_UNSUPPORTED_TYPE, INT(8)), K(JSON_ERROR_UTF16, INT(10)),
#undef K
};
// ---- channels, between coroutines and between threads
STD(channel) { if (v->i < 1 || v->i > 1 << 28) RAISE("ValueError", "(): Argument #1 ($size) must be greater than 0"); return channel_new(th, v->i); }
STD(ch_send) { return channel_do(th, v, true, copy(v[1]), v[2].t == T_FLT ? v[2].d : -1); }
STD(ch_recv) { return channel_do(th, v, false, NIL, v[1].t == T_FLT ? v[1].d : -1); }
STD(ch_close) { channel_close(th, v); return NIL; }
STD(ch_closed) { return BOOL(((Channel *)THING(*v))->closed); }
STD(ch_count) { return INT(((Channel *)THING(*v))->n); }

static const Std std_fns[] = {
    // numbers
    {"abs(int|float $num): int|float", f_abs}, {"ceil(int|float $num): float", f_ceil}, {"floor(int|float $num): float", f_floor}, {"round(int|float $num, int $precision = 0, int $mode = PHP_ROUND_HALF_UP): float", f_round},
#define X(name) {#name "(float $num): float", f_##name},
    OF_FLOAT(X)
#undef X
    {"atan2(float $y, float $x): float", f_atan2}, {"hypot(float $x, float $y): float", f_hypot}, {"fmod(float $num1, float $num2): float", f_fmod}, {"fdiv(float $num1, float $num2): float", f_fdiv}, {"pi(): float", f_pi},
    {"deg2rad(float $num): float", f_deg2rad}, {"rad2deg(float $num): float", f_rad2deg}, {"is_nan(float $num): bool", f_is_nan}, {"is_finite(float $num): bool", f_is_finite}, {"is_infinite(float $num): bool", f_is_infinite},
    {"log(float $num, float $base = M_E): float", f_log}, {"pow(mixed $num, mixed $exponent): int|float", f_pow}, {"fpow(float $num, float $exponent): float", f_fpow}, {"intdiv(int $num1, int $num2): int", f_intdiv},
    {"max(mixed $value, mixed ...$values): mixed", f_max}, {"min(mixed $value, mixed ...$values): mixed", f_min}, {"clamp(mixed $value, mixed $min, mixed $max): mixed", f_clamp}, {"array_sum(array $array): int|float", f_array_sum}, {"array_product(array $array): int|float", f_array_product},
    {"bindec(string $binary_string): int|float", f_bindec}, {"hexdec(string $hex_string): int|float", f_hexdec}, {"octdec(string $octal_string): int|float", f_octdec}, {"decbin(int $num): string", f_decbin}, {"dechex(int $num): string", f_dechex}, {"decoct(int $num): string", f_decoct},
    {"base_convert(string $num, int $from_base, int $to_base): string", f_base_convert}, {"number_format(int|float $num, int $decimals = 0, ?string $decimal_separator = \".\", ?string $thousands_separator = \",\"): string", f_number_format},
    {"!mt_srand(?int $seed = null, int $mode = 0): void", f_mt_srand}, {"!srand(?int $seed = null, int $mode = 0): void", f_mt_srand}, {"!mt_rand(?int $min = null, ?int $max = null): int", f_mt_rand}, {"!rand(?int $min = null, ?int $max = null): int", f_rand},
    {"mt_getrandmax(): int", f_mt_getrandmax}, {"getrandmax(): int", f_mt_getrandmax}, {"!random_int(int $min, int $max): int", f_random_int}, {"!random_bytes(int $length): string", f_random_bytes}, {"!lcg_value(): float", f_lcg_value},
    // types
    {"gettype(mixed $value): string", f_gettype}, {"get_debug_type(mixed $value): string", f_get_debug_type}, {"is_int(mixed $value): bool", f_is_int}, {"is_integer(mixed $value): bool", f_is_int}, {"is_long(mixed $value): bool", f_is_int}, {"is_float(mixed $value): bool", f_is_float},
    {"is_double(mixed $value): bool", f_is_float}, {"is_string(mixed $value): bool", f_is_string}, {"is_bool(mixed $value): bool", f_is_bool}, {"is_array(mixed $value): bool", f_is_array}, {"is_object(mixed $value): bool", f_is_object}, {"is_iterable(mixed $value): bool", f_is_array}, {"is_countable(mixed $value): bool", f_is_array},
    {"is_null(mixed $value): bool", f_is_null}, {"is_scalar(mixed $value): bool", f_is_scalar}, {"is_numeric(mixed $value): bool", f_is_numeric}, {"!is_callable(mixed $value): bool", f_is_callable}, {"!function_exists(string $function): bool", f_function_exists},
    {"boolval(mixed $value): bool", f_boolval}, {"intval(mixed $value, int $base = 10): int", f_intval}, {"floatval(mixed $value): float", f_floatval}, {"doubleval(mixed $value): float", f_floatval}, {"strval(mixed $value): string", f_strval},
    // text
    {"strlen(string $string): int", f_strlen}, {"strtolower(string $string): string", f_strtolower}, {"strtoupper(string $string): string", f_strtoupper}, {"ucfirst(string $string): string", f_ucfirst}, {"lcfirst(string $string): string", f_lcfirst},
    {"ucwords(string $string, string $separators = \" \\t\\r\\n\\f\\v\"): string", f_ucwords}, {"trim(string $string, string $characters = \" \\n\\r\\t\\v\\0\"): string", f_trim}, {"ltrim(string $string, string $characters = \" \\n\\r\\t\\v\\0\"): string", f_ltrim},
    {"rtrim(string $string, string $characters = \" \\n\\r\\t\\v\\0\"): string", f_rtrim}, {"chop(string $string, string $characters = \" \\n\\r\\t\\v\\0\"): string", f_rtrim}, {"substr(string $string, int $offset, ?int $length = null): string", f_substr},
    {"str_repeat(string $string, int $times): string", f_str_repeat}, {"strrev(string $string): string", f_strrev}, {"str_pad(string $string, int $length, string $pad_string = \" \", int $pad_type = STR_PAD_RIGHT): string", f_str_pad},
    {"strpos(string $haystack, string $needle, int $offset = 0): int|false", f_strpos}, {"stripos(string $haystack, string $needle, int $offset = 0): int|false", f_stripos}, {"strrpos(string $haystack, string $needle, int $offset = 0): int|false", f_strrpos},
    {"strripos(string $haystack, string $needle, int $offset = 0): int|false", f_strripos}, {"strstr(string $haystack, string $needle, bool $before_needle = false): string|false", f_strstr}, {"strchr(string $haystack, string $needle, bool $before_needle = false): string|false", f_strstr},
    {"stristr(string $haystack, string $needle, bool $before_needle = false): string|false", f_stristr}, {"strrchr(string $haystack, string $needle, bool $before_needle = false): string|false", f_strrchr}, {"str_contains(string $haystack, string $needle): bool", f_str_contains},
    {"str_starts_with(string $haystack, string $needle): bool", f_str_starts_with}, {"str_ends_with(string $haystack, string $needle): bool", f_str_ends_with}, {"substr_count(string $haystack, string $needle, int $offset = 0, ?int $length = null): int", f_substr_count},
    {"strspn(string $string, string $characters, int $offset = 0, ?int $length = null): int", f_strspn}, {"strcspn(string $string, string $characters, int $offset = 0, ?int $length = null): int", f_strcspn}, {"strpbrk(string $string, string $characters): string|false", f_strpbrk},
    {"strcmp(string $string1, string $string2): int", f_strcmp}, {"strcasecmp(string $string1, string $string2): int", f_strcasecmp}, {"strncmp(string $string1, string $string2, int $length): int", f_strncmp}, {"strncasecmp(string $string1, string $string2, int $length): int", f_strncasecmp},
    {"strnatcmp(string $string1, string $string2): int", f_strnatcmp}, {"strnatcasecmp(string $string1, string $string2): int", f_strnatcasecmp}, {"strcoll(string $string1, string $string2): int", f_strcmp},
    {"substr_compare(string $haystack, string $needle, int $offset, ?int $length = null, bool $case_insensitive = false): int", f_substr_compare}, {"similar_text(string $string1, string $string2, mixed &$percent = null): int", f_similar_text},
    {"levenshtein(string $string1, string $string2, int $insertion_cost = 1, int $replacement_cost = 1, int $deletion_cost = 1): int", f_levenshtein}, {"soundex(string $string): string", f_soundex},
    {"explode(string $separator, string $string, int $limit = PHP_INT_MAX): array", f_explode}, {"implode(string|array $separator, ?array $array = null): string", f_implode}, {"join(string|array $separator, ?array $array = null): string", f_implode},
    {"str_split(string $string, int $length = 1): array", f_str_split}, {"chunk_split(string $string, int $length = 76, string $separator = \"\\r\\n\"): string", f_chunk_split}, {"wordwrap(string $string, int $width = 75, string $break = \"\\n\", bool $cut_long_words = false): string", f_wordwrap},
    {"str_word_count(string $string, int $format = 0, ?string $characters = null): array|int", f_str_word_count}, {"count_chars(string $string, int $mode = 0): array|string", f_count_chars}, {"str_getcsv(string $string, string $separator = \",\", string $enclosure = \"\\\"\", string $escape = \"\\\\\"): array", f_str_getcsv},
    {"str_replace(array|string $search, array|string $replace, string|array $subject, mixed &$count = null): string|array", f_str_replace}, {"str_ireplace(array|string $search, array|string $replace, string|array $subject, mixed &$count = null): string|array", f_str_ireplace},
    {"substr_replace(array|string $string, array|string $replace, array|int $offset, array|int|null $length = null): string|array", f_substr_replace}, {"strtr(string $string, string|array $from, ?string $to = null): string", f_strtr}, {"nl2br(string $string, bool $use_xhtml = true): string", f_nl2br},
    {"addslashes(string $string): string", f_addslashes}, {"stripslashes(string $string): string", f_stripslashes}, {"quotemeta(string $string): string", f_quotemeta},
    {"htmlspecialchars(string $string, int $flags = 11, ?string $encoding = null, bool $double_encode = true): string", f_htmlspecialchars}, {"htmlspecialchars_decode(string $string, int $flags = 11): string", f_htmlspecialchars_decode},
    {"mb_strlen(string $string, ?string $encoding = null): int", f_mb_strlen}, {"mb_substr(string $string, int $start, ?int $length = null, ?string $encoding = null): string", f_mb_substr}, {"mb_str_split(string $string, int $length = 1, ?string $encoding = null): array", f_mb_str_split},
    {"mb_strpos(string $haystack, string $needle, int $offset = 0, ?string $encoding = null): int|false", f_mb_strpos}, {"mb_check_encoding(string $value, ?string $encoding = null): bool", f_mb_check_encoding},
    {"mb_str_pad(string $string, int $length, string $pad_string = \" \", int $pad_type = STR_PAD_RIGHT, ?string $encoding = null): string", f_mb_str_pad},
    {"chr(int $codepoint): string", f_chr}, {"ord(string $character): int", f_ord}, {"bin2hex(string $string): string", f_bin2hex}, {"hex2bin(string $string): string|false", f_hex2bin}, {"base64_encode(string $string): string", f_base64_encode}, {"base64_decode(string $string, bool $strict = false): string|false", f_base64_decode},
    {"urlencode(string $string): string", f_urlencode}, {"rawurlencode(string $string): string", f_rawurlencode}, {"urldecode(string $string): string", f_urldecode}, {"rawurldecode(string $string): string", f_rawurldecode},
    {"http_build_query(array $data, string $numeric_prefix = \"\", ?string $arg_separator = null, int $encoding_type = PHP_QUERY_RFC1738): string", f_http_build_query}, {"parse_str(string $string, mixed &$result): void", f_parse_str}, {"parse_url(string $url, int $component = -1): array|string|int|false|null", f_parse_url},
    {"md5(string $string, bool $binary = false): string", f_md5}, {"sha1(string $string, bool $binary = false): string", f_sha1}, {"crc32(string $string): int", f_crc32}, {"hash(string $algo, string $data, bool $binary = false): string", f_hash},
    {"!uniqid(string $prefix = \"\", bool $more_entropy = false): string", f_uniqid}, {"!str_shuffle(string $string): string", f_str_shuffle},
    {"ctype_digit(mixed $text): bool", f_ctype_digit}, {"ctype_alpha(mixed $text): bool", f_ctype_alpha}, {"ctype_alnum(mixed $text): bool", f_ctype_alnum}, {"ctype_upper(mixed $text): bool", f_ctype_upper}, {"ctype_lower(mixed $text): bool", f_ctype_lower}, {"ctype_space(mixed $text): bool", f_ctype_space},
    {"ctype_xdigit(mixed $text): bool", f_ctype_xdigit}, {"ctype_punct(mixed $text): bool", f_ctype_punct}, {"ctype_print(mixed $text): bool", f_ctype_print}, {"ctype_graph(mixed $text): bool", f_ctype_graph}, {"ctype_cntrl(mixed $text): bool", f_ctype_cntrl},
    {"sprintf(string $format, mixed ...$values): string", f_sprintf}, {"!printf(string $format, mixed ...$values): int", f_printf}, {"vsprintf(string $format, array $values): string", f_vsprintf}, {"!vprintf(string $format, array $values): int", f_vprintf},
    // values as text
    {"!print(string $value): int", f_print}, {"!print_r(mixed $value, bool $return = false): string|true", f_print_r}, {"!var_dump(mixed $value, mixed ...$values): void", f_var_dump}, {"!var_export(mixed $value, bool $return = false): ?string", f_var_export},
    {"!ob_start(): bool", f_ob_start}, {"!ob_get_clean(): string|false", f_ob_get_clean}, {"!ob_get_flush(): string|false", f_ob_get_flush}, {"!ob_end_clean(): bool", f_ob_end_clean}, {"!ob_end_flush(): bool", f_ob_end_flush}, {"!ob_clean(): bool", f_ob_clean}, {"!ob_flush(): bool", f_ob_flush},
    {"!ob_get_contents(): string|false", f_ob_get_contents}, {"!ob_get_length(): int|false", f_ob_get_length}, {"!ob_get_level(): int", f_ob_get_level}, {"!flush(): void", f_flush},
    {"!json_encode(mixed $value, int $flags = 0, int $depth = 512): string|false", f_json_encode}, {"!json_decode(string $json, ?bool $associative = null, int $depth = 512, int $flags = 0): mixed", f_json_decode}, {"!json_validate(string $json, int $depth = 512, int $flags = 0): bool", f_json_validate},
    {"!json_last_error(): int", f_json_last_error}, {"!json_last_error_msg(): string", f_json_last_error_msg}, {"serialize(mixed $value): string", f_serialize}, {"unserialize(string $data, array $options = []): mixed", f_unserialize},
    // arrays
    {"count(array $value, int $mode = COUNT_NORMAL): int", f_count}, {"sizeof(array $value, int $mode = COUNT_NORMAL): int", f_count}, {"array_keys(array $array, mixed $filter_value = undef, bool $strict = false): array", f_array_keys}, {"array_values(array $array): array", f_array_values},
    {"array_merge(array ...$arrays): array", f_array_merge}, {"array_merge_recursive(array ...$arrays): array", f_array_merge_recursive}, {"array_replace(array $array, array ...$replacements): array", f_array_replace}, {"array_replace_recursive(array $array, array ...$replacements): array", f_array_replace_recursive},
    {"array_combine(array $keys, array $values): array", f_array_combine}, {"array_flip(array $array): array", f_array_flip}, {"array_fill(int $start_index, int $count, mixed $value): array", f_array_fill}, {"array_fill_keys(array $keys, mixed $value): array", f_array_fill_keys},
    {"array_pad(array $array, int $length, mixed $value): array", f_array_pad}, {"range(string|int|float $start, string|int|float $end, int|float $step = 1): array", f_range}, {"in_array(mixed $needle, array $haystack, bool $strict = false): bool", f_in_array},
    {"array_search(mixed $needle, array $haystack, bool $strict = false): string|int|false", f_array_search}, {"array_key_exists(mixed $key, array $array): bool", f_array_key_exists}, {"key_exists(mixed $key, array $array): bool", f_array_key_exists},
    {"array_key_first(array $array): int|string|null", f_array_key_first}, {"array_key_last(array $array): int|string|null", f_array_key_last}, {"array_first(array $array): mixed", f_array_first}, {"array_last(array $array): mixed", f_array_last}, {"reset(array $array): mixed", f_reset}, {"end(array $array): mixed", f_end},
    {"!array_push(array &$array, mixed ...$values): int", f_array_push}, {"!array_pop(array &$array): mixed", f_array_pop}, {"!array_shift(array &$array): mixed", f_array_shift}, {"!array_unshift(array &$array, mixed ...$values): int", f_array_unshift},
    {"array_slice(array $array, int $offset, ?int $length = null, bool $preserve_keys = false): array", f_array_slice}, {"!array_splice(array &$array, int $offset, ?int $length = null, mixed $replacement = []): array", f_array_splice}, {"array_reverse(array $array, bool $preserve_keys = false): array", f_array_reverse},
    {"array_unique(array $array, int $flags = SORT_STRING): array", f_array_unique}, {"array_count_values(array $array): array", f_array_count_values}, {"array_column(array $array, int|string|null $column_key, int|string|null $index_key = null): array", f_array_column},
    {"array_chunk(array $array, int $length, bool $preserve_keys = false): array", f_array_chunk}, {"array_diff(array $array, array ...$arrays): array", f_array_diff}, {"array_diff_key(array $array, array ...$arrays): array", f_array_diff_key}, {"array_diff_assoc(array $array, array ...$arrays): array", f_array_diff_assoc},
    {"array_intersect(array $array, array ...$arrays): array", f_array_intersect}, {"array_intersect_key(array $array, array ...$arrays): array", f_array_intersect_key}, {"array_intersect_assoc(array $array, array ...$arrays): array", f_array_intersect_assoc},
    {"array_is_list(array $array): bool", f_array_is_list}, {"array_change_key_case(array $array, int $case = CASE_LOWER): array", f_array_change_key_case}, {"!array_rand(array $array, int $num = 1): int|string|array", f_array_rand}, {"!shuffle(array &$array): true", f_shuffle},
    {"!sort(array &$array, int $flags = SORT_REGULAR): true", f_sort}, {"!rsort(array &$array, int $flags = SORT_REGULAR): true", f_rsort}, {"!asort(array &$array, int $flags = SORT_REGULAR): true", f_asort}, {"!arsort(array &$array, int $flags = SORT_REGULAR): true", f_arsort},
    {"!ksort(array &$array, int $flags = SORT_REGULAR): true", f_ksort}, {"!krsort(array &$array, int $flags = SORT_REGULAR): true", f_krsort}, {"!natsort(array &$array): true", f_natsort}, {"!natcasesort(array &$array): true", f_natcasesort}, {"!_takes_ref(mixed $function): bool", f_takes_ref},
    // time
    {"!time(): int", f_time}, {"!microtime(bool $as_float = false): string|float", f_microtime}, {"!hrtime(bool $as_number = false): array|int|float", f_hrtime},
    // those that call functions of the program are made in ph: here nothing in C ever waits for ph
#define PH(...) {#__VA_ARGS__, NULL}
    PH(fn array_map($callback, $array, ...$arrays) {
        $r = [];
        if ($arrays) {
            $n = count($array); $l = [array_values($array)];
            foreach ($arrays as $a) { $l[] = array_values($a); $n = max($n, count($a)) }
            for ($i = 0; $i < $n; $i++) { $v = []; foreach ($l as $a) $v[] = $a[$i]; $r[] = $callback === null ? $v : $callback(...$v) }
            return $r
        }
        if ($callback === null) return $array;
        foreach ($array as $k: $v) $r[$k] = $callback($v);
        return $r
    }),
    PH(fn array_filter($array, $callback = null, $mode = 0) {
        $r = [];
        if ($mode < 0 || $mode > 2) throw error("ValueError", "array_filter(): Argument #3 (\$mode) must be one of ARRAY_FILTER_USE_VALUE, ARRAY_FILTER_USE_KEY, or ARRAY_FILTER_USE_BOTH");
        if ($callback === null) { foreach ($array as $k: $v) if ($v) $r[$k] = $v }
        else if ($mode == 2) { foreach ($array as $k: $v) if ($callback($k)) $r[$k] = $v }
        else if ($mode == 1) { foreach ($array as $k: $v) if ($callback($v, $k)) $r[$k] = $v }
        else foreach ($array as $k: $v) if ($callback($v)) $r[$k] = $v;
        return $r
    }),
    PH(fn array_reduce($array, $callback, $initial = null) { foreach ($array as $v) $initial = $callback($initial, $v); return $initial }),
    PH(fn array_walk(ref $array, $callback, $arg = null) {
        $own = _takes_ref($callback);
        foreach ($array as $k: $v) if ($own) $callback(ref $array[$k], $k, $arg); else $callback($v, $k, $arg);
        return true
    }),
    PH(fn array_find($array, $callback) { foreach ($array as $k: $v) if ($callback($v, $k)) return $v; return null }),
    PH(fn array_find_key($array, $callback) { foreach ($array as $k: $v) if ($callback($v, $k)) return $k; return null }),
    PH(fn array_any($array, $callback) { foreach ($array as $k: $v) if ($callback($v, $k)) return true; return false }),
    PH(fn array_all($array, $callback) { foreach ($array as $k: $v) if (!$callback($v, $k)) return false; return true }),
    PH(fn usort(ref $array, $callback) {
        $a = array_values($array); $n = count($a);
        for ($w = 1; $w < $n; $w *= 2) {
            $b = [];
            for ($i = 0; $i < $n; $i += 2 * $w) {
                $l = $i; $m = min($i + $w, $n); $r = $m; $e = min($i + 2 * $w, $n);
                while ($l < $m && $r < $e) if ($callback($a[$l], $a[$r]) > 0) $b[] = $a[$r++]; else $b[] = $a[$l++];
                while ($l < $m) $b[] = $a[$l++];
                while ($r < $e) $b[] = $a[$r++];
            }
            $a = $b;
        }
        $array = $a;
        return true
    }),
    PH(fn uasort(ref $array, $callback) { $a = $array; $k = array_keys($a); usort(ref $k, fn($x, $y) => $callback($a[$x], $a[$y])); $r = []; foreach ($k as $i) $r[$i] = $a[$i]; $array = $r; return true }),
    PH(fn uksort(ref $array, $callback) { $a = $array; $k = array_keys($a); usort(ref $k, $callback); $r = []; foreach ($k as $i) $r[$i] = $a[$i]; $array = $r; return true }),
    PH(fn array_udiff($array, ...$rest) {
        $callback = array_pop(ref $rest); $r = [];
        foreach ($array as $k: $v) { $in = false; foreach ($rest as $a) foreach ($a as $w) if (!$in && $callback($v, $w) == 0) $in = true; if (!$in) $r[$k] = $v }
        return $r
    }),
    PH(fn array_uintersect($array, ...$rest) {
        $callback = array_pop(ref $rest); $r = [];
        foreach ($array as $k: $v) { $all = true; foreach ($rest as $a) { $in = false; foreach ($a as $w) if (!$in && $callback($v, $w) == 0) $in = true; if (!$in) $all = false } if ($all) $r[$k] = $v }
        return $r
    }),
    PH(fn call_user_func($callback, ...$args) { return $callback(...$args) }),
    PH(fn call_user_func_array($callback, $args) { return $callback(...$args) }),
#undef PH
    {"!channel(int $size = 1): mixed", f_channel}, {"!Channel.send(object $this, mixed $value, ?float $timeout = null): void", f_ch_send}, {"!Channel.recv(object $this, ?float $timeout = null): mixed", f_ch_recv},
    {"!Channel.close(object $this): void", f_ch_close}, {"!Channel.closed(object $this): bool", f_ch_closed}, {"!Channel.count(object $this): int", f_ch_count},
    {"!exit(string|int $status = 0): void", f_exit}, {"!die(string|int $status = 0): void", f_exit},
};
