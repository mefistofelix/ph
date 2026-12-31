// The functions of the library that need the code of others. It is included by ph.c after stdlib.c, and only where those libraries are
// (PH_X). Their sources are in deps/, compiled into the executable: Taskfile.yml says how.

#define PCRE2_CODE_UNIT_WIDTH 8
#define PCRE2_STATIC
#include "pcre2.h"
#include "sqlite3.h"
#include "turso.h"
#include "timelib.h"
#define CURL_DISABLE_DEPRECATION // the names of PHP
#include <locale.h>
#include "curl/curl.h"
#include "zlib.h"
#include "archive.h"
#include "archive_entry.h"
#include "bzlib.h"
#include "zstd.h"
#include "lzma.h"
#include "brotli/decode.h"
#include "brotli/encode.h"
#include "avif/avif.h"
#include "llhttp.h"
#include "libtcc.h"
#include "ares.h"
#include "ares_dns_record.h"
#include "nghttp2/nghttp2.h"
#include "yaml.h"
#ifdef _WIN32
#include <wincrypt.h>
#undef X509_NAME // of OpenSSL is another thing
#undef X509_EXTENSIONS
#undef PKCS7_ISSUER_AND_SERIAL
#undef PKCS7_SIGNER_INFO
#undef OCSP_REQUEST
#undef OCSP_RESPONSE
#endif
#pragma clang diagnostic ignored "-W#warnings"
#include "openssl/ssl.h"
#include "openssl/err.h"
#include "openssl/x509v3.h"
#include "openssl/aes.h"
#include "openssl/rand.h"
#include "ngtcp2/ngtcp2.h"
#include "ngtcp2/ngtcp2_crypto.h"
#include "ngtcp2/ngtcp2_crypto_boringssl.h"
#include "nghttp3/nghttp3.h"

typedef struct { Th *th; const struct CurlLib *l; CURLM *m; uv_timer_t tick; } Curls; // the transfers of a thread, with one of the two curls
struct Stdx { struct Zone *zones; timelib_tzinfo *zone; Value regex; pcre2_match_context *match; pcre2_jit_stack *stack; int wrong; Type *pdo, *query, *stream, *proc, *handle, *socket, *node, *tokens, *xpath; Value io_error, std[3], heads; uv_loop_t *uv; uv_async_t always; Curls curls[2];  struct Eye *eyes; void *look, *peer; char *spare, *wire; size_t nspare; X509_STORE *roots; Str *line; char *burst; struct Http *soon, *next; ares_channel_t *dns; uv_timer_t dns_tick; struct Watch *dns_on; Value dns_how; }; // what each thread has. eyes: see Door
static struct Stdx *stdx_of(Th *th) { struct Std *s = std_of(th); if (!s->x) s->x = keep(th, sizeof *s->x); return s->x; }

// --------------------------------------------------------------------------- dates: timelib, as in PHP

typedef struct Zone { struct Zone *next; timelib_tzinfo *tz; } Zone;
static _Thread_local Th *date_vm; // timelib does not hand it to zone_get
static timelib_tzinfo *zone_get(const char *name, const timelib_tzdb *db, int *error) { // read once
    struct Stdx *x = stdx_of(date_vm);
    for (Zone *z = x->zones; z; z = z->next) if (!cmp_text(z->tz->name, strlen(z->tz->name), name, strlen(name), true)) return z->tz;
    timelib_tzinfo *tz = timelib_parse_tzfile(name, db, error);
    if (tz) { Zone *z = keep(date_vm, sizeof *z); *z = (Zone){x->zones, tz}; x->zones = z; }
    return tz;
}
static timelib_tzinfo *zone_now(Th *th) { // the one of date_default_timezone_set
    struct Stdx *x = stdx_of(th);
    date_vm = th;
    if (!x->zone) x->zone = zone_get("UTC", timelib_builtin_db(), &(int){0});
    return x->zone;
}
static timelib_time *date_at(Th *th, i64 at, bool local) {
    timelib_time *t = timelib_time_ctor();
    if (!local) { timelib_unixtime2gmt(t, at); return t; }
    t->tz_info = zone_now(th); t->zone_type = TIMELIB_ZONETYPE_ID;
    timelib_unixtime2local(t, at);
    return t;
}
static i64 now_or(Value *v) { return v->t == T_INT ? v->i : (i64)time(NULL); }
static const char *const day_names[] = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};
static const char *const month_names[] = {"January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December"};
static int beat(i64 at) { i64 b = (at % 86400 + 3600) * 10; return (int)((b < 0 ? b + 864000 : b) / 864 % 1000); } // Swatch time
static Value date_text(Th *th, Str *format, timelib_time *t, bool local) {
    Str *s = str_new(th, "", 0);
    timelib_time_offset *o = local ? timelib_get_time_zone_info(t->sse, t->tz_info) : NULL;
    int away = o ? o->offset : 0, h = abs(away / 3600), m = abs(away % 3600 / 60), day = (int)t->d, hour = t->h % 12 ? (int)t->h % 12 : 12;
    char sign = away < 0 ? '-' : '+';
    timelib_sll week, week_year;
    timelib_isoweek_from_date(t->y, t->m, t->d, &week, &week_year);
    const char *name = day_names[timelib_day_of_week(t->y, t->m, t->d)], *month = month_names[t->m - 1], *minus = t->y < 0 ? "-" : "";
    for (u32 i = 0; i < format->len; i++) {
        char b[100], c = format->s[i];
        #define P(...) snprintf(b, sizeof b, __VA_ARGS__); break
        switch (c) {
            case 'd': P("%02d", day);
            case 'D': P("%.3s", name);
            case 'j': P("%d", day);
            case 'l': P("%s", name);
            case 'S': P("%s", day / 10 == 1 ? "th" : day % 10 == 1 ? "st" : day % 10 == 2 ? "nd" : day % 10 == 3 ? "rd" : "th");
            case 'w': P("%d", (int)timelib_day_of_week(t->y, t->m, t->d));
            case 'N': P("%d", (int)timelib_iso_day_of_week(t->y, t->m, t->d));
            case 'z': P("%d", (int)timelib_day_of_year(t->y, t->m, t->d));
            case 'W': P("%02d", (int)week);
            case 'o': P("%lld", (long long)week_year);
            case 'F': P("%s", month);
            case 'm': P("%02d", (int)t->m);
            case 'M': P("%.3s", month);
            case 'n': P("%d", (int)t->m);
            case 't': P("%d", (int)timelib_days_in_month(t->y, t->m));
            case 'L': P("%d", timelib_days_in_month(t->y, 2) == 29);
            case 'y': P("%02d", (int)(t->y % 100));
            case 'Y': P("%s%04lld", minus, llabs(t->y));
            case 'x': P("%s%04lld", t->y >= 10000 ? "+" : minus, llabs(t->y));
            case 'X': P("%s%04lld", t->y < 0 ? "-" : "+", llabs(t->y));
            case 'a': P("%s", t->h >= 12 ? "pm" : "am");
            case 'A': P("%s", t->h >= 12 ? "PM" : "AM");
            case 'B': P("%03d", beat(t->sse));
            case 'g': P("%d", hour);
            case 'G': P("%d", (int)t->h);
            case 'h': P("%02d", hour);
            case 'H': P("%02d", (int)t->h);
            case 'i': P("%02d", (int)t->i);
            case 's': P("%02d", (int)t->s);
            case 'u': P("%06d", (int)t->us);
            case 'v': P("%03d", (int)(t->us / 1000));
            case 'I': P("%d", o ? (int)o->is_dst : 0);
            case 'p': if (!o || !strcmp(o->abbr, "UTC") || !strcmp(o->abbr, "Z")) { P("Z"); } [[fallthrough]];
            case 'P': P("%c%02d:%02d", sign, h, m);
            case 'O': P("%c%02d%02d", sign, h, m);
            case 'T': P("%s", o ? o->abbr : "GMT");
            case 'e': P("%s", o ? t->tz_info->name : "UTC");
            case 'Z': P("%d", away);
            case 'c': P("%04lld-%02d-%02dT%02d:%02d:%02d%c%02d:%02d", (long long)t->y, (int)t->m, day, (int)t->h, (int)t->i, (int)t->s, sign, h, m);
            case 'r': P("%.3s, %02d %.3s %04lld %02d:%02d:%02d %c%02d%02d", name, day, month, (long long)t->y, (int)t->h, (int)t->i, (int)t->s, sign, h, m);
            case 'U': P("%lld", (long long)t->sse);
            case '\\': if (i + 1 < format->len) c = format->s[++i]; [[fallthrough]];
            default: s = str_add(th, s, &c, 1); continue;
        }
        #undef P
        s = str_puts(th, s, b);
    }
    if (o) timelib_time_offset_dtor(o);
    timelib_time_dtor(t);
    return STR(s);
}
STD(date) { return date_text(th, v->s, date_at(th, now_or(v + 1), true), true); }
STD(gmdate) { return date_text(th, v->s, date_at(th, now_or(v + 1), false), false); }
STD(idate) {
    if (v->s->len != 1) RAISE("ValueError", "(): Argument #1 ($format) must be one character");
    if (!strchr("BdhHiILmNosStUwWyYzZ" "jngG", *v->s->s) || *v->s->s == 'S') RAISE("ValueError", "(): Argument #1 ($format) must be a valid date format token");
    Value s = date_text(th, v->s, date_at(th, now_or(v + 1), true), true);
    i64 k = strtoll(s.s->s, NULL, 10);
    drop(th, s);
    return INT(k);
}
static Value date_int(timelib_time *t) { int over; i64 at = timelib_date_to_int(t, &over); timelib_time_dtor(t); return over ? NO : INT(at); }
STD(strtotime) {
    if (!v->s->len) return NO;
    timelib_error_container *errors;
    timelib_time *now = date_at(th, now_or(v + 1), true), *t = timelib_strtotime(v->s->s, v->s->len, &errors, timelib_builtin_db(), zone_get);
    bool bad = errors->error_count;
    timelib_error_container_dtor(errors);
    if (!bad) { timelib_fill_holes(t, now, TIMELIB_NO_CLONE); timelib_update_ts(t, zone_now(th)); }
    timelib_time_dtor(now);
    if (bad) { timelib_time_dtor(t); return NO; }
    return date_int(t);
}
static Value make_time(Th *th, Value *v, bool local) {
    timelib_time *t = date_at(th, (i64)time(NULL), local);
    timelib_sll *to[] = {&t->h, &t->i, &t->s, &t->m, &t->d, &t->y};
    for (int i = 0; i < 6; i++) if (v[i].t == T_INT) *to[i] = i < 5 || v[i].i < 0 || v[i].i > 100 ? v[i].i : v[i].i + (v[i].i < 70 ? 2000 : 1900);
    timelib_update_ts(t, local ? zone_now(th) : NULL);
    return date_int(t);
}
STD(mktime) { return make_time(th, v, true); }
STD(gmmktime) { return make_time(th, v, false); }
STD(checkdate) { return BOOL(v[2].i >= 1 && v[2].i <= 32767 && timelib_valid_date(v[2].i, v->i, v[1].i)); }
STD(getdate) {
    i64 at = now_or(v);
    timelib_time *t = date_at(th, at, true);
    Arr *a = arr_new(th);
    int day = (int)timelib_day_of_week(t->y, t->m, t->d);
    #define PUT(name, x) arr_put(th, a, name, x)
    PUT("seconds", INT(t->s)); PUT("minutes", INT(t->i)); PUT("hours", INT(t->h)); PUT("mday", INT(t->d)); PUT("wday", INT(day)); PUT("mon", INT(t->m)); PUT("year", INT(t->y));
    PUT("yday", INT(timelib_day_of_year(t->y, t->m, t->d))); PUT("weekday", str_lit(th, day_names[day])); PUT("month", str_lit(th, month_names[t->m - 1]));
    set(th, arr_slot(th, a, 0, NULL), INT(at));
    timelib_time_dtor(t);
    return ARR(a);
}
STD(localtime) {
    static const char *const names[] = {"tm_sec", "tm_min", "tm_hour", "tm_mday", "tm_mon", "tm_year", "tm_wday", "tm_yday", "tm_isdst"};
    timelib_time *t = date_at(th, now_or(v), true);
    i64 x[] = {t->s, t->i, t->h, t->d, t->m - 1, t->y - 1900, timelib_day_of_week(t->y, t->m, t->d), timelib_day_of_year(t->y, t->m, t->d), t->dst};
    Arr *a = arr_new(th);
    for (int i = 0; i < 9; i++) if (v[1].i) PUT(names[i], INT(x[i])); else arr_push(th, a, INT(x[i]));
    timelib_time_dtor(t);
    return ARR(a);
}
STD(date_default_timezone_get) { return str_lit(th, zone_now(th)->name); }
STD(date_default_timezone_set) {
    zone_now(th);
    timelib_tzinfo *tz = timelib_timezone_id_is_valid(v->s->s, timelib_builtin_db()) ? zone_get(v->s->s, timelib_builtin_db(), &(int){0}) : NULL;
    if (tz) stdx_of(th)->zone = tz;
    return BOOL(tz != NULL);
}
STD(timezone_identifiers_list) {
    static const char *const places[] = {"Africa/", "America/", "Antarctica/", "Arctic/", "Asia/", "Atlantic/", "Australia/", "Europe/", "Indian/", "Pacific/", "UTC"};
    const timelib_tzdb *db = timelib_builtin_db();
    int k;
    const timelib_tzdb_index_entry *all = timelib_timezone_identifiers_list(db, &k);
    Arr *a = arr_new(th);
    for (int i = 0; i < k; i++) if (db->data[all[i].pos + 5] == 1) for (u32 j = 0; j < 11; j++) if (!strncmp(all[i].id, places[j], strlen(places[j]))) { arr_push(th, a, str_lit(th, all[i].id)); break; }
    return ARR(a);
}
static Value parsed_date(Th *th, timelib_time *t, timelib_error_container *e) {
    Arr *a = arr_new(th);
    const struct { const char *name; i64 v; } parts[] = {{"year", t->y}, {"month", t->m}, {"day", t->d}, {"hour", t->h}, {"minute", t->i}, {"second", t->s}};
    for (int i = 0; i < 6; i++) PUT(parts[i].name, parts[i].v == TIMELIB_UNSET ? NO : INT(parts[i].v));
    PUT("fraction", t->us == TIMELIB_UNSET ? NO : FLT((double)t->us / 1e6));
    for (int k = 0; k < 2; k++) {
        int many = k ? e->error_count : e->warning_count;
        timelib_error_message *m = k ? e->error_messages : e->warning_messages;
        Arr *l = arr_new(th);
        for (int i = 0; i < many; i++) set(th, arr_slot(th, l, m[i].position, NULL), str_lit(th, m[i].message));
        PUT(k ? "error_count" : "warning_count", INT(many)); PUT(k ? "errors" : "warnings", ARR(l));
    }
    timelib_error_container_dtor(e);
    PUT("is_localtime", BOOL(t->is_localtime));
    if (t->is_localtime) {
        PUT("zone_type", INT(t->zone_type));
        if (t->zone_type != TIMELIB_ZONETYPE_ID) { PUT("zone", INT(t->z)); PUT("is_dst", BOOL(t->dst)); }
        if (t->zone_type != TIMELIB_ZONETYPE_OFFSET && t->tz_abbr) PUT("tz_abbr", str_lit(th, t->tz_abbr));
        if (t->zone_type == TIMELIB_ZONETYPE_ID && t->tz_info) PUT("tz_id", str_lit(th, t->tz_info->name));
    }
    if (t->have_relative) {
        Arr *all = a;
        timelib_rel_time *r = &t->relative;
        a = arr_new(th);
        PUT("year", INT(r->y)); PUT("month", INT(r->m)); PUT("day", INT(r->d)); PUT("hour", INT(r->h)); PUT("minute", INT(r->i)); PUT("second", INT(r->s));
        if (r->have_weekday_relative) PUT("weekday", INT(r->weekday));
        if (r->have_special_relative && r->special.type == 1) PUT("weekdays", INT(r->special.amount));
        if (r->first_last_day_of) PUT(r->first_last_day_of == 1 ? "first_day_of_month" : "last_day_of_month", YES);
        arr_put(th, all, "relative", ARR(a));
        a = all;
    }
    timelib_time_dtor(t);
    return ARR(a);
}
STD(date_parse) { timelib_error_container *e; date_vm = th; timelib_time *t = timelib_strtotime(v->s->s, v->s->len, &e, timelib_builtin_db(), zone_get); return parsed_date(th, t, e); }
STD(date_parse_from_format) { timelib_error_container *e; date_vm = th; timelib_time *t = timelib_parse_from_format(v->s->s, v[1].s->s, v[1].s->len, &e, timelib_builtin_db(), zone_get); return parsed_date(th, t, e); }

#undef PUT

// --------------------------------------------------------------------------- regular expressions: PCRE2, as in PHP. A wrong pattern is an error, not a warning
// Its tables of Unicode also serve the mb_ functions that change case.

typedef struct Regex { pcre2_code *re; pcre2_match_data *found; const char **names; u32 groups; bool utf; } Regex; // names: of each group, or null
typedef struct { Regex *x; Str *s; size_t at, *o; u32 how; int n; } Hunt; // for the matches in s. o: where each group begins and ends, n of them are known
enum { PATTERN_ORDER = 1, SET_ORDER = 2, OFFSETS = 256, AS_NULL = 512, REGEXES = 4096 };
static void regex_free(Th *th, struct Stdx *x) {
    if (x->regex.t == T_ARR) EACH(x->regex.a, i, v) { Regex *r = (Regex *)(intptr_t)v->i; pcre2_code_free(r->re); pcre2_match_data_free(r->found); unmem(th, r->names); unmem(th, r); }
    set(th, &x->regex, NIL);
}
static Regex *regex_get(Th *th, Str *s) { // NULL: the error is in th
    struct Stdx *x = stdx_of(th);
    Value key = STR(s), err = NIL;
    if (x->regex.t == T_ARR) { Value *v = arr_at(x->regex.a, str_hash(s), s); if (v) return (Regex *)(intptr_t)v->i; }
    if (x->regex.t != T_ARR || x->regex.a->count >= REGEXES) { regex_free(th, x); x->regex = ARR(arr_new(th)); }
    if (!x->match) {
        x->match = pcre2_match_context_create(NULL);
        pcre2_set_match_limit(x->match, 1000000);
        x->stack = pcre2_jit_stack_create(32 << 10, 1 << 20, NULL);
        if (x->stack) pcre2_jit_stack_assign(x->match, NULL, x->stack);
    }
    #define WRONG(...) do { err = error_new(th, "ValueError", __VA_ARGS__); goto bad; } while (0)
    const char *p = s->s, *end = p + s->len, *q;
    while (p < end && strchr(" \t\n\r\v\f", *p)) p++;
    if (p >= end) WRONG("(): Empty regular expression");
    char open = *p++, close = open;
    if (is_digit(open) || (low((u8)open) >= 'a' && low((u8)open) <= 'z') || open == '\\' || !open) WRONG("(): Delimiter must not be alphanumeric, backslash, or NUL byte");
    if ((q = strchr("([{< )]}>", open)) && open != ' ' && q[5]) close = q[5];
    int in = 1;
    for (q = p; q < end; q++) {
        if (*q == '\\' && q + 1 < end) q++;
        else if (*q == close && (open == close || !--in)) break;
        else if (*q == open) in++;
    }
    if (q >= end) WRONG("(): No ending %sdelimiter '%c' found", open == close ? "" : "matching ", close);
    u32 how = 0, extra = 0;
    for (const char *m = q + 1; m < end; m++) switch (*m) {
        case 'i': how |= PCRE2_CASELESS; break;
        case 'm': how |= PCRE2_MULTILINE; break;
        case 'n': how |= PCRE2_NO_AUTO_CAPTURE; break;
        case 's': how |= PCRE2_DOTALL; break;
        case 'x': how |= PCRE2_EXTENDED; break;
        case 'A': how |= PCRE2_ANCHORED; break;
        case 'D': how |= PCRE2_DOLLAR_ENDONLY; break;
        case 'U': how |= PCRE2_UNGREEDY; break;
        case 'u': how |= PCRE2_UTF | PCRE2_UCP | PCRE2_NEVER_BACKSLASH_C; break;
        case 'J': how |= PCRE2_DUPNAMES; break;
        case 'r': extra |= PCRE2_EXTRA_CASELESS_RESTRICT; break;
        case 'S': case 'X': case ' ': case '\n': case '\r': break;
        case 0: WRONG("(): NUL byte is not a valid modifier");
        default: WRONG("(): Unknown modifier '%c'", *m);
    }
    int code; size_t at;
    pcre2_compile_context *c = pcre2_compile_context_create(NULL);
    pcre2_set_compile_extra_options(c, extra);
    pcre2_code *re = pcre2_compile((PCRE2_SPTR)p, (size_t)(q - p), how, &code, &at, c);
    pcre2_compile_context_free(c);
    if (!re) {
        char text[256];
        pcre2_get_error_message(code, (PCRE2_UCHAR *)text, sizeof text);
        WRONG("(): Compilation failed: %s at offset %zu", code == PCRE2_ERROR_BACKSLASH_C_CALLER_DISABLED ? "using \\C is incompatible with the 'u' modifier" : text, at);
    }
    pcre2_jit_compile(re, PCRE2_JIT_COMPLETE); // where it cannot, pcre2_match does without
    Regex *r = mem(th, NULL, sizeof *r);
    u32 named, size;
    PCRE2_SPTR name;
    pcre2_pattern_info(re, PCRE2_INFO_CAPTURECOUNT, &r->groups); r->groups++;
    pcre2_pattern_info(re, PCRE2_INFO_NAMECOUNT, &named); pcre2_pattern_info(re, PCRE2_INFO_NAMEENTRYSIZE, &size); pcre2_pattern_info(re, PCRE2_INFO_NAMETABLE, &name);
    r->re = re; r->found = pcre2_match_data_create_from_pattern(re, NULL); r->utf = how & PCRE2_UTF;
    r->names = mem(th, NULL, r->groups * sizeof *r->names);
    memset(r->names, 0, r->groups * sizeof *r->names);
    for (; named--; name += size) r->names[name[0] << 8 | name[1]] = (const char *)name + 2;
    set(th, arr_slot(th, x->regex.a, str_hash(key.s), key.s), INT((i64)(intptr_t)r));
    return r;
bad:
    set(th, &th->err, err);
    th->failed = true;
    return NULL;
    #undef WRONG
}
static Hunt hunt(Th *th, Regex *x, Str *s, size_t at) { stdx_of(th)->wrong = 0; return (Hunt){.x = x, .s = s, .at = at, .o = pcre2_get_ovector_pointer(x->found), .how = x->utf ? 0 : PCRE2_NO_UTF_CHECK}; }
static bool hunted(Th *th, Hunt *h) { // the next match. After an empty one it looks in the same place for one that is not
    struct Stdx *x = stdx_of(th);
    const u32 again = PCRE2_NOTEMPTY_ATSTART | PCRE2_ANCHORED;
    for (;;) {
        h->n = pcre2_match(h->x->re, (PCRE2_SPTR)h->s->s, h->s->len, h->at, h->how, h->x->found, x->match);
        if (h->n >= 0 && h->o[1] < h->o[0]) h->n = PCRE2_ERROR_INTERNAL; // \K in a lookahead
        if (h->n >= 0) { h->at = h->o[1]; h->how = PCRE2_NO_UTF_CHECK | (h->o[0] == h->o[1] ? again : 0); return true; }
        if (h->n != PCRE2_ERROR_NOMATCH) {
            x->wrong = h->n == PCRE2_ERROR_MATCHLIMIT ? 2 : h->n == PCRE2_ERROR_RECURSIONLIMIT ? 3 : h->n == PCRE2_ERROR_BADUTFOFFSET ? 5 : h->n == PCRE2_ERROR_JIT_STACKLIMIT ? 6 : h->n <= PCRE2_ERROR_UTF8_ERR1 && h->n >= PCRE2_ERROR_UTF8_ERR21 ? 4 : 1;
            return false;
        }
        if (!(h->how & again) || h->at >= h->s->len) return false;
        h->at++;
        while (h->x->utf && h->at < h->s->len && (h->s->s[h->at] & 0xC0) == 0x80) h->at++;
        h->how = PCRE2_NO_UTF_CHECK;
    }
}
static Value cut(Th *th, Hunt *h, size_t from, size_t to, i64 flags) { // a piece of the text, with its place if asked. from PCRE2_UNSET: a group that took no part
    bool none = from == PCRE2_UNSET;
    Value s = !none ? TXT(h->s->s + from, to - from) : flags & AS_NULL ? NIL : TXT("", 0);
    if (!(flags & OFFSETS)) return s;
    Arr *a = arr_new(th);
    arr_push(th, a, s);
    arr_push(th, a, INT(none ? -1 : (i64)from));
    return ARR(a);
}
static Value group(Th *th, Hunt *h, u32 i, i64 flags) { bool known = i < (u32)h->n; return cut(th, h, known ? h->o[2 * i] : PCRE2_UNSET, known ? h->o[2 * i + 1] : 0, flags); }
static Value groups(Th *th, Hunt *h, i64 flags) {
    Arr *a = arr_new(th);
    for (u32 i = 0; i < (flags & AS_NULL ? h->x->groups : (u32)h->n); i++) {
        const char *name = h->x->names[i];
        Value v = group(th, h, i, flags);
        if (name && ((i < (u32)h->n && h->o[2 * i] != PCRE2_UNSET) || !arr_get(a, name))) arr_put(th, a, name, copy(v)); // with the same name twice, the one that is there
        set(th, arr_slot(th, a, a->next, NULL), v);
    }
    const char *mark = (const char *)pcre2_get_mark(h->x->found);
    if (mark) arr_put(th, a, "MARK", str_lit(th, mark));
    return ARR(a);
}
static Value preg_find(Th *th, Value *v, bool all) {
    Regex *x = regex_get(th, v->s);
    if (!x) return NIL;
    i64 flags = v[3].i, order = flags & 255, at = v[4].i, len = v[1].s->len, k = 0;
    if (all ? order > SET_ORDER : order != 0) RAISE("ValueError", "(): Argument #4 ($flags) must be a PREG_* constant");
    Arr *r = arr_new(th);
    at = at < -len ? 0 : at < 0 ? at + len : at;
    if (at > len) { set(th, v + 2, ARR(r)); stdx_of(th)->wrong = 1; return NO; }
    Hunt h = hunt(th, x, v[1].s, (size_t)at);
    bool sets = all && order == SET_ORDER;
    if (all && !sets) for (u32 i = 0; i < x->groups; i++) arr_push(th, r, ARR(arr_new(th)));
    while ((all || !k) && hunted(th, &h)) {
        k++;
        if (sets) arr_push(th, r, groups(th, &h, flags));
        else if (all) for (u32 i = 0; i < x->groups; i++) arr_push(th, r->v[i].a, group(th, &h, i, flags));
        else { drop(th, ARR(r)); r = groups(th, &h, flags).a; }
    }
    if (all && !sets) {
        Arr *named = arr_new(th);
        for (u32 i = 0; i < x->groups; i++) { if (x->names[i]) arr_put(th, named, x->names[i], copy(r->v[i])); set(th, arr_slot(th, named, named->next, NULL), copy(r->v[i])); }
        drop(th, ARR(r));
        r = named;
    }
    set(th, v + 2, ARR(r));
    return stdx_of(th)->wrong ? NO : INT(k);
}
STD(preg_match) { return preg_find(th, v, false); }
STD(preg_match_all) { return preg_find(th, v, true); }
static Str *preg_put(Th *th, Str *pattern, Str *with, Str *in, i64 limit, i64 *count) { // NULL: it did not go well. in is dropped
    Regex *x = regex_get(th, pattern);
    if (!x) { drop(th, STR(in)); return NULL; }
    Hunt h = hunt(th, x, in, 0);
    Str *s = NULL;
    size_t last = 0;
    for (; limit && hunted(th, &h); limit--) {
        s = str_add(th, s ? s : str_new(th, "", 0), in->s + last, h.o[0] - last);
        for (const char *p = with->s, *end = p + with->len, *q; p < end; p = q) { // $1 ${1} \1; \\ and \$ are one character
            if (*p == '\\' && p + 1 < end && (p[1] == '\\' || p[1] == '$')) { s = str_add(th, s, p + 1, 1); q = p + 2; continue; }
            if (*p == '\\' || *p == '$') {
                bool brace = *p == '$' && p + 1 < end && p[1] == '{';
                q = p + 1 + brace;
                if (q < end && is_digit(*q)) {
                    u32 k = (u32)(*q++ - '0');
                    if (q < end && is_digit(*q)) k = k * 10 + (u32)(*q++ - '0');
                    if (!brace || (q < end && *q == '}')) { q += brace; if (k < (u32)h.n && h.o[2 * k] != PCRE2_UNSET) s = str_add(th, s, in->s + h.o[2 * k], h.o[2 * k + 1] - h.o[2 * k]); continue; }
                }
            }
            for (q = p + 1; q < end && *q != '\\' && *q != '$';) q++;
            s = str_add(th, s, p, (size_t)(q - p));
        }
        last = h.o[1];
        ++*count;
    }
    if (stdx_of(th)->wrong) { if (s) drop(th, STR(s)); drop(th, STR(in)); return NULL; }
    if (!s) return in;
    s = str_add(th, s, in->s + last, in->len - last);
    drop(th, STR(in));
    return s;
}
static Value preg_all(Th *th, Value *v, bool filter) {
    if (v->t == T_STR && v[1].t == T_ARR) RAISE("TypeError", "(): Argument #1 ($pattern) must be of type array when argument #2 ($replacement) is an array, string given");
    bool many = v[2].t == T_ARR;
    Value none = TXT("", 0), one = v[2];
    Arr *r = arr_new(th);
    i64 total = 0;
    for (u32 i = 0; i < (many ? v[2].a->n : 1) && !th->failed; i++) {
        Value *in = many ? val_at(v[2].a, i) : &one;
        if (in->t == T_UNDEF) continue;
        Str *s = to_str(th, in);
        i64 k = 0;
        u32 at = 0;
        if (v->t == T_STR) s = preg_put(th, v->s, v[1].s, s, v[3].i, &k);
        else EACH(v->a, j, p) {
            Value *w = v + 1;
            if (w->t == T_ARR) { while (at < w->a->n && val_at(w->a, at)->t == T_UNDEF) at++; w = at < w->a->n ? val_at(w->a, at++) : &none; }
            Str *pattern = to_str(th, p), *with = to_str(th, w);
            if (s) s = preg_put(th, pattern, with, s, v[3].i, &k);
            drop(th, STR(pattern)); drop(th, STR(with));
        }
        total += k;
        if (s && filter && !k) { drop(th, STR(s)); s = NULL; }
        if (!s) continue;
        Str *key = NULL; i64 n = 0;
        if (many) n = key_of(v[2].a, i, &key);
        set(th, arr_slot(th, r, n, key), STR(s));
    }
    drop(th, none);
    set(th, v + 4, INT(total));
    if (many) return ARR(r);
    Value x = r->count ? copy(*val_at(r, 0)) : NIL;
    drop(th, ARR(r));
    return x;
}
STD(preg_replace) { return preg_all(th, v, false); }
STD(preg_filter) { return preg_all(th, v, true); }
STD(preg_sets) { // each match as [begin, end, groups]: for the functions that call back
    Regex *x = regex_get(th, v->s);
    if (!x) return NIL;
    Arr *r = arr_new(th);
    Hunt h = hunt(th, x, v[1].s, 0);
    for (i64 k = v[2].i; k && hunted(th, &h); k--) {
        Arr *m = arr_new(th);
        arr_push(th, m, INT((i64)h.o[0])); arr_push(th, m, INT((i64)h.o[1])); arr_push(th, m, groups(th, &h, v[3].i));
        arr_push(th, r, ARR(m));
    }
    if (!stdx_of(th)->wrong) return ARR(r);
    drop(th, ARR(r));
    return NIL;
}
STD(preg_split) {
    Regex *x = regex_get(th, v->s);
    if (!x) return NIL;
    enum { NO_EMPTY = 1, DELIM = 2 };
    i64 left = v[2].i ? v[2].i : -1, flags = v[3].i, more = flags & 4 ? OFFSETS : 0;
    Arr *r = arr_new(th);
    Hunt h = hunt(th, x, v[1].s, 0);
    size_t last = 0;
    while ((left == -1 || left > 1) && hunted(th, &h)) {
        if (!(flags & NO_EMPTY) || h.o[0] != last) { arr_push(th, r, cut(th, &h, last, h.o[0], more)); if (left != -1) left--; }
        for (u32 i = 1; flags & DELIM && i < (u32)h.n; i++) if (!(flags & NO_EMPTY) || h.o[2 * i] != h.o[2 * i + 1]) arr_push(th, r, group(th, &h, i, more));
        last = h.o[1];
    }
    if (stdx_of(th)->wrong) { drop(th, ARR(r)); return NO; }
    if (!(flags & NO_EMPTY) || last < h.s->len) arr_push(th, r, cut(th, &h, last, h.s->len, more));
    return ARR(r);
}
STD(preg_grep) {
    Regex *x = regex_get(th, v->s);
    if (!x) return NIL;
    Arr *r = arr_new(th);
    EACH(v[1].a, i, e) {
        Str *s = to_str(th, e);
        Hunt h = hunt(th, x, s, 0);
        bool yes = hunted(th, &h);
        drop(th, STR(s));
        if (stdx_of(th)->wrong) { drop(th, ARR(r)); return NO; }
        if (yes != (v[2].i & 1)) arr_keep(th, r, v[1].a, i);
    }
    return ARR(r);
}
STD(preg_quote) {
    Str *s = str_new(th, "", 0);
    for (u32 i = 0; i < v->s->len; i++) {
        char c = v->s->s[i];
        if (!c) { s = str_add(th, s, "\\000", 4); continue; }
        if (strchr(".\\+*?[^]$(){}=!<>|:-#", c) || (v[1].t == T_STR && v[1].s->len && c == *v[1].s->s)) s = str_add(th, s, "\\", 1);
        s = str_add(th, s, &c, 1);
    }
    return STR(s);
}
STD(preg_last_error) { return INT(stdx_of(th)->wrong); }
STD(preg_last_error_msg) {
    static const char *const messages[] = {"No error", "Internal error", "Backtrack limit exhausted", "Recursion limit exhausted", "Malformed UTF-8 characters, possibly incorrectly encoded", "The offset did not correspond to the beginning of a valid UTF-8 code point", "JIT stack exhausted"};
    return str_lit(th, messages[stdx_of(th)->wrong]);
}
static Value cased(Th *th, Str *s, const char *pattern, const char *with) { // PCRE2 changes case while it replaces
    Str *p = str_new(th, pattern, strlen(pattern));
    Regex *x = regex_get(th, p);
    drop(th, STR(p));
    size_t room = s->len + 64, len = room;
    Str *r = str_new(th, NULL, room);
    int e;
    while ((e = pcre2_substitute(x->re, (PCRE2_SPTR)s->s, s->len, 0, PCRE2_SUBSTITUTE_GLOBAL | PCRE2_SUBSTITUTE_EXTENDED | PCRE2_SUBSTITUTE_OVERFLOW_LENGTH, x->found, NULL, (PCRE2_SPTR)with, PCRE2_ZERO_TERMINATED, (PCRE2_UCHAR *)r->s, &len)) == PCRE2_ERROR_NOMEMORY) { drop(th, STR(r)); r = str_new(th, NULL, room = len); }
    Value out = e < 0 ? TXT(s->s, s->len) : TXT(r->s, len); // what is not UTF-8 stays as it is
    drop(th, STR(r));
    return out;
}
enum { UPPER_ONE = 66 }; // the first ones become one letter
static const char *const upper_of[] = { // the letters that PCRE2 does not make upper case by itself: those with more than one lower case, then those that become two
    "\u0131", "I", "\u017F", "S", "\u00B5", "\u039C", "\u03BC", "\u039C", "\u03B9", "\u0399", "\u0345", "\u0399", "\u1FBE", "\u0399", "\u03B2", "\u0392", "\u03D0", "\u0392", "\u03B5", "\u0395", "\u03F5", "\u0395", "\u03B8", "\u0398", "\u03D1", "\u0398", "\u03BA", "\u039A", "\u03F0", "\u039A", "\u03C0", "\u03A0", "\u03D6", "\u03A0", "\u03C1", "\u03A1", "\u03F1", "\u03A1", "\u03C3", "\u03A3", "\u03C2", "\u03A3", "\u03C6", "\u03A6", "\u03D5", "\u03A6", "\u03C9", "\u03A9", "\u1E9B", "\u1E60", "\u01C6", "\u01C4", "\u01C5", "\u01C4", "\u01C9", "\u01C7", "\u01C8", "\u01C7", "\u01CC", "\u01CA", "\u01CB", "\u01CA", "\u01F3", "\u01F1", "\u01F2", "\u01F1",
    "\u00DF", "SS", "\u0149", "\u02BCN", "\u01F0", "J\u030C", "\u0390", "\u0399\u0308\u0301", "\u03B0", "\u03A5\u0308\u0301", "\u0587", "\u0535\u0552", "\uFB00", "FF", "\uFB01", "FI", "\uFB02", "FL", "\uFB03", "FFI",
    "\uFB04", "FFL", "\uFB05", "ST", "\uFB06", "ST"};
static Value upper(Th *th, Str *s, bool two) { // two: also those that become two letters
    Str *r = str_new(th, "", 0);
    u32 done = 0;
    for (u32 i = 0; i < s->len; i++) if (s->s[i] & 0x80) for (u32 k = 0; k < (two ? sizeof upper_of / sizeof *upper_of : UPPER_ONE); k += 2) {
        size_t n = strlen(upper_of[k]);
        if (n > s->len - i || memcmp(s->s + i, upper_of[k], n)) continue;
        r = str_add(th, str_add(th, r, s->s + done, i - done), upper_of[k + 1], strlen(upper_of[k + 1]));
        done = i + (u32)n;
    }
    r = str_add(th, r, s->s + done, s->len - done);
    Value v = cased(th, r, "/.+/su", "\\U$0");
    drop(th, STR(r));
    return v;
}
static Value capital(Th *th, Str *s, const char *pattern) { // the first group in upper case, the second in lower case
    Str *p = str_new(th, pattern, strlen(pattern)), *r = str_new(th, "", 0);
    Hunt h = hunt(th, regex_get(th, p), s, 0);
    drop(th, STR(p));
    size_t done = 0;
    while (hunted(th, &h)) {
        Value a = TXT(s->s + h.o[2], h.o[3] - h.o[2]), b = TXT(s->s + h.o[4], h.o[5] - h.o[4]), big = upper(th, a.s, false), small = cased(th, b.s, "/.+/su", "\\L$0");
        r = str_add(th, str_add(th, str_add(th, r, s->s + done, h.o[0] - done), big.s->s, big.s->len), small.s->s, small.s->len);
        done = h.o[1];
        drop(th, a); drop(th, b); drop(th, big); drop(th, small);
    }
    return STR(str_add(th, r, s->s + done, s->len - done));
}
STD(mb_strtoupper) { return upper(th, v->s, true); }
STD(mb_strtolower) { return cased(th, v->s, "/.+/su", "\\L$0"); }
STD(mb_ucfirst) { return capital(th, v->s, "/^(.)()/su"); }
STD(mb_lcfirst) { return cased(th, v->s, "/^./su", "\\l$0"); }
STD(mb_convert_case) { i64 how = v[1].i & 3; return how == 0 ? upper(th, v->s, v[1].i == 0) : how == 1 ? f_mb_strtolower(th, 1, v) : how == 2 ? capital(th, v->s, "/(\\p{L})([\\p{L}\\p{M}\\p{N}'\\x{2019}]*)/u") : f_mb_strtolower(th, 1, v); }

static void uv_end(Th *th);
static void stdx_end(Th *th) { // before the VM goes away
    struct Stdx *x = th->std ? th->std->x : NULL;
    if (!x) return;
    uv_end(th);
    for (Zone *z = x->zones; z; z = z->next) timelib_tzinfo_dtor(z->tz);
    regex_free(th, x);
    pcre2_match_context_free(x->match);
    pcre2_jit_stack_free(x->stack);
}

// ------------------------------------------------------------------- databases: PDO, as in PHP. Two drivers: SQLite, and Turso, the same in Rust
// A database is asked here, at once: most answers take less than the way to another thread and back. But if somebody else is writing in it only the coroutine waits, not its thread.

typedef struct Db { const struct Driver *of; void *db; const void *root; i64 mode; double wait; bool here, asked; int code; char *why; } Db; // wait: seconds, for who writes. here: without leaving the thread. code, why: the last error
typedef struct { void *s; Mem *db; int at; bool busy; i64 mode, column, changed; Value names, bound; bool ready; } Query; // at: what the last step gave; 0: it has not run. busy: a coroutine waits for it. bound, ready: for a driver that forgets the values when it begins again
enum { WRONG = -1, A_ROW = 1, NO_MORE, TAKEN, LATER }; // of a step. TAKEN: by who writes, from the beginning again. LATER: it goes on
typedef struct Driver { // false, or WRONG, if it went wrong: then code and why are set
    const char *name, *(*version)(void);
    bool (*open)(Db *d, const char *path);
    void (*close)(Db *d);
    void *(*prepare)(Db *d, const char *sql, size_t n, size_t *end); // one command; end: where it ends. NULL with code 0: there was none
    int (*step)(Query *q);
    void (*reset)(Query *q), (*end)(Query *q);
    int (*columns)(Query *q), (*find)(Query *q, const char *name);
    bool (*bind)(Th *th, Query *q, int at, Value *x, i64 kind, i64 i); // kind: 0 null, 1 the integer i, 2 text or float, 3 blob
    Value (*value)(Th *th, Query *q, int i), (*title)(Th *th, Query *q, int i);
    i64 (*last)(Db *d);
    bool (*in)(Db *d);                        // a transaction
} Driver;
#define DB(v) ((Db *)THING(v))
#define QUERY(v) ((Query *)THING(v))
#define DRIVER(q) (DB(MEM((q)->db))->of)
static uv_loop_t *uv(Th *th);
static void handle_free(uv_handle_t *h);
static bool db_bad(Db *d, int code, const char *why) { free(d->why); d->code = code; d->why = strdup(why); return false; }

// ---- SQLite
static bool lite_bad(Db *d) { return db_bad(d, sqlite3_errcode(d->db) & 255, sqlite3_errmsg(d->db)); }
static int lite_busy(void *x, int n) { Db *d = x; if (!d->here) { d->asked = true; return 0; } sqlite3_sleep(1); return n < d->wait * 1000; } // it asks only if to wait makes sense
static bool lite_open(Db *d, const char *path) {
    sqlite3 *db;
    bool ok = !sqlite3_open_v2(path, &db, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | (strncmp(path, "file:", 5) ? 0 : SQLITE_OPEN_URI), NULL);
    d->db = db;
    if (ok) sqlite3_busy_handler(db, lite_busy, d); else lite_bad(d);
    return ok;
}
static void lite_close(Db *d) { sqlite3_close_v2(d->db); }
static void *lite_prepare(Db *d, const char *sql, size_t n, size_t *end) {
    sqlite3_stmt *s = NULL;
    const char *rest = sql;
    d->code = 0;
    while (!s && rest < sql + n) if (sqlite3_prepare_v2(d->db, rest, (int)(sql + n - rest), &s, &rest)) { lite_bad(d); return NULL; } // comments give none
    *end = (size_t)(rest - sql);
    return s;
}
static int lite_step(Query *q) {
    Db *d = DB(MEM(q->db));
    d->asked = false;
    int e = sqlite3_step(q->s);
    if (e == SQLITE_ROW) return A_ROW;
    if (e == SQLITE_DONE) q->changed = sqlite3_changes64(d->db); else lite_bad(d);
    sqlite3_reset(q->s);
    return e == SQLITE_DONE ? NO_MORE : e == SQLITE_BUSY && d->asked ? TAKEN : WRONG;
}
static void lite_reset(Query *q) { sqlite3_reset(q->s); }
static void lite_end(Query *q) { sqlite3_finalize(q->s); }
static int lite_columns(Query *q) { return sqlite3_column_count(q->s); }
static int lite_find(Query *q, const char *name) { return sqlite3_bind_parameter_index(q->s, name); }
static bool lite_bind(Th *th, Query *q, int at, Value *x, i64 kind, i64 i) {
    int e = kind == 0 ? sqlite3_bind_null(q->s, at) : kind == 1 ? sqlite3_bind_int64(q->s, at, i) : x->t == T_FLT ? sqlite3_bind_double(q->s, at, x->d)
        : kind == 3 ? sqlite3_bind_blob64(q->s, at, x->s->s, x->s->len, SQLITE_TRANSIENT) : sqlite3_bind_text64(q->s, at, x->s->s, x->s->len, SQLITE_TRANSIENT, SQLITE_UTF8);
    return !e || lite_bad(DB(MEM(q->db)));
}
static Value lite_value(Th *th, Query *q, int i) {
    switch (sqlite3_column_type(q->s, i)) {
    case SQLITE_NULL: return NIL;
    case SQLITE_INTEGER: return INT(sqlite3_column_int64(q->s, i));
    case SQLITE_FLOAT: return FLT(sqlite3_column_double(q->s, i));
    }
    const char *p = sqlite3_column_blob(q->s, i);
    return TXT(p ? p : "", (size_t)sqlite3_column_bytes(q->s, i));
}
static Value lite_title(Th *th, Query *q, int i) { return str_lit(th, sqlite3_column_name(q->s, i)); }
static i64 lite_last(Db *d) { return sqlite3_last_insert_rowid(d->db); }
static bool lite_in(Db *d) { return !sqlite3_get_autocommit(d->db); }

// ---- Turso
static int turso_bad(Db *d, turso_status_code_t e, const char *why) { // with the numbers of SQLite
    static const u8 codes[] = {[TURSO_BUSY] = SQLITE_BUSY, [TURSO_INTERRUPT] = SQLITE_INTERRUPT, [TURSO_BUSY_SNAPSHOT] = SQLITE_BUSY, [TURSO_ERROR] = SQLITE_ERROR, [TURSO_MISUSE] = SQLITE_MISUSE, [TURSO_CONSTRAINT] = SQLITE_CONSTRAINT,
        [TURSO_READONLY] = SQLITE_READONLY, [TURSO_DATABASE_FULL] = SQLITE_FULL, [TURSO_NOTADB] = SQLITE_NOTADB, [TURSO_CORRUPT] = SQLITE_CORRUPT, [TURSO_IOERR] = SQLITE_IOERR};
    db_bad(d, e < sizeof codes && codes[e] ? codes[e] : SQLITE_ERROR, why ? why : e == TURSO_BUSY ? "database is locked" : "unknown error");
    turso_str_deinit(why);
    return WRONG;
}
static bool turso_open(Db *d, const char *path) {
    const char *why = NULL;
    const turso_database_t *root = NULL;
    turso_connection_t *db = NULL;
    turso_status_code_t e = turso_database_new(&(turso_database_config_t){.async_io = 1, .path = path}, &root, &why);
    if (!e) while ((e = turso_database_open(d->root = root, &why)) == TURSO_IO); // what it reads is there already: it has only to go on
    if (!e) e = turso_database_connect(root, &db, &why);
    d->db = db;
    return !e || turso_bad(d, e, why) > 0;
}
static void turso_close(Db *d) { if (d->db) { turso_connection_close(d->db, NULL); turso_connection_deinit(d->db); } if (d->root) turso_database_deinit(d->root); }
static void *turso_prepare(Db *d, const char *sql, size_t n, size_t *end) {
    const char *why = NULL;
    turso_statement_t *s = NULL;
    d->code = 0;
    *end = n;
    turso_status_code_t e = turso_connection_prepare_first(d->db, sql, &s, end, &why);
    if (e) turso_bad(d, e, why);
    return s;
}
static void turso_reset(Query *q) { turso_statement_reset(q->s, NULL); q->ready = false; }
static int turso_step(Query *q) {
    const char *why = NULL;
    Db *d = DB(MEM(q->db));
    turso_status_code_t e;
    double since = 0;
    if (!q->ready && q->bound.t == T_ARR) EACH(q->bound.a, i, x) {
        size_t n = (size_t)key_at(q->bound.a, i).i;
        if (x->t == T_NULL) turso_statement_bind_positional_null(q->s, n);
        else if (x->t == T_INT) turso_statement_bind_positional_int(q->s, n, x->i);
        else if (x->t == T_FLT) turso_statement_bind_positional_double(q->s, n, x->d);
        else if (x->t == T_STR) turso_statement_bind_positional_text(q->s, n, x->s->s, x->s->len);
        else turso_statement_bind_positional_blob(q->s, n, x->a->v->s->s, x->a->v->s->len);
    }
    q->ready = true;
    for (int n = 1; (e = turso_statement_step(q->s, &why)) == TURSO_IO; n++) { // it read, it wrote, or it waits for others: it does not say which. If it is long the other coroutines go on
        if ((e = turso_statement_run_io(q->s, &why))) break;
        if (n % 32) continue;
        if (!since) since = ph_now();
        if (!d->here && ph_now() - since > 0.002) return LATER;
        if (ph_now() - since > d->wait) { e = TURSO_BUSY; break; }
    }
    if (e == TURSO_ROW) return A_ROW;
    if (e == TURSO_DONE) q->changed = turso_statement_n_change(q->s); else turso_bad(d, e, why);
    turso_reset(q);
    return e == TURSO_DONE ? NO_MORE : e == TURSO_BUSY ? TAKEN : WRONG;
}
static void turso_end(Query *q) { turso_statement_finalize(q->s, NULL); turso_statement_deinit(q->s); }
static int turso_columns(Query *q) { return (int)turso_statement_column_count(q->s); }
static int turso_find(Query *q, const char *name) { i64 i = turso_statement_named_position(q->s, name); return i > 0 ? (int)i : 0; }
static bool turso_bind(Th *th, Query *q, int at, Value *x, i64 kind, i64 i) { // the next step gives them; a blob is alone in an array
    if (at < 1 || at > turso_statement_parameters_count(q->s)) return db_bad(DB(MEM(q->db)), SQLITE_RANGE, "column index out of range");
    Value v = kind == 0 ? NIL : kind == 1 ? INT(i) : copy(*x);
    if (kind == 3 && v.t == T_STR) { Arr *a = arr_new(th); arr_push(th, a, v); v = ARR(a); }
    if (q->bound.t != T_ARR) q->bound = ARR(arr_new(th));
    set(th, arr_slot(th, q->bound.a, at, NULL), v);
    q->ready = false;
    return true;
}
static Value turso_value(Th *th, Query *q, int i) {
    size_t n = (size_t)i;
    switch (turso_statement_row_value_kind(q->s, n)) {
    case TURSO_TYPE_INTEGER: return INT(turso_statement_row_value_int(q->s, n));
    case TURSO_TYPE_REAL: return FLT(turso_statement_row_value_double(q->s, n));
    case TURSO_TYPE_TEXT: case TURSO_TYPE_BLOB: { const char *p = turso_statement_row_value_bytes_ptr(q->s, n); return TXT(p ? p : "", (size_t)turso_statement_row_value_bytes_count(q->s, n)); }
    default: return NIL;
    }
}
static Value turso_title(Th *th, Query *q, int i) { const char *s = turso_statement_column_name(q->s, (size_t)i); Value r = str_lit(th, s ? s : ""); turso_str_deinit(s); return r; }
static i64 turso_last(Db *d) { return turso_connection_last_insert_rowid(d->db); }
static bool turso_in(Db *d) { return !turso_connection_get_autocommit(d->db); }

static const Driver drivers[] = {
    {"sqlite", sqlite3_libversion, lite_open, lite_close, lite_prepare, lite_step, lite_reset, lite_end, lite_columns, lite_find, lite_bind, lite_value, lite_title, lite_last, lite_in},
    {"turso", turso_version, turso_open, turso_close, turso_prepare, turso_step, turso_reset, turso_end, turso_columns, turso_find, turso_bind, turso_value, turso_title, turso_last, turso_in},
};

// ---- PDO
enum { BY_NAME = 2, BY_NUMBER, BY_BOTH, AS_OBJECT, ONE_COLUMN = 7, PAIRS = 12, IN_GROUPS = 0x10000, UNIQUE = 0x30000 };
static Value db_error(Th *th, const char *state, const char *what, int code, const char *text) { // the fields of PDOException
    Value e = what ? error_new(th, "PDOException", "SQLSTATE[%s]: %s: %d %s", state, what, code, text) : error_new(th, "PDOException", "SQLSTATE[%s] [%d] %s", state, code, text);
    Arr *info = arr_new(th);
    arr_push(th, info, str_lit(th, state)); arr_push(th, info, INT(code)); arr_push(th, info, str_lit(th, text));
    arr_put(th, e.a, "code", str_lit(th, state)); arr_put(th, e.a, "errorInfo", ARR(info));
    th->failed = true;
    return e;
}
static Value db_wrong(Th *th, Db *d) {
    switch (d->code) {
    case SQLITE_CONSTRAINT: return db_error(th, "23000", "Integrity constraint violation", d->code, d->why);
    case SQLITE_TOOBIG: return db_error(th, "22001", "String data, right truncated", d->code, d->why);
    case SQLITE_INTERRUPT: return db_error(th, "01002", "Disconnect error", d->code, d->why);
    case SQLITE_NOTFOUND: return db_error(th, "42S02", "Base table or view not found", d->code, d->why);
    }
    return db_error(th, "HY000", "General error", d->code, d->why);
}
static void db_end(Th *th, void *p) { Db *d = p; d->of->close(d); free(d->why); give(th, d, sizeof *d); }
static void query_end(Th *th, void *p) { Query *q = p; if (q->s) DRIVER(q)->end(q); drop(th, q->names); drop(th, q->bound); drop(th, MEM(q->db)); give(th, q, sizeof *q); }
static bool query_step(Query *q) { // to the next row, or to the end. False: it failed
    DB(MEM(q->db))->here = true;
    return (q->at = DRIVER(q)->step(q)) == A_ROW || q->at == NO_MORE;
}
static Value query_row(Th *th, Query *q, i64 mode, int from) { // from: the first column, those before are the name of a group
    const Driver *of = DRIVER(q);
    int n = of->columns(q);
    if (mode == ONE_COLUMN) return of->value(th, q, (int)q->column);
    if (q->names.t != T_ARR) { q->names = ARR(arr_new(th)); for (int i = 0; i < n; i++) arr_push(th, q->names.a, of->title(th, q, i)); }
    Arr *r = arr_make(th, (u32)n);
    for (int i = from; i < n; i++) {
        Value x = of->value(th, q, i);
        i64 k; Str *s;
        if (mode != BY_NUMBER) { key_norm(q->names.a->v + i, &k, &s); set(th, arr_slot(th, r, k, s), mode == BY_BOTH ? copy(x) : x); }
        if (mode == BY_NUMBER) arr_push(th, r, x);
        else if (mode == BY_BOTH) { if (arr_at(r, i, NULL)) drop(th, x); else set(th, arr_slot(th, r, i, NULL), x); }
    }
    return ARR(r);
}
static const char *query_mode(Query *q, i64 *mode, Value *with, bool all) { // what is wrong with it
    i64 how = *mode & 0xFFFF, groups = *mode & ~0xFFFFll;
    if (!how) how = q->mode & 0xFFFF;
    if (!(how >= BY_NAME && how <= AS_OBJECT) && how != ONE_COLUMN && how != PAIRS) return "must be a fetch mode that ph has: PDO.FETCH_ASSOC, FETCH_NUM, FETCH_BOTH, FETCH_OBJ, FETCH_COLUMN, FETCH_KEY_PAIR";
    if (groups && (!all || how == PAIRS || (groups != IN_GROUPS && groups != UNIQUE))) return "cannot be used here with FETCH_GROUP or FETCH_UNIQUE";
    if (how == ONE_COLUMN && (!with || with->t == T_INT)) q->column = with ? with->i : *mode & 0xFFFF ? groups != 0 : q->column;
    *mode = how | groups;
    return NULL;
}
static Value query_all(Th *th, Query *q, i64 mode) {
    const Driver *of = DRIVER(q);
    i64 groups = mode & ~0xFFFFll, how = mode & 0xFFFF;
    int n = of->columns(q);
    Arr *r = arr_new(th);
    if (n && how == ONE_COLUMN && (q->column < 0 || q->column >= n)) { drop(th, ARR(r)); RAISE("ValueError", "Invalid column index"); }
    if (n && how == PAIRS && n != 2) { drop(th, ARR(r)); RAISE("PDOException", "SQLSTATE[HY000]: General error: PDO.FETCH_KEY_PAIR fetch mode requires the result set to contain exactly 2 columns."); }
    while (q->at == A_ROW) {
        if (!groups && how != PAIRS) arr_push(th, r, query_row(th, q, how, 0));
        else {
            i64 k; Str *s;
            Value name = of->value(th, q, 0), x = how == PAIRS ? of->value(th, q, 1) : query_row(th, q, how, 1);
            if (name.t != T_INT) set(th, &name, STR(to_str(th, &name)));
            key_norm(&name, &k, &s);
            Value *at = arr_slot(th, r, k, s);
            if (groups == IN_GROUPS) arr_push(th, writable(th, at), x); else set(th, at, x);
            drop(th, name);
        }
        if (!query_step(q)) { drop(th, ARR(r)); return db_wrong(th, DB(MEM(q->db))); }
    }
    return ARR(r);
}
static Value query_each(Th *th, void *p) { return query_all(th, p, ((Query *)p)->mode); }
static Value query_bind(Th *th, Query *q, Value key, Value *x, i64 kind) { // key: from 1, or a name with or without :
    int at = 0;
    if (key.t == T_INT) at = (int)key.i;
    else {
        char b[200];
        snprintf(b, sizeof b, "%s%s", *key.s->s == ':' ? "" : ":", key.s->s);
        at = DRIVER(q)->find(q, b);
        if (!at) return db_error(th, "HY000", "General error", SQLITE_RANGE, "column index out of range");
    }
    if (x->t == T_ARR || x->t == T_FN || x->t == T_MEM) RAISE("TypeError", "a value of type %s cannot go into a query", type_names[x->t]);
    i64 i = x->i;
    if (x->t == T_NULL) kind = 0;
    else if (kind) kind = x->t == T_INT || x->t == T_BOOL || (kind == 1 && to_int(*x, &i)) ? 1 : kind == 1 ? 2 : kind;
    return DRIVER(q)->bind(th, q, at, x, kind, i) ? YES : db_wrong(th, DB(MEM(q->db)));
}
static Value query_new(Th *th, Mem *db, Str *sql, size_t *end) { // what it is of the text, from the beginning to end
    struct Stdx *x = stdx_of(th);
    Db *d = DB(MEM(db));
    void *s = d->of->prepare(d, sql->s, sql->len, end);
    if (d->code) return db_wrong(th, d);
    if (!x->query) x->query = thing_type(th, "PDOStatement", query_end, query_each, NULL);
    Query *q = take(th, sizeof *q);
    *q = (Query){.s = s, .db = copy(MEM(db)).m, .mode = d->mode};
    return thing(th, x->query, q);
}
typedef struct Run { uv_timer_t t; Th *th; PhTicket who; Value q, ok; Str *sql; size_t at; double until; u64 pause; } Run; // sql: other commands follow, from at. ok: what who asked gets. pause: ms, before another look
static void run_end(Th *th, Run *r) { drop(th, r->q); drop(th, r->ok); if (r->sql) drop(th, STR(r->sql)); }
static Value run_go(Th *th, Run *r) { // T_UNDEF: it is not over
    Query *q = QUERY(r->q);
    Db *d = DB(MEM(q->db));
    while (q->s) {
        d->here = false;
        int at = d->of->step(q);
        if (at == LATER) { r->pause = 0; return (Value){.t = T_UNDEF}; }
        if (at == TAKEN && ph_now() < r->until) { if (r->pause < 50) r->pause = r->pause * 2 + 1; return (Value){.t = T_UNDEF}; }
        q->at = at;
        if (at != A_ROW && at != NO_MORE) return db_wrong(th, d);
        if (!r->sql) break;
        if (at == A_ROW) continue;
        size_t end;
        d->of->end(q);
        q->s = d->of->prepare(d, r->sql->s + r->at, r->sql->len - r->at, &end);
        r->at += end;
        if (d->code) return db_wrong(th, d);
    }
    return r->ok.t == T_NULL ? INT(q->changed) : copy(r->ok);
}
static void run_again(uv_timer_t *t) {
    Run *r = (Run *)t;
    Th *th = r->th;
    bool here = task_at(th, r->who); // or it was cancelled
    Value v = here ? run_go(th, r) : NIL;
    if (v.t == T_UNDEF) { uv_timer_start(t, run_again, r->pause, 0); return; }
    if (here) ends(th, r->who, v); else if (QUERY(r->q)->s) DRIVER(QUERY(r->q))->reset(QUERY(r->q));
    QUERY(r->q)->busy = false;
    run_end(th, r);
    uv_close((uv_handle_t *)t, handle_free);
}
static Value run(Th *th, Value q, Str *sql, size_t at, Value ok) { // q and ok are taken
    Run one = {.th = th, .q = q, .ok = ok, .sql = sql ? copy(STR(sql)).s : NULL, .at = at, .until = ph_now() + DB(MEM(QUERY(q)->db))->wait}, *r;
    Value v = run_go(th, &one);
    if (v.t != T_UNDEF) { run_end(th, &one); return v; }
    *(r = malloc(sizeof *r)) = one;
    QUERY(q)->busy = true;
    r->who = ph_waits(th, -1);
    uv_timer_init(uv(th), &r->t);
    uv_timer_start(&r->t, run_again, r->pause, 0);
    return NIL;
}
static Value db_exec(Th *th, Mem *db, Value sql, Value ok) { // all the commands of the text
    size_t end = 0;
    Value q = query_new(th, db, sql.s, &end);
    return th->failed ? q : run(th, q, sql.s, end, ok);
}

static Value db_set(Th *th, Db *d, i64 what, Value *x) {
    if (what == 3) { if (x->t == T_INT && x->i == 2) return BOOL(1); RAISE("ValueError", "errors are always thrown: only PDO.ERRMODE_EXCEPTION"); }
    if (what == 19) { Query q = {.mode = BY_BOTH}; i64 mode = x->t == T_INT ? x->i : -1; const char *no = query_mode(&q, &mode, NULL, false); if (no) RAISE("ValueError", "(): Argument #2 ($value) %s", no); d->mode = mode; return BOOL(1); }
    if (what == 2 && x->t == T_INT) { d->wait = (double)x->i; return BOOL(1); }
    return BOOL(0);
}
STD(PDO) {
    struct Stdx *x = stdx_of(th);
    const char *dsn = v[0].s->s;
    if (!strchr(dsn, ':')) RAISE("PDOException", "PDO(): Argument #1 ($dsn) must be a valid data source name");
    const Driver *of = NULL;
    size_t len = (size_t)(strchr(dsn, ':') - dsn);
    for (size_t i = 0; i < sizeof drivers / sizeof *drivers; i++) if (len == strlen(drivers[i].name) && !memcmp(dsn, drivers[i].name, len)) of = drivers + i;
    if (!of) RAISE("PDOException", "could not find driver");
    Db *d = take(th, sizeof *d);
    *d = (Db){.of = of, .mode = BY_BOTH, .wait = 60};
    if (!of->open(d, dsn + len + 1)) { Value e = db_error(th, "HY000", NULL, d->code, d->why); db_end(th, d); return e; }
    if (!x->pdo) x->pdo = thing_type(th, "PDO", db_end, NULL, NULL);
    Value r = thing(th, x->pdo, d);
    if (v[3].t == T_ARR) EACH(v[3].a, i, o) { Value k = key_at(v[3].a, i), e = k.t == T_INT ? db_set(th, d, k.i, o) : NIL; if (th->failed) { drop(th, r); return e; } }
    return r;
}
STD(pdo_exec) {
    if (!v[1].s->len) RAISE("ValueError", "(): Argument #1 ($statement) must not be empty");
    return db_exec(th, v[0].m, v[1], NIL);
}
STD(pdo_prepare) { size_t end; if (!v[1].s->len) RAISE("ValueError", "(): Argument #1 ($query) must not be empty"); return query_new(th, v[0].m, v[1].s, &end); }
STD(pdo_query) {
    Value q = f_pdo_prepare(th, n, v);
    if (th->failed) return q;
    const char *no = v[2].t == T_INT ? query_mode(QUERY(q), &v[2].i, v[3].t == T_INT ? v + 3 : NULL, false) : NULL;
    if (no) { drop(th, q); RAISE("ValueError", "(): Argument #2 ($fetchMode) %s", no); }
    if (v[2].t == T_INT) QUERY(q)->mode = v[2].i;
    return run(th, q, NULL, 0, copy(q));
}
STD(pdo_last) { char b[24]; snprintf(b, sizeof b, "%lld", (long long)DB(v[0])->of->last(DB(v[0]))); return str_lit(th, b); }
static Value db_turn(Th *th, Value db, bool in, const char *what) { // a transaction begins, or ends
    if (in != DB(db)->of->in(DB(db))) RAISE("PDOException", in ? "There is no active transaction" : "There is already an active transaction");
    Value sql = str_lit(th, what), r = db_exec(th, db.m, sql, YES);
    drop(th, sql);
    return r;
}
STD(pdo_begin) { return db_turn(th, v[0], false, "BEGIN"); }
STD(pdo_commit) { return db_turn(th, v[0], true, "COMMIT"); }
STD(pdo_back) { return db_turn(th, v[0], true, "ROLLBACK"); }
STD(pdo_in) { return BOOL(DB(v[0])->of->in(DB(v[0]))); }
STD(pdo_quote) {
    if (memchr(v[1].s->s, 0, v[1].s->len)) RAISE("PDOException", "SQLite PDO.quote does not support null bytes");
    Str *s = str_new(th, "'", 1);
    for (u32 i = 0; i < v[1].s->len; i++) s = str_add(th, s, v[1].s->s[i] == '\'' ? "''" : v[1].s->s + i, 1 + (v[1].s->s[i] == '\''));
    return STR(str_add(th, s, "'", 1));
}
STD(pdo_get) {
    switch (v[1].i) {
    case 3: return INT(2);
    case 4: case 5: return str_lit(th, DB(v[0])->of->version());
    case 16: return str_lit(th, DB(v[0])->of->name);
    case 19: return INT(DB(v[0])->mode);
    }
    RAISE("PDOException", "SQLSTATE[IM001]: Driver does not support this function: driver does not support that attribute");
}
STD(pdo_set) { return db_set(th, DB(v[0]), v[1].i, v + 2); }

#define IDLE(q, v) Query *q = QUERY(v); if (q->busy) RAISE("Error", "another coroutine is using this statement")
STD(st_execute) {
    IDLE(q, v[0]);
    if (q->at == A_ROW) DRIVER(q)->reset(q);
    q->at = 0;
    if (v[1].t == T_ARR) EACH(v[1].a, i, x) {
        Value k = key_at(v[1].a, i), e = query_bind(th, q, k.t == T_INT ? INT(k.i + 1) : k, x, 2);
        if (th->failed) return e;
    }
    return run(th, copy(v[0]), NULL, 0, YES);
}
STD(st_bind) { IDLE(q, v[0]); if (q->at == A_ROW) { DRIVER(q)->reset(q); q->at = NO_MORE; } return query_bind(th, q, v[1], v + 2, v[3].i); }
static Value query_fetch(Th *th, Query *q, i64 mode) {
    const Driver *of = DRIVER(q);
    if (q->at != A_ROW) return NO;
    if ((mode & 0xFFFF) == ONE_COLUMN && (q->column < 0 || q->column >= of->columns(q))) RAISE("ValueError", "Invalid column index");
    Value r;
    if ((mode & 0xFFFF) == PAIRS) {
        if (of->columns(q) != 2) RAISE("PDOException", "SQLSTATE[HY000]: General error: PDO.FETCH_KEY_PAIR fetch mode requires the result set to contain exactly 2 columns.");
        i64 k; Str *s;
        Value name = of->value(th, q, 0);
        if (name.t != T_INT) set(th, &name, STR(to_str(th, &name)));
        key_norm(&name, &k, &s);
        r = ARR(arr_new(th));
        set(th, arr_slot(th, r.a, k, s), of->value(th, q, 1));
        drop(th, name);
    } else r = query_row(th, q, mode & 0xFFFF, 0);
    if (query_step(q)) return r;
    drop(th, r);
    return db_wrong(th, DB(MEM(q->db)));
}
STD(st_fetch) {
    i64 mode = v[1].i;
    const char *no = query_mode(QUERY(v[0]), &mode, NULL, false);
    if (no) RAISE("ValueError", "(): Argument #1 ($mode) %s", no);
    return query_fetch(th, QUERY(v[0]), mode);
}
STD(st_all) {
    i64 mode = v[1].i;
    const char *no = query_mode(QUERY(v[0]), &mode, v[2].t == T_INT ? v + 2 : NULL, true);
    if (no) RAISE("ValueError", "(): Argument #1 ($mode) %s", no);
    return query_all(th, QUERY(v[0]), mode);
}
STD(st_column) { QUERY(v[0])->column = v[1].i; return query_fetch(th, QUERY(v[0]), ONE_COLUMN); }
STD(st_object) { return query_fetch(th, QUERY(v[0]), AS_OBJECT); }
STD(st_mode) {
    i64 mode = v[1].i;
    const char *no = query_mode(QUERY(v[0]), &mode, v[2].t == T_INT ? v + 2 : NULL, false);
    if (no) RAISE("ValueError", "(): Argument #1 ($mode) %s", no);
    QUERY(v[0])->mode = mode;
    return BOOL(1);
}
STD(st_rows) { return INT(QUERY(v[0])->changed); }
STD(st_columns) { return INT(QUERY(v[0])->at ? DRIVER(QUERY(v[0]))->columns(QUERY(v[0])) : 0); }
STD(st_close) { IDLE(q, v[0]); DRIVER(q)->reset(q); q->at = NO_MORE; return BOOL(1); }

// ------------------------------------------------------------------- files, sockets, processes: the functions of PHP, on libuv

// A file cannot tell when it is ready, so its content is read and written by another thread while the other coroutines go on: see ph_job(). What only looks at names
// (is_file, rename, scandir) is done here. Sockets, pipes, consoles and processes are in the loop of libuv, that joins ours the first time somebody needs it.
// What libuv calls never runs ph code: it takes what came, and wakes who waits for it.
// What the world refuses gives false, as in PHP, and error_get_last() says why: ph has no warnings.

typedef struct Stream {
    union { uv_handle_t h; uv_stream_t s; uv_tcp_t tcp; uv_pipe_t pipe; uv_tty_t tty; };
    Th *th;
    enum { S_FILE, S_MEMORY, S_UV, S_DOOR, S_QUIC } kind;
    uv_file fd;
    char *b; size_t at, len, room;           // what was read and nobody has taken yet. Of a memory stream, all of it
    i64 pos;                                 // of a file: where what was read ends. Negative: it has no places
    enum { LINE, SOME, ALL, READY, MESSAGE } how; u64 want; size_t take; // what the reader wants: a line, anything there is, all that it said, a message of a WebSocket. take: what it gets
    _Atomic bool open;                       // of a door: who closes it can be another thread
    bool eof, read, write, append, busy, on, broken; // busy: a thread is using it. on: libuv is reading. broken: nothing can be written any more
    int wrong; u32 waiting;                  // waiting: connections that nobody has accepted
    PhTicket reader; double timeout;
    u32 left;                                // who needs this struct: the value, libuv
    char mode[8];
    struct Http *http; struct Ws *ws; struct Door *door; struct Site *site; // site: that takes the connections of a pipe
    struct StreamJob *line;                  // of a file: who writes while another does. They go in order
    struct Quic *quic;                       // of a connection of HTTP/3: only http_serve has them
    struct Tls *tls; SSL_CTX *keys; Value name; // keys: the certificates and what we want from the other, for TLS. name: of the other, for a client
} Stream;

// Sockets by themselves, without libuv: see Door
#ifdef _WIN32
#include <winternl.h>
#include <afunix.h>
#define NO_SOCKET INVALID_SOCKET
#define SOCK_WRONG uv_translate_sys_error(WSAGetLastError())
#define sock_close closesocket
static void sock_mine(uv_os_sock_t s) { SetHandleInformation((HANDLE)s, HANDLE_FLAG_INHERIT, 0); ioctlsocket(s, FIONBIO, &(u_long){1}); } // it never waits, and children do not get it
#define sock_again(s) // here SO_REUSEADDR would let others take the port
#define sock_limit(s, t) setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, (char *)&(DWORD){(DWORD)(t * 1000) + 1}, sizeof(DWORD))
#define uv_os_poll WSAPoll
static int sock_lend(uv_os_sock_t s) { HANDLE h, me = GetCurrentProcess(); return DuplicateHandle(me, (HANDLE)s, me, &h, 0, FALSE, DUPLICATE_SAME_ACCESS) ? _open_osfhandle((intptr_t)h, 0) : -1; } // as a number for a child
static uv_os_sock_t sock_given(int fd) { return (uv_os_sock_t)_get_osfhandle(fd); }
#define sock_back(fd)
#define sock_door(s)
static uv_os_sock_t sock_accept(uv_os_sock_t s) { // accept() here looks if somebody is there, and then waits: if another thread or process took them meanwhile it stays there, also if the socket never waits. This gives up
    if (WSAPoll(&(WSAPOLLFD){.fd = s, .events = POLLIN}, 1, 0) < 1) { WSASetLastError(WSAEWOULDBLOCK); return INVALID_SOCKET; }
    struct sockaddr_storage at;
    char names[2 * (sizeof at + 16)];
    int size = sizeof at, e = 0;
    DWORD n;
    OVERLAPPED o = {.hEvent = CreateEventA(NULL, TRUE, FALSE, NULL)};
    getsockname(s, (struct sockaddr *)&at, &size);
    SOCKET c = socket(at.ss_family, SOCK_STREAM, 0);
    if (!AcceptEx(s, c, names, 0, sizeof at + 16, sizeof at + 16, &n, &o) && (e = WSAGetLastError()) == WSA_IO_PENDING) {
        CancelIoEx((HANDLE)s, &o);
        e = WSAGetOverlappedResult(s, &o, &n, TRUE, &(DWORD){0}) ? 0 : WSAGetLastError(); // it may have come just now
    }
    CloseHandle(o.hEvent);
    if (!e) { setsockopt(c, SOL_SOCKET, SO_UPDATE_ACCEPT_CONTEXT, (char *)&s, sizeof s); return c; }
    if (c != INVALID_SOCKET) closesocket(c);
    WSASetLastError(e == WSA_OPERATION_ABORTED ? WSAEWOULDBLOCK : e);
    return INVALID_SOCKET;
}
static void roots_add(X509_STORE *to) { // whom the system trusts
    HCERTSTORE s = CertOpenSystemStoreW(0, L"ROOT");
    for (PCCERT_CONTEXT c = NULL; s && (c = CertEnumCertificatesInStore(s, c));) {
        const u8 *p = c->pbCertEncoded;
        X509 *x = d2i_X509(NULL, &p, (long)c->cbCertEncoded);
        if (x) X509_STORE_add_cert(to, x);
        X509_free(x);
    }
    if (s) CertCloseStore(s, 0);
}
static bool sock_file(const char *path) { // the file of a Unix socket: for libuv it is an error
    WCHAR w[1024];
    WIN32_FIND_DATAW d;
    if (strpbrk(path, "*?") || !MultiByteToWideChar(CP_UTF8, 0, path, -1, w, 1024)) return false;
    HANDLE h = FindFirstFileW(w, &d);
    if (h == INVALID_HANDLE_VALUE) return false;
    FindClose(h);
    return d.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT && d.dwReserved0 == 0x80000023; // IO_REPARSE_TAG_AF_UNIX
}
#else
#include <poll.h>
#include <sys/un.h>
#define sock_file(path) false
#define NO_SOCKET (-1)
#define SOCK_WRONG uv_translate_sys_error(errno)
#define sock_close close
static void sock_mine(int s) { fcntl(s, F_SETFD, FD_CLOEXEC); fcntl(s, F_SETFL, fcntl(s, F_GETFL) | O_NONBLOCK); }
#define uv_os_poll poll
static int sock_lend(int s) { return dup(s); }
static int sock_given(int fd) { return fd; }
// Whether accept() waits is said by a flag that all the processes with this socket share, and libuv clears it in what it gives to a child. It is put back at once; if a thread loses a race just then, it waits a moment and not for the next connection
#define sock_back(fd) sock_mine(fd)
#define sock_door(s) setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &(struct timeval){0, 1000}, sizeof(struct timeval))
#define sock_accept(s) accept(s, NULL, NULL)
#define sock_limit(s, t) setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, &(struct timeval){(time_t)t, (int)((t - (double)(time_t)t) * 1e6) + 1}, sizeof(struct timeval))
#define sock_again(s) setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &(int){1}, sizeof(int)) // after a restart
static const char *roots_file(void) { // whom the system trusts: each one has its own place
    static const char *const places[] = {"/etc/ssl/certs/ca-certificates.crt", "/etc/pki/tls/certs/ca-bundle.crt", "/etc/ssl/ca-bundle.pem", "/etc/ssl/cert.pem"};
    const char *own = getenv("SSL_CERT_FILE");
    for (u32 i = 0; !own && i < sizeof places / sizeof *places; i++) if (!access(places[i], R_OK)) own = places[i];
    return own;
}
#define ROOTS_DIR "/system/etc/security/cacerts" // Android
static void roots_add(X509_STORE *to) { X509_STORE_load_locations(to, roots_file(), access(ROOTS_DIR, R_OK) ? NULL : ROOTS_DIR); }
#endif

static const char *io_text(int e) { // of an error of libuv, in the words of C, as in PHP
    static const struct { int uv, c; } same[] = {{UV_ENOENT, ENOENT}, {UV_EACCES, EACCES}, {UV_EPERM, EPERM}, {UV_EEXIST, EEXIST}, {UV_EISDIR, EISDIR}, {UV_ENOTDIR, ENOTDIR}, {UV_ENOTEMPTY, ENOTEMPTY},
        {UV_EINVAL, EINVAL}, {UV_EBADF, EBADF}, {UV_ENOSPC, ENOSPC}, {UV_EROFS, EROFS}, {UV_EPIPE, EPIPE}};
    for (u32 i = 0; i < sizeof same / sizeof *same; i++) if (same[i].uv == e) return strerror(same[i].c);
    static _Thread_local char b[128];
    snprintf(b, sizeof b, "%s", uv_strerror(e));
    *b = (char)toupper((u8)*b);
    return b;
}
[[gnu::format(printf, 3, 4)]] static Value io_wrong(Th *th, int e, const char *what, ...) { // for error_get_last(). e: of libuv, or 0
    char b[1000];
    va_list ap;
    va_start(ap, what);
    int n = vsnprintf(b, sizeof b, what, ap);
    va_end(ap);
    if (n > 800) n = 800;
    if (e) snprintf(b + n, sizeof b - (size_t)n, ": %s", io_text(e));
    set(th, &stdx_of(th)->io_error, str_lit(th, b));
    return NO;
}
STD(_wrong) { return io_wrong(th, 0, "%s", v->s->s); }
STD(error_get_last) {
    Value e = stdx_of(th)->io_error;
    if (e.t != T_STR) return NIL;
    Arr *a = arr_new(th);
    arr_put(th, a, "type", INT(2)); arr_put(th, a, "message", copy(e));
    return ARR(a);
}
STD(error_clear_last) { set(th, &stdx_of(th)->io_error, NIL); return NIL; }

// ---- names

#ifdef _WIN32
#define SLASH "\\"
#define FAMILY "Windows"
#else
#define SLASH "/"
#ifdef __APPLE__
#define FAMILY "Darwin"
#else
#define FAMILY "Linux"
#endif
#endif
static bool is_slash(char c) { return c == '/' || c == *SLASH; }
static int by_name(const void *a, const void *b) { return cmp_str(((Value *)a)->s, ((Value *)b)->s); }
static int by_name_down(const void *a, const void *b) { return by_name(b, a); }
#define FS(call) ({ uv_hrtime(); uv_fs_t r; int e = uv_fs_##call; uv_fs_req_cleanup(&r); e; }) // at once, here. uv_hrtime: on Windows libuv gets ready the first time that it is called
static int fs_stat(const char *path, uv_stat_t *s, bool link) {
    uv_hrtime();
    uv_fs_t r;
    int e = link ? uv_fs_lstat(NULL, &r, path, NULL) : uv_fs_stat(NULL, &r, path, NULL);
    *s = r.statbuf;
    uv_fs_req_cleanup(&r);
    if (e && sock_file(path)) { *s = (uv_stat_t){.st_mode = 0140000}; e = 0; }
    return e;
}
static uv_stat_t fs_of(int fd) { uv_fs_t r; uv_fs_fstat(NULL, &r, fd, NULL); uv_fs_req_cleanup(&r); return r.statbuf; }
static bool fs_is(const char *path, u64 kind, bool link) { uv_stat_t s; return !fs_stat(path, &s, link) && (!kind || (s.st_mode & S_IFMT) == kind); }
STD(file_exists) { return BOOL(fs_is(v->s->s, 0, false)); }
STD(is_file) { return BOOL(fs_is(v->s->s, S_IFREG, false)); }
STD(is_dir) { return BOOL(fs_is(v->s->s, S_IFDIR, false)); }
STD(is_link) { return BOOL(fs_is(v->s->s, S_IFLNK, true)); }
STD(is_readable) { return BOOL(!FS(access(NULL, &r, v->s->s, 4, NULL))); }
STD(is_writable) { return BOOL(!FS(access(NULL, &r, v->s->s, 2, NULL))); }
#define X(name, get) STD(name) { uv_stat_t s; return fs_stat(v->s->s, &s, false) ? io_wrong(th, 0, #name "(): stat failed for %s", v->s->s) : INT((i64)(get)); }
X(filesize, s.st_size) X(filemtime, s.st_mtim.tv_sec) X(fileatime, s.st_atim.tv_sec) X(filectime, s.st_ctim.tv_sec) X(fileperms, s.st_mode) X(fileowner, s.st_uid) X(filegroup, s.st_gid) X(fileinode, s.st_ino)
#undef X
static Value stat_value(Th *th, uv_stat_t *s) {
    static const char *const name[] = {"dev", "ino", "mode", "nlink", "uid", "gid", "rdev", "size", "atime", "mtime", "ctime", "blksize", "blocks"};
    i64 x[] = {(i64)s->st_dev, (i64)s->st_ino, (i64)s->st_mode, (i64)s->st_nlink, (i64)s->st_uid, (i64)s->st_gid, (i64)s->st_rdev, (i64)s->st_size, s->st_atim.tv_sec, s->st_mtim.tv_sec, s->st_ctim.tv_sec, (i64)s->st_blksize, (i64)s->st_blocks};
    Arr *a = arr_new(th);
    for (u32 i = 0; i < 13; i++) arr_push(th, a, INT(x[i]));
    for (u32 i = 0; i < 13; i++) arr_put(th, a, name[i], INT(x[i]));
    return ARR(a);
}
STD(stat) { uv_stat_t s; return fs_stat(v->s->s, &s, false) ? io_wrong(th, 0, "stat(): stat failed for %s", v->s->s) : stat_value(th, &s); }
STD(lstat) { uv_stat_t s; return fs_stat(v->s->s, &s, true) ? io_wrong(th, 0, "lstat(): Lstat failed for %s", v->s->s) : stat_value(th, &s); }
STD(filetype) {
    uv_stat_t s;
    if (fs_stat(v->s->s, &s, true)) return io_wrong(th, 0, "filetype(): Lstat failed for %s", v->s->s);
    u64 k = s.st_mode & S_IFMT;
    return str_lit(th, k == S_IFREG ? "file" : k == S_IFDIR ? "dir" : k == S_IFLNK ? "link" : k == S_IFCHR ? "char" : k == S_IFIFO ? "fifo" : k == 0140000 ? "socket" : "unknown");
}
STD(unlink) { int e = FS(unlink(NULL, &r, v->s->s, NULL)); return e ? io_wrong(th, e, "unlink(%s)", v->s->s) : YES; }
STD(rmdir) { int e = FS(rmdir(NULL, &r, v->s->s, NULL)); return e ? io_wrong(th, e, "rmdir(%s)", v->s->s) : YES; }
STD(rename) { int e = FS(rename(NULL, &r, v->s->s, v[1].s->s, NULL)); return e ? io_wrong(th, e, "rename(%s,%s)", v->s->s, v[1].s->s) : YES; }
STD(link) { int e = FS(link(NULL, &r, v->s->s, v[1].s->s, NULL)); return e ? io_wrong(th, e, "link()") : YES; }
STD(symlink) { int e = FS(symlink(NULL, &r, v->s->s, v[1].s->s, fs_is(v->s->s, S_IFDIR, false) ? UV_FS_SYMLINK_DIR : 0, NULL)); return e ? io_wrong(th, e, "symlink()") : YES; }
STD(chmod) { int e = FS(chmod(NULL, &r, v->s->s, (int)v[1].i, NULL)); return e ? io_wrong(th, e, "chmod()") : YES; }
STD(mkdir) {
    int e = UV_ENOENT;
    char *p = strdup(v->s->s);
    if (v[2].i) for (char *s = p + 1; *s; s++) if (is_slash(*s) && s[1] && !is_slash(s[1]) && s[-1] != ':') { char c = *s; *s = 0; if (!fs_is(p, 0, false)) FS(mkdir(NULL, &r, p, (int)v[1].i, NULL)); *s = c; } // those above
    e = FS(mkdir(NULL, &r, p, (int)v[1].i, NULL));
    free(p);
    return e ? io_wrong(th, e, "mkdir()") : YES;
}
STD(touch) {
    double now = (double)time(NULL), m = v[1].t == T_INT ? (double)v[1].i : now, a = v[2].t == T_INT ? (double)v[2].i : m;
    if (!fs_is(v->s->s, 0, false)) {
        int fd = FS(open(NULL, &r, v->s->s, UV_FS_O_WRONLY | UV_FS_O_CREAT, 0666, NULL));
        if (fd < 0) return io_wrong(th, fd, "touch(): Unable to create file %s because", v->s->s);
        FS(close(NULL, &r, fd, NULL));
    }
    int e = FS(utime(NULL, &r, v->s->s, a, m, NULL));
    return e ? io_wrong(th, e, "touch(): Utime failed") : YES;
}
static Value fs_link(Th *th, const char *path, int (*f)(uv_loop_t *, uv_fs_t *, const char *, uv_fs_cb), const char *name) {
    uv_hrtime();
    uv_fs_t r;
    int e = f(NULL, &r, path, NULL);
    Value s = e < 0 ? NO : str_lit(th, r.ptr);
    uv_fs_req_cleanup(&r);
    return e < 0 && name ? io_wrong(th, e, "%s()", name) : s;
}
STD(realpath) { return fs_link(th, *v->s->s ? v->s->s : ".", uv_fs_realpath, NULL); }
STD(readlink) { return fs_link(th, v->s->s, uv_fs_readlink, "readlink"); }
STD(scandir) {
    uv_hrtime();
    uv_fs_t r;
    int e = uv_fs_scandir(NULL, &r, v->s->s, 0, NULL);
    if (e < 0) { uv_fs_req_cleanup(&r); return io_wrong(th, e, "scandir(%s): Failed to open directory", v->s->s); }
    Arr *a = arr_new(th);
    arr_push(th, a, str_lit(th, ".")); arr_push(th, a, str_lit(th, ".."));
    for (uv_dirent_t d; uv_fs_scandir_next(&r, &d) >= 0;) arr_push(th, a, str_lit(th, d.name));
    uv_fs_req_cleanup(&r);
    if (v[1].i != 2) qsort(a->v, a->n, sizeof(Value), v[1].i ? by_name_down : by_name);
    return ARR(a);
}
STD(getcwd) { char b[4096]; size_t k = sizeof b; return uv_cwd(b, &k) ? NO : TXT(b, k); }
STD(chdir) { int e = uv_chdir(v->s->s); return e ? io_wrong(th, e, "chdir()") : YES; }
STD(sys_get_temp_dir) { char b[4096]; size_t k = sizeof b; return uv_os_tmpdir(b, &k) ? str_lit(th, "/tmp") : TXT(b, k); }
STD(tempnam) {
    char b[4096]; size_t k = sizeof b;
    if (!fs_is(v->s->s, S_IFDIR, false)) uv_os_tmpdir(b, &k); else snprintf(b, sizeof b, "%s", v->s->s);
    k = strlen(b);
    snprintf(b + k, sizeof b - k, "%s%.60sXXXXXX", k && is_slash(b[k - 1]) ? "" : SLASH, v[1].s->s);
    uv_hrtime();
    uv_fs_t r;
    int fd = uv_fs_mkstemp(NULL, &r, b, NULL);
    Value s = fd < 0 ? io_wrong(th, fd, "tempnam()") : str_lit(th, r.path);
    uv_fs_req_cleanup(&r);
    if (fd >= 0) FS(close(NULL, &r, fd, NULL));
    return s;
}
static Value fs_space(Th *th, const char *path, bool all) {
    uv_hrtime();
    uv_fs_t r;
    int e = uv_fs_statfs(NULL, &r, path, NULL);
    double n = e ? 0 : (double)((uv_statfs_t *)r.ptr)->f_bsize * (double)(all ? ((uv_statfs_t *)r.ptr)->f_blocks : ((uv_statfs_t *)r.ptr)->f_bavail);
    uv_fs_req_cleanup(&r);
    return e ? io_wrong(th, e, all ? "disk_total_space()" : "disk_free_space()") : FLT(n);
}
STD(disk_free_space) { return fs_space(th, v->s->s, false); }
STD(disk_total_space) { return fs_space(th, v->s->s, true); }

static size_t last_part(const char *s, size_t *n) { // where the last part begins. n: until where, without the slashes at the end
    size_t end = *n, at;
    while (end && is_slash(s[end - 1])) end--;
    for (at = end; at && !is_slash(s[at - 1]) && !(*SLASH == '\\' && at == 2 && s[1] == ':');) at--;
    *n = end;
    return at;
}
static Value path_base(Th *th, Str *s) { size_t n = s->len, at = last_part(s->s, &n); return TXT(s->s + at, n - at); }
STD(basename) {
    size_t end = v->s->len, at = last_part(v->s->s, &end), cut = v[1].s->len;
    if (cut && end - at > cut && !memcmp(v->s->s + end - cut, v[1].s->s, cut)) end -= cut;
    return TXT(v->s->s + at, end - at);
}
static Value path_dir(Th *th, Value *path, i64 up) {
    Str *s = path->s;
    size_t n = s->len, drive = *SLASH == '\\' && n > 1 && s->s[1] == ':' ? 2 : 0;
    if (!n) return TXT("", 0);
    for (; up > 0; up--) {
        size_t was = n;
        n = last_part(s->s, &n);
        if (n < drive) n = drive;
        while (n > drive && is_slash(s->s[n - 1])) n--;
        if (n == drive) { if (is_slash(s->s[drive])) return drive ? TXT(s->s, drive + 1) : str_lit(th, SLASH); return drive ? STR(str_add(th, str_new(th, s->s, drive), ".", 1)) : str_lit(th, "."); }
        if (n == was) break;
    }
    return TXT(s->s, n);
}
STD(dirname) { if (v[1].i < 1) RAISE("ValueError", "(): Argument #2 ($levels) must be greater than or equal to 1"); return path_dir(th, v, v[1].i); }
STD(pathinfo) {
    static const char *const name[] = {"dirname", "basename", "extension", "filename"};
    Value base = path_base(th, v->s), x[4] = {v->s->len ? path_dir(th, v, 1) : (Value){.t = T_UNDEF}, base, {.t = T_UNDEF}, {.t = T_UNDEF}};
    const char *dot = NULL;
    for (u32 i = 0; i < base.s->len; i++) if (base.s->s[i] == '.') dot = base.s->s + i;
    if (dot) x[2] = str_lit(th, dot + 1);
    x[3] = TXT(base.s->s, dot ? (size_t)(dot - base.s->s) : base.s->len);
    Arr *a = arr_new(th);
    Value one = TXT("", 0);
    for (int i = 0; i < 4; i++) {
        if (x[i].t == T_UNDEF || !(v[1].i >> i & 1)) { drop(th, x[i]); continue; }
        if (v[1].i == 15) arr_put(th, a, name[i], x[i]); else if (!one.s->len) set(th, &one, x[i]); else drop(th, x[i]);
    }
    if (v[1].i == 15) { drop(th, one); return ARR(a); }
    drop(th, ARR(a));
    return one;
}
static bool name_fits(const char *p, const char *s, i64 how) { // fnmatch. how: 1 no escapes, 2 a slash is only a slash, 4 also a dot at the beginning, 16 no case
    #define LOW(c) (how & 16 ? tolower((u8)(c)) : (u8)(c))
    for (const char *from = s;; p++, s++) {
        if (how & 4 && *s == '.' && (s == from || (how & 2 && s[-1] == '/')) && *p != '.') return false;
        if (*p == '*') {
            while (*p == '*') p++;
            for (;; s++) { if (name_fits(p, s, how & ~4)) return true; if (!*s || (how & 2 && *s == '/')) return false; }
        }
        if (!*p || !*s) return *p == *s;
        if (*p == '?') { if (how & 2 && *s == '/') return false; continue; }
        const char *end;
        if (*p == '[' && p[1] && (end = strchr(p + 2, ']'))) {
            bool no = p[1] == '!' || p[1] == '^', in = false;
            if (no && end == p + 2 && !(end = strchr(p + 3, ']'))) return false;
            for (const char *c = p + 1 + no; c < end; c++) if (c[1] == '-' && c + 2 < end) { in |= LOW(*s) >= LOW(*c) && LOW(*s) <= LOW(c[2]); c += 2; } else in |= LOW(*c) == LOW(*s);
            if (in == no || (how & 2 && *s == '/')) return false;
            p = end;
            continue;
        }
        if (*p == '\\' && !(how & 1) && p[1]) p++;
        if (LOW(*p) != LOW(*s)) return false;
    }
    #undef LOW
}
STD(fnmatch) { return BOOL(name_fits(v->s->s, v[1].s->s, v[2].i)); }

static pthread_mutex_t env_lock = PTHREAD_MUTEX_INITIALIZER; // in C the threads have to agree about these
STD(getenv) {
    pthread_mutex_lock(&env_lock);
    if (v->t == T_STR) {
        size_t len = 1;
        int no = uv_os_getenv(v->s->s, &(char){0}, &len);
        char *b = malloc(++len);
        Value s = no == UV_ENOENT ? NO : uv_os_getenv(v->s->s, b, &len) ? TXT("", 0) : TXT(b, len);
        pthread_mutex_unlock(&env_lock);
        free(b);
        return s;
    }
    uv_env_item_t *e; int k;
    Arr *a = arr_new(th);
    if (!uv_os_environ(&e, &k)) { for (int i = 0; i < k; i++) { Value name = str_lit(th, e[i].name); i64 at; Str *s; key_norm(&name, &at, &s); set(th, arr_slot(th, a, at, s), str_lit(th, e[i].value)); drop(th, name); } uv_os_free_environ(e, k); }
    pthread_mutex_unlock(&env_lock);
    return ARR(a);
}
STD(putenv) {
    char *eq = strchr(v->s->s, '=');
    if (eq == v->s->s) RAISE("ValueError", "(): Argument #1 ($assignment) must have a valid syntax");
    char *name = strdup(v->s->s);
    if (eq) name[eq - v->s->s] = 0;
    pthread_mutex_lock(&env_lock);
    int e = eq ? uv_os_setenv(name, eq + 1) : uv_os_unsetenv(name);
    pthread_mutex_unlock(&env_lock);
    free(name);
    return BOOL(!e);
}
STD(php_uname) { // as libuv says it: x86_64 everywhere, also where PHP says AMD64
    uv_utsname_t u;
    char host[UV_MAXHOSTNAMESIZE] = "", c = *v->s->s; size_t k = sizeof host;
    if (uv_os_uname(&u)) return NO;
    uv_os_gethostname(host, &k);
    if (!c || c == 'a') { char b[1200]; return TXT(b, snprintf(b, sizeof b, "%s %s %s %s %s", u.sysname, host, u.release, u.version, u.machine)); }
    return str_lit(th, c == 's' ? u.sysname : c == 'n' ? host : c == 'r' ? u.release : c == 'v' ? u.version : u.machine);
}
STD(gethostname) { char b[UV_MAXHOSTNAMESIZE]; size_t k = sizeof b; return uv_os_gethostname(b, &k) ? NO : TXT(b, k); }
STD(_binary) { char b[4096]; size_t k = sizeof b; return uv_exepath(b, &k) ? TXT("", 0) : TXT(b, k); }
STD(getmypid) { return INT(uv_os_getpid()); }
STD(getrusage) {
    uv_rusage_t u;
    if (uv_getrusage(&u)) return NO;
    Arr *a = arr_new(th);
    #define PUT(name) arr_put(th, a, #name, INT((i64)u.name))
    PUT(ru_oublock); PUT(ru_inblock); PUT(ru_msgsnd); PUT(ru_msgrcv); PUT(ru_maxrss); PUT(ru_ixrss); PUT(ru_idrss); PUT(ru_minflt); PUT(ru_majflt); PUT(ru_nsignals); PUT(ru_nvcsw); PUT(ru_nivcsw); PUT(ru_nswap);
    PUT(ru_utime.tv_usec); PUT(ru_utime.tv_sec); PUT(ru_stime.tv_usec); PUT(ru_stime.tv_sec);
    #undef PUT
    return ARR(a);
}

static Value stream_read(Th *th, Value *v, u64 want, int how), stream_write(Th *th, Value *v, Str *t);

// ---- whole files

typedef struct { PhJob j; char *path, *b; Str *got; size_t n, room; i64 at, most; int e, flags; Value hold; } FileJob; // got: what was read, from malloc. most: how much, negative for all. flags: of file()
static void file_take(PhJob *j) { // on another thread, as the next two
    FileJob *f = (FileJob *)j;
    uv_stat_t s = {0};
    uv_fs_t r;
    int fd = f->e = FS(open(NULL, &r, f->path, UV_FS_O_RDONLY, 0, NULL));
    if (fd < 0) return;
    f->e = uv_fs_fstat(NULL, &r, fd, NULL);
    if (!f->e) s = r.statbuf;
    uv_fs_req_cleanup(&r);
    bool whole = (s.st_mode & S_IFMT) == S_IFREG; // the others have no size, and no places
    i64 left = whole ? (i64)s.st_size - f->at : 0;
    if (f->most >= 0 && (!whole || left > f->most)) left = f->most;
    f->room = left > 0 ? (size_t)left + 1 : 8192;
    if ((s.st_mode & S_IFMT) == S_IFDIR) f->e = UV_EISDIR; else if (f->room > INT32_MAX) f->e = UV_EFBIG; else if (!(f->got = malloc(STR_SIZE(f->room | 15)))) f->e = UV_ENOMEM;
    while (f->e >= 0 && (f->most < 0 || f->n < (size_t)f->most)) {
        if (f->n == f->room) {
            Str *more = f->room > INT32_MAX / 2 ? NULL : realloc(f->got, STR_SIZE((f->room *= 2) | 15));
            if (!more) { f->e = UV_EFBIG; break; }
            f->got = more;
        }
        size_t want = f->room - f->n;
        if (f->most >= 0 && want > (size_t)f->most - f->n) want = (size_t)f->most - f->n;
        f->e = FS(read(NULL, &r, fd, &(uv_buf_t){.base = f->got->s + f->n, .len = (u32)(want < 1 << 30 ? want : 1 << 30)}, 1, whole ? f->at + (i64)f->n : -1, NULL));
        if (f->e <= 0) break;
        f->n += (size_t)f->e;
    }
    FS(close(NULL, &r, fd, NULL));
}
static void file_give(PhJob *j) {
    FileJob *f = (FileJob *)j;
    int fd = f->e = FS(open(NULL, &r, f->path, UV_FS_O_WRONLY | UV_FS_O_CREAT | (f->flags & 8 ? UV_FS_O_APPEND : UV_FS_O_TRUNC), 0666, NULL));
    if (fd < 0) return;
    f->e = 0;
    while (f->n < f->room && (f->e = FS(write(NULL, &r, fd, &(uv_buf_t){.base = f->b + f->n, .len = (u32)(f->room - f->n < 1 << 30 ? f->room - f->n : 1 << 30)}, 1, -1, NULL))) > 0) f->n += (size_t)f->e;
    int e = FS(close(NULL, &r, fd, NULL));
    if (f->e >= 0) f->e = e;
}
static void file_copy(PhJob *j) { FileJob *f = (FileJob *)j; f->e = FS(copyfile(NULL, &r, f->path, f->b, 0, NULL)); }
static Value lines_of(Th *th, char *p, size_t n, int flags) { // flags: of file()
    Value r = ARR(arr_new(th));
    for (char *end = p + n, *next; p < end; p = next) {
        char *nl = memchr(p, '\n', (size_t)(end - p));
        next = nl ? nl + 1 : end;
        size_t k = (size_t)((nl && flags & 2 ? nl : next) - p);
        if (nl && flags & 2 && k && p[k - 1] == '\r') k--;
        if (k || !(flags & 4)) arr_push(th, r.a, TXT(p, k));
    }
    return r;
}
static Value file_over(Th *th, PhJob *j) { // what the function gives
    FileJob *f = (FileJob *)j;
    Value x;
    if (j->work == file_take) {
        if (f->e < 0) x = f->e == UV_EISDIR || f->e == UV_ENOMEM || f->e == UV_EFBIG ? io_wrong(th, f->e, "file_get_contents(): Read failed") : io_wrong(th, f->e, "%s(%s): Failed to open stream", f->flags < 0 ? "file_get_contents" : "file", f->path);
        else if (f->flags < 0) { x = STR(str_made(th, f->got, f->room, f->n)); f->got = NULL; }
        else {
            x = lines_of(th, f->got->s, f->n, f->flags);
        }
        free(f->got);
    } else if (j->work == file_give) x = f->e < 0 ? io_wrong(th, f->e, "file_put_contents(%s): Failed to open stream", f->path) : INT((i64)f->n);
    else x = f->e < 0 ? io_wrong(th, f->e, "copy(%s): Failed to open stream", f->path) : YES;
    drop(th, f->hold);
    give(th, f, sizeof *f);
    return x;
}
static Value file_job(Th *th, void (*work)(PhJob *), Value *path, Value *data, FileJob how) {
    FileJob *f = take(th, sizeof *f);
    *f = how;
    f->j.work = work; if (!f->j.after) f->j.after = file_over;
    f->path = path->s->s;
    f->hold = ARR(arr_new(th)); // until it ends, also if who asked is gone
    arr_push(th, f->hold.a, copy(*path));
    if (data) { arr_push(th, f->hold.a, copy(*data)); f->b = data->s->s; f->room = data->s->len; }
    return ph_job(th, &f->j);
}
static bool is_url(const char *s) { return !strncmp(s, "http://", 7) || !strncmp(s, "https://", 8) || !strncmp(s, "ftp://", 6) || !strncmp(s, "ftps://", 7); }
static Value url_get(Th *th, const char *what, Value *url, Value *context, i64 at, i64 most, int flags);
STD(file_get_contents) {
    if (v[4].t == T_INT && v[4].i < 0) RAISE("ValueError", "(): Argument #5 ($length) must be greater than or equal to 0");
    if (!strcmp(v->s->s, "php://stdin")) return stream_read(th, &INT(0), v[4].t == T_INT ? (u64)v[4].i : UINT64_MAX, ALL);
    if (is_url(v->s->s)) return url_get(th, "file_get_contents", v, v + 2, v[3].i > 0 ? v[3].i : 0, v[4].t == T_INT ? v[4].i : -1, -1);
    return file_job(th, file_take, v, NULL, (FileJob){.at = v[3].i > 0 ? v[3].i : 0, .most = v[4].t == T_INT ? v[4].i : -1, .flags = -1});
}
STD(file) { return is_url(v->s->s) ? url_get(th, "file", v, v + 2, 0, -1, (int)v[1].i & 6) : file_job(th, file_take, v, NULL, (FileJob){.most = -1, .flags = (int)v[1].i & 6}); }
STD(file_put_contents) {
    Value text = NIL;
    if (v[1].t == T_ARR) { Str *s = str_new(th, "", 0); EACH(v[1].a, i, x) s = str_text(th, s, x); text = STR(s); } else text = STR(to_str(th, v + 1));
    int fd = !strcmp(v->s->s, "php://stdout") || !strcmp(v->s->s, "php://output") ? 1 : !strcmp(v->s->s, "php://stderr") ? 2 : 0;
    Value r = fd ? stream_write(th, &INT(fd), text.s) : file_job(th, file_give, v, &text, (FileJob){.flags = (int)v[2].i});
    drop(th, text);
    return r;
}
STD(copy) { return file_job(th, file_copy, v, v + 1, (FileJob){}); }

// ---- streams

typedef struct Tls { SSL *ssl; const char *in; size_t left; Str *out; Value early; PhTicket who; u32 told; bool ready; } Tls; // in: what came. out: what has to go. early: what was written before they agreed. who: waits for that. told: what it will hear if it was writing, or 0
static void tls_free(Stream *s), tls_bye(Stream *s), quic_bye(struct Quic *q);
static void stream_free(Stream *s) { if (--s->left) return; tls_free(s); free(s->b); give(s->th, s, sizeof *s); }
static void stream_closed(uv_handle_t *h) { stream_free(h->data); }
static void door_shut(struct Door *d);
static void door_end(struct Door *d);
static void http_shut(Stream *s), http_came(Stream *s), http_free(Th *th, struct Http *h), http_send(Th *th);
static void stream_shut(Stream *s) {
    if (!atomic_exchange(&s->open, false)) return;
    if (s->kind == S_DOOR) { door_shut(s->door); return; }
    if (s->quic) quic_bye(s->quic);
    tls_bye(s);
    Task *w = s->tls ? task_at(s->th, s->tls->who) : NULL;
    if (w) task_end(s->th, w, NO, false);
    if (s->kind == S_UV) uv_close(&s->h, stream_closed); else if (s->kind == S_FILE && s->fd > 2) FS(close(NULL, &r, s->fd, NULL));
    Task *t = task_at(s->th, s->reader);
    if (t) task_end(s->th, t, NO, false);
    http_shut(s);
}
static void stream_end(Th *th, void *p) {
    Stream *s = p;
    stream_shut(s);
    if (s->kind == S_DOOR) { door_end(s->door); give_all(th, s, sizeof *s); return; }
    if (s->http) http_free(th, s->http); s->http = NULL;
    stream_free(s);
}
static const char *stream_cross(Th *th, void *p) { return ((Stream *)p)->kind == S_DOOR ? NULL : "a stream"; }
static const char *sock_kind(Stream *s);
static Stream *stream_new(Th *th, int kind) {
    Stream *s = take(th, sizeof *s);
    *s = (Stream){.th = th, .kind = kind, .fd = -1, .open = true, .timeout = -1, .left = 1, .read = true, .write = true, .mode = "r+", .name = NIL};
    return s;
}
static Type *stream_type(Th *th) {
    struct Stdx *x = stdx_of(th);
    if (!x->stream) x->stream = thing_type(th, "Stream", stream_end, NULL, stream_cross);
    return x->stream;
}
static Value stream_value(Th *th, Stream *s) { return thing(th, stream_type(th), s); }

static double uv_step(void *x) {
    Th *th = x;
    struct Stdx *s = stdx_of(th);
    do { http_send(th); uv_run(s->uv, UV_RUN_NOWAIT); } while (s->soon && !th->ready);
    int ms = s->soon ? 0 : uv_backend_timeout(s->uv);
    return ms < 0 ? -1 : ms / 1000.0;
}
static uv_loop_t *uv(Th *th) { // joins our loop the first time
    struct Stdx *x = stdx_of(th);
    if (x->uv) return x->uv;
    x->uv = keep(th, sizeof *x->uv);
    uv_loop_init(x->uv);
    uv_async_init(x->uv, &x->always, NULL); // with nothing active uv_run looks at nothing, and what we watch would stay ready for ever
#ifdef _WIN32
    PhFd fd = x->uv->iocp; // libuv does not show it, but it is a field of its header
#else
    PhFd fd = uv_backend_fd(x->uv);
    signal(SIGPIPE, SIG_IGN); // who writes gets an error
#endif
    ph_add(th, (PhLoop){.fd = &fd, .step = uv_step, .x = th});
    return x->uv;
}
static void uv_shut(uv_handle_t *h, void *x) {
    if (h->type == UV_TCP || h->type == UV_NAMED_PIPE) stream_shut(h->data); // it was connecting
    else if (!uv_is_closing(h)) uv_close(h, NULL);
}
static void curl_leave(Th *th), dns_leave(Th *th);
static void doors_leave(Th *th), looks_over(struct Stdx *x);
static void uv_end(Th *th) { // the values are gone already: what is left is ours
    struct Stdx *x = stdx_of(th);
    drop(th, x->io_error);
    drop(th, x->heads);
    for (int i = 0; i < 3; i++) drop(th, x->std[i]);
    if (!x->uv) return;
    curl_leave(th);
    dns_leave(th);
    doors_leave(th);
    uv_walk(x->uv, uv_shut, NULL);
    uv_run(x->uv, UV_RUN_DEFAULT);
    uv_loop_close(x->uv);
    looks_over(x);
    free(x->spare); free(x->wire); free(x->burst);
    if (x->line) drop(th, STR(x->line));
    X509_STORE_free(x->roots);
}
static Stream *stream_uv(Th *th, int type) { // a socket, or a pipe
    Stream *s = stream_new(th, S_UV);
    if (type == UV_TCP) uv_tcp_init(uv(th), &s->tcp); else uv_pipe_init(uv(th), &s->pipe, 0);
    s->h.data = s;
    s->left++;
    return s;
}
static Stream *stream_fd(Th *th, int fd) { // 0, 1, 2
    uv_handle_type k = fd ? UV_FILE : uv_guess_handle(fd); // what we write on 1 and 2 goes out at once
    Stream *s = stream_new(th, k == UV_TTY || k == UV_NAMED_PIPE ? S_UV : S_FILE);
    s->read = !fd; s->write = fd; s->fd = fd; s->pos = -1;
    strcpy(s->mode, fd ? "w" : "r");
    if (s->kind == S_FILE) return s;
    if (k == UV_TTY) uv_tty_init(uv(th), &s->tty, fd, 0); else { uv_pipe_init(uv(th), &s->pipe, 0); uv_pipe_open(&s->pipe, fd); }
    s->h.data = s;
    s->left++;
    return s;
}
static Stream *stream_of(Th *th, Value *v, Value *err, bool writes) { // NULL: not one, or closed, or busy, but who writes gets in line. STDIN, STDOUT, STDERR are 0, 1, 2
    struct Stdx *x = stdx_of(th);
    if (v->t == T_INT && v->i >= 0 && v->i <= 2) { if (!x->std[v->i].t) x->std[v->i] = stream_value(th, stream_fd(th, (int)v->i)); v = x->std + v->i; }
    Stream *s = v->t == T_MEM && v->m->type == stream_type(th) ? THING(*v) : NULL;
    if (s && s->open && (writes || !s->busy)) return s;
    *err = s && s->open ? error_new(th, "Error", "another coroutine is using this stream") : error_new(th, "TypeError", "(): Argument #1 ($stream) must be an open stream resource");
    th->failed = true;
    return NULL;
}
static Value f_fseek(Th *th, int n, Value *v);
#define STREAM(s, i) Value wrong; Stream *s = stream_of(th, v + i, &wrong, false); if (!s) return wrong

static void stream_room(Stream *s, size_t n) {
    if (s->at == s->len) s->at = s->len = 0;
    if (s->at && s->len + n > s->room) { memmove(s->b, s->b + s->at, s->len - s->at); s->len -= s->at; s->at = 0; }
    if (s->len + n > s->room) { s->room = (s->len + n) * 2; s->b = realloc(s->b, s->room); if (!s->b) { fputs("ph: out of memory\n", stderr); exit(70); } }
}
static bool ws_fed(Stream *s);
static Value ws_message(Th *th, Stream *s);
static bool stream_has(Stream *s) { // enough for the reader? How much, in take
    if (s->how == MESSAGE) return ws_fed(s);
    size_t n = s->len - s->at;
    char *nl = s->how == LINE && n ? memchr(s->b + s->at, '\n', n) : NULL;
    s->take = nl ? (size_t)(nl - s->b) + 1 - s->at : n;
    if (s->take > s->want) s->take = s->want;
    return nl || s->eof || (s->how == SOME || s->how == READY ? n > 0 : n >= s->want);
}
static Value stream_take(Th *th, Stream *s) {
    if (s->how == READY) return NIL; // only told: see stream_select
    if (s->how == MESSAGE) return ws_message(th, s);
    size_t at = s->at, n = s->take;
    s->at += n;
    if (s->wrong) { int e = s->wrong; s->wrong = 0; if (!n) return io_wrong(th, e, "Read of %llu bytes failed", (unsigned long long)s->want); }
    return !n && s->how == LINE ? NO : TXT(s->b + at, n);
}
typedef struct StreamJob { PhJob j; Stream *s; Value of, text; int e; struct StreamJob *next; } StreamJob;
static void stream_fill(PhJob *j) { // of a file, on another thread
    Stream *s = ((StreamJob *)j)->s;
    while (!stream_has(s)) {
        size_t n = s->len - s->at > 32768 ? s->len - s->at : 32768;
        if (s->how != LINE && s->want - (s->len - s->at) > n && s->want < 1u << 30) n = s->want - (s->len - s->at);
        stream_room(s, n);
        int e = FS(read(NULL, &r, s->fd, &(uv_buf_t){.base = s->b + s->len, .len = (u32)n}, 1, s->pos, NULL));
        if (e <= 0) { s->eof = true; s->wrong = e == UV_EOF ? 0 : e; continue; }
        s->len += (size_t)e;
        if (s->pos >= 0) s->pos += e;
    }
}
static void stream_pour(PhJob *j) { // writes to a file, on another thread
    StreamJob *w = (StreamJob *)j;
    Str *t = w->text.s;
    for (size_t done = 0; done < t->len; done += (size_t)w->e) {
        w->e = FS(write(NULL, &r, w->s->fd, &(uv_buf_t){.base = t->s + done, .len = (u32)(t->len - done)}, 1, w->s->append ? -1 : w->s->pos, NULL));
        if (w->e < 0) return;
        if (w->s->pos >= 0) w->s->pos += w->e;
    }
}
static StreamJob *stream_turn(StreamJob *w) { // it is its turn
    Stream *s = w->s;
    s->busy = true;
    if (w->text.t != T_STR) return w;
    if (s->pos >= 0) s->pos -= (i64)(s->len - s->at); // what was read in advance is forgotten
    s->at = s->len = 0;
    return w;
}
static Value stream_done(Th *th, PhJob *j) {
    StreamJob *w = (StreamJob *)j, *next = w->s->line;
    w->s->busy = false;
    Value x = w->text.t != T_STR ? stream_take(th, w->s) : w->e < 0 ? io_wrong(th, w->e, "fwrite(): Write of %u bytes failed", w->text.s->len) : INT(w->text.s->len);
    if (next) { w->s->line = next->next; ph_work(th, job_work, &stream_turn(next)->j); }
    drop(th, w->text);
    drop(th, w->of);
    give(th, w, sizeof *w);
    return x;
}
static Value stream_job(Th *th, Stream *s, Value of, void (*work)(PhJob *), Value text) {
    StreamJob *w = take(th, sizeof *w);
    if (of.t == T_INT) of = stdx_of(th)->std[of.i];
    *w = (StreamJob){{.work = work, .after = stream_done, .th = th}, s, copy(of), text, 0, NULL};
    if (!s->busy) return ph_job(th, &stream_turn(w)->j);
    StreamJob **at = &s->line;
    while (*at) at = &(*at)->next;
    *at = w;
    w->j.who = ph_waits(th, -1);
    return NIL;
}
static int address(const char *host, i64 port, struct sockaddr_storage *to);
static void uv_room(uv_handle_t *h, size_t n, uv_buf_t *b), uv_came(uv_stream_t *h, ssize_t n, const uv_buf_t *b);
// ---- TLS: between a stream and its socket. What comes is opened in uv_came, what goes is closed in uv_put, and nobody else knows about it. The two sides agree while they go: who accepts
// does not wait for that, or one that connects and says nothing would stop all the others. Only functions that LibreSSL, BoringSSL and AWS-LC have in common.

typedef struct Way { char name[256]; u8 alpn[256]; u32 nalpn, n; bool any; struct Other { char *name; SSL_CTX *keys; } *all; } Way; // what SSL_CTX has no place for. name: the one that the other must have, or any. all: other certificates, by the name that is asked
static BIO_METHOD *tls_bio;
static int tls_way;
static pthread_once_t tls_once = PTHREAD_ONCE_INIT;
static const PhTicket nobody = {UINT32_MAX, 0};
static Value uv_send(Th *th, Stream *s, Str *t, Str *more, size_t queue, u32 len);

static int tls_in(BIO *b, char *p, int n) {
    Tls *t = ((Stream *)BIO_get_data(b))->tls;
    BIO_clear_retry_flags(b);
    if (!t->left) { BIO_set_retry_read(b); return -1; }
    if ((size_t)n > t->left) n = (int)t->left;
    memcpy(p, t->in, (size_t)n);
    t->in += n; t->left -= (size_t)n;
    return n;
}
static int tls_out(BIO *b, const char *p, int n) {
    Stream *s = BIO_get_data(b);
    if (!s->tls->out) s->tls->out = str_new(s->th, "", 0);
    s->tls->out = str_add(s->th, s->tls->out, p, (size_t)n);
    return n;
}
static long tls_ask(BIO *b, int what, long n, void *p) { return what == BIO_CTRL_FLUSH; }
static void way_free(void *of, void *p, CRYPTO_EX_DATA *a, int i, long n, void *x) {
    Way *w = p;
    if (!w) return;
    for (u32 k = 0; k < w->n; k++) { free(w->all[k].name); SSL_CTX_free(w->all[k].keys); }
    free(w->all); free(w);
}
static void tls_begin(void) {
    tls_way = SSL_CTX_get_ex_new_index(0, NULL, NULL, NULL, way_free);
    tls_bio = BIO_meth_new(BIO_get_new_index() | BIO_TYPE_SOURCE_SINK, "ph");
    BIO_meth_set_read(tls_bio, tls_in); BIO_meth_set_write(tls_bio, tls_out); BIO_meth_set_ctrl(tls_bio, tls_ask);
}
static const char *tls_text(void) { const char *t = ERR_reason_error_string(ERR_peek_error()); return t ? t : "it does not follow the protocol"; }
static int tls_alpn(SSL *ssl, const u8 **out, u8 *n, const u8 *in, unsigned len, void *x) { Way *w = x; return SSL_select_next_proto((u8 **)(uintptr_t)out, n, w->alpn, w->nalpn, in, len) == OPENSSL_NPN_NEGOTIATED ? SSL_TLSEXT_ERR_OK : SSL_TLSEXT_ERR_NOACK; }
static int tls_site(SSL *ssl, int *alert, void *x) { // which name was asked
    Way *w = x;
    const char *is = SSL_get_servername(ssl, TLSEXT_NAMETYPE_host_name), *rest = is ? strchr(is, '.') : NULL;
    for (u32 i = 0; is && i < w->n; i++) {
        const char *n = w->all[i].name, *a = *n == '*' ? rest : is;
        n += *n == '*';
        if (a && !cmp_text(a, strlen(a), n, strlen(n), true)) { SSL_set_SSL_CTX(ssl, w->all[i].keys); break; }
    }
    return SSL_TLSEXT_ERR_OK;
}
static int tls_word(char *b, int size, int w, void *x) { return snprintf(b, (size_t)size, "%s", x ? (char *)x : ""); }
static int tls_self(int ok, X509_STORE_CTX *c) { return ok || X509_STORE_CTX_get_error(c) == X509_V_ERR_DEPTH_ZERO_SELF_SIGNED_CERT; }

static SSL_CTX *tls_keys(Th *th, Value *o, bool server, Value *no) { // of the options "ssl" of a context, as in PHP. NULL: no says why
    struct Stdx *x = stdx_of(th);
    pthread_once(&tls_once, tls_begin);
    SSL_CTX *c = SSL_CTX_new(server ? TLS_server_method() : TLS_client_method());
    Way *w = calloc(1, sizeof *w);
    SSL_CTX_set_ex_data(c, tls_way, w);
    bool peer = !server, self = false;
    i64 method = 96, depth = -1;
    const char *cert = NULL, *key = NULL, *word = NULL, *file = NULL, *dir = NULL, *bad = NULL;
    *no = NIL;
    if (o->t == T_ARR) EACH(o->a, i, v) {
        Value k = key_at(o->a, i);
        const char *n = k.t == T_STR ? k.s->s : "", *t = v->t == T_STR ? v->s->s : NULL;
        #define OPT(name) !strcmp(n, name)
        if (v->t == T_NULL) continue;
        if (OPT("verify_peer")) peer = truth(v); else if (OPT("verify_peer_name")) w->any = !truth(v); else if (OPT("allow_self_signed")) self = truth(v);
        else if (OPT("crypto_method") && v->t == T_INT) method = v->i; else if (OPT("verify_depth") && v->t == T_INT) depth = v->i;
        else if (OPT("local_cert") && t) cert = t; else if (OPT("local_pk") && t) key = t; else if (OPT("passphrase") && t) word = t; else if (OPT("cafile") && t) file = t; else if (OPT("capath") && t) dir = t;
        else if (OPT("peer_name") && t && v->s->len < sizeof w->name) strcpy(w->name, t);
        else if (OPT("ciphers") && t) { if (!SSL_CTX_set_cipher_list(c, t)) bad = "ciphers"; }
        else if (OPT("alpn_protocols") && t && v->s->len < sizeof w->alpn) for (const char *p = t; *p; p += *p == ',') { size_t k = strcspn(p, ","); w->alpn[w->nalpn++] = (u8)k; memcpy(w->alpn + w->nalpn, p, k); w->nalpn += (u32)k; p += k; }
        else if (OPT("SNI_server_certs") && v->t == T_ARR) EACH(v->a, j, y) {
            Value name = key_at(v->a, j), one = ARR(arr_new(th));
            if (y->t == T_ARR) drop(th, one), one = copy(*y); else arr_put(th, one.a, "local_cert", copy(*y));
            SSL_CTX *s = name.t == T_STR ? tls_keys(th, &one, true, no) : NULL;
            drop(th, one);
            if (!s) { if (!no->t) bad = n; break; }
            w->all = realloc(w->all, (w->n + 1) * sizeof *w->all);
            w->all[w->n++] = (struct Other){strdup(name.s->s), s};
        }
        else if (!OPT("SNI_enabled") && !OPT("disable_compression") && !OPT("honor_cipher_order") && !OPT("security_level")) bad = n; // what these ask is always so. To ignore another one would be worse than to stop
        #undef OPT
        if (bad || no->t) break;
    }
    if (no->t) { SSL_CTX_free(c); return NULL; }
    if (bad || !(method & 96)) {
        *no = bad ? error_new(th, "ValueError", "the ssl option %s is not there in ph, or has a wrong value", bad) : error_new(th, "ValueError", "only TLS 1.2 and 1.3 are there");
        th->failed = true;
        SSL_CTX_free(c);
        return NULL;
    }
    ERR_clear_error();
    SSL_CTX_set_min_proto_version(c, method & 32 ? TLS1_2_VERSION : TLS1_3_VERSION); SSL_CTX_set_max_proto_version(c, method & 64 ? TLS1_3_VERSION : TLS1_2_VERSION);
    SSL_CTX_set_mode(c, SSL_MODE_RELEASE_BUFFERS);
    SSL_CTX_set_options(c, SSL_OP_NO_COMPRESSION | SSL_OP_CIPHER_SERVER_PREFERENCE);
#ifdef SSL_OP_NO_CLIENT_RENEGOTIATION
    SSL_CTX_set_options(c, SSL_OP_NO_CLIENT_RENEGOTIATION); // it makes the server work for nothing
#endif
    SSL_CTX_set_session_cache_mode(c, SSL_SESS_CACHE_OFF); // each thread and process would have its own: who comes back has a ticket
    SSL_CTX_set_default_passwd_cb(c, tls_word); SSL_CTX_set_default_passwd_cb_userdata(c, (void *)(uintptr_t)word); // without one it would ask on the console
    const char *what = NULL;
    if (cert && !SSL_CTX_use_certificate_chain_file(c, cert)) what = cert;
    else if (cert && (!SSL_CTX_use_PrivateKey_file(c, key ? key : cert, SSL_FILETYPE_PEM) || !SSL_CTX_check_private_key(c))) what = key ? key : cert;
    else if (peer && (file || dir) && !SSL_CTX_load_verify_locations(c, file, dir)) what = file ? file : dir;
    SSL_CTX_set_default_passwd_cb_userdata(c, NULL);
    if (what || (server && !cert)) {
        *no = what ? io_wrong(th, 0, "SSL: unable to use %s: %s", what, tls_text()) : io_wrong(th, 0, "SSL: a server needs local_cert, the file of its certificate");
        SSL_CTX_free(c);
        return NULL;
    }
    if (peer && !file && !dir) {
        if (!x->roots) roots_add(x->roots = X509_STORE_new());
        X509_STORE_up_ref(x->roots);
        SSL_CTX_set_cert_store(c, x->roots);
    }
    if (server && peer && file) SSL_CTX_set_client_CA_list(c, SSL_load_client_CA_file(file));
    if (server) SSL_CTX_set_session_id_context(c, (const u8 *)"ph", 2);
    if (depth >= 0) SSL_CTX_set_verify_depth(c, (int)depth);
    SSL_CTX_set_verify(c, peer ? SSL_VERIFY_PEER | SSL_VERIFY_FAIL_IF_NO_PEER_CERT : SSL_VERIFY_NONE, self ? tls_self : NULL);
    if (w->nalpn && server) SSL_CTX_set_alpn_select_cb(c, tls_alpn, w); else if (w->nalpn) SSL_CTX_set_alpn_protos(c, w->alpn, w->nalpn);
    if (w->n) { SSL_CTX_set_tlsext_servername_callback(c, tls_site); SSL_CTX_set_tlsext_servername_arg(c, w); }
    return c;
}

static void stream_own(Stream *s) { // a buffer, the one that nobody has now
    struct Stdx *x = stdx_of(s->th);
    if (!s->b) { s->b = x->spare; s->room = x->nspare; x->spare = NULL; x->nspare = 0; }
}
static void tls_send(Th *th, Stream *s) { // what the two sides say to each other
    Str *o = s->tls->out;
    s->tls->out = NULL;
    if (!o) return;
    if (!s->broken) drop(th, uv_send(th, s, o, NULL, SIZE_MAX, 0));
    drop(th, STR(o));
}
static Value tls_put(Th *th, Stream *s, Str *t, Str *more, size_t queue, u32 len) {
    Tls *l = s->tls;
    if (!l->ready && !s->broken) { // it goes when they have agreed, and who writes waits for it, or closing right after would lose it
        Str *e = l->early.t ? l->early.s : str_new(th, "", 0);
        e = str_add(th, e, t->s, t->len);
        l->early = STR(more ? str_add(th, e, more->s, more->len) : e);
        if (queue == SIZE_MAX || task_at(th, l->who)) return INT(len);
        l->told = len; l->who = ph_waits(th, s->timeout);
        return NIL;
    }
    struct { const char *p; u32 n; } all[2] = {{t->s, t->len}, {more ? more->s : NULL, more ? more->len : 0}};
    if (more && len <= 16384) { // the head of an answer and a small page go together. Nobody else uses wire now
        char *b = stdx_of(th)->wire;
        memcpy(b, t->s, t->len); memcpy(b + t->len, more->s, more->len);
        all[0].p = b; all[0].n = len; all[1].n = 0;
    }
    ERR_clear_error();
    if (!l->out) { l->out = str_new(th, NULL, len + len / 256 + 64); l->out->len = 0; }
    for (int i = 0; i < 2 && !s->broken; i++) for (u32 at = 0, n; at < all[i].n; at += n) {
        n = all[i].n - at < 1u << 30 ? all[i].n - at : 1u << 30;
        if (SSL_write(l->ssl, all[i].p + at, (int)n) <= 0) { s->broken = true; break; }
    }
    Str *o = l->out;
    l->out = NULL;
    Value r = uv_send(th, s, o, NULL, queue, len);
    drop(th, STR(o));
    return r;
}
static void tls_over(Stream *s, const char *why) { // nothing more can come, before they agreed or for an error
    Tls *t = s->tls;
    if (!t->ready) { s->broken = true; drop(s->th, t->early); t->early = NIL; ends(s->th, t->who, io_wrong(s->th, 0, "SSL: %s", why)); t->who = nobody; }
}
static void tls_came(Stream *s, const char *p, size_t n) {
    Th *th = s->th;
    Tls *t = s->tls;
    int got, e;
    size_t was;
    t->in = p; t->left = n;
    ERR_clear_error();
    stream_own(s);
    do {
        was = t->left;
        stream_room(s, 16384);
        if ((got = SSL_read(t->ssl, s->b + s->len, 16384)) > 0) s->len += (size_t)got;
        e = SSL_get_error(t->ssl, got);
    } while (got > 0 || (e == SSL_ERROR_WANT_READ && t->left && t->left < was)); // LibreSSL asks for more as soon as they agree, also if it has it
    long cert = SSL_get_verify_result(t->ssl);
    t->left = 0;
    tls_send(th, s); // if it did not go well, this says why
    if (e == SSL_ERROR_ZERO_RETURN) s->eof = true; // it said goodbye
    else if (e != SSL_ERROR_WANT_READ) { s->eof = true; s->wrong = UV_EPROTO; tls_over(s, cert != X509_V_OK ? X509_verify_cert_error_string(cert) : tls_text()); s->broken = true; }
    if (t->ready || s->broken || !SSL_is_init_finished(t->ssl)) return;
    t->ready = true;
    Value all = t->early, r = all.t ? tls_put(th, s, all.s, NULL, t->told && task_at(th, t->who) ? 0 : SIZE_MAX, t->told) : NIL;
    t->early = NIL;
    drop(th, all);
    if (r.t || !t->told) ends(th, t->who, t->told ? r : YES); // or uv_send has it: it goes on when all is gone
    t->who = nobody;
}
static void tls_bye(Stream *s) { // so the other knows that this is really the end
    if (!s->tls || !s->tls->ready || s->broken) return;
    ERR_clear_error();
    SSL_shutdown(s->tls->ssl);
    tls_send(s->th, s);
}
static void tls_free(Stream *s) {
    Tls *t = s->tls;
    SSL_CTX_free(s->keys);
    drop(s->th, s->name);
    if (!t) return;
    SSL_free(t->ssl);
    if (t->out) drop(s->th, STR(t->out));
    drop(s->th, t->early);
    give(s->th, t, sizeof *t);
}
static const char *tls_start(Th *th, Stream *s, bool server, i64 method) { // or why not
    struct Stdx *x = stdx_of(th);
    if (!x->wire) x->wire = malloc(65536);
    Way *w = SSL_CTX_get_ex_data(s->keys, tls_way);
    const char *name = *w->name ? w->name : s->name.t ? s->name.s->s : "";
    struct sockaddr_storage at;
    bool ip = address(name, 0, &at), any = server || w->any || SSL_CTX_get_verify_mode(s->keys) == SSL_VERIFY_NONE;
    if (!any && !*name) return "peer_name is missing, the name that the other side must have";
    Tls *t = s->tls = take(th, sizeof *t);
    BIO *b = BIO_new(tls_bio);
    BIO_set_data(b, s); BIO_set_init(b, 1);
    *t = (Tls){.ssl = SSL_new(s->keys), .early = NIL, .who = nobody};
    SSL_set_bio(t->ssl, b, b);
    if (method) { SSL_set_min_proto_version(t->ssl, method & 32 ? TLS1_2_VERSION : TLS1_3_VERSION); SSL_set_max_proto_version(t->ssl, method & 64 ? TLS1_3_VERSION : TLS1_2_VERSION); }
    if (server) SSL_set_accept_state(t->ssl);
    else {
        if (*name && !ip) SSL_set_tlsext_host_name(t->ssl, name);
        if (!any && ip) X509_VERIFY_PARAM_set1_ip_asc(SSL_get0_param(t->ssl), name); else if (!any) X509_VERIFY_PARAM_set1_host(SSL_get0_param(t->ssl), name, 0);
        SSL_set_connect_state(t->ssl);
        SSL_do_handshake(t->ssl);
        tls_send(th, s);
    }
    char *old = s->b; // who asked to pass to TLS may have read already where it begins. What came before is not text any more: nobody can slip it in
    size_t from = s->at, n = s->len - s->at;
    s->b = NULL; s->at = s->len = s->room = 0;
    if (n) tls_came(s, old + from, n);
    free(old);
    if (!s->on && !s->eof && !uv_read_start(&s->s, uv_room, uv_came)) s->on = true;
    return NULL;
}

static void uv_room(uv_handle_t *h, size_t n, uv_buf_t *b) {
    Stream *s = h->data;
    if (s->tls) { *b = uv_buf_init(stdx_of(s->th)->wire, 65536); return; } // it is opened before anybody else reads
    stream_own(s);
    stream_room(s, 65536);
    *b = uv_buf_init(s->b + s->len, 65536);
}
static void uv_came(uv_stream_t *h, ssize_t n, const uv_buf_t *b) {
    Stream *s = h->data;
    if (n > 0 && s->tls) tls_came(s, b->base, (size_t)n); else if (n > 0) s->len += (size_t)n;
    if (n < 0) { s->eof = true; s->wrong = n == UV_EOF ? 0 : (int)n; if (s->tls) tls_over(s, "the other side closed"); }
    bool waits = task_at(s->th, s->reader);
    if (waits && stream_has(s)) ends(s->th, s->reader, stream_take(s->th, s));
    if (s->eof || (!waits && s->len - s->at > 1 << 18)) { uv_read_stop(h); s->on = false; } // who sends has to wait
    http_came(s);
    if (s->at < s->len || !s->b) return;
    struct Stdx *x = stdx_of(s->th); // nothing is left there: who comes next can use it. A connection that waits has none
    if (x->spare) free(s->b); else { x->spare = s->b; x->nspare = s->room; }
    s->b = NULL; s->at = s->len = s->room = 0;
}
static Value stream_read(Th *th, Value *v, u64 want, int how) {
    STREAM(s, 0);
    if (!s->read) return io_wrong(th, UV_EBADF, "Read of %llu bytes failed", (unsigned long long)want);
    if (s->kind == S_UV && task_at(th, s->reader)) RAISE("Error", "another coroutine is using this stream");
    s->want = want; s->how = how;
    if (s->kind != S_UV) s->eof = false;
    if (stream_has(s)) return stream_take(th, s);
    if (s->kind == S_MEMORY) { s->eof = true; stream_has(s); return stream_take(th, s); }
    if (s->kind == S_FILE) return stream_job(th, s, *v, stream_fill, NIL);
    if (!s->on) { int e = uv_read_start(&s->s, uv_room, uv_came); if (e) return io_wrong(th, e, "Read of %llu bytes failed", (unsigned long long)want); s->on = true; }
    s->reader = ph_waits(th, s->timeout);
    return NIL;
}
typedef struct { uv_write_t r; Th *th; PhTicket who; Value text, more; u32 len; } Write;
static void uv_wrote(uv_write_t *r, int e) {
    Write *w = (Write *)r;
    Stream *s = r->handle->data;
    if (e) s->broken = true;
    ends(w->th, w->who, e ? io_wrong(w->th, e, "fwrite(): Send of %u bytes failed", w->len) : INT(w->len));
    drop(w->th, w->text); drop(w->th, w->more);
    give(w->th, w, sizeof *w);
    http_came(s);
}
static Value uv_send(Th *th, Stream *s, Str *t, Str *more, size_t queue, u32 len) { // as it is. len: what who writes will hear
    uv_buf_t b[2] = {{.base = t->s, .len = t->len}};
    if (more) b[1] = (uv_buf_t){.base = more->s, .len = more->len};
    int n = s->broken ? UV_EPIPE : uv_try_write(&s->s, b, more ? 2 : 1);
    if (n >= 0 && (size_t)n == b[0].len + b[1].len) return INT(len);
    if (n < 0 && n != UV_EAGAIN && n != UV_ENOSYS) { s->broken = true; return io_wrong(th, n, "fwrite(): Send of %u bytes failed", len); }
    if (n < 0) n = 0;
    for (int i = 0; i < 2; i++) { u32 gone = (u32)n < b[i].len ? (u32)n : (u32)b[i].len; b[i].base += gone; b[i].len -= gone; n -= (int)gone; }
    Write *w = take(th, sizeof *w);
    *w = (Write){.th = th, .text = copy(STR(t)), .more = more ? copy(STR(more)) : NIL, .len = len, .who = {UINT32_MAX, 0}};
    int e = uv_write(&w->r, &s->s, b, more ? 2 : 1, uv_wrote);
    if (e) { drop(th, w->text); drop(th, w->more); give(th, w, sizeof *w); return io_wrong(th, e, "fwrite(): Send of %u bytes failed", len); }
    if (uv_stream_get_write_queue_size(&s->s) < queue) return INT(len);
    w->who = s->tls && task_at(th, s->tls->who) ? s->tls->who : ph_waits(th, s->timeout);
    return NIL;
}
static Value uv_put(Th *th, Stream *s, Str *t, Str *more, size_t queue) { // more: goes right after t, or NULL. queue: how much may be on its way before who writes has to wait
    u32 len = t->len + (more ? more->len : 0);
    return s->tls ? tls_put(th, s, t, more, queue, len) : uv_send(th, s, t, more, queue, len);
}
static void uv_text(Stream *s, const char *t) { Value x = str_lit(s->th, t); drop(s->th, uv_put(s->th, s, x.s, NULL, SIZE_MAX)); drop(s->th, x); }
static Value stream_write(Th *th, Value *v, Str *t) {
    Value wrong;
    Stream *s = stream_of(th, v, &wrong, true);
    if (!s) return wrong;
    if (!s->write) return io_wrong(th, UV_EBADF, "fwrite(): Write of %u bytes failed", t->len);
    if (!t->len) return INT(0);
    if (s->kind == S_MEMORY) {
        size_t at = s->append ? s->len : s->at, end = at + t->len;
        if (end > s->room) s->b = realloc(s->b, s->room = end * 2);
        memcpy(s->b + at, t->s, t->len);
        s->at = end;
        if (end > s->len) s->len = end;
        return INT(t->len);
    }
    if (s->kind == S_FILE) {
        if (s->fd == 1) finish(th);
        return stream_job(th, s, *v, stream_pour, copy(STR(t)));
    }
    return uv_put(th, s, t, NULL, 0);
}
static Value stream_given(Th *th, uv_os_sock_t sock, int fd, char how, const char *path);
STD(fopen) {
    const char *path = v->s->s, *m = v[1].s->s;
    bool plus = strchr(m, '+');
    int how = *m == 'r' ? 0 : *m == 'w' ? UV_FS_O_CREAT | UV_FS_O_TRUNC : *m == 'a' ? UV_FS_O_CREAT | UV_FS_O_APPEND : *m == 'x' ? UV_FS_O_CREAT | UV_FS_O_EXCL : *m == 'c' ? UV_FS_O_CREAT : -1;
    if (how < 0) return io_wrong(th, 0, "fopen(%s): Failed to open stream: `%s' is not a valid mode for fopen", path, m);
    if (!strcmp(path, "php://stdin") || !strcmp(path, "php://stdout") || !strcmp(path, "php://stderr")) { Value i = INT(path[8] == 'i' ? 0 : path[8] == 'o' ? 1 : 2), e; stream_of(th, &i, &e, false); th->failed = false; return copy(stdx_of(th)->std[i.i]); }
    if (!strncmp(path, "php://fd/", 9) || !strncmp(path, "php://handle/", 13)) { // what the parent gave us: a number of C, or, on Windows, of the system
        i64 no = atoll(strrchr(path, '/') + 1);
        return stream_given(th, path[6] == 'f' ? sock_given((int)no) : (uv_os_sock_t)no, path[6] == 'f' ? (int)no : -1, *m, path);
    }
    bool memory = !strcmp(path, "php://memory") || !strncmp(path, "php://temp", 10);
    int fd = memory ? -1 : FS(open(NULL, &r, path, how | (plus ? UV_FS_O_RDWR : *m == 'r' ? UV_FS_O_RDONLY : UV_FS_O_WRONLY), 0666, NULL));
    if (!memory && fd < 0) return io_wrong(th, fd, "fopen(%s): Failed to open stream", path);
    if (!memory && (fs_of(fd).st_mode & S_IFMT) == S_IFDIR) { FS(close(NULL, &r, fd, NULL)); return io_wrong(th, UV_EISDIR, "fopen(%s): Failed to open stream", path); }
    Stream *s = stream_new(th, memory ? S_MEMORY : S_FILE);
    s->fd = fd; s->read = memory || plus || *m == 'r'; s->write = memory || plus || *m != 'r'; s->append = *m == 'a';
    s->pos = memory || (fs_of(fd).st_mode & S_IFMT) == S_IFREG ? 0 : -1;
    snprintf(s->mode, sizeof s->mode, "%s", m);
    return stream_value(th, s);
}
STD(fclose) { STREAM(s, 0); stream_shut(s); return YES; }
STD(fread) { if (v[1].i < 1) RAISE("ValueError", "(): Argument #2 ($length) must be greater than 0"); STREAM(s, 0); return stream_read(th, v, (u64)v[1].i, s->kind == S_UV ? SOME : ALL); }
STD(fgets) { if (v[1].t == T_INT && v[1].i < 1) RAISE("ValueError", "(): Argument #2 ($length) must be greater than 0"); return stream_read(th, v, v[1].t == T_INT ? (u64)v[1].i - 1 : UINT64_MAX, LINE); }
STD(fgetc) { return stream_read(th, v, 1, LINE); }
STD(stream_get_contents) {
    if (v[2].i >= 0) { Value w[3] = {v[0], v[2], INT(0)}, r = f_fseek(th, 3, w); if (th->failed) return r; if (r.i < 0) return NO; }
    return stream_read(th, v, v[1].t == T_INT && v[1].i >= 0 ? (u64)v[1].i : UINT64_MAX, ALL);
}
STD(fwrite) {
    if (v[2].t != T_INT || v[2].i >= v[1].s->len) return stream_write(th, v, v[1].s);
    Str *t = str_new(th, v[1].s->s, v[2].i > 0 ? (size_t)v[2].i : 0);
    Value r = stream_write(th, v, t);
    drop(th, STR(t));
    return r;
}
STD(feof) { STREAM(s, 0); return BOOL(s->eof && s->at == s->len); }
STD(ftell) { STREAM(s, 0); return s->kind == S_MEMORY ? INT((i64)s->at) : s->kind == S_FILE && s->pos >= 0 ? INT(s->pos - (i64)(s->len - s->at)) : NO; }
STD(fseek) {
    STREAM(s, 0);
    if (s->kind >= S_UV || s->pos < 0) return INT(-1);
    uv_stat_t t = v[2].i == 2 && s->kind == S_FILE ? fs_of(s->fd) : (uv_stat_t){0};
    i64 to = v[1].i + (v[2].i == 1 ? f_ftell(th, 1, v).i : v[2].i == 2 ? s->kind == S_MEMORY ? (i64)s->len : (i64)t.st_size : 0);
    if (to < 0 || (s->kind == S_MEMORY && to > (i64)s->len)) return INT(-1);
    s->eof = false;
    if (s->kind == S_MEMORY) s->at = (size_t)to; else { s->pos = to; s->at = s->len = 0; }
    return INT(0);
}
STD(rewind) { Value w[3] = {v[0], INT(0), INT(0)}, r = f_fseek(th, 3, w); return th->failed ? r : BOOL(!r.i); }
STD(ftruncate) {
    if (v[1].i < 0) RAISE("ValueError", "(): Argument #2 ($size) must be greater than or equal to 0");
    STREAM(s, 0);
    if (!s->write || s->kind >= S_UV) return NO;
    if (s->kind == S_FILE) return BOOL(!FS(ftruncate(NULL, &r, s->fd, v[1].i, NULL)));
    size_t size = (size_t)v[1].i;
    if (size > s->room) s->b = realloc(s->b, s->room = size);
    if (size > s->len) memset(s->b + s->len, 0, size - s->len);
    s->len = size;
    if (s->at > size) s->at = size;
    return YES;
}
STD(fflush) { STREAM(s, 0); return YES; }
STD(fsync) { STREAM(s, 0); return BOOL(s->kind == S_FILE && !FS(fsync(NULL, &r, s->fd, NULL))); }
STD(fstat) { STREAM(s, 0); uv_stat_t t = s->kind == S_FILE ? fs_of(s->fd) : (uv_stat_t){.st_size = s->len, .st_mode = 33206}; return stat_value(th, &t); }
STD(stream_isatty) { STREAM(s, 0); return BOOL(s->kind == S_UV ? s->h.type == UV_TTY : s->kind == S_FILE && uv_guess_handle(s->fd) == UV_TTY); }
STD(stream_set_timeout) { STREAM(s, 0); s->timeout = (double)v[1].i + (double)v[2].i / 1e6; return YES; }
STD(stream_get_meta_data) {
    STREAM(s, 0);
    Arr *a = arr_new(th);
    arr_put(th, a, "timed_out", BOOL(0)); arr_put(th, a, "blocked", BOOL(1)); arr_put(th, a, "eof", BOOL(s->eof && s->at == s->len));
    arr_put(th, a, "stream_type", str_lit(th, s->kind == S_MEMORY ? "MEMORY" : s->kind == S_FILE ? "STDIO" : s->kind == S_DOOR || s->h.type == UV_TCP ? sock_kind(s) : s->h.type == UV_TTY ? "tty" : "pipe"));
    arr_put(th, a, "mode", str_lit(th, s->mode)); arr_put(th, a, "unread_bytes", INT((i64)(s->len - s->at))); arr_put(th, a, "seekable", BOOL(s->kind < S_UV && s->pos >= 0));
    if (s->tls && s->tls->ready) {
        Arr *c = arr_new(th);
        const SSL_CIPHER *k = SSL_get_current_cipher(s->tls->ssl);
        const u8 *p; unsigned n;
        arr_put(th, c, "protocol", str_lit(th, SSL_get_version(s->tls->ssl))); arr_put(th, c, "cipher_name", str_lit(th, SSL_CIPHER_get_name(k))); arr_put(th, c, "cipher_bits", INT(SSL_CIPHER_get_bits(k, NULL)));
        arr_put(th, c, "cipher_version", str_lit(th, SSL_get_version(s->tls->ssl)));
        SSL_get0_alpn_selected(s->tls->ssl, &p, &n);
        if (n) arr_put(th, c, "alpn_protocol", TXT((char *)p, n));
        arr_put(th, a, "crypto", ARR(c));
    }
    return ARR(a);
}
STD(fputcsv) { // $stream, $fields, $separator, $enclosure, $escape, $eol
    Str *out = str_new(th, "", 0);
    char sep = *v[2].s->s, q = *v[3].s->s, esc = *v[4].s->s, stop[] = {sep, q, esc ? esc : q, '\n', '\r', '\t', ' ', 0};
    bool first = true;
    EACH(v[1].a, i, x) {
        if (!first) out = str_add(th, out, &sep, 1);
        first = false;
        Str *t = to_str(th, x);
        bool in = false, quoted = false;
        for (u32 k = 0; k < t->len && !quoted; k++) quoted = t->s[k] && strchr(stop, t->s[k]);
        if (!quoted) out = str_add(th, out, t->s, t->len);
        else {
            out = str_add(th, out, &q, 1);
            for (u32 k = 0; k < t->len; k++) { if (esc && esc != q && t->s[k] == esc) in = true; else if (!in && t->s[k] == q) out = str_add(th, out, &q, 1); else in = false; out = str_add(th, out, t->s + k, 1); }
            out = str_add(th, out, &q, 1);
        }
        drop(th, STR(t));
    }
    out = str_add(th, out, v[5].s->s, v[5].s->len);
    Value r = stream_write(th, v, out);
    drop(th, STR(out));
    return r;
}

STD(is_resource) { struct Stdx *x = stdx_of(th); return BOOL(v->t == T_MEM && (v->m->type == x->proc || (v->m->type == stream_type(th) && ((Stream *)THING(*v))->open))); }

// ---- sockets. The functions of PHP are in the table, written in ph with these

static Value uv_wrong(Th *th, int e) { Arr *a = arr_new(th); arr_push(th, a, INT(e < 0 ? -e : e)); arr_push(th, a, str_lit(th, io_text(e))); return ARR(a); } // for $error_code and $error_message
typedef struct { PhJob j; Value host; int family, e; struct addrinfo *list; } Dns;
static void dns_ask(PhJob *j) { Dns *d = (Dns *)j; d->e = getaddrinfo(d->host.s->s, NULL, &(struct addrinfo){.ai_socktype = SOCK_STREAM, .ai_family = d->family}, &d->list); }
static Value dns_over(Th *th, PhJob *j) {
    Dns *d = (Dns *)j;
    Arr *a = arr_new(th);
    for (struct addrinfo *i = d->e ? NULL : d->list; i; i = i->ai_next) { char b[80]; if (!uv_ip_name(i->ai_addr, b, sizeof b)) arr_push(th, a, str_lit(th, b)); }
    if (!d->e) freeaddrinfo(d->list);
    drop(th, d->host);
    give(th, d, sizeof *d);
    return ARR(a);
}
STD(_resolve) { // the addresses of a name
    uv(th); // Windows wants its sockets ready
    Dns *d = take(th, sizeof *d);
    *d = (Dns){{.work = dns_ask, .after = dns_over}, copy(v[0]), v[1].i == 4 ? AF_INET : AF_UNSPEC, 0, NULL};
    return ph_job(th, &d->j);
}
static int address(const char *host, i64 port, struct sockaddr_storage *to) { // how long it is, or 0. Without a port it is a path
    if (port >= 0) return !uv_ip4_addr(host, (int)port, (struct sockaddr_in *)to) ? sizeof(struct sockaddr_in) : !uv_ip6_addr(host, (int)port, (struct sockaddr_in6 *)to) ? sizeof(struct sockaddr_in6) : 0;
    struct sockaddr_un *u = (struct sockaddr_un *)to;
    size_t n = strlen(host) + 1;
    if (n > sizeof u->sun_path) return 0;
    u->sun_family = AF_UNIX;
    memcpy(u->sun_path, host, n);
    return (int)(offsetof(struct sockaddr_un, sun_path) + n);
}
static bool is_pipe(Value *v) { return v[1].i < 0 && !strncmp(v->s->s, "\\\\", 2); } // \\.\pipe\name, of Windows
static Value sock_stream(Th *th, uv_os_sock_t got, const char *who);
typedef struct { uv_connect_t r; Th *th; PhTicket who; Stream *s; } Connect;
static void uv_connected(uv_connect_t *r, int e) {
    Connect *c = (Connect *)r;
    if (e) stream_end(c->th, c->s); else if (c->s->h.type == UV_TCP) uv_tcp_nodelay(&c->s->tcp, 1);
    ends(c->th, c->who, e ? uv_wrong(c->th, e) : stream_value(c->th, c->s));
    give(c->th, c, sizeof *c);
}
typedef struct { PhJob j; struct sockaddr_storage to; int size, e; double limit; uv_os_sock_t fd; } Near;
static void near_ask(PhJob *j) { // it waits if too many are in line there, and each system tells it in its own way: so on another thread, as for names
    Near *n = (Near *)j;
    if ((n->fd = socket(AF_UNIX, SOCK_STREAM, 0)) == NO_SOCKET) { n->e = SOCK_WRONG; return; }
    if (n->limit >= 0) sock_limit(n->fd, n->limit);
    if (connect(n->fd, (struct sockaddr *)&n->to, n->size)) { n->e = SOCK_WRONG; sock_close(n->fd); }
}
static Value near_over(Th *th, PhJob *j) {
    Near *n = (Near *)j;
    Value r = n->e ? uv_wrong(th, n->e == UV_EAGAIN ? UV_ETIMEDOUT : n->e) : sock_stream(th, n->fd, "stream_socket_client(): Unable to connect");
    give(th, n, sizeof *n);
    return r;
}
STD(_connect) { // to an address, or, without a port, to a path
    struct sockaddr_storage to;
    int size = is_pipe(v) ? 0 : address(v->s->s, v[1].i, &to);
    if (!size && !is_pipe(v)) return uv_wrong(th, v[1].i < 0 ? UV_ENAMETOOLONG : UV_EINVAL);
    if (size && v[1].i < 0) {
        uv(th); // Windows wants its sockets ready
        Near *n = take(th, sizeof *n);
        *n = (Near){{.work = near_ask, .after = near_over}, to, size, 0, v[2].t == T_FLT ? v[2].d : -1, 0};
        return ph_job(th, &n->j);
    }
    Connect *c = take(th, sizeof *c);
    *c = (Connect){.th = th, .s = stream_uv(th, v[1].i >= 0 ? UV_TCP : UV_NAMED_PIPE)};
    int e = 0;
    if (v[1].i >= 0) e = uv_tcp_connect(&c->r, &c->s->tcp, (struct sockaddr *)&to, uv_connected); else uv_pipe_connect(&c->r, &c->s->pipe, v->s->s, uv_connected);
    if (e) { stream_end(th, c->s); give(th, c, sizeof *c); return uv_wrong(th, e); }
    c->who = ph_waits(th, v[2].t == T_FLT ? v[2].d : -1);
    return NIL;
}
// A socket that listens belongs to the program, and not to a loop: each thread that wants connections looks at it from its own, and accepts by itself. The value
// that stands for it can go to other threads, and the socket to other processes. Who closes it tells all of them.
typedef struct Door { pthread_mutex_t lock; uv_os_sock_t fd; struct Udp *udp; struct Eye *all; u32 eyes; _Atomic bool closed; bool gone, tls; SSL_CTX *keys; _Atomic u32 turn, parts; } Door; // turn, parts: see site_tick. eyes: that still look at the socket. gone: no value stands for it. udp: for HTTP/3. tls: who comes speaks it. keys: with these
#ifdef _WIN32
typedef struct { OVERLAPPED o; AFD_POLL_INFO ask; bool on; } Look;
#else
typedef uv_poll_t Look;
#endif
typedef struct Eye { Look p; PhJob j; struct Eye *next, *in_door; Door *d; struct Site *site; _Atomic u64 pages; _Atomic double spent; bool only; } Eye; // site: that takes all the connections; the pages it has made, and how long who asked has waited for them. A thread that looks at a door. only: for stream_select, it accepts nothing. next: of the thread. j.who: the task that waits for a connection. j: the door was closed
static void udp_less(struct Udp *u);
static pthread_mutex_t *udp_lock(struct Udp *u);
static void door_less(Door *d) { // with the lock, that it leaves
    bool over = d->closed && !d->eyes;
    if (over && d->udp) { pthread_mutex_lock(udp_lock(d->udp)); udp_less(d->udp); d->udp = NULL; }
    if (over && d->fd != NO_SOCKET) { sock_close(d->fd); d->fd = NO_SOCKET; }
    over &= d->gone;
    pthread_mutex_unlock(&d->lock);
    if (over) { pthread_mutex_destroy(&d->lock); SSL_CTX_free(d->keys); free(d); }
}
static void door_came(Eye *e, int bad);
static void handle_free(uv_handle_t *h) { free(h); }
#ifdef _WIN32
// Not uv_poll: it asks AFD to be the only one that looks at the socket. If two processes do it each stops the other for ever, and nothing is left of the processor.
static double look_step(void *x) {
    Th *th = x;
    double again = -1;
    ResetEvent(stdx_of(th)->look);
    for (Eye *e = stdx_of(th)->eyes, *next; e; e = next) {
        next = e->next;
        if (e->p.on && HasOverlappedIoCompleted(&e->p.o)) { e->p.on = false; door_came(e, 0); again = 0; } // at once: libuv has had its turn, and who came may have said something already
    }
    return again;
}
static bool look_new(Th *th, Eye *e) {
    struct Stdx *x = stdx_of(th);
    if (x->look) return true;
    x->look = CreateEventA(NULL, TRUE, FALSE, NULL);
    x->peer = (void *)socket(AF_INET, SOCK_STREAM, 0); // the question can be made to any socket
    ph_add(th, (PhLoop){.fd = (PhFd *)&x->look, .step = look_step, .x = th});
    return true;
}
static void look_at(Th *th, Eye *e) { // until somebody comes, once
    struct Stdx *x = stdx_of(th);
    if (e->p.on) return;
    e->p.o = (OVERLAPPED){.Internal = STATUS_PENDING, .hEvent = x->look};
    e->p.ask = (AFD_POLL_INFO){.Timeout.QuadPart = INT64_MAX, .NumberOfHandles = 1, .Handles[0] = {.Handle = (HANDLE)e->d->fd, .Events = 0x80}}; // AFD_POLL_ACCEPT
    NTSTATUS s = NtDeviceIoControlFile(x->peer, x->look, NULL, NULL, (IO_STATUS_BLOCK *)&e->p.o, 0x12024, &e->p.ask, sizeof e->p.ask, &e->p.ask, sizeof e->p.ask); // IOCTL_AFD_POLL
    e->p.on = s >= 0;
    for (Eye *o = x->eyes; o; o = o->next) if (o->p.on && HasOverlappedIoCompleted(&o->p.o)) SetEvent(x->look); // to ask puts it out, also for the others
}
static void look_end(Eye *e) {
    if (e->p.on) CancelIoEx(stdx_of(e->j.th)->peer, &e->p.o);
    while (e->p.on && !HasOverlappedIoCompleted(&e->p.o)) SwitchToThread(); // it writes in e
    free(e);
}
#define look_rest(e) // it was once
static void looks_over(struct Stdx *x) { if (x->look) { CloseHandle(x->look); closesocket((SOCKET)x->peer); } }
#else
static void look_came(uv_poll_t *p, int bad, int what) { Eye *e = (Eye *)p; if (e->site || task_at(e->j.th, e->j.who)) door_came(e, bad); else uv_poll_stop(p); } // it goes on until nobody waits
static bool look_new(Th *th, Eye *e) { return !uv_poll_init_socket(uv(th), &e->p, e->d->fd); }
static void look_at(Th *th, Eye *e) { if (!uv_is_active((uv_handle_t *)&e->p)) uv_poll_start(&e->p, UV_READABLE, look_came); }
static void look_end(Eye *e) { uv_close((uv_handle_t *)&e->p, handle_free); }
#define look_rest(e) uv_poll_stop(&e->p)
static void looks_over(struct Stdx *x) {}
#endif
static void site_over(Th *th, struct Site *w), site_came(Th *th, struct Site *w, Value c);
static Value eye_shut(Th *th, PhJob *j) { // it is not in the list of the door any more
    Eye *e = (Eye *)((char *)j - offsetof(Eye, j)), **at = &stdx_of(th)->eyes;
    while (*at != e) at = &(*at)->next;
    *at = e->next;
    Door *d = e->d;
    if (e->site) site_over(th, e->site);
    look_end(e);
    pthread_mutex_lock(&d->lock);
    d->eyes--;
    door_less(d);
    return NO; // for who waits
}
static void door_shut(Door *d) { // from any thread
    pthread_mutex_lock(&d->lock);
    d->closed = true;
    Eye *ours = NULL;
    for (Eye *e; (e = d->all);) {
        d->all = e->in_door;
        if (e->j.th->here == &here) ours = e; else ph_done(e->j.th, (PhTicket){0}, (PhValue){PH_JOB, .i = (i64)(intptr_t)&e->j});
    }
    if (!ours) { door_less(d); return; }
    pthread_mutex_unlock(&d->lock);
    Th *th = ours->j.th;
    PhTicket who = ours->j.who;
    ends(th, who, eye_shut(th, &ours->j));
}
static void door_leave(Door *d, Th *who) { // the thread of who looks at it no more. From any thread
    pthread_mutex_lock(&d->lock);
    Eye **at = &d->all, *e;
    while ((e = *at) && e->j.th != who) at = &e->in_door;
    if (e) *at = e->in_door;
    bool ours = e && who->here == &here;
    if (e && !ours) ph_done(who, (PhTicket){0}, (PhValue){PH_JOB, .i = (i64)(intptr_t)&e->j});
    pthread_mutex_unlock(&d->lock);
    if (ours) eye_shut(who, &e->j);
}
static void door_end(Door *d) { pthread_mutex_lock(&d->lock); d->gone = true; door_less(d); }
static void doors_leave(Th *th) { // this thread stops
    for (Eye *e = stdx_of(th)->eyes, *next; e; e = next) {
        Eye **at = &e->d->all;
        next = e->next;
        pthread_mutex_lock(&e->d->lock);
        while (*at && *at != e) at = &(*at)->in_door;
        bool in = *at; // if it is not, somebody told us
        if (in) *at = e->in_door;
        pthread_mutex_unlock(&e->d->lock);
        if (in) eye_shut(th, &e->j);
    }
    done_take(th);
}
static Value sock_stream(Th *th, uv_os_sock_t got, const char *who) { // a connection that is open already
    sock_mine(got);
    Stream *c = stream_uv(th, UV_TCP);
    int e = uv_tcp_open(&c->tcp, got);
    if (e) { sock_close(got); stream_end(th, c); return io_wrong(th, e, "%s", who); }
    uv_tcp_nodelay(&c->tcp, 1);
    return stream_value(th, c);
}
static Value door_next(Th *th, Door *d, uv_os_sock_t got) {
    Value v = sock_stream(th, got, "stream_socket_accept(): Accept failed");
    if (v.t != T_MEM) return v;
    Stream *s = THING(v);
    pthread_mutex_lock(&d->lock);
    if ((s->keys = d->keys)) SSL_CTX_up_ref(s->keys);
    bool tls = d->tls;
    pthread_mutex_unlock(&d->lock);
    if (tls) tls_start(th, s, true, 0);
    return v;
}
static void door_take(Eye *e, int bad) { // unless another thread was faster
    Th *th = e->j.th;
    uv_os_sock_t got = bad ? NO_SOCKET : sock_accept(e->d->fd);
    int no = bad ? bad : got == NO_SOCKET ? SOCK_WRONG : 0;
    if (no == UV_EAGAIN || no == UV_EINTR || no == UV_ECONNABORTED || no == UV_ECONNRESET) { look_at(th, e); return; }
    if (e->site) { if (no) look_rest(e); else look_at(th, e); site_came(th, e->site, no ? io_wrong(th, no, "http_serve(): Accept failed") : door_next(th, e->d, got)); return; }
    ends(th, e->j.who, no ? io_wrong(th, no, "stream_socket_accept(): Accept failed") : door_next(th, e->d, got));
}
static void door_came(Eye *e, int bad) { // somebody is there
    if (!e->site && !task_at(e->j.th, e->j.who)) return;
    if (e->only) ends(e->j.th, e->j.who, NIL);
    else door_take(e, bad);
}
static Eye *door_eye(Th *th, Door *d) { // ours, that looks. NULL: it is closed
    struct Stdx *x = stdx_of(th);
    uv(th);
    Eye *e = x->eyes;
    while (e && e->d != d) e = e->next;
    if (!e) {
        pthread_mutex_lock(&d->lock);
        if (!d->closed) { e = calloc(1, sizeof *e); e->j = (PhJob){.after = eye_shut, .th = th}; e->d = d; }
        if (e && !look_new(th, e)) { free(e); e = NULL; }
        if (e) {
            d->eyes++;
            e->in_door = d->all; d->all = e; e->next = x->eyes; x->eyes = e;
        }
        pthread_mutex_unlock(&d->lock);
    }
    if (e) look_at(th, e);
    return e;
}
static Value door_wait(Th *th, Door *d, double limit) {
    Eye *e = door_eye(th, d);
    if (!e) return NO;
    if (e->site || task_at(th, e->j.who)) RAISE("Error", "another coroutine is using this stream");
    if (!limit) { // only if somebody is there already. The socket is open as long as we have an eye on it
        uv_os_sock_t got = sock_accept(d->fd);
        if (got != NO_SOCKET) return door_next(th, d, got);
        RAISE("TimeoutError", "it took too long");
    }
    e->only = false;
    e->j.who = ph_waits(th, limit);
    return NIL;
}
static Value door_value(Th *th, uv_os_sock_t fd) { // of a socket that listens
    sock_door(fd);
    Stream *s = stream_new(th, S_DOOR);
    s->door = calloc(1, sizeof *s->door);
    s->door->fd = fd;
    pthread_mutex_init(&s->door->lock, NULL);
    s->read = s->write = false;
    sock_mine(fd);
    return stream_value(th, s);
}
static Value stream_given(Th *th, uv_os_sock_t sock, int fd, char how, const char *path) { // a socket that listens, a connection, a pipe or a file
    uv(th);
    int listens = 0, size = sizeof listens, e = 0;
    bool is = !getsockopt(sock, SOL_SOCKET, SO_ACCEPTCONN, (void *)&listens, (void *)&size);
    if (is && listens) return door_value(th, sock);
    uv_handle_type k = is ? UV_TCP : fd < 0 ? UV_UNKNOWN_HANDLE : uv_guess_handle(fd);
    if (k == UV_UNKNOWN_HANDLE) return io_wrong(th, UV_EBADF, "fopen(%s): Failed to open stream", path);
    Stream *s = k == UV_TCP || k == UV_NAMED_PIPE ? stream_uv(th, k) : stream_new(th, S_FILE);
    if (k == UV_TCP) e = uv_tcp_open(&s->tcp, sock); else if (k == UV_NAMED_PIPE) e = uv_pipe_open(&s->pipe, fd); else { s->fd = fd; s->pos = -1; }
    if (e) { stream_end(th, s); return io_wrong(th, e, "fopen(%s): Failed to open stream", path); }
    if (k != UV_TCP) { s->read = how == 'r'; s->write = how != 'r'; }
    return stream_value(th, s);
}
static Value stream_next(Th *th, Stream *s) { // the next connection
    s->waiting--;
    Stream *c = stream_uv(th, s->h.type);
    int e = uv_accept(&s->s, &c->s);
    if (e) { stream_end(th, c); return io_wrong(th, e, "stream_socket_accept(): Accept failed"); }
    if (c->h.type == UV_TCP) uv_tcp_nodelay(&c->tcp, 1);
    return stream_value(th, c);
}
static void uv_asked(uv_stream_t *h, int e) { Stream *s = h->data; if (e) return; s->waiting++; if (s->site) site_came(s->th, s->site, stream_next(s->th, s)); else if (task_at(s->th, s->reader)) ends(s->th, s->reader, s->how == READY ? NIL : stream_next(s->th, s)); }
STD(_listen) {
    struct sockaddr_storage at;
    uv(th);
    if (!is_pipe(v)) {
        int size = address(v->s->s, v[1].i, &at);
        if (!size) return uv_wrong(th, v[1].i < 0 ? UV_ENAMETOOLONG : UV_EINVAL);
        uv_os_sock_t fd = socket(at.ss_family, SOCK_STREAM, 0);
        if (fd == NO_SOCKET) return uv_wrong(th, SOCK_WRONG);
        sock_again(fd);
        if (at.ss_family == AF_INET6) setsockopt(fd, IPPROTO_IPV6, IPV6_V6ONLY, (void *)&(int){0}, sizeof(int)); // [::] is for both
        if (!bind(fd, (struct sockaddr *)&at, size) && !listen(fd, 511)) return door_value(th, fd);
        int no = SOCK_WRONG;
        sock_close(fd);
        return uv_wrong(th, no);
    }
    Stream *s = stream_uv(th, UV_NAMED_PIPE); // libuv accepts for these
    int e = uv_pipe_bind(&s->pipe, v->s->s);
    if (!e) e = uv_listen(&s->s, 511, uv_asked);
    if (e) { stream_end(th, s); return uv_wrong(th, e); }
    s->read = s->write = false;
    return stream_value(th, s);
}
STD(_accept) {
    Stream *d = v->t == T_MEM && v->m->type == stream_type(th) ? THING(*v) : NULL;
    if (d && d->kind == S_DOOR) return door_wait(th, d->door, v[1].t == T_FLT ? v[1].d : -1); // false if it is closed: another thread can do it at any time
    STREAM(s, 0);
    if (s->kind != S_UV || s->read) return NO;
    if (task_at(th, s->reader)) RAISE("Error", "another coroutine is using this stream");
    if (s->waiting) return stream_next(th, s);
    s->how = SOME;
    s->reader = ph_waits(th, v[1].t == T_FLT ? v[1].d : -1);
    return NIL;
}
STD(_ready) { // can one read from it without waiting?
    STREAM(s, 0);
    if (s->kind == S_DOOR) return BOOL(uv_os_poll(&(struct pollfd){.fd = s->door->fd, .events = POLLIN}, 1, 0) > 0);
    return BOOL(s->kind != S_UV || s->waiting || s->eof || s->at < s->len);
}
STD(_select) { // $streams, $timeout: until one of them may be ready
    Arr *a = v->a;
    EACH(a, i, x) {
        Value wrong; Stream *s = stream_of(th, x, &wrong, false);
        if (!s) return wrong;
        Eye *e = s->kind == S_DOOR ? door_eye(th, s->door) : NULL;
        if ((e && e->site) || task_at(th, e ? e->j.who : s->reader)) RAISE("Error", "another coroutine is using this stream");
        if (s->kind != S_UV || s->on || !s->read) continue;
        if (uv_read_start(&s->s, uv_room, uv_came)) return NIL; // who reads will see
        s->on = true;
    }
    PhTicket who = ph_waits(th, v[1].t == T_FLT ? v[1].d : -1);
    EACH(a, i, x) {
        Stream *s = THING(*(x->t == T_INT ? stdx_of(th)->std + x->i : x));
        Eye *e = s->kind == S_DOOR ? door_eye(th, s->door) : NULL;
        if (e) { e->only = true; e->j.who = who; } else { s->how = READY; s->reader = who; }
    }
    return NIL;
}
static const char *sock_kind(Stream *s) {
    struct sockaddr_storage a = {0}; int size = sizeof a;
    if (s->kind == S_DOOR) getsockname(s->door->fd, (struct sockaddr *)&a, (void *)&size); else uv_tcp_getsockname(&s->tcp, (struct sockaddr *)&a, &size);
    return a.ss_family == AF_UNIX ? "unix_socket" : "tcp_socket";
}
STD(stream_socket_get_name) {
    STREAM(s, 0);
    struct sockaddr_storage a; char b[1100], ip[80]; int size = sizeof a; size_t k = sizeof b;
    if (s->kind < S_UV || (s->kind == S_DOOR && v[1].i)) return NO;
    if (s->kind == S_UV && s->h.type != UV_TCP) return (v[1].i ? uv_pipe_getpeername : uv_pipe_getsockname)(&s->pipe, b, &k) ? NO : TXT(b, k);
    if ((s->kind == S_DOOR ? getsockname(s->door->fd, (struct sockaddr *)&a, (void *)&size) : (v[1].i ? uv_tcp_getpeername : uv_tcp_getsockname)(&s->tcp, (struct sockaddr *)&a, &size))) return NO;
    if (a.ss_family == AF_UNIX) { size_t at = offsetof(struct sockaddr_un, sun_path), n = (size_t)size > at ? (size_t)size - at : 0; char *p = ((struct sockaddr_un *)&a)->sun_path; return TXT(p, n && *p ? strnlen(p, n) : n > 1 && p[1] ? n : 0); }
    if (uv_ip_name((struct sockaddr *)&a, ip, sizeof ip)) return NO;
    snprintf(b, sizeof b, a.ss_family == AF_INET6 ? "[%s]:%d" : "%s:%d", ip, ntohs(a.ss_family == AF_INET6 ? ((struct sockaddr_in6 *)&a)->sin6_port : ((struct sockaddr_in *)&a)->sin_port));
    return str_lit(th, b);
}
STD(_tls) { // $stream, $options or null for those it has, $server, $how: 0 only the options, 1 begins, 2 waits until the two sides agree; $name of the other, $timeout, $method
    STREAM(s, 0);
    if (s->kind != S_DOOR && (s->kind != S_UV || !s->read || !s->write)) RAISE("TypeError", "(): Argument #1 ($stream) must be a socket");
    bool door = s->kind == S_DOOR, server = v[2].i || door;
    SSL_CTX **keys = door ? &s->door->keys : &s->keys;
    if (v[4].s->len) set(th, &s->name, copy(v[4]));
    if (s->tls) return YES;
    if (v[1].t == T_ARR || (v[3].i && !*keys)) { // what is open already goes on with the old ones
        Value no;
        SSL_CTX *c = tls_keys(th, v + 1, server, &no), *old;
        if (!c) return no;
        if (door) pthread_mutex_lock(&s->door->lock);
        old = *keys; *keys = c;
        if (door) pthread_mutex_unlock(&s->door->lock);
        SSL_CTX_free(old);
    }
    if (!v[3].i) return YES;
    if (door) { pthread_mutex_lock(&s->door->lock); s->door->tls = true; pthread_mutex_unlock(&s->door->lock); return YES; }
    if (v[6].i && !(v[6].i & 96)) RAISE("ValueError", "only TLS 1.2 and 1.3 are there");
    if (task_at(th, s->reader)) RAISE("Error", "another coroutine is using this stream");
    const char *no = tls_start(th, s, server, v[6].i);
    if (no) return io_wrong(th, 0, "SSL: %s", no);
    if (v[3].i < 2 || s->tls->ready) return YES;
    if (s->broken || s->eof) return NO;
    s->tls->who = ph_waits(th, v[5].t == T_FLT ? v[5].d : -1);
    return NIL;
}
static void uv_said(uv_shutdown_t *r, int e) { free(r); }
STD(stream_socket_shutdown) { // the other reads the end, and can still write
    STREAM(s, 0);
    if (s->kind != S_UV) return NO;
    if (!v[1].i) return YES;
    uv_shutdown_t *r = malloc(sizeof *r);
    s->write = false;
    tls_bye(s);
    if (!uv_shutdown(r, &s->s, uv_said)) return YES;
    free(r);
    return NO;
}

// ---- HTTP server: http_serve, in the table, finds the socket and gives it to serve(). header() and the others find the request from the buffer where they would write: Echo.page

typedef struct Piece { struct Piece *next; Str *s; } Piece;
typedef struct Page { // a request and its answer
    struct Http *h; struct Page *next, **in;  // of its connection
    Task *task; double began, until;          // who makes it. until: while it comes, or goes, it is too late if this has passed
    i64 id;                                   // of its stream
    Value method; Str *url, *name, *value, *body; Arr *heads; // of the request, while it comes
    size_t size;                              // of its head
    int wrong;                                // the status for a request that is refused
    bool done, silent, sent, chunks, over, gone; // silent: they want only the head of the answer. over: all of the answer is written. gone: nobody wants it any more
    Echo *out; Value list; i64 status, length, wrote; // the answer: its headers, how long it will be, how much has been written
    Piece *parts, *now; u32 at; PhTicket who;  // of many: what the other has not yet, the first one from at. now: from here on nobody has taken it. who: flush() waits for that
} Page;
typedef struct How { // HTTP with many pages at once
    int (*head)(Page *p, nghttp2_nv *all, size_t n, bool body); // the head of the answer goes
    void (*more)(Page *p), (*cut)(Page *p), (*last)(struct Http *h, bool end), (*came)(struct Http *h), (*go)(struct Http *h), (*end)(struct Http *h); // the page has more to send; it went wrong in the middle; no other page; bytes came; bytes can go
} How;
typedef struct Http { // a connection. It has no coroutine: only the function that makes a page runs in one
    llhttp_t p;                               // first: its functions get this
    enum { ASKS, PAGE, SENDS, MULTI, LEAVES, OVER } at; // a request comes; the function runs; the answer goes. Or all of them together. At the end all has gone, and who asked has to read it before we close
    Stream *s; Mem *of;                       // of: the value of s, that is ours
    struct Site *site; struct Http *next, **in; // whose it is; the others there
    Page *pages; u32 busy;                    // HTTP/1 has one. busy: how many functions run
    const How *how; nghttp2_session *two;     // of many
    struct Http *soon; bool is_soon;          // see http_soon
    uv_timer_t *clock; double until;          // when clock rings it is over, if no function runs and until has passed
    size_t most;                              // of the body of a request
    bool fresh, keep, last, said, up;         // fresh: it has asked nothing yet. keep: another request can come. last: not any more. said: and what was on its way is here. up: it has become a WebSocket
} Http;

static int page_no(Page *p, int status) { p->wrong = status; return -1; }
static int page_add(Page *p, Str **to, const char *at, size_t n) { if ((p->size += n) > 1 << 16) return page_no(p, 431); *to = str_add(p->h->s->th, *to, at, n); return 0; }
static int page_header(Page *p) { // one is complete
    Th *th = p->h->s->th;
    for (char *c = p->name->s; *c; c++) *c = (char)low((u8)*c);
    Value *old = arr_get(p->heads, p->name->s);
    if (old && !strcmp(p->name->s, "host")) return page_no(p, 400);
    if (old) { // both, in one
        Str *more = p->value;
        p->value = str_add(th, str_puts(th, str_new(th, old->s->s, old->s->len), strcmp(p->name->s, "cookie") ? ", " : "; "), more->s, more->len);
        drop(th, STR(more));
    }
    arr_put(th, p->heads, p->name->s, STR(p->value));
    p->name->len = 0; p->name->s[0] = 0;
    p->value = str_new(th, "", 0);
    return 0;
}
static int page_body(Page *p, const char *at, size_t n) { if (p->body->len + n > p->h->most) return page_no(p, 413); p->body = str_add(p->h->s->th, p->body, at, n); return 0; }
static Page *page_new(Th *th, Http *h) {
    Page *p = take(th, sizeof *p);
    *p = (Page){.h = h, .next = h->pages, .in = &h->pages, .method = NIL, .url = str_new(th, "", 0), .name = str_new(th, "", 0), .value = str_new(th, "", 0), .body = str_new(th, "", 0), .heads = arr_new(th),
        .list = NIL, .status = 200, .length = -1, .who = nobody, .until = ph_now() + h->s->timeout};
    if (p->next) p->next->in = &p->next;
    if (h->how) h->fresh = false;
    return h->pages = p;
}
static void sheet_give(Th *th, Str *s) { // the system gives a new one with pages to clear, and takes it back at once: that was half the time of a page of 100 KB
    if (s->rc > 1 || th->sheet || s->cap < SMALL || s->cap > 1 << 20) drop(th, STR(s)); else { s->len = 0; th->sheet = s; }
}
static void page_over(Th *th, Page *p) { if (p->out) { p->out->page = NULL; out_drop(th, p->out); p->out = NULL; } } // what a child still writes goes nowhere
static void page_free(Th *th, Page *p) {
    if ((*p->in = p->next)) p->next->in = p->in;
    page_over(th, p);
    if (p->heads) { drop(th, STR(p->url)); drop(th, STR(p->body)); drop(th, ARR(p->heads)); }
    for (Piece *a; (a = p->parts);) { p->parts = a->next; sheet_give(th, a->s); give(th, a, sizeof *a); }
    drop(th, p->list); drop(th, p->method); drop(th, STR(p->name)); drop(th, STR(p->value));
    ends(th, p->who, NO);
    give(th, p, sizeof *p);
}

static int one_url(llhttp_t *l, const char *at, size_t n) { Page *p = ((Http *)l)->pages; return page_add(p, &p->url, at, n); }
static int one_name(llhttp_t *l, const char *at, size_t n) { Page *p = ((Http *)l)->pages; return page_add(p, &p->name, at, n); }
static int one_value(llhttp_t *l, const char *at, size_t n) { Page *p = ((Http *)l)->pages; return page_add(p, &p->value, at, n); }
static int one_header(llhttp_t *l) { return page_header(((Http *)l)->pages); }
static int one_head(llhttp_t *l) { // all of them are
    Http *h = (Http *)l;
    Page *p = h->pages;
    if (l->http_minor && !arr_get(p->heads, "host")) return page_no(p, 400);
    if (l->content_length > h->most) return page_no(p, 413);
    Value *x = arr_get(p->heads, "expect");
    if (x && !cmp_text(x->s->s, x->s->len, "100-continue", 12, true)) uv_text(h->s, "HTTP/1.1 100 Continue\r\n\r\n");
    return 0;
}
static int one_body(llhttp_t *l, const char *at, size_t n) { return page_body(((Http *)l)->pages, at, n); }
static int one_done(llhttp_t *l) {
    Http *h = (Http *)l;
    h->pages->done = true;
    h->pages->method = str_lit(h->s->th, llhttp_method_name((llhttp_method_t)l->method));
    h->keep = llhttp_should_keep_alive(l) && !h->last;
    return HPE_PAUSED;
}
static const llhttp_settings_t one_calls = {.on_url = one_url, .on_header_field = one_name, .on_header_value = one_value, .on_header_value_complete = one_header, .on_headers_complete = one_head,
    .on_body = one_body, .on_message_complete = one_done};
static bool one_fed(Http *h) { // what came goes to the parser, no further than the end of a request
    Stream *s = h->s;
    Page *p = h->pages;
    while (!p->done && !p->wrong && s->at < s->len) {
        int e = llhttp_execute(&h->p, s->b + s->at, s->len - s->at);
        s->at = e == HPE_OK ? s->len : (size_t)(llhttp_get_error_pos(&h->p) - s->b);
        if (e == HPE_PAUSED) llhttp_resume(&h->p); else if (e == HPE_PAUSED_UPGRADE) llhttp_resume_after_upgrade(&h->p); else if (e && !p->wrong) p->wrong = 400;
    }
    return p->done || p->wrong || s->eof;
}

static const char *within(const char *p, const char *end, const char *what, size_t n) { for (; (size_t)(end - p) >= n && (p = memchr(p, *what, (size_t)(end - p) - n + 1)); p++) if (!memcmp(p, what, n)) return p; return NULL; }
static Value param(Th *th, const char *p, const char *end, const char *name) { // of a header: ...; name="text"
    size_t n = strlen(name);
    for (; p < end; p++) {
        if (*p == '"' && !(p = memchr(p + 1, '"', (size_t)(end - p) - 1))) return NIL;
        if (*p != ';') continue;
        while (p + 1 < end && p[1] == ' ') p++;
        if ((size_t)(end - p) < n + 2 || cmp_text(p + 1, n, name, n, true) || p[n + 1] != '=') continue;
        p += n + 2;
        bool quoted = p < end && *p == '"';
        const char *e = p += quoted;
        if (quoted) e = memchr(p, '"', (size_t)(end - p)); else while (e < end && !strchr("; \t\r\n", *e)) e++;
        return e ? TXT(p, (size_t)(e - p)) : NIL;
    }
    return NIL;
}
static void http_parts(Th *th, Str *body, Str *mark, Value *post, Value *files) { // multipart/form-data
    const char *p = body->s, *end = p + body->len;
    if (body->len < mark->len || memcmp(p, mark->s + 2, mark->len - 2)) return; // mark begins with a new line, that here is not there
    for (p += mark->len - 2; end - p > 2 && *p == '\r'; ) {
        const char *line = p + 2, *data = within(p, end, "\r\n\r\n", 4), *stop = data ? within(data += 4, end, mark->s, mark->len) : NULL;
        if (!stop) return;
        Value name = NIL, file = NIL, type = NIL;
        for (const char *e; line < data - 2; line = e + 2) {
            e = within(line, data, "\r\n", 2);
            if (e - line > 20 && !cmp_text(line, 20, "content-disposition:", 20, true)) { set(th, &name, param(th, line, e, "name")); set(th, &file, param(th, line, e, "filename")); }
            if (e - line > 13 && !cmp_text(line, 13, "content-type:", 13, true)) { for (line += 13; *line == ' '; line++) {} set(th, &type, line < e ? TXT(line, (size_t)(e - line)) : NIL); }
        }
        Value x = TXT(data, (size_t)(stop - data));
        if (name.t && file.t && file.s->len) {
            Arr *a = arr_new(th);
            arr_put(th, a, "name", copy(file)); arr_put(th, a, "type", type.t ? copy(type) : TXT("", 0)); arr_put(th, a, "size", INT(x.s->len)); arr_put(th, a, "data", x);
            form_put(th, files, name.s, ARR(a));
        } else if (name.t && !file.t) form_put(th, post, name.s, x);
        else { drop(th, x); drop(th, name); }
        drop(th, file); drop(th, type);
        p = stop + mark->len;
    }
}
static const char *http_reason(char *b, int status) { // NOT_FOUND -> Not Found
    snprintf(b, 48, "%s", status == 200 ? "OK" : llhttp_status_name((llhttp_status_t)status));
    for (char *c = b + 1; status != 200 && *c; c++) *c = *c == '_' ? ' ' : c[-1] == ' ' ? *c : (char)low((u8)*c);
    return b;
}
static void quic_ip(struct Quic *q, char *b, size_t n);
static Value page_request(Th *th, Page *p) { // as the function gets it
    Stream *s = p->h->s;
    Arr *a = arr_new(th);
    const char *u = p->url->s, *q;
    if (*u != '/' && (q = strstr(u, "://"))) u = (q = strchr(q + 3, '/')) ? q : "/";
    if (!(q = strchr(u, '?'))) q = u + strlen(u);
    p->silent = !strcmp(p->method.s->s, "HEAD");
    arr_put(th, a, "method", p->method);
    p->method = NIL;
    arr_put(th, a, "path", STR(url_plain(th, u, (size_t)(q - u), true)));
    Value w[2] = {*q ? TXT(q + 1, strlen(q + 1)) : TXT("", 0), NIL}, post = ARR(arr_new(th)), files = ARR(arr_new(th)), cookies = ARR(arr_new(th)), *x;
    f_parse_str(th, 2, w);
    drop(th, w[0]);
    arr_put(th, a, "query", w[1]);
    arr_put(th, a, "uri", STR(p->url));
    if ((x = arr_get(p->heads, "cookie"))) for (const char *c = x->s->s, *e, *is; *c; c = *e ? e + 1 : e) {
        while (*c == ' ') c++;
        if (!(e = strchr(c, ';'))) e = c + strlen(c);
        if ((is = memchr(c, '=', (size_t)(e - c)))) form_put(th, &cookies, str_new(th, c, (size_t)(is - c)), STR(url_plain(th, is + 1, (size_t)(e - is - 1), false)));
    }
    if ((x = arr_get(p->heads, "content-type"))) {
        const char *t = x->s->s; size_t n = strcspn(t, "; ");
        if (!cmp_text(t, n, "application/x-www-form-urlencoded", 33, true)) { w[0] = STR(p->body); w[1] = post; f_parse_str(th, 2, w); post = w[1]; }
        else if (!cmp_text(t, n, "multipart/form-data", 19, true)) {
            Value m = param(th, t, t + x->s->len, "boundary");
            Str *mark = str_new(th, "\r\n--", 4);
            if (m.t) { mark = str_add(th, mark, m.s->s, m.s->len); drop(th, m); http_parts(th, p->body, mark, &post, &files); }
            drop(th, STR(mark));
        }
    }
    arr_put(th, a, "headers", ARR(p->heads)); arr_put(th, a, "cookies", cookies); arr_put(th, a, "post", post); arr_put(th, a, "files", files); arr_put(th, a, "body", STR(p->body));
    struct sockaddr_storage peer; char ip[80] = ""; int size = sizeof peer;
    if (s->quic) quic_ip(s->quic, ip, sizeof ip);
    else if (s->h.type == UV_TCP && !uv_tcp_getpeername(&s->tcp, (struct sockaddr *)&peer, &size)) uv_ip_name((struct sockaddr *)&peer, ip, sizeof ip);
    arr_put(th, a, "scheme", str_lit(th, s->tls || s->quic ? "https" : "http"));
    arr_put(th, a, "ip", str_lit(th, strncmp(ip, "::ffff:", 7) ? ip : ip + 7));
    arr_put(th, a, "protocol", str_lit(th, s->quic ? "HTTP/3.0" : p->h->two ? "HTTP/2.0" : p->h->p.http_minor ? "HTTP/1.1" : "HTTP/1.0"));
    p->heads = NULL;
    return ARR(a);
}
static void page_out(Th *th, Page *p) { p->out = out_new(th, NULL); p->out->page = p; p->list = ARR(arr_new(th)); }
static u32 site_port(struct Site *w);
static bool is_header(Str *s, const char *name) { size_t n = strlen(name); return s->len > n && s->s[n] == ':' && !cmp_text(s->s, n, name, n, true); }
static Str *page_head(Th *th, Page *p, bool end, bool none, Str *r) { // the lines of the head of the answer, after what r has
    char t[256];
    bool type = none || (end && !p->out->s->len), date = false, other = p->h->s->quic;
    EACH(p->list.a, i, x) {
        if (is_header(x->s, "content-length")) { p->length = atoll(x->s->s + 15); continue; }
        if (is_header(x->s, "transfer-encoding")) continue;
        if (is_header(x->s, "connection")) { if (strstr(x->s->s + 11, "close")) p->h->keep = false; continue; }
        date |= is_header(x->s, "date"); other |= is_header(x->s, "alt-svc");
        r = str_add(th, r, x->s->s, x->s->len);
        if (is_header(x->s, "content-type")) { type = true; if (strstr(x->s->s, "text/") && !strstr(x->s->s, "charset")) r = str_puts(th, r, ";charset=UTF-8"); }
        r = str_puts(th, r, "\r\n");
    }
    if (!type) r = str_puts(th, r, "Content-Type: text/html; charset=UTF-8\r\n");
    timelib_time g = {0};
    timelib_unixtime2gmt(&g, time(NULL));
    if (!date) r = str_add(th, r, t, (size_t)snprintf(t, sizeof t, "Date: %.3s, %02d %.3s %d %02d:%02d:%02d GMT\r\n", day_names[timelib_day_of_week(g.y, g.m, g.d)], (int)g.d, month_names[g.m - 1], (int)g.y, (int)g.h, (int)g.i, (int)g.s));
    if (end && !((none || p->silent) && p->length >= 0)) p->length = p->out->s->len;
    u32 port = other ? 0 : site_port(p->h->site);
    if (port) r = str_add(th, r, t, (size_t)snprintf(t, sizeof t, "Alt-Svc: h3=\":%u\"; ma=86400\r\n", port)); // HTTP/3 is there too
    if (p->length >= 0 && !none) r = str_add(th, r, t, (size_t)snprintf(t, sizeof t, "Content-Length: %lld\r\n", (long long)p->length));
    p->sent = true;
    return r;
}
static void http_soon(Http *h) { // it has something to send. It goes when the coroutines have stopped, with what the others of the same connection have made meanwhile
    struct Stdx *x = stdx_of(h->s->th);
    if (h->is_soon || h->at != MULTI) return;
    h->is_soon = true; h->soon = x->soon; x->soon = h;
}
static void http_next(Http *h) { struct Stdx *x = stdx_of(h->s->th); if (!h->is_soon) { h->is_soon = true; h->soon = x->next; x->next = h; } } // not now, but when the others have gone too
static Value many_answer(Th *th, Page *p, bool end, bool none) {
    const How *how = p->h->how;
    Str *b = p->out->s;
    p->over = end;
    if (none || p->silent) b->len = 0;
    p->wrote += b->len;
    if (!p->sent) {
        char status[8];
        Str *r = page_head(th, p, end, none, str_new(th, "", 0));
        size_t n = 1, room = (p->list.a->n + 4) * sizeof(nghttp2_nv);
        nghttp2_nv *all = take(th, room);
        all[0] = (nghttp2_nv){(u8 *)":status", (u8 *)status, 7, (size_t)snprintf(status, sizeof status, "%d", (int)p->status)};
        for (char *c = r->s, *is, *e; (is = strchr(c, ':')) && (e = strstr(is, "\r\n")); c = e + 2) {
            for (char *k = c; k < is; k++) *k = (char)low((u8)*k);
            all[n] = (nghttp2_nv){.name = (u8 *)c, .namelen = (size_t)(is - c)};
            for (is++; *is == ' '; is++) {}
            all[n].value = (u8 *)is; all[n++].valuelen = (size_t)(e - is);
        }
        if (how->head(p, all, n, !end || b->len)) p->h->s->broken = true;
        give(th, all, room);
        drop(th, STR(r));
    }
    p->out->s = str_new(th, "", 0);
    if (!b->len) drop(th, STR(b));
    else {
        Piece *a = take(th, sizeof *a), **at = &p->parts;
        *a = (Piece){NULL, b};
        while (*at) at = &(*at)->next;
        *at = a;
        if (!p->now) p->now = a;
    }
    how->more(p);
    http_soon(p->h);
    if (!end && p->now) p->who = ph_waits(th, p->h->s->timeout);
    return NIL;
}
static void page_told(Page *p) { PhTicket who = p->who; p->who = nobody; ends(p->h->s->th, who, YES); } // what flush() was waiting for
static void page_gone(Page *p, size_t n) { // the other has these bytes
    Th *th = p->h->s->th;
    for (Piece *a; n && (a = p->parts);) {
        size_t k = a->s->len - p->at;
        if (k > n) { p->at += (u32)n; return; }
        n -= k;
        p->at = 0; p->parts = a->next;
        sheet_give(th, a->s); give(th, a, sizeof *a);
    }
}
static Value page_answer(Th *th, Page *p, bool end) { // sends what can go: the head, if it has not yet, and what is in the buffer
    Http *h = p->h;
    bool none = p->status < 200 || p->status == 204 || p->status == 304;
    if (h->how) return many_answer(th, p, end, none);
    Str *b = p->out->s, *r = str_new(th, "", 0);
    char t[256], name[48];
    if (!p->sent) {
        r = page_head(th, p, end, none, str_add(th, r, t, (size_t)snprintf(t, sizeof t, "HTTP/1.1 %d %s\r\n", (int)p->status, http_reason(name, (int)p->status))));
        if (p->length < 0 && !none) { if (h->p.http_minor) { p->chunks = true; r = str_puts(th, r, "Transfer-Encoding: chunked\r\n"); } else h->keep = false; }
        r = str_puts(th, r, !h->keep ? "Connection: close\r\n\r\n" : h->p.http_minor ? "\r\n" : "Connection: keep-alive\r\n\r\n");
    }
    if (none || p->silent) b->len = 0;
    else {
        p->wrote += b->len;
        if (p->chunks && b->len) r = str_add(th, r, t, (size_t)snprintf(t, sizeof t, "%x\r\n", b->len));
        if (p->chunks) b = str_puts(th, b, b->len ? end ? "\r\n0\r\n\r\n" : "\r\n" : end ? "0\r\n\r\n" : "");
        if (end && p->length >= 0 && p->wrote != p->length) h->keep = false; // it had promised something else
    }
    p->out->s = str_new(th, "", 0);
    Value x = r->len || b->len ? uv_put(th, h->s, r, b, end ? SIZE_MAX : 0) : NIL;
    drop(th, STR(r));
    sheet_give(th, b);
    return x;
}
static Value page_flush(Th *th, Page *p) { // flush(): the answer goes in pieces
    if (p->gone || p->h->s->broken) { th->now->cancelled = true; RAISE("Cancelled", "who asked is gone"); }
    if (p->h->up) return NIL;
    return page_answer(th, p, false);
}

// ---- HTTP/2, by nghttp2. A connection is of this kind if it begins as they all do, with TLS or without

static int two_began(nghttp2_session *n, const nghttp2_frame *f, void *x) {
    Http *h = x;
    if (f->hd.type != NGHTTP2_HEADERS || f->headers.cat != NGHTTP2_HCAT_REQUEST) return 0;
    Page *p = page_new(h->s->th, h);
    p->id = f->hd.stream_id;
    nghttp2_session_set_stream_user_data(n, (int)p->id, p);
    return 0;
}
static void many_header(Page *p, const char *name, size_t n, const char *value, size_t len) {
    Th *th = p->h->s->th;
    if (p->wrong || p->done || p->task || p->sent) return;
    if (*name != ':') { if (!page_add(p, &p->name, name, n) && !page_add(p, &p->value, value, len)) page_header(p); }
    else if (n == 7 && !memcmp(name, ":method", 7)) p->method = TXT(value, len);
    else if (n == 5 && !memcmp(name, ":path", 5)) page_add(p, &p->url, value, len);
    else if (n == 10 && !memcmp(name, ":authority", 10) && !page_add(p, &p->value, value, len)) { p->name = str_puts(th, p->name, "host"); page_header(p); }
}
static int two_header(nghttp2_session *n, const nghttp2_frame *f, const u8 *name, size_t len, const u8 *value, size_t size, u8 flags, void *x) {
    Page *p = nghttp2_session_get_stream_user_data(n, f->hd.stream_id);
    if (p && f->headers.cat == NGHTTP2_HCAT_REQUEST) many_header(p, (const char *)name, len, (const char *)value, size);
    return 0;
}
static void many_ready(Page *p, bool all);
static int two_body(nghttp2_session *n, u8 flags, int id, const u8 *b, size_t len, void *x) {
    Page *p = nghttp2_session_get_stream_user_data(n, id);
    if (p && !p->wrong && page_body(p, (const char *)b, len)) many_ready(p, false);
    return 0;
}
static void http_said(Http *h);
static int two_frame(nghttp2_session *n, const nghttp2_frame *f, void *x) {
    if (f->hd.type == NGHTTP2_PING && f->hd.flags & NGHTTP2_FLAG_ACK) http_said(x);
    Page *p = f->hd.type == NGHTTP2_HEADERS || f->hd.type == NGHTTP2_DATA ? nghttp2_session_get_stream_user_data(n, f->hd.stream_id) : NULL;
    if (p && !p->sent && (f->hd.flags & NGHTTP2_FLAG_END_STREAM || p->wrong)) many_ready(p, f->hd.flags & NGHTTP2_FLAG_END_STREAM);
    return 0;
}
static void many_closed(Page *p) { if (p->task) { p->gone = true; page_told(p); } else page_free(p->h->s->th, p); } // its function will know at the next flush()
static int two_closed(nghttp2_session *n, int id, u32 why, void *x) { Page *p = nghttp2_session_get_stream_user_data(n, id); if (p) many_closed(p); return 0; }
static nghttp2_ssize two_read(nghttp2_session *n, int id, u8 *b, size_t len, u32 *flags, nghttp2_data_source *from, void *x) { // how much of the answer goes now
    Page *p = from->ptr;
    size_t left = p->now ? p->now->s->len - p->at : 0;
    if (!left && !p->over) return NGHTTP2_ERR_DEFERRED;
    *flags |= NGHTTP2_DATA_FLAG_NO_COPY | (p->over && left <= len && !(p->now && p->now->next) ? NGHTTP2_DATA_FLAG_EOF : 0);
    return (nghttp2_ssize)(left < len ? left : len);
}
static int two_data(nghttp2_session *n, nghttp2_frame *f, const u8 *head, size_t len, nghttp2_data_source *from, void *x) {
    Page *p = from->ptr;
    Th *th = p->h->s->th;
    Str **line = &stdx_of(th)->line;
    if ((*line)->len > 1 << 16) return NGHTTP2_ERR_WOULDBLOCK;
    *line = str_add(th, *line, (const char *)head, 9);
    if (!len) return 0;
    *line = str_add(th, *line, p->now->s->s + p->at, len);
    page_gone(p, len);
    if (!(p->now = p->parts)) page_told(p);
    return 0;
}
static int two_head(Page *p, nghttp2_nv *all, size_t n, bool body) {
    for (size_t i = 0; i < n; i++) all[i].flags = NGHTTP2_NV_FLAG_NONE;
    return nghttp2_submit_response2(p->h->two, (int)p->id, all, n, body ? &(nghttp2_data_provider2){.source.ptr = p, .read_callback = two_read} : NULL);
}
static void two_more(Page *p) { nghttp2_session_resume_data(p->h->two, (int)p->id); }
static void two_cut(Page *p) { nghttp2_submit_rst_stream(p->h->two, NGHTTP2_FLAG_NONE, (int)p->id, NGHTTP2_INTERNAL_ERROR); }
static int two_sent(nghttp2_session *n, const nghttp2_frame *f, void *x) { // refused: what is still coming is of no use
    Page *p = f->hd.type == NGHTTP2_HEADERS ? nghttp2_session_get_stream_user_data(n, f->hd.stream_id) : NULL;
    if (p && p->wrong && !p->done) nghttp2_submit_rst_stream(n, NGHTTP2_FLAG_NONE, (int)p->id, NGHTTP2_NO_ERROR);
    return 0;
}
static void two_last(Http *h, bool end) {
    if (end) nghttp2_submit_goaway(h->two, NGHTTP2_FLAG_NONE, nghttp2_session_get_last_proc_stream_id(h->two), NGHTTP2_NO_ERROR, NULL, 0);
    else { nghttp2_submit_shutdown_notice(h->two); nghttp2_submit_ping(h->two, NGHTTP2_FLAG_NONE, NULL); } // the answer comes after what was on its way
}
static void two_came(Http *h) {
    Stream *s = h->s;
    if (nghttp2_session_mem_recv2(h->two, (u8 *)s->b + s->at, s->len - s->at) < 0) s->broken = true;
    s->at = s->len;
}
static void two_go(Http *h) {
    Stream *s = h->s;
    Th *th = s->th;
    Str **line = &stdx_of(th)->line; // where the frames become one write
    while (!s->broken && uv_stream_get_write_queue_size(&s->s) < 1 << 18) {
        const u8 *b;
        nghttp2_ssize n = 0;
        if (*line && (*line)->rc > 1) { drop(th, STR(*line)); *line = NULL; } // the last one is still going
        if (!*line) *line = str_new(th, "", 0);
        (*line)->len = 0;
        while ((*line)->len <= 1 << 16 && (n = nghttp2_session_mem_send2(h->two, &b)) > 0) *line = str_add(th, *line, (const char *)b, (size_t)n);
        if (n < 0) s->broken = true;
        if (!(*line)->len) break;
        drop(th, uv_put(th, s, *line, NULL, SIZE_MAX));
    }
}
static void two_end(Http *h) { nghttp2_session_del(h->two); h->two = NULL; }
static const How two_how = {two_head, two_more, two_cut, two_last, two_came, two_go, two_end};
static nghttp2_session_callbacks *two_calls;
static pthread_once_t two_once = PTHREAD_ONCE_INIT;
static void two_begin(void) {
    nghttp2_session_callbacks_new(&two_calls);
    nghttp2_session_callbacks_set_on_begin_headers_callback(two_calls, two_began);
    nghttp2_session_callbacks_set_on_header_callback(two_calls, two_header);
    nghttp2_session_callbacks_set_on_data_chunk_recv_callback(two_calls, two_body);
    nghttp2_session_callbacks_set_on_frame_recv_callback(two_calls, two_frame);
    nghttp2_session_callbacks_set_on_stream_close_callback(two_calls, two_closed);
    nghttp2_session_callbacks_set_send_data_callback(two_calls, two_data);
    nghttp2_session_callbacks_set_on_frame_send_callback(two_calls, two_sent);
}
static int two_is(Stream *s) { // -1: too few bytes to tell
    size_t n = s->len - s->at;
    return memcmp(s->b + s->at, NGHTTP2_CLIENT_MAGIC, n < NGHTTP2_CLIENT_MAGIC_LEN ? n : NGHTTP2_CLIENT_MAGIC_LEN) ? 0 : n < NGHTTP2_CLIENT_MAGIC_LEN ? -1 : 1;
}
static void two_new(Http *h) {
    pthread_once(&two_once, two_begin);
    nghttp2_session_server_new(&h->two, two_calls, h);
    h->how = &two_how;
    h->at = MULTI;
    h->fresh = true;
    nghttp2_submit_settings(h->two, NGHTTP2_FLAG_NONE, (nghttp2_settings_entry[]){{NGHTTP2_SETTINGS_MAX_CONCURRENT_STREAMS, 256}, {NGHTTP2_SETTINGS_INITIAL_WINDOW_SIZE, 1 << 20}}, 2);
    nghttp2_session_set_local_window_size(h->two, NGHTTP2_FLAG_NONE, 0, 1 << 22);
}

// A site is what one thread makes of a socket: it takes its connections, reads the requests, and calls a function for each, in a coroutine and with $globals of its own. What
// that writes is the answer. The others that have the same socket, threads or processes, do the same by themselves: a connection stays where it was accepted.
typedef struct Help { Far f; struct Site *site; } Help; // another thread that does it because we asked
typedef struct { u32 threads; u64 pages; double spent, busy, at; } Load; // of a door: who takes its connections, what they have made and how long each page took, in all, the seconds that their loops were doing something
typedef struct Site {
    Th *th; Value of, fn, options; Box *globals; // of: the socket. globals: of who called, each page gets a copy
    size_t most; double wait;                 // of a request: how long its body can be; how much it can take to come, and the answer to go
    Door *door; Stream *pipe; Eye *eye; struct Nest *nest; // where the connections come from. eye: until it takes them. nest: those of HTTP/3
    Http *all; u32 n; PhTicket who;           // the connections. who: called us, and waits
    bool over, ends, now; u32 needs;          // over: no other connection will come. ends: those that are there go too, after the answer. now: they do not even end what they have begun. needs: who else has this struct
    uv_timer_t *again, *tick;                 // again: to look at the socket later. tick: of site_tick
    u32 turn, shed;                           // shed: how many connections have to go to others
    double every, was, late, flat; Load from; Help **help; u32 nhelp, least, threads, fresh, calm, hold, pause; // see site_tick. No less threads than least, no more than threads
} Site;
static uv_timer_t *timer_new(Th *th, void *x) { uv_timer_t *t = malloc(sizeof *t); uv_timer_init(uv(th), t); t->data = x; return t; }
static void timer_end(uv_timer_t *t) { if (t) uv_close((uv_handle_t *)t, handle_free); }
static u64 ms(double s) { return s > 0 ? (u64)(s * 1000) + 1 : 1; }

static void nest_end(struct Nest *n), nest_shut(struct Nest *n);
static void site_less(Th *th, Site *w) { // it ends when nobody has anything to do for it
    if (!w->over || w->all || w->needs) return;
    PhTicket who = w->who;
    if (w->nest) nest_end(w->nest);
    timer_end(w->again); timer_end(w->tick);
    unmem(th, w->help);
    drop(th, w->of); drop(th, w->fn); drop(th, w->options); box_drop(th, w->globals);
    give(th, w, sizeof *w);
    ends(th, who, NIL);
}
// ---- a connection
static void http_go(Th *th, Http *h), site_look(Site *w);
static void http_free(Th *th, Http *h) {
    if (h->how) h->how->end(h);
    while (h->pages) page_free(th, h->pages);
    give(th, h, sizeof *h);
}
static void http_end(Th *th, Http *h) {
    Site *w = h->site;
    if (h->at == OVER) return;
    h->at = OVER;
    if ((*h->in = h->next)) h->next->in = h->in;
    w->n--;
    timer_end(h->clock);
    if (!h->up) stream_shut(h->s); // a WebSocket ends with its value
    if (h->is_soon) {
        Http **at = &stdx_of(th)->soon;
        while (*at && *at != h) at = &(*at)->soon;
        if (!*at) for (at = &stdx_of(th)->next; *at != h;) at = &(*at)->soon;
        *at = h->soon;
    }
    drop(th, MEM(h->of));
    site_less(th, w);
}
static void http_shut(Stream *s) { // somebody closed it
    Http *h = s->http;
    if (s->site) site_over(s->th, s->site);
    if (h && h->busy) s->broken = true; else if (h && !h->up) http_end(s->th, h);
}
static void http_broke(Http *h) { // nobody hears us any more
    h->s->broken = true;
    if (!h->busy) http_end(h->s->th, h); else for (Page *p = h->pages; p; p = p->next) page_told(p);
}
static void http_leave(Th *th, Http *h) { // no other request. To close at once would throw away what is still going
    Stream *s = h->s;
    if (s->quic) { http_end(th, h); return; }  // what had to go has been received
    uv_shutdown_t *r = NULL;
    tls_bye(s);
    if (!s->broken && !h->up && !s->eof && s->open && uv_shutdown(r = malloc(sizeof *r), &s->s, uv_said)) { free(r); r = NULL; }
    if (!r || (!s->on && uv_read_start(&s->s, uv_room, uv_came))) { http_end(th, h); return; }
    s->on = true;
    s->at = s->len;
    h->at = LEAVES;
    h->until = ph_now() + 2;
    uv_timer_start(h->clock, h->clock->timer_cb, 2000, 0);
}
static void http_late(uv_timer_t *t);
static double quic_left(struct Quic *q), quic_round(struct Quic *q), quic_answered(struct Quic *q);
static void http_last(Http *h) { // the next requests go to another connection. With many at once we say it first, and refuse them only when who asks can have heard it
    if (h->last) return;
    h->last = true;
    if (h->at != MULTI) return;
    h->how->last(h, false);
    http_soon(h);
    uv_timer_start(h->clock, http_late, h->s->quic ? ms(quic_round(h->s->quic)) : 1000, 0);
}
static void http_said(Http *h) {
    if (!h->last || h->said) return;
    h->said = true;
    h->how->last(h, true);
    http_soon(h);
}
static void http_late(uv_timer_t *t) {
    Http *h = t->data;
    double now = ph_now(), left = h->busy || (h->at == MULTI && h->pages) ? h->site->wait : h->until - now;
    if (h->at == MULTI) http_said(h);
    for (Page *p = h->at == MULTI ? h->pages : NULL; p; p = p->next) if (!p->task) { if (p->until <= now) h->s->broken = true; else if (p->until - now < left) left = p->until - now; }
    if (h->s->quic && h->last && !h->busy) { double most = quic_left(h->s->quic); if (most < left) left = most; }
    if (h->at == MULTI && left <= 0 && !h->last) { h->fresh = false; http_last(h); h->until = now + (left = 2); }
    if (left > 0 && !(h->s->broken && !h->busy)) uv_timer_start(t, http_late, ms(left), 0); else http_end(h->s->th, h);
}
static void http_ask(Th *th, Http *h) { // for the next request
    if (h->last) h->keep = false;
    if (h->pages) page_free(th, h->pages);
    if (!h->keep || h->s->broken) { http_leave(th, h); return; }
    page_new(th, h);
    h->at = ASKS;
    h->until = ph_now() + h->site->wait;
    http_go(th, h);
}
static void http_told(Th *th, Task *t) { // the page is ready
    Page *p = t->x;
    Http *h = p->h;
    Site *w = h->site;
    p->task = NULL;
    h->busy--;
    t->seen = true;
    bool well = !p->gone && !h->s->broken;
    if (t->failed && well) { // half an answer must not look like a whole one
        int code = th->vm->code;
        report(th, &t->value);
        th->vm->code = code;
        if (p->sent || h->up) { well = false; if (h->at == MULTI) { p->over = true; h->how->cut(p); } else h->s->broken = true; }
        else {
            set(th, &p->list, ARR(arr_new(th)));
            drop(th, STR(p->out->s));
            p->out->s = str_lit(th, "Internal Server Error\n").s;
            arr_push(th, p->list.a, str_lit(th, "Content-Type: text/plain"));
            p->status = 500;
        }
    }
    if (w->eye) { atomic_store_explicit(&w->eye->pages, w->eye->pages + 1, memory_order_relaxed); atomic_store_explicit(&w->eye->spent, w->eye->spent + ph_now() - p->began, memory_order_relaxed); }
    if (w->door && w->door->turn != w->turn) { w->turn = w->door->turn; w->shed = w->n / w->door->parts; }
    if (w->shed && h->keep && !h->last && h->s->at == h->s->len) { w->shed--; http_last(h); }
    if (h->at == MULTI) {
        h->until = p->until = ph_now() + w->wait;
        if (well) drop(th, page_answer(th, p, true));
        page_over(th, p);
        if (h->last && !h->busy && h->s->quic) uv_timer_start(h->clock, http_late, ms(quic_answered(h->s->quic)), 0);
        if (p->gone || h->s->broken) page_free(th, p); // or it ends with its stream
        if (h->s->broken && !h->busy) http_end(th, h); else http_soon(h);
        return;
    }
    if (h->up || h->last) h->keep = false;
    if (!h->up && well) drop(th, page_answer(th, p, true));
    page_over(th, p);
    if (!uv_stream_get_write_queue_size(&h->s->s) || h->s->broken) { http_ask(th, h); return; }
    h->at = SENDS;
    h->until = ph_now() + w->wait;
}
static void page_start(Th *th, Page *p) { // its function runs
    Http *h = p->h;
    Site *w = h->site;
    Value r = page_request(th, p);
    page_out(th, p);
    Box *own = take(th, sizeof *own);
    *own = (Box){0, copy(th->globals == w->globals ? th->state[0] : w->globals->v)};
    Task *t = p->task = co_call(th, w->fn.f, 1, &r, own, p->out);
    drop(th, r);
    t->tell = http_told; t->x = p;
    h->busy++;
    if (w->ends) http_last(h);
    p->began = ph_now();
    *th->last = t;
    th->last = &t->next;
    if (w->tick && !uv_is_active((uv_handle_t *)w->tick)) site_look(w);
}
static void many_ready(Page *p, bool all) { // a request is here, or what came is enough to refuse it
    Th *th = p->h->s->th;
    p->done = all;
    if (!p->wrong) { page_start(th, p); return; }
    page_out(th, p);
    p->status = p->wrong;
    many_answer(th, p, true, false);
    page_over(th, p);
}
static void http_go(Th *th, Http *h) { // is the request here?
    Stream *s = h->s;
    int two = h->fresh && s->at < s->len ? two_is(s) : 0;
    if (h->fresh && two >= 0 && s->at < s->len) h->fresh = false;
    if (two > 0) { page_free(th, h->pages); two_new(h); }
    if (two > 0 || (two < 0 && !s->eof) || !one_fed(h)) {
        if (!s->on && !s->eof && uv_read_start(&s->s, uv_room, uv_came)) { http_end(th, h); return; }
        s->on = !s->eof;
        if (two > 0) http_came(s);
        return;
    }
    Page *p = h->pages;
    if (p->wrong) {
        char b[200], t[48];
        snprintf(b, sizeof b, "HTTP/1.1 %d %s\r\nContent-Length: 0\r\nConnection: close\r\n\r\n", p->wrong, http_reason(t, p->wrong));
        uv_text(s, b);
    }
    if (p->wrong || !p->done) { h->keep = false; http_leave(th, h); return; }
    h->at = PAGE;
    page_start(th, p);
}
static void http_came(Stream *s) { // something came, or has gone
    Http *h = s->http;
    if (!h) return;
    if (h->at == ASKS) http_go(s->th, h);
    else if (h->at == MULTI) {
        if (s->at < s->len) h->how->came(h);
        if (s->eof) { http_last(h); http_said(h); } // it asks nothing more, but may still read
        if (s->broken) http_broke(h); else http_soon(h);
    }
    else if (h->at == SENDS && (s->broken || !uv_stream_get_write_queue_size(&s->s))) http_ask(s->th, h);
    else if (h->at == LEAVES) { s->at = s->len; if (s->eof || s->broken) http_end(s->th, h); }
}
static void http_send(Th *th) { // what http_soon has put aside
    struct Stdx *x = stdx_of(th);
    for (Http *h; (h = x->soon);) {
        x->soon = h->soon; h->is_soon = false;
        h->how->go(h);
        if (h->s->broken) http_broke(h); else if (h->said && !h->pages && !h->fresh) http_leave(th, h);
    }
    x->soon = x->next; x->next = NULL;
}

// ---- its socket
static void site_again(uv_timer_t *t) { Site *w = t->data; if (w->eye) door_take(w->eye, 0); }
static Http *site_http(Th *th, Site *w, Stream *s, Mem *of) {
    Http *h = s->http = take(th, sizeof *h);
    *h = (Http){.s = s, .of = of, .site = w, .next = w->all, .in = &w->all, .most = w->most, .fresh = true, .keep = true, .clock = timer_new(th, h), .until = ph_now() + w->wait};
    if (h->next) h->next->in = &h->next;
    w->all = h; w->n++;
    s->timeout = w->wait;
    uv_timer_start(h->clock, http_late, ms(w->wait), 0);
    return h;
}
static void site_came(Th *th, Site *w, Value c) {
    if (c.t != T_MEM) { // too many are open, or it had already gone
        if (!w->again) w->again = timer_new(th, w);
        uv_timer_start(w->again, site_again, 100, 0);
        return;
    }
    Stream *s = THING(c);
    Http *h = site_http(th, w, s, c.m);
    llhttp_init(&h->p, HTTP_REQUEST, &one_calls);
    http_ask(th, h);
}
static void site_over(Th *th, Site *w) { // no other connection comes: those that wait for a request end now, and the others after the answer. Or all of them now
    w->over = w->ends = true;
    w->eye = NULL;
    if (w->nest) nest_shut(w->nest);
    if (w->pipe) w->pipe->site = NULL;
    w->needs++;
    for (Http *h = w->all, *next; h; h = next) {
        next = h->next;
        if (w->now) h->s->broken = true;
        for (Page *p = w->now ? h->pages : NULL; p; p = p->next) if (p->task) task_cancel(th, p->task);
        if (h->fresh && !w->now) { h->until = ph_now() + 1; uv_timer_start(h->clock, http_late, 1000, 0); continue; } // it has just come: what it wants is on its way
        http_last(h);
        if ((w->now && !h->busy) || (h->at == ASKS && !h->pages->size)) http_end(th, h);
    }
    w->needs--;
    site_less(th, w);
}
static void site_tell(Th *th, Task *t) { // who called was cancelled
    Site *w = t->x;
    w->now = true;
    for (u32 i = 0; i < w->nhelp; i++) far_stop(&w->help[i]->f);
    if (w->eye) door_leave(w->door, th); else site_over(th, w);
}

// ---- HTTP/3: QUIC is by ngtcp2, with TLS by AWS-LC, and what is said on it by nghttp3. All the connections of a port come through one socket for datagrams. One thread reads it, and gives each packet to the
// one that has its connection: the identifier that we give to a connection says who and where, encrypted, so that nobody has to look for it, and who listens learns nothing. Each writes by itself.

#ifdef _WIN32
#define NOTE(x) WSA_CMSG_##x
typedef WSAMSG Msg;
typedef WSACMSGHDR Note;
typedef DWORD Each;
enum { EACH_OUT = 2, EACH_IN = 3 }; // UDP_SEND_MSG_SIZE, UDP_COALESCED_INFO: how long each datagram is, when there are many
#define msg_of(to, size, p, n, notes, len) (Msg){(void *)(to), size, &(WSABUF){(ULONG)(n), (char *)(p)}, 1, {(ULONG)(len), notes}, 0}
#define msg_size(m) (m).namelen
static i64 msg_in(uv_os_sock_t s, Msg *m) {
    static LPFN_WSARECVMSG get;
    LPFN_WSARECVMSG f = __atomic_load_n(&get, __ATOMIC_RELAXED);
    DWORD n;
    if (!f) { WSAIoctl(s, SIO_GET_EXTENSION_FUNCTION_POINTER, &(GUID)WSAID_WSARECVMSG, sizeof(GUID), &f, sizeof f, &n, NULL, NULL); __atomic_store_n(&get, f, __ATOMIC_RELAXED); }
    return f(s, m, &n, NULL, NULL) ? -1 : (i64)n;
}
static i64 msg_out(uv_os_sock_t s, Msg *m) { DWORD n; return WSASendMsg(s, m, 0, &n, NULL, NULL) ? -1 : (i64)n; }
static bool udp_ready(uv_os_sock_t s, bool six) { // can many go together?
    DWORD no = 0, yes = 1, n;
    WSAIoctl(s, _WSAIOW(IOC_VENDOR, 12), &no, sizeof no, NULL, 0, &n, NULL, NULL); // SIO_UDP_CONNRESET: that somebody has gone is not an error of the socket
    setsockopt(s, IPPROTO_IP, IP_PKTINFO, (char *)&yes, sizeof yes); setsockopt(s, IPPROTO_IP, IP_DONTFRAGMENT, (char *)&yes, sizeof yes);
    if (six) { setsockopt(s, IPPROTO_IPV6, IPV6_PKTINFO, (char *)&yes, sizeof yes); setsockopt(s, IPPROTO_IPV6, IPV6_DONTFRAG, (char *)&yes, sizeof yes); }
    setsockopt(s, IPPROTO_UDP, 3, (char *)&(DWORD){65000}, sizeof(DWORD)); // UDP_RECV_MAX_COALESCED_SIZE
    return !setsockopt(s, IPPROTO_UDP, EACH_OUT, (char *)&no, sizeof no);
}
#else
#include <netinet/udp.h>
#define NOTE(x) CMSG_##x
typedef struct msghdr Msg;
typedef struct cmsghdr Note;
#define msg_of(to, size, p, n, notes, len) (Msg){.msg_name = (void *)(to), .msg_namelen = size, .msg_iov = &(struct iovec){(void *)(p), n}, .msg_iovlen = 1, .msg_control = notes, .msg_controllen = len}
#define msg_size(m) (m).msg_namelen
static i64 msg_in(uv_os_sock_t s, Msg *m) { return recvmsg(s, m, 0); }
static i64 msg_out(uv_os_sock_t s, Msg *m) { return sendmsg(s, m, 0); }
#ifdef __linux__
typedef u16 Each;
enum { EACH_OUT = 103, EACH_IN = 104 }; // UDP_SEGMENT, UDP_GRO: how long each datagram is, when there are many
static bool udp_ready(uv_os_sock_t s, bool six) { // can many go together?
    int yes = 1, probe = IP_PMTUDISC_PROBE;
    setsockopt(s, IPPROTO_IP, IP_PKTINFO, &yes, sizeof yes); setsockopt(s, IPPROTO_IP, IP_MTU_DISCOVER, &probe, sizeof probe);
    if (six) { setsockopt(s, IPPROTO_IPV6, IPV6_RECVPKTINFO, &yes, sizeof yes); setsockopt(s, IPPROTO_IPV6, IPV6_MTU_DISCOVER, &probe, sizeof probe); }
    setsockopt(s, IPPROTO_UDP, EACH_IN, &yes, sizeof yes);
    return !setsockopt(s, IPPROTO_UDP, EACH_OUT, &(int){0}, sizeof(int));
}
#else
typedef int Each;
enum { EACH_OUT = -1, EACH_IN = -1 }; // one at a time
static bool udp_ready(uv_os_sock_t s, bool six) {
    int yes = 1;
    if (six) { setsockopt(s, IPPROTO_IPV6, IPV6_RECVPKTINFO, &yes, sizeof yes); setsockopt(s, IPPROTO_IPV6, IPV6_DONTFRAG, &yes, sizeof yes); }
    else { setsockopt(s, IPPROTO_IP, IP_PKTINFO, &yes, sizeof yes); setsockopt(s, IPPROTO_IP, IP_DONTFRAG, &yes, sizeof yes); }
    return false;
}
#endif
#endif
typedef struct { struct sockaddr_in6 here, there; } Ends; // of a packet. They can also be of IPv4
typedef struct Udp { pthread_mutex_t lock; uv_os_sock_t fd; bool many; SSL_CTX *keys; struct sockaddr_in6 at; AES_KEY in, out; u8 secret[32]; struct Nest *all; u32 refs, last; } Udp; // all: the threads, the first one reads. last: the number that it gave
typedef struct Mail { struct Mail *next; Ends ends; size_t n; u8 b[]; } Mail;
typedef struct Nest { // the connections of a thread
    PhJob j; Udp *u; Th *th; Site *site; struct Nest *next; u32 no; bool open, told, dead; Mail *box, **end; // these with the lock. open: it takes others. told: j is on its way
    struct { struct Quic *q; u32 turn, next; } *all; u32 n, room, free; // a place is used again, with another turn
    struct Quic *fresh[256]; uv_poll_t *poll;  // fresh: by the identifier that who came had chosen for us
} Nest;
typedef struct Quic {
    ngtcp2_crypto_conn_ref ref; ngtcp2_conn *conn; nghttp3_conn *three; SSL *ssl; Http *h; Nest *nest;
    u32 at, turn, count; ngtcp2_cid first; struct Quic *next; // count: how many identifiers it has had
    ngtcp2_ccerr why; bool quiet;             // why it ends. quiet: there is nobody to tell
    u64 heard; uv_timer_t *tick; u64 rings; Mail *held; size_t each; // heard: when something came. held: what the system did not take
} Quic;

static int ends_size(const struct sockaddr_in6 *a) { return a->sin6_family == AF_INET ? sizeof(struct sockaddr_in) : sizeof *a; }
static ngtcp2_path ends_path(Ends *e) { return (ngtcp2_path){{(ngtcp2_sockaddr *)&e->here, (ngtcp2_socklen)ends_size(&e->here)}, {(ngtcp2_sockaddr *)&e->there, (ngtcp2_socklen)ends_size(&e->there)}, NULL}; }
static i64 udp_take(Udp *u, char *b, size_t room, Ends *e, size_t *each) { // what came, and how long each one is
    _Alignas(Note) char notes[256];
    *e = (Ends){.here = u->at};
    Msg m = msg_of(&e->there, sizeof e->there, b, room, notes, sizeof notes);
    i64 n = msg_in(u->fd, &m);
    *each = n > 0 ? (size_t)n : 0;
    if (n > 0) for (Note *c = NOTE(FIRSTHDR)(&m); c; c = NOTE(NXTHDR)(&m, c)) {
        const void *d = NOTE(DATA)(c);
        if (c->cmsg_level == IPPROTO_IP && c->cmsg_type == IP_PKTINFO) {
            const struct in_addr *a = &((const struct in_pktinfo *)d)->ipi_addr;
            if (u->at.sin6_family == AF_INET) ((struct sockaddr_in *)&e->here)->sin_addr = *a;
            else { memset(&e->here.sin6_addr, 0, 10); memset((u8 *)&e->here.sin6_addr + 10, 255, 2); memcpy((u8 *)&e->here.sin6_addr + 12, a, 4); }
        } else if (c->cmsg_level == IPPROTO_IPV6 && c->cmsg_type == IPV6_PKTINFO) e->here.sin6_addr = ((const struct in6_pktinfo *)d)->ipi6_addr;
        else if (c->cmsg_level == IPPROTO_UDP && c->cmsg_type == EACH_IN) *each = (size_t)*(const int *)d;
    }
    return n;
}
static bool udp_put(Udp *u, const ngtcp2_path *to, const u8 *b, size_t n, size_t each) { // from the address where who asked had found us. false: not now
    _Alignas(Note) char notes[128] = "";
    const struct sockaddr_in6 *here = (const void *)to->local.addr;
    bool four = here->sin6_family == AF_INET || IN6_IS_ADDR_V4MAPPED(&here->sin6_addr);
    for (size_t k; n; b += k, n -= k) {
        k = u->many || n < each ? n : each;
        Msg m = msg_of(to->remote.addr, to->remote.addrlen, b, k, notes, sizeof notes);
        Note *c = NOTE(FIRSTHDR)(&m);
        size_t size;
        if (four) {
            struct in_pktinfo i = {0};
            memcpy(&i.ipi_addr, here->sin6_family == AF_INET ? (const void *)&((const struct sockaddr_in *)here)->sin_addr : (const u8 *)&here->sin6_addr + 12, 4);
#ifndef _WIN32
            i.ipi_spec_dst = i.ipi_addr;
#endif
            c->cmsg_level = IPPROTO_IP; c->cmsg_type = IP_PKTINFO; c->cmsg_len = NOTE(LEN)(sizeof i); size = NOTE(SPACE)(sizeof i);
            memcpy(NOTE(DATA)(c), &i, sizeof i);
        } else {
            struct in6_pktinfo i = {.ipi6_addr = here->sin6_addr};
            c->cmsg_level = IPPROTO_IPV6; c->cmsg_type = IPV6_PKTINFO; c->cmsg_len = NOTE(LEN)(sizeof i); size = NOTE(SPACE)(sizeof i);
            memcpy(NOTE(DATA)(c), &i, sizeof i);
        }
        if (k > each) {
            c = (Note *)(notes + size);
            Each one = (Each)each;
            c->cmsg_level = IPPROTO_UDP; c->cmsg_type = EACH_OUT; c->cmsg_len = NOTE(LEN)(sizeof one); size += NOTE(SPACE)(sizeof one);
            memcpy(NOTE(DATA)(c), &one, sizeof one);
        }
        m = msg_of(to->remote.addr, to->remote.addrlen, b, k, notes, size);
        if (msg_out(u->fd, &m) >= 0) continue;
        int no = SOCK_WRONG;
        if (no == UV_EAGAIN || no == UV_ENOBUFS) return false;
        if (k > each) { u->many = false; k = 0; } // this network cannot
    }
    return true; // what is lost goes again by itself
}
static void udp_less(Udp *u) { // with the lock, that it leaves
    bool over = !--u->refs;
    pthread_mutex_unlock(&u->lock);
    if (!over) return;
    pthread_mutex_destroy(&u->lock);
    sock_close(u->fd); SSL_CTX_free(u->keys); OPENSSL_cleanse(u, sizeof *u); free(u);
}
static u32 udp_hash(Udp *u, const u8 *id, size_t n) { // nobody else can tell which ones go together
    u32 w[4] = {(u32)n};
    for (size_t i = 0; i < n; i++) { ((u8 *)w)[i % 12 + 4] ^= id[i]; if (i % 12 == 11) AES_encrypt((u8 *)w, (u8 *)w, &u->out); }
    AES_encrypt((u8 *)w, (u8 *)w, &u->out);
    return w[0];
}
static void udp_token(Udp *u, u8 *to, const ngtcp2_cid *id) { ngtcp2_crypto_generate_stateless_reset_token(to, u->secret, sizeof u->secret, id); }
static void quic_id(Quic *q, ngtcp2_cid *id) { // another identifier of this connection
    u32 w[4] = {q->nest->no, q->at, q->turn, q->count++};
    id->datalen = sizeof w;
    AES_encrypt((u8 *)w, id->data, &q->nest->u->out);
}

static Quic *quic_of(Http *h) { return h->s->quic; }
static int quic_no(Quic *q, i64 e) { // what nghttp3 says
    if (e >= 0 || e == NGHTTP3_ERR_STREAM_NOT_FOUND) return 0;
    ngtcp2_ccerr_set_application_error(&q->why, nghttp3_err_infer_quic_app_error_code((int)e), NULL, 0);
    return NGTCP2_ERR_CALLBACK_FAILURE;
}
// what nghttp3 calls
static int three_began(nghttp3_conn *c, i64 id, void *x, void *y) { Quic *q = x; Page *p = page_new(q->nest->th, q->h); p->id = id; return nghttp3_conn_set_stream_user_data(c, id, p); }
static int three_header(nghttp3_conn *c, i64 id, int token, nghttp3_rcbuf *name, nghttp3_rcbuf *value, u8 flags, void *x, void *y) {
    nghttp3_vec a = nghttp3_rcbuf_get_buf(name), b = nghttp3_rcbuf_get_buf(value);
    if (y) many_header(y, (const char *)a.base, a.len, (const char *)b.base, b.len);
    return 0;
}
static int three_heads(nghttp3_conn *c, i64 id, int end, void *x, void *y) { Page *p = y; if (p && p->wrong) many_ready(p, end); return 0; }
static void quic_ate(Quic *q, i64 id, size_t n) { ngtcp2_conn_extend_max_stream_offset(q->conn, id, n); ngtcp2_conn_extend_max_offset(q->conn, n); }
static int three_body(nghttp3_conn *c, i64 id, const u8 *b, size_t n, void *x, void *y) { Page *p = y; quic_ate(x, id, n); if (p && !p->wrong && page_body(p, (const char *)b, n)) many_ready(p, false); return 0; }
static int three_ate(nghttp3_conn *c, i64 id, size_t n, void *x, void *y) { quic_ate(x, id, n); return 0; }
static int three_done(nghttp3_conn *c, i64 id, void *x, void *y) { Page *p = y; if (p && !p->wrong) many_ready(p, true); return 0; }
static int three_acked(nghttp3_conn *c, i64 id, u64 n, void *x, void *y) { if (y) page_gone(y, (size_t)n); return 0; }
static int three_closed(nghttp3_conn *c, u32 flags, i64 id, u64 a, u64 b, void *x, void *y) { if (y) many_closed(y); return 0; }
static int three_stop(nghttp3_conn *c, i64 id, u64 why, void *x, void *y) { return ngtcp2_conn_shutdown_stream_read(((Quic *)x)->conn, 0, id, why); }
static int three_reset(nghttp3_conn *c, i64 id, u64 why, void *x, void *y) { return ngtcp2_conn_shutdown_stream_write(((Quic *)x)->conn, 0, id, why); }
static void three_rand(u8 *b, size_t n) { RAND_bytes(b, n); }
static nghttp3_ssize three_read(nghttp3_conn *c, i64 id, nghttp3_vec *v, size_t n, u32 *flags, void *x, void *y) { // what there is of the answer. It stays where it is until the other has it
    Page *p = y;
    size_t k = 0;
    if (!p->now && !p->over) return NGHTTP3_ERR_WOULDBLOCK;
    for (; p->now && k < n; p->now = p->now->next) v[k++] = (nghttp3_vec){(u8 *)p->now->s->s, p->now->s->len};
    if (p->now) return (nghttp3_ssize)k;
    if (p->over) *flags |= NGHTTP3_DATA_FLAG_EOF;
    page_told(p);
    return (nghttp3_ssize)k;
}
static const nghttp3_callbacks three_calls = {.begin_headers = three_began, .recv_header = three_header, .end_headers = three_heads, .recv_data = three_body, .deferred_consume = three_ate, .end_stream = three_done,
    .acked_stream_data = three_acked, .stream_close2 = three_closed, .stop_sending = three_stop, .reset_stream = three_reset, .rand = three_rand};
// what ngtcp2 calls
static int quic_data(ngtcp2_conn *c, u32 flags, i64 id, u64 at, const u8 *b, size_t n, void *x, void *y) {
    Quic *q = x;
    i64 used = nghttp3_conn_read_stream2(q->three, id, b, n, flags & NGTCP2_STREAM_DATA_FLAG_FIN, ngtcp2_conn_get_timestamp(c));
    if (used > 0) quic_ate(q, id, (size_t)used);
    return quic_no(q, used);
}
static int quic_acked(ngtcp2_conn *c, i64 id, u64 at, u64 n, void *x, void *y) { Quic *q = x; return quic_no(q, nghttp3_conn_add_ack_offset(q->three, id, n)); }
static int quic_closed(ngtcp2_conn *c, u32 flags, i64 id, u64 a, u64 b, void *x, void *y) { // the flags are the same
    Quic *q = x;
    if (!(id & 3)) ngtcp2_conn_extend_max_streams_bidi(c, 1);
    return q->three ? quic_no(q, nghttp3_conn_close_stream2(q->three, flags, id, a, b)) : 0;
}
static int quic_unread(ngtcp2_conn *c, i64 id, u64 size, u64 why, void *x, void *y) { Quic *q = x; return q->three ? quic_no(q, nghttp3_conn_shutdown_stream_read(q->three, id)) : 0; }
static int quic_stop(ngtcp2_conn *c, i64 id, u64 why, void *x, void *y) { return quic_unread(c, id, 0, why, x, y); }
static int quic_streams(ngtcp2_conn *c, u64 n, void *x) { Quic *q = x; if (q->three) nghttp3_conn_set_max_client_streams_bidi(q->three, n); return 0; }
static int quic_room(ngtcp2_conn *c, i64 id, u64 n, void *x, void *y) { Quic *q = x; return q->three ? quic_no(q, nghttp3_conn_unblock_stream(q->three, id)) : 0; }
static void quic_rand(u8 *b, size_t n, const ngtcp2_rand_ctx *x) { RAND_bytes(b, n); }
static int quic_another(ngtcp2_conn *c, ngtcp2_cid *id, ngtcp2_stateless_reset_token *t, size_t n, void *x) { Quic *q = x; quic_id(q, id); udp_token(q->nest->u, t->data, id); return 0; }
static int quic_agreed(ngtcp2_conn *c, ngtcp2_encryption_level level, void *x) { // we can speak: HTTP begins
    Quic *q = x;
    i64 a, b, d;
    if (level != NGTCP2_ENCRYPTION_LEVEL_1RTT) return 0;
    nghttp3_settings s;
    nghttp3_settings_default(&s);
    s.qpack_max_dtable_capacity = 4096; s.qpack_blocked_streams = 100;
    if (nghttp3_conn_server_new(&q->three, &three_calls, &s, NULL, q)) return NGTCP2_ERR_CALLBACK_FAILURE;
    nghttp3_conn_set_max_client_streams_bidi(q->three, 256);
    if (ngtcp2_conn_open_uni_stream(c, &a, NULL) || ngtcp2_conn_open_uni_stream(c, &b, NULL) || ngtcp2_conn_open_uni_stream(c, &d, NULL)) return NGTCP2_ERR_CALLBACK_FAILURE;
    return nghttp3_conn_bind_control_stream(q->three, a) || nghttp3_conn_bind_qpack_streams(q->three, b, d) ? NGTCP2_ERR_CALLBACK_FAILURE : 0;
}
static const ngtcp2_callbacks quic_calls = {.recv_client_initial = ngtcp2_crypto_recv_client_initial_cb, .recv_crypto_data = ngtcp2_crypto_recv_crypto_data_cb, .encrypt = ngtcp2_crypto_encrypt_cb, .decrypt = ngtcp2_crypto_decrypt_cb,
    .hp_mask = ngtcp2_crypto_hp_mask_cb, .update_key = ngtcp2_crypto_update_key_cb, .delete_crypto_aead_ctx = ngtcp2_crypto_delete_crypto_aead_ctx_cb, .delete_crypto_cipher_ctx = ngtcp2_crypto_delete_crypto_cipher_ctx_cb,
    .version_negotiation = ngtcp2_crypto_version_negotiation_cb, .get_path_challenge_data2 = ngtcp2_crypto_get_path_challenge_data2_cb, .rand = quic_rand, .get_new_connection_id2 = quic_another, .recv_tx_key = quic_agreed,
    .recv_stream_data = quic_data, .acked_stream_data_offset = quic_acked, .stream_close2 = quic_closed, .stream_reset = quic_unread, .stream_stop_sending = quic_stop, .extend_max_remote_streams_bidi = quic_streams,
    .extend_max_stream_data = quic_room};

static int three_head(Page *p, nghttp2_nv *all, size_t n, bool body) { // the two have the same fields
    _Static_assert(sizeof *all == sizeof(nghttp3_nv) && offsetof(nghttp2_nv, flags) == offsetof(nghttp3_nv, flags), "nghttp2_nv is not nghttp3_nv");
    Quic *q = quic_of(p->h);
    for (size_t i = 0; i < n; i++) all[i].flags = NGHTTP3_NV_FLAG_NONE;
    if (p->wrong && !p->done) ngtcp2_conn_shutdown_stream_read(q->conn, 0, p->id, NGHTTP3_H3_NO_ERROR); // refused: what is still coming is of no use
    return nghttp3_conn_submit_response(q->three, p->id, (nghttp3_nv *)all, n, body ? &(nghttp3_data_reader){three_read} : NULL);
}
static void three_more(Page *p) { nghttp3_conn_resume_stream(quic_of(p->h)->three, p->id); }
static void three_cut(Page *p) { ngtcp2_conn_shutdown_stream_write(quic_of(p->h)->conn, 0, p->id, NGHTTP3_H3_INTERNAL_ERROR); }
static void three_last(Http *h, bool end) { nghttp3_conn *c = quic_of(h)->three; if (c && end) nghttp3_conn_shutdown(c); else if (c) nghttp3_conn_submit_shutdown_notice(c); }
static ngtcp2_ssize three_write(ngtcp2_conn *c, ngtcp2_path *path, ngtcp2_pkt_info *i, u8 *b, size_t room, ngtcp2_tstamp now, void *x) { // one packet, with what fits
    Quic *q = x;
    for (;;) {
        nghttp3_vec v[16];
        i64 id = -1, n = 0;
        int end = 0;
        ngtcp2_ssize did = -1;
        if (q->three && ngtcp2_conn_get_max_data_left_write_thresh(c)) n = nghttp3_conn_writev_stream(q->three, &id, &end, v, 16);
        if (n < 0) return quic_no(q, n);
        ngtcp2_ssize r = ngtcp2_conn_writev_stream(c, path, i, b, room, &did, NGTCP2_WRITE_STREAM_FLAG_MORE | NGTCP2_WRITE_STREAM_FLAG_PADDING | NGTCP2_WRITE_STREAM_FLAG_ALLOW_TAIL_SPLIT_MERGE | (end ? NGTCP2_WRITE_STREAM_FLAG_FIN : 0),
            id, (ngtcp2_vec *)v, (size_t)n, now);
        if (r == NGTCP2_ERR_STREAM_DATA_BLOCKED) { nghttp3_conn_block_stream(q->three, id); continue; }
        if (r == NGTCP2_ERR_STREAM_SHUT_WR) { nghttp3_conn_shutdown_stream_write(q->three, id); continue; }
        if (did >= 0 && (n = nghttp3_conn_add_write_offset(q->three, id, (size_t)did))) return quic_no(q, n);
        if (r == NGTCP2_ERR_WRITE_MORE) continue;
        if (r < 0) ngtcp2_ccerr_set_liberr(&q->why, (int)r, NULL, 0);
        return r;
    }
}
static void quic_late(uv_timer_t *t) { Quic *q = t->data; q->rings = 0; http_soon(q->h); }
static void three_go(Http *h) {
    Quic *q = quic_of(h);
    struct Stdx *x = stdx_of(h->s->th);
    u64 now = uv_hrtime(), next;
    if (q->held) {
        ngtcp2_path to = ends_path(&q->held->ends);
        if (!udp_put(q->nest->u, &to, q->held->b, q->held->n, q->each)) { http_next(h); return; }
        free(q->held);
        q->held = NULL;
    }
    if (ngtcp2_conn_get_expiry2(q->conn) <= now && ngtcp2_conn_handle_expiry(q->conn, now)) { q->quiet = h->s->broken = true; return; } // it has been silent for too long
    size_t most = ngtcp2_conn_get_send_quantum2(q->conn), each;
    if (most > 64000) most = 64000;
    for (int i = 0; i < 2 && !q->held; i++) { // what can go in two milliseconds, that is as well as the timer can do
        ngtcp2_path_storage p;
        ngtcp2_path_storage_zero(&p);
        ngtcp2_ssize n = ngtcp2_conn_write_aggregate_pkt2(q->conn, &p.path, &(ngtcp2_pkt_info){0}, (u8 *)x->burst, most, &each, three_write, 0, now);
        if (n < 0) { h->s->broken = true; return; }
        if (!n) break;
        if (udp_put(q->nest->u, &p.path, (u8 *)x->burst, (size_t)n, each)) continue;
        Mail *a = q->held = malloc(sizeof *a + (size_t)n);
        memcpy(&a->ends.here, p.path.local.addr, p.path.local.addrlen); memcpy(&a->ends.there, p.path.remote.addr, p.path.remote.addrlen); memcpy(a->b, x->burst, a->n = (size_t)n);
        q->each = each;
    }
    ngtcp2_conn_update_pkt_tx_time(q->conn, now);
    next = ngtcp2_conn_get_expiry2(q->conn);
    if (q->held || next < now + 1000000) { http_next(h); return; } // the timer cannot do less than a millisecond
    if (q->rings && q->rings <= next) return;
    q->rings = next;
    uv_timer_start(q->tick, quic_late, next == UINT64_MAX ? 1 << 30 : (next - now + 999999) / 1000000, 0);
}
static void three_end(Http *h) {
    Quic *q = quic_of(h), **at = &q->nest->fresh[udp_hash(q->nest->u, q->first.data, q->first.datalen) % 256];
    Nest *n = q->nest;
    while (*at != q) at = &(*at)->next;
    *at = q->next;
    n->all[q->at].q = NULL; n->all[q->at].next = n->free; n->free = q->at + 1;
    nghttp3_conn_del(q->three); ngtcp2_conn_del(q->conn); SSL_free(q->ssl);
    timer_end(q->tick);
    free(q->held);
    give(n->th, q, sizeof *q);
    h->s->quic = NULL;
}
static const How three_how = {three_head, three_more, three_cut, three_last, NULL, three_go, three_end};
static void quic_bye(Quic *q) { // why it ends. Who still writes to it hears that there is nothing here
    u8 b[NGTCP2_MAX_UDP_PAYLOAD_SIZE];
    ngtcp2_path_storage p;
    ngtcp2_path_storage_zero(&p);
    if (q->quiet || ngtcp2_conn_in_draining_period2(q->conn)) return;
    ngtcp2_ssize n = ngtcp2_conn_write_connection_close(q->conn, &p.path, &(ngtcp2_pkt_info){0}, b, sizeof b, &q->why, uv_hrtime());
    if (n > 0) udp_put(q->nest->u, &p.path, b, (size_t)n, (size_t)n);
}
static ngtcp2_conn *quic_conn(ngtcp2_crypto_conn_ref *r) { return ((Quic *)r->user_data)->conn; }
static u64 quic_date(void) { struct timespec t; timespec_get(&t, TIME_UTC); return (u64)t.tv_sec * NGTCP2_SECONDS + (u64)t.tv_nsec; }
static Quic *quic_new(Nest *n, Ends *e, const ngtcp2_pkt_hd *hd) { // somebody comes
    Th *th = n->th;
    Udp *u = n->u;
    ngtcp2_path path = ends_path(e);
    ngtcp2_cid first = hd->dcid, ours;
    bool again = hd->tokenlen && *hd->token == NGTCP2_CRYPTO_TOKEN_MAGIC_RETRY2;
    if (again && ngtcp2_crypto_verify_retry_token2(&first, hd->token, hd->tokenlen, u->secret, sizeof u->secret, hd->version, path.remote.addr, path.remote.addrlen, &hd->dcid, 10 * NGTCP2_SECONDS, quic_date())) return NULL;
    Stream *s = stream_new(th, S_QUIC);
    Quic *q = s->quic = take(th, sizeof *q);
    if (!n->free) {
        u32 old = n->room;
        n->all = mem(th, n->all, (n->room = old ? old * 2 : 16) * sizeof *n->all);
        for (u32 i = n->room; i-- > old;) { n->all[i].q = NULL; n->all[i].turn = 0; n->all[i].next = n->free; n->free = i + 1; }
    }
    u32 at = n->free - 1;
    n->free = n->all[at].next;
    struct Quic **in = &n->fresh[udp_hash(u, hd->dcid.data, hd->dcid.datalen) % 256];
    *q = (Quic){.ref = {quic_conn, q}, .nest = n, .at = at, .turn = ++n->all[at].turn, .first = hd->dcid, .next = *in, .tick = timer_new(th, q)};
    n->all[at].q = *in = q;
    q->heard = uv_hrtime();
    ngtcp2_ccerr_set_application_error(&q->why, NGHTTP3_H3_NO_ERROR, NULL, 0);
    q->h = site_http(th, n->site, s, stream_value(th, s).m);
    q->h->how = &three_how;
    q->h->at = MULTI;
    ngtcp2_settings set;
    ngtcp2_settings_default(&set);
    set.initial_ts = uv_hrtime();
    if (again) { set.token = hd->token; set.tokenlen = hd->tokenlen; set.token_type = NGTCP2_TOKEN_TYPE_RETRY; }
    ngtcp2_transport_params is;
    ngtcp2_transport_params_default(&is);
    is.initial_max_streams_bidi = 256; is.initial_max_streams_uni = 8; is.initial_max_stream_data_bidi_remote = 1 << 20; is.initial_max_stream_data_uni = 1 << 18; is.initial_max_data = 1 << 22;
    is.max_idle_timeout = (u64)(n->site->wait * 1e9);
    is.original_dcid = first; is.original_dcid_present = 1;
    if (again) { is.retry_scid = hd->dcid; is.retry_scid_present = 1; }
    quic_id(q, &ours);
    udp_token(u, is.stateless_reset_token, &ours); is.stateless_reset_token_present = 1;
    q->ssl = SSL_new(u->keys);
    SSL_set_accept_state(q->ssl);
    SSL_set_app_data(q->ssl, &q->ref);
    if (ngtcp2_conn_server_new(&q->conn, &hd->scid, &ours, &path, hd->version, &quic_calls, &set, &is, NULL, q)) { q->quiet = true; http_end(th, q->h); return NULL; }
    ngtcp2_conn_set_tls_native_handle(q->conn, q->ssl);
    return q;
}
static void nest_packet(Nest *n, Ends *e, const u8 *b, size_t len) {
    Udp *u = n->u;
    ngtcp2_version_cid c;
    ngtcp2_pkt_hd hd;
    ngtcp2_path path = ends_path(e);
    u8 r[1500];
    ngtcp2_ssize k = 0;
    int no = ngtcp2_pkt_decode_version_cid(&c, b, len, 16);
    if (no == NGTCP2_ERR_VERSION_NEGOTIATION) k = ngtcp2_pkt_write_version_negotiation(r, sizeof r, (u8)uv_hrtime(), c.scid, c.scidlen, c.dcid, c.dcidlen, (u32[]){0x1a2a3a4a, NGTCP2_PROTO_VER_V1}, 2);
    if (k > 0) udp_put(u, &path, r, (size_t)k, (size_t)k);
    if (no || (*b & 0x80 && !c.version)) return;
    Quic *q = NULL;
    u32 w[4];
    if (c.dcidlen == 16) { AES_decrypt(c.dcid, (u8 *)w, &u->in); if (w[0] == n->no && w[1] < n->room && n->all[w[1]].turn == w[2]) q = n->all[w[1]].q; }
    if (!q && *b & 0x80) for (q = n->fresh[udp_hash(u, c.dcid, c.dcidlen) % 256]; q && (q->first.datalen != c.dcidlen || memcmp(q->first.data, c.dcid, c.dcidlen)); q = q->next) {}
    if (!q && !(*b & 0x80)) { // we do not know it any more
        ngtcp2_cid id;
        ngtcp2_stateless_reset_token t;
        size_t rest = len > 43 ? 26 : len > 22 ? len - 17 : 0; // shorter than what came, or two that do not know each other would go on for ever
        if (!rest) return;
        ngtcp2_cid_init(&id, c.dcid, c.dcidlen);
        udp_token(u, t.data, &id);
        RAND_bytes(r + 1000, rest);
        k = ngtcp2_pkt_write_stateless_reset2(r, 1000, &t, r + 1000, rest);
        if (k > 0) udp_put(u, &path, r, (size_t)k, (size_t)k);
        return;
    }
    memset(&hd, 0, sizeof hd);
    if (!q && (!n->open || ngtcp2_accept(&hd, b, len) || !(q = quic_new(n, e, &hd)))) return;
    int bad = ngtcp2_conn_read_pkt(q->conn, &path, &(ngtcp2_pkt_info){0}, b, len, q->heard = uv_hrtime());
    if (!bad) { http_soon(q->h); return; }
    if (bad == NGTCP2_ERR_RETRY && hd.version) { // what came cannot be the beginning: who asked must show that it is there, before we keep it
        ngtcp2_cid id = {.datalen = 16};
        u8 token[NGTCP2_CRYPTO_MAX_RETRY_TOKENLEN2];
        RAND_bytes(id.data, 16);
        k = ngtcp2_crypto_generate_retry_token2(token, u->secret, sizeof u->secret, hd.version, path.remote.addr, path.remote.addrlen, &id, &hd.dcid, quic_date());
        if (k > 0) k = ngtcp2_crypto_write_retry(r, sizeof r, hd.version, &hd.scid, &id, &hd.dcid, token, (size_t)k);
        if (k > 0) udp_put(u, &path, r, (size_t)k, (size_t)k);
    }
    q->quiet = bad == NGTCP2_ERR_RETRY || bad == NGTCP2_ERR_DROP_CONN || bad == NGTCP2_ERR_DRAINING;
    if (bad == NGTCP2_ERR_CRYPTO) ngtcp2_ccerr_set_tls_alert(&q->why, ngtcp2_conn_get_tls_alert2(q->conn), NULL, 0);
    else if (bad != NGTCP2_ERR_CALLBACK_FAILURE) ngtcp2_ccerr_set_liberr(&q->why, bad, NULL, 0);
    http_broke(q->h);
}
static void nest_came(uv_poll_t *p, int bad, int what) { // the first thread: each packet to who has its connection
    Nest *n = p->data, *to;
    Udp *u = n->u;
    struct Stdx *x = stdx_of(n->th);
    Ends e;
    size_t each;
    for (int i = 0; i < 64; i++) {
        i64 all = udp_take(u, x->burst, 65536, &e, &each);
        if (all < 0) { int no = SOCK_WRONG; if (no == UV_EAGAIN) return; continue; }
        for (size_t at = 0, k; at < (size_t)all; at += k) {
            const u8 *b = (u8 *)x->burst + at;
            ngtcp2_version_cid c;
            u32 w[4] = {0}, open = 0, h;
            if ((k = (size_t)all - at) > each) k = each;
            int no = ngtcp2_pkt_decode_version_cid(&c, b, k, 16);
            if (no && no != NGTCP2_ERR_VERSION_NEGOTIATION) continue;
            if (c.dcidlen == 16) AES_decrypt(c.dcid, (u8 *)w, &u->in);
            pthread_mutex_lock(&u->lock);
            for (to = u->all; to && to->no != w[0]; to = to->next) open += to->open;
            if (!to && open) for (h = udp_hash(u, c.dcid, c.dcidlen) % open, to = u->all; !to->open || h--; to = to->next) {}
            if (to && to != n) {
                Mail *a = malloc(sizeof *a + k);
                *a = (Mail){.ends = e, .n = k};
                memcpy(a->b, b, k);
                *to->end = a; to->end = &a->next;
                if (!to->told) { to->told = true; ph_done(to->th, (PhTicket){0}, (PhValue){PH_JOB, .i = (i64)(intptr_t)&to->j}); }
            }
            pthread_mutex_unlock(&u->lock);
            if (!to || to == n) nest_packet(n, &e, b, k);
        }
    }
}
static Value nest_told(Th *th, PhJob *j) { // packets of ours, or it is our turn to read
    Nest *n = (Nest *)j;
    pthread_mutex_lock(&n->u->lock);
    Mail *a = n->box, *next;
    bool first = n->u->all == n, dead = n->dead;
    n->box = NULL; n->end = &n->box; n->told = false;
    if (dead) udp_less(n->u); else pthread_mutex_unlock(&n->u->lock);
    for (; a; a = next) { next = a->next; if (!dead) nest_packet(n, &a->ends, a->b, a->n); free(a); }
    if (dead) { free(n); return NIL; }
    if (first && !n->poll) {
        n->poll = malloc(sizeof *n->poll);
        n->poll->data = n;
        uv_poll_init_socket(uv(th), n->poll, n->u->fd);
        uv_poll_start(n->poll, UV_READABLE, nest_came);
    }
    return NIL;
}
static Nest *nest_new(Th *th, Site *w, Udp *u) {
    Nest *n = calloc(1, sizeof *n), **at = &u->all;
    struct Stdx *x = stdx_of(th);
    if (!x->burst) x->burst = malloc(65536);
    *n = (Nest){.j = {.after = nest_told, .th = th}, .u = u, .th = th, .site = w, .open = true, .end = &n->box};
    pthread_mutex_lock(&u->lock);
    n->no = ++u->last;
    u->refs++;
    while (*at) at = &(*at)->next;
    *at = n;
    pthread_mutex_unlock(&u->lock);
    nest_told(th, &n->j);
    return n;
}
static void nest_shut(Nest *n) { pthread_mutex_lock(&n->u->lock); n->open = false; pthread_mutex_unlock(&n->u->lock); } // nobody else comes
static void nest_end(Nest *n) { // nobody is here
    Udp *u = n->u;
    if (n->poll) uv_close((uv_handle_t *)n->poll, handle_free);
    unmem(n->th, n->all);
    pthread_mutex_lock(&u->lock);
    Nest **at = &u->all, *to;
    while (*at != n) at = &(*at)->next;
    *at = n->next;
    if ((to = u->all) && !to->told) { to->told = true; ph_done(to->th, (PhTicket){0}, (PhValue){PH_JOB, .i = (i64)(intptr_t)&to->j}); } // it can be the first, now
    n->dead = true;
    if (n->told) { pthread_mutex_unlock(&u->lock); return; } // and then it goes
    for (Mail *a = n->box, *next; a; a = next) { next = a->next; free(a); }
    udp_less(u);
    free(n);
}
STD(_quic) { // $socket, $options: HTTP/3 too, at the same address, for who will serve it. Or why not
    STREAM(s, 0);
    struct sockaddr_storage at;
    int size = sizeof at, room = 1 << 22;
    Value no;
    if (s->kind != S_DOOR || getsockname(s->door->fd, (struct sockaddr *)&at, (void *)&size) || (at.ss_family != AF_INET && at.ss_family != AF_INET6)) return uv_wrong(th, UV_EINVAL);
    if (s->door->udp) return YES;
    SSL_CTX *c = tls_keys(th, v + 1, true, &no);
    if (!c) return no;
    if (ngtcp2_crypto_boringssl_configure_server_context(c)) { SSL_CTX_free(c); return uv_wrong(th, UV_EINVAL); }
    uv_os_sock_t fd = socket(at.ss_family, SOCK_DGRAM, 0);
    if (fd == NO_SOCKET) { SSL_CTX_free(c); return uv_wrong(th, SOCK_WRONG); }
    if (at.ss_family == AF_INET6) setsockopt(fd, IPPROTO_IPV6, IPV6_V6ONLY, (void *)&(int){0}, sizeof(int));
    if (bind(fd, (struct sockaddr *)&at, size)) { int e = SOCK_WRONG; sock_close(fd); SSL_CTX_free(c); return uv_wrong(th, e); }
    sock_mine(fd);
    setsockopt(fd, SOL_SOCKET, SO_RCVBUF, (void *)&room, sizeof room); setsockopt(fd, SOL_SOCKET, SO_SNDBUF, (void *)&room, sizeof room);
    Udp *u = calloc(1, sizeof *u);
    u->fd = fd; u->keys = c; u->refs = 1; u->many = udp_ready(fd, at.ss_family == AF_INET6);
    memcpy(&u->at, &at, sizeof u->at);
    RAND_bytes(u->secret, sizeof u->secret);
    AES_set_encrypt_key(u->secret, 128, &u->out); AES_set_decrypt_key(u->secret, 128, &u->in);
    RAND_bytes(u->secret, sizeof u->secret);
    pthread_mutex_init(&u->lock, NULL);
    s->door->udp = u;
    return YES;
}
static pthread_mutex_t *udp_lock(Udp *u) { return &u->lock; }
static double quic_left(Quic *q) { return ((double)q->heard + 10.0 * (double)ngtcp2_conn_get_pto2(q->conn) - (double)uv_hrtime()) / 1e9; } // at the end: it has the last answer, but does not say so, or has gone
static double quic_answered(Quic *q) { q->heard = uv_hrtime(); return quic_left(q); } // from now on it has something to say
static double quic_round(Quic *q) { return (double)ngtcp2_conn_get_pto2(q->conn) / 1e9; } // to there and back, at most
static u32 site_port(Site *w) { return w->nest ? ntohs(w->nest->u->at.sin6_port) : 0; } // it is where IPv4 has it too
static void quic_ip(Quic *q, char *b, size_t n) { uv_ip_name((const struct sockaddr *)ngtcp2_conn_get_path2(q->conn)->remote.addr, b, n); }

// ---- How many threads. One more is worth it only if the loops compute nearly all the time: requests that wait cost nothing, however many. Then it is a trial: the new ones stay if
// there are more pages in a second, or as many, but each a good deal sooner, by a millisecond or more. If not they go away, and the next trial is later, unless more pages than then are made. It goes by 1, 2, 4...
// while it is worth it. So it stops by itself where pages wait for each other, or for something outside, and where the processors are over.
static Load door_load(Door *d) {
    Load a = {.at = ph_now()};
    pthread_mutex_lock(&d->lock);
    for (Eye *e = d->all; e; e = e->in_door) {
        double since = atomic_load_explicit(&e->j.th->asleep, memory_order_relaxed);
        a.threads++;
        a.pages += atomic_load_explicit(&e->pages, memory_order_relaxed); a.spent += atomic_load_explicit(&e->spent, memory_order_relaxed);
        a.busy += a.at - atomic_load_explicit(&e->j.th->slept, memory_order_relaxed) - (since ? a.at - since : 0);
    }
    pthread_mutex_unlock(&d->lock);
    return a;
}
static bool room_left(void) { // a tenth of the memory, or of what we are given
    u64 all = uv_get_total_memory(), ours = uv_get_constrained_memory();
    return uv_get_available_memory() > (ours && ours < all ? ours : all) / 10;
}
static Value help_over(Th *th, PhJob *j) { // it ended
    Help *a = (Help *)j;
    Site *w = a->site;
    for (u32 i = 0; i < w->nhelp; i++) if (w->help[i] == a) { w->help[i] = w->help[--w->nhelp]; break; }
    drop(th, a->f.r);
    free(a);
    w->needs--;
    site_less(th, w);
    return (Value){.t = T_UNDEF};
}
static const char *site_help(Th *th, Site *w, bool try) { // another thread. Or what cannot leave this one
    Value args = ARR(arr_new(th)), globals = copy(th->globals == w->globals ? th->state[0] : w->globals->v), *serve = names_get(th->vm->root, "_http_serve");
    arr_push(th, args.a, copy(w->of)); arr_push(th, args.a, copy(w->fn)); arr_push(th, args.a, copy(w->options)); arr_push(th, args.a, YES);
    const char *no = cross(th, &args);
    if (!no) no = cross(th, &globals);
    if (no || try) { drop(th, args); drop(th, globals); return no; }
    cross(th, serve);
    Help *a = malloc(sizeof *a);
    *a = (Help){{.j = {.after = help_over, .th = th, .who = nobody}, .f = copy(*serve), .args = args, .globals = globals}, w};
    GROW(th, w->help, w->nhelp);
    w->help[w->nhelp++] = a;
    w->needs++;
    ph_work(th, far_work, a);
    return NULL;
}
static void site_tick(uv_timer_t *t) { // a window has passed
    Site *w = t->data;
    Load a = w->from, b = door_load(w->door);
    u32 n = w->nhelp + 1, less = 0;
    bool still = a.threads == n && b.threads == n; // nobody came or went in the middle
    double time = b.at - a.at, busy = (b.busy - a.busy) / time / n, pages = (double)(b.pages - a.pages), rate = pages / time, late = pages > 0 ? (b.spent - a.spent) / pages : 0;
    if (still && w->was && b.pages - a.pages < 20 && time < w->every * 8) return; // too few to tell: it goes on
    w->from = b;
    if (!still) return;
    if (w->was) {
        if (rate > w->was * (1 + 0.3 * w->fresh / (n - w->fresh)) || (rate > w->was * 0.95 && late < w->late * 0.7 && w->late - late > 0.001)) w->pause = 4;
        else { less = w->fresh; w->fresh = 0; w->flat = w->was; w->hold = w->pause; w->pause = w->pause < 128 ? w->pause * 2 : 256; }
        w->was = 0;
    } else if (busy > 0.8 && n < w->threads && room_left()) {
        w->calm = 0;
        if (w->hold && rate < w->flat * 1.2) { w->hold--; return; }
        w->hold = 0;
        w->fresh = w->fresh ? w->fresh * 2 : 1;
        if (w->fresh > w->threads - n) w->fresh = w->threads - n;
        for (u32 i = 0; i < w->fresh; i++) if (site_help(w->th, w, false)) { w->threads = n; return; }
        w->was = rate; w->late = late;
        w->door->parts = (n + w->fresh) / w->fresh; w->door->turn++; // the connections that are open would never go there: each site closes one in parts, after an answer, and who had it opens a new one
    } else if (n > w->least && busy * n / (n - 1) < 0.5) { if (++w->calm > 4) { less = 1; w->calm = w->fresh = 0; } } else w->calm = 0;
    while (less--) { Help *a = w->help[--w->nhelp]; door_leave(w->door, atomic_load(&a->f.on)); }
    if (n <= w->least && a.pages == b.pages) uv_timer_stop(t); // until somebody asks
}
static void site_look(Site *w) { w->from = door_load(w->door); uv_timer_start(w->tick, site_tick, ms(w->every), ms(w->every)); }

static double option(Value *v, const char *name, double no) { Value *o = v->t == T_ARR ? arr_get(v->a, name) : NULL, x; return o && o->t != T_NULL && to_num(o, &x) ? dbl(x) : no; }
STD(_http_serve) { // $socket, $function, $options, is it a thread that helps another?
    STREAM(s, 0);
    if (v[1].t != T_FN || v[1].f->fn->native) RAISE("TypeError", "http_serve(): expected a function");
    if (s->kind < S_UV) RAISE("TypeError", "http_serve(): expected a socket");
    if (task_at(th, s->reader) || s->http || s->site) RAISE("Error", "another coroutine is using this stream");
    double threads = option(v + 2, "threads", 0), least = option(v + 2, "min_threads", 0);
    Site *w = take(th, sizeof *w);
    *w = (Site){.th = th, .who = nobody, .of = copy(v[0]), .fn = copy(v[1]), .options = copy(v[2]), .globals = co_globals(th), .most = (size_t)option(v + 2, "max_body", 8388608), .wait = option(v + 2, "timeout", 60),
        .needs = 1, .every = option(v + 2, "every", 0.5), .pause = 4, .least = least > 1 ? (u32)least : 1, .threads = threads >= 1 ? (u32)threads : (u32)uv_available_parallelism()};
    if (w->threads < w->least) w->threads = w->least;
    w->globals->rc++;
    const char *no = NULL;
    if (s->kind == S_DOOR) {
        Eye *e = door_eye(th, w->door = s->door);
        if (e && (e->site || task_at(th, e->j.who))) no = "";
        else if (e) { (w->eye = e)->site = w; e->j.who = nobody; w->turn = w->door->turn; } else w->over = true;
        if (w->eye && !v[3].i && w->threads > 1) {
            if (threads > 1 || least > 1) no = site_help(th, w, true); // if one asks for them, it must be possible
            if (w->threads > w->least) w->tick = timer_new(th, w);
        }
        if (w->eye && !no && w->door->udp) w->nest = nest_new(th, w, w->door->udp);
        if (w->eye && !no && !v[3].i) while (w->nhelp + 1 < w->least && !site_help(th, w, false)) {}
    } else if (!s->read) { // a pipe
        (w->pipe = s)->site = w;
        while (s->waiting) site_came(th, w, stream_next(th, s));
    } else { site_came(th, w, copy(v[0])); w->over = true; } // only this connection
    if (no) {
        w->needs = 0;
        if (w->eye) door_leave(w->door, th); else { w->over = true; site_less(th, w); }
        if (!*no) RAISE("Error", "another coroutine is using this stream");
        RAISE("TypeError", "http_serve(): %s cannot leave its thread, so there can be only one", no);
    }
    w->needs--;
    if (w->over && !w->all) { w->who = nobody; site_less(th, w); return NIL; }
    w->who = ph_waits(th, -1);
    Task *t = task_at(th, w->who);
    t->tell = site_tell; t->x = w;
    return NIL;
}
STD(_http_load) { // $socket: how many threads take its connections, the pages they have made, the seconds that their loops were doing something, and when
    STREAM(s, 0);
    Load a = door_load(s->door);
    Arr *r = arr_new(th);
    arr_push(th, r, INT(a.threads)); arr_push(th, r, INT(a.pages)); arr_push(th, r, FLT(a.busy)); arr_push(th, r, FLT(a.at));
    return ARR(r);
}
#define PAGE(no) Page *p = page_of(th->out); if (!p) return no
STD(header) { // $header, $replace, $response_code
    PAGE(NIL);
    Str *s = v->s;
    if (p->sent) { io_wrong(th, 0, "Cannot modify header information - headers already sent"); return NIL; }
    if (strpbrk(s->s, "\r\n") || strlen(s->s) < s->len) { io_wrong(th, 0, "Header may not contain more than a single header, new line detected"); return NIL; }
    if (!cmp_text(s->s, s->len < 5 ? s->len : 5, "HTTP/", 5, true)) { const char *sp = strchr(s->s, ' '); if (sp && atoi(sp) >= 100 && atoi(sp) < 1000) p->status = atoi(sp); return NIL; }
    const char *c = strchr(s->s, ':');
    if (c && c == s->s + strcspn(s->s, " \t:")) {
        char name[100];
        snprintf(name, sizeof name, "%.*s", (int)(c - s->s), s->s);
        Arr *a = arr_new(th);
        EACH(p->list.a, i, x) if (!v[1].i || !is_header(x->s, name)) arr_push(th, a, copy(*x));
        arr_push(th, a, copy(*v));
        set(th, &p->list, ARR(a));
        if (is_header(s, "location") && p->status != 201 && p->status / 100 != 3) p->status = 302;
    }
    if (v[2].i >= 100 && v[2].i < 1000) p->status = v[2].i;
    return NIL;
}
STD(header_remove) {
    PAGE(NIL);
    Arr *a = arr_new(th);
    if (v->t == T_STR) EACH(p->list.a, i, x) if (!is_header(x->s, v->s->s)) arr_push(th, a, copy(*x));
    set(th, &p->list, ARR(a));
    return NIL;
}
STD(headers_list) { PAGE(ARR(arr_new(th))); return copy(p->list); }
STD(headers_sent) { PAGE(NO); return BOOL(p->sent); }
STD(http_response_code) { PAGE(NO); i64 was = p->status; if (v->i >= 100 && v->i < 1000) p->status = v->i; return INT(was); }

// ---- hashes: AWS-LC has them in assembly, and zlib has the one that is only a checksum
static Value hashed(Th *th, const char *name, Str *s, bool raw) { // undefined: there is none with this name
    u8 out[EVP_MAX_MD_SIZE];
    unsigned n = 4;
    if (!strcmp(name, "crc32b")) { u32 c = (u32)crc32_z(0, (const u8 *)s->s, s->len); for (int i = 0; i < 4; i++) out[i] = (u8)(c >> (24 - 8 * i)); }
    else {
        char as[16];
        snprintf(as, sizeof as, "%s", name);
        for (char *p = as; *p; p++) if (*p == '/') *p = '-'; // sha512/256
        const EVP_MD *md = strncmp(as, "md", 2) && strncmp(as, "sha", 3) && strcmp(as, "ripemd160") ? NULL : EVP_get_digestbyname(as);
        if (!md || strlen(name) >= sizeof as || !strcmp(as, "md5-sha1") || !strncmp(as, "shake", 5) || !EVP_Digest(s->s, s->len, out, &n, md, NULL)) return (Value){.t = T_UNDEF};
    }
    return raw ? TXT((char *)out, n) : hex(th, out, n);
}
STD(md5) { return hashed(th, "md5", v->s, v[1].i); }
STD(sha1) { return hashed(th, "sha1", v->s, v[1].i); }
STD(crc32) { return INT((u32)crc32_z(0, (const u8 *)v->s->s, v->s->len)); }
STD(hash) {
    Str *a = str_lower(th, v->s);
    Value r = hashed(th, a->s, v[1].s, v[2].i);
    drop(th, STR(a));
    if (r.t == T_UNDEF) RAISE("ValueError", "(): Argument #1 ($algo) must be a valid hashing algorithm");
    return r;
}
// ---- WebSocket, of a server and of a client: websocket(), in the table

typedef struct Ws { Value of; Stream *s; Str *part; int op, code; Value reason; bool client, done, said, over, binary; } Ws; // part: the message that is coming. said: we have closed. over: the other one has
enum { WS_MOST = 1 << 24, WS_QUEUE = 1 << 20 }; // the longest message; how much may wait to go before send() waits too

static Value ws_put(Th *th, Ws *w, int op, const char *p, size_t n) {
    u8 b[14] = {(u8)(128 | op), (u8)(n < 126 ? n : n < 65536 ? 126 : 127)};
    size_t k = 2;
    if (n >= 126) for (int i = n < 65536 ? 1 : 7; i >= 0; i--) b[k++] = (u8)((u64)n >> 8 * i);
    if (w->client) { b[1] |= 128; chance(b + k, 4); k += 4; }
    Str *s = str_new(th, NULL, k + n);
    memcpy(s->s, b, k);
    if (n) memcpy(s->s + k, p, n);
    if (w->client) for (size_t i = 0; i < n; i++) s->s[k + i] ^= (char)b[k - 4 + i % 4];
    Value r = uv_put(th, w->s, s, NULL, op == 1 || op == 2 ? WS_QUEUE : SIZE_MAX);
    drop(th, STR(s));
    return r;
}
static void ws_bye(Th *th, Ws *w, int code, const char *why, size_t n) {
    if (w->said || w->s->broken || !w->s->open) return;
    char b[125] = {(char)(code >> 8), (char)code};
    if (n > 123) n = 123;
    memcpy(b + 2, why, n);
    drop(th, ws_put(th, w, 8, b, code == 1005 ? 0 : n + 2));
    w->said = true;
}
static bool ws_fed(Stream *s) { // reads what came, up to the end of a message
    Ws *w = s->ws;
    Th *th = s->th;
    while (!w->done && !w->over && s->len - s->at >= 2) {
        u8 *p = (u8 *)s->b + s->at;
        int op = p[0] & 15, bad = 0;
        bool fin = p[0] & 128, masked = p[1] & 128;
        u64 n = p[1] & 127;
        size_t k = n == 126 ? 4 : n == 127 ? 10 : 2, all = k + (masked ? 4 : 0);
        if (s->len - s->at < all) break;
        if (k > 2) { n = 0; for (size_t i = 2; i < k; i++) n = n << 8 | p[i]; }
        if ((p[0] & 112) || masked == w->client || (op > 2 && op < 8) || op > 10 || (op & 8 && (!fin || n > 125)) || (op < 8 && !op != !!w->part)) bad = 1002;
        else if (n + (w->part ? w->part->len : 0) > WS_MOST) bad = 1009;
        if (!bad && s->len - s->at < all + n) { stream_room(s, 65536); break; }
        char *d = (char *)p + all;
        if (!bad) { s->at += all + n; if (masked) for (size_t i = 0; i < n; i++) d[i] ^= (char)p[k + i % 4]; }
        if (!bad && op == 9) drop(th, ws_put(th, w, 10, d, n));
        else if (!bad && op == 8) {
            w->over = true;
            w->code = n > 1 ? (u8)d[0] << 8 | (u8)d[1] : 1005;
            w->reason = n > 2 ? TXT(d + 2, n - 2) : TXT("", 0);
            ws_bye(th, w, w->code, "", 0);
        } else if (!bad && op < 3) {
            w->part = str_add(th, w->part ? w->part : str_new(th, "", 0), d, n);
            if (op) w->op = op;
            Value text = STR(w->part);
            w->done = fin;
            if (fin && w->op == 1 && !f_mb_check_encoding(th, 1, &text).i) { bad = 1007; w->done = false; }
        }
        if (bad) { ws_bye(th, w, bad, "", 0); w->over = true; w->code = bad; w->reason = TXT("", 0); }
    }
    if (s->eof && !w->done && !w->over) { w->over = true; w->code = 1006; w->reason = TXT("", 0); }
    return w->done || w->over;
}
static Value ws_message(Th *th, Stream *s) { // null: there are no more
    Ws *w = s->ws;
    if (!w->done) return NIL;
    Value r = STR(w->part);
    w->binary = w->op == 2;
    w->done = false; w->part = NULL;
    return r;
}
static void ws_end(Th *th, void *p) {
    Ws *w = p;
    ws_bye(th, w, 1000, "", 0);
    w->s->ws = NULL;
    if (w->part) drop(th, STR(w->part));
    drop(th, w->reason);
    drop(th, w->of);
    give(th, w, sizeof *w);
}
static Value ws_new(Th *th, Value of, bool client) {
    struct Stdx *x = stdx_of(th);
    if (!x->socket) x->socket = thing_type(th, "WebSocket", ws_end, NULL, NULL);
    Ws *w = take(th, sizeof *w);
    *w = (Ws){.of = copy(of), .s = THING(of), .client = client};
    w->s->timeout = -1;
    return thing(th, x->socket, w->s->ws = w);
}
static Value ws_key(Th *th, Str *key) { // what a server answers to it
    Value k = STR(str_puts(th, str_new(th, key->s, key->len), "258EAFA5-E914-47DA-95CA-C5AB0DC85B11")), h = hashed(th, "sha1", k.s, true), r = f_base64_encode(th, 1, &h);
    drop(th, k); drop(th, h);
    return r;
}
STD(_ws_key) { return ws_key(th, v->s); }
STD(_ws_open) { STREAM(s, 0); return ws_new(th, *v, true); }
STD(_ws_accept) { // $request: the one of this coroutine becomes a WebSocket. If it does not ask for that, it ends here
    Page *p = page_of(th->out);
    Http *h = p ? p->h : NULL;
    Value *heads = arr_get(v->a, "headers"), *up = heads ? arr_get(heads->a, "upgrade") : NULL, *key = heads ? arr_get(heads->a, "sec-websocket-key") : NULL;
    if (!h || h->up || p->sent) RAISE("Error", "websocket(): there is no request that can become one");
    if (!up || !key || cmp_text(up->s->s, up->s->len, "websocket", 9, true)) { p->status = 426; arr_push(th, writable(th, &p->list), str_lit(th, "Upgrade: websocket")); RAISE("Exit", "not a WebSocket"); }
    Value k = ws_key(th, key->s);
    Str *r = str_puts(th, str_puts(th, str_lit(th, "HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: ").s, k.s->s), "\r\n");
    EACH(p->list.a, i, x) r = str_puts(th, str_add(th, r, x->s->s, x->s->len), "\r\n");
    r = str_puts(th, r, "\r\n");
    drop(th, k);
    drop(th, uv_put(th, h->s, r, NULL, SIZE_MAX));
    drop(th, STR(r));
    h->up = true;
    return ws_new(th, MEM(h->of), false);
}
#define WS Ws *w = THING(*v)
STD(ws_send) { WS; if (w->said || w->over || w->s->broken) return NO; Value r = ws_put(th, w, v[2].i ? 2 : 1, v[1].s->s, v[1].s->len); return r.t == T_INT ? YES : r; }
STD(ws_recv) { WS; if (v[1].t == T_FLT) { w->s->timeout = v[1].d; } Value r = stream_read(th, &w->of, UINT64_MAX, MESSAGE); w->s->timeout = -1; return r; }
STD(ws_close) { WS; ws_bye(th, w, (int)v[1].i, v[2].s->s, v[2].s->len); return NIL; }
STD(ws_binary) { WS; return BOOL(w->binary); }
STD(ws_closed) { WS; if (!w->over) return NIL; Arr *a = arr_new(th); arr_push(th, a, INT(w->code)); arr_push(th, a, copy(w->reason)); return ARR(a); }

// ---- YAML, by libyaml: the rules of the extension of PHP, that are those of YAML 1.1

typedef struct Yaml { Th *th; yaml_parser_t p; yaml_event_t e; Arr *names; int depth; bool wrong; } Yaml; // names: the anchors

static bool yaml_is(const char *s, size_t n, const char *words) { // words: " one two "
    for (const char *w = words; w[1]; w = strchr(w + 1, ' ')) if (!strncmp(w + 1, s, n) && w[n + 1] == ' ') return !memchr(s, ' ', n);
    return false;
}
static Value yaml_number(const char *s, const char *e) { // undef: it is not one
    const Value no = {.t = T_UNDEF};
    bool neg = *s == '-', dot = false, sixty = false;
    const char *p = s + (neg || *s == '+');
    size_t n = (size_t)(e - p);
    if (n == 4 && yaml_is(p, 4, " .inf .Inf .INF ")) return FLT(neg ? -INFINITY : INFINITY);
    if (n == 4 && p == s && yaml_is(p, 4, " .nan .NaN .NAN ")) return FLT(NAN);
    int base = n < 2 || *p != '0' ? 10 : p[1] == 'b' ? 2 : p[1] == 'x' ? 16 : is_digit(p[1]) || p[1] == '_' ? 8 : 10;
    char b[400];
    if (!n || n >= sizeof b) return no;
    if (base != 10) {
        double d = 0; u64 i = 0; bool any = false;
        for (p += base == 8 ? 1 : 2; p < e; p++) {
            int k = *p == '_' ? 0 : *p >= 'A' && *p <= 'F' && base < 16 ? -1 : digit16(*p);
            if (k < 0 || k >= base) return no;
            if (*p != '_') { any = true; d = d * base + k; i = i * (u64)base + (u64)k; }
        }
        return !any ? no : i >> 63 || d >= 0x1p64 ? FLT(neg ? -d : d) : INT(neg ? -(i64)i : (i64)i);
    }
    double whole = 0;
    size_t k = 1;
    bool digit = false, apart = false;
    b[0] = neg ? '-' : '+';
    if (*p == '_' || *p == ',') return no;
    for (; p < e; p++) {
        if (is_digit(*p)) {
            if (sixty && p[-1] == ':' && p + 1 < e && is_digit(p[1]) && *p > '5') return no; // 1:75
            if (sixty && !dot && p[-1] != ':' && p[-2] != ':') return no; // 1:234
            digit = true; b[k++] = *p;
        } else if (*p == ':' && digit && !dot && !apart && p + 1 < e && is_digit(p[1])) { b[k] = 0; whole = (whole + strtod(b, NULL)) * 60; k = 1; sixty = true; }
        else if (*p == '.' && !dot) { dot = true; b[k++] = '.'; }
        else if ((*p == '_' || (*p == ',' && !dot)) && !sixty) apart = true;
        else if ((*p == 'e' || *p == 'E') && dot && digit && !sixty && e - p > 2 && (p[1] == '+' || p[1] == '-') && strspn(p + 2, "0123456789") == (size_t)(e - p) - 2) { memcpy(b + k, p, (size_t)(e - p)); k += (size_t)(e - p); break; }
        else return no;
    }
    if (!digit) return no;
    b[k] = 0;
    double d = whole + strtod(b, NULL);
    errno = 0;
    i64 i = strtoll(b, NULL, 10);
    return dot || errno || fabs(whole) >= 0x1p62 ? FLT(d) : INT((i64)whole + i);
}
static Value yaml_plain(const char *s, size_t n) { // what a text without quotes is. undef: a text
    if (!n || yaml_is(s, n, " ~ null Null NULL ")) return NIL;
    if (yaml_is(s, n, " y Y yes Yes YES true True TRUE on On ON ")) return YES;
    if (yaml_is(s, n, " n N no No NO false False FALSE off Off OFF ")) return NO;
    return strchr("+-.0123456789", *s) ? yaml_number(s, s + n) : (Value){.t = T_UNDEF};
}
static Value yaml_wrong(Yaml *y, yaml_mark_t at, const char *what, const char *name) {
    if (!y->wrong) io_wrong(y->th, 0, "yaml_parse(): %s%s (line %u, column %u)", what, name, (u32)at.line + 1, (u32)at.column + 1);
    y->wrong = true;
    return NIL;
}
static bool yaml_next(Yaml *y) {
    yaml_event_delete(&y->e);
    if (yaml_parser_parse(&y->p, &y->e)) return true;
    static const char *const kinds[] = {"unknown", "memory allocation", "reading", "scanning", "parsing"};
    char b[400];
    snprintf(b, sizeof b, "%s error: %s%s%s", kinds[y->p.error < 5 ? y->p.error : 0], y->p.problem ? y->p.problem : "", y->p.context ? " " : "", y->p.context ? y->p.context : "");
    yaml_wrong(y, y->p.problem_mark, b, "");
    return false;
}
static Value yaml_value(Yaml *y) { // the event that was read, and all that goes with it
    Th *th = y->th;
    yaml_event_t *e = &y->e;
    Value r = NIL;
    if (e->type == YAML_ALIAS_EVENT) {
        Value *v = arr_get(y->names, (char *)e->data.alias.anchor);
        return v ? copy(*v) : yaml_wrong(y, e->start_mark, "there is no anchor ", (char *)e->data.alias.anchor);
    }
    bool list = e->type == YAML_SEQUENCE_START_EVENT;
    char *anchor = (char *)(list ? e->data.sequence_start.anchor : e->type == YAML_SCALAR_EVENT ? e->data.scalar.anchor : e->data.mapping_start.anchor), name[256];
    snprintf(name, sizeof name, "%s", anchor ? anchor : "");
    if (e->type == YAML_SCALAR_EVENT) {
        const char *s = (char *)e->data.scalar.value, *tag = e->data.scalar.tag ? (char *)e->data.scalar.tag : "";
        size_t n = e->data.scalar.length;
        bool bare = e->data.scalar.style == YAML_PLAIN_SCALAR_STYLE;
        r = (Value){.t = T_UNDEF};
        if (!*tag) { if (bare) r = yaml_plain(s, n); }
        else if (!strcmp(tag, YAML_NULL_TAG)) r = NIL;
        else if (!strcmp(tag, YAML_BOOL_TAG)) { if (!bare) r = BOOL(n > 1 || (n && *s != '0')); else if ((r = yaml_plain(s, n)).t != T_BOOL) r.t = T_UNDEF; }
        else if (!strcmp(tag, YAML_INT_TAG) || !strcmp(tag, YAML_FLOAT_TAG)) {
            r = yaml_number(s, s + n);
            if (r.t == T_UNDEF) r = FLT(strtod(s, NULL));
            if (!strcmp(tag, YAML_FLOAT_TAG)) r = FLT(dbl(r)); else if (r.t == T_FLT) r = INT(fabs(r.d) < 0x1p63 ? (i64)r.d : 0);
        }
        if (r.t == T_UNDEF) r = TXT(s, n);
    } else {
        Arr *a = arr_new(th);
        r = ARR(a);
        if (++y->depth > 1000) yaml_wrong(y, e->start_mark, "too many levels", "");
        while (!y->wrong && yaml_next(y) && y->e.type != (list ? YAML_SEQUENCE_END_EVENT : YAML_MAPPING_END_EVENT)) {
            yaml_mark_t at = y->e.start_mark;
            bool merge = !list && y->e.type == YAML_SCALAR_EVENT && y->e.data.scalar.style == YAML_PLAIN_SCALAR_STYLE && !strcmp((char *)y->e.data.scalar.value, "<<");
            Value k = yaml_value(y), v = !list && !y->wrong && yaml_next(y) ? yaml_value(y) : NIL;
            Str *t; i64 i;
            if (y->wrong) {}
            else if (list) { arr_push(th, a, k); k = NIL; }
            else if (merge && v.t == T_ARR) { // <<: the keys of another one, or of a list of them, that are not here
                bool one = !v.a->count || val_at(v.a, 0)->t != T_ARR || key_at(v.a, 0).t == T_STR;
                Arr *all = one ? NULL : v.a;
                for (u32 j = 0; j < (one ? 1 : all->n); j++) {
                    Value *from = one ? &v : val_at(all, j);
                    if (from->t == T_ARR) EACH(from->a, m, x) if (!twin(from->a, m, a)) arr_keep(th, a, from->a, m);
                }
            } else if (!key_norm(&k, &i, &t)) yaml_wrong(y, at, "a list cannot be a key", "");
            else { set(th, arr_slot(th, a, i, t), v); v = NIL; }
            drop(th, k);
            drop(th, v);
        }
        y->depth--;
    }
    if (*name && !y->wrong) arr_put(th, y->names, name, copy(r));
    return r;
}
STD(_yaml_parse) { // $input, $pos: gives [value, number of documents]
    Yaml y = {.th = th};
    Arr *r = arr_new(th), *all = arr_new(th);
    i64 docs = 0, pos = v[1].i;
    Value one = NIL;
    bool found = false;
    yaml_parser_initialize(&y.p);
    yaml_parser_set_input_string(&y.p, (u8 *)v->s->s, v->s->len);
    y.names = arr_new(th);
    for (yaml_next(&y); !y.wrong && !found && yaml_next(&y) && y.e.type == YAML_DOCUMENT_START_EVENT && yaml_next(&y); ) {
        Value x = yaml_value(&y);
        if (y.wrong || !yaml_next(&y)) { drop(th, x); break; } // its end
        if (pos < 0) arr_push(th, all, x); else if (docs == pos) { one = x; found = true; } else drop(th, x);
        docs++;
        drop(th, ARR(y.names));
        y.names = arr_new(th);
    }
    yaml_event_delete(&y.e);
    yaml_parser_delete(&y.p);
    drop(th, ARR(y.names));
    if (!y.wrong && !docs && pos <= 0) { found = true; if (pos < 0) { arr_push(th, all, NIL); docs = 1; } } // nothing at all is a null
    if (!y.wrong && pos > 0 && !found) y.wrong = !io_wrong(th, 0, "yaml_parse(): there is no document %lld", (long long)pos).i;
    arr_push(th, r, y.wrong ? NO : pos < 0 ? copy(ARR(all)) : one);
    drop(th, ARR(all));
    arr_push(th, r, INT(docs));
    return ARR(r);
}
typedef struct Emit { Th *th; yaml_emitter_t e; Str *out; const char *wrong; } Emit;
static int yaml_out(void *p, u8 *b, size_t n) { Emit *m = p; m->out = str_add(m->th, m->out, (char *)b, n); return 1; }
static void yaml_say(Emit *m, yaml_event_t *e) { if (!yaml_emitter_emit(&m->e, e) && !m->wrong) m->wrong = m->e.problem ? m->e.problem : "out of memory"; }
static void yaml_text(Emit *m, const char *s, size_t n, yaml_scalar_style_t style) {
    yaml_event_t e;
    if (yaml_scalar_event_initialize(&e, NULL, NULL, (u8 *)s, (int)n, 1, 1, style)) yaml_say(m, &e); else m->wrong = "a text is not valid UTF-8";
}
static bool yaml_date(Str *s) { // 2001-12-14, that others read as a date
    static const char form[] = "dddd-dd-dd";
    for (u32 i = 0; i < 10; i++) if (i >= s->len || (form[i] == 'd' ? !is_digit(s->s[i]) : s->s[i] != '-')) return false;
    return s->len == 10 || strchr("Tt \t", s->s[10]);
}
static void yaml_put(Emit *m, Value *v, int depth) {
    char b[40];
    u32 n;
    yaml_event_t e;
    if (m->wrong) return;
    if (depth > 900) { m->wrong = "too many levels"; return; }
    switch (v->t) {
    case T_NULL: yaml_text(m, "~", 1, YAML_PLAIN_SCALAR_STYLE); return;
    case T_BOOL: yaml_text(m, v->i ? "true" : "false", v->i ? 4 : 5, YAML_PLAIN_SCALAR_STYLE); return;
    case T_INT: yaml_text(m, b, (size_t)snprintf(b, sizeof b, "%lld", (long long)v->i), YAML_PLAIN_SCALAR_STYLE); return;
    case T_FLT: { // so that it is read back as the same float
        const char *t = isnan(v->d) ? ".nan" : v->d == INFINITY ? ".inf" : v->d == -INFINITY ? "-.inf" : NULL;
        char d[44];
        if (!t) { t = flt_text(v->d, b, &n); snprintf(d, sizeof d, "%.*s%s", (int)n, t, memchr(t, '.', n) ? "" : ".0"); t = d; }
        yaml_text(m, t, strlen(t), YAML_PLAIN_SCALAR_STYLE);
        return;
    }
    case T_STR: {
        bool quote = yaml_plain(v->s->s, v->s->len).t != T_UNDEF || yaml_date(v->s);
        yaml_text(m, v->s->s, v->s->len, quote ? YAML_DOUBLE_QUOTED_SCALAR_STYLE : memchr(v->s->s, '\n', v->s->len) ? YAML_LITERAL_SCALAR_STYLE : YAML_PLAIN_SCALAR_STYLE);
        return;
    }
    case T_ARR: {
        bool list = true;
        i64 next = 0;
        EACH(v->a, i, x) { Value k = key_at(v->a, i); list &= k.t == T_INT && k.i == next++; }
        if (list) yaml_sequence_start_event_initialize(&e, NULL, NULL, 1, YAML_ANY_SEQUENCE_STYLE); else yaml_mapping_start_event_initialize(&e, NULL, NULL, 1, YAML_ANY_MAPPING_STYLE);
        yaml_say(m, &e);
        EACH(v->a, i, x) {
            if (!list) { Value k = key_at(v->a, i); yaml_put(m, &k, depth + 1); }
            yaml_put(m, x, depth + 1);
        }
        if (list) yaml_sequence_end_event_initialize(&e); else yaml_mapping_end_event_initialize(&e);
        if (!m->wrong) yaml_say(m, &e);
        return;
    }
    }
    m->wrong = "a function or an object cannot be written";
}
STD(yaml_emit) { // $data, $encoding, $linebreak
    if (v[1].i < 0 || v[1].i > 3 || v[2].i < 0 || v[2].i > 3) RAISE("ValueError", "(): unknown encoding or line break");
    Emit m = {.th = th, .out = str_new(th, "", 0)};
    yaml_event_t e;
    yaml_emitter_initialize(&m.e);
    yaml_emitter_set_output(&m.e, yaml_out, &m);
    yaml_emitter_set_encoding(&m.e, (yaml_encoding_t)v[1].i);
    yaml_emitter_set_unicode(&m.e, v[1].i != 0);
    yaml_emitter_set_break(&m.e, (yaml_break_t)v[2].i);
    yaml_stream_start_event_initialize(&e, (yaml_encoding_t)v[1].i); yaml_say(&m, &e);
    yaml_document_start_event_initialize(&e, NULL, NULL, NULL, 0); yaml_say(&m, &e);
    yaml_put(&m, v, 0);
    if (!m.wrong) { yaml_document_end_event_initialize(&e, 0); yaml_say(&m, &e); yaml_stream_end_event_initialize(&e); yaml_say(&m, &e); }
    yaml_emitter_delete(&m.e);
    if (!m.wrong) return STR(m.out);
    drop(th, STR(m.out));
    return io_wrong(th, 0, "yaml_emit(): %s", m.wrong);
}

// ---- JSONata: the library is in Rust, and stdlibx.rs calls it. Between here and there everything is JSON
typedef struct { const char *s; size_t len; } Text;
typedef struct { Text name, json; int takes; } Bind;
void jsonata_run(Text e, Text data, const Bind *bind, size_t n, Text (*call)(void *, int, Text), void *to);
typedef struct { Th *th; Arr *names; Value said, end; bool decode; int what; } Asking; // said: the text that the library is reading
static bool json_of(Th *th, Value *v, Value *to) { // to: what it held before is let go
    Json j = {.th = th, .s = str_new(th, "", 0), .flags = J_SLASHES | J_UNICODE | 2048, .depth = 512};
    json_put(&j, v);
    set(th, to, STR(j.s));
    if (j.error) set(th, to, error_new(th, "JsonException", "%s", json_message(j.error)));
    return !j.error;
}
static Value json_value(Th *th, Text t) {
    Str *s = str_new(th, t.s, t.len);
    Json j = {.th = th, .depth = 1 << 20, .p = s->s, .end = s->s + s->len, .of = s};
    Value x = json_read(&j);
    drop(th, STR(s));
    return x;
}
static Text jsonata_call(void *to, int what, Text t) {
    Asking *a = to;
    Th *th = a->th;
    if (what < 0) { a->what = what; a->end = what == -1 && a->decode ? json_value(th, t) : what == -2 ? NIL : STR(str_new(th, t.s, t.len)); return t; }
    Value v = json_value(th, t), r = ph_callback(th, a->names->h ? &ENTRY(a->names)[what].v : a->names->v + what, (int)v.a->n, v.a->v);
    drop(th, v);
    bool ok = !th->now->late.t && json_of(th, &r, &a->said);
    drop(th, r);
    return ok ? (Text){a->said.s->s, a->said.s->len} : (Text){NULL, 0};
}
static Value jsonata(Th *th, Value *v, bool decode) { // $expression, $data, $bindings
    Value data = NIL, texts = ARR(arr_new(th));
    Asking a = {.th = th, .names = v[2].a, .decode = decode};
    Bind *bind = take(th, sizeof *bind * (v[2].a->n + 1));
    bool ok = decode ? json_of(th, v + 1, &data) : (data = copy(v[1]), true);
    if (!ok) a.end = copy(data);
    if (ok) EACH(v[2].a, i, x) {
        Value k = key_at(v[2].a, i), name = STR(to_str(th, &k)), json = NIL;
        arr_push(th, texts.a, name);
        if (x->t == T_FN && !x->f->fn->native) { bind[i] = (Bind){{name.s->s, name.s->len}, {NULL, 0}, x->f->fn->nparams}; continue; }
        ok = json_of(th, x, &json);
        arr_push(th, texts.a, json);
        if (!ok) { a.end = copy(json); break; }
        bind[i] = (Bind){{name.s->s, name.s->len}, {json.s->s, json.s->len}, -1};
    }
    if (ok) jsonata_run((Text){v->s->s, v->s->len}, (Text){data.s->s, data.s->len}, bind, v[2].a->n, jsonata_call, &a);
    give(th, bind, sizeof *bind * (v[2].a->n + 1));
    drop(th, data); drop(th, texts);
    if (!ok || a.what == -3) { // the error of a function of ph, something that JSON cannot say, or the library
        Value e = co_late(th) ? th->err : !ok ? copy(a.end) : a.said.t == T_ARR ? copy(a.said) : error_new(th, "JsonataException", "%s", a.end.s->s);
        th->err = NIL;
        th->failed = true;
        set(th, &a.end, e);
    }
    drop(th, a.said);
    return a.end;
}
STD(jsonata) { return jsonata(th, v, true); }
STD(jsonata_json) { return jsonata(th, v, false); }

// ---- documents: HTML, XML, CSS selectors and XPath. The tree is in Rust, see stdlibx.rs: a node here is a thing that has the pointer it gave
typedef struct { int t; i64 i; Text s; void *n; } NodeArg; // t: 0 null, 1 bool, 2 int, 4 text, 5 a node
typedef struct { void *(*f)(void *, void *, const Text *, int, i64, Text); void *to; } Say;
void dom_new(Say say, bool html, const Text *text, Text label, Text url), dom_do(Say say, void *node, int how, Text name, const NodeArg *args, size_t n), dom_end(void *node);
typedef struct { Th *th; Value out; } Said;
static void node_end(Th *th, void *p) { dom_end(p); }
static void tokens_end(Th *th, void *p) {} // the node is in extra: it lives as long as they do
static void xpath_end(Th *th, void *p) {}
static Value node_get(Th *th, Value *v, Str *s), node_put(Th *th, Value *v, Str *s, Value *x), tokens_each(Th *th, void *p);
static Value node_new(Th *th, const char *name, void (*end)(Th *, void *), void *p, Value extra) { // a node, or what goes with it
    struct Stdx *x = stdx_of(th);
    Type **t = end == node_end ? &x->node : end == tokens_end ? &x->tokens : &x->xpath;
    if (!*t) { *t = thing_type(th, name, end, end == tokens_end ? tokens_each : NULL, NULL); (*t)->get = node_get; (*t)->put = node_put; }
    Value v = thing(th, *t, p);
    v.m->extra = extra;
    return v;
}
static void *dom_said(void *to, void *in, const Text *key, int kind, i64 i, Text t) { // one value, for the array in or for who asked
    Said *a = to;
    Th *th = a->th;
    Value v = kind == 1 ? BOOL(i) : kind == 2 ? INT(i) : kind == 3 ? (Value){.i = i, .t = T_FLT} : kind == 4 ? STR(str_new(th, t.s, t.len)) : kind == 5 ? node_new(th, "Node", node_end, (void *)i, NIL)
        : kind == 6 ? copy(MEM((Mem *)i)) : kind == 7 ? ARR(arr_make(th, (u32)i)) : kind == 9 ? (Value){.t = T_UNDEF} : NIL;
    if (kind == 8) {
        v = error_new(th, i > 0 ? "DOMException" : i ? "ValueError" : "Error", "%.*s", (int)t.len, t.s);
        if (i > 0) arr_put(th, v.a, "code", INT(i));
        th->failed = true;
    }
    if (!in) a->out = v;
    else if (!key) arr_push(th, in, v);
    else { Value k = STR(str_new(th, key->s, key->len)); i64 at; Str *s; key_norm(&k, &at, &s); set(th, arr_slot(th, in, at, s), v); drop(th, k); }
    return v.p;
}
static Text text_of(Value *v) { return v->t == T_STR ? (Text){v->s->s, v->s->len} : (Text){NULL, 0}; }
static Value dom_ask(Th *th, Value *of, int how, const char *name, int n, Value *v) { // how: 0 a field, 1 to write it, 2 a method
    Said a = {.th = th};
    size_t size = sizeof(NodeArg) * (size_t)n;
    NodeArg few[4], *arg = n > 4 ? take(th, size) : few;
    for (int i = 0; i < n; i++) {
        bool node = v[i].t == T_MEM && v[i].m->type->end == node_end;
        if (v[i].t > T_STR && !node) { if (n > 4) give(th, arg, size); RAISE("TypeError", "%s(): Argument #%d must be a node or a string, %s given", name, i + 1, v[i].t == T_MEM ? v[i].m->type->name : type_names[v[i].t]); }
        if (v[i].t == T_FLT) set(th, v + i, STR(to_str(th, v + i)));
        arg[i] = (NodeArg){node ? 5 : v[i].t == T_STR ? 4 : v[i].t == T_NULL ? 0 : v[i].t == T_BOOL ? 1 : 2, v[i].t == T_STR ? truth(v + i) : v[i].i, text_of(v + i), node ? THING(v[i]) : NULL};
    }
    dom_do((Say){dom_said, &a}, THING(*of), how, (Text){name, strlen(name)}, arg, (size_t)n);
    if (n > 4) give(th, arg, size);
    return a.out;
}
static Value node_get(Th *th, Value *v, Str *s) {
    void (*end)(Th *, void *) = v->m->type->end;
    if (end == xpath_end) return !strcmp(s->s, "document") ? copy(v->m->extra.a->v[0]) : (Value){.t = T_UNDEF};
    if (end == tokens_end) {
        if (!strcmp(s->s, "value")) return dom_ask(th, v, 0, "className", 0, NULL);
        if (strcmp(s->s, "length")) return (Value){.t = T_UNDEF};
        Value all = tokens_each(th, THING(*v)), n = INT(all.a->count);
        drop(th, all);
        return n;
    }
    if (!strcmp(s->s, "classList")) return node_new(th, "TokenList", tokens_end, THING(*v), copy(*v));
    Value r = dom_ask(th, v, 0, s->s, 0, NULL);
    if (th->failed) { th->failed = 0; set(th, &r, NIL); } // reading is never an error
    return r;
}
static Value node_put(Th *th, Value *v, Str *s, Value *x) {
    bool list = v->m->type->end == tokens_end;
    if (x->t > T_STR) RAISE("TypeError", "%s.%s must be of type string, %s given", v->m->type->name, s->s, x->t == T_MEM ? x->m->type->name : type_names[x->t]);
    Value t = x->t == T_NULL ? STR(str_new(th, "", 0)) : STR(to_str(th, x)), r = {.t = T_UNDEF};
    if (v->m->type->end == node_end || (list && !strcmp(s->s, "value"))) r = dom_ask(th, v, 1, list ? "className" : s->s, 1, &t);
    drop(th, t);
    if (r.t != T_UNDEF) return r;
    r = node_get(th, v, s);
    bool none = r.t == T_UNDEF;
    drop(th, r);
    RAISE("Error", none ? "%s has no field %s" : "%s.%s cannot be written", v->m->type->name, s->s);
}
static Value tokens_each(Th *th, void *p) { Said a = {.th = th}; dom_do((Say){dom_said, &a}, p, 2, (Text){"classList.all", 13}, NULL, 0); return a.out; }
#define NODE_CALLS(X) \
    X(hasChildNodes, "): bool") X(getRootNode, "): object") X(contains, ", ?object $other): bool") X(isSameNode, ", ?object $otherNode): bool") X(isEqualNode, ", ?object $otherNode): bool") X(cloneNode, ", bool $deep = false): object") \
    X(normalize, "): void") X(appendChild, ", object $node): object") X(insertBefore, ", object $node, ?object $child): object") X(replaceChild, ", object $node, object $child): object") X(removeChild, ", object $child): object") \
    X(append, ", mixed ...$nodes): void") X(prepend, ", mixed ...$nodes): void") X(replaceChildren, ", mixed ...$nodes): void") X(before, ", mixed ...$nodes): void") X(after, ", mixed ...$nodes): void") X(replaceWith, ", mixed ...$nodes): void") X(remove, "): void") \
    X(querySelector, ", string $selectors): ?object") X(querySelectorAll, ", string $selectors): array") X(matches, ", string $selectors): bool") X(closest, ", string $selectors): ?object") X(getElementById, ", string $elementId): ?object") \
    X(getElementsByTagName, ", string $qualifiedName): array") X(getElementsByTagNameNS, ", ?string $namespace, string $localName): array") X(getElementsByClassName, ", string $classNames): array") \
    X(hasAttributes, "): bool") X(getAttributeNames, "): array") X(getAttribute, ", string $qualifiedName): ?string") X(getAttributeNS, ", ?string $namespace, string $localName): ?string") X(getAttributeNode, ", string $qualifiedName): ?object") \
    X(getAttributeNodeNS, ", ?string $namespace, string $localName): ?object") X(hasAttribute, ", string $qualifiedName): bool") X(hasAttributeNS, ", ?string $namespace, string $localName): bool") X(removeAttribute, ", string $qualifiedName): void") \
    X(removeAttributeNS, ", ?string $namespace, string $localName): void") X(setAttribute, ", string $qualifiedName, string $value): void") X(setAttributeNS, ", ?string $namespace, string $qualifiedName, string $value): void") \
    X(toggleAttribute, ", string $qualifiedName, ?bool $force = null): bool") X(insertAdjacentElement, ", string $where, object $element): ?object") X(insertAdjacentText, ", string $where, string $data): void") X(insertAdjacentHTML, ", string $where, string $string): void") \
    X(rename, ", ?string $namespaceURI, string $qualifiedName): void") X(getNodePath, "): string") X(lookupNamespaceURI, ", ?string $prefix): ?string") X(lookupPrefix, ", ?string $namespace): ?string") \
    X(substringData, ", int $offset, int $count): string") X(appendData, ", string $data): void") X(insertData, ", int $offset, string $data): void") X(deleteData, ", int $offset, int $count): void") X(replaceData, ", int $offset, int $count, string $data): void") \
    X(splitText, ", int $offset): object") X(createElement, ", string $localName): object") X(createElementNS, ", ?string $namespace, string $qualifiedName): object") X(createTextNode, ", string $data): object") X(createCDATASection, ", string $data): object") \
    X(createComment, ", string $data): object") X(createDocumentFragment, "): object") X(createProcessingInstruction, ", string $target, string $data): object") X(importNode, ", object $node, bool $deep = false): object") \
    X(saveHtml, ", ?object $node = null): string") X(saveXml, ", ?object $node = null, int $options = 0): string")
#define TOKEN_CALLS(X) \
    X(contains, ", string $token): bool") X(add, ", string ...$tokens): void") X(remove, ", string ...$tokens): void") X(toggle, ", string $token, ?bool $force = null): bool") X(replace, ", string $token, string $newToken): bool")
#define X(name, sig) static Value d_##name(Th *th, int n, Value *v) { return dom_ask(th, v, 2, #name, n - 1, v + 1); }
NODE_CALLS(X)
#undef X
#define X(name, sig) static Value t_##name(Th *th, int n, Value *v) { return dom_ask(th, v, 2, "classList." #name, n - 1, v + 1); }
TOKEN_CALLS(X)
#undef X
static Value dom_make(Th *th, bool html, Value *text, Text label, Text url) {
    Said a = {.th = th};
    Text t;
    if (text) t = text_of(text);
    dom_new((Say){dom_said, &a}, html, text ? &t : NULL, label, url);
    return a.out;
}
static Value dom_empty(Th *th, bool html, Value *label) { Value d = dom_make(th, html, NULL, (Text){}, (Text){}), r = dom_ask(th, &d, 1, "charset", 1, label); if (th->failed) { drop(th, d); return r; } return d; }
STD(html_empty) { return dom_empty(th, true, v); }
STD(xml_empty) { return dom_empty(th, false, v + 1); }
STD(html_string) { return dom_make(th, true, v, text_of(v + 2), (Text){}); }
STD(xml_string) { return dom_make(th, false, v, text_of(v + 2), (Text){}); }
static Value dom_loaded(Th *th, PhJob *j) { // the file is here
    FileJob *f = (FileJob *)j;
    Value path = copy(f->hold.a->v[0]), label = copy(f->hold.a->v[1]);
    bool html = f->most == -2;
    Value text = file_over(th, j), r = text.t == T_STR ? dom_make(th, html, &text, text_of(&label), text_of(&path)) : (th->failed = true, error_new(th, "Exception", "Cannot open file '%s'", path.s->s));
    drop(th, text); drop(th, path); drop(th, label);
    return r;
}
static Value dom_file(Th *th, Value *v, bool html) { Value label = v[2].t == T_STR ? copy(v[2]) : STR(str_new(th, "", 0)), r = file_job(th, file_take, v, &label, (FileJob){.j.after = dom_loaded, .most = html ? -2 : -1, .flags = -1}); drop(th, label); return r; }
STD(html_file) { return dom_file(th, v, true); }
STD(xml_file) { return dom_file(th, v, false); }
static Value dom_save(Th *th, const char *how, Value *v) {
    Value none[2] = {}, t = dom_ask(th, v, 2, how, 2, none);
    if (th->failed) return t;
    Value r = file_job(th, file_give, v + 1, &t, (FileJob){});
    drop(th, t);
    return r;
}
STD(save_html) { return dom_save(th, "saveHtml", v); }
STD(save_xml) { return dom_save(th, "saveXml", v); }
STD(XPath) { // the namespaces it was told are lines, prefix=address
    if (v->m->type->end != node_end) RAISE("TypeError", "(): Argument #1 ($document) must be a node");
    Value own = ARR(arr_new(th));
    arr_push(th, own.a, copy(*v)); arr_push(th, own.a, STR(str_new(th, "", 0)));
    return node_new(th, "XPath", xpath_end, THING(*v), own);
}
STD(xpath_name) { Value *l = v->m->extra.a->v + 1; Str *s = str_new(th, l->s->s, l->s->len); s = str_puts(th, str_text(th, str_puts(th, str_text(th, s, v + 1), "="), v + 2), "\n"); set(th, l, STR(s)); return YES; }
static Value dom_path(Th *th, const char *how, Value *v) { Value a[2] = {v[1], v->m->extra.a->v[1]}; return dom_ask(th, v[2].t == T_MEM && v[2].m->type->end == node_end ? v + 2 : v, 2, how, 2, a); }
STD(xpath_quote) { // a text as XPath writes it: no quote can be inside its own quotes
    const char *s = v->s->s, *end = s + v->s->len;
    bool many = memchr(s, '\'', v->s->len) && memchr(s, '"', v->s->len), first = true;
    Str *o = str_new(th, many ? "concat(" : "", many ? 7 : 0);
    do {
        const char *a = memchr(s, '\'', (size_t)(end - s)), *b = memchr(s, '"', (size_t)(end - s)), *q = (a ? a : end) >= (b ? b : end) ? "'" : "\"", *to = *q == '"' ? b ? b : end : a ? a : end;
        o = str_puts(th, str_add(th, str_puts(th, str_puts(th, o, first ? "" : ","), q), s, (size_t)(to - s)), q);
        s = to; first = false;
    } while (s < end);
    return STR(many ? str_puts(th, o, ")") : o);
}
STD(xpath_query) { return dom_path(th, "query", v); }
STD(xpath_evaluate) { return dom_path(th, "evaluate", v); }

// ---- files that change: what notify sees, see stdlibx.rs. Its threads call watch_tell, and the coroutine that waits gets all there is

typedef struct { PhJob j; void *of; Text *paths, *skip; size_t npaths, nskip; Value hold; bool all, gone; double delay, poll; atomic_int told; char why[300]; } Watcher; // told: how many times, not seen here yet
void *watch_new(const Text *paths, size_t n, const Text *skip, size_t m, bool all, double delay, double poll, void (*tell)(void *), void *to, void (*wrong)(void *, Text)), watch_take(void *of, void (*each)(void *, Text, Text, Text), void *to), watch_end(void *of);
static void watch_tell(void *x) { Watcher *w = x; w->told++; ph_done(w->j.th, (PhTicket){0}, (PhValue){PH_JOB, .i = (i64)(intptr_t)w}); }
static void watch_wrong(void *x, Text t) { Watcher *w = x; snprintf(w->why, sizeof w->why, "%.*s", (int)t.len, t.s); }
static void watch_one(void *to, Text what, Text path, Text from) {
    Said *a = to;
    Arr *e = arr_new(a->th);
    arr_put(a->th, e, "type", STR(str_new(a->th, what.s, what.len)));
    arr_put(a->th, e, *what.s == 'e' ? "message" : "path", STR(str_new(a->th, path.s, path.len)));
    if (from.len) arr_put(a->th, e, "from", STR(str_new(a->th, from.s, from.len)));
    arr_push(a->th, a->out.a, ARR(e));
}
static Value watch_list(Th *th, Watcher *w) { Said a = {th, ARR(arr_new(th))}; watch_take(w->of, watch_one, &a); if (a.out.a->count) return a.out; drop(th, a.out); return (Value){.t = T_UNDEF}; }
static void watch_free(Th *th, void *x) {
    Watcher *w = x;
    if (w->of) watch_end(w->of);
    w->of = NULL; w->gone = true;
    if (!w->told) unmem(th, w);
}
static Value watch_told(Th *th, PhJob *j) {
    Watcher *w = (Watcher *)j;
    w->told--;
    if (w->gone && !w->told) unmem(th, w);
    else if (w->of && task_at(th, j->who)) return watch_list(th, w);
    return (Value){.t = T_UNDEF};
}
static void watch_open(PhJob *j) { Watcher *w = (Watcher *)j; w->of = watch_new(w->paths, w->npaths, w->skip, w->nskip, w->all, w->delay, w->poll, watch_tell, w, watch_wrong); }
static Value watch_opened(Th *th, PhJob *j) {
    Watcher *w = (Watcher *)j;
    unmem(th, w->paths);
    drop(th, w->hold);
    if (!w->of) { Value e = error_new(th, "Error", "watch(): %s", w->why); unmem(th, w); th->failed = true; return e; }
    j->after = watch_told;
    return thing(th, thing_type(th, "Watcher", watch_free, NULL, NULL), w);
}
STD(_watch) { // $paths, $ignore, $recursive, $delay, $poll
    Watcher *w = memset(mem(th, NULL, sizeof *w), 0, sizeof *w);
    u32 np = v[0].a->count, ns = v[1].a->count, k = 0;
    Text *t = mem(th, NULL, (np + ns + 1) * sizeof(Text));
    w->hold = ARR(arr_new(th));
    for (int i = 0; i < 2; i++) EACH(v[i].a, at, x) { Value s = STR(to_str(th, x)); arr_push(th, w->hold.a, s); t[k++] = text_of(&s); }
    w->j.work = watch_open; w->j.after = watch_opened;
    w->paths = t; w->npaths = np; w->skip = t + np; w->nskip = ns; w->all = v[2].i; w->delay = v[3].d; w->poll = v[4].d;
    return ph_job(th, &w->j);
}
STD(watch_next) {
    Watcher *w = THING(*v);
    if (!w->of) return NIL;
    if (task_at(th, w->j.who)) RAISE("Error", "(): somebody else is waiting already");
    Value l = watch_list(th, w);
    if (l.t != T_UNDEF) return l;
    w->j.who = ph_waits(th, v[1].t == T_FLT ? v[1].d : -1);
    return NIL;
}
STD(watch_close) {
    Watcher *w = THING(*v);
    if (w->of) { watch_end(w->of); w->of = NULL; ends(th, w->j.who, NIL); }
    return NIL;
}

// ---- C compiled here, by TinyCC. Its headers and the few functions it needs are inside of ph, so it is built to ask for its files here
static const char cc_own[] = { // \1, the name and a new line before each
#embed "tcc.txt"
, 0};
static thread_local struct { char *s; size_t n, at; } cc_files[64]; // TinyCC calls from the thread that asked
int cc_open(const char *name, int how, ...) {
    int i = 0;
    while (i < 64 && cc_files[i].s) i++;
    if (i == 64) return -1;
    char path[1024], *up;
    snprintf(path, sizeof path, "\1%s\n", name);
    while ((up = strstr(path, "/../"))) { char *b = up; while (b > path && *--b != '/') {} memmove(b, up + 3, strlen(up + 3) + 1); }
    size_t len;
    char *s = NULL;
    if (!strncmp(path, "\1/tcc/", 6)) {
        const char *at = strstr(cc_own, (path[5] = 1, path + 5));
        if (at) { at += strlen(path + 5); len = strcspn(at, "\1"); s = memcpy(malloc(len + 1), at, len); }
    } else s = file_read(name, &len);
#ifdef PH_AOT
    if (!s) s = disk_read(name, &len);
#endif
    if (!s) return -1;
    cc_files[i].s = s; cc_files[i].n = len; cc_files[i].at = 0;
    return i + 1000;
}
i64 cc_read(int d, void *to, unsigned n) {
    typeof(*cc_files) *f = cc_files + d - 1000;
    if (n > f->n - f->at) n = f->n - f->at;
    memcpy(to, f->s + f->at, n);
    f->at += n;
    return n;
}
long cc_seek(int d, long at, int from) { typeof(*cc_files) *f = cc_files + d - 1000; size_t to = at + (from == SEEK_SET ? 0 : from == SEEK_CUR ? f->at : f->n); return f->at = to > f->n ? f->n : to; }
int cc_close(int d) { free(cc_files[d - 1000].s); cc_files[d - 1000].s = NULL; return 0; }
static void cc_said(void *x, const char *m) { Said *d = x; if (d->out.t != T_STR) d->out = STR(str_new(d->th, "", 0)); else d->out.s = str_add(d->th, d->out.s, "\n", 1); d->out.s = str_add(d->th, d->out.s, m, strlen(m)); }
static void *cc_symbol(void *s, const char *name) { return tcc_get_symbol(s, name); }
STD(cc) { // what it makes stays, as a library that has been loaded
    Type *t = c_names(th, v);
    if (!t && v[0].t != T_STR) RAISE("TypeError", "cc(): expected C, or the name of a file of C taken with require");
    if (dry.on) return c_functions(th, NULL, NULL, NULL, t, t ? NULL : v[0].s);
    static const char *const more[] = {
#ifdef __x86_64__
        "libtcc1.c",
#else
        "lib-arm64.c",
#endif
#ifdef _WIN32
        "chkstk.S",
#elifdef __x86_64__
        "va_list.c",
#else
        "armflush.c",
#endif
        "stdatomic.c", "atomic.S", "builtin.c", "alloca.S"};
    Said d = {.th = th};
    TCCState *s = tcc_new();
    tcc_set_error_func(s, &d, cc_said);
    tcc_set_lib_path(s, "/tcc");
    bool ok = !tcc_set_output_type(s, TCC_OUTPUT_MEMORY) && !(t ? tcc_add_file(s, t->name) : tcc_compile_string(s, v[0].s->s));
    for (u32 i = 0; ok && i < sizeof more / sizeof *more; i++) { char f[32]; snprintf(f, sizeof f, "/tcc/lib/%s", more[i]); ok = !tcc_add_file(s, f); }
    ok = ok && !tcc_relocate(s);
    Value e = d.out.t == T_STR ? d.out : NIL;
    if (!ok) { tcc_delete(s); th->failed = true; Value r = error_new(th, "Error", "cc(): %s", e.t == T_STR ? e.s->s : "it does not compile"); drop(th, e); return r; }
    drop(th, e);
    return c_functions(th, NULL, s, cc_symbol, t, t ? NULL : v[0].s);
}

// ---- images: what to do is a list, that stdlibx.rs does on another thread when the result is asked for

typedef struct { Value plan, held; } Image; // held: the bytes that the plan points to
typedef struct { PhJob j; Value json, path, held; bool look; void *made; Th *th; Value out; } Drawing;
void *image_run(Text plan, Text path), image_made(void *made, void (*to)(void *, bool, Text, Text), void *x);
typedef struct { avifDecoder *d; u32 w, h; u8 turn; bool alpha; u8 deep; Text icc; } Avif; // for stdlibx.rs. turn: as in EXIF
const char *avif_open(Avif *a, const u8 *b, size_t len, u64 most) {
    if (!avifPeekCompatibleFileType(&(avifROData){b, len})) return "";
    avifDecoder *d = a->d = avifDecoderCreate();
    if (!d) return "no memory";
    d->ignoreExif = d->ignoreXMP = true;
    d->strictFlags = AVIF_STRICT_ALPHA_ISPE_REQUIRED; // as Chrome: many files are wrong in what does not matter
    if (most < d->imageSizeLimit) d->imageSizeLimit = most;
    avifResult r = avifDecoderSetIOMemory(d, b, len);
    if (!r) r = avifDecoderParse(d);
    if (r) return avifResultToString(r);
    avifImage *i = d->image;
    u32 q = i->transformFlags & AVIF_TRANSFORM_IROT ? (4 - i->irot.angle) % 4 : 0; // quarters, clockwise
    bool other = i->transformFlags & AVIF_TRANSFORM_IMIR;
    if (other && !i->imir.axis) q = (q + 2) % 4; // upside down is left to right, and half a turn
    a->w = i->width; a->h = i->height; a->alpha = d->alphaPresent; a->deep = i->depth;
    a->turn = other ? (u8[]){2, 5, 4, 7}[q] : (u8[]){1, 6, 3, 8}[q];
    a->icc = (Text){(char *)i->icc.data, i->icc.size};
    return NULL;
}
const char *avif_read(Avif *a, u8 *to) {
    avifResult r = avifDecoderNextImage(a->d);
    if (r) return avifResultToString(r);
    avifRGBImage o;
    avifRGBImageSetDefaults(&o, a->d->image);
    o.depth = 8; o.format = a->alpha ? AVIF_RGB_FORMAT_RGBA : AVIF_RGB_FORMAT_RGB; o.pixels = to; o.rowBytes = a->w * (a->alpha ? 4 : 3);
    return (r = avifImageYUVToRGB(a->d->image, &o)) ? avifResultToString(r) : NULL;
}
void avif_close(Avif *a) { if (a->d) avifDecoderDestroy(a->d); }
static void image_end(Th *th, void *x) { Image *m = x; drop(th, m->plan); drop(th, m->held); give(th, m, sizeof *m); }
static bool image_from(Th *th, Value *in, Arr *held, Value *plan) { // a path, ["bytes": …], ["create": …] or an image
    Value *b = in->t == T_ARR ? arr_get(in->a, "bytes") : NULL, *c = in->t == T_ARR ? arr_get(in->a, "create") : NULL;
    if (in->t == T_MEM && in->m->type->end == image_end) {
        Image *m = THING(*in);
        *plan = copy(m->plan);
        EACH(m->held.a, i, x) arr_push(th, held, copy(*x));
        return true;
    }
    if (in->t != T_STR && (!b || b->t != T_STR) && !c) return false;
    *plan = ARR(arr_new(th));
    if (in->t == T_STR) arr_put(th, plan->a, "file", copy(*in));
    else if (b) {
        Arr *a = arr_make(th, 2);
        arr_push(th, a, INT((i64)(intptr_t)b->s->s)); arr_push(th, a, INT(b->s->len));
        arr_push(th, held, copy(*b));
        arr_put(th, plan->a, "bytes", ARR(a));
    } else arr_put(th, plan->a, "create", copy(*c));
    arr_put(th, plan->a, "ops", ARR(arr_new(th)));
    return true;
}
#define NOT_IMAGE RAISE("TypeError", "(): an image is a path, [\"bytes\": …], [\"create\": …] or another image")
STD(image) {
    Value plan, held = ARR(arr_new(th));
    if (!image_from(th, v, held.a, &plan)) { drop(th, held); NOT_IMAGE; }
    arr_put(th, writable(th, &plan), "o", copy(v[1]));
    Image *m = take(th, sizeof *m);
    *m = (Image){plan, held};
    return thing(th, thing_type(th, "Image", image_end, NULL, NULL), m);
}
static Value image_op(Th *th, const char *name, int n, Value *v) {
    Image *m = THING(*v);
    Arr *op = arr_new(th);
    if (*name) arr_push(th, op, TXT(name, strlen(name)));
    for (int i = 1; i < n; i++) arr_push(th, op, copy(v[i]));
    Arr *p = writable(th, &m->plan);
    arr_push(th, writable(th, arr_get(p, "ops")), ARR(op));
    return copy(*v);
}
#define IMAGE(name) STD(image_##name) { return image_op(th, #name, n, v); }
IMAGE(resize) IMAGE(extract) IMAGE(extend) IMAGE(trim) IMAGE(rotate) IMAGE(flip) IMAGE(flop) IMAGE(blur) IMAGE(sharpen) IMAGE(greyscale) IMAGE(negate) IMAGE(gamma) IMAGE(linear) IMAGE(modulate) IMAGE(flatten) IMAGE(removeAlpha) IMAGE(ensureAlpha) IMAGE(jpeg) IMAGE(png) IMAGE(webp) IMAGE(avif) IMAGE(gif) IMAGE(tiff) IMAGE(raw)
#undef IMAGE
STD(image_toFormat) { return image_op(th, "", n, v); }
STD(image_composite) { // each: ["input": an image, …]
    Image *m = THING(*v);
    Value list = ARR(arr_new(th)), plan;
    EACH(v[1].a, i, x) {
        Value *in = x->t == T_ARR ? arr_get(x->a, "input") : NULL;
        if (!in || !image_from(th, in, writable(th, &m->held), &plan)) { drop(th, list); NOT_IMAGE; }
        Value one = copy(*x);
        arr_put(th, writable(th, &one), "input", plan);
        arr_push(th, list.a, one);
    }
    Value r = image_op(th, "composite", 2, (Value[]){*v, list});
    drop(th, list);
    return r;
}
static void image_work(PhJob *j) { Drawing *d = (Drawing *)j; d->made = image_run(text_of(&d->json), d->path.t == T_STR ? text_of(&d->path) : (Text){"", 0}); }
static void image_got(void *to, bool wrong, Text info, Text bytes) {
    Drawing *d = to;
    if (wrong) { d->out = error_new(d->th, "Error", "Image: %.*s", (int)info.len, info.s); d->th->failed = true; }
    else d->out = d->look || d->path.t == T_STR ? json_value(d->th, info) : STR(str_new(d->th, bytes.s, bytes.len));
}
static Value image_over(Th *th, PhJob *j) {
    Drawing *d = (Drawing *)j;
    image_made(d->made, image_got, d);
    Value out = d->out;
    drop(th, d->json); drop(th, d->path); drop(th, d->held);
    give(th, d, sizeof *d);
    return out;
}
static Value image_go(Th *th, Value *v, bool look, Value path) {
    Image *m = THING(*v);
    Value plan = copy(m->plan), json = NIL;
    if (look) arr_put(th, writable(th, &plan), "look", YES);
    bool ok = json_of(th, &plan, &json);
    drop(th, plan);
    if (!ok) { th->failed = true; return json; }
    Drawing *d = take(th, sizeof *d);
    *d = (Drawing){.j = {.work = image_work, .after = image_over}, .json = json, .path = copy(path), .held = copy(m->held), .look = look, .th = th};
    return ph_job(th, &d->j);
}
STD(image_toBuffer) { return image_go(th, v, false, NIL); }
STD(image_toFile) { return image_go(th, v, false, v[1]); }
STD(image_metadata) { return image_go(th, v, true, NIL); }
STD(image_clone) {
    Image *m = THING(*v), *c = take(th, sizeof *c);
    *c = (Image){copy(m->plan), copy(m->held)};
    return thing(th, v->m->type, c);
}

// ---- archives: libarchive reads and writes them, on another thread. What an archive has inside is an array, and ZipArchive in ph changes it: see the table at the end

typedef struct { char *name, *link, *b; i64 size, mtime; int mode, at; bool crypt; } Packed; // b: what is inside, if it was asked for
typedef struct { PhJob j; Value hold; const char *path, *from, *key, *old; Arr *want; Packed *all; u32 n, room; int format, filter; char why[400]; } Packing;
static bool pack_no(Packing *p, const char *what, const char *why) { snprintf(p->why, sizeof p->why, "%s: %s", what, why ? why : "it failed"); return false; }
static uv_file pack_fd(const char *path, int how) { uv_fs_t q; uv_file f = uv_fs_open(NULL, &q, path, how, 0666, NULL); uv_fs_req_cleanup(&q); return f; }
static void pack_shut(uv_file f) { uv_fs_t q; if (f >= 0) uv_fs_close(NULL, &q, f, NULL); }
static const char *pack_name(struct archive_entry *e) { const char *s = archive_entry_pathname_utf8(e); return s ? s : archive_entry_pathname(e); } // or as it is
static void pack_call(struct archive_entry *e, const char *s) { if (!archive_entry_update_pathname_utf8(e, s)) archive_entry_set_pathname(e, s); }
static struct archive *pack_open(Packing *p, const char *path, const char *key, uv_file *f) {
    struct archive *a = archive_read_new();
    archive_read_support_filter_all(a); archive_read_support_format_all(a);
    if (key) archive_read_add_passphrase(a, key);
    *f = pack_fd(path, UV_FS_O_RDONLY);
    if (*f < 0) pack_no(p, path, uv_strerror(*f));
    else if (archive_read_open_fd(a, *f, 1 << 16) == ARCHIVE_OK) return a;
    else pack_no(p, path, archive_error_string(a));
    archive_read_free(a); pack_shut(*f);
    return NULL;
}
static bool pack_out(Packing *p, struct archive *a, struct archive_entry *e, const char *name, const char *to) { // under to, whatever the name says
    struct archive *d = archive_write_disk_new();
    archive_write_disk_set_options(d, ARCHIVE_EXTRACT_TIME | ARCHIVE_EXTRACT_SECURE_NODOTDOT | ARCHIVE_EXTRACT_SECURE_SYMLINKS);
    char b[8192];
    const char *hard = archive_entry_hardlink_utf8(e);
    if (hard && snprintf(b, sizeof b, "%s/%s", to, hard) < (int)sizeof b) archive_entry_update_hardlink_utf8(e, b);
    bool ok = snprintf(b, sizeof b, "%s/%s", to, name + strspn(name, "/\\")) < (int)sizeof b;
    if (!ok) pack_no(p, name, "its name is too long");
    else {
        pack_call(e, b);
        int r = archive_read_extract2(a, e, d);
        if (r < ARCHIVE_WARN) ok = pack_no(p, name, archive_error_string(a) ? archive_error_string(a) : archive_error_string(d));
        else if (archive_write_finish_entry(d) < ARCHIVE_WARN) ok = pack_no(p, name, archive_error_string(d));
    }
    archive_write_free(d);
    return ok;
}
#ifdef _WIN32
#define NAMES_ARE_UTF8
#else // libarchive asks what the bytes of a name are to the locale, that here is of this thread
static void pack_locale(locale_t *was) { uselocale(*was); }
static locale_t pack_utf8(void) { static locale_t l; if (!l) l = newlocale(LC_CTYPE_MASK, "C.UTF-8", 0); if (!l) l = newlocale(LC_CTYPE_MASK, "en_US.UTF-8", 0); return l; }
#define NAMES_ARE_UTF8 [[gnu::cleanup(pack_locale)]] locale_t was = uselocale(pack_utf8())
#endif
static void pack_read(PhJob *j) { // want: none for the list, or which entries. from: where they go, or their content is given
    NAMES_ARE_UTF8;
    Packing *p = (Packing *)j;
    uv_file f;
    struct archive *a = pack_open(p, p->path, p->key, &f);
    if (!a) return;
    struct archive_entry *e;
    u32 left = p->want ? p->want->count : 1;
    int r = 0;
    for (int at = 0; left && (r = archive_read_next_header(a, &e)) >= ARCHIVE_WARN && r != ARCHIVE_EOF; at++) {
        const char *name = pack_name(e), *link = archive_entry_symlink_utf8(e);
        if (!name) name = "";
        if (p->want) { if (!arr_at(p->want, at, NULL)) continue; left--; if (p->from) { if (!pack_out(p, a, e, name, p->from)) break; continue; } }
        if (p->n == p->room) p->all = realloc(p->all, (p->room = p->room ? p->room * 2 : 64) * sizeof *p->all);
        Packed *x = p->all + p->n++;
        *x = (Packed){.name = strdup(name), .link = link ? strdup(link) : NULL, .size = archive_entry_size(e), .mtime = archive_entry_mtime(e), .mode = archive_entry_mode(e), .crypt = archive_entry_is_encrypted(e), .at = at};
        if (!p->want) continue;
        size_t room = x->size > 0 && x->size < 1 << 28 ? x->size + 1 : 1 << 16;
        la_ssize_t k;
        x->size = 0;
        x->b = malloc(room);
        while ((k = archive_read_data(a, x->b + x->size, room - x->size)) > 0) if ((size_t)(x->size += k) == room) x->b = realloc(x->b, room *= 2);
        if (k < 0) { pack_no(p, name, archive_error_string(a)); break; }
    }
    if (left && r < ARCHIVE_WARN) pack_no(p, p->path, archive_error_string(a));
    p->format = archive_format(a); p->filter = archive_filter_code(a, 0);
    archive_read_free(a); pack_shut(f);
}
static bool pack_put(Packing *p, struct archive *w, Arr *x, const char *s, size_t n) { // the data of one
    const char *name = arr_get(x, "name")->s->s;
    while (n) { la_ssize_t k = archive_write_data(w, s, n); if (k <= 0) return pack_no(p, name, archive_error_string(w)); s += k; n -= k; }
    return true;
}
static bool pack_one(Packing *p, struct archive *w, struct archive *a, Arr *x, int *at) {
    const char *name = arr_get(x, "name")->s->s;
    Value *old = arr_get(x, "at"), *data = arr_get(x, "data"), *file = arr_get(x, "file"), *how = arr_get(x, "method"), *k;
    struct archive_entry *e = NULL, *own = NULL;
    uv_file f = -1;
    uv_stat_t s = {.st_mode = 0100644};
    bool ok = true;
    int r;
    if (old) {
        for (; *at <= old->i; ++*at) if ((r = archive_read_next_header(a, &e)) < ARCHIVE_WARN || r == ARCHIVE_EOF) return pack_no(p, name, "it is not in the archive any more");
    } else {
        e = own = archive_entry_new();
        if (file) {
            uv_fs_t q;
            if ((f = pack_fd(file->s->s, UV_FS_O_RDONLY)) < 0 || uv_fs_fstat(NULL, &q, f, NULL) < 0) { ok = pack_no(p, file->s->s, uv_strerror(f < 0 ? f : UV_EIO)); goto end; }
            s = q.statbuf;
        } else if (data) s.st_size = data->s->len;
        else s.st_mode = 0040755;
        archive_entry_set_size(e, s.st_size);
        archive_entry_set_mtime(e, file ? s.st_mtim.tv_sec : time(NULL), 0);
        archive_entry_set_mode(e, s.st_mode);
    }
    pack_call(e, name);
    if ((k = arr_get(x, "mtime")) && k->t == T_INT) archive_entry_set_mtime(e, k->i, 0);
    if ((k = arr_get(x, "mode")) && k->t == T_INT) archive_entry_set_mode(e, k->i);
    if ((archive_format(w) & ARCHIVE_FORMAT_BASE_MASK) == ARCHIVE_FORMAT_ZIP) {
        i64 m = how && how->t == T_INT ? how->i : 8;
        r = m == 0 ? archive_write_zip_set_compression_store(w) : m == 12 ? archive_write_zip_set_compression_bzip2(w) : m == 14 ? archive_write_zip_set_compression_lzma(w) : m == 95 ? archive_write_zip_set_compression_xz(w)
            : m == 93 ? archive_write_zip_set_compression_zstd(w) : archive_write_zip_set_compression_deflate(w);
        if (r < ARCHIVE_WARN) { ok = pack_no(p, name, archive_error_string(w)); goto end; }
    }
    if (archive_write_header(w, e) < ARCHIVE_WARN) ok = pack_no(p, name, archive_error_string(w));
    else if (data) ok = pack_put(p, w, x, data->s->s, data->s->len);
    else if (old || file) {
        char *b = malloc(1 << 16);
        i64 n;
        uv_fs_t q;
        while (ok && (n = old ? archive_read_data(a, b, 1 << 16) : uv_fs_read(NULL, &q, f, &(uv_buf_t){.base = b, .len = 1 << 16}, 1, -1, NULL)) != 0)
            ok = n > 0 ? pack_put(p, w, x, b, n) : pack_no(p, name, old ? archive_error_string(a) : uv_strerror((int)n));
        free(b);
    }
end:
    if (own) archive_entry_free(own);
    pack_shut(f);
    return ok;
}
static void pack_write(PhJob *j) { // all of want, in that order: what was there in from, and what is new. It takes the place of path once it is complete
    NAMES_ARE_UTF8;
    Packing *p = (Packing *)j;
    uv_file f = -1, g = -1;
    struct archive *a = p->from ? pack_open(p, p->from, p->old, &f) : NULL, *w = archive_write_new();
    char tmp[4096];
    uv_fs_t q;
    int at = 0, r;
    if (p->from && !a) goto end;
    r = p->format ? archive_write_set_format(w, p->format) : archive_write_set_format_filter_by_ext_def(w, p->path, ".zip");
    if (r == ARCHIVE_OK && p->format) r = archive_write_add_filter(w, p->filter);
    if (r == ARCHIVE_OK && p->key) {
        archive_write_set_passphrase(w, p->key);
        if (archive_write_set_options(w, "zip:encryption=aes256") != ARCHIVE_OK) { pack_no(p, p->path, "only a zip can have a password"); goto end; }
    }
    if (r < ARCHIVE_WARN) { pack_no(p, p->path, archive_error_string(w)); goto end; }
    archive_write_set_options(w, "zip:hdrcharset=UTF-8"); archive_write_set_bytes_in_last_block(w, 1);
    if (snprintf(tmp, sizeof tmp, "%s.%d.tmp", p->path, (int)uv_os_getpid()) >= (int)sizeof tmp || (g = pack_fd(tmp, UV_FS_O_WRONLY | UV_FS_O_CREAT | UV_FS_O_TRUNC)) < 0) { pack_no(p, p->path, uv_strerror(g)); goto end; }
    bool ok = archive_write_open_fd(w, g) == ARCHIVE_OK || pack_no(p, p->path, archive_error_string(w));
    for (u32 i = 0; ok && i < p->want->n; i++) if (p->want->v[i].t == T_ARR) ok = pack_one(p, w, a, p->want->v[i].a, &at);
    if (ok && archive_write_close(w) < ARCHIVE_WARN) ok = pack_no(p, p->path, archive_error_string(w));
    pack_shut(g);
    if (a) { archive_read_free(a); a = NULL; pack_shut(f); }
    r = ok ? uv_fs_rename(NULL, &q, tmp, p->path, NULL) : 0;
    if (r < 0) ok = pack_no(p, p->path, uv_strerror(r));
    if (!ok) uv_fs_unlink(NULL, &q, tmp, NULL);
end:
    archive_write_free(w);
    if (a) { archive_read_free(a); pack_shut(f); }
}
static Value pack_over(Th *th, PhJob *j) { // the list, the contents, true, or why not
    Packing *p = (Packing *)j;
    Value out = YES;
    if (j->work == pack_read && !p->from) {
        out = ARR(arr_new(th));
        for (u32 i = 0; i < p->n; i++) {
            Packed *x = p->all + i;
            if (p->want) arr_slot(th, out.a, x->at, NULL)[0] = TXT(x->b ? x->b : "", x->b ? x->size : 0);
            else {
                Arr *e = arr_new(th);
                arr_put(th, e, "name", TXT(x->name, strlen(x->name))); arr_put(th, e, "at", INT(x->at)); arr_put(th, e, "size", INT(x->size)); arr_put(th, e, "mtime", INT(x->mtime)); arr_put(th, e, "mode", INT(x->mode));
                if (x->link) arr_put(th, e, "link", TXT(x->link, strlen(x->link)));
                if (x->crypt) arr_put(th, e, "encrypted", YES);
                arr_push(th, out.a, ARR(e));
            }
            free(x->name); free(x->link); free(x->b);
        }
        free(p->all);
        if (!p->want) { Arr *a = arr_new(th); arr_put(th, a, "list", out); arr_put(th, a, "format", INT(p->format)); arr_put(th, a, "filter", INT(p->filter)); out = ARR(a); }
    }
    if (*p->why) { drop(th, out); out = TXT(p->why, strlen(p->why)); }
    drop(th, p->hold);
    give(th, p, sizeof *p);
    return out;
}
static Value pack_job(Th *th, void (*work)(PhJob *), int n, Value *v, Packing how) {
    Packing *p = take(th, sizeof *p);
    *p = how;
    p->j.work = work; p->j.after = pack_over;
    p->hold = ARR(arr_new(th));
    for (int i = 0; i < n; i++) arr_push(th, p->hold.a, copy(v[i]));
    return ph_job(th, &p->j);
}
#define ASTEXT(x) ((x).t == T_STR ? (x).s->s : NULL)
STD(_pack_read) { return pack_job(th, pack_read, n, v, (Packing){.path = v->s->s, .key = ASTEXT(v[1]), .want = v[2].t == T_ARR ? v[2].a : NULL, .from = ASTEXT(v[3])}); } // $path, $password, $want, $to
STD(_pack_write) { // $path, $password, $list, $from, $old password, $format, $filter
    return pack_job(th, pack_write, n, v, (Packing){.path = v->s->s, .key = ASTEXT(v[1]), .want = v[2].a, .from = ASTEXT(v[3]), .old = ASTEXT(v[4]), .format = (int)v[5].i, .filter = (int)v[6].i});
}

// ---- mail, as arrays: see stdlibx.rs

typedef void Mailed(void *, Text, const Text *, size_t);
void mail_parse(Text t, Mailed *to, void *x), mail_build(Text j, const Text *data, size_t n, Mailed *to, void *x), mail_words(Text t, bool write, Mailed *to, void *x);
static void mail_text(void *to, Text t, const Text *data, size_t n) { Said *a = to; a->out = STR(str_new(a->th, t.s, t.len)); }
static void mail_read(void *to, Text t, const Text *data, size_t n) {
    Said *a = to;
    a->out = json_value(a->th, t);
    for (size_t i = 0; i < n; i++) arr_put(a->th, writable(a->th, arr_at(writable(a->th, arr_get(a->out.a, "attachments")), i, NULL)), "data", STR(str_new(a->th, data[i].s, data[i].len)));
}
STD(mail_parse) { Said a = {th, NO}; mail_parse(text_of(v), mail_read, &a); return a.out; }
STD(mb_decode_mimeheader) { Said a = {th, NO}; mail_words(text_of(v), false, mail_text, &a); return a.out; }
STD(mb_encode_mimeheader) { Said a = {th, NO}; mail_words(text_of(v), true, mail_text, &a); return a.out; }
STD(_mail_build) { // the message, and what is in each attachment
    Said a = {th, NO};
    Value json = NIL;
    if (!json_of(th, v, &json)) { th->failed = true; return json; }
    Text *data = take(th, (v[1].a->count + 1) * sizeof *data);
    u32 k = 0, room = v[1].a->count + 1;
    EACH(v[1].a, i, x) data[k++] = text_of(x);
    mail_build(text_of(&json), data, k, mail_text, &a);
    give(th, data, room * sizeof *data);
    drop(th, json);
    return a.out;
}

// ---- texts in other compressions: bzip2, Zstandard, Brotli

static Value packed_text(Th *th, char *b, size_t n, bool ok) { Value r = ok ? TXT(b, n) : NO; free(b); return r; }
#define UNPACK(name, open, step, more, over, close) STD(name) { /* step: takes from in, and puts at most sizeof b in b */ \
    const u8 *in = (u8 *)v->s->s; size_t left = v->s->len; u8 b[1 << 14]; size_t got; Str *s = str_new(th, "", 0); \
    open; \
    do { got = 0; step; s = str_add(th, s, (char *)b, got); } while (more); \
    bool ok = over; close; \
    if (ok) return STR(s); \
    drop(th, STR(s)); return io_wrong(th, 0, #name "(): data error"); }
STD(bzcompress) {
    unsigned size = v->s->len + v->s->len / 100 + 601;
    char *b = malloc(size);
    int e = BZ2_bzBuffToBuffCompress(b, &size, v->s->s, v->s->len, (int)v[1].i, 0, (int)v[2].i);
    if (!e) return packed_text(th, b, size, true);
    free(b);
    return INT(e);
}
UNPACK(bzdecompress, bz_stream z = {0}; z.next_in = (char *)in; z.avail_in = (u32)left; int e = BZ2_bzDecompressInit(&z, 0, 0), z.next_out = (char *)b; z.avail_out = sizeof b; if (!e) e = BZ2_bzDecompress(&z); got = sizeof b - z.avail_out,
    e == BZ_OK && (z.avail_in || !z.avail_out), e == BZ_STREAM_END, BZ2_bzDecompressEnd(&z))
STD(zstd_compress) { size_t size = ZSTD_compressBound(v->s->len); char *b = malloc(size); size = ZSTD_compress(b, size, v->s->s, v->s->len, (int)v[1].i); return packed_text(th, b, size, !ZSTD_isError(size)); }
UNPACK(zstd_uncompress, ZSTD_DStream *z = ZSTD_createDStream(); ZSTD_inBuffer i = {0}; i.src = in; i.size = left; size_t e, ZSTD_outBuffer o = {0}; o.dst = b; o.size = sizeof b; e = ZSTD_decompressStream(z, &o, &i); got = o.pos,
    !ZSTD_isError(e) && (i.pos < i.size || got == sizeof b), !e, ZSTD_freeDStream(z))
STD(brotli_compress) {
    size_t size = BrotliEncoderMaxCompressedSize(v->s->len);
    u8 *b = malloc(size);
    bool ok = BrotliEncoderCompress((int)v[1].i, BROTLI_DEFAULT_WINDOW, (BrotliEncoderMode)v[2].i, v->s->len, (u8 *)v->s->s, &size, b);
    return packed_text(th, (char *)b, size, ok);
}
UNPACK(brotli_uncompress, BrotliDecoderState *z = BrotliDecoderCreateInstance(NULL, NULL, NULL); BrotliDecoderResult e, u8 *o = b; size_t room = sizeof b; e = BrotliDecoderDecompressStream(z, &left, &in, &room, &o, NULL); got = sizeof b - room,
    e == BROTLI_DECODER_RESULT_NEEDS_MORE_OUTPUT, e == BROTLI_DECODER_RESULT_SUCCESS && !left, BrotliDecoderDestroyInstance(z))
STD(xzencode) { size_t size = 0, most = lzma_stream_buffer_bound(v->s->len); u8 *b = malloc(most); bool ok = !lzma_easy_buffer_encode((u32)v[1].i, LZMA_CHECK_CRC64, NULL, (u8 *)v->s->s, v->s->len, b, &size, most); return packed_text(th, (char *)b, size, ok); }
UNPACK(xzdecode, lzma_stream z = LZMA_STREAM_INIT; z.next_in = in; z.avail_in = left; lzma_ret e = lzma_auto_decoder(&z, UINT64_MAX, 0), z.next_out = b; z.avail_out = sizeof b; if (!e) e = lzma_code(&z, LZMA_FINISH); got = sizeof b - z.avail_out,
    e == LZMA_OK, e == LZMA_STREAM_END, lzma_end(&z))

// ---- processes

typedef struct { uv_process_t h; Th *th; bool over; i64 code; int sig; PhTicket who; u32 left; Value command; } Proc;
static void proc_free(Proc *p) { if (--p->left) return; drop(p->th, p->command); give(p->th, p, sizeof *p); }
static void proc_closed(uv_handle_t *h) { proc_free((Proc *)h); }
static void proc_end(Th *th, void *x) { Proc *p = x; if (p->left > 1) uv_close((uv_handle_t *)&p->h, proc_closed); proc_free(p); }
static void uv_exited(uv_process_t *h, i64 code, int sig) { Proc *p = (Proc *)h; p->over = true; p->code = sig ? -1 : code; p->sig = sig; ends(p->th, p->who, INT(p->code)); }
STD(_spawn) { // $command, what it gets as 0, 1, 2...: "r" or "w" for a pipe, a stream, or null. $cwd, $env. Gives the process and our side of the pipes
    struct Stdx *x = stdx_of(th);
    Stream *mine[16] = {0};
    uv_stdio_container_t io[16] = {0};
    char *arg[260], *env[1000], *line = NULL;
    int lent[16], nlent = 0;
    u32 k = 0, m = 0;
    int count = 0;
    Value held = ARR(arr_new(th));
    #define AS_TEXT(x) ({ Value t_ = STR(to_str(th, x)); arr_push(th, held.a, t_); t_.s->s; })
    finish(th);
    uv_process_options_t o = {.exit_cb = uv_exited, .args = arg, .stdio = io, .flags = UV_PROCESS_WINDOWS_HIDE, .cwd = v[2].t == T_STR ? v[2].s->s : NULL};
    if (v[0].t == T_ARR) EACH(v[0].a, i, a) { if (k < 255) arg[k++] = AS_TEXT(a); }
    else {
        size_t n = strlen(AS_TEXT(v)) + 3;
        line = malloc(n);
#ifdef _WIN32
        snprintf(line, n, "\"%s\"", AS_TEXT(v));
        arg[k++] = "cmd.exe"; arg[k++] = "/s"; arg[k++] = "/c";
        o.flags |= UV_PROCESS_WINDOWS_VERBATIM_ARGUMENTS;
#else
        strcpy(line, AS_TEXT(v));
        arg[k++] = "/bin/sh"; arg[k++] = "-c";
#endif
        arg[k++] = line;
    }
    arg[k] = NULL;
    o.file = arg[0];
    if (v[3].t == T_ARR) { EACH(v[3].a, i, e) { Value name = key_at(v[3].a, i); Str *s = to_str(th, &name); s = str_add(th, s, "=", 1); s = str_text(th, s, e); arr_push(th, held.a, STR(s)); if (m < 999) env[m++] = s->s; } env[m] = NULL; o.env = env; }
    EACH(v[1].a, i, a) {
        Value at = key_at(v[1].a, i), wrong;
        if (at.t != T_INT || at.i < 0 || at.i > 15) continue;
        if (at.i >= count) count = (int)at.i + 1;
        Stream *s = a->t == T_NULL || a->t == T_STR ? NULL : stream_of(th, a, &wrong, false);
        if (s && s->kind == S_UV && s->h.type == UV_TCP) { th->failed = true; wrong = error_new(th, "TypeError", "proc_open(): a connection cannot go to another process, only a socket that listens"); }
        if (th->failed) { for (u32 j = 0; j < 16; j++) if (mine[j]) stream_end(th, mine[j]); drop(th, held); free(line); return wrong; }
        if (a->t == T_STR) {
            s = mine[at.i] = stream_uv(th, UV_NAMED_PIPE);
            bool in = a->s->s[0] == 'r';
            s->read = !in; s->write = in;
            io[at.i] = (uv_stdio_container_t){.flags = UV_CREATE_PIPE | (in ? UV_READABLE_PIPE : UV_WRITABLE_PIPE), .data.stream = &s->s};
        } else if (s && s->fd >= 0) io[at.i] = (uv_stdio_container_t){.flags = UV_INHERIT_FD, .data.fd = s->fd};
        else if (s && s->kind == S_DOOR) { lent[nlent++] = sock_lend(s->door->fd); io[at.i] = (uv_stdio_container_t){.flags = UV_INHERIT_FD, .data.fd = lent[nlent - 1]}; }
        else if (s && s->kind == S_UV) io[at.i] = (uv_stdio_container_t){.flags = UV_INHERIT_STREAM, .data.stream = &s->s};
    }
    o.stdio_count = count;
    Proc *p = take(th, sizeof *p);
    *p = (Proc){.th = th, .left = 2, .command = v[0].t == T_ARR ? copy(arr_at(v[0].a, 0, NULL) ? *arr_at(v[0].a, 0, NULL) : NIL) : copy(v[0])};
    int e = uv_spawn(uv(th), &p->h, &o);
    for (int i = 0; i < nlent; i++) { sock_back(lent[i]); FS(close(NULL, &r, lent[i], NULL)); }
    drop(th, held);
    free(line);
    if (!x->proc) x->proc = thing_type(th, "Process", proc_end, NULL, NULL);
    Value process = thing(th, x->proc, p);
    Arr *pipes = arr_new(th), *r = arr_new(th);
    for (u32 i = 0; i < 16; i++) if (mine[i]) { Value s = stream_value(th, mine[i]); if (e) drop(th, s); else set(th, arr_slot(th, pipes, i, NULL), s); }
    if (e) { drop(th, process); drop(th, ARR(pipes)); drop(th, ARR(r)); return uv_wrong(th, e); }
    arr_push(th, r, process); arr_push(th, r, ARR(pipes));
    return ARR(r);
    #undef AS_TEXT
}
#define PROC(p) struct Stdx *x = stdx_of(th); if (v->t != T_MEM || !x->proc || v->m->type != x->proc) RAISE("TypeError", "(): Argument #1 ($process) must be an open process resource"); Proc *p = THING(*v)
STD(proc_close) { PROC(p); if (p->over) return INT(p->code); p->who = ph_waits(th, -1); return NIL; }
STD(proc_terminate) { PROC(p); return BOOL(!p->over && !uv_process_kill(&p->h, (int)v[1].i)); }
STD(proc_get_status) {
    PROC(p);
    Arr *a = arr_new(th);
    arr_put(th, a, "command", copy(p->command)); arr_put(th, a, "pid", INT(p->h.pid)); arr_put(th, a, "running", BOOL(!p->over)); arr_put(th, a, "signaled", BOOL(p->sig != 0));
    arr_put(th, a, "stopped", BOOL(0)); arr_put(th, a, "exitcode", INT(p->over ? p->code : -1)); arr_put(th, a, "termsig", INT(p->sig)); arr_put(th, a, "stopsig", INT(0));
    return ARR(a);
}

STD(escapeshellarg) {
#ifdef _WIN32
    const char *q = "\"", *in = NULL, *out = " "; // cmd cannot have these inside
#else
    const char *q = "'", *in = "'", *out = "'\\''";
#endif
    Str *s = str_new(th, q, 1);
    for (u32 i = 0; i < v->s->len; i++) { bool bad = in ? v->s->s[i] == *in : !!strchr("\"%!", v->s->s[i]); s = str_add(th, s, bad ? out : v->s->s + i, bad ? strlen(out) : 1); }
    return STR(str_add(th, s, q, 1));
}

// ------------------------------------------------------------------------------- the network: curl, as in PHP, and zlib

// All the transfers of a VM are in one group of curl, in the loop of libuv: who does curl_exec waits, the others go on, and connections are kept for the next ones.
// curl never runs ph code: what it brings for a function or a file of the program is a list, that curl_exec empties from the coroutine that called it. If that one is
// slow the transfer stops until it has room. So these functions can wait, throw, and use anything.
// There are two of them: the second is curl-impersonate, whose connections are those of a browser, see curl_impersonate_init(). It is the same interface, with other names in the program.
// The options are an array, set again at each run: a copy of the handle is a copy of it, a reset empties it. Their names and types come from curl itself.

#define CURL_ALL(X) X(easy_init) X(easy_cleanup) X(easy_reset) X(easy_setopt) X(easy_getinfo) X(easy_pause) X(easy_option_by_id) X(slist_append) X(slist_free_all) X(free) \
    X(mime_init) X(mime_free) X(mime_addpart) X(mime_name) X(mime_data) X(mime_filedata) X(mime_type) X(mime_filename) X(multi_init) X(multi_cleanup) X(multi_add_handle) \
    X(multi_remove_handle) X(multi_setopt) X(multi_socket_action) X(multi_info_read) X(multi_assign) X(multi_get_handles)
#define MEMBER(f) typeof(curl_##f) *f;
#define SECOND(f) extern typeof(curl_##f) ci_curl_##f;
#define OF_CURL(f) curl_##f,
#define OF_SECOND(f) ci_curl_##f,
struct CurlLib { CURL_ALL(MEMBER) };
CURL_ALL(SECOND)
extern CURLcode ci_curl_easy_impersonate(CURL *h, const char *as, int headers);
extern const struct curl_easyoption *ci_curl_easy_option_by_name(const char *name);
static const struct CurlLib curl_libs[] = {{CURL_ALL(OF_CURL)}, {CURL_ALL(OF_SECOND)}};
#ifdef _WIN32 // its archive comes from another compiler: these are the few things that it wants from there
int _fltused; void *ms_info[2] __asm__("??_7type_info@@6B@"); void (*ms_raise)(const void *) __asm__("?_Raise_handler@std@@3P6AXAEBVexception@stdext@@@ZEA");
void ms_delete(void *p, size_t n) __asm__("??3@YAXPEAX_K@Z"); void ms_delete(void *p, size_t n) { free(p); }
_Noreturn void ms_range(const char *what) __asm__("?_Xout_of_range@std@@YAXPEBD@Z"); void ms_range(const char *what) { abort(); }
_Noreturn void __std_terminate(void) { abort(); }
const void *__std_find_trivial_1(const u8 *p, const u8 *end, u8 x) { while (p < end && *p != x) p++; return p; }
const void *__std_find_trivial_2(const u16 *p, const u16 *end, u16 x) { while (p < end && *p != x) p++; return p; }
void __std_reverse_trivially_swappable_1(u8 *p, u8 *end) { while (p < end) { u8 x = *p; *p++ = *--end; *end = x; } }
void *RtlSetVolatileMemory(void *to, int x, size_t n) { for (volatile u8 *p = to; n--;) *p++ = (u8)x; return to; }
u64 __security_cookie = 0x2b992ddfa232;
[[gnu::constructor]] static void ms_cookie(void) { __security_cookie ^= (__builtin_ia32_rdtsc() * 0x9e3779b97f4a7c15 ^ (u64)&__security_cookie) >> 16; }
[[gnu::naked]] void __security_check_cookie(u64 x) { __asm__("cmpq __security_cookie(%rip), %rcx\n jne 1f\n ret\n1: ud2"); } // nobody expects it to change a register
#endif

enum { BODY, HEAD, UPLOAD, PROGRESS, MANY = 1 << 20 }; // what curl brings. MANY: how much waits for the program
enum { TO_OUTPUT, TO_TEXT, TO_FILE, TO_FUNCTION };
typedef struct Curl {
    CURL *h; Th *th; Curls *in;
    char as[24]; bool plain;                 // as: the browser, for the second curl. plain: without its headers
    Value opt, list, heads, self;            // opt: by number. list: of [what, data], for the program. heads: the lines, of who wants them. self: of a transfer without a handle in ph
    struct curl_slist **lists; u32 nlists; curl_mime *form;
    Str *body, *up; Value asked;             // body: what came, with CURLOPT_RETURNTRANSFER. up: the piece to send, up to sent. asked: what the program is looking at
    size_t held, sent; int to, pause, code;  // code: how it ended
    bool on, wait, sent_all, quiet, again;   // on: curl has it. wait: who is there. quiet: errors of HTTP are not errors. again: see curl_died()
    PhTicket who; const char *what; i64 at, most; int flags; // of a transfer without a handle: see url_get()
    char error[CURL_ERROR_SIZE];
} Curl;
typedef struct Watch { uv_poll_t h; void *of; curl_socket_t s; struct Watch *next; } Watch; // of: a Curls, or the Th for DNS

static Value *curl_opt(Curl *c, i64 id) { Value *x = arr_at(c->opt.a, id, NULL); return x && x->t != T_NULL ? x : NULL; }
static void curl_clean(Curl *c) { // what the options point to
    for (u32 i = 0; i < c->nlists; i++) c->in->l->slist_free_all(c->lists[i]);
    unmem(c->th, c->lists); c->lists = NULL; c->nlists = 0;
    c->in->l->mime_free(c->form); c->form = NULL;
}
static bool curl_give(Curl *c, Value *r) { // the next thing for the program, or null at the end. False: there is nothing yet
    Th *th = c->th;
    if (c->list.t != T_ARR || !c->list.a->n) { *r = NIL; return !c->on; }
    set(th, &c->asked, copy(*val_at(c->list.a, 0)));
    Arr *rest = arr_new(th);
    EACH(c->list.a, i, x) if (i) arr_push(th, rest, copy(*x));
    set(th, &c->list, ARR(rest));
    i64 kind = val_at(c->asked.a, 0)->i;
    Value *data = val_at(c->asked.a, 1), *f = curl_opt(c, (int[]){CURLOPT_WRITEFUNCTION, CURLOPT_HEADERFUNCTION, CURLOPT_READFUNCTION, CURLOPT_XFERINFOFUNCTION}[kind]);
    if (kind == PROGRESS && !f) f = curl_opt(c, CURLOPT_PROGRESSFUNCTION);
    if (kind == BODY && c->to != TO_FUNCTION) f = NULL;
    Value *to = kind == PROGRESS || (kind == BODY && c->to != TO_FILE) ? NULL : curl_opt(c, (int[]){CURLOPT_WRITEDATA, CURLOPT_HEADERDATA, CURLOPT_READDATA}[kind]);
    if (data->t == T_STR) c->held -= data->s->len;
    *r = ARR(arr_new(th));
    arr_push(th, r->a, f ? copy(*f) : NIL); arr_push(th, r->a, to ? copy(*to) : NIL); arr_push(th, r->a, copy(*data));
    return true;
}
static void curl_wake(Curl *c) { Value r; if (c->wait && curl_give(c, &r)) { c->wait = false; ends(c->th, c->who, r); } }
static void curl_bring(Curl *c, int kind, Value data) {
    if (data.t == T_STR) c->held += data.s->len;
    Arr *a = arr_new(c->th);
    arr_push(c->th, a, INT(kind)); arr_push(c->th, a, data);
    arr_push(c->th, writable(c->th, &c->list), ARR(a));
    curl_wake(c);
}
static size_t curl_body(char *p, size_t one, size_t n, void *x) {
    Curl *c = x;
    n *= one;
    if (c->to == TO_TEXT) { c->body = str_add(c->th, c->body, p, n); return n; }
    if (c->held > MANY) { c->pause |= CURLPAUSE_RECV; return CURL_WRITEFUNC_PAUSE; }
    curl_bring(c, BODY, STR(str_new(c->th, p, n)));
    return n;
}
static size_t curl_head(char *p, size_t one, size_t n, void *x) {
    Curl *c = x;
    n *= one;
    if (c->heads.t == T_ARR) { size_t m = n; while (m && (p[m - 1] == '\n' || p[m - 1] == '\r')) m--; if (m) arr_push(c->th, c->heads.a, STR(str_new(c->th, p, m))); }
    else if (curl_opt(c, CURLOPT_HEADERFUNCTION) || curl_opt(c, CURLOPT_HEADERDATA)) curl_bring(c, HEAD, STR(str_new(c->th, p, n)));
    return n;
}
static size_t curl_up(char *p, size_t one, size_t n, void *x) {
    Curl *c = x;
    n *= one;
    if (c->up && c->sent < c->up->len) {
        if (n > c->up->len - c->sent) n = c->up->len - c->sent;
        memcpy(p, c->up->s + c->sent, n);
        c->sent += n;
        return n;
    }
    if (c->sent_all) return 0;
    c->pause |= CURLPAUSE_SEND;
    curl_bring(c, UPLOAD, INT((i64)n));
    return CURL_READFUNC_PAUSE;
}
static int curl_progress(void *x, curl_off_t a, curl_off_t b, curl_off_t d, curl_off_t e) {
    Curl *c = x;
    if (c->list.t == T_ARR) EACH(c->list.a, i, one) if (val_at(one->a, 0)->i == PROGRESS) return 0; // it has not seen the last one yet
    Arr *n = arr_new(c->th);
    arr_push(c->th, n, INT(a)); arr_push(c->th, n, INT(b)); arr_push(c->th, n, INT(d)); arr_push(c->th, n, INT(e));
    curl_bring(c, PROGRESS, ARR(n));
    return 0;
}
static int curl_said(CURL *h, curl_infotype kind, char *p, size_t n, void *x) { // for CURLINFO_HEADER_OUT
    Curl *c = x;
    if (kind == CURLINFO_HEADER_OUT) set(c->th, arr_slot(c->th, writable(c->th, &c->opt), -CURLINFO_HEADER_OUT, NULL), STR(str_new(c->th, p, n)));
    return 0;
}

static Value url_over(Th *th, Curl *c);
static void curl_stop(Curl *c, int code) {
    if (!c->on) return;
    c->on = false; c->code = code;
    c->in->l->multi_remove_handle(c->in->m, c->h);
}
static bool curl_died(Curl *c) { // the server had closed the connections that we kept: curl tries five of them and gives up. Once more, with a new one
    long fresh = 1, code = 1;
    c->in->l->easy_getinfo(c->h, CURLINFO_NUM_CONNECTS, &fresh); c->in->l->easy_getinfo(c->h, CURLINFO_RESPONSE_CODE, &code);
    return !c->again && !fresh && !code && !c->heads.a->n && (c->code == CURLE_SEND_ERROR || c->code == CURLE_RECV_ERROR || c->code == CURLE_GOT_NOTHING);
}
static void curl_look(Curls *g) { // who has ended
    Th *th = g->th;
    CURLMsg *m;
    while ((m = g->l->multi_info_read(g->m, &(int){0}))) {
        if (m->msg != CURLMSG_DONE) continue;
        Curl *c;
        int code = m->data.result;
        g->l->easy_getinfo(m->easy_handle, CURLINFO_PRIVATE, &c);
        curl_stop(c, code);
        if (!c->what) { curl_wake(c); continue; }
        if (curl_died(c)) { c->in->l->easy_setopt(c->h, CURLOPT_FRESH_CONNECT, 1L); c->again = c->on = true; g->l->multi_add_handle(g->m, c->h); continue; }
        PhTicket who = c->who;
        Value self = c->self, r = url_over(th, c);
        c->self = NIL;
        drop(th, self);
        ends(th, who, r);
    }
}
static void curl_ready(uv_poll_t *h, int e, int events) {
    Watch *w = (Watch *)h;
    Curls *g = w->of;
    g->l->multi_socket_action(g->m, w->s, e < 0 ? CURL_CSELECT_ERR : (events & UV_READABLE ? CURL_CSELECT_IN : 0) | (events & UV_WRITABLE ? CURL_CSELECT_OUT : 0), &(int){0});
    curl_look(g);
}
static void curl_late(uv_timer_t *t) { Curls *g = t->data; g->l->multi_socket_action(g->m, CURL_SOCKET_TIMEOUT, 0, &(int){0}); curl_look(g); }
static void curl_gone(uv_handle_t *h) { free(h); }
static int curl_watch(CURL *h, curl_socket_t s, int what, void *of, void *x) {
    Watch *w = x;
    Curls *g = of;
    if (what == CURL_POLL_REMOVE) { if (w) uv_close((uv_handle_t *)&w->h, curl_gone); return 0; }
    if (!w) {
        w = malloc(sizeof *w);
        w->of = g; w->s = s;
        if (uv_poll_init_socket(uv(g->th), &w->h, s)) { free(w); return -1; }
        g->l->multi_assign(g->m, s, w);
    }
    return uv_poll_start(&w->h, (what & CURL_POLL_IN ? UV_READABLE : 0) | (what & CURL_POLL_OUT ? UV_WRITABLE : 0), curl_ready) ? -1 : 0;
}
static int curl_timer(CURLM *m, long ms, void *of) {
    Curls *g = of;
    if (ms < 0) return uv_timer_stop(&g->tick);
    uv_update_time(uv(g->th));
    return uv_timer_start(&g->tick, curl_late, (u64)ms, 0);
}
static void curl_leave(Th *th) { // the VM ends: also what file_get_contents was still taking
    for (Curls *g = stdx_of(th)->curls; g < stdx_of(th)->curls + 2; g++) {
        if (!g->m) continue;
        CURL **all = g->l->multi_get_handles(g->m);
        for (CURL **h = all; h && *h; h++) { Curl *c; g->l->easy_getinfo(*h, CURLINFO_PRIVATE, &c); drop(th, c->self); }
        g->l->free(all);
        g->l->multi_cleanup(g->m);
    }
}
static Curls *curl_all(Th *th, int which) { // which: 0 curl, 1 the one that passes for a browser
    Curls *g = stdx_of(th)->curls + which;
    if (g->m) return g;
    uv_timer_init(uv(th), &g->tick);
    *g = (Curls){.th = th, .l = curl_libs + which, .m = curl_libs[which].multi_init(), .tick = g->tick};
    g->tick.data = g;
    g->l->multi_setopt(g->m, CURLMOPT_SOCKETFUNCTION, curl_watch); g->l->multi_setopt(g->m, CURLMOPT_SOCKETDATA, g);
    g->l->multi_setopt(g->m, CURLMOPT_TIMERFUNCTION, curl_timer); g->l->multi_setopt(g->m, CURLMOPT_TIMERDATA, g);
    return g;
}

static bool curl_field(Th *th, Curl *c, Value name, Value *x) { // of a form. False: an error
    if (x->t == T_ARR && !arr_get(x->a, "type")) { EACH(x->a, i, y) if (!curl_field(th, c, name, y)) return false; return true; }
    curl_mimepart *p = c->in->l->mime_addpart(c->form);
    Str *s = to_str(th, &name);
    c->in->l->mime_name(p, s->s);
    drop(th, STR(s));
    if (error_is(x, "CURLFile") || error_is(x, "CURLStringFile")) {
        Value *file = arr_get(x->a, "name"), *data = arr_get(x->a, "data"), *mime = arr_get(x->a, "mime"), *post = arr_get(x->a, "postname");
        if (data && data->t == T_STR) c->in->l->mime_data(p, data->s->s, data->s->len); else if (!file || file->t != T_STR || c->in->l->mime_filedata(p, file->s->s)) return false;
        c->in->l->mime_type(p, mime && mime->t == T_STR ? mime->s->s : "application/octet-stream");
        if (post && post->t == T_STR) c->in->l->mime_filename(p, post->s->s);
        return true;
    }
    s = to_str(th, x);
    c->in->l->mime_data(p, s->s, s->len);
    drop(th, STR(s));
    return true;
}
static Value curl_put(Th *th, Curl *c, i64 id, Value *x) { // hands an option to curl
    CURLoption o = (CURLoption)id;
    if (id == CURLINFO_HEADER_OUT || id == CURLOPT_PRIVATE) return YES; // they are ours
    const struct curl_easyoption *e = c->in->l->easy_option_by_id(o);
    if (!e) RAISE("ValueError", "(): Argument #2 ($option) is not a valid cURL option");
    CURLcode r = CURLE_OK;
    i64 i = 0;
    if (e->type == CURLOT_LONG || e->type == CURLOT_VALUES || e->type == CURLOT_OFF_T) {
        if (x->t == T_BOOL || x->t == T_NULL) i = truth(x); else if (!to_int(*x, &i)) RAISE("TypeError", "(): The CURLOPT_%s option must have an int value", e->name);
        r = e->type == CURLOT_OFF_T ? c->in->l->easy_setopt(c->h, o, (curl_off_t)i) : c->in->l->easy_setopt(c->h, o, (long)i);
    } else if (e->type == CURLOT_SLIST) {
        if (x->t != T_ARR) RAISE("TypeError", "(): The CURLOPT_%s option must have an array value", e->name);
        struct curl_slist *l = NULL;
        EACH(x->a, k, y) { Str *s = to_str(th, y); l = c->in->l->slist_append(l, s->s); drop(th, STR(s)); }
        GROW(th, c->lists, c->nlists);
        c->lists[c->nlists++] = l;
        r = c->in->l->easy_setopt(c->h, o, l);
    } else if (o == CURLOPT_POSTFIELDS && x->t == T_ARR) {
        c->in->l->mime_free(c->form);
        c->form = c->in->l->mime_init(c->h);
        EACH(x->a, k, y) if (!curl_field(th, c, key_at(x->a, k), y)) return NO;
        r = c->in->l->easy_setopt(c->h, CURLOPT_MIMEPOST, c->form);
    } else if (e->type == CURLOT_STRING || e->type == CURLOT_BLOB || o == CURLOPT_POSTFIELDS) {
        if (x->t == T_NULL) return BOOL(!c->in->l->easy_setopt(c->h, o, NULL));
        Str *s = to_str(th, x);
        if (e->type == CURLOT_BLOB) r = c->in->l->easy_setopt(c->h, o, (&(struct curl_blob){s->s, s->len, CURL_BLOB_COPY}));
        else if (o == CURLOPT_POSTFIELDS) { c->in->l->easy_setopt(c->h, CURLOPT_POSTFIELDSIZE_LARGE, (curl_off_t)s->len); r = c->in->l->easy_setopt(c->h, CURLOPT_COPYPOSTFIELDS, s->s); }
        else if (memchr(s->s, 0, s->len)) { drop(th, STR(s)); RAISE("ValueError", "(): cURL option CURLOPT_%s must not contain any null bytes", e->name); }
        else r = c->in->l->easy_setopt(c->h, o, s->s);
        drop(th, STR(s));
    } else if (e->type == CURLOT_FUNCTION) {
        if (x->t != T_FN && x->t != T_NULL) RAISE("TypeError", "(): Argument #3 ($value) must be a valid callback for option CURLOPT_%s", e->name);
        if (o != CURLOPT_WRITEFUNCTION && o != CURLOPT_HEADERFUNCTION && o != CURLOPT_READFUNCTION && o != CURLOPT_XFERINFOFUNCTION && o != CURLOPT_PROGRESSFUNCTION) RAISE("ValueError", "(): CURLOPT_%s is not there in ph", e->name);
    } else if (o != CURLOPT_WRITEDATA && o != CURLOPT_HEADERDATA && o != CURLOPT_READDATA) RAISE("ValueError", "(): CURLOPT_%s is not there in ph", e->name);
    else if (x->t != T_NULL) { Value wrong; if (!stream_of(th, x, &wrong, false)) { drop(th, wrong); RAISE("TypeError", "(): supplied argument is not a valid File-Handle resource"); } }
    c->code = r;
    return BOOL(!r);
}
static Value curl_set(Th *th, Curl *c, i64 id, Value *x) {
    enum { RETURN = 19913, BINARY = 19914, SAFE = -1 };
    if (id == BINARY || id == SAFE) return YES;
    if (id == RETURN) { c->to = truth(x) ? TO_TEXT : TO_OUTPUT; return YES; }
    Value r = curl_put(th, c, id, x);
    if (th->failed || !r.i) return r;
    if (id == CURLOPT_WRITEFUNCTION) c->to = x->t == T_NULL ? TO_OUTPUT : TO_FUNCTION;
    if (id == CURLOPT_WRITEDATA) c->to = x->t == T_NULL ? TO_OUTPUT : TO_FILE;
    set(th, arr_slot(th, writable(th, &c->opt), id, NULL), copy(*x));
    return YES;
}
static void curl_ways(Curl *c) { // what is not up to the program
    if (*c->as && ci_curl_easy_impersonate(c->h, c->as, !c->plain)) c->code = CURLE_BAD_FUNCTION_ARGUMENT;
    if (*c->as && !c->plain) c->in->l->easy_setopt(c->h, CURLOPT_ACCEPT_ENCODING, ""); // it asks for them, so it must read them
    #define SET(name, x) c->in->l->easy_setopt(c->h, CURLOPT_##name, x)
    SET(NOSIGNAL, 1L); SET(PRIVATE, c); SET(ERRORBUFFER, c->error); SET(MAXREDIRS, 20L); SET(NOPROGRESS, 1L);
    SET(WRITEFUNCTION, curl_body); SET(WRITEDATA, c); SET(HEADERFUNCTION, curl_head); SET(HEADERDATA, c); SET(READFUNCTION, curl_up); SET(READDATA, c);
    SET(XFERINFOFUNCTION, curl_progress); SET(XFERINFODATA, c);
#ifdef _WIN32
    SET(SSL_OPTIONS, (long)CURLSSLOPT_NATIVE_CA);
#else
    if (roots_file()) SET(CAINFO, roots_file());
    if (!access(ROOTS_DIR, R_OK)) SET(CAPATH, ROOTS_DIR);
#endif
}
static Value curl_begin(Th *th, Curl *c) {
    c->in->l->easy_reset(c->h);
    curl_clean(c);
    curl_ways(c);
    EACH(c->opt.a, i, x) { i64 id = key_at(c->opt.a, i).i; if (id < 0) continue; Value r = curl_put(th, c, id, x); if (th->failed) return r; }
    Value *out = curl_opt(c, CURLINFO_HEADER_OUT);
    if (out && truth(out)) { SET(DEBUGFUNCTION, curl_said); SET(DEBUGDATA, c); SET(VERBOSE, 1L); }
    #undef SET
    set(th, &c->list, NIL); set(th, &c->asked, NIL);
    if (c->body) drop(th, STR(c->body));
    if (c->up) drop(th, STR(c->up));
    c->body = c->to == TO_TEXT ? str_new(th, "", 0) : NULL; c->up = NULL;
    c->held = c->sent = 0; c->pause = 0; *c->error = 0;
    c->sent_all = !curl_opt(c, CURLOPT_READFUNCTION) && !curl_opt(c, CURLOPT_READDATA);
    c->code = c->in->l->multi_add_handle(c->in->m, c->h) ? CURLE_FAILED_INIT : CURLE_OK;
    c->on = !c->code;
    return BOOL(c->on);
}
static void curl_end(Th *th, void *p) {
    Curl *c = p;
    curl_stop(c, 0);
    c->in->l->easy_cleanup(c->h);
    curl_clean(c);
    drop(th, c->opt); drop(th, c->list); drop(th, c->heads); drop(th, c->asked);
    if (c->body) drop(th, STR(c->body));
    if (c->up) drop(th, STR(c->up));
    give(th, c, sizeof *c);
}
static Value curl_new(Th *th, const char *as, bool plain) { // as: empty for curl itself
    struct Stdx *x = stdx_of(th);
    if (!x->handle) x->handle = thing_type(th, "CurlHandle", curl_end, NULL, NULL);
    Curl *c = take(th, sizeof *c);
    *c = (Curl){.th = th, .in = curl_all(th, *as != 0), .plain = plain, .opt = ARR(arr_new(th))};
    snprintf(c->as, sizeof c->as, "%s", as);
    c->h = c->in->l->easy_init();
    curl_ways(c);
    return thing(th, x->handle, c);
}
static Curl *curl_of(Th *th, Value *v, Value *err, const char *name) { // name: empty for the one of the function itself
    if (v->t == T_MEM && stdx_of(th)->handle && v->m->type == stdx_of(th)->handle) return THING(*v);
    th->failed = true;
    *err = error_new(th, "TypeError", "%s(): Argument #1 ($handle) must be of type CurlHandle, %s given", name, v->t == T_MEM ? v->m->type->name : type_names[v->t]);
    return NULL;
}
#define HANDLE_OF(c, name) Value no; Curl *c = curl_of(th, v, &no, name); if (!c) return no
#define HANDLE(c) HANDLE_OF(c, "")
static Value curl_start(Th *th, Value *v, const char *as, bool plain) {
    Value h = curl_new(th, as, plain);
    if (((Curl *)THING(h))->code) { drop(th, h); RAISE("ValueError", "(): Argument #2 ($browser) is not known: %.40s", as); }
    if (v->t != T_STR) return h;
    Value r = curl_set(th, THING(h), CURLOPT_URL, v);
    if (th->failed) { drop(th, h); return r; }
    return h;
}
STD(curl_init) { return curl_start(th, v, "", false); }
STD(curl_impersonate_init) { // the last ones that the library knows, for who gives no version
    static const char *last[][2] = {{"chrome", "chrome154"}, {"firefox", "firefox160"}, {"safari", "safari270"}, {"safari_ios", "safari270_ios"}, {"tor", "tor145"}};
    const char *as = v[1].s->s;
    for (int i = 0; i < 5; i++) if (!strcmp(as, last[i][0])) as = last[i][1];
    return curl_start(th, v, *as ? as : "?", !truth(v + 2));
}
STD(curl_setopt) { HANDLE(c); return curl_set(th, c, v[1].i, v + 2); }
STD(curl_setopt_array) {
    HANDLE(c);
    EACH(v[1].a, i, x) {
        Value k = key_at(v[1].a, i);
        if (k.t != T_INT) RAISE("ValueError", "(): Argument #2 ($options) contains an invalid cURL option");
        Value r = curl_set(th, c, k.i, x);
        if (th->failed || !r.i) return r;
    }
    return YES;
}
STD(curl_copy_handle) {
    HANDLE(c);
    Value h = curl_new(th, c->as, c->plain);
    Curl *d = THING(h);
    d->to = c->to;
    set(th, &d->opt, copy(c->opt));
    return h;
}
STD(curl_reset) { HANDLE(c); set(th, &c->opt, ARR(arr_new(th))); c->to = TO_OUTPUT; return NIL; }
STD(_curl_begin) { HANDLE_OF(c, "curl_exec"); if (c->on || c->asked.t == T_ARR) RAISE("Error", "curl_exec(): another coroutine is using this handle"); return curl_begin(th, c); }
STD(_curl_next) {
    HANDLE(c);
    Value r;
    if (curl_give(c, &r)) return r;
    if (c->pause & CURLPAUSE_RECV && (c->in->l->easy_pause(c->h, c->pause &= ~CURLPAUSE_RECV), curl_give(c, &r))) return r; // there is room again
    c->who = ph_waits(th, -1);
    c->wait = true;
    return NIL;
}
STD(_curl_said) { // what the program answered to the last thing. False: it is enough
    HANDLE(c);
    i64 kind = val_at(c->asked.a, 0)->i, i = 0;
    Value *data = val_at(c->asked.a, 1);
    if (kind == UPLOAD) {
        if (c->up) drop(th, STR(c->up));
        c->up = v[1].t == T_STR ? copy(v[1]).s : NULL; c->sent = 0;
        c->sent_all = !c->up || !c->up->len;
        if (c->on) c->in->l->easy_pause(c->h, c->pause &= ~CURLPAUSE_SEND);
        return YES;
    }
    if (v[1].t != T_NULL && !to_int(v[1], &i)) i = -1;
    if (i == (kind == PROGRESS ? 0 : data->s->len)) return YES;
    if (c->on) curl_stop(c, 0);
    c->code = kind == PROGRESS ? CURLE_ABORTED_BY_CALLBACK : CURLE_WRITE_ERROR;
    if (kind == PROGRESS) strcpy(c->error, "Callback aborted"); else snprintf(c->error, sizeof c->error, "Failure writing output to destination, passed %u returned %lld", data->s->len, (long long)i);
    return NO;
}
STD(_curl_end) { // also when a function of the program has thrown
    HANDLE(c);
    curl_stop(c, CURLE_ABORTED_BY_CALLBACK);
    set(th, &c->asked, NIL); set(th, &c->list, NIL);
    if (c->code) return NO;
    if (c->to != TO_TEXT || !c->body) return YES;
    Value r = STR(c->body);
    c->body = NULL;
    return r;
}
STD(curl_errno) { HANDLE(c); return INT(c->code); }
STD(curl_error) { HANDLE(c); return str_lit(th, !c->code ? "" : *c->error ? c->error : curl_easy_strerror(c->code)); }
STD(curl_strerror) { return str_lit(th, curl_easy_strerror((CURLcode)v->i)); }
STD(curl_pause) { HANDLE(c); return INT(c->in->l->easy_pause(c->h, c->pause = (int)v[1].i)); }
static Value curl_code(Th *th, Curl *c, Value *s, bool out) {
    int len = 0;
    char *p = out ? curl_easy_escape(NULL, s->s->s, (int)s->s->len) : curl_easy_unescape(NULL, s->s->s, (int)s->s->len, &len);
    if (!p) return NO;
    Value r = STR(str_new(th, p, out ? strlen(p) : (size_t)len));
    curl_free(p);
    return r;
}
STD(curl_escape) { HANDLE(c); return curl_code(th, c, v + 1, true); }
STD(curl_unescape) { HANDLE(c); return curl_code(th, c, v + 1, false); }
static Value curl_list(Th *th, struct curl_slist *l) { Arr *a = arr_new(th); for (; l; l = l->next) arr_push(th, a, str_lit(th, l->data)); return ARR(a); }
static Value curl_info(Th *th, Curl *c, i64 id) {
    union { char *s; long l; double d; curl_off_t o; struct curl_slist *p; struct curl_certinfo *c; } x = {0};
    if (id == CURLINFO_PRIVATE || id == CURLINFO_HEADER_OUT) { Value *y = curl_opt(c, id == CURLINFO_PRIVATE ? CURLOPT_PRIVATE : -id); return y ? copy(*y) : NO; }
    if (c->in->l->easy_getinfo(c->h, (CURLINFO)id, &x)) return NO;
    switch (id & CURLINFO_TYPEMASK) {
    case CURLINFO_STRING: return x.s ? str_lit(th, x.s) : id == CURLINFO_CONTENT_TYPE ? NIL : str_lit(th, "");
    case CURLINFO_LONG: return INT(x.l);
    case CURLINFO_DOUBLE: return FLT(x.d);
    case CURLINFO_OFF_T: return INT(x.o);
    case CURLINFO_SLIST:
        if (id != CURLINFO_CERTINFO) { Value r = curl_list(th, x.p); c->in->l->slist_free_all(x.p); return r; }
        Arr *a = arr_new(th);
        for (int i = 0; i < x.c->num_of_certs; i++) arr_push(th, a, curl_list(th, x.c->certinfo[i]));
        return ARR(a);
    }
    return NO;
}
STD(curl_getinfo) {
    HANDLE(c);
    if (v[1].t == T_INT) return curl_info(th, c, v[1].i);
    static const struct { const char *name; CURLINFO id; } all[] = {
        {"url", CURLINFO_EFFECTIVE_URL}, {"content_type", CURLINFO_CONTENT_TYPE}, {"http_code", CURLINFO_RESPONSE_CODE}, {"header_size", CURLINFO_HEADER_SIZE}, {"request_size", CURLINFO_REQUEST_SIZE}, {"filetime", CURLINFO_FILETIME},
        {"ssl_verify_result", CURLINFO_SSL_VERIFYRESULT}, {"redirect_count", CURLINFO_REDIRECT_COUNT}, {"total_time", CURLINFO_TOTAL_TIME}, {"namelookup_time", CURLINFO_NAMELOOKUP_TIME}, {"connect_time", CURLINFO_CONNECT_TIME},
        {"pretransfer_time", CURLINFO_PRETRANSFER_TIME}, {"size_upload", CURLINFO_SIZE_UPLOAD}, {"size_download", CURLINFO_SIZE_DOWNLOAD}, {"size_delivered", CURLINFO_SIZE_DELIVERED}, {"speed_download", CURLINFO_SPEED_DOWNLOAD},
        {"speed_upload", CURLINFO_SPEED_UPLOAD}, {"download_content_length", CURLINFO_CONTENT_LENGTH_DOWNLOAD}, {"upload_content_length", CURLINFO_CONTENT_LENGTH_UPLOAD}, {"starttransfer_time", CURLINFO_STARTTRANSFER_TIME},
        {"redirect_time", CURLINFO_REDIRECT_TIME}, {"redirect_url", CURLINFO_REDIRECT_URL}, {"primary_ip", CURLINFO_PRIMARY_IP}, {"certinfo", CURLINFO_CERTINFO}, {"primary_port", CURLINFO_PRIMARY_PORT}, {"local_ip", CURLINFO_LOCAL_IP},
        {"local_port", CURLINFO_LOCAL_PORT}, {"http_version", CURLINFO_HTTP_VERSION}, {"protocol", CURLINFO_PROTOCOL}, {"ssl_verifyresult", CURLINFO_PROXY_SSL_VERIFYRESULT}, {"scheme", CURLINFO_SCHEME},
        {"appconnect_time_us", CURLINFO_APPCONNECT_TIME_T}, {"queue_time_us", CURLINFO_QUEUE_TIME_T}, {"connect_time_us", CURLINFO_CONNECT_TIME_T}, {"namelookup_time_us", CURLINFO_NAMELOOKUP_TIME_T},
        {"pretransfer_time_us", CURLINFO_PRETRANSFER_TIME_T}, {"redirect_time_us", CURLINFO_REDIRECT_TIME_T}, {"starttransfer_time_us", CURLINFO_STARTTRANSFER_TIME_T}, {"posttransfer_time_us", CURLINFO_POSTTRANSFER_TIME_T},
        {"total_time_us", CURLINFO_TOTAL_TIME_T}, {"effective_method", CURLINFO_EFFECTIVE_METHOD}, {"capath", CURLINFO_CAPATH}, {"cainfo", CURLINFO_CAINFO}, {"used_proxy", CURLINFO_USED_PROXY}, {"httpauth_used", CURLINFO_HTTPAUTH_USED},
        {"proxyauth_used", CURLINFO_PROXYAUTH_USED}, {"conn_id", CURLINFO_CONN_ID}};
    Arr *a = arr_new(th);
    for (u32 i = 0; i < sizeof all / sizeof *all; i++) arr_put(th, a, all[i].name, curl_info(th, c, all[i].id));
    if (curl_opt(c, -CURLINFO_HEADER_OUT)) arr_put(th, a, "request_header", curl_info(th, c, CURLINFO_HEADER_OUT));
    return ARR(a);
}
STD(curl_version) {
    curl_version_info_data *d = curl_version_info(CURLVERSION_NOW);
    Arr *a = arr_new(th), *p = arr_new(th), *f = arr_new(th);
    for (const char *const *s = d->protocols; *s; s++) arr_push(th, p, str_lit(th, *s));
    for (const char *const *s = d->feature_names; *s; s++) arr_put(th, f, *s, YES);
    arr_put(th, a, "version_number", INT(d->version_num)); arr_put(th, a, "age", INT(d->age)); arr_put(th, a, "features", INT(d->features)); arr_put(th, a, "feature_list", ARR(f));
    arr_put(th, a, "ssl_version_number", INT(0)); arr_put(th, a, "version", str_lit(th, d->version)); arr_put(th, a, "host", str_lit(th, d->host)); arr_put(th, a, "ssl_version", str_lit(th, d->ssl_version));
    arr_put(th, a, "libz_version", str_lit(th, d->libz_version)); arr_put(th, a, "protocols", ARR(p));
    return ARR(a);
}

// ---- DNS: c-ares, for what the system does not give, which is only addresses. Its sockets are in the loop, as those of curl

typedef struct { Th *th; PhTicket who; bool here, over; Value out; } Ask; // here: _dns has not returned yet, and this may be the answer already, if c-ares remembers it
static void dns_late(uv_timer_t *t);
static void dns_again(Th *th) { // when it wants to be called anyway
    struct Stdx *x = stdx_of(th);
    struct timeval b, *t = ares_timeout(x->dns, NULL, &b);
    if (!t) { uv_timer_stop(&x->dns_tick); return; }
    uv_update_time(uv(th));
    uv_timer_start(&x->dns_tick, dns_late, (u64)t->tv_sec * 1000 + (u64)(t->tv_usec + 999) / 1000, 0);
}
static void dns_late(uv_timer_t *t) { ares_process_fds(stdx_of(t->data)->dns, NULL, 0, ARES_PROCESS_FLAG_NONE); dns_again(t->data); }
static void dns_ready(uv_poll_t *h, int e, int events) {
    Watch *w = (Watch *)h;
    Th *th = w->of;
    ares_process_fds(stdx_of(th)->dns, &(ares_fd_events_t){w->s, (e < 0 || events & UV_READABLE ? ARES_FD_EVENT_READ : 0) | (events & UV_WRITABLE ? ARES_FD_EVENT_WRITE : 0)}, 1, ARES_PROCESS_FLAG_NONE);
    dns_again(th);
}
static void dns_watch(void *x, ares_socket_t s, int in, int out) {
    Th *th = x;
    Watch **at = &stdx_of(th)->dns_on, *w;
    while (*at && (*at)->s != s) at = &(*at)->next;
    w = *at;
    if (!in && !out) { if (w) { *at = w->next; uv_close((uv_handle_t *)&w->h, curl_gone); } return; }
    if (!w) {
        w = malloc(sizeof *w);
        w->of = th; w->s = s; w->next = NULL;
        if (uv_poll_init_socket(uv(th), &w->h, s)) { free(w); return; } // then it is late, and says so
        *at = w;
    }
    uv_poll_start(&w->h, (in ? UV_READABLE : 0) | (out ? UV_WRITABLE : 0), dns_ready);
}
static void dns_leave(Th *th) { // who waits is told, or the VM ends
    struct Stdx *x = stdx_of(th);
    if (x->dns) { ares_destroy(x->dns); uv_timer_stop(&x->dns_tick); }
    x->dns = NULL;
    drop(th, x->dns_how);
    x->dns_how = NIL;
}
static double number_in(Arr *o, const char *k) { Value *v = o ? arr_get(o, k) : NULL; return v && (v->t == T_INT || v->t == T_FLT) ? dbl(*v) : 0; }
static ares_channel_t *dns_all(Th *th) { // null: what dns_options() was given makes no sense
    struct Stdx *x = stdx_of(th);
    if (x->dns) return x->dns;
    if (!x->dns_tick.data) { uv_timer_init(uv(th), &x->dns_tick); x->dns_tick.data = th; ares_library_init(ARES_LIB_INIT_ALL); }
    Arr *o = x->dns_how.t == T_ARR ? x->dns_how.a : NULL;
    Value *tcp = o ? arr_get(o, "tcp") : NULL, *servers = o ? arr_get(o, "servers") : NULL;
    struct ares_options a = {.flags = ARES_FLAG_EDNS | (tcp && truth(tcp) ? ARES_FLAG_USEVC : 0), .timeout = (int)(number_in(o, "timeout") * 1000), .tries = (int)number_in(o, "tries"), .sock_state_cb = dns_watch, .sock_state_cb_data = th};
    if (ares_init_options(&x->dns, &a, ARES_OPT_FLAGS | ARES_OPT_SOCK_STATE_CB | (a.timeout > 0 ? ARES_OPT_TIMEOUTMS : 0) | (a.tries > 0 ? ARES_OPT_TRIES : 0))) return x->dns = NULL;
    if (servers && servers->t == T_ARR) {
        Str *s = str_new(th, "", 0);
        EACH(servers->a, i, v) { if (s->len) s = str_add(th, s, ",", 1); if (v->t == T_STR) s = str_add(th, s, v->s->s, v->s->len); }
        bool ok = !ares_set_servers_ports_csv(x->dns, s->s);
        drop(th, STR(s));
        if (!ok) { ares_destroy(x->dns); return x->dns = NULL; }
    }
    return x->dns;
}
static Value dns_rows(Th *th, const ares_dns_record_t *r, ares_dns_section_t part) { // the records of a part, with the names of PHP
    static const struct { int k; const char *name; } names[] = {{ARES_RR_A_ADDR, "ip"}, {ARES_RR_AAAA_ADDR, "ipv6"}, {ARES_RR_NS_NSDNAME, "target"}, {ARES_RR_CNAME_CNAME, "target"}, {ARES_RR_PTR_DNAME, "target"}, {ARES_RR_MX_PREFERENCE, "pri"},
        {ARES_RR_MX_EXCHANGE, "target"}, {ARES_RR_TXT_DATA, "entries"}, {ARES_RR_SOA_MINIMUM, "minimum-ttl"}, {ARES_RR_SRV_PRIORITY, "pri"}, {ARES_RR_NAPTR_PREFERENCE, "pref"}, {ARES_RR_NAPTR_REGEXP, "regex"}, {ARES_RR_CAA_CRITICAL, "flags"}};
    Arr *all = arr_new(th);
    for (size_t i = 0; r && i < ares_dns_record_rr_cnt(r, part); i++) {
        const ares_dns_rr_t *rr = ares_dns_record_rr_get_const(r, part, i);
        ares_dns_rec_type_t type = ares_dns_rr_get_type(rr);
        if (type == ARES_REC_TYPE_OPT) continue; // it is about the message
        Arr *a = arr_new(th);
        arr_put(th, a, "host", str_lit(th, ares_dns_rr_get_name(rr))); arr_put(th, a, "class", str_lit(th, "IN")); arr_put(th, a, "ttl", INT(ares_dns_rr_get_ttl(rr))); arr_put(th, a, "type", str_lit(th, ares_dns_rec_type_tostr(type)));
        size_t nk, len;
        const ares_dns_rr_key_t *k = ares_dns_rr_get_keys(type, &nk);
        for (size_t j = 0; j < nk; j++) {
            char b[64];
            const char *name = strrchr(ares_dns_rr_key_tostr(k[j]), '_');
            name = name ? name + 1 : ares_dns_rr_key_tostr(k[j]);
            for (len = 0; name[len] && len < sizeof b - 1; len++) b[len] = (char)tolower((u8)name[len]);
            b[len] = 0;
            for (u32 m = 0; m < sizeof names / sizeof *names; m++) if (names[m].k == (int)k[j]) strcpy(b, names[m].name);
            Value v = NIL;
            char ip[64];
            switch (ares_dns_rr_key_datatype(k[j])) {
            case ARES_DATATYPE_INADDR: v = str_lit(th, ares_inet_ntop(AF_INET, ares_dns_rr_get_addr(rr, k[j]), ip, sizeof ip)); break;
            case ARES_DATATYPE_INADDR6: v = str_lit(th, ares_inet_ntop(AF_INET6, ares_dns_rr_get_addr6(rr, k[j]), ip, sizeof ip)); break;
            case ARES_DATATYPE_U8: v = INT(ares_dns_rr_get_u8(rr, k[j])); break;
            case ARES_DATATYPE_U16: v = INT(ares_dns_rr_get_u16(rr, k[j])); break;
            case ARES_DATATYPE_U32: v = INT(ares_dns_rr_get_u32(rr, k[j])); break;
            case ARES_DATATYPE_NAME: case ARES_DATATYPE_STR: v = str_lit(th, ares_dns_rr_get_str(rr, k[j])); break;
            case ARES_DATATYPE_BIN: case ARES_DATATYPE_BINP: { const u8 *s = ares_dns_rr_get_bin(rr, k[j], &len); v = STR(str_new(th, (const char *)s, len)); break; }
            case ARES_DATATYPE_ABINP: {
                Str *whole = str_new(th, "", 0);
                Arr *l = arr_new(th);
                for (size_t m = 0; m < ares_dns_rr_get_abin_cnt(rr, k[j]); m++) { const char *s = (const char *)ares_dns_rr_get_abin(rr, k[j], m, &len); whole = str_add(th, whole, s, len); arr_push(th, l, STR(str_new(th, s, len))); }
                arr_put(th, a, "txt", STR(whole));
                v = ARR(l);
                break;
            }
            case ARES_DATATYPE_OPT: {
                Arr *l = arr_new(th);
                for (size_t m = 0; m < ares_dns_rr_get_opt_cnt(rr, k[j]); m++) {
                    const u8 *s;
                    u16 key = ares_dns_rr_get_opt(rr, k[j], m, &s, &len);
                    const char *what = ares_dns_opt_get_name(k[j], key);
                    ares_dns_opt_datatype_t kind = ares_dns_opt_get_datatype(k[j], key);
                    Value it;
                    if (kind == ARES_OPT_DATATYPE_U16 && len == 2) it = INT(s[0] << 8 | s[1]);
                    else if (kind == ARES_OPT_DATATYPE_STR_LIST || kind == ARES_OPT_DATATYPE_INADDR4_LIST || kind == ARES_OPT_DATATYPE_INADDR6_LIST) {
                        it = ARR(arr_new(th));
                        for (size_t o = 0, one; o < len; o += one) {
                            one = kind == ARES_OPT_DATATYPE_STR_LIST ? s[o] + 1u : kind == ARES_OPT_DATATYPE_INADDR4_LIST ? 4 : 16;
                            if (o + one > len) break;
                            arr_push(th, it.a, one == s[o] + 1u && kind == ARES_OPT_DATATYPE_STR_LIST ? STR(str_new(th, (const char *)s + o + 1, one - 1)) : str_lit(th, ares_inet_ntop(one == 4 ? AF_INET : AF_INET6, s + o, ip, sizeof ip)));
                        }
                    } else it = STR(str_new(th, (const char *)s, len));
                    if (what) arr_put(th, l, what, it); else set(th, arr_slot(th, l, key, NULL), it);
                }
                v = ARR(l);
                break;
            }
            default: break;
            }
            arr_put(th, a, b, v);
        }
        arr_push(th, all, ARR(a));
    }
    return ARR(all);
}
static void dns_end(Ask *a, Value v) {
    if (a->here) { a->out = v; a->over = true; return; }
    PhTicket who = a->who;
    Th *th = a->th;
    give(th, a, sizeof *a);
    ends(th, who, v);
}
static void dns_said(void *x, ares_status_t e, size_t late, const ares_dns_record_t *r) {
    Ask *a = x;
    Th *th = a->th;
    if (e && e != ARES_ENOTFOUND && e != ARES_ENODATA) { dns_end(a, str_lit(th, ares_strerror(e))); return; }
    Arr *l = arr_new(th);
    for (int i = ARES_SECTION_ANSWER; i <= ARES_SECTION_ADDITIONAL; i++) arr_push(th, l, dns_rows(th, r, i));
    dns_end(a, ARR(l));
}
static void dns_named(void *x, int e, int late, char *name, char *service) { Ask *a = x; dns_end(a, e || !name ? NIL : str_lit(a->th, name)); }
STD(_dns) { // the answer, who said so and what goes with it: three lists. Or a text, that says what is wrong. With no type: the name of an address
    ares_channel_t *c = dns_all(th);
    ares_dns_rec_type_t type;
    if (!c) return str_lit(th, "the options of dns_options() are wrong");
    struct sockaddr_storage to;
    int len = v[1].s->len ? 0 : address(v[0].s->s, 0, &to);
    if (v[1].s->len ? !ares_dns_rec_type_fromstr(&type, v[1].s->s) : !len) return NO;
    Ask *a = take(th, sizeof *a);
    *a = (Ask){.th = th, .here = true};
    if (len) ares_getnameinfo(c, (struct sockaddr *)&to, len, ARES_NI_NAMEREQD | ARES_NI_LOOKUPHOST, dns_named, a);
    else { int e = ares_query_dnsrec(c, v[0].s->s, ARES_CLASS_IN, type, dns_said, a, NULL); (void)e; } // whatever it is, dns_said is told
    dns_again(th);
    if (a->over) { Value r = a->out; give(th, a, sizeof *a); return r; }
    a->here = false; a->who = ph_waits(th, -1);
    return NIL;
}
STD(dns_options) { // for this thread
    dns_leave(th);
    stdx_of(th)->dns_how = copy(v[0]);
    return BOOL(dns_all(th) != NULL);
}

// ---- file_get_contents and file, of an address
static Value url_get(Th *th, const char *what, Value *url, Value *context, i64 at, i64 most, int flags) { // flags: of file(), or -1 for the whole text. The context of PHP: [http: [method:, header:, content:, ...], ssl: [...]]
    Value self = curl_new(th, "", false), line = NIL, x = NIL;
    Curl *c = THING(self);
    c->what = what; c->self = self; c->at = at; c->most = most; c->to = TO_TEXT; c->flags = flags;
    c->heads = ARR(arr_new(th));
    #define SET(id, y) (x = (y), line = th->failed ? line : curl_set(th, c, id, &x), drop(th, x))
    SET(CURLOPT_URL, copy(*url));
    Value *http = context->t == T_ARR ? arr_get(context->a, "http") : NULL, *ssl = context->t == T_ARR ? arr_get(context->a, "ssl") : NULL, *o;
    #define HAS(in, name) (in && in->t == T_ARR && (o = arr_get(in->a, name)))
    bool follow = !HAS(http, "follow_location") || truth(o);
    SET(CURLOPT_FOLLOWLOCATION, BOOL(follow));
    if (HAS(http, "content")) SET(CURLOPT_POSTFIELDS, STR(to_str(th, o)));
    if (HAS(http, "method")) { SET(CURLOPT_CUSTOMREQUEST, copy(*o)); if (o->t == T_STR && !strcmp(o->s->s, "HEAD")) SET(CURLOPT_NOBODY, YES); }
    if (HAS(http, "header")) {
        if (o->t == T_ARR) SET(CURLOPT_HTTPHEADER, copy(*o));
        else {
            Str *s = to_str(th, o);
            Value all = ARR(arr_new(th));
            for (char *p = s->s; *p;) { size_t k = strcspn(p, "\r\n"); if (k) arr_push(th, all.a, TXT(p, k)); p += k; p += strspn(p, "\r\n"); }
            drop(th, STR(s));
            SET(CURLOPT_HTTPHEADER, all);
        }
    }
    if (HAS(http, "user_agent")) SET(CURLOPT_USERAGENT, copy(*o));
    if (HAS(http, "proxy") && o->t == T_STR) SET(CURLOPT_PROXY, str_lit(th, o->s->s + (strncmp(o->s->s, "tcp://", 6) ? 0 : 6)));
    if (HAS(http, "max_redirects")) SET(CURLOPT_MAXREDIRS, copy(*o));
    if (HAS(http, "protocol_version") && (o->t == T_FLT ? o->d == 1.0 : o->t == T_STR && !strcmp(o->s->s, "1.0"))) SET(CURLOPT_HTTP_VERSION, INT(CURL_HTTP_VERSION_1_0));
    if (HAS(http, "timeout")) { Value t; if (to_num(o, &t)) SET(CURLOPT_TIMEOUT_MS, INT((i64)(dbl(t) * 1000))); }
    if (HAS(http, "ignore_errors")) c->quiet = truth(o);
    if (HAS(ssl, "verify_peer") && !truth(o)) { SET(CURLOPT_SSL_VERIFYPEER, INT(0)); SET(CURLOPT_SSL_VERIFYHOST, INT(0)); }
    if (HAS(ssl, "verify_peer_name") && !truth(o)) SET(CURLOPT_SSL_VERIFYHOST, INT(0));
    if (HAS(ssl, "cafile")) SET(CURLOPT_CAINFO, copy(*o));
    if (HAS(ssl, "capath")) SET(CURLOPT_CAPATH, copy(*o));
    if (HAS(ssl, "local_cert")) SET(CURLOPT_SSLCERT, copy(*o));
    if (HAS(ssl, "local_pk")) SET(CURLOPT_SSLKEY, copy(*o));
    if (HAS(ssl, "passphrase")) SET(CURLOPT_KEYPASSWD, copy(*o));
    #undef HAS
    #undef SET
    if (!th->failed) line = curl_begin(th, c);
    if (th->failed) { drop(th, self); return line; }
    c->who = ph_waits(th, -1);
    return NIL;
}
static Value url_over(Th *th, Curl *c) {
    long code = 0;
    curl_easy_getinfo(c->h, CURLINFO_RESPONSE_CODE, &code);
    Value *last = NULL;
    EACH(c->heads.a, i, x) if (!strncmp(x->s->s, "HTTP/", 5)) last = x;
    set(th, &stdx_of(th)->heads, copy(c->heads));
    if (c->code) return io_wrong(th, 0, "%s(): Failed to open stream: %s", c->what, *c->error ? c->error : curl_easy_strerror(c->code));
    if (code >= 400 && !c->quiet) return io_wrong(th, 0, "%s(): Failed to open stream: HTTP request failed! %s", c->what, last ? last->s->s : "");
    size_t at = c->at < c->body->len ? (size_t)c->at : c->body->len, n = c->body->len - at;
    if (c->most >= 0 && (u64)c->most < n) n = (size_t)c->most;
    if (c->flags >= 0) return lines_of(th, c->body->s, c->body->len, c->flags);
    if (at || n < c->body->len) return TXT(c->body->s + at, n);
    Value r = STR(c->body);
    c->body = NULL;
    return r;
}
STD(http_get_last_response_headers) { return copy(stdx_of(th)->heads); }
STD(http_clear_last_response_headers) { set(th, &stdx_of(th)->heads, NIL); return NIL; }

// ---- zlib. bits: 15 zlib, 31 gzip, -15 nothing around, 47 it looks
static Value squeeze(Th *th, Value *s, i64 level, i64 bits, int which) {
    if (level < -1 || level > 9) RAISE("ValueError", "(): Argument #2 ($level) must be between -1 and 9");
    if (bits != 15 && bits != 31 && bits != -15) RAISE("ValueError", "(): Argument #%d ($encoding) must be one of ZLIB_ENCODING_RAW, ZLIB_ENCODING_GZIP, or ZLIB_ENCODING_DEFLATE", which);
    z_stream z = {.next_in = (u8 *)s->s->s, .avail_in = s->s->len};
    if (deflateInit2(&z, (int)level, Z_DEFLATED, (int)bits, 8, Z_DEFAULT_STRATEGY)) return NO;
    size_t most = deflateBound(&z, s->s->len);
    Str *r = str_new(th, NULL, most);
    z.next_out = (u8 *)r->s; z.avail_out = (u32)most;
    deflate(&z, Z_FINISH);
    r->len = (u32)z.total_out; r->s[r->len] = 0;
    deflateEnd(&z);
    return STR(r);
}
static Value unsqueeze(Th *th, const char *name, Value *s, i64 most, int bits) {
    if (most < 0) RAISE("ValueError", "(): Argument #2 ($max_length) must be greater than or equal to 0");
    z_stream z = {.next_in = (u8 *)s->s->s, .avail_in = s->s->len};
    if (inflateInit2(&z, bits)) return NO;
    Str *r = str_new(th, "", 0);
    char b[1 << 14];
    int e;
    do {
        z.next_out = (u8 *)b; z.avail_out = sizeof b;
        e = inflate(&z, Z_NO_FLUSH);
        r = str_add(th, r, b, sizeof b - z.avail_out);
        if (most && r->len > most) e = Z_BUF_ERROR;
    } while (e == Z_OK && (z.avail_in || !z.avail_out));
    inflateEnd(&z);
    if (e == Z_STREAM_END) return STR(r);
    drop(th, STR(r));
    return io_wrong(th, 0, "%s(): %s", name, e == Z_BUF_ERROR && most ? "insufficient memory" : "data error");
}
STD(gzcompress) { return squeeze(th, v, v[1].i, v[2].i, 3); }
STD(zlib_encode) { return squeeze(th, v, v[2].i, v[1].i, 2); }
STD(gzuncompress) { return unsqueeze(th, "gzuncompress", v, v[1].i, 15); }
STD(gzinflate) { return unsqueeze(th, "gzinflate", v, v[1].i, -15); }
STD(gzdecode) { return unsqueeze(th, "gzdecode", v, v[1].i, 31); }
STD(zlib_decode) { return unsqueeze(th, "zlib_decode", v, v[1].i, 47); }

// ------------------------------------------------------------------------------------ the tables

static const StdConst *curl_const(const char *name, size_t n) { // CURLOPT_...: curl has the names
    static _Thread_local StdConst c;
    char b[64];
    if (n < 9 || n >= 8 + sizeof b || strncmp(name, "CURLOPT_", 8)) return NULL;
    memcpy(b, name + 8, n - 8);
    b[n - 8] = 0;
    const struct curl_easyoption *o = curl_easy_option_by_name(b);
    if (!o) o = ci_curl_easy_option_by_name(b);
    if (!o || strcmp(o->name, b)) return NULL;
    c = (StdConst){o->name, INT(o->id), NULL};
    return &c;
}
static const StdConst stdx_consts[] = {
    #define ZIP(name, n) {"ZipArchive." #name, {.i = n, .t = T_INT}, NULL}
    ZIP(CREATE, 1), ZIP(EXCL, 2), ZIP(CHECKCONS, 4), ZIP(OVERWRITE, 8), ZIP(RDONLY, 16), ZIP(FL_NOCASE, 1), ZIP(FL_NODIR, 2), ZIP(CM_DEFAULT, -1), ZIP(CM_STORE, 0), ZIP(CM_DEFLATE, 8), ZIP(CM_BZIP2, 12), ZIP(CM_LZMA, 14), ZIP(CM_ZSTD, 93), ZIP(CM_XZ, 95),
    ZIP(ER_OK, 0), ZIP(ER_READ, 5), ZIP(ER_WRITE, 6), ZIP(ER_NOENT, 9), ZIP(ER_EXISTS, 10), ZIP(ER_NOZIP, 19),
    {"DNS_A", {.i = 1, .t = T_INT}, NULL}, {"DNS_NS", {.i = 2, .t = T_INT}, NULL}, {"DNS_CNAME", {.i = 16, .t = T_INT}, NULL}, {"DNS_SOA", {.i = 32, .t = T_INT}, NULL}, {"DNS_PTR", {.i = 2048, .t = T_INT}, NULL}, {"DNS_HINFO", {.i = 4096, .t = T_INT}, NULL},
    {"DNS_CAA", {.i = 8192, .t = T_INT}, NULL}, {"DNS_MX", {.i = 16384, .t = T_INT}, NULL}, {"DNS_TXT", {.i = 32768, .t = T_INT}, NULL}, {"DNS_SRV", {.i = 33554432, .t = T_INT}, NULL}, {"DNS_NAPTR", {.i = 67108864, .t = T_INT}, NULL},
    {"DNS_AAAA", {.i = 134217728, .t = T_INT}, NULL}, {"DNS_HTTPS", {.i = 1 << 29, .t = T_INT}, NULL}, {"DNS_TLSA", {.i = 1 << 30, .t = T_INT}, NULL}, {"DNS_ANY", {.i = 268435456, .t = T_INT}, NULL}, {"DNS_ALL", {.i = 251721779, .t = T_INT}, NULL},
    {"PDO.PARAM_NULL", {.i = 0, .t = T_INT}, NULL}, {"PDO.PARAM_INT", {.i = 1, .t = T_INT}, NULL}, {"PDO.PARAM_STR", {.i = 2, .t = T_INT}, NULL}, {"PDO.PARAM_LOB", {.i = 3, .t = T_INT}, NULL}, {"PDO.PARAM_BOOL", {.i = 5, .t = T_INT}, NULL}, {"PDO.FETCH_DEFAULT", {.i = 0, .t = T_INT}, NULL}, {"PDO.FETCH_ASSOC", {.i = 2, .t = T_INT}, NULL}, {"PDO.FETCH_NUM", {.i = 3, .t = T_INT}, NULL}, {"PDO.FETCH_BOTH", {.i = 4, .t = T_INT}, NULL}, {"PDO.FETCH_OBJ", {.i = 5, .t = T_INT}, NULL}, {"PDO.FETCH_COLUMN", {.i = 7, .t = T_INT}, NULL}, {"PDO.FETCH_KEY_PAIR", {.i = 12, .t = T_INT}, NULL}, {"PDO.FETCH_GROUP", {.i = 65536, .t = T_INT}, NULL}, {"PDO.FETCH_UNIQUE", {.i = 196608, .t = T_INT}, NULL}, {"PDO.ATTR_TIMEOUT", {.i = 2, .t = T_INT}, NULL}, {"PDO.ATTR_ERRMODE", {.i = 3, .t = T_INT}, NULL}, {"PDO.ATTR_SERVER_VERSION", {.i = 4, .t = T_INT}, NULL}, {"PDO.ATTR_CLIENT_VERSION", {.i = 5, .t = T_INT}, NULL}, {"PDO.ATTR_DRIVER_NAME", {.i = 16, .t = T_INT}, NULL}, {"PDO.ATTR_DEFAULT_FETCH_MODE", {.i = 19, .t = T_INT}, NULL}, {"PDO.ERRMODE_EXCEPTION", {.i = 2, .t = T_INT}, NULL},
#define K(name, n) {#name, INT(n), NULL}
    K(YAML_ANY_ENCODING, 0), K(YAML_UTF8_ENCODING, 1), K(YAML_UTF16LE_ENCODING, 2), K(YAML_UTF16BE_ENCODING, 3), K(YAML_ANY_BREAK, 0), K(YAML_CR_BREAK, 1), K(YAML_LN_BREAK, 2), K(YAML_CRLN_BREAK, 3),
    K(STDIN, 0), K(STDOUT, 1), K(STDERR, 2), K(SEEK_SET, 0), K(SEEK_CUR, 1), K(SEEK_END, 2), K(FILE_USE_INCLUDE_PATH, 1), K(FILE_IGNORE_NEW_LINES, 2), K(FILE_SKIP_EMPTY_LINES, 4), K(FILE_APPEND, 8), K(LOCK_SH, 1), K(LOCK_EX, 2), K(LOCK_UN, 3), K(LOCK_NB, 4),
    K(PATHINFO_DIRNAME, 1), K(PATHINFO_BASENAME, 2), K(PATHINFO_EXTENSION, 4), K(PATHINFO_FILENAME, 8), K(PATHINFO_ALL, 15), K(SCANDIR_SORT_ASCENDING, 0), K(SCANDIR_SORT_DESCENDING, 1), K(SCANDIR_SORT_NONE, 2), K(FNM_NOESCAPE, 1), K(FNM_PATHNAME, 2), K(FNM_PERIOD, 4), K(FNM_CASEFOLD, 16),
    K(GLOB_MARK, 8), K(GLOB_NOCHECK, 16), K(GLOB_NOSORT, 32), K(GLOB_BRACE, 128), K(GLOB_ONLYDIR, 1073741824), K(STREAM_CLIENT_CONNECT, 4), K(STREAM_SERVER_BIND, 4), K(STREAM_SERVER_LISTEN, 8), K(STREAM_SHUT_RD, 0), K(STREAM_SHUT_WR, 1), K(STREAM_SHUT_RDWR, 2),
    K(STREAM_CRYPTO_METHOD_ANY_CLIENT, 127), K(STREAM_CRYPTO_METHOD_TLS_CLIENT, 121), K(STREAM_CRYPTO_METHOD_TLSv1_2_CLIENT, 33), K(STREAM_CRYPTO_METHOD_TLSv1_3_CLIENT, 65),
    K(STREAM_CRYPTO_METHOD_ANY_SERVER, 126), K(STREAM_CRYPTO_METHOD_TLS_SERVER, 120), K(STREAM_CRYPTO_METHOD_TLSv1_2_SERVER, 32), K(STREAM_CRYPTO_METHOD_TLSv1_3_SERVER, 64),
    {"PHP_BINARY", {.t = T_FN}, "_binary"}, {"DIRECTORY_SEPARATOR", {.t = T_STR}, SLASH}, {"PHP_OS_FAMILY", {.t = T_STR}, FAMILY}, {"PATH_SEPARATOR", {.t = T_STR}, *SLASH == '/' ? ":" : ";"},
    K(PREG_PATTERN_ORDER, 1), K(PREG_SET_ORDER, 2), K(PREG_OFFSET_CAPTURE, 256), K(PREG_UNMATCHED_AS_NULL, 512), K(PREG_SPLIT_NO_EMPTY, 1), K(PREG_SPLIT_DELIM_CAPTURE, 2), K(PREG_SPLIT_OFFSET_CAPTURE, 4), K(PREG_GREP_INVERT, 1), K(PREG_NO_ERROR, 0),
    K(PREG_INTERNAL_ERROR, 1), K(PREG_BACKTRACK_LIMIT_ERROR, 2), K(PREG_RECURSION_LIMIT_ERROR, 3), K(PREG_BAD_UTF8_ERROR, 4), K(PREG_BAD_UTF8_OFFSET_ERROR, 5), K(PREG_JIT_STACKLIMIT_ERROR, 6), K(MB_CASE_UPPER, 0), K(MB_CASE_LOWER, 1), K(MB_CASE_TITLE, 2),
    K(CURLOPT_RETURNTRANSFER, 19913), K(CURLOPT_BINARYTRANSFER, 19914), K(CURLOPT_SAFE_UPLOAD, -1), K(ZLIB_ENCODING_RAW, -15), K(ZLIB_ENCODING_GZIP, 31), K(ZLIB_ENCODING_DEFLATE, 15), K(FORCE_GZIP, 31), K(FORCE_DEFLATE, 15), // the other CURLOPT_: see std_const()
#define C(name) {#name, INT(name), NULL}
    C(CURLFOLLOW_ALL), C(CURLFOLLOW_OBEYCODE), C(CURLFOLLOW_FIRSTONLY), C(CURLE_ABORTED_BY_CALLBACK), C(CURLE_BAD_CALLING_ORDER), C(CURLE_BAD_CONTENT_ENCODING), C(CURLE_BAD_DOWNLOAD_RESUME), C(CURLE_BAD_FUNCTION_ARGUMENT),
    C(CURLE_BAD_PASSWORD_ENTERED), C(CURLE_COULDNT_CONNECT), C(CURLE_COULDNT_RESOLVE_HOST), C(CURLE_COULDNT_RESOLVE_PROXY), C(CURLE_FAILED_INIT), C(CURLE_FILE_COULDNT_READ_FILE), C(CURLE_FTP_ACCESS_DENIED),
    C(CURLE_FTP_BAD_DOWNLOAD_RESUME), C(CURLE_FTP_CANT_GET_HOST), C(CURLE_FTP_CANT_RECONNECT), C(CURLE_FTP_COULDNT_GET_SIZE), C(CURLE_FTP_COULDNT_RETR_FILE), C(CURLE_FTP_COULDNT_SET_ASCII), C(CURLE_FTP_COULDNT_SET_BINARY),
    C(CURLE_FTP_COULDNT_STOR_FILE), C(CURLE_FTP_COULDNT_USE_REST), C(CURLE_FTP_PARTIAL_FILE), C(CURLE_FTP_PORT_FAILED), C(CURLE_FTP_QUOTE_ERROR), C(CURLE_FTP_USER_PASSWORD_INCORRECT), C(CURLE_FTP_WEIRD_227_FORMAT),
    C(CURLE_FTP_WEIRD_PASS_REPLY), C(CURLE_FTP_WEIRD_PASV_REPLY), C(CURLE_FTP_WEIRD_SERVER_REPLY), C(CURLE_FTP_WEIRD_USER_REPLY), C(CURLE_FTP_WRITE_ERROR), C(CURLE_FUNCTION_NOT_FOUND), C(CURLE_GOT_NOTHING), C(CURLE_HTTP_NOT_FOUND),
    C(CURLE_HTTP_PORT_FAILED), C(CURLE_HTTP_POST_ERROR), C(CURLE_HTTP_RANGE_ERROR), C(CURLE_HTTP_RETURNED_ERROR), C(CURLE_LIBRARY_NOT_FOUND), C(CURLE_MALFORMAT_USER), C(CURLE_OK), C(CURLE_OPERATION_TIMEDOUT),
    C(CURLE_OPERATION_TIMEOUTED), C(CURLE_OUT_OF_MEMORY), C(CURLE_PARTIAL_FILE), C(CURLE_READ_ERROR), C(CURLE_RECV_ERROR), C(CURLE_SEND_ERROR), C(CURLE_SHARE_IN_USE), C(CURLE_SSL_CACERT), C(CURLE_SSL_CERTPROBLEM), C(CURLE_SSL_CIPHER),
    C(CURLE_SSL_CONNECT_ERROR), C(CURLE_SSL_ENGINE_NOTFOUND), C(CURLE_SSL_ENGINE_SETFAILED), C(CURLE_SSL_PEER_CERTIFICATE), C(CURLE_SSL_PINNEDPUBKEYNOTMATCH), C(CURLE_TOO_MANY_REDIRECTS), C(CURLE_UNSUPPORTED_PROTOCOL),
    C(CURLE_URL_MALFORMAT), C(CURLE_URL_MALFORMAT_USER), C(CURLE_WRITE_ERROR), C(CURLINFO_CONNECT_TIME), C(CURLINFO_CONTENT_LENGTH_DOWNLOAD), C(CURLINFO_CONTENT_LENGTH_UPLOAD), C(CURLINFO_CONTENT_TYPE), C(CURLINFO_EFFECTIVE_URL),
    C(CURLINFO_FILETIME), C(CURLINFO_HEADER_OUT), C(CURLINFO_HEADER_SIZE), C(CURLINFO_HTTP_CODE), C(CURLINFO_NAMELOOKUP_TIME), C(CURLINFO_PRETRANSFER_TIME), C(CURLINFO_PRIVATE), C(CURLINFO_REDIRECT_COUNT), C(CURLINFO_REDIRECT_TIME),
    C(CURLINFO_REQUEST_SIZE), C(CURLINFO_SIZE_DOWNLOAD), C(CURLINFO_SIZE_UPLOAD), C(CURLINFO_SPEED_DOWNLOAD), C(CURLINFO_SPEED_UPLOAD), C(CURLINFO_SSL_VERIFYRESULT), C(CURLINFO_STARTTRANSFER_TIME), C(CURLINFO_TOTAL_TIME),
    C(CURLINFO_EFFECTIVE_METHOD), C(CURLINFO_CAPATH), C(CURLINFO_CAINFO), C(CURLINFO_HTTPAUTH_USED), C(CURLINFO_PROXYAUTH_USED), C(CURLPROXY_HTTP), C(CURLPROXY_SOCKS4), C(CURLPROXY_SOCKS5), C(CURL_HTTP_VERSION_1_0),
    C(CURL_HTTP_VERSION_1_1), C(CURL_HTTP_VERSION_NONE), C(CURL_NETRC_IGNORED), C(CURL_NETRC_OPTIONAL), C(CURL_NETRC_REQUIRED), C(CURL_SSLVERSION_DEFAULT), C(CURL_SSLVERSION_SSLv2), C(CURL_SSLVERSION_SSLv3), C(CURL_SSLVERSION_TLSv1),
    C(CURL_TIMECOND_IFMODSINCE), C(CURL_TIMECOND_IFUNMODSINCE), C(CURL_TIMECOND_LASTMOD), C(CURL_TIMECOND_NONE), C(CURL_VERSION_ASYNCHDNS), C(CURL_VERSION_CONV), C(CURL_VERSION_DEBUG), C(CURL_VERSION_GSSNEGOTIATE), C(CURL_VERSION_IDN),
    C(CURL_VERSION_IPV6), C(CURL_VERSION_LARGEFILE), C(CURL_VERSION_LIBZ), C(CURL_VERSION_NTLM), C(CURL_VERSION_SPNEGO), C(CURL_VERSION_SSL), C(CURL_VERSION_SSPI), C(CURLAUTH_ANY), C(CURLAUTH_ANYSAFE), C(CURLAUTH_BASIC),
    C(CURLAUTH_DIGEST), C(CURLAUTH_GSSNEGOTIATE), C(CURLAUTH_NONE), C(CURLAUTH_NTLM), C(CURLINFO_HTTP_CONNECTCODE), C(CURLE_FILESIZE_EXCEEDED), C(CURLINFO_HTTPAUTH_AVAIL), C(CURLINFO_RESPONSE_CODE), C(CURLINFO_PROXYAUTH_AVAIL),
    C(CURL_IPRESOLVE_V4), C(CURL_IPRESOLVE_V6), C(CURL_IPRESOLVE_WHATEVER), C(CURLE_FTP_SSL_FAILED), C(CURLINFO_OS_ERRNO), C(CURLINFO_NUM_CONNECTS), C(CURLINFO_SSL_ENGINES), C(CURLINFO_COOKIELIST), C(CURLFTPMETHOD_DEFAULT),
    C(CURLFTPMETHOD_MULTICWD), C(CURLFTPMETHOD_NOCWD), C(CURLFTPMETHOD_SINGLECWD), C(CURLINFO_FTP_ENTRY_PATH), C(CURLE_SSL_CACERT_BADFILE), C(CURLE_SSH), C(CURLUSESSL_ALL), C(CURLUSESSL_CONTROL), C(CURLUSESSL_NONE), C(CURLUSESSL_TRY),
    C(CURLPAUSE_ALL), C(CURLPAUSE_CONT), C(CURLPAUSE_RECV), C(CURLPAUSE_RECV_CONT), C(CURLPAUSE_SEND), C(CURLPAUSE_SEND_CONT), C(CURL_READFUNC_ABORT), C(CURL_READFUNC_PAUSE), C(CURL_WRITEFUNC_PAUSE), C(CURLPROXY_SOCKS4A),
    C(CURLPROXY_SOCKS5_HOSTNAME), C(CURLINFO_REDIRECT_URL), C(CURLINFO_APPCONNECT_TIME), C(CURLINFO_PRIMARY_IP), C(CURLINFO_CERTINFO), C(CURL_REDIR_POST_301), C(CURL_REDIR_POST_302), C(CURL_REDIR_POST_ALL), C(CURLAUTH_DIGEST_IE),
    C(CURLINFO_CONDITION_UNMET), C(CURLPROTO_ALL), C(CURLPROTO_DICT), C(CURLPROTO_FILE), C(CURLPROTO_FTP), C(CURLPROTO_FTPS), C(CURLPROTO_HTTP), C(CURLPROTO_HTTPS), C(CURLPROTO_SCP), C(CURLPROTO_SFTP), C(CURLPROTO_TFTP),
    C(CURLPROXY_HTTP_1_0), C(CURL_VERSION_CURLDEBUG), C(CURLPROTO_IMAP), C(CURLPROTO_IMAPS), C(CURLPROTO_POP3), C(CURLPROTO_POP3S), C(CURLPROTO_SMTP), C(CURLPROTO_SMTPS), C(CURLINFO_LOCAL_IP), C(CURLINFO_LOCAL_PORT),
    C(CURLINFO_PRIMARY_PORT), C(CURLPROTO_GOPHER), C(CURLAUTH_ONLY), C(CURL_VERSION_TLSAUTH_SRP), C(CURLSSLOPT_ALLOW_BEAST), C(CURL_REDIR_POST_303), C(CURL_HTTP_VERSION_2_0), C(CURL_VERSION_HTTP2), C(CURL_SSLVERSION_TLSv1_0),
    C(CURL_SSLVERSION_TLSv1_1), C(CURL_SSLVERSION_TLSv1_2), C(CURLHEADER_SEPARATE), C(CURLHEADER_UNIFIED), C(CURLAUTH_NEGOTIATE), C(CURL_VERSION_GSSAPI), C(CURLPROTO_SMB), C(CURLPROTO_SMBS), C(CURL_VERSION_KERBEROS5),
    C(CURL_VERSION_UNIX_SOCKETS), C(CURL_HTTP_VERSION_2), C(CURLSSLOPT_NO_REVOKE), C(CURL_HTTP_VERSION_2TLS), C(CURL_VERSION_PSL), C(CURL_HTTP_VERSION_2_PRIOR_KNOWLEDGE), C(CURLINFO_HTTP_VERSION), C(CURLE_WEIRD_SERVER_REPLY),
    C(CURL_SSLVERSION_TLSv1_3), C(CURL_VERSION_HTTPS_PROXY), C(CURLINFO_PROTOCOL), C(CURLINFO_PROXY_SSL_VERIFYRESULT), C(CURLINFO_SCHEME), C(CURLPROXY_HTTPS), C(CURL_SSLVERSION_MAX_DEFAULT), C(CURL_SSLVERSION_MAX_NONE),
    C(CURL_SSLVERSION_MAX_TLSv1_0), C(CURL_SSLVERSION_MAX_TLSv1_1), C(CURL_SSLVERSION_MAX_TLSv1_2), C(CURL_SSLVERSION_MAX_TLSv1_3), C(CURLAUTH_GSSAPI), C(CURLINFO_CONTENT_LENGTH_DOWNLOAD_T), C(CURLINFO_CONTENT_LENGTH_UPLOAD_T),
    C(CURLINFO_SIZE_DOWNLOAD_T), C(CURLINFO_SIZE_UPLOAD_T), C(CURLINFO_SPEED_DOWNLOAD_T), C(CURLINFO_SPEED_UPLOAD_T), C(CURL_VERSION_MULTI_SSL), C(CURL_VERSION_BROTLI), C(CURLINFO_FILETIME_T), C(CURLAUTH_BEARER),
    C(CURLINFO_QUEUE_TIME_T), C(CURLINFO_APPCONNECT_TIME_T), C(CURLINFO_CONNECT_TIME_T), C(CURLINFO_NAMELOOKUP_TIME_T), C(CURLINFO_PRETRANSFER_TIME_T), C(CURLINFO_REDIRECT_TIME_T), C(CURLINFO_STARTTRANSFER_TIME_T),
    C(CURLINFO_TOTAL_TIME_T), C(CURLINFO_USED_PROXY), C(CURLINFO_POSTTRANSFER_TIME_T), C(CURLINFO_CONN_ID), C(CURLINFO_SIZE_DELIVERED), C(CURL_VERSION_ALTSVC), C(CURL_VERSION_HTTP3), C(CURLINFO_RETRY_AFTER), C(CURL_HTTP_VERSION_3),
    C(CURLSSLOPT_NO_PARTIALCHAIN), C(CURLSSLOPT_REVOKE_BEST_EFFORT), C(CURLPROTO_MQTT), C(CURLSSLOPT_NATIVE_CA), C(CURL_VERSION_UNICODE), C(CURL_VERSION_ZSTD), C(CURLE_PROXY), C(CURLINFO_PROXY_ERROR), C(CURL_VERSION_HSTS),
    C(CURLAUTH_AWS_SIGV4), C(CURLINFO_REFERER), C(CURL_VERSION_GSASL), C(CURLSSLOPT_AUTO_CLIENT_CERT), C(CURL_HTTP_VERSION_3ONLY),
#undef C
#undef K
#define K(name, text) {#name, {.t = T_STR}, text}
    K(DATE_ATOM, "Y-m-d\\TH:i:sP"), K(DATE_COOKIE, "l, d-M-Y H:i:s T"), K(DATE_ISO8601, "Y-m-d\\TH:i:sO"), K(DATE_ISO8601_EXPANDED, "X-m-d\\TH:i:sP"), K(DATE_RFC822, "D, d M y H:i:s O"), K(DATE_RFC850, "l, d-M-y H:i:s T"),
    K(DATE_RFC1036, "D, d M y H:i:s O"), K(DATE_RFC1123, "D, d M Y H:i:s O"), K(DATE_RFC7231, "D, d M Y H:i:s \\G\\M\\T"), K(DATE_RFC2822, "D, d M Y H:i:s O"), K(DATE_RFC3339, "Y-m-d\\TH:i:sP"), K(DATE_RFC3339_EXTENDED, "Y-m-d\\TH:i:s.vP"),
    K(DATE_RSS, "D, d M Y H:i:s O"), K(DATE_W3C, "Y-m-d\\TH:i:sP"),
#undef K
};
#define PH(...) {#__VA_ARGS__, NULL}
static const Std stdx_fns[] = {
    // hashes
    {"md5(string $string, bool $binary = false): string", f_md5}, {"sha1(string $string, bool $binary = false): string", f_sha1}, {"crc32(string $string): int", f_crc32}, {"hash(string $algo, string $data, bool $binary = false): string", f_hash},
    // the network
    {"!curl_init(?string $url = null): object", f_curl_init}, {"!curl_impersonate_init(?string $url = null, string $browser = \"chrome\", bool $headers = true): object", f_curl_impersonate_init}, {"!curl_setopt(mixed $handle, int $option, mixed $value): bool", f_curl_setopt}, {"!curl_setopt_array(mixed $handle, array $options): bool", f_curl_setopt_array},
    {"!curl_copy_handle(mixed $handle): object", f_curl_copy_handle}, {"!curl_reset(mixed $handle): void", f_curl_reset}, {"!curl_errno(mixed $handle): int", f_curl_errno}, {"!curl_error(mixed $handle): string", f_curl_error},
    {"curl_strerror(int $error_code): string", f_curl_strerror}, {"!curl_pause(mixed $handle, int $flags): int", f_curl_pause}, {"!curl_escape(mixed $handle, string $string): string|false", f_curl_escape},
    {"!curl_unescape(mixed $handle, string $string): string|false", f_curl_unescape}, {"!curl_getinfo(mixed $handle, ?int $option = null): mixed", f_curl_getinfo}, {"!curl_version(): array", f_curl_version},
    {"!_curl_begin(mixed $handle): bool", f__curl_begin}, {"!_curl_next(mixed $handle): ?array", f__curl_next}, {"!_curl_said(mixed $handle, mixed $answer): bool", f__curl_said}, {"!_curl_end(mixed $handle): string|bool", f__curl_end},
    PH(fn curl_exec($handle) {
        if (!_curl_begin($handle)) return false;
        try {
            while ($e = _curl_next($handle)) {
                [$f, $file, $x] = $e;
                if (is_array($x)) $r = $f ? $f($handle, ...$x) : 0;
                elseif (is_int($x)) $r = $f ? $f($handle, $file, $x) : fread($file, $x);
                elseif ($f) $r = $f($handle, $x);
                elseif ($file !== null) $r = fwrite($file, $x);
                else { echo $x; $r = strlen($x) }
                if (!_curl_said($handle, $r)) break
            }
        } finally { $r = _curl_end($handle) }
        return $r
    }),
    PH(fn curl_close($handle) => null),
    PH(fn CURLFile($filename, $mime_type = null, $posted_filename = null) => ["type": "CURLFile", "name": $filename, "mime": $mime_type ?? "", "postname": $posted_filename ?? ""]),
    PH(fn curl_file_create($filename, $mime_type = null, $posted_filename = null) => CURLFile($filename, $mime_type, $posted_filename)),
    PH(fn CURLStringFile($data, $postname, $mime = "application/octet-stream") => ["type": "CURLStringFile", "data": $data, "postname": $postname, "mime": $mime]),
    PH(fn stream_context_create($options = null, $params = null) => $options ?? []),
    {"!http_get_last_response_headers(): ?array", f_http_get_last_response_headers}, {"!http_clear_last_response_headers(): void", f_http_clear_last_response_headers},
    {"!gzcompress(string $data, int $level = -1, int $encoding = 15): string|false", f_gzcompress}, {"!gzdeflate(string $data, int $level = -1, int $encoding = -15): string|false", f_gzcompress},
    {"!gzencode(string $data, int $level = -1, int $encoding = 31): string|false", f_gzcompress}, {"!zlib_encode(string $data, int $encoding, int $level = -1): string|false", f_zlib_encode},
    {"!gzuncompress(string $data, int $max_length = 0): string|false", f_gzuncompress}, {"!gzinflate(string $data, int $max_length = 0): string|false", f_gzinflate},
    {"!gzdecode(string $data, int $max_length = 0): string|false", f_gzdecode}, {"!zlib_decode(string $data, int $max_length = 0): string|false", f_zlib_decode},
    // files
    {"!error_get_last(): ?array", f_error_get_last}, {"!error_clear_last(): void", f_error_clear_last}, {"!_wrong(string $message): bool", f__wrong},
    {"!file_exists(path $filename): bool", f_file_exists}, {"!is_file(path $filename): bool", f_is_file}, {"!is_dir(path $filename): bool", f_is_dir}, {"!is_link(path $filename): bool", f_is_link},
    {"!is_readable(path $filename): bool", f_is_readable}, {"!is_writable(path $filename): bool", f_is_writable}, {"!is_writeable(path $filename): bool", f_is_writable},
    {"!filesize(path $filename): int|false", f_filesize}, {"!filemtime(path $filename): int|false", f_filemtime}, {"!fileatime(path $filename): int|false", f_fileatime}, {"!filectime(path $filename): int|false", f_filectime},
    {"!fileperms(path $filename): int|false", f_fileperms}, {"!fileowner(path $filename): int|false", f_fileowner}, {"!filegroup(path $filename): int|false", f_filegroup}, {"!fileinode(path $filename): int|false", f_fileinode},
    {"!filetype(path $filename): string|false", f_filetype}, {"!stat(path $filename): array|false", f_stat}, {"!lstat(path $filename): array|false", f_lstat},
    {"!unlink(path $filename, mixed $context = null): bool", f_unlink}, {"!rmdir(path $directory, mixed $context = null): bool", f_rmdir}, {"!rename(path $from, path $to, mixed $context = null): bool", f_rename},
    {"!link(path $target, path $link): bool", f_link}, {"!symlink(path $target, path $link): bool", f_symlink}, {"!chmod(path $filename, int $permissions): bool", f_chmod},
    {"!mkdir(path $directory, int $permissions = 511, bool $recursive = false, mixed $context = null): bool", f_mkdir}, {"!touch(path $filename, ?int $mtime = null, ?int $atime = null): bool", f_touch},
    {"!realpath(path $path): string|false", f_realpath}, {"!readlink(path $path): string|false", f_readlink}, {"!scandir(path $directory, int $sorting_order = 0, mixed $context = null): array|false", f_scandir},
    {"!getcwd(): string|false", f_getcwd}, {"!chdir(path $directory): bool", f_chdir}, {"!sys_get_temp_dir(): string", f_sys_get_temp_dir}, {"!tempnam(path $directory, path $prefix): string|false", f_tempnam},
    {"!disk_free_space(path $directory): float|false", f_disk_free_space}, {"!disk_total_space(path $directory): float|false", f_disk_total_space},
    {"basename(string $path, string $suffix = \"\"): string", f_basename}, {"dirname(string $path, int $levels = 1): string", f_dirname}, {"pathinfo(string $path, int $flags = 15): array|string", f_pathinfo},
    {"fnmatch(path $pattern, path $filename, int $flags = 0): bool", f_fnmatch}, {"!getenv(?string $name = null, bool $local_only = false): array|string|false", f_getenv}, {"!putenv(path $assignment): bool", f_putenv},
    {"!gethostname(): string|false", f_gethostname}, {"php_uname(string $mode = \"a\"): string", f_php_uname}, {"!getmypid(): int|false", f_getmypid}, {"!getrusage(int $mode = 0): array|false", f_getrusage},
    {"!file_get_contents(path $filename, bool $use_include_path = false, mixed $context = null, int $offset = 0, ?int $length = null): string|false", f_file_get_contents},
    {"!file(path $filename, int $flags = 0, mixed $context = null): array|false", f_file}, {"!file_put_contents(path $filename, mixed $data, int $flags = 0, mixed $context = null): int|false", f_file_put_contents},
    {"!copy(path $from, path $to, mixed $context = null): bool", f_copy},
    {"!fopen(path $filename, string $mode, bool $use_include_path = false, mixed $context = null): resource|false", f_fopen}, {"!fclose(resource $stream): bool", f_fclose}, {"!fread(resource $stream, int $length): string|false", f_fread},
    {"!fgets(resource $stream, ?int $length = null): string|false", f_fgets}, {"!fgetc(resource $stream): string|false", f_fgetc}, {"!stream_get_contents(resource $stream, ?int $length = null, int $offset = -1): string|false", f_stream_get_contents},
    {"!fwrite(resource $stream, string $data, ?int $length = null): int|false", f_fwrite}, {"!fputs(resource $stream, string $data, ?int $length = null): int|false", f_fwrite}, {"!feof(resource $stream): bool", f_feof},
    {"!ftell(resource $stream): int|false", f_ftell}, {"!fseek(resource $stream, int $offset, int $whence = 0): int", f_fseek}, {"!rewind(resource $stream): bool", f_rewind}, {"!ftruncate(resource $stream, int $size): bool", f_ftruncate},
    {"!fflush(resource $stream): bool", f_fflush}, {"!fsync(resource $stream): bool", f_fsync}, {"!fstat(resource $stream): array|false", f_fstat}, {"!_binary(): string", f__binary}, {"!_ready(resource $stream): bool", f__ready}, {"!_select(array $streams, ?float $timeout): mixed", f__select}, {"!stream_isatty(resource $stream): bool", f_stream_isatty},
    {"!stream_set_timeout(resource $stream, int $seconds, int $microseconds = 0): bool", f_stream_set_timeout}, {"!stream_get_meta_data(resource $stream): array", f_stream_get_meta_data},
    {"!fputcsv(resource $stream, array $fields, string $separator = \",\", string $enclosure = \"\\\"\", string $escape = \"\\\\\", string $eol = \"\\n\"): int|false", f_fputcsv}, {"is_resource(mixed $value): bool", f_is_resource},
    PH(fn fgetcsv($stream, $length = null, $separator = ",", $enclosure = "\"", $escape = "\\") {
        $l = fgets($stream);
        if ($l === false) return false;
        while (substr_count($l, $enclosure) % 2 && ($more = fgets($stream)) !== false) $l ~= $more;
        $l = preg_replace("/\r?\n$/D", "", $l);
        return $l === "" ? [null] : str_getcsv($l, $separator, $enclosure, $escape)
    }),
    PH(fn readfile($filename) {
        $f = fopen($filename, "r");
        if (!$f) return _wrong(str_replace("fopen(", "readfile(", error_get_last().message));
        $n = 0;
        while (($s = fread($f, 1048576)) !== false && $s !== "") { if ($n) flush(); echo $s; $n += strlen($s) }
        return $n
    }),
    PH(fn hash_file($algo, $filename, $binary = false) { $s = file_get_contents($filename); return $s === false ? false : hash($algo, $s, $binary) }),
    PH(fn md5_file($filename, $binary = false) => hash_file("md5", $filename, $binary)), PH(fn sha1_file($filename, $binary = false) => hash_file("sha1", $filename, $binary)),
    PH(fn fpassthru($stream) { $n = 0; while (($s = fread($stream, 65536)) !== false && $s !== "") { echo $s; $n += strlen($s) } return $n }),
    PH(fn stream_copy_to_stream($from, $to, $length = null, $offset = 0) {
        if ($offset > 0) fseek($from, $offset, 1);
        $n = 0;
        while ($length === null || $n < $length) {
            $s = fread($from, $length === null ? 65536 : min(65536, $length - $n));
            if ($s === false || $s === "") break;
            if (fwrite($to, $s) === false) return false;
            $n += strlen($s)
        }
        return $n
    }),
    PH(fn tmpfile() => fopen("php://temp", "w+")),
    PH(fn readline($prompt = null) { if ($prompt !== null) { echo $prompt; flush() } $l = fgets(0); return $l === false ? false : rtrim($l, "\r\n") }),
    PH(fn _braces($p) {
        if (!preg_match("/^(.*?)\\{([^{}]*)\\}(.*)$/sD", $p, ref $m)) return [$p];
        $r = [];
        foreach (explode(",", $m[2]) as $x) foreach (_braces($m[1] ~ $x ~ $m[3]) as $y) $r[] = $y;
        return $r
    }),
    PH(fn glob($pattern, $flags = 0) {
        $all = [];
        foreach ($flags & 128 ? _braces($pattern) : [$pattern] as $one) {
            $found = [""]; $parts = explode("/", $one); $last = count($parts) - 1;
            foreach ($parts as $i: $p) {
                $next = [];
                foreach ($found as $d) {
                    $names = strpbrk($p, "*?[") === false ? [$p] : (scandir($d === "" ? "." : $d) ?: []);
                    foreach ($names as $name) {
                        if (count($names) > 1 && !fnmatch($p, $name, 4)) continue;
                        $f = $d ~ $name;
                        if ($i < $last ? $f === "" || is_dir($f) : file_exists($f) && (!($flags & 1073741824) || is_dir($f))) $next[] = $i < $last ? $f ~ "/" : ($flags & 8 && is_dir($f) ? $f ~ "/" : $f)
                    }
                }
                $found = $next
            }
            foreach ($found as $f) $all[] = $f
        }
        return $all || !($flags & 16) ? $all : [$pattern]
    }),
    // sockets
    {"!_resolve(path $host, int $family = 0): array", f__resolve}, {"!_connect(path $host, int $port, ?float $timeout): mixed", f__connect}, {"!_listen(path $host, int $port): mixed", f__listen},
    {"!_accept(resource $socket, ?float $timeout): mixed", f__accept}, {"!stream_socket_get_name(resource $socket, bool $remote): string|false", f_stream_socket_get_name},
    {"!stream_socket_shutdown(resource $stream, int $mode): bool", f_stream_socket_shutdown},
    {"!_tls(resource $stream, ?array $options, bool $server, int $how, string $name = \"\", ?float $timeout = null, int $method = 0): mixed", f__tls},
    PH(fn _address($a) {
        $p = strpos($a, "://"); $kind = $p === false ? "tcp" : substr($a, 0, $p); $a = $p === false ? $a : substr($a, $p + 3);
        if ($kind === "unix") return [$a, -1, 0];
        $c = strrpos($a, ":"); $tls = ["tcp": 0, "tls": 96, "ssl": 96, "tlsv1.2": 32, "tlsv1.3": 64][$kind] ?? null; // which versions
        return $tls !== null && $c !== false ? [trim(substr($a, 0, $c), "[]"), intval(substr($a, $c + 1)), $tls] : null
    }),
    PH(fn stream_socket_client($address, ref $error_code = null, ref $error_message = null, $timeout = null, $flags = 4, $context = null) {
        $error_code = 0; $error_message = "";
        $to = _address($address); $r = [0, $to ? "the name has no address" : "expected tcp://host:port, tls://host:port or unix://path"];
        foreach (!$to ? [] : ($to[1] < 0 ? [$to[0]] : _resolve($to[0])) as $ip) {
            try { $r = _connect($ip, $to[1], $timeout) } catch (TimeoutError $e) { $r = [110, "Connection timed out"] }
            if (!is_object($r)) continue;
            if ($to[1] < 0) return $r;
            try { if (_tls($r, $context.ssl ?? null, false, $to[2] ? 2 : 0, $to[0], $timeout, $to[2] % 96)) return $r; $r = [0, error_get_last().message] } catch (TimeoutError $e) { $r = [110, "Connection timed out"] }
            break
        }
        $error_code = $r[0]; $error_message = $r[1];
        return _wrong("stream_socket_client(): Unable to connect to $address ($error_message)")
    }),
    PH(fn fsockopen($hostname, $port = -1, ref $error_code = null, ref $error_message = null, $timeout = null) => stream_socket_client($port < 0 ? $hostname : "$hostname:$port", ref $error_code, ref $error_message, $timeout)),
    PH(fn stream_socket_server($address, ref $error_code = null, ref $error_message = null, $flags = 12, $context = null) {
        $error_code = 0; $error_message = "";
        $to = _address($address); $r = [0, $to ? "the name has no address" : "expected tcp://host:port, tls://host:port or unix://path"];
        $ip = !$to ? null : ($to[1] < 0 ? $to[0] : (_resolve($to[0])[0] ?? null));
        if ($ip !== null) $r = _listen($ip, $to[1]);
        $ssl = $context.ssl ?? null; if ($to && $to[2] % 96) $ssl = [...($ssl ?? []), "crypto_method": $to[2]];
        if (is_object($r)) { if ((!$ssl && !$to[2]) || _tls($r, $ssl, true, $to[2] ? 1 : 0)) return $r; $r = [0, error_get_last().message] }
        $error_code = $r[0]; $error_message = $r[1];
        return _wrong("stream_socket_server(): Unable to connect to $address ($error_message)")
    }),
    PH(fn stream_socket_accept($socket, $timeout = null, ref $peer_name = null) {
        try { $s = _accept($socket, $timeout) } catch (TimeoutError $e) { return _wrong("stream_socket_accept(): Accept failed: Connection timed out") }
        if ($s) $peer_name = stream_socket_get_name($s, true);
        return $s
    }),
    // $context is ours: for a socket that was made without. For one that listens it changes the certificate of who comes from now on
    PH(fn stream_socket_enable_crypto($stream, $enable, $crypto_method = null, $session_stream = null, $context = null) {
        if (!$enable) return _wrong("stream_socket_enable_crypto(): it stays until the stream is closed");
        try { return _tls($stream, $context.ssl ?? null, $crypto_method !== null && !($crypto_method & 1), 2, "", 60.0, $crypto_method ?? 0) } catch (TimeoutError $e) { return _wrong("stream_socket_enable_crypto(): SSL: Connection timed out") }
    }),
    PH(fn gethostbynamel($hostname) { $r = _resolve($hostname, 4); return $r ? array_values(array_unique($r)) : false }),
    PH(fn gethostbyname($hostname) => _resolve($hostname, 4)[0] ?? $hostname),
    {"!_dns(string $name, string $type): mixed", f__dns}, {"!dns_options(array $options): bool", f_dns_options}, // servers, tcp, timeout, tries
    PH(fn dns_get_record($hostname, $type = 268435456, ref $authoritative_name_servers = null, ref $additional_records = null, $raw = false) { // each type is a question, all at the same time: nobody answers to ANY any more
        $all = $two = $three = $wait = [];
        $names = ["A": 1, "NS": 2, "CNAME": 16, "SOA": 32, "PTR": 2048, "HINFO": 4096, "CAA": 8192, "MX": 16384, "TXT": 32768, "SRV": 33554432, "NAPTR": 67108864, "AAAA": 134217728, "HTTPS": 536870912, "TLSA": 1073741824];
        if ($raw) $wait[] = runco _dns($hostname, "TYPE$type"); else foreach ($names as $n: $bit) if (($type === 268435456 ? 251721779 : $type) & $bit) $wait[] = runco _dns($hostname, $n);
        foreach ($wait as $w) {
            $r = $w.wait();
            if (!is_array($r)) { $wrong = $r; continue; }
            $all = [...$all, ...$r[0]]; $two = [...$two, ...$r[1]]; $three = [...$three, ...$r[2]];
        }
        $once = fn($l) { $r = $seen = []; foreach ($l as $x) { $k = $x; unset($k.ttl); $k = serialize($k); if (!isset($seen[$k])) { $seen[$k] = true; $r[] = $x } } return $r }; // the same one may come with each answer, a second older
        $all = $once($all); $authoritative_name_servers = $once($two); $additional_records = $once($three);
        return $all || !isset($wrong) ? $all : _wrong("dns_get_record(): " ~ ($wrong ?: "a type that nobody knows"));
    }),
    PH(fn checkdnsrr($hostname, $type = "MX") { $r = _dns($hostname, strtoupper($type)); return is_array($r) && count($r[0]) > 0; }),
    PH(fn dns_check_record($hostname, $type = "MX") => checkdnsrr($hostname, $type)),
    PH(fn getmxrr($hostname, ref $hosts, ref $weights = null) { $r = _dns($hostname, "MX"); $l = is_array($r) ? array_filter($r[0], fn($x) => $x.type === "MX") : []; $hosts = array_column($l, "target"); $weights = array_column($l, "pri"); return count($l) > 0; }),
    PH(fn dns_get_mx($hostname, ref $hosts, ref $weights = null) => getmxrr($hostname, ref $hosts, ref $weights)),
    PH(fn gethostbyaddr($ip) { $r = _dns($ip, ""); return $r === false ? _wrong("gethostbyaddr(): Address is not a valid IPv4 or IPv6 address") : ($r ?? $ip); }),
    // HTTP server and WebSocket
    {"!_http_serve(resource $socket, mixed $function, array $options, bool $helps = false): mixed", f__http_serve}, {"!_http_load(resource $socket): array", f__http_load}, {"!_quic(resource $socket, array $options): mixed", f__quic},
    {"!header(string $header, bool $replace = true, int $response_code = 0): void", f_header}, {"!header_remove(?string $name = null): void", f_header_remove}, {"!headers_list(): array", f_headers_list},
    {"!headers_sent(): bool", f_headers_sent}, {"!http_response_code(int $response_code = 0): int|false", f_http_response_code},
    // $where: a port, an address, a socket that listens, or a connection. If a parent gave us a socket that is the one, whatever the address: the program works alone and under it
    PH(fn http_serve($where, $fn, $options = []) {
        $s = $where; $why = null; $ours = false; $ssl = $options.ssl ?? null; if ($ssl) $ssl = ["alpn_protocols": "h2,http/1.1", ...$ssl];
        if (!is_object($where)) {
            if (($n = getenv("OOTH_LISTEN_HANDLE")) !== false) { putenv("OOTH_LISTEN_HANDLE"); $where = "php://handle/$n"; $s = fopen($where, "r+"); }
            else if (getenv("LISTEN_FDS") && in_array(getenv("LISTEN_PID"), [false, (string)getmypid()])) { putenv("LISTEN_FDS"); $where = "php://fd/3"; $s = fopen($where, "r+"); }
            else $ours = $s = stream_socket_server(is_int($where) ? "[::]:$where" : $where, ref $code, ref $why, 12, $ssl ? ["ssl": $ssl] : null);
        }
        if (!$s || ($ssl && !_tls($s, $why === "" ? null : $ssl, true, 1))) throw error("Error", "http_serve(): unable to listen on " ~ (is_object($where) ? "the socket" : $where) ~ " (" ~ ($why ?: error_get_last().message) ~ ")");
        if ($ssl && ($options.http3 ?? $ours)) { $no = _quic($s, [...$ssl, "alpn_protocols": "h3"]); if ($no !== true && ($options.http3 ?? false)) throw error("Error", "http_serve(): no HTTP/3 (" ~ $no[1] ~ ")") }
        _http_serve($s, $fn, $options)
    }),
    PH(fn setrawcookie($name, $value = "", $expires_or_options = 0, $path = "", $domain = "", $secure = false, $httponly = false) {
        $o = is_array($expires_or_options) ? array_change_key_case($expires_or_options) : ["expires": $expires_or_options, "path": $path, "domain": $domain, "secure": $secure, "httponly": $httponly];
        if ($name === "" || strpbrk($name, "=,; \t\r\n") !== false) throw error("ValueError", "setcookie(): Argument #1 (\$name) cannot be empty or contain special characters");
        $at = $o.expires ?? 0;
        $h = $value === "" ? "Set-Cookie: $name=deleted; expires=Thu, 01 Jan 1970 00:00:01 GMT; Max-Age=0" : "Set-Cookie: $name=$value";
        if ($value !== "" && $at > 0) $h ~= "; expires=" ~ gmdate("D, d M Y H:i:s", $at) ~ " GMT; Max-Age=" ~ max(0, $at - time());
        foreach (["path", "domain"] as $k) if ($o[$k] ?? "") $h ~= "; $k=" ~ $o[$k];
        if ($o.secure ?? false) $h ~= "; secure";
        if ($o.httponly ?? false) $h ~= "; HttpOnly";
        if ($o.samesite ?? "") $h ~= "; SameSite=" ~ $o.samesite;
        header($h, false);
        return !headers_sent()
    }),
    PH(fn setcookie($name, $value = "", $expires_or_options = 0, $path = "", $domain = "", $secure = false, $httponly = false) =>
        setrawcookie($name, rawurlencode($value), $expires_or_options, $path, $domain, $secure, $httponly)),
    {"!_ws_accept(array $request): object", f__ws_accept}, {"!_ws_open(resource $stream): object", f__ws_open}, {"_ws_key(string $key): string", f__ws_key},
    {"!WebSocket.send(object $this, string $data, bool $binary = false): bool", f_ws_send}, {"!WebSocket.recv(object $this, ?float $timeout = null): ?string", f_ws_recv},
    {"!WebSocket.close(object $this, int $code = 1000, string $reason = \"\"): void", f_ws_close}, {"!WebSocket.binary(object $this): bool", f_ws_binary}, {"!WebSocket.closed(object $this): ?array", f_ws_closed},
    PH(fn websocket($from, $headers = [], $context = null) {
        if (is_array($from)) return _ws_accept($from);
        $u = parse_url($from); $host = $u.host ?? ""; $tls = ($u.scheme ?? "") === "wss"; $port = $u.port ?? ($tls ? 443 : 80);
        if (!$tls && ($u.scheme ?? "") !== "ws") throw error("ValueError", "websocket(): expected ws://host/path or wss://host/path");
        $c = stream_socket_client(($tls ? "tls://" : "") ~ "$host:$port", ref $code, ref $why, 30.0, 4, $context);
        if (!$c) throw error("Error", "websocket(): unable to connect to $from ($why)");
        $key = base64_encode(random_bytes(16));
        $h = "GET " ~ ($u.path ?? "/") ~ (isset($u.query) ? "?" ~ $u.query : "") ~ " HTTP/1.1\r\nHost: $host" ~ (isset($u.port) ? ":$port" : "")
            ~ "\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Version: 13\r\nSec-WebSocket-Key: $key\r\n";
        foreach ($headers as $x) $h ~= "$x\r\n";
        stream_set_timeout($c, 30);
        fwrite($c, "$h\r\n");
        $first = rtrim((string)fgets($c)); $accept = "";
        while (($l = rtrim((string)fgets($c))) !== "") if (stripos($l, "sec-websocket-accept:") === 0) $accept = trim(substr($l, 21));
        if (!str_starts_with($first, "HTTP/1.1 101") || $accept !== _ws_key($key)) throw error("Error", "websocket(): $from answered $first");
        return _ws_open($c)
    }),
    // YAML
    {"!jsonata(string $expression, mixed $data = null, array $bindings = []): mixed", f_jsonata}, {"!jsonata_json(string $expression, string $json, array $bindings = []): ?string", f_jsonata_json},
    {"!_yaml_parse(string $input, int $pos): array", f__yaml_parse}, {"!yaml_emit(mixed $data, int $encoding = YAML_ANY_ENCODING, int $linebreak = YAML_ANY_BREAK): string|false", f_yaml_emit},
    PH(fn yaml_parse($input, $pos = 0, ref $ndocs = null) { $r = _yaml_parse($input, $pos); $ndocs = $r[1]; return $r[0] }),
    PH(fn yaml_parse_file($filename, $pos = 0, ref $ndocs = null) { $s = file_get_contents($filename); return $s === false ? false : yaml_parse($s, $pos, ref $ndocs) }),
    PH(fn yaml_parse_url($url, $pos = 0, ref $ndocs = null) => yaml_parse_file($url, $pos, ref $ndocs)),
    PH(fn yaml_emit_file($filename, $data, $encoding = 0, $linebreak = 0) { $s = yaml_emit($data, $encoding, $linebreak); return $s !== false && file_put_contents($filename, $s) !== false }),
    // processes
    {"!_spawn(string|array $command, array $spec, ?string $cwd, ?array $env): array", f__spawn}, {"!proc_close(resource $process): int", f_proc_close}, {"!proc_terminate(resource $process, int $signal = 15): bool", f_proc_terminate},
    {"!proc_get_status(resource $process): array", f_proc_get_status}, {"escapeshellarg(path $arg): string", f_escapeshellarg},
    PH(fn stream_select(ref $read, ref $write = null, ref $except = null, $seconds = null, $microseconds = null) {
        $end = $seconds === null ? null : clock() + $seconds + ($microseconds ?? 0) / 1000000;
        while (!($r = array_filter($read ?? [], fn($s) => _ready($s))) && !$write) {
            try { _select($read ?? [], $end === null ? null : max(0.0, $end - clock())) } catch (TimeoutError $e) { $r = array_filter($read ?? [], fn($s) => _ready($s)); break }
        }
        $read = $r; $except = [];
        return count($r) + count($write ?? [])
    }),
    PH(fn proc_open($command, $descriptor_spec, ref $pipes, $cwd = null, $env_vars = null, $options = null) {
        $spec = [];
        foreach ($descriptor_spec as $i: $d) {
            $spec[$i] = !is_array($d) ? $d : ($d[0] === "pipe" ? $d[1] : ($d[0] === "file" ? fopen($d[1], $d[2]) : ($d[0] === "redirect" ? $spec[$d[1]] : null)));
            if ($spec[$i] === false) return false
        }
        $r = _spawn($command, $spec, $cwd, $env_vars);
        if (!is_object($r[0])) return _wrong("proc_open(): Failed to run the command: " ~ $r[1]);
        $pipes = $r[1];
        return $r[0]
    }),
    PH(fn _piped($command) {
        if ($command === "") throw ["type": "ValueError", "message": "the command must not be empty"];
        $r = _spawn($command, [0, "w", 2], null, null);
        return is_object($r[0]) ? [$r[0], $r[1][1]] : _wrong("Unable to run [$command]: " ~ $r[1])
    }),
    PH(fn exec($command, ref $output = null, ref $result_code = null) {
        $p = _piped($command);
        if (!$p) return false;
        $lines = is_array($output) ? $output : []; $last = "";
        while (($l = fgets($p[1])) !== false) { $last = rtrim($l); $lines[] = $last }
        $output = $lines; $result_code = proc_close($p[0]);
        return $last
    }),
    PH(fn shell_exec($command) { $p = _piped($command); if (!$p) return false; $s = stream_get_contents($p[1]); proc_close($p[0]); return $s === "" ? null : $s }),
    PH(fn system($command, ref $result_code = null) {
        $p = _piped($command);
        if (!$p) return false;
        $last = "";
        while (($l = fgets($p[1])) !== false) { echo $l; flush(); $last = rtrim($l) }
        $result_code = proc_close($p[0]);
        return $last
    }),
    PH(fn passthru($command, ref $result_code = null) { $p = _piped($command); if (!$p) return false; fpassthru($p[1]); $result_code = proc_close($p[0]); return null }),
    // documents
#define X(name, sig) {"!Node." #name "(object $this" sig, d_##name},
    NODE_CALLS(X)
#undef X
#define X(name, sig) {"!TokenList." #name "(object $this" sig, t_##name},
    TOKEN_CALLS(X)
#undef X
    {"!Node.saveHtmlFile(object $this, path $filename): int|false", f_save_html}, {"!Node.saveXmlFile(object $this, path $filename): int|false", f_save_xml},
    {"!HTMLDocument.createEmpty(string $encoding = \"UTF-8\"): object", f_html_empty}, {"!XMLDocument.createEmpty(string $version = \"1.0\", string $encoding = \"UTF-8\"): object", f_xml_empty},
    {"!HTMLDocument.createFromString(string $source, int $options = 0, ?string $overrideEncoding = null): object", f_html_string}, {"!XMLDocument.createFromString(string $source, int $options = 0, ?string $overrideEncoding = null): object", f_xml_string},
    {"!HTMLDocument.createFromFile(path $path, int $options = 0, ?string $overrideEncoding = null): object", f_html_file}, {"!XMLDocument.createFromFile(path $path, int $options = 0, ?string $overrideEncoding = null): object", f_xml_file},
    {"!XPath(object $document, bool $registerNodeNS = true): object", f_XPath}, {"!XPath.registerNamespace(object $this, string $prefix, string $namespace): bool", f_xpath_name},
    {"!XPath.quote(string $str): string", f_xpath_quote},
    {"!XPath.query(object $this, string $expression, ?object $contextNode = null, bool $registerNodeNS = true): array", f_xpath_query},
    {"!XPath.evaluate(object $this, string $expression, ?object $contextNode = null, bool $registerNodeNS = true): mixed", f_xpath_evaluate},
    // files that change
    {"!_watch(array $paths, array $ignore, bool $recursive, float $delay, float $poll): object", f__watch},
    {"!Watcher.next(object $this, ?float $timeout = null): ?array", f_watch_next}, {"!Watcher.close(object $this): void", f_watch_close},
    PH(fn watch($paths, $fn = null, $options = []) {
        $w = _watch((array)$paths, (array)($options.ignore ?? []), $options.recursive ?? true, $options.delay ?? 0.1, $options.poll ?? 0.0);
        if ($fn) runco fn() { while (($l = $w.next()) !== null) foreach ($l as $e) $fn($e) }();
        return $w;
    }),
    // images, with the names of sharp
    {"image(string|array|object $input, array $options = []): object", f_image},
    #define IMAGE(name, sig) {"!Image." #name "(object $this" sig "): object", f_image_##name}
    IMAGE(resize, ", int|array|null $width = null, ?int $height = null, array $options = []"), IMAGE(extract, ", array $area"), IMAGE(extend, ", int|array $by"), IMAGE(trim, ", array $options = []"), IMAGE(rotate, ", int $angle"), IMAGE(flip, ""), IMAGE(flop, ""),
    IMAGE(blur, ", float $sigma = 1.0"), IMAGE(sharpen, ", float $sigma = 1.0"), IMAGE(greyscale, ""), {"!Image.grayscale(object $this): object", f_image_greyscale}, IMAGE(negate, ""), IMAGE(gamma, ", float $gamma = 2.2"), IMAGE(linear, ", float $a = 1.0, float $b = 0.0"),
    IMAGE(modulate, ", array $options"), IMAGE(composite, ", array $images"), IMAGE(flatten, ", array $options = []"), IMAGE(removeAlpha, ""), IMAGE(ensureAlpha, ""), IMAGE(clone, ""),
    IMAGE(jpeg, ", array $options = []"), IMAGE(png, ", array $options = []"), IMAGE(webp, ", array $options = []"), IMAGE(avif, ", array $options = []"), IMAGE(gif, ", array $options = []"), IMAGE(tiff, ", array $options = []"), IMAGE(raw, ""), IMAGE(toFormat, ", string $format, array $options = []"),
    #undef IMAGE
    {"!Image.toBuffer(object $this): string", f_image_toBuffer}, {"!Image.toFile(object $this, path $path): array", f_image_toFile}, {"!Image.metadata(object $this): array", f_image_metadata},
    {"!cc(mixed $source): array", f_cc},
    // archives: the methods of PHP, for all the formats. Names and where they are, what is new, and close() writes
    {"!_pack_read(path $path, ?string $password = null, ?array $want = null, ?string $to = null): array|string|bool", f__pack_read},
    {"!_pack_write(path $path, ?string $password, array $list, ?string $from, ?string $old, int $format, int $filter): string|bool", f__pack_write},
    PH(fn ZipArchive(): _ZipArchive => ["filename": "", "numFiles": 0, "lastId": -1, "status": 0, "why": "", "list": [], "names": [], "next": 0, "changed": false, "from": null, "format": 0, "filter": 0, "password": null, "key": null]
        fn _ZipArchive.count() => $this.numFiles), // a type is there with its first method
    PH(fn _zip_wrong(ref $z, $status, $why) { $z.status = $status; $z.why = $why; return false; }),
    PH(fn _zip_put(ref $z, $name, $e) {
        $i = $z.names[$name] ?? $z.next++;
        $e.name = $name;
        $z.list[$i] = $e; $z.names[$name] = $i; $z.lastId = $i; $z.numFiles = $z.next; $z.changed = true;
        return true;
    }),
    PH(fn _zip_set(ref $z, $i, $key, $x) { if (!isset($z.list[$i])) return false; $z.list[$i][$key] = $x; return $z.changed = true; }),
    PH(fn _ZipArchive.open($filename, $flags = 0) {
        $there = file_exists($filename);
        if (!$there && !($flags & 9)) { _zip_wrong(ref $this, 9, "No such file"); return 9; }
        if ($there && $flags & 2) { _zip_wrong(ref $this, 10, "File already exists"); return 10; }
        $there = $there && !($flags & 8) && filesize($filename) > 0;
        $r = $there ? _pack_read($filename, $this.password) : ["list": [], "format": 0, "filter": 0];
        if (is_string($r)) { _zip_wrong(ref $this, 19, $r); return 19; }
        $this.filename = $filename; $this.from = $there ? $filename : null; $this.changed = false; $this.status = 0; $this.why = ""; $this.key = null; $this.lastId = -1;
        $this.list = $r.list; $this.format = $r.format; $this.filter = $r.filter; $this.names = array_flip(array_column($r.list, "name")); $this.next = $this.numFiles = count($r.list);
        return true;
    }),
    PH(fn _ZipArchive.close() {
        if ($this.changed) {
            $r = !$this.list ? $this.from === null || unlink($this.from) : _pack_write($this.filename, $this.key, $this.list, $this.from, $this.password, $this.format, $this.filter);
            if ($r !== true) return _zip_wrong(ref $this, 6, $r ?: "Cannot remove the file");
        }
        $this.list = $this.names = []; $this.next = $this.numFiles = 0; $this.changed = false; $this.from = null; $this.filename = "";
        return true;
    }),
    PH(fn _ZipArchive.addFromString($name, $content, $flags = 0) => _zip_put(ref $this, $name, ["data": (string)$content])),
    PH(fn _ZipArchive.addEmptyDir($dirname, $flags = 0) { $n = rtrim($dirname, "/") ~ "/"; return isset($this.names[$n]) ? false : _zip_put(ref $this, $n, []); }),
    PH(fn _ZipArchive.addFile($filepath, $entryname = "") {
        $n = $entryname === "" ? $filepath : $entryname;
        if (is_file($filepath)) return _zip_put(ref $this, $n, ["file": $filepath]);
        if (!is_dir($filepath)) return _zip_wrong(ref $this, 9, "No such file: $filepath");
        $n = trim($n, "/"); $in = $n === "" || $n === "." ? "" : $n ~ "/";
        if ($in !== "" && !isset($this.names[$in])) _zip_put(ref $this, $in, []);
        foreach (scandir($filepath) as $f) if ($f !== "." && $f !== ".." && !$this.addFile("$filepath/$f", "$in$f")) return false;
        return true;
    }),
    PH(fn _ZipArchive.addGlob($pattern, $flags = 0, $options = []) {
        $all = [];
        foreach (glob($pattern, $flags) as $f) {
            $n = $f; $cut = $options.remove_path ?? "";
            if ($options.remove_all_path ?? false) $n = basename($f); else if ($cut !== "" && str_starts_with($f, $cut)) $n = ltrim(substr($f, strlen($cut)), "/\\");
            if (is_file($f) && $this.addFile($f, ($options.add_path ?? "") ~ $n)) $all[] = $f;
        }
        return $all;
    }),
    PH(fn _ZipArchive.getNameIndex($index, $flags = 0) => $this.list[$index].name ?? false),
    PH(fn _ZipArchive.locateName($name, $flags = 0) {
        if (!($flags & 3)) return $this.names[$name] ?? false;
        foreach ($this.list as $i: $e) { $n = $flags & 2 ? basename($e.name) : $e.name; if ($flags & 1 ? !strcasecmp($n, $name) : $n === $name) return $i; }
        return false;
    }),
    PH(fn _ZipArchive.statIndex($index, $flags = 0) {
        $e = $this.list[$index] ?? null;
        if (!$e) return false;
        return ["name": $e.name, "index": $index, "size": $e.size ?? (isset($e.file) ? filesize($e.file) : strlen($e.data ?? "")), "mtime": $e.mtime ?? time(), "mode": $e.mode ?? 0, "link": $e.link ?? null, "encrypted": $e.encrypted ?? false];
    }),
    PH(fn _ZipArchive.statName($name, $flags = 0) => $this.statIndex($this.locateName($name, $flags) ?: ($this.names[$name] ?? -1))),
    PH(fn _ZipArchive.getFromIndex($index, $len = 0, $flags = 0) {
        $e = $this.list[$index] ?? null;
        if (!$e) return false;
        $r = isset($e.at) ? _pack_read($this.from, $this.password, [$e.at: true]) : (isset($e.file) ? file_get_contents($e.file) : [$e.data ?? ""]);
        if (is_array($r)) $r = reset($r); else if (isset($e.at)) return _zip_wrong(ref $this, 5, $r);
        return $len > 0 ? substr($r, 0, $len) : $r;
    }),
    PH(fn _ZipArchive.getFromName($name, $len = 0, $flags = 0) { $i = $this.locateName($name, $flags); return $i === false ? false : $this.getFromIndex($i, $len); }),
    PH(fn _ZipArchive.deleteIndex($index) { if (!isset($this.list[$index])) return false; $n = $this.list[$index].name; unset($this.names[$n]); unset($this.list[$index]); return $this.changed = true; }),
    PH(fn _ZipArchive.deleteName($name) => $this.deleteIndex($this.names[$name] ?? -1)),
    PH(fn _ZipArchive.renameIndex($index, $new_name) {
        if (!isset($this.list[$index]) || isset($this.names[$new_name])) return false;
        $n = $this.list[$index].name; unset($this.names[$n]); $this.names[$new_name] = $index;
        return _zip_set(ref $this, $index, "name", $new_name);
    }),
    PH(fn _ZipArchive.renameName($name, $new_name) => $this.renameIndex($this.names[$name] ?? -1, $new_name)),
    PH(fn _ZipArchive.setMtimeIndex($index, $timestamp, $flags = 0) => _zip_set(ref $this, $index, "mtime", $timestamp)),
    PH(fn _ZipArchive.setMtimeName($name, $timestamp, $flags = 0) => _zip_set(ref $this, $this.names[$name] ?? -1, "mtime", $timestamp)),
    PH(fn _ZipArchive.setCompressionIndex($index, $method, $compflags = 0) => _zip_set(ref $this, $index, "method", $method)),
    PH(fn _ZipArchive.setCompressionName($name, $method, $compflags = 0) => _zip_set(ref $this, $this.names[$name] ?? -1, "method", $method)),
    PH(fn _ZipArchive.setPassword($password) { $this.password = $password; return true; }),
    PH(fn _ZipArchive.encrypt($password) { $this.key = $password; return $this.changed = true; }),
    PH(fn _ZipArchive.getStatusString() => $this.why),
    PH(fn _ZipArchive.extractTo($pathto, $files = null) {
        if ($this.changed) return _zip_wrong(ref $this, 5, "It has changes: close it first");
        $want = [];
        foreach ($files === null ? array_keys($this.names) : (array)$files as $n) { if (!isset($this.names[$n])) return _zip_wrong(ref $this, 9, "No such file: $n"); $e = $this.list[$this.names[$n]]; $want[$e.at] = true; }
        if (!is_dir($pathto) && !mkdir($pathto, 0o777, true)) return _zip_wrong(ref $this, 6, "Cannot make $pathto");
        $r = $want ? _pack_read($this.from, $this.password, $want, realpath($pathto)) : true;
        return $r === true ? true : _zip_wrong(ref $this, 5, $r);
    }),
    {"!bzcompress(string $data, int $block_size = 4, int $work_factor = 0): string|int", f_bzcompress}, {"!bzdecompress(string $data, bool $use_less_memory = false): string|int|false", f_bzdecompress},
    {"!zstd_compress(string $data, int $level = 3): string|false", f_zstd_compress}, {"!zstd_uncompress(string $data): string|false", f_zstd_uncompress}, {"!xzencode(string $data, int $level = 6): string|false", f_xzencode}, {"!xzdecode(string $data): string|false", f_xzdecode},
    {"!brotli_compress(string $data, int $level = 11, int $mode = 0): string|false", f_brotli_compress}, {"!brotli_uncompress(string $data): string|false", f_brotli_uncompress},
    // mail
    {"!mail_parse(string $message): array|false", f_mail_parse}, {"!_mail_build(array $mail, array $data): string|false", f__mail_build},
    {"!mb_decode_mimeheader(string $string): string", f_mb_decode_mimeheader}, {"!mb_encode_mimeheader(string $string): string", f_mb_encode_mimeheader},
    PH(fn mail_build($mail) { // as mail_parse gives it, or simpler
        $data = [];
        foreach ($mail.attachments ?? [] as $i: $a) {
            $data[] = (string)($a.data ?? file_get_contents($a.path));
            $mail.attachments[$i] = ["name": $a.name ?? (isset($a.path) ? basename($a.path) : null), "type": $a.type ?? null, "cid": $a.cid ?? null, "inline": $a.inline ?? false];
        }
        return _mail_build($mail, $data);
    }),
    // PDO
    {"!PDO(string $dsn, ?string $username = null, ?string $password = null, ?array $options = null): mixed", f_PDO}, {"!PDO.exec(object $this, string $statement): int", f_pdo_exec},
    {"!PDO.query(object $this, string $query, ?int $fetchMode = null, mixed $arg = null): mixed", f_pdo_query}, {"!PDO.prepare(object $this, string $query, array $options = []): mixed", f_pdo_prepare},
    {"!PDO.lastInsertId(object $this, ?string $name = null): string", f_pdo_last}, {"!PDO.beginTransaction(object $this): bool", f_pdo_begin}, {"!PDO.commit(object $this): bool", f_pdo_commit},
    {"!PDO.rollBack(object $this): bool", f_pdo_back}, {"!PDO.inTransaction(object $this): bool", f_pdo_in}, {"!PDO.quote(object $this, string $string, int $type = 2): string", f_pdo_quote},
    {"!PDO.getAttribute(object $this, int $attribute): mixed", f_pdo_get}, {"!PDO.setAttribute(object $this, int $attribute, mixed $value): bool", f_pdo_set},
    {"!PDOStatement.execute(object $this, ?array $params = null): bool", f_st_execute}, {"!PDOStatement.bindValue(object $this, string|int $param, mixed $value, int $type = 2): bool", f_st_bind},
    {"!PDOStatement.fetch(object $this, int $mode = 0): mixed", f_st_fetch}, {"!PDOStatement.fetchAll(object $this, int $mode = 0, mixed $arg = null): array", f_st_all},
    {"!PDOStatement.fetchColumn(object $this, int $column = 0): mixed", f_st_column}, {"!PDOStatement.fetchObject(object $this): mixed", f_st_object},
    {"!PDOStatement.setFetchMode(object $this, int $mode, mixed $arg = null): bool", f_st_mode}, {"!PDOStatement.rowCount(object $this): int", f_st_rows},
    {"!PDOStatement.columnCount(object $this): int", f_st_columns}, {"!PDOStatement.closeCursor(object $this): bool", f_st_close},
    {"!date(string $format, ?int $timestamp = null): string", f_date}, {"!gmdate(string $format, ?int $timestamp = null): string", f_gmdate}, {"!idate(string $format, ?int $timestamp = null): int|false", f_idate},
    {"!strtotime(string $datetime, ?int $baseTimestamp = null): int|false", f_strtotime}, {"checkdate(int $month, int $day, int $year): bool", f_checkdate},
    {"!mktime(int $hour, ?int $minute = null, ?int $second = null, ?int $month = null, ?int $day = null, ?int $year = null): int|false", f_mktime},
    {"!gmmktime(int $hour, ?int $minute = null, ?int $second = null, ?int $month = null, ?int $day = null, ?int $year = null): int|false", f_gmmktime},
    {"!getdate(?int $timestamp = null): array", f_getdate}, {"!localtime(?int $timestamp = null, bool $associative = false): array", f_localtime},
    {"!date_default_timezone_get(): string", f_date_default_timezone_get}, {"!date_default_timezone_set(string $timezoneId): bool", f_date_default_timezone_set}, {"!timezone_identifiers_list(): array", f_timezone_identifiers_list},
    {"!date_parse(string $datetime): array", f_date_parse}, {"!date_parse_from_format(string $format, string $datetime): array", f_date_parse_from_format},
    {"!preg_match(string $pattern, string $subject, mixed &$matches = null, int $flags = 0, int $offset = 0): int|false", f_preg_match}, {"!preg_match_all(string $pattern, string $subject, mixed &$matches = null, int $flags = 0, int $offset = 0): int|false", f_preg_match_all},
    {"!preg_replace(string|array $pattern, string|array $replacement, string|array $subject, int $limit = -1, mixed &$count = null): string|array|null", f_preg_replace}, {"!preg_filter(string|array $pattern, string|array $replacement, string|array $subject, int $limit = -1, mixed &$count = null): string|array|null", f_preg_filter},
    {"!preg_split(string $pattern, string $subject, int $limit = -1, int $flags = 0): array|false", f_preg_split}, {"!preg_grep(string $pattern, array $array, int $flags = 0): array|false", f_preg_grep}, {"preg_quote(string $str, ?string $delimiter = null): string", f_preg_quote},
    {"!preg_last_error(): int", f_preg_last_error}, {"!preg_last_error_msg(): string", f_preg_last_error_msg}, {"!_preg_sets(string $pattern, string $subject, int $limit, int $flags): ?array", f_preg_sets},
    {"mb_strtoupper(string $string, ?string $encoding = null): string", f_mb_strtoupper}, {"mb_strtolower(string $string, ?string $encoding = null): string", f_mb_strtolower}, {"mb_convert_case(string $string, int $mode, ?string $encoding = null): string", f_mb_convert_case},
    {"mb_ucfirst(string $string, ?string $encoding = null): string", f_mb_ucfirst}, {"mb_lcfirst(string $string, ?string $encoding = null): string", f_mb_lcfirst},
    PH(fn preg_replace_callback($pattern, $callback, $subject, $limit = -1, ref $count = null, $flags = 0) {
        $count = 0;
        if (is_array($subject)) {
            $all = [];
            foreach ($subject as $k: $s) { $n = 0; $x = preg_replace_callback($pattern, $callback, $s, $limit, ref $n, $flags); $count += $n; if ($x !== null) $all[$k] = $x }
            return $all
        }
        foreach ((array)$pattern as $p) {
            $all = _preg_sets($p, $subject, $limit, $flags);
            if ($all === null) return null;
            if (!$all) continue;
            $r = ""; $at = 0;
            foreach ($all as $m) { $r = $r ~ substr($subject, $at, $m[0] - $at) ~ $callback($m[2]); $at = $m[1] }
            $subject = $r ~ substr($subject, $at);
            $count += count($all);
        }
        return (string)$subject
    }),
    PH(fn preg_replace_callback_array($pattern, $subject, $limit = -1, ref $count = null, $flags = 0) {
        $count = 0;
        foreach ($pattern as $p: $f) { $n = 0; $subject = preg_replace_callback($p, $f, $subject, $limit, ref $n, $flags); $count += $n; if ($subject === null) return null }
        return $subject
    }),
#undef PH
};
