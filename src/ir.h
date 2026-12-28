// ir.h: the optimizer. Clang compiles the operations of ph.h to its own IR (build/ir.ll). That text is read here when an
// operation is first needed, and is used twice: to run the operation and see which ways it takes (ir_step), and to optimize
// the loops that were seen (ir_compile). So an operation is still written once, as op_X.
static const char ir_text[] = {
#embed "../build/ir.ll" suffix(, 0)
};
// Values are 64 bits: integers extended with zeros, doubles as they are in memory.
#define IR_PURE(X) X(ADD) X(SUB) X(MUL) X(AND) X(OR) X(XOR) X(SHL) X(SHR) X(SAR) X(SDIV) X(SREM) X(UDIV) X(UREM) X(EQ) X(LT) X(ULT) X(OVA) X(OVS) X(OVM) \
    X(D2I) X(INT) X(FEQ) X(FLT) X(FLE) X(FADD) X(FSUB) X(FMUL) X(FDIV) X(FNEG) X(FABS) X(I2D) X(U2D) X(DBL)
#define X(n) IR_##n,
enum { IR_K, IR_VM, IR_R, IR_PHI, IR_OUT, IR_PURE(X) I_COPY, I_GEP, I_SELECT, I_PHI, I_LOAD, I_STORE, I_BR, I_JMP, I_CALL, I_TAIL, I_RET };
#undef X
// What a load or a store may touch. Two of different kinds never meet: elements and data are never the header of something.
enum { C_ELEM, C_TAG, C_CHAIN, C_RC, C_KNOWN, C_STR, C_INS, C_ARRV, C_FIELD }; // C_KNOWN: functions and types, worth guessing. From C_FIELD on, one each
enum { SWAP = 1, NEGATE = 2, REAL = 4 };
typedef struct { i64 k; short id; u8 hole; } Arg; // a local, or a number plus one of HA HB HC HJ
typedef struct { u8 op, bits, flag, cls, n; short out, mark; Arg *a; const char *fn; void *call; } Inst; // mark: which bit of Ways
typedef struct { Inst *i; u16 n, text, order, preds; } Block; // text: a switch becomes many blocks, all with the number of the first
typedef struct { Block *b; u32 nb, nv; } Code;
typedef struct Ways { u64 way[3]; u32 set, many; u64 val[14]; } Ways; // of an instruction: the ways taken, the values of the loads worth guessing
static const char *ir_fns[O_COUNT];
static u8 ir_cls[4096];

static bool ir_is(const char *p, const char *w) { return !strncmp(p, w, strlen(w)); }
static void ir_init(void) {
    static struct { const char *at; int s; long long off; } meta[4096];
    static const char *names[4096];
    static struct { int s; long long off; } field[200];
    u32 nfield = 0, top = 0;
    for (const char *p = ir_text; p; p = strchr(p, '\n'), p = p ? p + 1 : p) {
        if (*p == 'd' && ir_is(p, "define")) {
            const char *n = strstr(p, "@s_") + 3, *e = strchr(n, '(');
            for (u32 op = 0; op < O_COUNT; op++) if (strlen(op_names[op]) == (size_t)(e - n) && !strncmp(op_names[op], n, e - n)) ir_fns[op] = strchr(p, '\n') + 1;
        }
        if (*p != '!') continue;
        char *q; // !7 = !{!"name", ...  or  !7 = !{!type, !type, i64 distance}: sscanf would measure the whole text each time
        u32 id = (u32)strtol(p + 1, &q, 10);
        if (id >= 4096 || !ir_is(q, " = !{!")) continue;
        q += 6;
        if (*q == '"') names[id] = q + 1;
        else if (*q >= '0' && *q <= '9') {
            int s = (int)strtol(q, &q, 10), t = ir_is(q, ", !") ? (int)strtol(q + 3, &q, 10) : 0;
            if (ir_is(q, ", i64 ")) { meta[id].at = p; meta[id].s = s == t ? ~s : s; meta[id].off = strtoll(q + 6, NULL, 10); }
        }
        if (id > top) top = id;
    }
    for (u32 i = 0; i <= top; i++) if (meta[i].at) {
        int s = meta[i].s; long long off = meta[i].off;
        const char *n = names[s < 0 ? ~s : s];
        if (!n) continue;
        bool value = s >= 0 && (ir_is(n, "Value\"") || ir_is(n, "Entry\"")), arr = s >= 0 && ir_is(n, "Arr\""), mem = s >= 0 && ir_is(n, "Mem\"");
        if (s < 0) ir_cls[i] = ir_is(n, "int\"") ? C_RC : strstr(n, "_ZTS2Fn\"") == n + 3 || strstr(n, "_ZTS4Type\"") == n + 3 ? C_KNOWN : C_ELEM;
        else if (value && off < 16) ir_cls[i] = off == 0 ? C_ELEM : off == 8 ? C_TAG : C_CHAIN;
        else if (ir_is(n, "Str\"") && off) ir_cls[i] = C_STR;
        else if (ir_is(n, "Ins\"") && !off) ir_cls[i] = C_INS;
        else if ((arr || mem || ((ir_is(n, "Str\"") || ir_is(n, "Clo\"")))) && !off) ir_cls[i] = C_RC;
        else if ((arr && off == offsetof(Arr, type)) || (mem && off < 16) || (ir_is(n, "Clo\"") && off == 8)) ir_cls[i] = C_KNOWN;
        else if (arr && off == offsetof(Arr, v)) ir_cls[i] = C_ARRV;
        else {
            u32 j = 0;
            while (j < nfield && (field[j].s != s || field[j].off != off)) j++;
            if (j == nfield) { field[nfield].s = s; field[nfield++].off = off; }
            ir_cls[i] = (u8)(C_FIELD + j);
        }
    }
}
static const char *ir_word(const char *p) { while (*p == ' ') p++; return p; }
static bool ir_eat(const char **p, const char *w) {
    const char *q = ir_word(*p);
    if (!ir_is(q, w)) return false;
    *p = q + strlen(w);
    return true;
}
static u32 ir_type(const char **p) { // bits, 65 for a double, 33 for a float
    static const struct { const char *n; u32 bits; } t[] = {{"i1", 1}, {"i8", 8}, {"i16", 16}, {"i32", 32}, {"i64", 64}, {"ptr", 64}, {"double", 65}, {"float", 33}, {"void", 0}};
    const char *q = ir_word(*p);
    size_t n = strcspn(q, " ,\n)");
    for (u32 i = 0; i < sizeof t / sizeof *t; i++) if (strlen(t[i].n) == n && !strncmp(q, t[i].n, n)) { *p = q + n; return t[i].bits; }
    jit_broken("type", q);
}
static Arg ir_arg(const char **pp, u32 bits) { // skips type and attributes. Ends at the comma or the bracket that follows
    const char *p = ir_word(*pp);
    Arg a = {.id = -1};
    for (;; p = ir_word(p)) {
        if (*p == '%' && p[1] >= '0' && p[1] <= '9') { a.id = (short)strtol(p + 1, (char **)&p, 10); break; }
        if ((*p >= '0' && *p <= '9') || *p == '-') {
            const char *e = p;
            while (*e && !strchr(",)] \n", *e)) e++;
            if (p[1] == 'x') a.k = (i64)strtoull(p, NULL, 16);
            else if (memchr(p, '.', e - p)) { double d = strtod(p, NULL); memcpy(&a.k, &d, 8); }
            else a.k = strtoll(p, NULL, 10);
            p = e;
            break;
        }
        if (ir_is(p, "true")) { a.k = 1; p += 4; break; }
        if (ir_is(p, "false") || ir_is(p, "undef")) { p += 5; break; }
        if (ir_is(p, "null")) { p += 4; break; }
        if (ir_is(p, "poison")) { p += 6; break; }
        if (*p == '@' && p[1] == 'H') { a.hole = (u8)p[2]; p += 3; break; }
        if (ir_is(p, "add ") || ir_is(p, "ptrtoint ")) { // a constant expression: one hole, maybe with a number added
            const char *e = strchr(p, '('), *h = strstr(p, "@H");
            u32 depth = 0;
            bool add = *p == 'a';
            for (;; e++) {
                if (*e == '(') depth++;
                if (*e == ')' && !--depth) break;
                if (*e == ',' && depth == 1 && add) a.k = strtoll(ir_word(e + 1) + 4, NULL, 10);
            }
            a.hole = (u8)h[2];
            p = e + 1;
            break;
        }
        if (ir_is(p, "align ")) { p += 6; while (*p != ' ') p++; continue; }
        u32 depth = 0;
        while (*p && ((*p != ' ' && *p != ',') || depth)) { if (*p == '(') depth++; if (*p == ')') depth--; p++; }
        if (!*p || *p == ',') jit_broken("value", "");
    }
    if (bits < 64) a.k &= (1ll << bits) - 1;
    *pp = p;
    return a;
}
static Code *ir_code(u32 op) { // of an operation, read the first time. NULL: with something not known here
    static Code *done[O_COUNT], bad;
    if (done[op]) return done[op] == &bad ? NULL : done[op];
    static Inst in[1024]; static Arg args[4096]; static Block bl[128];
    static short block[1024], pair[1024];
    static const struct { const char *n; u8 op; } names[] = {{"add ", IR_ADD}, {"sub ", IR_SUB}, {"mul ", IR_MUL}, {"and ", IR_AND}, {"or ", IR_OR}, {"xor ", IR_XOR}, {"shl ", IR_SHL},
        {"lshr ", IR_SHR}, {"ashr ", IR_SAR}, {"sdiv ", IR_SDIV}, {"srem ", IR_SREM}, {"udiv ", IR_UDIV}, {"urem ", IR_UREM}, {"fadd ", IR_FADD}, {"fsub ", IR_FSUB}, {"fmul ", IR_FMUL}, {"fdiv ", IR_FDIV}, {"fneg ", IR_FNEG}},
        casts[] = {{"trunc ", IR_AND}, {"zext ", I_COPY}, {"sext ", IR_SAR}, {"bitcast ", I_COPY}, {"ptrtoint ", I_COPY}, {"inttoptr ", I_COPY}, {"sitofp ", IR_I2D}, {"uitofp ", IR_U2D}, {"fptosi ", IR_D2I}, {"fpext ", I_COPY}, {"fptrunc ", I_COPY}, {"freeze ", I_COPY}};
    static const struct { const char *n; u8 op, flag; } tests[] = {{"eq ", IR_EQ, 0}, {"ne ", IR_EQ, NEGATE}, {"slt ", IR_LT, 0}, {"sgt ", IR_LT, SWAP}, {"sle ", IR_LT, SWAP | NEGATE}, {"sge ", IR_LT, NEGATE},
        {"ult ", IR_ULT, 0}, {"ugt ", IR_ULT, SWAP}, {"ule ", IR_ULT, SWAP | NEGATE}, {"uge ", IR_ULT, NEGATE}},
        ftests[] = {{"oeq ", IR_FEQ, 0}, {"une ", IR_FEQ, NEGATE}, {"olt ", IR_FLT, 0}, {"ogt ", IR_FLT, SWAP}, {"ole ", IR_FLE, 0}, {"oge ", IR_FLE, SWAP}, {"ult ", IR_FLE, SWAP | NEGATE}, {"ugt ", IR_FLE, NEGATE}, {"ule ", IR_FLT, SWAP | NEGATE}, {"uge ", IR_FLT, NEGATE}};
    const char *s = ir_fns[op], *p, *where = "";
    u32 ni = 0, na = 0, nb = 1, nv = 3, ways = 0, vals = 0;
    memset(block, -1, sizeof block);
    block[3] = 0;
    for (p = s; *p != '}'; p = strchr(p, '\n') + 1) if (*p >= '0' && *p <= '9') block[atoi(p)] = (short)nb++;
    for (p = s; *p != '}'; p = strchr(p, '\n') + 1) { const char *q = ir_word(p); if (*q == '%') { u32 v = (u32)atoi(q + 1); if (v >= nv) nv = v + 1; } }
    u32 text = nb;
    Block *b = bl;
    *b = (Block){.i = in};
    const char *what = NULL;
    for (p = s; *p != '}' && !what; p = strchr(p, '\n') + 1) {
        if (*p >= '0' && *p <= '9') { u32 n = (u32)block[atoi(p)]; b = bl + n; *b = (Block){.i = in + ni, .text = (u16)n}; continue; }
        const char *q = ir_word(p), *line = q;
        where = line;
        if (*q == '\n') continue;
        Inst *i = in + ni;
        *i = (Inst){.out = -1, .mark = -1, .a = args + na, .bits = 64};
        if (*q == '%') { i->out = (short)atoi(q + 1); q = strchr(q, '=') + 1; }
#define GOES(label) args[na++] = (Arg){.k = block[label], .id = -1}, i->n++
#define VAL(width) args[na++] = ir_arg(&q, width), i->n++
        ir_eat(&q, "tail "); ir_eat(&q, "notail ");
        if (ir_eat(&q, "load ")) {
            u32 t = ir_type(&q);
            i->op = I_LOAD; i->bits = t & ~1u ? t & ~1u : 1; i->flag = t & 1 && t > 1 ? REAL : 0;
            if (t == 1) i->bits = 8;
            q = strchr(q, ',') + 1;
            VAL(64);
        } else if (ir_eat(&q, "store ")) {
            u32 t = ir_type(&q);
            i->op = I_STORE; i->bits = t & ~1u ? t & ~1u : 8; i->flag = t & 1 && t > 1 ? REAL : 0;
            VAL(i->bits); q++; VAL(64);
        } else if (ir_eat(&q, "br ")) {
            if (ir_eat(&q, "i1 ")) { i->op = I_BR; i->mark = (short)ways; ways += 2; VAL(1); }
            else i->op = I_JMP;
            while ((q = strstr(q, "label %")) && q < strchr(line, '\n')) { q += 7; GOES(atoi(q)); }
        } else if (ir_eat(&q, "switch ")) { // a chain of tests
            u32 bits = ir_type(&q), first = (u32)b->text;
            Arg v = ir_arg(&q, bits);
            int other = atoi(strstr(q, "label %") + 7), last = -1;
            u16 count = 0;
            nv++;
            for (p = strchr(p, '\n') + 1; *(q = ir_word(p)) != ']'; p = strchr(p, '\n') + 1) {
                if (last >= 0) { b->n = (u16)(in + ni - b->i); b = bl + nb; *b = (Block){.i = in + ni, .text = (u16)first}; }
                Arg k = ir_arg(&q, bits);
                last = atoi(strstr(q, "label %") + 7);
                in[ni++] = (Inst){.op = IR_EQ, .bits = (u8)bits, .n = 2, .out = (short)(nv - 1), .mark = -1, .a = args + na}; args[na++] = v; args[na++] = k;
                in[ni++] = (Inst){.op = I_BR, .n = 3, .out = -1, .mark = (short)ways, .a = args + na}; ways += 2;
                args[na++] = (Arg){.id = (short)(nv - 1)}; args[na++] = (Arg){.k = block[last], .id = -1};
                args[na++] = (Arg){.k = (i64)(nb + (count ? 1 : 0)), .id = -1};
                nb += count != 0; count++;
            }
            args[na - 1].k = block[other];
            b->n = (u16)(in + ni - b->i);
            continue;
        } else if (ir_eat(&q, "ret ")) i->op = I_RET;
        else if (ir_eat(&q, "unreachable")) i->op = I_RET;
        else if (ir_eat(&q, "getelementptr ")) {
            while (ir_eat(&q, "inbounds ") || ir_eat(&q, "nuw ") || ir_eat(&q, "nusw ")) {}
            u32 z = ir_eat(&q, "%struct.Value") ? 4 : ir_eat(&q, "%struct.Entry") ? 5 : ir_eat(&q, "i8") ? 0 : ir_eat(&q, "i32") ? 2 : ir_eat(&q, "i64") || ir_eat(&q, "ptr") ? 3 : 99;
            if (z == 99) { what = "pointer"; break; }
            i->op = I_GEP; i->bits = (u8)z; q++;
            VAL(64); q++; VAL(64);
        } else if (ir_eat(&q, "phi ")) {
            u32 t = ir_type(&q);
            i->op = I_PHI; i->bits = (u8)(t & ~1u ? t & ~1u : 1); i->flag = t & 1 && t > 1 ? REAL : 0;
            do { q = strchr(q, '[') + 1; VAL(i->bits); q = strchr(q, '%') + 1; GOES(atoi(q)); q = strchr(q, ']') + 1; } while (*q == ',' && ir_word(q + 1)[0] == '[');
        } else if (ir_eat(&q, "select ")) {
            i->op = I_SELECT; VAL(1); q++;
            const char *t = q; u32 bits = ir_type(&t);
            i->bits = (u8)(bits & ~1u ? bits & ~1u : 1); i->flag = bits & 1 && bits > 1 ? REAL : 0;
            VAL(i->bits); q++; VAL(i->bits);
        } else if (ir_eat(&q, "icmp ") || ir_eat(&q, "fcmp ")) {
            bool f = *line != '%' ? false : strstr(line, "= fcmp") && strstr(line, "= fcmp") < strchr(line, '\n');
            ir_eat(&q, "samesign ");
            what = "comparison";
            for (u32 j = 0; j < 10; j++) if (ir_eat(&q, f ? ftests[j].n : tests[j].n)) { i->op = f ? ftests[j].op : tests[j].op; i->flag = f ? ftests[j].flag : tests[j].flag; what = NULL; break; }
            if (what) break;
            i->bits = (u8)(ir_type(&q) & 0x7E); if (!i->bits) i->bits = 1;
            VAL(i->bits); q++; VAL(i->bits);
        } else if (ir_eat(&q, "extractvalue ")) {
            i->op = I_COPY;
            while (*q != '%') q++; // the type
            VAL(64);
            if (atoi(strrchr(strndup(q, strcspn(q, "\n")), ' ')) == 1) i->a->id = pair[i->a->id];
        } else if (ir_eat(&q, "musttail call ")) {
            i->op = I_TAIL;
            q = strchr(q, '('); ir_arg(&(const char *){q + 1}, 64);
            q = strchr(q, ',') + 1; VAL(64); q++; VAL(64);
        } else if (ir_eat(&q, "call ")) {
            const char *end = strchr(q, '\n'), *at = memchr(q, '@', end - q);
            if (!at) { what = "call"; break; }
            const char *o = strchr(at, '(');
            q = ir_word(q);
            u32 bits = *q == '{' ? 64 : ir_is(q, "zeroext ") ? 1 : 0;
            if (*q != '{') { const char *t = q; while (ir_eat(&t, "zeroext ") || ir_eat(&t, "noundef ") || ir_eat(&t, "nonnull ") || ir_eat(&t, "range(i32 0, 5) ")) {} bits = ir_type(&t); }
            char name[40] = "";
            snprintf(name, sizeof name, "%.*s", (int)(o - at - 1), at + 1);
            if (ir_is(name, "llvm.lifetime") || ir_is(name, "llvm.assume")) continue;
            for (q = o; *q != ')'; ) { q++; VAL(64); q = ir_word(q); if (*q != ',' && *q != ')') jit_broken("arguments", name); }
            i->bits = (u8)bits;
            u8 plain = ir_is(name, "llvm.sadd.with") ? IR_ADD : ir_is(name, "llvm.ssub.with") ? IR_SUB : ir_is(name, "llvm.smul.with") ? IR_MUL : ir_is(name, "llvm.fabs") ? IR_FABS : 0;
            if (plain) {
                i->op = plain;
                if (plain != IR_FABS) { // a second result
                    in[++ni] = *i;
                    in[ni].op = (u8)(IR_OVA + (plain - IR_ADD)); in[ni].out = pair[i->out] = (short)nv++;
                }
            } else if (ir_is(name, "ph_")) { i->op = I_CALL; i->fn = strdup(name); i->call = jit_helper(name); }
            else { what = "function"; break; }
        } else {
            u32 bits;
            what = "instruction";
            for (u32 j = 0; j < sizeof names / sizeof *names; j++) if (ir_eat(&q, names[j].n)) {
                i->op = names[j].op;
                while (ir_eat(&q, "nuw ") || ir_eat(&q, "nsw ") || ir_eat(&q, "exact ") || ir_eat(&q, "disjoint ")) {}
                bits = ir_type(&q);
                i->bits = (u8)(bits == 1 ? 1 : bits & ~1u); i->flag = bits == 65 ? REAL : 0;
                VAL(i->bits);
                if (*q == ',') { q++; VAL(i->bits); }
                what = NULL;
                break;
            }
            for (u32 j = 0; what && j < sizeof casts / sizeof *casts; j++) if (ir_eat(&q, casts[j].n)) {
                i->op = casts[j].op;
                while (ir_eat(&q, "nuw ") || ir_eat(&q, "nsw ") || ir_eat(&q, "nneg ")) {}
                u32 from = ir_type(&q);
                VAL(from == 65 ? 64 : from);
                u32 to = ir_eat(&q, "to ") ? ir_type(&q) : from;
                i->bits = (u8)(i->op == IR_AND ? to : from);
                if (from != to && (from == 65 || to == 65) && i->op == I_COPY && from + to > 128) i->op = to == 65 ? IR_DBL : IR_INT;
                if (i->op == IR_AND) { args[na++] = (Arg){.k = to == 1 ? 1 : (1ll << to) - 1, .id = -1}; i->n = 2; i->bits = 64; }
                if (i->op == IR_SAR) { args[na++] = (Arg){.id = -1}; i->n = 2; if (to != 64) what = "sext"; }
                what = NULL;
            }
            if (what) break;
        }
        const char *end = strchr(line, '\n'), *tb = strstr(line, "!tbaa !");
        if (tb && tb < end) i->cls = ir_cls[atoi(tb + 7)];
        if (i->op == I_LOAD && (i->cls == C_TAG || i->cls == C_KNOWN) && vals < 14) i->mark = (short)vals++;
        ni++;
        b->n = (u16)(in + ni - b->i);
    }
    if (nb > 128 || ni > 1000 || ways > 192) what = "size";
    if (what) { if (getenv("PH_IRLOG")) fprintf(stderr, "ir: %s: %s at %.60s\n", op_names[op], what, where); done[op] = &bad; return NULL; }
    (void)text;
    Code *c = malloc(sizeof *c);
    *c = (Code){memcpy(malloc(nb * sizeof *bl), bl, nb * sizeof *bl), nb, nv};
    Arg *ka = memcpy(malloc(na * sizeof *ka), args, na * sizeof *ka);
    Inst *ki = memcpy(malloc(ni * sizeof *ki), in, ni * sizeof *ki);
    for (u32 j = 0; j < ni; j++) ki[j].a = ka + (ki[j].a - args);
    for (u32 j = 0; j < nb; j++) c->b[j].i = ki + (c->b[j].i - in);
    // Reverse postorder: a block after those that come before it, but for loops.
    u16 stack[256], n = 0, at = (u16)nb;
    u8 next[128] = {0}, in_[128] = {0};
    for (stack[n++] = 0, in_[0] = 1; n; ) {
        Block *x = c->b + stack[n - 1];
        Inst *l = x->i + x->n - 1;
        u32 from = l->op == I_BR ? 1 : 0, all = l->op == I_BR ? 2 : l->op == I_JMP ? 1 : 0;
        if (next[stack[n - 1]] < all) { // the second way first: it ends up later
            u32 t = (u32)l->a[from + all - 1 - next[stack[n - 1]]++].k;
            c->b[t].preds++;
            if (!in_[t]) { in_[t] = 1; stack[n++] = (u16)t; }
        } else { x->order = --at; n--; }
    }
    return done[op] = c;
}

static double ir_double(u64 x) { double d; memcpy(&d, &x, 8); return d; }
static u64 ir_fold(int op, u64 a, u64 b) { // what each operation does
    double x = ir_double(a), y = ir_double(b), z = 0;
    i64 i = (i64)a, j = (i64)b, k;
    switch (op) {
    case IR_K: return a;
    case IR_ADD: return a + b;
    case IR_SUB: return a - b;
    case IR_MUL: return a * b;
    case IR_AND: return a & b;
    case IR_OR: return a | b;
    case IR_XOR: return a ^ b;
    case IR_SHL: return a << (b & 63);
    case IR_SHR: return a >> (b & 63);
    case IR_SAR: return (u64)(i >> (b & 63));
    case IR_SDIV: return j == 0 ? 0 : j == -1 ? 0 - a : (u64)(i / j);
    case IR_SREM: return j == 0 || j == -1 ? 0 : (u64)(i % j);
    case IR_UDIV: return b ? a / b : 0;
    case IR_UREM: return b ? a % b : 0;
    case IR_EQ: return a == b;
    case IR_LT: return i < j;
    case IR_ULT: return a < b;
    case IR_OVA: return __builtin_add_overflow(i, j, &k);
    case IR_OVS: return __builtin_sub_overflow(i, j, &k);
    case IR_OVM: return __builtin_mul_overflow(i, j, &k);
    case IR_D2I: return x >= -9223372036854775808.0 && x < 9223372036854775808.0 ? (u64)(i64)x : 1ull << 63;
    case IR_INT: case IR_DBL: return a;
    case IR_FEQ: return x == y;
    case IR_FLT: return x < y;
    case IR_FLE: return x <= y;
    case IR_FADD: z = x + y; break;
    case IR_FSUB: z = x - y; break;
    case IR_FMUL: z = x * y; break;
    case IR_FDIV: z = x / y; break;
    case IR_FNEG: return a ^ 1ull << 63;
    case IR_FABS: return a & ~(1ull << 63);
    case IR_I2D: z = (double)i; break;
    case IR_U2D: z = (double)a; break;
    default: jit_broken("operation", "");
    }
    memcpy(&a, &z, 8);
    return a;
}
// An instruction in terms of the operations above. mk makes one: a number now, or a node of the optimizer.
typedef u64 (*Mk)(int op, u64 a, u64 b);
static u64 ir_pure(const Inst *i, const u64 *x, Mk mk) {
#define KK(n) mk(IR_K, (u64)(n), 0)
#define SEXT(v) mk(IR_SAR, mk(IR_SHL, v, KK(64 - i->bits)), KK(64 - i->bits))
    u64 a = x[0], b = i->n > 1 ? x[1] : 0, v;
    int op = i->op;
    if (op == I_COPY) return a;
    if (op == I_GEP) return mk(IR_ADD, a, i->bits ? mk(IR_SHL, b, KK(i->bits)) : b);
    if (op == I_SELECT) {
        if (i->flag & REAL) b = mk(IR_INT, b, 0);
        u64 c = i->flag & REAL ? mk(IR_INT, x[2], 0) : x[2];
        v = mk(IR_XOR, c, mk(IR_AND, mk(IR_XOR, b, c), mk(IR_SUB, KK(0), a)));
        return i->flag & REAL ? mk(IR_DBL, v, 0) : v;
    }
    bool narrow = i->bits < 64 && op < IR_D2I;
    if (narrow && (op == IR_SAR || op == IR_LT || op == IR_SDIV || op == IR_SREM)) { a = SEXT(a); if (op != IR_SAR) b = SEXT(b); }
    if (i->flag & SWAP) { u64 t = a; a = b; b = t; }
    v = mk(op, a, b);
    if (narrow && (op <= IR_MUL || op == IR_SHL || (op == IR_SAR && x[1] != KK(0)) || op == IR_SDIV || op == IR_SREM)) v = mk(IR_AND, v, KK((1ull << i->bits) - 1));
    return i->flag & NEGATE ? mk(IR_XOR, v, KK(1)) : v;
}
static i64 ir_hole(const Ins *in, u8 hole) { return hole == 'A' ? in->a * 16 : hole == 'B' ? in->b * 16 : hole == 'C' ? in->c * 16 : hole == 'J' ? (int16_t)in->a * 16 : 0; }
static Ways *ir_seen(Fn *f, const Ins *pc) {
    if (!f->seen) f->seen = calloc(f->ncode, sizeof(Ways));
    return f->seen + (pc - f->code);
}
static bool ir_step(Vm *vm, Value **r, Ins **pc) { // runs an instruction and remembers what it saw. False: the program ends, or it cannot
    if ((*pc)->op == O_HALT) { *pc = NULL; return false; } // there is no function around it
    Code *c = ir_code((*pc)->op);
    Ins *in = *pc;
    if (!c) return false;
    Ways *seen = ir_seen(FRAME(*r)->fn, in);
    u64 v[c->nv], x[8], phi[16];
    v[0] = (u64)vm; v[1] = (u64)*r; v[2] = (u64)in;
#define GET_(arg) ((arg).id >= 0 ? v[(arg).id] : (u64)((arg).k + ir_hole(in, (arg).hole)))
    for (u32 b = 0, from = 0;;) {
        Block *bl = c->b + b;
        u32 n = 0;
        for (; bl->i[n].op == I_PHI; n++) {
            const Inst *i = bl->i + n;
            for (u32 j = 0; j < i->n; j += 2) if ((u32)i->a[j + 1].k == c->b[from].text) phi[n] = GET_(i->a[j]);
        }
        for (u32 j = 0; j < n; j++) v[bl->i[j].out] = phi[j];
        for (;; n++) {
            const Inst *i = bl->i + n;
            for (u32 j = 0; j < i->n && i->op != I_BR && i->op != I_JMP; j++) x[j] = GET_(i->a[j]);
            if (i->op == I_LOAD) {
                void *p = (void *)x[0];
                u64 z = 0;
                if (i->bits == 32 && i->flag & REAL) { double d = *(float *)p; memcpy(&z, &d, 8); }
                else memcpy(&z, p, i->bits / 8);
                v[i->out] = z;
                if (i->mark < 0) continue;
                if (!(seen->set >> i->mark & 1)) { seen->set |= 1u << i->mark; seen->val[i->mark] = z; }
                else if (seen->val[i->mark] != z) seen->many |= 1u << i->mark;
            } else if (i->op == I_STORE) {
                if (i->bits == 32 && i->flag & REAL) *(float *)x[1] = (float)ir_double(x[0]);
                else memcpy((void *)x[1], x, i->bits / 8);
            } else if (i->op == I_CALL) {
                u64 z = ((API u64 (*)(u64, u64, u64, u64, u64, u64))i->call)(x[0], x[1], x[2], x[3], x[4], x[5]);
                if (i->out >= 0) v[i->out] = i->bits == 64 ? z : z & ((1ull << i->bits) - 1);
            } else if (i->op == I_BR || i->op == I_JMP) {
                u32 side = i->op == I_BR && !GET_(i->a[0]);
                if (i->op == I_BR) seen->way[(i->mark + side) / 64] |= 1ull << (i->mark + side) % 64;
                from = b;
                b = (u32)i->a[i->op == I_BR ? 1 + side : 0].k;
                break;
            } else if (i->op == I_TAIL) { *r = (Value *)x[0]; *pc = (Ins *)x[1]; return true; }
            else if (i->op == I_RET) { *pc = NULL; return false; }
            else v[i->out] = ir_pure(i, x, ir_fold);
        }
    }
}
#ifdef PH_IRDEBUG
static void ir_print(u32 op) {
    static const char *const n[] = {"k", "vm", "r", "phi", "out",
#define X(n) #n,
        IR_PURE(X)
#undef X
        "copy", "gep", "select", "PHI", "load", "store", "br", "jmp", "call", "tail", "ret"};
    Code *c = ir_code(op);
    if (!c) return;
    for (u32 b = 0; b < c->nb; b++) {
        printf("%u (text %u, order %u, preds %u)\n", b, c->b[b].text, c->b[b].order, c->b[b].preds);
        for (u32 j = 0; j < c->b[b].n; j++) {
            Inst *i = c->b[b].i + j;
            printf("   %%%d = %s.%d f%d c%d m%d %s", i->out, n[i->op], i->bits, i->flag, i->cls, i->mark, i->fn ? i->fn : "");
            for (u32 k = 0; k < i->n; k++) if (i->a[k].id >= 0) printf(" %%%d", i->a[k].id); else printf(" %lld%.*s", (long long)i->a[k].k, i->a[k].hole != 0, (char *)&i->a[k].hole);
            puts("");
        }
    }
}
#endif
