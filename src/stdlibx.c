// The functions of the library that need the code of others. It is included by ph.c after stdlib.c, and only where those libraries are
// (PH_X). Their sources are in deps/, compiled into the executable: Taskfile.yml says how.

#define PCRE2_CODE_UNIT_WIDTH 8
#define PCRE2_STATIC
#include "pcre2.h"
#include "sqlite3.h"
#include "timelib.h"

struct Stdx { struct Zone *zones; timelib_tzinfo *zone; Value regex; pcre2_match_context *match; pcre2_jit_stack *stack; int wrong; Type *pdo, *query; }; // what each VM has
static struct Stdx *stdx_of(Vm *vm) { struct Std *s = std_of(vm); if (!s->x) s->x = keep(vm, sizeof *s->x); return s->x; }

// --------------------------------------------------------------------------- dates: timelib, as in PHP

typedef struct Zone { struct Zone *next; timelib_tzinfo *tz; } Zone;
static _Thread_local Vm *date_vm; // timelib does not hand it to zone_get
static timelib_tzinfo *zone_get(const char *name, const timelib_tzdb *db, int *error) { // read once
    struct Stdx *x = stdx_of(date_vm);
    for (Zone *z = x->zones; z; z = z->next) if (!cmp_text(z->tz->name, strlen(z->tz->name), name, strlen(name), true)) return z->tz;
    timelib_tzinfo *tz = timelib_parse_tzfile(name, db, error);
    if (tz) { Zone *z = keep(date_vm, sizeof *z); *z = (Zone){x->zones, tz}; x->zones = z; }
    return tz;
}
static timelib_tzinfo *zone_now(Vm *vm) { // the one of date_default_timezone_set
    struct Stdx *x = stdx_of(vm);
    date_vm = vm;
    if (!x->zone) x->zone = zone_get("UTC", timelib_builtin_db(), &(int){0});
    return x->zone;
}
static timelib_time *date_at(Vm *vm, i64 at, bool local) {
    timelib_time *t = timelib_time_ctor();
    if (!local) { timelib_unixtime2gmt(t, at); return t; }
    t->tz_info = zone_now(vm); t->zone_type = TIMELIB_ZONETYPE_ID;
    timelib_unixtime2local(t, at);
    return t;
}
static i64 now_or(Value *v) { return v->t == T_INT ? v->i : (i64)time(NULL); }
static const char *const day_names[] = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};
static const char *const month_names[] = {"January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December"};
static int beat(i64 at) { i64 b = (at % 86400 + 3600) * 10; return (int)((b < 0 ? b + 864000 : b) / 864 % 1000); } // Swatch time
static Value date_text(Vm *vm, Str *format, timelib_time *t, bool local) {
    Str *s = str_new(vm, "", 0);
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
            default: s = str_add(vm, s, &c, 1); continue;
        }
        #undef P
        s = str_puts(vm, s, b);
    }
    if (o) timelib_time_offset_dtor(o);
    timelib_time_dtor(t);
    return STR(s);
}
STD(date) { return date_text(vm, v->s, date_at(vm, now_or(v + 1), true), true); }
STD(gmdate) { return date_text(vm, v->s, date_at(vm, now_or(v + 1), false), false); }
STD(idate) {
    if (v->s->len != 1) RAISE("ValueError", "(): Argument #1 ($format) must be one character");
    if (!strchr("BdhHiILmNosStUwWyYzZ" "jngG", *v->s->s) || *v->s->s == 'S') RAISE("ValueError", "(): Argument #1 ($format) must be a valid date format token");
    Value s = date_text(vm, v->s, date_at(vm, now_or(v + 1), true), true);
    i64 k = strtoll(s.s->s, NULL, 10);
    drop(vm, s);
    return INT(k);
}
static Value date_int(timelib_time *t) { int over; i64 at = timelib_date_to_int(t, &over); timelib_time_dtor(t); return over ? NO : INT(at); }
STD(strtotime) {
    if (!v->s->len) return NO;
    timelib_error_container *errors;
    timelib_time *now = date_at(vm, now_or(v + 1), true), *t = timelib_strtotime(v->s->s, v->s->len, &errors, timelib_builtin_db(), zone_get);
    bool bad = errors->error_count;
    timelib_error_container_dtor(errors);
    if (!bad) { timelib_fill_holes(t, now, TIMELIB_NO_CLONE); timelib_update_ts(t, zone_now(vm)); }
    timelib_time_dtor(now);
    if (bad) { timelib_time_dtor(t); return NO; }
    return date_int(t);
}
static Value make_time(Vm *vm, Value *v, bool local) {
    timelib_time *t = date_at(vm, (i64)time(NULL), local);
    timelib_sll *to[] = {&t->h, &t->i, &t->s, &t->m, &t->d, &t->y};
    for (int i = 0; i < 6; i++) if (v[i].t == T_INT) *to[i] = i < 5 || v[i].i < 0 || v[i].i > 100 ? v[i].i : v[i].i + (v[i].i < 70 ? 2000 : 1900);
    timelib_update_ts(t, local ? zone_now(vm) : NULL);
    return date_int(t);
}
STD(mktime) { return make_time(vm, v, true); }
STD(gmmktime) { return make_time(vm, v, false); }
STD(checkdate) { return BOOL(v[2].i >= 1 && v[2].i <= 32767 && timelib_valid_date(v[2].i, v->i, v[1].i)); }
STD(getdate) {
    i64 at = now_or(v);
    timelib_time *t = date_at(vm, at, true);
    Arr *a = arr_new(vm);
    int day = (int)timelib_day_of_week(t->y, t->m, t->d);
    #define PUT(name, x) arr_put(vm, a, name, x)
    PUT("seconds", INT(t->s)); PUT("minutes", INT(t->i)); PUT("hours", INT(t->h)); PUT("mday", INT(t->d)); PUT("wday", INT(day)); PUT("mon", INT(t->m)); PUT("year", INT(t->y));
    PUT("yday", INT(timelib_day_of_year(t->y, t->m, t->d))); PUT("weekday", str_lit(vm, day_names[day])); PUT("month", str_lit(vm, month_names[t->m - 1]));
    set(vm, arr_slot(vm, a, 0, NULL), INT(at));
    timelib_time_dtor(t);
    return ARR(a);
}
STD(localtime) {
    static const char *const names[] = {"tm_sec", "tm_min", "tm_hour", "tm_mday", "tm_mon", "tm_year", "tm_wday", "tm_yday", "tm_isdst"};
    timelib_time *t = date_at(vm, now_or(v), true);
    i64 x[] = {t->s, t->i, t->h, t->d, t->m - 1, t->y - 1900, timelib_day_of_week(t->y, t->m, t->d), timelib_day_of_year(t->y, t->m, t->d), t->dst};
    Arr *a = arr_new(vm);
    for (int i = 0; i < 9; i++) if (v[1].i) PUT(names[i], INT(x[i])); else arr_push(vm, a, INT(x[i]));
    timelib_time_dtor(t);
    return ARR(a);
}
STD(date_default_timezone_get) { return str_lit(vm, zone_now(vm)->name); }
STD(date_default_timezone_set) {
    zone_now(vm);
    timelib_tzinfo *tz = timelib_timezone_id_is_valid(v->s->s, timelib_builtin_db()) ? zone_get(v->s->s, timelib_builtin_db(), &(int){0}) : NULL;
    if (tz) stdx_of(vm)->zone = tz;
    return BOOL(tz != NULL);
}
STD(timezone_identifiers_list) {
    static const char *const places[] = {"Africa/", "America/", "Antarctica/", "Arctic/", "Asia/", "Atlantic/", "Australia/", "Europe/", "Indian/", "Pacific/", "UTC"};
    const timelib_tzdb *db = timelib_builtin_db();
    int k;
    const timelib_tzdb_index_entry *all = timelib_timezone_identifiers_list(db, &k);
    Arr *a = arr_new(vm);
    for (int i = 0; i < k; i++) if (db->data[all[i].pos + 5] == 1) for (u32 j = 0; j < 11; j++) if (!strncmp(all[i].id, places[j], strlen(places[j]))) { arr_push(vm, a, str_lit(vm, all[i].id)); break; }
    return ARR(a);
}
static Value parsed_date(Vm *vm, timelib_time *t, timelib_error_container *e) {
    Arr *a = arr_new(vm);
    const struct { const char *name; i64 v; } parts[] = {{"year", t->y}, {"month", t->m}, {"day", t->d}, {"hour", t->h}, {"minute", t->i}, {"second", t->s}};
    for (int i = 0; i < 6; i++) PUT(parts[i].name, parts[i].v == TIMELIB_UNSET ? NO : INT(parts[i].v));
    PUT("fraction", t->us == TIMELIB_UNSET ? NO : FLT((double)t->us / 1e6));
    for (int k = 0; k < 2; k++) {
        int many = k ? e->error_count : e->warning_count;
        timelib_error_message *m = k ? e->error_messages : e->warning_messages;
        Arr *l = arr_new(vm);
        for (int i = 0; i < many; i++) set(vm, arr_slot(vm, l, m[i].position, NULL), str_lit(vm, m[i].message));
        PUT(k ? "error_count" : "warning_count", INT(many)); PUT(k ? "errors" : "warnings", ARR(l));
    }
    timelib_error_container_dtor(e);
    PUT("is_localtime", BOOL(t->is_localtime));
    if (t->is_localtime) {
        PUT("zone_type", INT(t->zone_type));
        if (t->zone_type != TIMELIB_ZONETYPE_ID) { PUT("zone", INT(t->z)); PUT("is_dst", BOOL(t->dst)); }
        if (t->zone_type != TIMELIB_ZONETYPE_OFFSET && t->tz_abbr) PUT("tz_abbr", str_lit(vm, t->tz_abbr));
        if (t->zone_type == TIMELIB_ZONETYPE_ID && t->tz_info) PUT("tz_id", str_lit(vm, t->tz_info->name));
    }
    if (t->have_relative) {
        Arr *all = a;
        timelib_rel_time *r = &t->relative;
        a = arr_new(vm);
        PUT("year", INT(r->y)); PUT("month", INT(r->m)); PUT("day", INT(r->d)); PUT("hour", INT(r->h)); PUT("minute", INT(r->i)); PUT("second", INT(r->s));
        if (r->have_weekday_relative) PUT("weekday", INT(r->weekday));
        if (r->have_special_relative && r->special.type == 1) PUT("weekdays", INT(r->special.amount));
        if (r->first_last_day_of) PUT(r->first_last_day_of == 1 ? "first_day_of_month" : "last_day_of_month", YES);
        arr_put(vm, all, "relative", ARR(a));
        a = all;
    }
    timelib_time_dtor(t);
    return ARR(a);
}
STD(date_parse) { timelib_error_container *e; date_vm = vm; timelib_time *t = timelib_strtotime(v->s->s, v->s->len, &e, timelib_builtin_db(), zone_get); return parsed_date(vm, t, e); }
STD(date_parse_from_format) { timelib_error_container *e; date_vm = vm; timelib_time *t = timelib_parse_from_format(v->s->s, v[1].s->s, v[1].s->len, &e, timelib_builtin_db(), zone_get); return parsed_date(vm, t, e); }

#undef PUT

// --------------------------------------------------------------------------- regular expressions: PCRE2, as in PHP. A wrong pattern is an error, not a warning
// Its tables of Unicode also serve the mb_ functions that change case.

typedef struct Regex { pcre2_code *re; pcre2_match_data *found; const char **names; u32 groups; bool utf; } Regex; // names: of each group, or null
typedef struct { Regex *x; Str *s; size_t at, *o; u32 how; int n; } Hunt; // for the matches in s. o: where each group begins and ends, n of them are known
enum { PATTERN_ORDER = 1, SET_ORDER = 2, OFFSETS = 256, AS_NULL = 512, REGEXES = 4096 };
static void regex_free(Vm *vm, struct Stdx *x) {
    if (x->regex.t == T_ARR) EACH(x->regex.a, i, v) { Regex *r = (Regex *)(intptr_t)v->i; pcre2_code_free(r->re); pcre2_match_data_free(r->found); unmem(vm, r->names); unmem(vm, r); }
    set(vm, &x->regex, NIL);
}
static Regex *regex_get(Vm *vm, Str *s) { // NULL: the error is in vm
    struct Stdx *x = stdx_of(vm);
    Value key = STR(s), err = NIL;
    if (x->regex.t == T_ARR) { Value *v = arr_at(x->regex.a, str_hash(s), s); if (v) return (Regex *)(intptr_t)v->i; }
    if (x->regex.t != T_ARR || x->regex.a->count >= REGEXES) { regex_free(vm, x); x->regex = ARR(arr_new(vm)); }
    if (!x->match) {
        x->match = pcre2_match_context_create(NULL);
        pcre2_set_match_limit(x->match, 1000000);
        x->stack = pcre2_jit_stack_create(32 << 10, 1 << 20, NULL);
        if (x->stack) pcre2_jit_stack_assign(x->match, NULL, x->stack);
    }
    #define WRONG(...) do { err = error_new(vm, "ValueError", __VA_ARGS__); goto bad; } while (0)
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
    Regex *r = mem(vm, NULL, sizeof *r);
    u32 named, size;
    PCRE2_SPTR name;
    pcre2_pattern_info(re, PCRE2_INFO_CAPTURECOUNT, &r->groups); r->groups++;
    pcre2_pattern_info(re, PCRE2_INFO_NAMECOUNT, &named); pcre2_pattern_info(re, PCRE2_INFO_NAMEENTRYSIZE, &size); pcre2_pattern_info(re, PCRE2_INFO_NAMETABLE, &name);
    r->re = re; r->found = pcre2_match_data_create_from_pattern(re, NULL); r->utf = how & PCRE2_UTF;
    r->names = mem(vm, NULL, r->groups * sizeof *r->names);
    memset(r->names, 0, r->groups * sizeof *r->names);
    for (; named--; name += size) r->names[name[0] << 8 | name[1]] = (const char *)name + 2;
    set(vm, arr_slot(vm, x->regex.a, str_hash(key.s), key.s), INT((i64)(intptr_t)r));
    return r;
bad:
    set(vm, &vm->err, err);
    vm->failed = true;
    return NULL;
    #undef WRONG
}
static Hunt hunt(Vm *vm, Regex *x, Str *s, size_t at) { stdx_of(vm)->wrong = 0; return (Hunt){.x = x, .s = s, .at = at, .o = pcre2_get_ovector_pointer(x->found), .how = x->utf ? 0 : PCRE2_NO_UTF_CHECK}; }
static bool hunted(Vm *vm, Hunt *h) { // the next match. After an empty one it looks in the same place for one that is not
    struct Stdx *x = stdx_of(vm);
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
static Value cut(Vm *vm, Hunt *h, size_t from, size_t to, i64 flags) { // a piece of the text, with its place if asked. from PCRE2_UNSET: a group that took no part
    bool none = from == PCRE2_UNSET;
    Value s = !none ? TXT(h->s->s + from, to - from) : flags & AS_NULL ? NIL : TXT("", 0);
    if (!(flags & OFFSETS)) return s;
    Arr *a = arr_new(vm);
    arr_push(vm, a, s);
    arr_push(vm, a, INT(none ? -1 : (i64)from));
    return ARR(a);
}
static Value group(Vm *vm, Hunt *h, u32 i, i64 flags) { bool known = i < (u32)h->n; return cut(vm, h, known ? h->o[2 * i] : PCRE2_UNSET, known ? h->o[2 * i + 1] : 0, flags); }
static Value groups(Vm *vm, Hunt *h, i64 flags) {
    Arr *a = arr_new(vm);
    for (u32 i = 0; i < (flags & AS_NULL ? h->x->groups : (u32)h->n); i++) {
        const char *name = h->x->names[i];
        Value v = group(vm, h, i, flags);
        if (name && ((i < (u32)h->n && h->o[2 * i] != PCRE2_UNSET) || !arr_get(a, name))) arr_put(vm, a, name, copy(v)); // with the same name twice, the one that is there
        set(vm, arr_slot(vm, a, a->next, NULL), v);
    }
    const char *mark = (const char *)pcre2_get_mark(h->x->found);
    if (mark) arr_put(vm, a, "MARK", str_lit(vm, mark));
    return ARR(a);
}
static Value preg_find(Vm *vm, Value *v, bool all) {
    Regex *x = regex_get(vm, v->s);
    if (!x) return NIL;
    i64 flags = v[3].i, order = flags & 255, at = v[4].i, len = v[1].s->len, k = 0;
    if (all ? order > SET_ORDER : order != 0) RAISE("ValueError", "(): Argument #4 ($flags) must be a PREG_* constant");
    Arr *r = arr_new(vm);
    at = at < -len ? 0 : at < 0 ? at + len : at;
    if (at > len) { set(vm, v + 2, ARR(r)); stdx_of(vm)->wrong = 1; return NO; }
    Hunt h = hunt(vm, x, v[1].s, (size_t)at);
    bool sets = all && order == SET_ORDER;
    if (all && !sets) for (u32 i = 0; i < x->groups; i++) arr_push(vm, r, ARR(arr_new(vm)));
    while ((all || !k) && hunted(vm, &h)) {
        k++;
        if (sets) arr_push(vm, r, groups(vm, &h, flags));
        else if (all) for (u32 i = 0; i < x->groups; i++) arr_push(vm, r->v[i].a, group(vm, &h, i, flags));
        else { drop(vm, ARR(r)); r = groups(vm, &h, flags).a; }
    }
    if (all && !sets) {
        Arr *named = arr_new(vm);
        for (u32 i = 0; i < x->groups; i++) { if (x->names[i]) arr_put(vm, named, x->names[i], copy(r->v[i])); set(vm, arr_slot(vm, named, named->next, NULL), copy(r->v[i])); }
        drop(vm, ARR(r));
        r = named;
    }
    set(vm, v + 2, ARR(r));
    return stdx_of(vm)->wrong ? NO : INT(k);
}
STD(preg_match) { return preg_find(vm, v, false); }
STD(preg_match_all) { return preg_find(vm, v, true); }
static Str *preg_put(Vm *vm, Str *pattern, Str *with, Str *in, i64 limit, i64 *count) { // NULL: it did not go well. in is dropped
    Regex *x = regex_get(vm, pattern);
    if (!x) { drop(vm, STR(in)); return NULL; }
    Hunt h = hunt(vm, x, in, 0);
    Str *s = NULL;
    size_t last = 0;
    for (; limit && hunted(vm, &h); limit--) {
        s = str_add(vm, s ? s : str_new(vm, "", 0), in->s + last, h.o[0] - last);
        for (const char *p = with->s, *end = p + with->len, *q; p < end; p = q) { // $1 ${1} \1; \\ and \$ are one character
            if (*p == '\\' && p + 1 < end && (p[1] == '\\' || p[1] == '$')) { s = str_add(vm, s, p + 1, 1); q = p + 2; continue; }
            if (*p == '\\' || *p == '$') {
                bool brace = *p == '$' && p + 1 < end && p[1] == '{';
                q = p + 1 + brace;
                if (q < end && is_digit(*q)) {
                    u32 k = (u32)(*q++ - '0');
                    if (q < end && is_digit(*q)) k = k * 10 + (u32)(*q++ - '0');
                    if (!brace || (q < end && *q == '}')) { q += brace; if (k < (u32)h.n && h.o[2 * k] != PCRE2_UNSET) s = str_add(vm, s, in->s + h.o[2 * k], h.o[2 * k + 1] - h.o[2 * k]); continue; }
                }
            }
            for (q = p + 1; q < end && *q != '\\' && *q != '$';) q++;
            s = str_add(vm, s, p, (size_t)(q - p));
        }
        last = h.o[1];
        ++*count;
    }
    if (stdx_of(vm)->wrong) { if (s) drop(vm, STR(s)); drop(vm, STR(in)); return NULL; }
    if (!s) return in;
    s = str_add(vm, s, in->s + last, in->len - last);
    drop(vm, STR(in));
    return s;
}
static Value preg_all(Vm *vm, Value *v, bool filter) {
    if (v->t == T_STR && v[1].t == T_ARR) RAISE("TypeError", "(): Argument #1 ($pattern) must be of type array when argument #2 ($replacement) is an array, string given");
    bool many = v[2].t == T_ARR;
    Value none = TXT("", 0), one = v[2];
    Arr *r = arr_new(vm);
    i64 total = 0;
    for (u32 i = 0; i < (many ? v[2].a->n : 1) && !vm->failed; i++) {
        Value *in = many ? val_at(v[2].a, i) : &one;
        if (in->t == T_UNDEF) continue;
        Str *s = to_str(vm, in);
        i64 k = 0;
        u32 at = 0;
        if (v->t == T_STR) s = preg_put(vm, v->s, v[1].s, s, v[3].i, &k);
        else EACH(v->a, j, p) {
            Value *w = v + 1;
            if (w->t == T_ARR) { while (at < w->a->n && val_at(w->a, at)->t == T_UNDEF) at++; w = at < w->a->n ? val_at(w->a, at++) : &none; }
            Str *pattern = to_str(vm, p), *with = to_str(vm, w);
            if (s) s = preg_put(vm, pattern, with, s, v[3].i, &k);
            drop(vm, STR(pattern)); drop(vm, STR(with));
        }
        total += k;
        if (s && filter && !k) { drop(vm, STR(s)); s = NULL; }
        if (!s) continue;
        Str *key = NULL; i64 n = 0;
        if (many) n = key_of(v[2].a, i, &key);
        set(vm, arr_slot(vm, r, n, key), STR(s));
    }
    drop(vm, none);
    set(vm, v + 4, INT(total));
    if (many) return ARR(r);
    Value x = r->count ? copy(*val_at(r, 0)) : NIL;
    drop(vm, ARR(r));
    return x;
}
STD(preg_replace) { return preg_all(vm, v, false); }
STD(preg_filter) { return preg_all(vm, v, true); }
STD(preg_sets) { // each match as [begin, end, groups]: for the functions that call back
    Regex *x = regex_get(vm, v->s);
    if (!x) return NIL;
    Arr *r = arr_new(vm);
    Hunt h = hunt(vm, x, v[1].s, 0);
    for (i64 k = v[2].i; k && hunted(vm, &h); k--) {
        Arr *m = arr_new(vm);
        arr_push(vm, m, INT((i64)h.o[0])); arr_push(vm, m, INT((i64)h.o[1])); arr_push(vm, m, groups(vm, &h, v[3].i));
        arr_push(vm, r, ARR(m));
    }
    if (!stdx_of(vm)->wrong) return ARR(r);
    drop(vm, ARR(r));
    return NIL;
}
STD(preg_split) {
    Regex *x = regex_get(vm, v->s);
    if (!x) return NIL;
    enum { NO_EMPTY = 1, DELIM = 2 };
    i64 left = v[2].i ? v[2].i : -1, flags = v[3].i, more = flags & 4 ? OFFSETS : 0;
    Arr *r = arr_new(vm);
    Hunt h = hunt(vm, x, v[1].s, 0);
    size_t last = 0;
    while ((left == -1 || left > 1) && hunted(vm, &h)) {
        if (!(flags & NO_EMPTY) || h.o[0] != last) { arr_push(vm, r, cut(vm, &h, last, h.o[0], more)); if (left != -1) left--; }
        for (u32 i = 1; flags & DELIM && i < (u32)h.n; i++) if (!(flags & NO_EMPTY) || h.o[2 * i] != h.o[2 * i + 1]) arr_push(vm, r, group(vm, &h, i, more));
        last = h.o[1];
    }
    if (stdx_of(vm)->wrong) { drop(vm, ARR(r)); return NO; }
    if (!(flags & NO_EMPTY) || last < h.s->len) arr_push(vm, r, cut(vm, &h, last, h.s->len, more));
    return ARR(r);
}
STD(preg_grep) {
    Regex *x = regex_get(vm, v->s);
    if (!x) return NIL;
    Arr *r = arr_new(vm);
    EACH(v[1].a, i, e) {
        Str *s = to_str(vm, e);
        Hunt h = hunt(vm, x, s, 0);
        bool yes = hunted(vm, &h);
        drop(vm, STR(s));
        if (stdx_of(vm)->wrong) { drop(vm, ARR(r)); return NO; }
        if (yes != (v[2].i & 1)) arr_keep(vm, r, v[1].a, i);
    }
    return ARR(r);
}
STD(preg_quote) {
    Str *s = str_new(vm, "", 0);
    for (u32 i = 0; i < v->s->len; i++) {
        char c = v->s->s[i];
        if (!c) { s = str_add(vm, s, "\\000", 4); continue; }
        if (strchr(".\\+*?[^]$(){}=!<>|:-#", c) || (v[1].t == T_STR && v[1].s->len && c == *v[1].s->s)) s = str_add(vm, s, "\\", 1);
        s = str_add(vm, s, &c, 1);
    }
    return STR(s);
}
STD(preg_last_error) { return INT(stdx_of(vm)->wrong); }
STD(preg_last_error_msg) {
    static const char *const messages[] = {"No error", "Internal error", "Backtrack limit exhausted", "Recursion limit exhausted", "Malformed UTF-8 characters, possibly incorrectly encoded", "The offset did not correspond to the beginning of a valid UTF-8 code point", "JIT stack exhausted"};
    return str_lit(vm, messages[stdx_of(vm)->wrong]);
}
static Value cased(Vm *vm, Str *s, const char *pattern, const char *with) { // PCRE2 changes case while it replaces
    Str *p = str_new(vm, pattern, strlen(pattern));
    Regex *x = regex_get(vm, p);
    drop(vm, STR(p));
    size_t room = s->len + 64, len = room;
    Str *r = str_new(vm, NULL, room);
    int e;
    while ((e = pcre2_substitute(x->re, (PCRE2_SPTR)s->s, s->len, 0, PCRE2_SUBSTITUTE_GLOBAL | PCRE2_SUBSTITUTE_EXTENDED | PCRE2_SUBSTITUTE_OVERFLOW_LENGTH, x->found, NULL, (PCRE2_SPTR)with, PCRE2_ZERO_TERMINATED, (PCRE2_UCHAR *)r->s, &len)) == PCRE2_ERROR_NOMEMORY) { drop(vm, STR(r)); r = str_new(vm, NULL, room = len); }
    Value out = e < 0 ? TXT(s->s, s->len) : TXT(r->s, len); // what is not UTF-8 stays as it is
    drop(vm, STR(r));
    return out;
}
enum { UPPER_ONE = 66 }; // the first ones become one letter
static const char *const upper_of[] = { // the letters that PCRE2 does not make upper case by itself: those with more than one lower case, then those that become two
    "\u0131", "I", "\u017F", "S", "\u00B5", "\u039C", "\u03BC", "\u039C", "\u03B9", "\u0399", "\u0345", "\u0399", "\u1FBE", "\u0399", "\u03B2", "\u0392", "\u03D0", "\u0392", "\u03B5", "\u0395", "\u03F5", "\u0395", "\u03B8", "\u0398", "\u03D1", "\u0398", "\u03BA", "\u039A", "\u03F0", "\u039A", "\u03C0", "\u03A0", "\u03D6", "\u03A0", "\u03C1", "\u03A1", "\u03F1", "\u03A1", "\u03C3", "\u03A3", "\u03C2", "\u03A3", "\u03C6", "\u03A6", "\u03D5", "\u03A6", "\u03C9", "\u03A9", "\u1E9B", "\u1E60", "\u01C6", "\u01C4", "\u01C5", "\u01C4", "\u01C9", "\u01C7", "\u01C8", "\u01C7", "\u01CC", "\u01CA", "\u01CB", "\u01CA", "\u01F3", "\u01F1", "\u01F2", "\u01F1",
    "\u00DF", "SS", "\u0149", "\u02BCN", "\u01F0", "J\u030C", "\u0390", "\u0399\u0308\u0301", "\u03B0", "\u03A5\u0308\u0301", "\u0587", "\u0535\u0552", "\uFB00", "FF", "\uFB01", "FI", "\uFB02", "FL", "\uFB03", "FFI",
    "\uFB04", "FFL", "\uFB05", "ST", "\uFB06", "ST"};
static Value upper(Vm *vm, Str *s, bool two) { // two: also those that become two letters
    Str *r = str_new(vm, "", 0);
    u32 done = 0;
    for (u32 i = 0; i < s->len; i++) if (s->s[i] & 0x80) for (u32 k = 0; k < (two ? sizeof upper_of / sizeof *upper_of : UPPER_ONE); k += 2) {
        size_t n = strlen(upper_of[k]);
        if (n > s->len - i || memcmp(s->s + i, upper_of[k], n)) continue;
        r = str_add(vm, str_add(vm, r, s->s + done, i - done), upper_of[k + 1], strlen(upper_of[k + 1]));
        done = i + (u32)n;
    }
    r = str_add(vm, r, s->s + done, s->len - done);
    Value v = cased(vm, r, "/.+/su", "\\U$0");
    drop(vm, STR(r));
    return v;
}
static Value capital(Vm *vm, Str *s, const char *pattern) { // the first group in upper case, the second in lower case
    Str *p = str_new(vm, pattern, strlen(pattern)), *r = str_new(vm, "", 0);
    Hunt h = hunt(vm, regex_get(vm, p), s, 0);
    drop(vm, STR(p));
    size_t done = 0;
    while (hunted(vm, &h)) {
        Value a = TXT(s->s + h.o[2], h.o[3] - h.o[2]), b = TXT(s->s + h.o[4], h.o[5] - h.o[4]), big = upper(vm, a.s, false), small = cased(vm, b.s, "/.+/su", "\\L$0");
        r = str_add(vm, str_add(vm, str_add(vm, r, s->s + done, h.o[0] - done), big.s->s, big.s->len), small.s->s, small.s->len);
        done = h.o[1];
        drop(vm, a); drop(vm, b); drop(vm, big); drop(vm, small);
    }
    return STR(str_add(vm, r, s->s + done, s->len - done));
}
STD(mb_strtoupper) { return upper(vm, v->s, true); }
STD(mb_strtolower) { return cased(vm, v->s, "/.+/su", "\\L$0"); }
STD(mb_ucfirst) { return capital(vm, v->s, "/^(.)()/su"); }
STD(mb_lcfirst) { return cased(vm, v->s, "/^./su", "\\l$0"); }
STD(mb_convert_case) { i64 how = v[1].i & 3; return how == 0 ? upper(vm, v->s, v[1].i == 0) : how == 1 ? f_mb_strtolower(vm, 1, v) : how == 2 ? capital(vm, v->s, "/(\\p{L})([\\p{L}\\p{M}\\p{N}'\\x{2019}]*)/u") : f_mb_strtolower(vm, 1, v); }

static void stdx_end(Vm *vm) { // before the VM goes away
    struct Stdx *x = vm->std ? vm->std->x : NULL;
    if (!x) return;
    for (Zone *z = x->zones; z; z = z->next) timelib_tzinfo_dtor(z->tz);
    regex_free(vm, x);
    pcre2_match_context_free(x->match);
    pcre2_jit_stack_free(x->stack);
}

// ------------------------------------------------------------------- databases: PDO, as in PHP. The driver is SQLite

typedef struct { sqlite3 *db; i64 mode; } Db;
typedef struct { sqlite3_stmt *s; Mem *db; int at; i64 mode, column, changed; Value names; } Query; // at: what the last step gave; 0: it has not run
enum { BY_NAME = 2, BY_NUMBER, BY_BOTH, AS_OBJECT, ONE_COLUMN = 7, PAIRS = 12, IN_GROUPS = 0x10000, UNIQUE = 0x30000 };
#define DB(v) ((Db *)THING(v))
#define QUERY(v) ((Query *)THING(v))
static Value db_error(Vm *vm, const char *state, const char *what, int code, const char *text) { // the fields of PDOException
    Value e = what ? error_new(vm, "PDOException", "SQLSTATE[%s]: %s: %d %s", state, what, code, text) : error_new(vm, "PDOException", "SQLSTATE[%s] [%d] %s", state, code, text);
    Arr *info = arr_new(vm);
    arr_push(vm, info, str_lit(vm, state)); arr_push(vm, info, INT(code)); arr_push(vm, info, str_lit(vm, text));
    arr_put(vm, e.a, "code", str_lit(vm, state)); arr_put(vm, e.a, "errorInfo", ARR(info));
    vm->failed = true;
    return e;
}
static Value db_wrong(Vm *vm, sqlite3 *db) {
    int code = sqlite3_errcode(db) & 255;
    const char *text = sqlite3_errmsg(db);
    switch (code) {
    case SQLITE_CONSTRAINT: return db_error(vm, "23000", "Integrity constraint violation", code, text);
    case SQLITE_TOOBIG: return db_error(vm, "22001", "String data, right truncated", code, text);
    case SQLITE_INTERRUPT: return db_error(vm, "01002", "Disconnect error", code, text);
    case SQLITE_NOTFOUND: return db_error(vm, "42S02", "Base table or view not found", code, text);
    }
    return db_error(vm, "HY000", "General error", code, text);
}
static void db_end(Vm *vm, void *p) { Db *d = p; sqlite3_close_v2(d->db); give(vm, d, sizeof *d); }
static void query_end(Vm *vm, void *p) { Query *q = p; sqlite3_finalize(q->s); drop(vm, q->names); drop(vm, MEM(q->db)); give(vm, q, sizeof *q); }
static bool query_step(Query *q) { // to the next row, or to the end. False: it failed
    q->at = sqlite3_step(q->s);
    if (q->at == SQLITE_ROW) return true;
    if (q->at == SQLITE_DONE) q->changed = sqlite3_changes64(sqlite3_db_handle(q->s));
    sqlite3_reset(q->s);
    return q->at == SQLITE_DONE;
}
static Value query_value(Vm *vm, Query *q, int i) {
    switch (sqlite3_column_type(q->s, i)) {
    case SQLITE_NULL: return NIL;
    case SQLITE_INTEGER: return INT(sqlite3_column_int64(q->s, i));
    case SQLITE_FLOAT: return FLT(sqlite3_column_double(q->s, i));
    }
    const char *p = sqlite3_column_blob(q->s, i);
    return STR(str_new(vm, p ? p : "", (size_t)sqlite3_column_bytes(q->s, i)));
}
static Value query_row(Vm *vm, Query *q, i64 mode, int from) { // from: the first column, those before are the name of a group
    int n = sqlite3_column_count(q->s);
    if (mode == ONE_COLUMN) return query_value(vm, q, (int)q->column);
    if (q->names.t != T_ARR) { q->names = ARR(arr_new(vm)); for (int i = 0; i < n; i++) arr_push(vm, q->names.a, str_lit(vm, sqlite3_column_name(q->s, i))); }
    Arr *r = arr_make(vm, (u32)n);
    for (int i = from; i < n; i++) {
        Value x = query_value(vm, q, i);
        i64 k; Str *s;
        if (mode != BY_NUMBER) { key_norm(q->names.a->v + i, &k, &s); set(vm, arr_slot(vm, r, k, s), mode == BY_BOTH ? copy(x) : x); }
        if (mode == BY_NUMBER) arr_push(vm, r, x);
        else if (mode == BY_BOTH) { if (arr_at(r, i, NULL)) drop(vm, x); else set(vm, arr_slot(vm, r, i, NULL), x); }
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
static Value query_all(Vm *vm, Query *q, i64 mode) {
    i64 groups = mode & ~0xFFFFll, how = mode & 0xFFFF;
    int n = sqlite3_column_count(q->s);
    Arr *r = arr_new(vm);
    if (n && how == ONE_COLUMN && (q->column < 0 || q->column >= n)) { drop(vm, ARR(r)); RAISE("ValueError", "Invalid column index"); }
    if (n && how == PAIRS && n != 2) { drop(vm, ARR(r)); RAISE("PDOException", "SQLSTATE[HY000]: General error: PDO.FETCH_KEY_PAIR fetch mode requires the result set to contain exactly 2 columns."); }
    while (q->at == SQLITE_ROW) {
        if (!groups && how != PAIRS) arr_push(vm, r, query_row(vm, q, how, 0));
        else {
            i64 k; Str *s;
            Value name = query_value(vm, q, 0), x = how == PAIRS ? query_value(vm, q, 1) : query_row(vm, q, how, 1);
            if (name.t != T_INT) set(vm, &name, STR(to_str(vm, &name)));
            key_norm(&name, &k, &s);
            Value *at = arr_slot(vm, r, k, s);
            if (groups == IN_GROUPS) arr_push(vm, writable(vm, at), x); else set(vm, at, x);
            drop(vm, name);
        }
        if (!query_step(q)) { drop(vm, ARR(r)); return db_wrong(vm, sqlite3_db_handle(q->s)); }
    }
    return ARR(r);
}
static Value query_each(Vm *vm, void *p) { return query_all(vm, p, ((Query *)p)->mode); }
static Value query_bind(Vm *vm, Query *q, Value key, Value *x, i64 kind) { // key: from 1, or a name with or without :
    int at = 0;
    if (key.t == T_INT) at = (int)key.i;
    else {
        char b[200];
        snprintf(b, sizeof b, "%s%s", *key.s->s == ':' ? "" : ":", key.s->s);
        at = sqlite3_bind_parameter_index(q->s, b);
        if (!at) return db_error(vm, "HY000", "General error", SQLITE_RANGE, "column index out of range");
    }
    if (x->t == T_ARR || x->t == T_FN || x->t == T_MEM) RAISE("TypeError", "a value of type %s cannot go into a query", type_names[x->t]);
    i64 i;
    int e;
    if (x->t == T_NULL || kind == 0) e = sqlite3_bind_null(q->s, at);
    else if (x->t == T_INT || x->t == T_BOOL || (kind == 1 && to_int(*x, &i))) e = sqlite3_bind_int64(q->s, at, x->t == T_INT || x->t == T_BOOL ? x->i : i);
    else if (x->t == T_FLT) e = sqlite3_bind_double(q->s, at, x->d);
    else e = kind == 3 ? sqlite3_bind_blob64(q->s, at, x->s->s, x->s->len, SQLITE_TRANSIENT) : sqlite3_bind_text64(q->s, at, x->s->s, x->s->len, SQLITE_TRANSIENT, SQLITE_UTF8);
    return e == SQLITE_OK ? BOOL(1) : db_wrong(vm, sqlite3_db_handle(q->s));
}
static Value query_new(Vm *vm, Mem *db, Str *sql) {
    struct Stdx *x = stdx_of(vm);
    Db *d = DB(MEM(db));
    sqlite3_stmt *s;
    if (!sql->len) RAISE("ValueError", "(): Argument #1 ($query) must not be empty");
    if (sqlite3_prepare_v2(d->db, sql->s, (int)sql->len, &s, NULL)) return db_wrong(vm, d->db);
    if (!x->query) x->query = thing_type(vm, "PDOStatement", query_end, query_each);
    Query *q = take(vm, sizeof *q);
    *q = (Query){.s = s, .db = copy(MEM(db)).m, .mode = d->mode};
    return thing(vm, x->query, q);
}
static Value query_run(Vm *vm, Query *q) { return query_step(q) ? BOOL(1) : db_wrong(vm, sqlite3_db_handle(q->s)); }

static Value db_set(Vm *vm, Db *d, i64 what, Value *x) {
    if (what == 3) { if (x->t == T_INT && x->i == 2) return BOOL(1); RAISE("ValueError", "errors are always thrown: only PDO.ERRMODE_EXCEPTION"); }
    if (what == 19) { Query q = {.mode = BY_BOTH}; i64 mode = x->t == T_INT ? x->i : -1; const char *no = query_mode(&q, &mode, NULL, false); if (no) RAISE("ValueError", "(): Argument #2 ($value) %s", no); d->mode = mode; return BOOL(1); }
    if (what == 2 && x->t == T_INT) { sqlite3_busy_timeout(d->db, (int)x->i * 1000); return BOOL(1); }
    return BOOL(0);
}
STD(PDO) {
    struct Stdx *x = stdx_of(vm);
    const char *dsn = v[0].s->s;
    if (!strchr(dsn, ':')) RAISE("PDOException", "PDO(): Argument #1 ($dsn) must be a valid data source name");
    if (strncmp(dsn, "sqlite:", 7)) RAISE("PDOException", "could not find driver");
    sqlite3 *db;
    if (sqlite3_open_v2(dsn + 7, &db, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | (strncmp(dsn + 7, "file:", 5) ? 0 : SQLITE_OPEN_URI), NULL)) {
        Value e = db_error(vm, "HY000", NULL, sqlite3_errcode(db), sqlite3_errmsg(db));
        sqlite3_close(db);
        return e;
    }
    sqlite3_busy_timeout(db, 60000);
    if (!x->pdo) x->pdo = thing_type(vm, "PDO", db_end, NULL);
    Db *d = take(vm, sizeof *d);
    *d = (Db){db, BY_BOTH};
    Value r = thing(vm, x->pdo, d);
    if (v[3].t == T_ARR) EACH(v[3].a, i, o) { Value k = key_at(v[3].a, i), e = k.t == T_INT ? db_set(vm, d, k.i, o) : NIL; if (vm->failed) { drop(vm, r); return e; } }
    return r;
}
STD(pdo_exec) {
    Db *d = DB(v[0]);
    if (!v[1].s->len) RAISE("ValueError", "(): Argument #1 ($statement) must not be empty");
    return sqlite3_exec(d->db, v[1].s->s, NULL, NULL, NULL) ? db_wrong(vm, d->db) : INT(sqlite3_changes64(d->db));
}
STD(pdo_prepare) { return query_new(vm, v[0].m, v[1].s); }
STD(pdo_query) {
    Value q = query_new(vm, v[0].m, v[1].s);
    if (vm->failed) return q;
    const char *no = v[2].t == T_INT ? query_mode(QUERY(q), &v[2].i, v[3].t == T_INT ? v + 3 : NULL, false) : NULL;
    if (no) { drop(vm, q); RAISE("ValueError", "(): Argument #2 ($fetchMode) %s", no); }
    if (v[2].t == T_INT) QUERY(q)->mode = v[2].i;
    Value e = query_run(vm, QUERY(q));
    if (!vm->failed) return q;
    drop(vm, q);
    return e;
}
STD(pdo_last) { char b[24]; snprintf(b, sizeof b, "%lld", (long long)sqlite3_last_insert_rowid(DB(v[0])->db)); return str_lit(vm, b); }
static Value db_turn(Vm *vm, Db *d, bool in, const char *sql) { // a transaction begins, or ends
    if (in != !sqlite3_get_autocommit(d->db)) RAISE("PDOException", in ? "There is no active transaction" : "There is already an active transaction");
    return sqlite3_exec(d->db, sql, NULL, NULL, NULL) ? db_wrong(vm, d->db) : BOOL(1);
}
STD(pdo_begin) { return db_turn(vm, DB(v[0]), false, "BEGIN"); }
STD(pdo_commit) { return db_turn(vm, DB(v[0]), true, "COMMIT"); }
STD(pdo_back) { return db_turn(vm, DB(v[0]), true, "ROLLBACK"); }
STD(pdo_in) { return BOOL(!sqlite3_get_autocommit(DB(v[0])->db)); }
STD(pdo_quote) {
    if (memchr(v[1].s->s, 0, v[1].s->len)) RAISE("PDOException", "SQLite PDO.quote does not support null bytes");
    Str *s = str_new(vm, "'", 1);
    for (u32 i = 0; i < v[1].s->len; i++) s = str_add(vm, s, v[1].s->s[i] == '\'' ? "''" : v[1].s->s + i, 1 + (v[1].s->s[i] == '\''));
    return STR(str_add(vm, s, "'", 1));
}
STD(pdo_get) {
    switch (v[1].i) {
    case 3: return INT(2);
    case 4: case 5: return str_lit(vm, sqlite3_libversion());
    case 16: return str_lit(vm, "sqlite");
    case 19: return INT(DB(v[0])->mode);
    }
    RAISE("PDOException", "SQLSTATE[IM001]: Driver does not support this function: driver does not support that attribute");
}
STD(pdo_set) { return db_set(vm, DB(v[0]), v[1].i, v + 2); }

STD(st_execute) {
    Query *q = QUERY(v[0]);
    if (q->at == SQLITE_ROW) sqlite3_reset(q->s);
    q->at = 0;
    if (v[1].t == T_ARR) EACH(v[1].a, i, x) {
        Value k = key_at(v[1].a, i), e = query_bind(vm, q, k.t == T_INT ? INT(k.i + 1) : k, x, 2);
        if (vm->failed) return e;
    }
    return query_run(vm, q);
}
STD(st_bind) { Query *q = QUERY(v[0]); if (q->at == SQLITE_ROW) { sqlite3_reset(q->s); q->at = SQLITE_DONE; } return query_bind(vm, q, v[1], v + 2, v[3].i); }
static Value query_fetch(Vm *vm, Query *q, i64 mode) {
    if (q->at != SQLITE_ROW) return NO;
    if ((mode & 0xFFFF) == ONE_COLUMN && (q->column < 0 || q->column >= sqlite3_column_count(q->s))) RAISE("ValueError", "Invalid column index");
    Value r;
    if ((mode & 0xFFFF) == PAIRS) {
        if (sqlite3_column_count(q->s) != 2) RAISE("PDOException", "SQLSTATE[HY000]: General error: PDO.FETCH_KEY_PAIR fetch mode requires the result set to contain exactly 2 columns.");
        i64 k; Str *s;
        Value name = query_value(vm, q, 0);
        if (name.t != T_INT) set(vm, &name, STR(to_str(vm, &name)));
        key_norm(&name, &k, &s);
        r = ARR(arr_new(vm));
        set(vm, arr_slot(vm, r.a, k, s), query_value(vm, q, 1));
        drop(vm, name);
    } else r = query_row(vm, q, mode & 0xFFFF, 0);
    if (query_step(q)) return r;
    drop(vm, r);
    return db_wrong(vm, sqlite3_db_handle(q->s));
}
STD(st_fetch) {
    i64 mode = v[1].i;
    const char *no = query_mode(QUERY(v[0]), &mode, NULL, false);
    if (no) RAISE("ValueError", "(): Argument #1 ($mode) %s", no);
    return query_fetch(vm, QUERY(v[0]), mode);
}
STD(st_all) {
    i64 mode = v[1].i;
    const char *no = query_mode(QUERY(v[0]), &mode, v[2].t == T_INT ? v + 2 : NULL, true);
    if (no) RAISE("ValueError", "(): Argument #1 ($mode) %s", no);
    return query_all(vm, QUERY(v[0]), mode);
}
STD(st_column) { QUERY(v[0])->column = v[1].i; return query_fetch(vm, QUERY(v[0]), ONE_COLUMN); }
STD(st_object) { return query_fetch(vm, QUERY(v[0]), AS_OBJECT); }
STD(st_mode) {
    i64 mode = v[1].i;
    const char *no = query_mode(QUERY(v[0]), &mode, v[2].t == T_INT ? v + 2 : NULL, false);
    if (no) RAISE("ValueError", "(): Argument #1 ($mode) %s", no);
    QUERY(v[0])->mode = mode;
    return BOOL(1);
}
STD(st_rows) { return INT(QUERY(v[0])->changed); }
STD(st_columns) { return INT(QUERY(v[0])->at ? sqlite3_column_count(QUERY(v[0])->s) : 0); }
STD(st_close) { Query *q = QUERY(v[0]); sqlite3_reset(q->s); q->at = SQLITE_DONE; return BOOL(1); }

// ------------------------------------------------------------------------------------ the tables

static const StdConst stdx_consts[] = {
    {"PDO.PARAM_NULL", {.i = 0, .t = T_INT}, NULL}, {"PDO.PARAM_INT", {.i = 1, .t = T_INT}, NULL}, {"PDO.PARAM_STR", {.i = 2, .t = T_INT}, NULL}, {"PDO.PARAM_LOB", {.i = 3, .t = T_INT}, NULL}, {"PDO.PARAM_BOOL", {.i = 5, .t = T_INT}, NULL}, {"PDO.FETCH_DEFAULT", {.i = 0, .t = T_INT}, NULL}, {"PDO.FETCH_ASSOC", {.i = 2, .t = T_INT}, NULL}, {"PDO.FETCH_NUM", {.i = 3, .t = T_INT}, NULL}, {"PDO.FETCH_BOTH", {.i = 4, .t = T_INT}, NULL}, {"PDO.FETCH_OBJ", {.i = 5, .t = T_INT}, NULL}, {"PDO.FETCH_COLUMN", {.i = 7, .t = T_INT}, NULL}, {"PDO.FETCH_KEY_PAIR", {.i = 12, .t = T_INT}, NULL}, {"PDO.FETCH_GROUP", {.i = 65536, .t = T_INT}, NULL}, {"PDO.FETCH_UNIQUE", {.i = 196608, .t = T_INT}, NULL}, {"PDO.ATTR_TIMEOUT", {.i = 2, .t = T_INT}, NULL}, {"PDO.ATTR_ERRMODE", {.i = 3, .t = T_INT}, NULL}, {"PDO.ATTR_SERVER_VERSION", {.i = 4, .t = T_INT}, NULL}, {"PDO.ATTR_CLIENT_VERSION", {.i = 5, .t = T_INT}, NULL}, {"PDO.ATTR_DRIVER_NAME", {.i = 16, .t = T_INT}, NULL}, {"PDO.ATTR_DEFAULT_FETCH_MODE", {.i = 19, .t = T_INT}, NULL}, {"PDO.ERRMODE_EXCEPTION", {.i = 2, .t = T_INT}, NULL},
#define K(name, n) {#name, INT(n), NULL}
    K(PREG_PATTERN_ORDER, 1), K(PREG_SET_ORDER, 2), K(PREG_OFFSET_CAPTURE, 256), K(PREG_UNMATCHED_AS_NULL, 512), K(PREG_SPLIT_NO_EMPTY, 1), K(PREG_SPLIT_DELIM_CAPTURE, 2), K(PREG_SPLIT_OFFSET_CAPTURE, 4), K(PREG_GREP_INVERT, 1), K(PREG_NO_ERROR, 0),
    K(PREG_INTERNAL_ERROR, 1), K(PREG_BACKTRACK_LIMIT_ERROR, 2), K(PREG_RECURSION_LIMIT_ERROR, 3), K(PREG_BAD_UTF8_ERROR, 4), K(PREG_BAD_UTF8_OFFSET_ERROR, 5), K(PREG_JIT_STACKLIMIT_ERROR, 6), K(MB_CASE_UPPER, 0), K(MB_CASE_LOWER, 1), K(MB_CASE_TITLE, 2),
#undef K
#define K(name, text) {#name, {.t = T_STR}, text}
    K(DATE_ATOM, "Y-m-d\\TH:i:sP"), K(DATE_COOKIE, "l, d-M-Y H:i:s T"), K(DATE_ISO8601, "Y-m-d\\TH:i:sO"), K(DATE_ISO8601_EXPANDED, "X-m-d\\TH:i:sP"), K(DATE_RFC822, "D, d M y H:i:s O"), K(DATE_RFC850, "l, d-M-y H:i:s T"),
    K(DATE_RFC1036, "D, d M y H:i:s O"), K(DATE_RFC1123, "D, d M Y H:i:s O"), K(DATE_RFC7231, "D, d M Y H:i:s \\G\\M\\T"), K(DATE_RFC2822, "D, d M Y H:i:s O"), K(DATE_RFC3339, "Y-m-d\\TH:i:sP"), K(DATE_RFC3339_EXTENDED, "Y-m-d\\TH:i:s.vP"),
    K(DATE_RSS, "D, d M Y H:i:s O"), K(DATE_W3C, "Y-m-d\\TH:i:sP"),
#undef K
};
static const Std stdx_fns[] = {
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
#define PH(...) {#__VA_ARGS__, NULL}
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
