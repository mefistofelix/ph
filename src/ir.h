// ir.h: the optimizer. Clang compiles the operations of ph.h to its own IR (build/ir.ll). That text is read here when an
// operation is first needed, and is used twice: to run the operation and see which ways it takes (ir_step), and to optimize
// the loops that were seen (ir_compile). So an operation is still written once, as op_X.
static const char ir_text[] = {
#embed "ir.ll" suffix(, 0)
};
// Values are 64 bits: integers extended with zeros, doubles as they are in memory.
#define IR_PURE(X) X(ADD) X(SUB) X(MUL) X(AND) X(OR) X(XOR) X(SHL) X(SHR) X(SAR) X(SDIV) X(SREM) X(UDIV) X(UREM) X(EQ) X(LT) X(ULT) X(OVA) X(OVS) X(OVM) \
    X(D2I) X(INT) X(FEQ) X(FLT) X(FLE) X(FADD) X(FSUB) X(FMUL) X(FDIV) X(FNEG) X(FABS) X(FROUND) X(FSGL) X(I2D) X(U2D) X(DBL)
#define X(n) IR_##n,
enum { IR_K, IR_VM, IR_R, IR_PHI, IR_OUT, IR_PURE(X) I_COPY, I_GEP, I_SELECT, I_PHI, I_LOAD, I_STORE, I_BR, I_JMP, I_CALL, I_TAIL, I_RET };
#undef X
// What a load or a store may touch. Two of different kinds never meet: elements and data are never the header of something.
enum { C_ELEM, C_TAG, C_CHAIN, C_RC, C_KNOWN, C_NAMES, C_STR, C_INS, C_ARRV, C_ROOM, C_FIELD }; // C_KNOWN: functions and types, worth guessing like the names of a record. From C_FIELD on, one each
enum { SWAP = 1, NEGATE = 2, REAL = 4 };
typedef struct { i64 k; short id; u8 hole; } Arg; // a local, or a number plus one of HA HB HC HJ
typedef struct { u8 op, bits, flag, cls, n; short out, mark; Arg *a; const char *fn; void *call; } Inst; // mark: which bit of Ways
typedef struct { Inst *i; u16 n, text, order, preds; } Block; // text: a switch becomes many blocks, all with the number of the first
typedef struct { Block *b; u32 nb, nv; } Code;
typedef struct Ways { u64 way[3]; u32 set, many; u64 val[14]; } Ways; // of an instruction: the ways taken, the values of the loads worth guessing
enum { SHUT = 191 }; // a way that no instruction has: it was seen, and it takes none
static const char *ir_fns[O_COUNT];
static u8 ir_cls[4096], ir_rare[4096]; // by number of metadata: the class of a load, the unlikely sides of a branch

static bool ir_is(const char *p, const char *w) { while (*w && *p == *w) { p++; w++; } return !*w; }
static const char *ir_in(const char *p, const char *w) { // in what is left of the line
    for (; *p != '\n'; p++) if (ir_is(p, w)) return p;
    return NULL;
}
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
        if (ir_is(q, "\"branch_weights\"")) { // LIKELY and UNLIKELY
            q = strstr(q, "i32 ") + 4;
            i64 yes = strtoll(q, &q, 10), no = ir_is(q, ", i32 ") ? strtoll(q + 6, &q, 10) : yes;
            if (*q == '}') ir_rare[id] = (u8)(yes * 32 < no ? 1 : no * 32 < yes ? 2 : 0);
        }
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
        if (s < 0) ir_cls[i] = ir_is(n, "int\"") ? C_RC : ir_is(n + 3, "_ZTS2Fn\"") || ir_is(n + 3, "_ZTS4Type\"") ? C_KNOWN : ir_is(n + 3, "_ZTS4Room\"") ? C_ROOM : C_ELEM; // the names inside Names are read by index, but they never change
        else if (value && off < 16) ir_cls[i] = off == 0 ? C_ELEM : off == 8 ? C_TAG : C_CHAIN;
        else if (ir_is(n, "Str\"") && off) ir_cls[i] = C_STR;
        else if (ir_is(n, "Ins\"") && !off) ir_cls[i] = C_INS;
        else if (ir_is(n, "Room\"")) ir_cls[i] = C_ROOM;
        else if (ir_is(n, "Word\"")) ir_cls[i] = C_STR;
        else if ((arr || mem || ir_is(n, "Str\"") || ir_is(n, "Clo\"") || ir_is(n, "Names\"")) && !off) ir_cls[i] = C_RC;
        else if ((arr && (off == offsetof(Arr, type) || off == offsetof(Arr, room))) || (mem && off < 16) || ((ir_is(n, "Clo\"") || ir_is(n, "Cfn\"")) && off == 8)) ir_cls[i] = C_KNOWN;
        else if (arr && off == offsetof(Arr, names)) ir_cls[i] = C_NAMES;
        else if ((arr && off == offsetof(Arr, v)) || (s >= 0 && ir_is(n, "Fn\"") && off == offsetof(Fn, k))) ir_cls[i] = C_ARRV; // a list of Value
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
            const char *e = strchr(p, '('), *h = ir_in(p, "@H");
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
    static bool ready;
    if (!ready) { ready = true; ir_init(); }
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
            while ((q = ir_in(q, "label %"))) { q += 7; GOES(atoi(q)); }
            if (i->op == I_BR && (q = ir_in(line, "!prof !"))) i->cls = ir_rare[atoi(q + 7)];
        } else if (ir_eat(&q, "switch ")) { // a chain of tests
            u32 bits = ir_type(&q), first = (u32)b->text;
            Arg v = ir_arg(&q, bits);
            int other = atoi(ir_in(q, "label %") + 7), last = -1;
            u16 count = 0;
            for (p = strchr(p, '\n') + 1; *(q = ir_word(p)) != ']'; p = strchr(p, '\n') + 1) {
                if (last >= 0) { b->n = (u16)(in + ni - b->i); b = bl + nb; *b = (Block){.i = in + ni, .text = (u16)first}; }
                Arg k = ir_arg(&q, bits);
                last = atoi(ir_in(q, "label %") + 7);
                nv++;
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
            u32 z = ir_eat(&q, "%struct.Value") ? 4 : ir_eat(&q, "%struct.Entry") || ir_eat(&q, "%struct.Found") ? 5 : ir_eat(&q, "i8") ? 0 : ir_eat(&q, "i32") ? 2 : ir_eat(&q, "i64") || ir_eat(&q, "%struct.Word") || ir_eat(&q, "ptr") ? 3 : 99;
            if (z == 99) { what = "pointer"; break; }
            i->op = I_GEP; i->bits = (u8)z; q++;
            VAL(64); q++; VAL(64);
        } else if (ir_eat(&q, "phi ")) {
            u32 t = ir_type(&q);
            i->op = I_PHI; i->bits = (u8)(t & ~1u ? t & ~1u : 1); i->flag = t & 1 && t > 1 ? REAL : 0;
            do { q = strchr(q, '[') + 1; VAL(i->bits); q = strchr(q, '%') + 1; GOES(atoi(q)); q = strchr(q, ']') + 1; } while (*q == ',' && ir_word(q + 1)[0] == '[');
        } else if (ir_eat(&q, "select ")) {
            i->op = I_SELECT; i->mark = (short)ways; ways += 2; VAL(1); q++;
            const char *t = q; u32 bits = ir_type(&t);
            i->bits = (u8)(bits & ~1u ? bits & ~1u : 1); i->flag = bits & 1 && bits > 1 ? REAL : 0;
            VAL(i->bits); q++; VAL(i->bits);
        } else if (ir_eat(&q, "icmp ") || ir_eat(&q, "fcmp ")) {
            bool f = ir_in(line, "= fcmp");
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
                if ((from == 33 && to == 32) || (from == 32 && to == 33 && i->op == I_COPY)) { what = "a float as an integer"; break; } // here a float is a double
                i->bits = (u8)(i->op == IR_AND ? to : from);
                if (from != to && (from == 65 || to == 65) && i->op == I_COPY && from + to > 128) i->op = to == 65 ? IR_DBL : IR_INT;
                if (i->op == IR_AND) { args[na++] = (Arg){.k = to == 1 ? 1 : (1ll << to) - 1, .id = -1}; i->n = 2; i->bits = 64; }
                if (i->op == IR_SAR) { args[na++] = (Arg){.id = -1}; i->n = 2; if (to != 64) what = "sext"; }
                what = NULL;
            }
            if (what) break;
        }
        const char *tb = ir_in(line, "!tbaa !");
        if (tb) i->cls = ir_cls[atoi(tb + 7)];
        if (i->op == I_LOAD && (i->cls == C_TAG || i->cls == C_KNOWN || i->cls == C_NAMES || i->cls == C_CHAIN) && vals < 14) i->mark = (short)vals++;
        ni++;
        b->n = (u16)(in + ni - b->i);
    }
    if (nb > 128 || ni > 1000 || ways > SHUT) what = "size";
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
    case IR_FROUND: { double d = (float)x; u64 w; memcpy(&w, &d, 8); return w; } // to a float
    case IR_FSGL: { float f = (float)x; u32 w; memcpy(&w, &f, 4); return w; }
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
    if (narrow && op == IR_ADD && i->a[1].id < 0) b = KK((i64)(i->a[1].k << (64 - i->bits)) >> (64 - i->bits)); // -1, not 2^32 - 1
    v = mk(op, a, b);
    if (narrow && (op <= IR_MUL || op == IR_SHL || (op == IR_SAR && x[1] != KK(0)) || op == IR_SDIV || op == IR_SREM)) v = mk(IR_AND, v, KK((1ull << i->bits) - 1));
    return i->flag & NEGATE ? mk(IR_XOR, v, KK(1)) : v;
}
static i64 ir_hole(const Ins *in, u8 hole) { return hole == 'A' ? in->a * 16 : hole == 'B' ? in->b * 16 : hole == 'C' ? in->c * 16 : hole == 'J' ? (int16_t)in->a * 16 : 0; }
static void ir_guess(int op, Ways *w);
static bool ir_guessing; // it was only tried: see dry_run
static Past *ir_guesses, **ir_past = &ir_guesses, **ir_turn1; // of the version that is being made
static bool ir_met(const Ways *w) { return w->set | w->way[0] | w->way[1] | w->way[2]; }
static Ways *ir_seen(Fn *f, const Ins *pc) {
    Past *s = *ir_past, *all = ir_guesses;
    while (s && s->f != f) s = s->next;
    if (!s) { s = malloc(sizeof *s); *s = (Past){*ir_past, f, calloc(f->ncode, sizeof(Ways))}; *ir_past = s; }
    Ways *w = s->w + (pc - f->code);
    if (!ir_guessing || dry.on) return w;
    while (all && all->f != f) all = all->next;
    if (!ir_met(w) && all) *w = all->w[pc - f->code];
    if (!ir_met(w)) ir_guess(pc->op, w);
    return w;
}
static void ir_went(Ways *w, int way) { w->way[way / 64] |= 1ull << way % 64; }
static bool ir_light(const Inst *i) { return !strcmp(i->fn, "ph_free") || !strcmp(i->fn, "ph_up") || !strcmp(i->fn, "ph_less") || !strcmp(i->fn, "ph_many"); } // a call that does not count as one
// Of an instruction that was never seen, the ways it may take: what the C says is likely, and what does not have to call.
static void ir_guess(int op, Ways *w) {
    Code *c = ir_code(op);
    if (!c) return;
    bool calls[c->nb];
    memset(calls, 0, sizeof calls);
    for (bool more = true; more; ) {
        more = false;
        for (u32 b = c->nb; b--; ) if (!calls[b]) {
            const Block *x = c->b + b;
            const Inst *last = x->i + x->n - 1;
            bool y = last->op == I_BR ? calls[last->a[1].k] && calls[last->a[2].k] : last->op == I_JMP && calls[last->a[0].k];
            for (u32 j = 0; j < x->n; j++) y |= x->i[j].op == I_CALL && !ir_light(x->i + j);
            more |= calls[b] = y;
        }
    }
    for (u32 b = 0; b < c->nb; b++) for (u32 j = 0; j < c->b[b].n; j++) {
        const Inst *i = c->b[b].i + j;
        if (i->op == I_SELECT) { ir_went(w, i->mark); ir_went(w, i->mark + 1); }
        else if (i->op == I_BR) for (int side = 0; side < 2; side++) {
            if (!side && j && i[-1].op == IR_EQ && i[-1].out == i->a[0].id && i[-1].a[1].id < 0 && !(i[-1].flag & NEGATE) && (i[-1].a[1].k == T_MEM || i[-1].a[1].k == T_UNDEF)) continue; // only if one comes by
            if (!(i->cls >> side & 1) && (!calls[i->a[1 + side].k] || calls[i->a[2 - side].k])) ir_went(w, i->mark + side);
        }
    }
}
static bool ir_step(Th *th, Value **r, Ins **pc, Ways *seen) { // runs an instruction and notes what it sees, there or in ir_past. False: the program ends, or it cannot
    if ((*pc)->op == O_HALT) { *pc = NULL; return false; } // there is no function around it
    Code *c = ir_code((*pc)->op);
    Ins *in = *pc;
    if (!c) return false;
    if (!seen) seen = ir_seen(FRAME(*r)->fn, in);
    u64 v[c->nv], x[8], phi[16];
    v[0] = (u64)th; v[1] = (u64)*r; v[2] = (u64)in;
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
                if (i->op == I_BR) ir_went(seen, i->mark + side);
                from = b;
                b = (u32)i->a[i->op == I_BR ? 1 + side : 0].k;
                break;
            } else if (i->op == I_TAIL) { *r = (Value *)x[0]; *pc = (Ins *)x[1]; return true; }
            else if (i->op == I_RET) { *pc = NULL; return false; }
            else {
                if (i->op == I_SELECT) ir_went(seen, i->mark + !x[0]);
                v[i->out] = ir_pure(i, x, ir_fold);
            }
        }
    }
}
// ---- A dry run, for an executable made without running the program. Every instruction is executed, by the same C, in the order they are written and not
// in that in which they would run, on the values that come by; then again, now and then jumping, as long as a loop shows something new. What it does is noted
// as if it had run: the types, the shape of records, which function a name is. Nothing gets out: what would touch the world is not called, and a value that
// nobody can know is T_UNDEF. A wrong guess costs speed, never the result.
typedef struct Try_ { struct Try_ *up; Fn *f; Version **in; bool *again; } Try_; // a function that is being tried. in: for each region the version it is in. again: after its first turn
static struct { Try_ *top; struct { Value gives, made; u32 times; u8 *met; } *f; u32 n, steps, news, chance; Value lost; } tries; // of each function: a result, a closure of it, how many times it was tried, the instructions it went through
enum { TRY_STEPS = 200000, TRY_TIMES = 16, TRY_UP = 4 };
static bool unknown(const Value *v) { return v->t == T_UNDEF && !v->i; }
static bool dry_chance(void) { return (tries.chance = tries.chance * 1103515245 + 12345) >> 16 & 1; }
static bool dry_add(Ways *to, const Ways *w) { // is there anything new?
    Ways old = *to;
    for (u32 i = 0; i < 3; i++) to->way[i] |= w->way[i];
    for (u32 i = 0; i < 14; i++) if (w->set >> i & 1) {
        if (!(to->set >> i & 1)) to->val[i] = w->val[i];
        if (to->val[i] != w->val[i] || w->val[i] == T_UNDEF) to->many |= 1u << i;
        to->set |= 1u << i;
    }
    to->many |= w->many;
    return memcmp(&old, to, sizeof old);
}
static void dry_note(Fn *f, const Ins *in, const Ways *seen) { // for the regions it is in, and for who does not know in which
    ir_past = &ir_guesses;
    tries.news += dry_add(ir_seen(f, in), seen);
    int up = TRY_UP;
    for (Try_ *t = tries.top; t && up--; t = t->up) for (u32 j = 0; j < t->f->nloops; j++) if (t->in[j]) {
        ir_past = &t->in[j]->first; tries.news += dry_add(ir_seen(f, in), seen);
        if (t->again[j]) { ir_past = &t->in[j]->past; tries.news += dry_add(ir_seen(f, in), seen); }
    }
}
static Version *dry_version(Fn *f, Loop *l, Value *r, Version *in) { // in: where it already is
    u64 kinds[f->nregs];
    bool *alive = ir_alive(f, l->start);
    for (u32 i = 0; i < f->nregs; i++) kinds[i] = !alive[i] || unknown(r + i) ? ANY : ir_kind(r + i);
    if (in) for (u32 i = 0; i < f->nregs; i++) if (in->kinds[i] < VARIES && (kinds[i] & 15) != (in->kinds[i] & 15)) in->kinds[i] = VARIES; // an array of another kind is for another version
    for (Version *v = l->ver; v < l->ver + l->nver; v++) {
        u32 i = 0;
        while (i < f->nregs && (v->kinds[i] == VARIES || v->kinds[i] == kinds[i])) i++;
        if (i == f->nregs) return v;
    }
    if (l->nver == 4 || (l->nver && !l->ver->dry)) return NULL; // it did run
    l->ver[l->nver] = (Version){.dry = true, .kinds = memcpy(malloc(sizeof kinds), kinds, sizeof kinds)};
    return l->ver + l->nver++;
}
static void dry_room(Th *th) { // running may load files, that have functions
    tries.f = realloc(tries.f, th->vm->nfns * sizeof *tries.f);
    memset(tries.f + tries.n, 0, (th->vm->nfns - tries.n) * sizeof *tries.f);
    while (tries.n < th->vm->nfns) tries.f[tries.n++].gives.t = T_UNDEF;
}
static void dry_run(Th *th) { // the function whose frame is at th->r, that then returns
    Fn *f = FRAME(th->r)->fn;
    u32 nregs = f->nregs, id = f->id;
    if (id >= tries.n) dry_room(th);
    if (!f->loops) loops_find(f);
    if (!tries.f[id].met) tries.f[id].met = calloc(f->ncode, 1);
    tries.f[id].times++;
    Version *in[f->nloops];
    u32 news[f->nloops], quiet[f->nloops];
    bool again[f->nloops];
    memset(in, 0, sizeof in); memset(again, 0, sizeof again); memset(news, 0, sizeof news); memset(quiet, 0, sizeof quiet);
    for (u32 j = f->nlocals; j < nregs; j++) th->r[j] = (Value){.t = T_UNDEF}; // there may be anything
    Try_ t = {tries.top, f, in, again};
    tries.top = &t;
    for (u32 i = 0, next; i < f->ncode; i = next) {
        Ins *p = f->code + i, *pc = p;
        Value *r = th->r, *a = r + p->a, *b = r + p->b, *c = r + p->c;
        u32 op = base_op[p->op], to = jumps(p->op) ? i + (u32)(int)(int16_t)p->a : i + 1, base = (u32)(r - th->stack);
        bool k = op != p->op, call = op == O_CALL || op == O_CALLR || op == O_TCALL, leaves = op == O_RET || op == O_RETR, out = false;
        for (u32 j = 0; j < f->nloops; j++) {
            Loop *l = f->loops + j;
            bool inside = i >= l->start && i <= l->end;
            if (!inside && !l->once) in[j] = NULL; else if (i == l->start && (!l->once || !i)) { again[j] = in[j]; in[j] = dry_version(f, l, r, in[j]); }
            out |= !l->once && inside && to > l->end;
        }
        // Where to go after it.
        next = i + 1;
        Loop *l = to <= i ? loop_find(f, f->code + to) : NULL;
        if (l) {
            u32 j = (u32)(l - f->loops);
            if (news[j] != tries.news) quiet[j] = 0; else quiet[j]++;
            news[j] = tries.news;
            if (quiet[j] < 2 && tries.steps < TRY_STEPS) next = to;
        } else if (to > i + 1 && !out && ((tries.f[id].met[i] && dry_chance()) || (op == O_JMP && to == i + 2 && f->code[i + 1].op == O_CALL))) next = to; // the last is that of METHOD
        tries.f[id].met[i] = 1;
        if (op == O_THROW) continue;
        // On what nobody knows it does nothing, unless it only moves it.
        bool gives = ir_writes(p, p->a, f) || call || op == O_AS || op == O_IS || op == O_ISA || op == O_LPOP, lost, note = true;
        if (call) lost = !k && (unknown(c) || c->t != T_FN);
        else if (op == O_METHOD) lost = unknown(b + 2);
        else if (op == O_MOV || op == O_TAKE || op == O_FREE || op == O_LIT || op == O_FILL || op == O_PUSH || op == O_CLOSURE || leaves) lost = false;
        else if (op == O_AS) { if (unknown(b)) { b->t = T_NULL; note = false; } lost = false; }
        else lost = (ir_reads(p, p->a, f) && !jumps(p->op) && op < O_LREF && unknown(a)) || (ir_reads(p, p->b, f) && unknown(b)) || (!k && op != O_LPUT && ir_reads(p, p->c, f) && unknown(c)) || ((op == O_FE || op == O_FKEY) && unknown(b + 1)) || (op > O_LREF && op <= O_LPOP && th->ref && unknown(th->ref));
        if (op == O_LREF && unknown(a)) lost = true;
        Fn *f2 = call ? (k ? f->k + p->c : c)->t == T_FN ? (k ? f->k + p->c : c)->f->fn : NULL : NULL;
        if (f2 && f2->id >= tries.n) dry_room(th);
        leaves |= op == O_TCALL && f2 && f2->code; // a native one gives its result here, and RET comes next
        if (f2 && f2->code && (tries.f[f2->id].times >= TRY_TIMES || tries.steps >= TRY_STEPS)) { // enough
            for (u32 j = 0; j < p->b; j++) if (op != O_CALLR || !IS_REF(f2, j)) leave(th, a + 2 + j);
            a[1].t = T_NULL;
            if (op != O_TCALL) set(th, a, copy(tries.f[f2->id].gives));
            continue;
        }
        Value *q = r;
        if (leaves && !lost) { // on a copy of the frame, there may be more to see in this one
            q = r + nregs + 2;
            if (q + nregs > th->top) lost = true;
            else { for (u32 j = 0; j < nregs; j++) q[j] = share(r + j); *FRAME(q) = (Frame){f, &th->halt, f->k, nregs + 2, FRAME(r)->nargs}; th->r = q; }
        }
        if (op == O_GET && !k && !lost && b->t == T_ARR && c->t == T_INT && b->a->count && !b->a->names) { Str *s; Value *v = arr_at(b->a, c->i, NULL); if (!v) { i64 first = key_of(b->a, 0, &s); if (!s) c->i = first; } } // one that is there
        dry.failed = false;
#ifdef PH_IRDEBUG
        if (getenv("PH_IRTRY")) fprintf(stderr, "%s:%u %s ...\n", f->name, i, op_names[p->op]);
#endif
        if (op == O_METHOD && !lost) { Value self = copy(b[2]); ir_step(th, &q, &pc, &(Ways){0}); lost = dry.failed; q = th->r; pc = p; set(th, b + 2, self); } // the second time it is found at once
        Value *of = lost || !k ? NULL : op == O_GET ? b : op == O_METHOD ? b + 2 : op == O_LIDX ? th->ref : NULL;
        if (of) named(of, f->k + p->c); // so is a key
        if (!lost) {
            Ways seen = {0};
            tries.steps++;
            for (Value *top = NULL; !lost && top != th->top; ) { top = th->top; lost = !ir_step(th, &q, &pc, &seen) || dry.failed; } // again if the stack grew
            if (jumps(p->op) && op != O_METHOD && op != O_JARG) ir_guess(p->op, &seen); // it may go either way
            if (!lost && note) dry_note(f, p, &seen);
        }
#ifdef PH_IRDEBUG
        if (getenv("PH_IRTRY")) fprintf(stderr, "%*s%s:%u %s%s a %u b %u c %u\n", (int)tries.steps % 1, "", f->name, i, op_names[p->op], lost ? dry.failed ? " FAILED" : " lost" : "", r[p->a < nregs ? p->a : 0].t, b->t, k ? f->k[p->c].t : c->t);
#endif
        if (!lost && call && f2->code) dry_run(th);
        r = th->r = th->stack + base; a = r + p->a; b = r + p->b; c = r + p->c;
        if (leaves) {
            Value v = r[nregs];
            if (!lost && !unknown(&v) && (unknown(&tries.f[id].gives) || dry_chance())) { drop(th, tries.f[id].gives); tries.f[id].gives = v; }
            r[nregs].t = r[nregs + 1].t = T_NULL;
            for (u32 j = 0; r + 2 * nregs + 2 <= th->top && j < nregs; j++) leave(th, r + nregs + 2 + j); // what RETR leaves
            continue;
        }
        if (lost) {
            Value none = {.t = T_UNDEF};
            if (op == O_METHOD) b->i = 0, b->t = T_UNDEF;
            else if (op == O_FE) { set(th, c, none); set(th, b + 1, none); }
            else if (gives) set(th, a, none);
            else if (op >= O_LREF && op <= O_LPOP) { tries.lost = none; th->ref = &tries.lost; }
        } else if (op == O_METHOD || op == O_JARG || op == O_JNN) next = (u32)(pc - f->code);
        else if (op == O_FE && !b[1].i) { set(th, c, (Value){.t = T_UNDEF}); set(th, b + 1, (Value){.t = T_UNDEF}); } // it is empty
        else if (op == O_CLOSURE) set(th, &tries.f[a->f->fn->id].made, copy(*a));
    }
    tries.top = t.up;
    Value *r = th->r;
    for (u32 i = 0; i < nregs; i++) if (!GIVEN_REF(FRAME(r), i)) leave(th, r + i);
    r[-2] = copy(tries.f[id].gives); r[-1].t = T_NULL;
    th->r = r - FRAME(r)->delta;
}
static void dry_program(Th *th, Fn *main, u32 nfns) {
    dry.on = ir_guessing = true;
    dry_room(th);
    th->out = out_new(th, th->out); // nobody sees what it writes
    th->stack = calloc(STACK + MARGIN, sizeof(Value));
    th->top = th->stack + STACK;
    for (u32 i = 0; i <= 2 * nfns; i++) { // the program, then the closures it made and did not call, then what nobody called
        Fn *f = i ? th->vm->fns[(i - 1) % nfns] : main;
        Value *r = th->stack + 2, *made = &tries.f[f->id].made;
        if (!f->code || tries.f[f->id].times || !strcmp(f->file, "prelude") || (i && i <= nfns && made->t != T_FN)) continue;
        for (u32 j = 0; j < f->nregs; j++) r[j] = (Value){.t = i && j < f->nparams ? T_UNDEF : T_NULL};
        for (u32 j = 0; made->t == T_FN && j < f->ncap; j++) r[f->cap[j].to] = copy(made->f->cap[j]);
        *FRAME(r) = (Frame){f, &th->halt, f->k, 0, f->nparams};
        th->r = r;
        dry_run(th);
    }
    Echo *quiet = th->out; quiet->s->len = 0; th->out = quiet->up; th->out->rc++; out_drop(th, quiet);
    dry.on = false;
}
// ---- Optimizer
// Rules. 1: variables, arrays, fields are memory, and what is known of it is not read again. 2: what is known follows the ways, and where
// two meet only what both know stays. 3: a loop has one turn of its own before it, so what does not change is found there. 4: a way never
// seen leaves, and is added when it turns out to be used. 5: what is not understood is called, after writing everything back. 6: a value
// without a register stays in memory.
// A node is a value: a number, a leaf (what a load gives, a meeting of ways) or an operation on nodes. The same operation is the same node.
typedef struct { u8 op, real, cls, bits; int a, b, next, id; i64 k; } Nod;
typedef struct { int base, off, val; u8 size, cls, dirty, zero; int mem; } Fact; // memory at base + off. dirty: not written yet, there is still mem (0: who knows)
typedef struct { int node, val; } Know;
enum { OURS = -1 << 20, MORE = OURS + 16, FACTS = 512, KNOWS = 512, LATE = 12, PATH = 34, MAX_AT = 1500, MAX_SPOT = 6000 };
typedef struct { Fact *m; Know *k; Fact late[LATE]; u16 nm, nk, nlate; bool spent, cold; } State; // late: writes to the heap wait for the end of the operation. spent: something has been done, it cannot begin again. cold: it went through a call that others do not make
typedef struct Win { Fn *fn; struct Win *up; struct At *call; int base; u32 depth; } Win; // a function of the region: base is the distance of its registers in bytes
typedef struct At { Win *w; u32 ins; u16 path[PATH]; u8 np, own; int *e, id; u32 moved; struct At *first, *next; Win *callee; State *st; Code *code; } At; // an instruction in one of its copies: which turn of each loop it is in, which call, its number, whether it is cold; up to there, own. Then the turns of the loops inside it. first: where the operation begins. moved: how many times one of its values became another
typedef struct Phi { int node; u8 kind, size, undone; bool idle; int base, off; } Phi; // kind 0: number off of the block; 1: memory. idle: it turned out to be one value, undone: how many times
typedef struct Edge { struct Spot *from, *to; State *st; int *phi; u8 side; bool on; } Edge;
enum { E_LOAD, E_STORE, E_GUARD, E_CALL, E_BR, E_JMP, E_LEAVE, E_EXIT, E_DYN, E_END };
typedef struct { u8 op, size, cls, real, want; int out, a, b, off; At *at; Ins *pc; const Inst *in; int *args; } Eff;
typedef struct Spot { At *at; Block *b; u32 bi, id, n, moved; bool todo, head, live; Edge out[2], **in; u32 nin, cin; State *st, *met; Phi *phi; u32 nphi, cphi; Eff *eff; u32 neff; struct Blk *blk; } Spot; // a block in one copy of its operation
static struct {
    Th *th; Fn *f; Loop *l; void **mem, **big; u8 *room; size_t left;
    Nod *n; int nn, cn; int hash[8192];
    At *ats[1024]; int nat; Spot **s; u32 ns, cs, nid;
    bool ok, peel, again, cut; const char *why; At *at; Spot *spot; Eff eff[512]; u32 neff;
    u32 steps;
    State *last;
    State now; Fact m[FACTS + 8]; Know k[KNOWS + 8];
} g;
static Ways *ir_ways(const At *a) { // seen by an instruction, in the turn it is in
    Past **past = ir_past;
    if (ir_turn1 && (g.l->once || !g.peel || a->path[1] == 1)) ir_past = ir_turn1;
    Ways *w = ir_seen(a->w->fn, a->w->fn->code + a->ins);
    ir_past = past;
    return w;
}
static bool ir_fail(const char *why) { if (g.ok) g.why = why; return g.ok = false; }
enum { ROOM = 1 << 18 };
static struct { void **mem; u32 n; } ir_kept; // memory of the last time: new pages cost more than the work done in them
static void *ir_raw(size_t n) {
    n = (n + 15) & ~(size_t)15;
    if (n > g.left) {
        void **p = n <= ROOM ? ir_kept.mem : NULL;
        if (p) { ir_kept.mem = *p; ir_kept.n--; } else p = malloc((n > ROOM ? n : ROOM) + 16);
        void ***list = n > ROOM ? &g.big : &g.mem;
        *p = *list; *list = p;
        g.room = (u8 *)(p + 2); g.left = n > ROOM ? n : ROOM;
    }
    void *r = g.room;
    g.room += n; g.left -= n;
    return r;
}
static void *ir_room(size_t n) { return memset(ir_raw(n), 0, n); }
static int ir_node(int op, bool real, int a, int b, i64 k, int bits, int cls) {
    u32 h = (u32)(((u64)k * 0x9E3779B97F4A7C15ull ^ (u64)a * 0xC2B2AE3D27D4EB4Full ^ (u64)b * 0x165667B19E3779F9ull ^ (u64)(op * 2 + real) * 0x27D4EB2F165667C5ull) >> 51);
    for (int i = g.hash[h]; i; i = g.n[i].next) { Nod *n = g.n + i; if (n->op == op && n->a == a && n->b == b && n->k == k && n->real == real) return i; }
    if (g.nn == g.cn) g.n = realloc(g.n, (g.cn = g.cn ? g.cn * 2 : 4096) * sizeof(Nod));
    g.n[g.nn] = (Nod){.op = (u8)op, .real = real, .cls = (u8)cls, .bits = (u8)bits, .a = a, .b = b, .k = k, .next = g.hash[h]};
    return g.hash[h] = g.nn++;
}
static int ir_num(i64 k) { return ir_node(IR_K, false, 0, 0, k, k < 0 ? 64 : k ? 64 - __builtin_clzll((u64)k) : 0, 0); }
#undef N
#define N(i) g.n[i]
static bool ir_isk(int v) { return N(v).op == IR_K; }
static bool ir_fixed(int v) { return N(v).op == IR_R || N(v).op == IR_VM; }
static bool ir_isn(int v) { return ir_isk(v) && !N(v).a; } // a number, and not an address
// A number that is an address has a name (its `a`). The C it writes runs in another process, where nothing is at the same address: there
// it says how to find it when the program begins; otherwise it is 1, or 2 for a list of Value. All of them come from a function or a type,
// or are read from where another one points to.
enum { AT_FN, AT_K, AT_CODE, AT_SIG, AT_TYPE, AT_LOADED };
typedef struct { u8 what; bool values; u32 id; i64 off; u64 at; } Name; // values: a list of Value
static struct { bool on; Name *n; u32 nn, cn, fns, types; } ir_names; // fns, types: how many there are when the program begins
static int ir_named(Name x, u64 k) { // address k, inside what is called x
    if (!ir_names.on) return ir_node(IR_K, false, 1 + x.values, 0, (i64)k, 64, 0);
    u32 i = 1;
    while (i < ir_names.nn && ir_names.n[i].at != x.at) i++;
    if (i >= ir_names.nn) {
        if (i >= ir_names.cn) ir_names.n = realloc(ir_names.n, (ir_names.cn = ir_names.cn ? ir_names.cn * 2 : 64) * sizeof(Name));
        ir_names.n[i] = x; ir_names.nn = i + 1;
    }
    return ir_node(IR_K, false, (int)i, 0, (i64)k, 64, 0);
}
static int ir_of_fn(int what, const Fn *f, u32 ins) { // the function, its constants, its code
    const void *p = what == AT_FN ? (void *)f : what == AT_K ? (void *)f->k : f->code;
    if (ir_names.on && f->id >= ir_names.fns) ir_fail("a function that is not there yet");
    return ir_named((Name){.what = (u8)what, .values = what == AT_K, .id = f->id, .at = (u64)(uintptr_t)p}, (u64)(uintptr_t)p + ins * sizeof(Ins));
}
static int ir_guessed(u64 k) { // a function, a type, how a function of C is called. 0: something that is not there yet
    if (!(k >> 16)) return ir_num((i64)k);
    if (!ir_names.on) return ir_named((Name){0}, k);
    for (u32 i = 0; i < ir_names.fns; i++) {
        const Fn *f = g.th->vm->fns[i];
        if ((u64)(uintptr_t)f == k) return ir_of_fn(AT_FN, f, 0);
        if (f->c && (u64)(uintptr_t)f->c->sig == k) return ir_named((Name){.what = AT_SIG, .id = i, .at = k}, k);
    }
    for (u32 i = 0; i < ir_names.types; i++) if ((u64)(uintptr_t)g.th->vm->types[i] == k) return ir_named((Name){.what = AT_TYPE, .id = i, .at = k}, k);
    return 0;
}
static int ir_constant(int base, int off, int size, int cls) { // what is read from there
    u64 z = 0, from = (u64)N(base).k + (u64)(i64)off;
    memcpy(&z, (void *)(uintptr_t)from, (size_t)size);
    if (size < 8 || !(z >> 16) || cls == C_STR || cls == C_TAG) return ir_num((i64)z);
    Name *n = ir_names.on ? ir_names.n + N(base).a : &(Name){.values = N(base).a == 2};
    if (n->values && cls == C_ELEM && *(u32 *)(uintptr_t)(from + 8) <= T_FLT) return ir_num((i64)z);
    for (u32 i = 0; ir_names.on && cls >= C_FIELD && i < ir_names.fns; i++) if ((u64)(uintptr_t)g.th->vm->fns[i]->code == z) return ir_of_fn(AT_CODE, g.th->vm->fns[i], 0); // execution may come in there
    return ir_named((Name){.what = AT_LOADED, .values = cls == C_ARRV, .id = (u32)N(base).a, .off = (i64)(from - n->at), .at = z}, z);
}
static int ir_guessed_names(u64 k) { // of a record
    Names *names = (Names *)(uintptr_t)k;
    Th *th = g.th;
    if (!k) return ir_num(0);
    if (!ir_names.on) { fix_names(names, false); GROW(th, th->vm->held, th->vm->nheld); th->vm->held[th->vm->nheld++] = names; return ir_named((Name){0}, k); }
    for (u32 i = 0; i < ir_names.fns; i++) for (u32 j = 0; j < th->vm->fns[i]->nk; j++) { // those of a literal
        const Value *v = th->vm->fns[i]->k + j;
        if (v->t == T_ARR && v->a->names == names) return ir_constant(ir_constant(ir_of_fn(AT_K, th->vm->fns[i], 0), (int)(j * sizeof *v), 8, C_ELEM), offsetof(Arr, names), 8, C_NAMES);
    }
    return 0;
}
static void ir_split(int v, int *base, int *off) { // an address: base and distance
    *base = v; *off = 0;
    if (N(v).op == IR_ADD && ir_isn(N(v).b) && N(N(v).b).k == (int)N(N(v).b).k) { *off = (int)N(N(v).b).k; *base = N(v).a; }
}
static int ir_root(int v) { // where an address comes from: the machine, the frame, the elements of an array, something else
    int a = v;
    while (N(a).op == IR_ADD) { int x = N(a).a, y = N(a).b; a = N(x).op == IR_VM || N(x).op == IR_R || (N(x).op == IR_OUT && N(x).cls == C_ARRV) ? x : N(y).op == IR_OUT && N(y).cls == C_ARRV ? y : x; }
    return a;
}
static u64 ir_mk(int op, u64 x, u64 y) {
    if (op == IR_K) return (u64)ir_num((i64)x);
    int a = (int)x, b = (int)y;
    bool real = op >= IR_FADD && op <= IR_DBL, two = op != IR_D2I && op != IR_INT && op != IR_DBL && op != IR_FNEG && op != IR_FABS && op != IR_FROUND && op != IR_FSGL && op != IR_I2D && op != IR_U2D;
    if (!two) b = 0;
    if (ir_isk(a) && (!two || ir_isk(b))) {
        i64 k = (i64)ir_fold(op, (u64)N(a).k, (u64)N(b).k);
        int na = N(a).a, nb = two ? N(b).a : 0;
        if (na || nb) { // an address: it can only be moved or compared
            if (op == IR_ADD && na && nb) return (u64)ir_num(k); // we are where it never goes
            if (op == IR_ADD || (op == IR_SUB && !nb)) return (u64)ir_node(IR_K, false, na ? na : nb, 0, k, 64, 0);
            if (op != IR_EQ && !((op == IR_SUB || op == IR_ULT) && na == nb)) return (u64)ir_node(op, real, a, b, 0, 64, 0);
        }
        return (u64)(real ? ir_node(IR_K, true, 0, 0, k, 64, 0) : ir_num(k));
    }
#define MK(op, a, b) (int)ir_mk(op, (u64)(a), (u64)(b))
    if (op == IR_DBL && N(a).op == IR_INT) return (u64)N(a).a;
    if (N(a).op == IR_FROUND && op == IR_FROUND) return (u64)a;
    if (N(a).op == IR_FROUND && op == IR_FSGL) a = N(a).a;
    if (op == IR_INT && N(a).op == IR_DBL) return (u64)N(a).a;
    if ((op == IR_DBL && N(a).real) || (op == IR_INT && !N(a).real)) return (u64)a;
    bool swaps = op == IR_ADD || op == IR_MUL || op == IR_AND || op == IR_OR || op == IR_XOR || op == IR_EQ;
    if (swaps && (ir_isk(a) || (!ir_isk(b) && a > b))) { int t = a; a = b; b = t; }
    bool kb = two && !real && ir_isn(b);
    i64 k = kb ? N(b).k : 0;
    if (op == IR_SUB) {
        if (kb) return ir_mk(IR_ADD, (u64)a, (u64)ir_num((i64)-(u64)k));
        if (a == b) return (u64)ir_num(0);
        if (N(b).op == IR_ADD && ir_isn(N(b).b)) return ir_mk(IR_ADD, ir_mk(op, (u64)a, (u64)N(b).a), (u64)ir_num((i64)-(u64)N(N(b).b).k));
        if (N(a).op == IR_ADD && ir_isk(N(a).b)) return ir_mk(IR_ADD, ir_mk(op, (u64)N(a).a, (u64)b), (u64)N(a).b);
    }
    if (op == IR_ADD) { // numbers go outside
        if (kb && !k) return (u64)a;
        if (N(a).op == IR_ADD && ir_isk(N(a).b)) return ir_isk(b) ? ir_mk(op, (u64)N(a).a, ir_mk(op, (u64)N(a).b, (u64)b)) : ir_mk(op, ir_mk(op, (u64)N(a).a, (u64)b), (u64)N(a).b);
        if (N(b).op == IR_ADD && ir_isk(N(b).b)) return ir_mk(op, ir_mk(op, (u64)a, (u64)N(b).a), (u64)N(b).b);
    }
    if (kb && !k && (op == IR_OR || op == IR_XOR || op == IR_SHL || op == IR_SHR || op == IR_SAR)) return (u64)a;
    if (kb && !k && (op == IR_AND || op == IR_MUL || op == IR_OVA || op == IR_OVM || op == IR_ULT)) return (u64)ir_num(0);
    if (kb && k == 1 && (op == IR_MUL || op == IR_OVM)) return op == IR_MUL ? (u64)a : (u64)ir_num(0);
    if (kb && op == IR_MUL && k > 0 && !(k & (k - 1))) return ir_mk(IR_SHL, (u64)a, (u64)ir_num(__builtin_ctzll((u64)k)));
    if (kb && op == IR_SHL && N(a).op == IR_ADD && ir_isn(N(a).b)) return ir_mk(IR_ADD, ir_mk(op, (u64)N(a).a, (u64)b), (u64)ir_num((i64)((u64)N(N(a).b).k << k)));
    if (kb && op == IR_OVS && k != INT64_MIN) return ir_mk(IR_OVA, (u64)a, (u64)ir_num(-k));
    if (op == IR_XOR && a == b) return (u64)ir_num(0);
    if (kb && op == IR_XOR && N(a).op == IR_XOR && ir_isn(N(a).b)) return ir_mk(op, (u64)N(a).a, (u64)ir_num(N(N(a).b).k ^ k));
    if (op == IR_OR && N(a).op == IR_AND && N(b).op == IR_AND && N(a).a == N(b).a && ir_isn(N(a).b) && ir_isn(N(b).b)) return ir_mk(IR_AND, (u64)N(a).a, (u64)ir_num(N(N(a).b).k | N(N(b).b).k)); // two pieces of the same
    if (kb && op == IR_SHL && N(a).op == IR_AND && ir_isn(N(a).b) && !(~(u64)N(N(a).b).k << (k & 63))) return ir_mk(op, (u64)N(a).a, (u64)b);
    int ba = N(a).bits, bb = N(b).bits;
    if (kb && op == IR_AND) {
        if (!((u64)k & ((u64)k + 1)) && ba <= bb) return (u64)a; // a mask that takes nothing away
        if (N(a).op == IR_AND && ir_isn(N(a).b)) return ir_mk(op, (u64)N(a).a, (u64)ir_num(N(N(a).b).k & k));
        if (N(a).op == IR_ADD && ir_isk(N(a).b) && N(N(a).a).op == IR_AND && N(N(a).a).b == b && !((u64)k & ((u64)k + 1))) return ir_mk(op, ir_mk(IR_ADD, (u64)N(N(a).a).a, (u64)N(a).b), (u64)b);
        if (N(a).op == IR_OR && N(N(a).a).op == IR_SHL && ir_isk(N(N(a).a).b) && N(N(N(a).a).b).k >= bb) return ir_mk(op, (u64)N(a).b, (u64)b); // two halves put together
        if (N(a).op == IR_OR && N(N(a).b).op == IR_SHL && ir_isk(N(N(a).b).b) && N(N(N(a).b).b).k >= bb) return ir_mk(op, (u64)N(a).a, (u64)b);
    }
    if (op == IR_EQ) {
        if (a == b) return (u64)ir_num(1);
        if (kb && !k && N(a).op == IR_OUT && N(a).cls == C_RC) return (u64)ir_num(0); // what is there has somebody that holds it
        if (kb && N(a).op == IR_ADD && ir_isn(N(a).b)) return ir_mk(op, (u64)N(a).a, (u64)ir_num((i64)((u64)k - (u64)N(N(a).b).k)));
        if (kb && N(a).op == IR_AND && ir_isn(N(a).b) && N(N(a).a).op == IR_ADD && ir_isn(N(N(a).a).b)) { // a narrow sum
            u64 m = (u64)N(N(a).b).k;
            int v = N(N(a).a).a;
            if (!(m & (m + 1)) && N(v).bits <= N(N(a).b).bits) return ir_mk(op, (u64)v, (u64)ir_num((i64)(((u64)k - (u64)N(N(N(a).a).b).k) & m)));
        }
        if (kb && ba == 1 && !N(a).real && k == 1) return (u64)a;
        if (kb && ba == 1 && !N(a).real && k == 0) return ir_mk(IR_XOR, (u64)a, (u64)ir_num(1));
        if (kb && ba < 64 && (u64)k >> ba) return (u64)ir_num(0);
        int ra = ir_root(a), rb = ir_root(b), xa, xb, oa, ob;
        if (kb && k <= 0 && k > -(1 << 24) && N(ra).cls == C_ARRV && N(ra).op == IR_OUT) return (u64)ir_num(0); // an element is somewhere
        if ((N(ra).cls == C_ARRV && N(ra).op == IR_OUT && (N(rb).op == IR_VM || N(rb).op == IR_R)) || (N(rb).cls == C_ARRV && N(rb).op == IR_OUT && (N(ra).op == IR_VM || N(ra).op == IR_R))) return (u64)ir_num(0); // an element is not in the frame
        ir_split(a, &xa, &oa); ir_split(b, &xb, &ob);
        if (xa == xb && oa != ob) return (u64)ir_num(0);
        if ((N(xa).op == IR_R && N(xb).op == IR_VM) || (N(xb).op == IR_R && N(xa).op == IR_VM)) return (u64)ir_num(0);
    }
    if ((op == IR_LT || op == IR_ULT) && a == b) return (u64)ir_num(0);
    if (kb && op == IR_ULT && (u64)k < 1 << 24) { // is a constant one of the registers?
        int d = N(a).op == IR_ADD && ir_isk(N(a).b) ? N(a).a : a;
        if (N(d).op == IR_SUB && ir_isk(N(d).a) && N(N(d).b).op == IR_R) return (u64)ir_num(0);
    }
    if (op == IR_LT && ir_isn(a) && N(a).k != INT64_MAX) return ir_mk(IR_XOR, ir_mk(op, (u64)b, (u64)ir_num(N(a).k + 1)), (u64)ir_num(1));
    if (op == IR_ULT && ir_isn(a)) return N(a).k == -1 || (bb < 64 && (1ull << bb) - 1 <= (u64)N(a).k) ? (u64)ir_num(0) : ir_mk(IR_XOR, ir_mk(op, (u64)b, (u64)ir_num(N(a).k + 1)), (u64)ir_num(1));
    if (kb && op == IR_ULT && k == 1) return ir_mk(IR_EQ, (u64)a, (u64)ir_num(0));
    if (kb && op == IR_ULT && ba < 64 && (1ull << ba) - 1 < (u64)k) return (u64)ir_num(1);
    int bits = op == IR_AND ? (ba < bb ? ba : bb) : op == IR_OR || op == IR_XOR ? (ba > bb ? ba : bb) : op == IR_SHR && kb ? (ba > k ? ba - (int)k : 0) : op == IR_SHL && kb ? (ba + k < 64 ? ba + (int)k : 64)
        : (op >= IR_EQ && op <= IR_OVM) || (op >= IR_FEQ && op <= IR_FLE) ? 1 : 64;
    return (u64)ir_node(op, real, a, b, 0, bits, 0);
}
static int ir_as(int v, bool real) { return N(v).real == real ? v : MK(real ? IR_DBL : IR_INT, v, 0); }

// What is known: two sorted tables, of memory and of nodes.
static int ir_fact(const State *s, int base, int off, int size) { // the place, or where it would be: then negative
    int lo = 0, hi = s->nm;
    while (lo < hi) {
        int m = (lo + hi) / 2;
        const Fact *f = s->m + m;
        if (f->base < base || (f->base == base && (f->off < off || (f->off == off && f->size < size)))) lo = m + 1; else hi = m;
    }
    return lo < s->nm && s->m[lo].base == base && s->m[lo].off == off && s->m[lo].size == size ? lo : ~lo;
}
static void ir_unfact(State *s, int i) { memmove(s->m + i, s->m + i + 1, (size_t)(--s->nm - i) * sizeof(Fact)); }
static int ir_look(int v);
static void ir_learn(State *s, int base, int off, int size, int cls, int val, bool dirty) {
    int i = ir_fact(s, base, off, size), mem = !dirty || i < 0 ? 0 : s->m[i].dirty ? s->m[i].mem : s->m[i].val;
    dirty = dirty && (!mem || ir_look(mem) != ir_look(val)); // back to what it was: there is nothing to write
    if (i < 0) {
        if (s->nm == FACTS) { ir_fail("facts"); return; }
        i = ~i;
        memmove(s->m + i + 1, s->m + i, (size_t)(s->nm++ - i) * sizeof(Fact));
    }
    s->m[i] = (Fact){base, off, val, (u8)size, (u8)cls, dirty, 0, dirty ? mem : 0};
}
static int ir_known(const Know *k, u32 n, int node) {
    int lo = 0, hi = (int)n;
    while (lo < hi) { int m = (lo + hi) / 2; if (k[m].node < node) lo = m + 1; else hi = m; }
    return lo < (int)n && k[lo].node == node ? lo : ~lo;
}
static void ir_know(State *s, int node, int val) {
    int i = ir_known(s->k, s->nk, node);
    if (i < 0) {
        if (s->nk == KNOWS) { ir_fail("knows"); return; }
        i = ~i;
        memmove(s->k + i + 1, s->k + i, (size_t)(s->nk++ - i) * sizeof(Know));
    }
    s->k[i] = (Know){node, val};
}
static int ir_look(int v) { // what is known of it here
    for (int i; (i = ir_known(g.now.k, g.now.nk, v)) >= 0; ) v = g.now.k[i].val;
    bool eq = N(v).op == IR_EQ;
    if ((eq || N(v).op == IR_ULT) && ir_isn(N(v).b)) for (int i = 0; i < g.now.nk; i++) { // it is less than another number, or it is not: that may be enough
        const Nod *n = &N(g.now.k[i].node);
        if (n->op != IR_ULT || n->a != N(v).a || !ir_isn(n->b)) continue;
        u64 k = (u64)N(N(v).b).k, l = (u64)N(n->b).k;
        if (N(g.now.k[i].val).k ? eq && k >= l : eq ? k < l : k <= l) return ir_num(0);
        if (N(g.now.k[i].val).k && !eq && l <= k) return ir_num(1);
    }
    return v;
}
static void ir_test(int c, int val) { // a condition is now known, and what follows from it
    ir_know(&g.now, c, ir_num(val));
    if (N(c).op == IR_EQ && val && ir_isk(N(c).b) && !ir_isk(N(c).a)) ir_know(&g.now, N(c).a, N(c).b);
}
static bool ir_same(const State *a, const State *b);
static State *ir_freeze(void) {
    if (g.last && ir_same(g.last, &g.now)) return g.last;
    State *s = g.last = ir_raw(sizeof *s);
    *s = g.now;
    s->m = memcpy(ir_raw(s->nm * sizeof(Fact)), g.now.m, s->nm * sizeof(Fact));
    s->k = memcpy(ir_raw(s->nk * sizeof(Know)), g.now.k, s->nk * sizeof(Know));
    return s;
}
static void ir_thaw(State *s) {
    g.last = s;
    memcpy(g.m, s->m, s->nm * sizeof(Fact)); memcpy(g.k, s->k, s->nk * sizeof(Know));
    g.now = *s; g.now.m = g.m; g.now.k = g.k;
}
static bool ir_equal(const void *a, const void *b, size_t n) { // zig's memcmp goes byte by byte
    const u32 *p = a, *q = b, *end = p + n / 4;
    for (; p + 8 <= end; p += 8, q += 8) { u32 d = 0; for (int i = 0; i < 8; i++) d |= p[i] ^ q[i]; if (d) return false; }
    for (; p < end; p++, q++) if (*p != *q) return false;
    return true;
}
static bool ir_same(const State *a, const State *b) {
    return a == b || (a->nm == b->nm && a->nk == b->nk && a->nlate == b->nlate && a->spent == b->spent && a->cold == b->cold && ir_equal(a->k, b->k, a->nk * sizeof(Know))
        && ir_equal(a->m, b->m, a->nm * sizeof(Fact)) && ir_equal(a->late, b->late, a->nlate * sizeof(Fact)));
}

// Copies of instructions, and the ways between them.
static int ir_order(const At *a, const At *b) {
    for (u32 i = 0; i < a->np && i < b->np; i++) if (a->path[i] != b->path[i]) return a->path[i] < b->path[i] ? -1 : 1;
    return (int)a->np - (int)b->np;
}
static At *ir_place(At *p) { // the one with this path
    u32 h = 0;
    for (u32 i = 0; i < p->np; i++) h = h * 31 + p->path[i];
    At **at = g.ats + (h ^ h >> 10) % 1024;
    for (At *a = *at; a; a = a->next) if (a->np == p->np && !memcmp(a->path, p->path, p->np * sizeof(u16))) return a;
    At *a = ir_room(sizeof *a);
    *a = *p;
    a->next = *at; *at = a;
    a->id = g.nat++;
    if (g.nat > MAX_AT) ir_fail("too long");
    a->code = ir_code(a->w->fn->code[a->ins].op);
    if (a->code) a->e = ir_room(a->code->nv * sizeof(int));
    a->first = a; a->callee = NULL;
    return a;
}
static At *ir_go(At *from, Win *w, u32 ins) { // where an instruction of w goes on
    At p = {.w = w, .ins = ins};
    if (w->call) { memcpy(p.path, w->call->path, sizeof p.path); p.np = w->call->np; }
    bool same = from && from->w == w, cold = g.now.cold;
    u32 at = p.np;
    for (u32 best = 0, n = 0; n < w->fn->nloops; n++) { // the loops around it, from outside
        Loop *l = NULL;
        for (u32 i = 0; i < w->fn->nloops; i++) {
            Loop *x = w->fn->loops + i;
            if (x->once || x->start > ins || x->end < ins) continue;
            u32 size = x->end - x->start + 1;
            if ((!best || size < best) && (!l || size > l->end - l->start + 1)) l = x;
        }
        if (!l) break;
        best = l->end - l->start + 1;
        u16 turn = ins == l->start;
        if (same && from->ins >= l->start && from->ins <= l->end) {
            turn = 0;
            for (u32 i = at; i + 2 < from->own; i += 2) if (from->path[i] == l->start) turn = from->path[i + 1];
            if (ins == l->start && from->ins >= ins) turn = cold ? 1 : turn < 2 ? turn + 1 : 2;
        }
        if (ins == l->start) g.now.cold = false;
        if (turn == 1 && !g.peel) for (u32 i = 0; i < w->fn->nloops; i++) { Loop *x = w->fn->loops + i; if (x != l && !x->once && x->start >= l->start && x->end <= l->end) turn = 2; }
        if (p.np + 6 > PATH) { ir_fail("too deep"); return from; }
        p.path[p.np++] = (u16)l->start; p.path[p.np++] = turn;
    }
    p.path[p.np++] = (u16)ins; p.path[p.np++] = g.now.cold; p.own = p.np; // what went through a rare call goes on in copies of its own, until a loop begins again: what it forgot, the others still know
    return ir_place(&p);
}
static Spot *ir_spot(At *a, u32 bi) {
    u32 lo = 0, hi = g.ns;
    Block *b = a->code ? a->code->b + bi : NULL;
    u32 order = b ? b->order : 0;
    while (lo < hi) {
        u32 m = (lo + hi) / 2;
        int c = ir_order(g.s[m]->at, a);
        if (!c) c = (int)(g.s[m]->b ? g.s[m]->b->order : 0) - (int)order;
        if (c < 0) lo = m + 1; else hi = m;
    }
    if (lo < g.ns && g.s[lo]->at == a && g.s[lo]->bi == bi) return g.s[lo];
    if (g.ns >= MAX_SPOT) { ir_fail("too big"); return g.s[0]; }
    if (g.ns == g.cs) g.s = realloc(g.s, (g.cs = g.cs ? g.cs * 2 : 256) * sizeof *g.s);
    memmove(g.s + lo + 1, g.s + lo, (g.ns++ - lo) * sizeof *g.s);
    Spot *s = g.s[lo] = ir_room(sizeof *s);
    *s = (Spot){.at = a, .b = b, .bi = bi, .id = g.nid++};
    return s;
}
static void ir_gives(At *a, int id, int v) { a->moved += a->e[id] != v; a->e[id] = v; } // one of its values
static int ir_arg_of(const At *a, const Arg *x) { // the node of an operand
    return x->id >= 0 ? ir_look(a->e[x->id]) : ir_num(x->k + ir_hole(a->w->fn->code + a->ins, x->hole));
}
static void ir_unlink(Edge *e) {
    Spot *t = e->to;
    for (u32 i = 0; i < t->nin; i++) if (t->in[i] == e) { memmove(t->in + i, t->in + i + 1, (--t->nin - i) * sizeof *t->in); break; }
    t->todo = true;
    e->to = NULL;
    g.cut |= t->head && t->nin;
}
static void ir_reach(Spot *first) { // a way that is no more may leave behind a loop that only comes from itself, and would go on for ever: who is not reached goes away
    Spot **next = ir_room((g.ns + 1) * sizeof *next);
    u32 n = 1;
    for (u32 i = 0; i < g.ns; i++) g.s[i]->live = false;
    (next[0] = first)->live = true;
    while (n) { Spot *s = next[--n]; for (int j = 0; j < 2; j++) if (s->out[j].to && !s->out[j].to->live) (next[n++] = s->out[j].to)->live = true; }
    for (u32 i = 0; i < g.ns; i++) for (int j = 0; j < 2; j++) if (!g.s[i]->live && g.s[i]->out[j].to) ir_unlink(g.s[i]->out + j);
    g.cut = false;
}
static bool ir_after(const Spot *a, const Spot *b) { // or the same: then a way from a to b goes back
    int c = ir_order(a->at, b->at);
    return (c ? c : (int)a->b->order - (int)b->b->order) >= 0;
}
static void ir_send(u32 side, At *to, u32 bi) { // the way out of the current spot, with what is known now
    Spot *t = ir_spot(to, bi), *from = g.spot;
    if (!g.ok) return;
    Edge *e = from->out + side;
    int *phi = NULL, n = 0;
    if (t->b) while (t->b->i[n].op == I_PHI) n++;
    if (n) phi = ir_room((size_t)n * sizeof(int));
    for (int j = 0; j < n; j++) { // at->e of the block we come from
        const Inst *i = t->b->i + j;
        for (u32 q = 0; q < i->n; q += 2) if ((u32)i->a[q + 1].k == from->b->text) { phi[j] = ir_as(ir_arg_of(g.at, i->a + q), i->flag & REAL && i->a[q].id < 0); break; }
    }
    e->on = true;
    if (e->to == t && t->moved == to->moved && ir_same(e->st, &g.now) && (!n || ir_equal(e->phi, phi, (size_t)n * sizeof(int)))) return;
    if (e->to && e->to != t) ir_unlink(e);
    if (!e->to) {
        if (t->nin == t->cin) { Edge **old = t->in; t->in = ir_room((t->cin = t->cin ? t->cin * 2 : 4) * sizeof *t->in); if (old) memcpy(t->in, old, t->nin * sizeof *old); }
        t->in[t->nin++] = e;
    }
    e->from = from; e->to = t; e->side = (u8)side; e->st = ir_freeze(); e->phi = phi;
    t->todo = true;
    if (ir_after(from, t)) t->head = true;
}

// Where ways meet.
static int ir_phi_arg(const Edge *e, const Phi *p) { // what a way brings
    int v;
    if (!p->kind) v = e->phi[p->off];
    else { int i = ir_fact(e->st, p->base, p->off, p->size); v = e->st->m[i < 0 ? 0 : i].val; }
    return ir_as(v, N(p->node).real);
}
static int ir_join(Spot *s, Phi p, int *v, int was) { // the value itself if it is the same from everywhere. was: what there was here the last time
    Phi *q = s->phi, *end = q + s->nphi;
    while (q < end && (q->kind != p.kind || q->base != p.base || q->off != p.off || q->size != p.size)) q++;
    bool found = q < end, same = true, real = false, guess = false, sure = found && q->undone >= 2; // sure: it changed its mind too often
    int one = 0;
    for (u32 i = 0; i < s->nin; i++) { // what comes back from the end of the loop as it was, or is the meeting itself, the loop does not change
        real |= N(v[i]).real && !ir_isk(v[i]);
        if (found && v[i] == q->node) continue;
        if (!sure && v[i] == was && s->in[i]->from && ir_after(s->in[i]->from, s)) { guess = true; continue; }
        if (!one) one = v[i];
        same &= v[i] == one;
    }
    guess &= was != one;
    for (u32 i = 0; i < s->nin; i++) real &= N(v[i]).real || ir_isk(v[i]);
    if (!found) {
        if (same && !guess) return one;
        if (s->nphi == s->cphi) { Phi *old = s->phi; s->phi = ir_room((s->cphi = s->cphi ? s->cphi * 2 : 8) * sizeof *old); if (old) memcpy(s->phi, old, s->nphi * sizeof *old); }
        q = s->phi + s->nphi++;
        *q = p; q->idle = true;
    }
    if (same && one && !sure) { q->undone += !q->idle; q->idle = true; return one; }
    if (q->idle) q->node = ir_node(IR_PHI, real, (int)s->id, p.kind, (i64)((u64)p.base << 36 ^ (u64)(u32)p.off << 4 ^ p.size), p.kind && p.size < 8 ? p.size * 8 : 64, 0);
    q->idle = false;
    return q->node;
}
static bool ir_changed(const At *a, const Fact *f) { // since the operation began. If not, it can still begin again after f is written
    if (f->off == MORE) return true; // adding twice is not like writing twice
    const State *was = a->first->st;
    int i = was ? ir_fact(was, f->base, f->off, f->size) : -1;
    return i < 0 || was->m[i].val != f->val;
}
static bool ir_own(int base); static bool ir_within(int v, int p); static int ir_vm(void);
static void ir_meet(Spot *s) {
    State *old = s->head ? s->st : NULL, *a = s->in[0]->st;
    if (!s->head) s->nphi = 0; // only the beginning of a loop waits for what comes back
    u32 n = s->nin;
    if (n == 1 && !s->nphi) { ir_thaw(a); return; }
    int v[n]; // what lies there may be another kind of thing, coming from there: then nothing is known
    g.now = (State){.m = g.m, .k = g.k, .spent = a->spent, .cold = a->cold};
    for (u32 j = 1; j < n; j++) { g.now.spent |= s->in[j]->st->spent; g.now.cold &= s->in[j]->st->cold; }
    for (u32 i = 0; i < a->nm; i++) {
        const Fact *f = a->m + i;
        if (old && ir_fact(old, f->base, f->off, f->size) < 0) continue;
        if (f->off == MORE) { // as much from everywhere, or each adds its own on the way
            bool all = f->dirty;
            for (u32 j = 1; j < n && all; j++) { int q = ir_fact(s->in[j]->st, f->base, MORE, 4); all = q >= 0 && s->in[j]->st->m[q].val == f->val; }
            if (all) g.now.m[g.now.nm++] = *f;
            continue;
        }
        bool all = true, dirty = f->dirty;
        int mem = dirty ? f->mem : f->val;
        v[0] = f->val;
        for (u32 j = 1; j < n && all; j++) {
            int q = ir_fact(s->in[j]->st, f->base, f->off, f->size);
            if ((all = q >= 0 && (s->in[j]->st->m[q].cls == f->cls || N(f->base).op == IR_VM))) { const Fact *h = s->in[j]->st->m + q; v[j] = h->val; dirty |= h->dirty; if (mem != (h->dirty ? h->mem : h->val)) mem = 0; }
        }
        int was = old ? ir_fact(s->met, f->base, f->off, f->size) : -1;
        if (all) { g.now.m[g.now.nm] = *f; g.now.m[g.now.nm].dirty = dirty; g.now.m[g.now.nm].mem = dirty ? mem : 0; g.now.m[g.now.nm++].val = ir_join(s, (Phi){.kind = 1, .base = f->base, .off = f->off, .size = f->size}, v, was < 0 ? 0 : s->met->m[was].val); }
    }
    for (u32 i = 0; i < a->nk; i++) {
        bool all = !old || ir_known(old->k, old->nk, a->k[i].node) >= 0;
        for (u32 j = 1; j < n && all; j++) { int q = ir_known(s->in[j]->st->k, s->in[j]->st->nk, a->k[i].node); all = q >= 0 && s->in[j]->st->k[q].val == a->k[i].val; }
        if (all) g.now.k[g.now.nk++] = a->k[i];
    }
    for (u32 j = 0; j < n; j++) { // somebody comes with th->ref on a register, and here nobody knows it any more: then neither what is in that register
        const State *in = s->in[j]->st;
        int q = ir_fact(in, ir_vm(), offsetof(Th, ref), 8), h = ir_fact(&g.now, ir_vm(), offsetof(Th, ref), 8), base, off;
        if (q < 0 || (h >= 0 && g.now.m[h].val == in->m[q].val)) continue;
        ir_split(in->m[q].val, &base, &off);
        for (int i = 0; ir_fixed(base) && i < g.now.nm; i++) if (g.now.m[i].base == base && g.now.m[i].off >= off && g.now.m[i].off < off + 16) ir_unfact(&g.now, i--);
    }
    for (int i = 0; i < g.now.nm; i++) if (g.now.m[i].off == OURS) { // still ours, if whoever knew its address knows it by the same name
        bool ours = true;
        for (u32 j = 0; j < n && ours; j++) for (int l = 0; l < s->in[j]->st->nm && ours; l++) {
            const Fact *f = s->in[j]->st->m + l;
            int q = ir_within(f->val, g.now.m[i].base) ? ir_fact(&g.now, f->base, f->off, f->size) : 0;
            ours = q >= 0 && (g.now.m[q].val == f->val || !ir_within(f->val, g.now.m[i].base));
        }
        if (!ours) ir_unfact(&g.now, i--);
    }
    for (int i = 0; i < g.now.nm; i++) { Fact *f = g.now.m + i; if (f->dirty && f->cls != C_RC && !ir_own(f->base)) { f->dirty = false; f->mem = 0; } }
    for (u32 j = 0; j < n; j++) for (int i = 0; i < s->in[j]->st->nm; i++) { // written on the way here, because it is not known any more: see ir_owed
        const Fact *f = s->in[j]->st->m + i;
        int q = f->dirty ? ir_fact(&g.now, f->base, f->off, f->size) : 0;
        if (f->dirty && (q < 0 || !g.now.m[q].dirty)) g.now.spent |= ir_changed(s->at, f);
    }
}

// ---- One block of an operation, with what is known where it begins.
static Eff *ir_eff(Eff e) { if (g.neff == 512) { ir_fail("effects"); g.neff = 0; } g.eff[g.neff] = e; return g.eff + g.neff++; }
static void ir_late(bool end) { // the writes that were waiting
    State *s = &g.now;
    for (u32 i = 0; i < s->nlate; i++) { Fact *f = s->late + i; ir_eff((Eff){.op = E_STORE, .size = f->size, .cls = f->cls, .a = f->base, .off = f->off, .b = f->val}); }
    if (s->nlate && !end) s->spent = true;
    s->nlate = 0;
}
// Memory that only we write: the frame, the machine, and the blocks whose address nobody else has. Such is a free one, from when it is
// taken off its list (class C_ROOM) until its address is stored where others look. Its writes wait too, and if it is free again before
// anybody looked they are never done: a record that does not outlive the turn is not made at all. A fact at distance OURS says so.
static bool ir_own(int base) { return ir_fixed(base) || ir_fact(&g.now, base, OURS, 8) >= 0; }
static int ir_block_of(int v, int p, int deep) { // the block of ours this address is in, or 0. p: this one, 0 for any. An address is a block, an element, a part: what is deeper is a sum of numbers
    if (p ? v == p : ir_fact(&g.now, v, OURS, 8) >= 0) return v;
    if (N(v).op != IR_ADD || !deep) return 0;
    int in = ir_block_of(N(v).a, p, deep - 1);
    return in ? in : ir_block_of(N(v).b, p, deep - 1);
}
static int ir_ours(int v) { return ir_block_of(v, 0, 3); }
static bool ir_within(int v, int p) { return ir_block_of(v, p, 3); }
static void ir_empty(int p) { // what is in this block, but the way to the next free one
    State *s = &g.now;
    for (int i = 0; i < s->nm; i++) if (ir_within(s->m[i].base, p) && s->m[i].off != OURS && s->m[i].cls != C_ROOM) ir_unfact(s, i--);
}
static void ir_mine(int p) { // this block is ours
    State *s = &g.now;
    if (ir_isk(p) || ir_own(p)) return;
    for (u32 i = 0; i < s->nlate; i++) if (s->late[i].base == p) { // its writes wait longer
        int j = ir_fact(s, p, s->late[i].off, s->late[i].size);
        if (j >= 0) { s->m[j].dirty = true; s->m[j].mem = 0; }
        memmove(s->late + i, s->late + i + 1, (--s->nlate - i) * sizeof(Fact)); i--;
    }
    ir_learn(s, p, OURS, 8, C_KNOWN, ir_num(1), false);
}
static void ir_put(Fact *f) { // writes it now
    g.now.spent |= ir_changed(g.at, f);
    ir_eff((Eff){.op = E_STORE, .size = f->size, .a = f->base, .off = f->off, .b = f->val});
    f->dirty = 0; f->mem = 0;
    if (f->off == MORE) f->val = ir_num(0);
}
static void ir_flush(bool heap) { // the frame and the machine, as whoever looks at them expects; or only the counters
    State *s = &g.now;
    for (u32 i = 0; i < s->nm; i++) if (s->m[i].dirty && !(heap && ir_own(s->m[i].base))) ir_put(s->m + i);
}
static void ir_public(void) { // others may know the address of what is ours, from now on
    State *s = &g.now;
    for (int i = 0; i < s->nm; i++) if (s->m[i].dirty && s->m[i].cls != C_RC && !ir_fixed(s->m[i].base)) ir_put(s->m + i);
    for (int i = 0; i < s->nm; i++) if (s->m[i].off == OURS) ir_unfact(s, i--);
}
static bool ir_holds(int a, int b, int deep) { // was b read in an element of the array a, or of one that a holds? No value contains itself, so they are two
    if (!deep || N(b).op != IR_OUT || N(b).cls != C_ELEM) return false;
    int v = ir_root((int)(N(b).k >> 32)), p = N(v).op == IR_OUT && N(v).cls == C_ARRV ? (int)(N(v).k >> 32) : 0;
    return p && (p == a || ir_holds(a, p, deep - 1));
}
static bool ir_apart(int a, int i, int b, int j) { // are they two things? Yes, if what lies in the same place of both is known to differ: a key, a type, a counter
    const State *s = &g.now;
    i = i == MORE ? 0 : i & ~15; j = j == MORE ? 0 : j & ~15;
    if (a == b) return i != j;
    if ((ir_own(a) && !ir_within(b, a)) || (ir_own(b) && !ir_within(a, b)) || ir_holds(a, b, 4) || ir_holds(b, a, 4)) return true;
    for (int q = ~ir_fact(s, a, i, 0); q < s->nm && s->m[q].base == a && s->m[q].off < i + 32; q++) {
        int p = ir_fact(s, b, s->m[q].off - i + j, s->m[q].size);
        if (p < 0 || s->m[p].cls != s->m[q].cls) continue;
        int x = ir_look(s->m[q].val), y = ir_look(s->m[p].val);
        if (!ir_isk(x) && !ir_isk(y)) continue;
        x = ir_look(MK(IR_EQ, ir_as(x, false), ir_as(y, false)));
        if (ir_isk(x) && !N(x).k) return true;
    }
    a = ir_root(a); b = ir_root(b); // or if they are elements of two arrays
    int p = N(a).op == IR_OUT && N(a).cls == C_ARRV ? (int)(N(a).k >> 32) : 0, q = N(b).op == IR_OUT && N(b).cls == C_ARRV ? (int)(N(b).k >> 32) : 0;
    return p && q && p != q && (i = ir_fact(s, p, offsetof(Arr, v), 8)) >= 0 && s->m[i].val == a && (i = ir_fact(s, q, offsetof(Arr, v), 8)) >= 0 && s->m[i].val == b && ir_apart(p, 0, q, 0);
}
static void ir_rooms(bool forget) { // one of the lists of free blocks, who knows which
    State *s = &g.now;
    for (int i = 0; i < s->nm; i++) if (s->m[i].cls == C_ROOM) { if (s->m[i].dirty) ir_put(s->m + i); if (forget) ir_unfact(s, i--); }
}
static void ir_write(int base, int off, int size, int cls, int val) {
    State *s = &g.now;
    if (!ir_own(base) && (ir_ours(base) || ir_ours(val))) ir_public();
    if (cls == C_ROOM && N(ir_root(base)).op == IR_VM) ir_empty(val); // free: what is in it does not matter any more
    int at = ir_fact(s, base, off, size);
    if (at >= 0 && s->m[at].val == val) return;
    if (size == 8 && N(val).op == IR_OR && ir_own(base)) { // two halves
        int hi = N(val).a, lo = N(val).b;
        if (N(hi).op != IR_SHL) { int t = hi; hi = lo; lo = t; }
        if (N(hi).op == IR_SHL && ir_isk(N(hi).b) && N(N(hi).b).k == 32 && N(lo).bits <= 32) { ir_write(base, off, 4, cls, lo); ir_write(base, off + 4, 4, cls, N(hi).a); return; }
    }
    bool own = ir_own(base), waits = own || cls == C_RC; // a counter waits too: what is taken for a moment and left again is never counted
    int root = N(ir_root(base)).op;
    if (!own && (root == IR_R || root == IR_VM) && cls != C_ROOM) { ir_fail("a register chosen while running"); return; }
    if (!own && cls == C_ROOM && root == IR_VM) ir_rooms(true);
    for (int i = 0; i < s->nm; i++) {
        Fact *f = s->m + i;
        if (f->base == base) {
            if (f->off >= off + size || f->off + f->size <= off || (f->off == off && f->size == size)) continue;
            if (f->dirty && f->size == 8 && size == 4) { // one half of what was there stays
                int hi = f->off == off ? MK(IR_SHR, ir_as(f->val, false), ir_num(32)) : MK(IR_AND, ir_as(f->val, false), ir_num(0xFFFFFFFF)), o = f->off == off ? off + 4 : off - 4, c = f->cls;
                ir_unfact(s, i);
                ir_learn(s, base, o, 4, c, hi, true);
                i = -1;
                continue;
            }
            ir_unfact(s, i--);
        } else if (!own && f->cls == cls && !ir_own(f->base) && !(cls == C_TAG && ir_isk(val) && f->val == val) && !((cls <= C_TAG || cls == C_RC) && ir_apart(base, off, f->base, f->off))) { if (f->dirty) ir_put(f); ir_unfact(s, i--); }
    }
    if (own || cls != C_ROOM || root != IR_VM) ir_learn(s, base, off, size, cls, val, waits);
    if (waits) return;
    for (u32 i = 0; i < s->nlate; i++) if (s->late[i].base == base && s->late[i].off == off && s->late[i].size == size) { s->late[i].val = val; return; }
    if (s->nlate == LATE) ir_late(false);
    s->late[s->nlate++] = (Fact){base, off, val, (u8)size, (u8)cls, 0, 0};
}
static int ir_read(const Inst *i, int base, int off, int size, int cls, int n) { // n: number of the load in its block
    State *s = &g.now;
    bool real = i->flag & REAL;
    if (!ir_own(base) && ir_ours(base)) ir_public();
    int at = ir_fact(s, base, off, size);
    if (at >= 0) return ir_as(ir_look(s->m[at].val), real);
    if (ir_isk(base) && N(base).a) { // constants and functions do not change. A number is no address: we are where it never goes
        if (cls != C_CHAIN && cls != C_INS && (cls != C_RC || rc_ever(*(u32 *)(N(base).k + off)))) return ir_as(ir_constant(base, off, size, cls), real);
        if (cls == C_CHAIN && i->mark >= 0) { // where a key was found the last time: any number will do, what is there is looked at
            Ways *w = ir_ways(g.at);
            if (w->set >> i->mark & 1 && !(w->many >> i->mark & 1)) return ir_num((i64)w->val[i->mark]);
        }
    }
    int lo = ir_fact(s, base, off, 4), hi = ir_fact(s, base, off + 4, 4), all = ir_fact(s, base, off, 8);
    if (size == 4 && all >= 0) return MK(IR_AND, ir_as(s->m[all].val, false), ir_num(0xFFFFFFFF));
    if (size == 4 && (all = ir_fact(s, base, off - 4, 8)) >= 0) return MK(IR_SHR, ir_as(s->m[all].val, false), ir_num(32));
    if (size == 8 && (lo >= 0 || hi >= 0)) { // one half is known
        int l = lo >= 0 ? ir_look(s->m[lo].val) : ir_read(&(Inst){.mark = -1}, base, off, 4, cls, n + 1000), h = ir_read(&(Inst){.mark = -1}, base, off + 4, 4, C_CHAIN, n + 2000);
        return ir_as(MK(IR_OR, MK(IR_SHL, h, ir_num(32)), l), real);
    }
    for (u32 j = 0; j < s->nlate; j++) if (s->late[j].cls == cls && (s->late[j].base != base ? !((cls <= C_TAG || ir_own(base)) && ir_apart(base, off, s->late[j].base, s->late[j].off)) : !(s->late[j].off >= off + size || s->late[j].off + s->late[j].size <= off))) { ir_late(false); break; }
    for (int j = 0; j < s->nm; j++) { // part of it is not there yet, or it may be the same counter
        Fact *f = s->m + j;
        if (f->dirty && (f->base == base ? (f->off < off + size && off < f->off + f->size) || (cls == C_RC && f->off == MORE) : cls == C_RC && f->cls == C_RC && !ir_own(base) && !ir_own(f->base) && !ir_apart(base, off, f->base, f->off))) ir_put(f);
    }
    int root = N(ir_root(base)).op; // only C writes the tables of the machine
    if (cls == C_ROOM && !ir_own(base) && root == IR_VM) ir_rooms(false);
    if (!ir_own(base) && (root == IR_R || (root == IR_VM && cls != C_KNOWN && cls != C_ROOM && cls < C_FIELD))) { ir_fail("a register chosen while running"); return ir_num(0); }
    int v = ir_node(IR_OUT, real, (int)g.spot->id, n, cls == C_ARRV || cls == C_ELEM ? (i64)base << 32 | size : size, size == 4 && real ? 64 : size * 8, cls);
    ir_eff((Eff){.op = E_LOAD, .size = (u8)size, .real = real, .cls = (u8)cls, .out = v, .a = base, .off = off});
    if (i->mark >= 0 && !s->spent) {
        Ways *w = ir_ways(g.at);
        int k = w->set >> i->mark & 1 && !(w->many >> i->mark & 1) ? (cls == C_NAMES ? ir_guessed_names : ir_guessed)(w->val[i->mark]) : 0;
        if (k) { // always the same: checked once, then it is a number
            ir_eff((Eff){.op = E_GUARD, .a = MK(IR_EQ, v, k), .want = 1, .at = g.at->first});
            ir_know(s, v, k);
            v = k;
        }
    }
    if (cls == C_ROOM && !ir_own(base)) return v;
    ir_learn(s, base, off, size, cls, v, false);
    if (size == 8 && (base == ir_node(IR_R, false, 0, 0, 0, 64, 0) || cls == C_ELEM) && (off & 15) == 8 && !real) ir_learn(s, base, off, 4, C_TAG, MK(IR_AND, v, ir_num(0xFFFFFFFF)), false);
    return v;
}
static int ir_r(void) { return ir_node(IR_R, false, 0, 0, 0, 64, 0); }
static int ir_vm(void) { return ir_node(IR_VM, false, 0, 0, 0, 64, 0); }
static void ir_begin(At *a) { // an operation begins: what does not depend on how we got here
    State *s = &g.now;
    Win *w = a->w;
    int r = ir_r(), regs = w->fn->nregs;
    s->spent = false;
    if (ir_fact(s, ir_vm(), 0, 8) < 0) ir_learn(s, ir_vm(), 0, 8, C_FIELD, MK(IR_ADD, r, ir_num(w->base)), false);
    if (ir_fact(s, r, w->base - 32, 8) < 0) ir_learn(s, r, w->base - 32, 8, C_FIELD, ir_of_fn(AT_FN, w->fn, 0), false);
    if (ir_fact(s, r, w->base - 16, 8) < 0) ir_learn(s, r, w->base - 16, 8, C_FIELD, ir_of_fn(AT_K, w->fn, 0), false);
    if (w->call && ir_fact(s, r, w->base - 24, 8) < 0) ir_learn(s, r, w->base - 24, 8, C_FIELD, ir_of_fn(AT_CODE, w->up->fn, w->call->ins + 1), false);
    if (w->call && ir_fact(s, r, w->base - 8, 4) < 0) ir_learn(s, r, w->base - 8, 4, C_FIELD, ir_num((w->base - w->up->base) / 16), false);
    if (w->call && ir_fact(s, r, w->base - 4, 4) < 0) ir_learn(s, r, w->base - 4, 4, C_FIELD, ir_num(w->up->fn->code[w->call->ins].b), false);
    bool *alive = ir_alive(w->fn, a->ins);
    int ref = ir_fact(s, ir_vm(), offsetof(Th, ref), 8);
    if (ref >= 0 && !alive[regs]) ir_unfact(s, ref);
    for (int i = 0; i < s->nm; i++) {
        Fact *f = s->m + i;
        if (f->base != r || f->off < w->base) continue;
        int k = (f->off - w->base) / 16, part = (f->off - w->base) % 16;
        if (k < regs && alive[k]) continue;
        // Nobody reads it any more, and it owns nothing: a temporary never does by now, a variable if it is a number.
        int t = ir_fact(s, r, w->base + k * 16 + 8, 4);
        if (k < (int)w->fn->nlocals && !(t >= 0 && ir_isk(s->m[t].val) && N(s->m[t].val).k < T_STR)) continue;
        if (part == 8 && f->size == 4) { if (f->dirty || !ir_isk(f->val)) { if (!f->dirty) f->mem = f->val; f->val = ir_num(T_NULL); f->dirty = f->mem != f->val; if (!f->dirty) f->mem = 0; } }
        else if (part == 8 && f->size == 8 && t < 0) { *f = (Fact){r, w->base + k * 16 + 8, ir_num(T_NULL), 4, C_TAG, true, 0, 0}; }
        else ir_unfact(s, i--);
    }
}
static u64 ir_make(int op, u64 a, u64 b) { return (u64)ir_look((int)ir_mk(op, a, b)); }
static bool ir_inside(const Win *w, u32 ins) { return w->up || (ins >= g.l->start && ins <= g.l->end); }
static bool ir_outside(const At *a, u32 bi) { // does this block only go on out of the region, or of a loop? Sooner or later it happens
    const Block *b = a->code->b + bi;
    const Inst *l = b->i + b->n - 1;
    if (b->n && l->op == I_RET && b->n > 1) l--;
    if (l->op != I_TAIL || l == b->i || l->a[1].id < 0 || l[-1].op != I_GEP || l[-1].out != l->a[1].id || l[-1].a[0].id != 2) return false;
    u32 to = (u32)((i64)a->ins + (l[-1].a[1].k + ir_hole(a->w->fn->code + a->ins, l[-1].a[1].hole)) / 16);
    if (!ir_inside(a->w, to)) return true;
    for (Loop *x = a->w->fn->loops, *end = x + a->w->fn->nloops; x < end; x++) if (!x->once && a->ins >= x->start && a->ins <= x->end && (to < x->start || to > x->end)) return true;
    return false;
}
static void ir_way(u32 side, u32 bi, bool open) { // to another block of the same operation. open: or not, who knows
    At *a = g.at;
    Block *t = a->code->b + bi;
    if (t->preds > 1) ir_late(false);
    if (t->order <= g.spot->b->order) { // back: a loop inside the operation. If it goes by numbers, and it is known when it ends, it is unrolled
        u32 n = 0, known = 0;
        for (; t->i[n].op == I_PHI; n++) for (u32 q = 0; q < t->i[n].n; q += 2) if ((u32)t->i[n].a[q + 1].k == g.spot->b->text) known += ir_isk(ir_arg_of(a, t->i[n].a + q));
        if (n && known == n && !open) {
            At p = *a;
            u16 head = (u16)(1000 - t->order); // the loops inside this one are over, those before it have each their turn: who comes in the same way finds the same values
            while (p.np > p.own && p.path[p.np - 2] < head) p.np -= 2;
            if (p.np == p.own || p.path[p.np - 2] != head) { if (p.np + 2 > PATH) { ir_fail("too deep"); return; } p.path[p.np++] = head; p.path[p.np++] = 0; }
            if (++p.path[p.np - 1] > 64) {
                if ((g.again = ir_guessing)) { Ways *w = ir_ways(a); memset(w->way, 0, sizeof w->way); ir_went(w, SHUT); } // who knows how long it is: then the region ends here
                ir_fail("a long loop in an operation");
                return;
            }
            At *v = ir_place(&p);
            v->first = a->first;
            for (u32 q = 0; q < a->code->nv; q++) ir_gives(v, (int)q, a->e[q]);
            ir_send(side, v, bi);
            return;
        }
    }
    ir_send(side, a, bi);
}
static bool ir_inner(const At *a) { // is it in a loop that has no others inside? Only there a copy of the rest of the turn is worth its code
    for (; a; a = a->w->call) {
        const Loop *in = NULL, *end = a->w->fn->loops + a->w->fn->nloops;
        for (const Loop *x = a->w->fn->loops; x < end; x++) if (!x->once && a->ins >= x->start && a->ins <= x->end && (!in || x->end - x->start < in->end - in->start)) in = x;
        for (const Loop *x = a->w->fn->loops; in && x < end; x++) if (!x->once && x != in && x->start >= in->start && x->end <= in->end) return false;
        if (in) return true;
    }
    return false;
}
static bool ir_spared(At *a) { // can this instruction do without calling C, knowing what is known here?
    const Ways *w = ir_ways(a);
    bool met[128] = {true};
    for (bool more = true; more; ) {
        more = false;
        for (u32 b = 0; b < a->code->nb; b++) if (met[b]) {
            const Block *x = a->code->b + b;
            const Inst *l = x->i + x->n - 1;
            bool calls = false;
            for (u32 j = 0; j < x->n; j++) calls |= x->i[j].op == I_CALL && !ir_light(x->i + j);
            if (calls) continue;
            const Spot *s = ir_spot(a, b);
            if (s->live && !s->todo) { // it has been here: these are its ways
                for (int j = 0; j < 2; j++) if (s->out[j].on) { if (s->out[j].to->at != a) return true; if (!met[s->out[j].to->bi]) more = met[s->out[j].to->bi] = true; }
                continue;
            }
            if (l->op != I_BR && l->op != I_JMP) return true;
            for (int j = 0; j < (l->op == I_BR ? 2 : 1); j++) {
                u32 to = (u32)l->a[l->op == I_BR ? 1 + j : 0].k, k = (u32)l->mark + (u32)j;
                if (!met[to] && (l->op == I_JMP || w->way[k / 64] >> k % 64 & 1)) more = met[to] = true;
            }
        }
    }
    return false;
}
// A call to C whose arguments are known goes there directly: they are given as ph_jump has them, integers, function, doubles, which are the
// registers from the third on. What was to be written for it in th->regs is of no use any more. NULL: ph_jump does it.
enum { DIRECT = 15 };
static const Inst ir_direct[] = {{.fn = "c_int", .n = DIRECT, .bits = 64}, {.fn = "c_f64", .n = DIRECT, .bits = 64, .flag = REAL}, {.fn = "c_f32", .n = DIRECT, .bits = 64, .flag = REAL},
    {.fn = "c_int_more", .n = DIRECT, .bits = 64}, {.fn = "c_f64_more", .n = DIRECT, .bits = 64, .flag = REAL}, {.fn = "c_f32_more", .n = DIRECT, .bits = 64, .flag = REAL}};
static const Inst *ir_straight(const int *x, int *to) {
    State *s = &g.now;
    const int regs = offsetof(Th, regs);
    if (!ir_isk(x[2]) || !ir_isk(x[3])) return NULL;
    u32 used = (u32)N(x[3]).k;
    if (used >> (C_STACK + C_FEW)) return NULL;
    memset(to, 0, DIRECT * sizeof *to);
    to[6] = ir_as(x[0], false);
    for (int j = 0; j < C_STACK; j++) if (used >> j & 1) {
        int all = ir_fact(s, ir_vm(), regs + j * 8, 8), half = ir_fact(s, ir_vm(), regs + j * 8, 4);
        if (all < 0 && half < 0) return NULL;
        int v = ir_look(s->m[all >= 0 ? all : half].val);
        to[j < C_FLT ? j : j - 1] = ir_as(all < 0 && N(v).real ? MK(IR_FSGL, v, 0) : v, j >= C_FLT);
    }
    for (int j = 0; j < s->nm; j++) if (N(s->m[j].base).op == IR_VM && s->m[j].off >= regs && s->m[j].off < regs + C_STACK * 8) ir_unfact(s, j--);
    return ir_direct + (N(x[2]).k == C_F64 ? 1 : N(x[2]).k == C_F32 ? 2 : 0) + (used >> C_STACK ? 3 : 0);
}
// A counter that grows or shrinks by one is a fact at distance MORE from it, that waits: what is taken for a moment and left again is never counted, and nobody
// has looked at how much it was, nor at whether other threads have it. Is there somebody else that holds it? What waits to be added can only make it truer.
static void ir_counts(int base, bool sure) { // writes what waits for counters that may be this one. sure: only what makes them less
    State *s = &g.now;
    for (int i = 0; i < s->nm; i++) { Fact *f = s->m + i; if (f->dirty && f->cls == C_RC && !(sure && f->off == MORE && N(f->val).k > 0) && (f->base == base || (!ir_own(f->base) && !ir_own(base) && !ir_apart(base, 0, f->base, f->off)))) ir_put(f); }
}
static bool ir_count(const Inst *i, int rc, u32 n) {
    State *s = &g.now;
    bool up = !strcmp(i->fn, "ph_up"), many = !strcmp(i->fn, "ph_many"), down = !strcmp(i->fn, "ph_down");
    int base, off;
    if (!up && !many && !down && strcmp(i->fn, "ph_less")) return false;
    ir_split(rc, &base, &off);
    if (off) return false;
    int at = ir_fact(s, base, 0, 4), more = ir_fact(s, base, MORE, 4), v = at < 0 ? 0 : ir_look(s->m[at].val);
    bool ever = ir_isk(base) && N(base).a ? rc_ever(*(u32 *)(uintptr_t)N(base).k) : v && ir_isk(v) && rc_ever((u32)N(v).k), known = v && (ir_isk(v) ? N(v).k < SHARED : s->m[at].dirty || ir_own(base));
    if (many) {
        if (ever || (more >= 0 && N(s->m[more].val).k > 0)) v = ir_num(1);
        else {
            if (!known) {
                ir_counts(base, true);
                v = ir_node(IR_OUT, false, (int)g.spot->id, (int)n, 4, 32, C_RC);
                ir_eff((Eff){.op = E_LOAD, .size = 4, .cls = C_RC, .out = v, .a = base});
            }
            v = ir_look(MK(IR_ULT, MK(IR_ADD, v, ir_num(-2)), ir_num(SHARED - 2)));
        }
        ir_gives(g.at, i->out, v);
    } else if (down) { // the last, or of other threads too
        ir_counts(base, false);
        int out = ir_node(IR_OUT, false, (int)g.spot->id, (int)n, 8, i->bits, 0);
        ir_eff((Eff){.op = E_CALL, .out = out, .in = i, .args = memcpy(ir_room(sizeof rc), &rc, sizeof rc)});
        s->spent = true;
        for (int j = 0; j < s->nm; j++) if (s->m[j].cls == C_RC && !s->m[j].dirty && !ir_own(s->m[j].base)) ir_unfact(s, j--);
        ir_gives(g.at, i->out, out);
    } else if (known && !ever) ir_write(base, 0, 4, C_RC, MK(IR_ADD, v, ir_num(up ? 1 : -1)));
    else if (!ever) {
        for (int j = 0; j < s->nm; j++) if (s->m[j].cls == C_RC && s->m[j].off != MORE && (s->m[j].base == base || (!ir_own(s->m[j].base) && !ir_own(base) && !ir_apart(base, 0, s->m[j].base, s->m[j].off)))) { if (s->m[j].dirty) ir_put(s->m + j); ir_unfact(s, j--); }
        more = ir_fact(s, base, MORE, 4);
        i64 k = (up ? 1 : -1) + (more < 0 ? 0 : N(s->m[more].val).k);
        if (k) ir_learn(s, base, MORE, 4, C_RC, ir_num(k), true); else ir_unfact(s, more);
    }
    return true;
}
static void ir_call(const Inst *i, const int *x, u32 n) {
    State *s = &g.now;
    if (ir_count(i, x[0], n)) return;
    bool c = !strcmp(i->fn, "ph_jump"), frees = !strcmp(i->fn, "ph_free"), named = !strcmp(i->fn, "ph_named"), mild = frees || named;
    static const char *const milds[] = {"ph_arith", "ph_concat", "ph_get", "ph_test", "ph_branch", "ph_compare", "ph_truth", "ph_same_c", "ph_is", "ph_isa", "ph_echo", "ph_clear", "ph_text"};
    for (u32 j = 0; j < sizeof milds / sizeof *milds; j++) mild |= !strcmp(i->fn, milds[j]);
    ir_late(false);
    if (!frees || ir_ours(x[1])) ir_public();
    if (frees) for (int j = 0; j < s->nm; j++) if (s->m[j].cls == C_ROOM || (N(s->m[j].base).op == IR_VM && s->m[j].off >= (int)offsetof(Th, live))) { if (s->m[j].dirty) ir_put(s->m + j); ir_unfact(s, j--); } // the free blocks are its business too
    int args[DIRECT];
    const Inst *by = c ? ir_straight(x, args) : NULL;
    if (c) { // it may call ph: what others look at is written now, and what they can change is forgotten. The frame is only ours, and what comes before nstate is put back
        for (u32 j = 0; j < s->nm; j++) { Fact *f = s->m + j; if (f->dirty && N(f->base).op != IR_R && (N(f->base).op != IR_VM || f->off >= (int)offsetof(Th, regs))) ir_put(f); }
    } else ir_flush(frees); // what is freed releases what it holds
    if (!by) by = i; else x = args;
    int out = i->out >= 0 ? ir_node(IR_OUT, by->flag & REAL, (int)g.spot->id, (int)n, 8, i->bits, 0) : 0;
    ir_eff((Eff){.op = E_CALL, .out = out, .in = by, .args = memcpy(ir_room(by->n * sizeof(int)), x, by->n * sizeof(int))});
    s->spent = true;
    if (!mild && !c && !s->cold) s->cold = ir_inner(g.at) && ir_spared(g.at);
    for (int j = 0; j < s->nm; j++) {
        Fact *f = s->m + j;
        bool keep = c ? (f->cls > C_RC && f->cls != C_STR && f->cls != C_ROOM) || (f->cls < C_RC && N(ir_root(f->base)).op == IR_OUT && N(ir_root(f->base)).cls == C_ARRV) : // an array that we have is copied by who writes in it
                     mild && f->cls != C_RC && f->cls != C_CHAIN && f->cls != C_STR;
        if (ir_own(f->base) && !frees && !named && !c) {
            keep = mild && N(f->base).op == IR_R;
            for (u32 q = 0; q < i->n && keep; q++) { // the registers it is given
                int b, o, len = 16;
                ir_split(x[q], &b, &o);
                if (!strcmp(i->fn, "ph_clear")) len = ir_isk(x[2]) ? (int)N(x[2]).k * 16 : 1 << 20;
                if (b == f->base && f->off + f->size > o && f->off < o + len) keep = false;
            }
        } else if (ir_own(f->base)) keep = !c || N(f->base).op == IR_R || f->off < (int)offsetof(Th, nstate);
        if (!keep) ir_unfact(s, j--);
    }
    if (!strcmp(i->fn, "ph_clear") && ir_isk(x[2]) && N(x[2]).k <= 32) for (int k = 0, b, o; k < (int)N(x[2]).k; k++) { ir_split(x[1], &b, &o); if (N(b).op == IR_R) ir_learn(s, b, o + k * 16 + 8, 4, C_TAG, ir_num(T_NULL), false); }
    if (i->out >= 0) ir_gives(g.at, i->out, ir_as(out, false));
}
typedef struct { Fn *f; Ins *pc; } Return;
static Return ir_back[64]; // where calls return that are left out, or left halfway
static u32 ir_nback;
static void ir_returns(Fn *f, u32 ins) { if (ir_nback < 64) ir_back[ir_nback++] = (Return){f, f->code + ins}; }
static bool ir_own_region(const Win *w, u32 ins) { // does another loop begin there?
    Loop *l = ins != g.l->start || w->up ? loop_find(w->fn, w->fn->code + ins) : NULL;
    if (!l || l->once) return false;
    for (const At *a = g.at; a; a = a->w->call) if (a->w == w) return a->ins < l->start || a->ins > l->end;
    return true;
}
static void ir_tail(int r, int pc) { // the operation ends: the registers and the instruction that come after
    At *a = g.at, *from = a;
    Win *w = a->w, *to = NULL;
    int base, off;
    ir_late(true);
    ir_split(r, &base, &off);
    Ins *in = ir_isk(pc) && N(base).op == IR_R ? (Ins *)(uintptr_t)N(pc).k : NULL;
    if (in) for (Win *p = w; p; from = p->call, p = p->up) if (p->base == off) { if (in >= p->fn->code && in < p->fn->code + p->fn->ncode) to = p; break; }
    if (in && !to && off > w->base) { // a call
        int i = ir_fact(&g.now, base, off - 32, 8);
        Fn *f = i >= 0 && ir_isk(g.now.m[i].val) ? (Fn *)(uintptr_t)N(g.now.m[i].val).k : NULL;
        u32 again = 0;
        for (Win *p = w; p; p = p->up) again += p->fn == f;
        if (f && in == f->code && (a->callee || (w->depth < 6 && (!again || (g.peel && again < 3 && g.nat < 150))))) {
            from = NULL;
            to = a->callee;
            if (!to || to->fn != f || to->base != off) { to = a->callee = ir_room(sizeof *to); *to = (Win){f, w, a, off, w->depth + 1}; }
        }
    }
    if (to && ir_guessing && g.nat >= 60 && ir_own_region(to, (u32)(in - to->fn->code))) to = NULL; // without having seen it run all its ways are open: enough
    if (to && ir_inside(to, (u32)(in - to->fn->code))) {
        At *t = ir_go(from, to, (u32)(in - to->fn->code));
        if (g.ok) ir_send(0, t, 0);
        return;
    }
    if (!to && off > w->base) ir_returns(w->fn, a->ins + 1);
    for (Win *p = w; p->up; p = p->up) ir_returns(p->up->fn, p->call->ins + 1);
    ir_flush(false);
    ir_eff((Eff){.op = to && !to->up ? E_LEAVE : E_DYN, .a = r, .b = pc, .pc = in, .at = a});
}
static void ir_block(Spot *s) {
    At *a = g.at = s->at;
    g.spot = s;
    g.neff = 0;
    s->out[0].on = s->out[1].on = false;
    s->live = s->nin > 0;
    if (!s->nin) goto end;
    ir_meet(s);
    s->met = ir_freeze();
    if (a == a->first && !s->bi) {
        ir_begin(a);
        a->st = ir_freeze();
        if (a->code) { a->e[0] = ir_vm(); a->e[1] = MK(IR_ADD, ir_r(), ir_num(a->w->base)); a->e[2] = ir_of_fn(AT_CODE, a->w->fn, a->ins); }
    }
    s->st = ir_freeze();
    if (!a->code) { ir_eff((Eff){.op = E_EXIT, .at = a}); goto end; }
    for (u32 n = 0; g.ok; n++) {
        const Inst *i = s->b->i + n;
        int x[8];
        if (i->op == I_PHI) {
            int v[s->nin];
            for (u32 j = 0; j < s->nin; j++) v[j] = s->in[j]->phi[n];
            ir_gives(a, i->out, ir_look(ir_join(s, (Phi){.off = (int)n}, v, 0)));
            for (u32 j = 0; j < s->nin; j++) if (v[j] != a->e[i->out] && ir_ours(v[j])) { ir_public(); break; } // it has another name now
            continue;
        }
        for (u32 j = 0; j < i->n && j < 8; j++) x[j] = i->op == I_JMP || (i->op == I_BR && j) ? 0 : ir_arg_of(a, i->a + j);
        int base = 0, off = 0;
        if (i->op == I_LOAD) {
            ir_split(x[0], &base, &off);
            ir_gives(a, i->out, ir_read(i, base, off, i->bits / 8, i->cls, (int)n));
            if (i->cls == C_ROOM && N(ir_root(base)).op == IR_VM) ir_mine(a->e[i->out]);
        } else if (i->op == I_STORE) {
            ir_split(x[1], &base, &off);
            int v = i->flag & REAL ? ir_as(x[0], true) : x[0];
            ir_write(base, off, i->bits / 8, i->cls, i->flag & REAL && i->bits == 32 ? MK(IR_FROUND, v, 0) : v);
        } else if (i->op == I_CALL) ir_call(i, x, n);
        else if (i->op == I_TAIL) { ir_tail(x[0], x[1]); break; }
        else if (i->op == I_RET) { ir_flush(false); ir_eff((Eff){.op = E_END}); break; } // of the program
        else if (i->op == I_JMP) { ir_way(0, (u32)i->a[0].k, false); break; }
        else if (i->op == I_BR || i->op == I_SELECT) {
            int c = x[0], flip = 0;
            while (N(c).op == IR_XOR && ir_isk(N(c).b) && N(N(c).b).k == 1) { c = ir_look(N(c).a); flip ^= 1; }
            u64 *w = ir_ways(a)->way;
            bool t = w[i->mark / 64] >> i->mark % 64 & 1, f = w[(i->mark + 1) / 64] >> (i->mark + 1) % 64 & 1;
            if (g.now.spent) t = f = true;
            if (ir_isk(c)) f = !(t = (N(c).k != 0) ^ flip);
            if (i->op == I_SELECT) { // a choice that always went the same way is one no more
                if (t != f && !ir_isk(c)) { ir_eff((Eff){.op = E_GUARD, .a = c, .want = (u8)(t ^ flip), .at = a->first}); ir_test(c, t ^ flip); }
                if (t == f && (ir_ours(x[1]) || ir_ours(x[2]))) ir_public();
                ir_gives(a, i->out, t != f ? ir_as(x[t ? 1 : 2], i->flag & REAL) : (int)ir_pure(i, (u64[]){(u64)x[0], (u64)x[1], (u64)x[2]}, ir_make));
                continue;
            }
            u32 yes = (u32)i->a[1].k, no = (u32)i->a[2].k;
            if (ir_isk(c)) { ir_way(0, t ? yes : no, false); break; }
            if (t && !f) f = ir_outside(a, no); else if (f && !t) t = ir_outside(a, yes);
            if (!t && !f) {
                if (ir_guessing) ir_returns(a->w->fn, a->ins + 1);
                ir_eff((Eff){.op = E_EXIT, .at = a->first});
                break;
            }
            if (t != f) {
                ir_eff((Eff){.op = E_GUARD, .a = c, .want = (u8)(t ^ flip), .at = a->first});
                ir_test(c, t ^ flip);
                ir_way(0, t ? yes : no, false);
                break;
            }
            ir_late(false);
            ir_eff((Eff){.op = E_BR, .a = c, .want = (u8)!flip});
            State *both = ir_freeze();
            ir_test(c, !flip);
            ir_way(0, yes, true);
            ir_thaw(both);
            ir_test(c, flip);
            ir_way(1, no, true);
            break;
        } else {
            if ((i->op >= IR_FADD && i->op <= IR_FABS) || (i->op >= IR_FEQ && i->op <= IR_FLE) || i->op == IR_D2I || i->op == IR_INT) for (u32 j = 0; j < i->n; j++) x[j] = ir_as(x[j], true);
            else if (i->op == IR_I2D || i->op == IR_U2D || i->op == IR_DBL) x[0] = ir_as(x[0], false);
            u64 y[8];
            for (u32 j = 0; j < i->n; j++) y[j] = (u64)(i->op < I_COPY && x[j] && i->op < IR_D2I ? ir_as(x[j], false) : x[j]);
            ir_gives(a, i->out, (int)ir_pure(i, y, ir_make));
        }
    }
end:
    for (int j = 0; j < 2; j++) if (!s->out[j].on && s->out[j].to) ir_unlink(s->out + j);
    s->eff = memcpy(ir_room(g.neff * sizeof(Eff)), g.eff, g.neff * sizeof(Eff));
    s->neff = g.neff;
    s->moved = a->moved;
}
static void ir_free(void) {
    for (void **p = g.mem, **q; p; p = q) { q = *p; if (ir_kept.n < 32) { *p = ir_kept.mem; ir_kept.mem = p; ir_kept.n++; } else free(p); }
    for (void **p = g.big, **q; p; p = q) { q = *p; free(p); }
    free(g.n); free(g.s);
}
static bool ir_analyze(Th *th, Fn *f, Loop *l, bool peel) {
    memset(&g, 0, sizeof g); ir_nback = 0;
    g.th = th; g.f = f; g.l = l; g.ok = true; g.peel = peel;
    ir_node(0, false, 0, 0, 0, 0, 0); // 0 is no node
    g.hash[0] = 0; memset(g.hash, 0, sizeof g.hash);
    Win *w = ir_room(sizeof *w);
    *w = (Win){.fn = f};
    g.now = (State){.m = g.m, .k = g.k};
    static Edge in;
    in = (Edge){.st = ir_freeze(), .on = true};
    Spot *s = ir_spot(ir_go(NULL, w, l->start), 0);
    s->in = ir_room(4 * sizeof *s->in); s->cin = 4; s->nin = 1; s->in[0] = &in;
    s->todo = true;
    for (bool more = true; more && g.ok; ) {
        more = false;
        for (u32 i = 0; i < g.ns && g.ok; i++) if (g.s[i]->todo) {
            Spot *x = g.s[i];
            x->todo = false; more = true;
            ir_block(x);
            if (++g.steps > 1000 + 20 * g.ns) ir_fail("it never settles");
            while (i < g.ns && g.s[i] != x) i++;
        }
        if (g.cut) ir_reach(s);
    }
    for (u32 i = 0; i < g.ns; i++) { // only those that are
        Spot *x = g.s[i];
        u32 n = 0;
        for (u32 j = 0; j < x->nphi; j++) if (!x->phi[j].idle) x->phi[n++] = x->phi[j];
        x->nphi = n;
    }
    return g.ok;
}
#ifdef PH_IRDEBUG
static void ir_say(int v);
#endif
// ---- Machine code. First which values are computed and where (ir_list), then until where each is needed (ir_lives), then the registers,
// going forward: when there is no room the value that is needed last goes to memory (ir_grab). An operation has one stencil for each choice
// of registers, so all there is to do is to pick it. Where ways meet, those that arrive later put their values where the first one did.
#include "micro.h"
enum { M_PURE, M_LOAD, M_STORE, M_TEST, M_TAG, M_OV, M_CALL, M_GO, M_EXIT, M_END };
enum { INTS = 9, REGS = 17, PLACES = REGS + SLOTS, AFAR = 60000, NEVER = 65535 }; // places: integers, doubles, th->slot
typedef struct { int v; u16 next; bool cold; } Use; // cold: only if it leaves here
typedef struct { u8 op, size; bool want, dead; int def, a, b, off; u16 next; u8 nu; Use *u; At *at; const Inst *in; int *args; } Mop;
typedef struct { int at[PLACES]; } Places;
typedef struct Blk { Spot *in, *out; Mop *op; u32 n, cap, depth, index; u64 *avail; u16 *next, most[2]; int label; bool cold, done, calls; Places *st; } Blk; // cold: see State
typedef struct { int label, fix, reg, by; i64 k; Places st; At *at; Edge *e; } Cold; // code out of the way: something has to be put right before leaving, or before going on
typedef struct { u32 id; i64 k; int next, away; const char *fn; } Out;
typedef struct { Loop *l; Version *v; Fn *f; Ins *pc; int off; u32 count; bool first; } Exit; // first: in the turn before the loop
static struct {
    Version *v;
    Blk **b; u32 nb, from, words; u64 *avail; int nv;
    Use use[300]; u32 nu;
    Places s; u16 *dist; int pin[32]; u32 npin; bool cold;
    Out *o; u32 no, co; int *label; u32 nl, cl; Cold *c; u32 nc, cc;
} m;
static i64 ir_first(int u) { static i64 at[U_COUNT] = {1}; if (!at[1]) for (int i = 1; i < U_COUNT; i++) at[i] = at[i - 1] + micro_size[i - 1].rows * micro_size[i - 1].cols; return at[u]; }
static bool ir_short(i64 k) { return k == (int)k; }
static bool ir_imm(int op, int b) { // the second operand is part of the instruction
    return b && ir_isk(b) && !N(b).real && (op == IR_SHL || op == IR_SHR || op == IR_SAR || ((op == IR_AND && N(b).k == 0xFFFFFFFF) || (ir_short(N(b).k) && (op == IR_ADD || op == IR_AND || op == IR_OR || op == IR_XOR || op == IR_MUL))));
}
static bool ir_imm_test(int op, int b) { return ir_isk(b) && ir_short(N(b).k) && (op == IR_EQ || op == IR_LT || op == IR_ULT || (op == IR_OVA && ir_short(-N(b).k))); }
static int ir_id(int v) { return N(v).id ? N(v).id : (N(v).id = ++m.nv); }
static bool ir_has(int v) { return m.avail[v / 64] >> v % 64 & 1; }
static void ir_hot(int v) { if (v && !ir_fixed(v)) { ir_id(v); m.use[m.nu++] = (Use){v, 0, false}; } }
static void ir_cold(int v) { // what is needed to compute it, if it has not been
    if (ir_isk(v) || ir_fixed(v) || m.nu >= 290) return;
    if (ir_has(v)) { for (u32 i = 0; i < m.nu; i++) if (m.use[i].v == v && m.use[i].cold) return; ir_id(v); m.use[m.nu++] = (Use){v, 0, true}; return; }
    if (N(v).op < IR_ADD) { ir_fail("a value was lost"); return; }
    ir_cold(N(v).a);
    if (N(v).b) ir_cold(N(v).b);
}
static int ir_plain(int v) { return ir_isk(v) && N(v).real ? ir_num(N(v).k) : v; } // to be stored, a number is a number
static int ir_part(int v, int size) { // what has to be computed to store so many bytes of it
    if (size == 8) return ir_plain(v);
    if (N(v).op == IR_FROUND) return N(v).a; // storing it does that
    while (N(v).op == IR_AND && ir_isk(N(v).b) && !(~N(N(v).b).k & ((1ll << size * 8) - 1))) v = N(v).a;
    return v;
}
static void ir_all_cold(const At *a) { for (u32 i = 0; i < a->st->nm; i++) if (a->st->m[i].dirty) { ir_cold(ir_part(a->st->m[i].val, a->st->m[i].size)); ir_cold(a->st->m[i].base); } }
static void ir_add(Blk *b, Mop o) {
    o.nu = (u8)m.nu;
    if (m.nu > 250) ir_fail("too many values");
    o.u = memcpy(ir_room(m.nu * sizeof(Use)), m.use, m.nu * sizeof(Use));
    m.nu = 0;
    if (b->n == b->cap) { Mop *old = b->op; b->op = ir_room((b->cap = b->cap ? b->cap * 2 : 16) * sizeof *old); if (old) memcpy(b->op, old, b->n * sizeof *old); }
    b->op[b->n++] = o;
    if (o.def) { ir_id(o.def); m.avail[o.def / 64] |= 1ull << o.def % 64; }
}
static void ir_compute(Blk *b, int v) {
    if (!v || !g.ok || ir_isk(v) || ir_fixed(v) || ir_has(v)) return;
    if (N(v).op < IR_ADD) { ir_fail("a value was lost"); return; }
    int x = N(v).a, y = N(v).b;
    ir_compute(b, x); ir_compute(b, y);
    ir_hot(x);
    if (!ir_imm(N(v).op, y)) ir_hot(y);
    ir_add(b, (Mop){.op = M_PURE, .def = v});
}
static bool ir_owed(const Edge *e, u32 i) { // not yet written, and who comes after does not know it
    const Fact *f = e->st->m + i;
    if (!f->dirty) return false;
    int j = ir_fact(e->to->met, f->base, f->off, f->size);
    return j < 0 || !e->to->met->m[j].dirty;
}
static void ir_ask(Blk *b, const Eff *e) { // a guard or a branch
    int c = e->a, op = N(c).op, x = N(c).a, y = N(c).b;
    Mop o = {.op = M_TEST, .want = e->want, .a = c, .at = e->op == E_GUARD ? e->at : NULL};
    if (op >= IR_OVA && op <= IR_OVM) {
        o.op = M_OV;
        ir_compute(b, x); ir_compute(b, y);
        int v = MK(op - IR_OVA + IR_ADD, x, y);
        o.def = ir_isk(v) || N(v).op < IR_ADD || ir_has(v) ? 0 : v;
    } else if ((op >= IR_EQ && op <= IR_ULT) || (op >= IR_FEQ && op <= IR_FLE)) { ir_compute(b, x); ir_compute(b, y); }
    else { ir_compute(b, c); x = c; y = 0; }
    ir_hot(x);
    if (y && !ir_imm_test(op, y)) ir_hot(y);
    if (o.at) ir_all_cold(o.at);
    ir_add(b, o);
}
static void ir_list(Blk *b) {
    Spot *s = b->in;
    m.avail = b->avail = ir_room(m.words * 8);
    bool first = true;
    for (u32 i = 0; i < s->nin; i++) {
        Blk *p = s->in[i]->from ? s->in[i]->from->blk : NULL;
        if (!p || !p->avail || p->index >= b->index) { if (p && !s->head) ir_fail("an order"); continue; }
        for (u32 w = 0; w < m.words; w++) m.avail[w] = first ? p->avail[w] : m.avail[w] & p->avail[w];
        first = false;
    }
    for (u32 i = 0; i < s->nphi; i++) { int v = s->phi[i].node; ir_id(v); m.avail[v / 64] |= 1ull << v % 64; }
    const Eff *last = NULL;
    for (;; s = s->out[0].to) {
        for (u32 i = 0; i < s->neff && g.ok; i++) {
            const Eff *e = s->eff + i;
            switch (e->op) {
            case E_LOAD: ir_compute(b, e->a); ir_hot(e->a); ir_add(b, (Mop){.op = M_LOAD, .size = e->size, .def = e->out, .a = e->a, .off = e->off}); break;
            case E_STORE: {
                int v = ir_part(e->b, e->size);
                ir_compute(b, e->a); ir_compute(b, v);
                ir_hot(e->a);
                if (e->off != MORE && !(e->size == 4 && ir_isk(v) && (u64)N(v).k < 16)) ir_hot(v);
                ir_add(b, (Mop){.op = M_STORE, .size = e->size, .a = e->a, .b = v, .off = e->off});
                break;
            }
            case E_GUARD: ir_ask(b, e); break;
            case E_BR: last = e; break;
            case E_CALL:
                if (e->in->n > 6 && e->in->n != DIRECT) ir_fail("arguments");
                for (u32 j = 0; j < e->in->n; j++) ir_compute(b, e->args[j]);
                for (u32 j = 0; j < e->in->n; j++) if (!ir_isk(e->args[j])) ir_hot(e->args[j]);
                b->calls |= strcmp(e->in->fn, "ph_down") != 0; // seldom
                ir_add(b, (Mop){.op = M_CALL, .def = e->out, .in = e->in, .args = e->args});
                break;
            case E_LEAVE: case E_DYN: ir_compute(b, e->a); ir_compute(b, e->b); ir_hot(e->a); ir_hot(e->b); ir_add(b, (Mop){.op = M_GO, .a = e->a, .b = e->b}); break;
            case E_END: ir_add(b, (Mop){.op = M_END}); break;
            case E_EXIT: ir_all_cold(e->at); ir_add(b, (Mop){.op = M_EXIT, .at = e->at}); break;
            }
        }
        if (s == b->out) break;
    }
    for (int j = 0; j < 2; j++) if (s->out[j].to) {
        Edge *e = s->out + j;
        for (u32 i = 0; i < e->to->nphi; i++) ir_compute(b, ir_phi_arg(e, e->to->phi + i));
        for (u32 i = 0; i < e->st->nm; i++) if (ir_owed(e, i)) { int v = ir_part(e->st->m[i].val, e->st->m[i].size); ir_compute(b, v); if (!ir_fixed(v)) ir_id(v); ir_compute(b, e->st->m[i].base); if (!ir_fixed(e->st->m[i].base)) ir_id(e->st->m[i].base); }
        for (u32 i = 0; i < e->to->nphi; i++) ir_id(ir_phi_arg(e, e->to->phi + i));
    }
    if (last) ir_ask(b, last);
}
static bool ir_lives(Blk *b, bool end) { // going back: when each value is needed next. end: it is the last time
    u16 *d = m.dist;
    u32 live[2] = {0, 0};
    memset(d, 255, (size_t)(m.nv + 1) * 2);
    #define WAITS(v, when) { int v_ = (v); if (!ir_fixed(v_)) { u16 *x_ = d + N(v_).id; u32 w_ = (when); if (w_ > AFAR) w_ = AFAR; if (*x_ > w_) { live[N(v_).real] += *x_ == NEVER; *x_ = (u16)w_; } } }
    for (int j = 0; j < 2; j++) if (b->out->out[j].to) {
        Edge *e = b->out->out + j;
        Blk *t = e->to->blk;
        u32 dist = b->n + (t->depth < b->depth ? 1000 * (b->depth - t->depth) : 0);
        u16 own[e->to->nphi + 1]; // what the meeting defines comes from here under another name
        for (u32 i = 0; i < e->to->nphi; i++) { u16 *x = t->next + N(e->to->phi[i].node).id; own[i] = *x; *x = NEVER; }
        const u16 *next = t->next, more = (u16)(dist < AFAR ? dist : AFAR), most = AFAR - more;
        for (int v = 1; v <= m.nv; v++) { u16 x = next[v], w = x > most ? AFAR : (u16)(x + more); w = x == NEVER ? NEVER : w; d[v] = d[v] < w ? d[v] : w; } // no branches: many at a time
        for (u32 i = 0; i < e->to->nphi; i++) t->next[N(e->to->phi[i].node).id] = own[i];
        for (u32 i = 0; i < e->to->nphi; i++) if (own[i] != NEVER) WAITS(ir_phi_arg(e, e->to->phi + i), b->n + own[i])
        for (u32 i = 0; i < e->st->nm; i++) if (ir_owed(e, i)) { WAITS(ir_part(e->st->m[i].val, e->st->m[i].size), b->n) WAITS(e->st->m[i].base, b->n) }
    }
    for (u32 i = b->n; i--; ) {
        Mop *o = b->op + i;
        if (end && i && o->op == M_TEST && N(o->a).op == IR_EQ && d[N(N(o->a).a).id] == NEVER && ir_isk(N(o->a).b) && (u64)N(N(o->a).b).k < 16) { // what was just read is only compared
            Mop *l = o - 1;
            bool only = l->op == M_LOAD && l->size == 4 && l->def == N(o->a).a;
            for (u32 u = 0; u < o->nu; u++) only &= !(o->u[u].cold && o->u[u].v == l->def);
            if (only) {
                o->op = M_TAG; o->off = l->off; o->b = l->a; l->dead = true;
                if (l->nu) o->u[0] = l->u[0]; else { o->u++; o->nu--; }
            }
        }
        if (o->dead) continue;
        if (o->def) {
            u16 *x = d + N(o->def).id;
            if (*x == NEVER && (o->op == M_PURE || o->op == M_LOAD)) { if (end) o->dead = true; continue; }
            o->next = *x;
            live[N(o->def).real] -= *x != NEVER;
            *x = NEVER;
        }
        for (u32 u = 0; u < o->nu; u++) o->u[u].next = d[N(o->u[u].v).id];
        for (u32 u = 0; u < o->nu; u++) WAITS(o->u[u].v, o->u[u].cold ? i + 300 : i)
        for (int q = 0; q < 2; q++) if (end && live[q] > b->most[q]) b->most[q] = (u16)live[q];
    }
    u16 *next = b->next, more = 0;
    for (int v = 1; v <= m.nv; v++) { u16 x = next[v], y = d[v]; more |= y < x; next[v] = y < x ? y : x; }
    return more;
}

static bool ir_blocks(Version *v) { // what is computed and where
    memset(&m, 0, sizeof m);
    m.v = v;
    m.b = ir_room(g.ns * sizeof *m.b);
    for (u32 i = 0; i < g.ns; i++) {
        Spot *s = g.s[i], *p;
        if (!s->live) continue;
        p = s->nin == 1 && !s->nphi ? s->in[0]->from : NULL;
        for (u32 j = 0; p && j < s->in[0]->st->nm; j++) if (ir_owed(s->in[0], j)) p = NULL; // something is written on the way: it had more than one while this was being found out
        if (p && p->blk && p->blk->out == p && !(p->out[0].to && p->out[1].to)) { s->blk = p->blk; p->blk->out = s; continue; }
        u32 depth = 0;
        for (u32 j = 1; j + 2 < s->at->own; j += 2) depth += s->at->path[j] == 2;
        s->blk = ir_room(sizeof(Blk));
        *s->blk = (Blk){.in = s, .out = s, .depth = depth, .index = m.nb, .cold = s->at->path[s->at->own - 1]};
        m.b[m.nb++] = s->blk;
    }
    m.words = (u32)g.nn / 64 + 40; // the few nodes made from here on
    int limit = (int)m.words * 64;
    for (u32 i = 0; i < m.nb && g.ok; i++) { ir_list(m.b[i]); if (g.nn > limit) ir_fail("nodes"); }
    return g.ok;
}
// ---- The same as C, for an executable. A value is a variable, a block a label: clang does the rest.
static const char *const ir_text_of[] = { // A and B are the operands
    [IR_ADD] = "(A + B)", [IR_SUB] = "(A - B)", [IR_MUL] = "(A * B)", [IR_AND] = "(A & B)", [IR_OR] = "(A | B)", [IR_XOR] = "(A ^ B)", [IR_SHL] = "(A << (B & 63))", [IR_SHR] = "(A >> (B & 63))",
    [IR_SAR] = "(u64)((i64)A >> (B & 63))", [IR_SDIV] = "(u64)((i64)A / (i64)B)", [IR_SREM] = "(u64)((i64)A % (i64)B)", [IR_UDIV] = "(A / B)", [IR_UREM] = "(A % B)",
    [IR_EQ] = "(u64)(A == B)", [IR_LT] = "(u64)((i64)A < (i64)B)", [IR_ULT] = "(u64)(A < B)", [IR_OVA] = "over(add, A, B)", [IR_OVS] = "over(sub, A, B)", [IR_OVM] = "over(mul, A, B)",
    [IR_D2I] = "(u64)(i64)A", [IR_INT] = "bits(A)", [IR_FEQ] = "(u64)(A == B)", [IR_FLT] = "(u64)(A < B)", [IR_FLE] = "(u64)(A <= B)", [IR_FADD] = "(A + B)", [IR_FSUB] = "(A - B)", [IR_FMUL] = "(A * B)",
    [IR_FDIV] = "(A / B)", [IR_FNEG] = "(-A)", [IR_FABS] = "__builtin_fabs(A)", [IR_FROUND] = "(double)(float)A", [IR_FSGL] = "single(A)", [IR_I2D] = "(double)(i64)A", [IR_U2D] = "(double)A", [IR_DBL] = "real(A)"};
static struct { FILE *o; bool **enter; const u32 *num; } w; // enter: for each function, the instructions where execution comes in. num: its number among those written
static void ir_say_c(int v, const Mop *from, bool whole) { // from: on a way out only what is listed there is in a variable. whole: how it is computed
    const Nod *x = g.n + v;
    if (x->op == IR_VM || x->op == IR_R) { fputs(x->op == IR_R ? "(u64)r" : "(u64)th", w.o); return; }
    if (x->op == IR_K) {
        const Name *n = ir_names.n + x->a;
        if (!x->a) { fprintf(w.o, x->real ? "real(0x%llxull)" : "0x%llxull", (unsigned long long)x->k); return; }
        fprintf(w.o, "(at[%d] + %lld)", x->a, (long long)((u64)x->k - n->at));
        if (n->what == AT_CODE && (u64)x->k - n->at < g.th->vm->fns[n->id]->ncode * sizeof(Ins)) w.enter[n->id][((u64)x->k - n->at) / sizeof(Ins)] = true;
        return;
    }
    bool there = !from && !whole;
    for (u32 i = 0; from && i < from->nu; i++) there |= from->u[i].cold && from->u[i].v == v;
    if (there) { fprintf(w.o, "%c%d", x->real ? 'd' : 'v', v); return; }
    if (x->op < IR_ADD) { ir_fail("a value was lost"); return; }
    for (const char *p = ir_text_of[x->op]; *p; p++) if (*p == 'A') ir_say_c(x->a, from, false); else if (*p == 'B') ir_say_c(x->b, from, false); else putc(*p, w.o);
}
static void ir_store_c(int base, int off, int size, int v, const Mop *from) {
    if (off == MORE) { fputs(" rc_add((u32 *)", w.o); ir_say_c(base, from, false); fprintf(w.o, ", %du);", (int)N(v).k); return; }
    fprintf(w.o, " *(%s *)(", N(v).real ? size == 4 ? "f4" : "f8" : size == 1 ? "u1" : size == 2 ? "u2" : size == 4 ? "u4" : "u8_"); ir_say_c(base, from, false); fprintf(w.o, " + %d) = ", off); ir_say_c(v, from, false); fputs(";", w.o);
}
static void ir_exit_c(const At *a, const Mop *from) { // the same as ir_exit
    for (u32 i = 0; i < a->st->nm && g.ok; i++) { const Fact *f = a->st->m + i; if (f->dirty) ir_store_c(f->base, f->off, f->size, ir_part(f->val, f->size), from); }
    Fn *f = a->w->fn;
    int pc = ir_of_fn(AT_CODE, f, a->ins);
    if (!g.ok) return;
    if (g.l->nver > 1 && (g.l->once ? !a->w->up && a->ins == g.l->start : g.peel && a->path[1] == 1)) { fputs(" ((Ins *)", w.o); ir_say_c(ir_of_fn(AT_CODE, g.f, g.l->start), NULL, false); fputs(")->fn = loop_head;", w.o); } // other data: another version
    fputs(" TAIL ", w.o);
    if (loop_find(f, f->code + a->ins)) fprintf(w.o, "fn%u", w.num[f->id]); else { fputs("((Ins *)", w.o); ir_say_c(pc, NULL, false); fputs(")->fn", w.o); }
    fprintf(w.o, "(th, (Value *)((u64)r + %d), (Ins *)", a->w->base); ir_say_c(pc, NULL, false); fputs(");\n", w.o);
}
static void ir_cross_c(const Edge *e) { // what is owed, what the meeting is given, and there
    for (u32 i = 0; i < e->st->nm; i++) if (ir_owed(e, i)) { const Fact *f = e->st->m + i; ir_store_c(f->base, f->off, f->size, ir_part(f->val, f->size), NULL); }
    for (u32 i = 0; i < e->to->nphi; i++) { int v = ir_phi_arg(e, e->to->phi + i); fprintf(w.o, " %s t%u = ", N(v).real ? "double" : "u64", i); ir_say_c(v, NULL, false); fputs(";", w.o); }
    for (u32 i = 0; i < e->to->nphi; i++) { int v = e->to->phi[i].node; fprintf(w.o, " %c%d = t%u;", N(v).real ? 'd' : 'v', v, i); }
    fprintf(w.o, " goto B%u; }\n", e->to->blk->index);
}
static bool ir_write_c(Version *v, const char *name) { // a function that begins where the region does. False: it cannot, and what it wrote is no use
    if (!ir_blocks(v)) return false;
    fprintf(w.o, "static CC int %s(Th *th, Value *r, Ins *pc) {\n    bool o;\n", name);
    for (int i = 1; i < g.nn; i++) if (N(i).id && !ir_isk(i) && !ir_fixed(i)) fprintf(w.o, "    %s%d;\n", N(i).real ? "double d" : "u64 v", i);
    for (u32 i = 0; i < m.nb && g.ok; i++) {
        Blk *b = m.b[i];
        fprintf(w.o, "B%u:;\n", i);
        for (u32 j = 0; j < b->n && g.ok; j++) {
            const Mop *q = b->op + j;
            fputs("   ", w.o);
            #define DEF(v) fprintf(w.o, " %c%d = ", N(v).real ? 'd' : 'v', v)
            if (q->op == M_PURE) { DEF(q->def); ir_say_c(q->def, NULL, true); fputs(";\n", w.o); }
            else if (q->op == M_LOAD) { DEF(q->def); fprintf(w.o, "*(%s *)(", N(q->def).real ? q->size == 4 ? "f4" : "f8" : q->size == 1 ? "u1" : q->size == 2 ? "u2" : q->size == 4 ? "u4" : "u8_"); ir_say_c(q->a, NULL, false); fprintf(w.o, " + %d);\n", q->off); }
            else if (q->op == M_STORE) { ir_store_c(q->a, q->off, q->size, q->b, NULL); putc('\n', w.o); }
            else if (q->op == M_CALL) {
                if (q->def) DEF(q->def); else putc(' ', w.o);
                fprintf(w.o, "(%s)%s(", !q->def ? "void" : N(q->def).real ? "double" : q->in->bits == 64 ? "u64" : q->in->bits == 32 ? "u32" : "u8", q->in->fn);
                for (u32 k = 0; k < q->in->n; k++) { if (k) fputs(", ", w.o); if (q->args[k]) ir_say_c(q->args[k], NULL, false); else fputs(k <= 6 ? "ANY(u64, \"r\")" : "ANY(double, \"x\")", w.o); }
                fputs(");\n", w.o);
            } else if (q->op == M_GO) { fputs(" TAIL ((Ins *)", w.o); ir_say_c(q->b, NULL, false); fputs(")->fn(th, (Value *)", w.o); ir_say_c(q->a, NULL, false); fputs(", (Ins *)", w.o); ir_say_c(q->b, NULL, false); fputs(");\n", w.o); }
            else if (q->op == M_EXIT) ir_exit_c(q->at, q);
            else if (q->op == M_END) fputs(" return 0;\n", w.o);
            else {
                const Nod *c = g.n + q->a;
                if (q->op == M_OV) {
                    fprintf(w.o, " { i64 t; o = __builtin_%s_overflow((i64)", c->op == IR_OVA ? "add" : c->op == IR_OVS ? "sub" : "mul"); ir_say_c(c->a, NULL, false); fputs(", (i64)", w.o); ir_say_c(c->b, NULL, false); fputs(", &t);", w.o);
                    if (q->def) { DEF(q->def); fputs("(u64)t;", w.o); }
                    fputs(" }", w.o);
                } else { fputs(" o = ", w.o); ir_say_c(q->a, NULL, (c->op >= IR_EQ && c->op <= IR_ULT) || (c->op >= IR_FEQ && c->op <= IR_FLE)); fputs(";", w.o); }
                if (q->at) { fprintf(w.o, " if (UNLIKELY(%so)) {", q->want ? "!" : ""); ir_exit_c(q->at, q); fputs("    }\n", w.o); continue; }
                Edge *e = b->out->out;
                fprintf(w.o, " if (%so) {", q->want ? "" : "!"); ir_cross_c(e);
                fputs("    {", w.o); ir_cross_c(e + 1);
            }
        }
        Edge *e = b->out->out;
        if (g.ok && !(e[0].to && e[1].to) && (e[0].to || e[1].to)) { fputs("    {", w.o); ir_cross_c(e + !e[0].to); }
    }
    fputs("}\n", w.o);
    return g.ok;
}
// The code, as a list of stencils.
static int ir_label(void) { if (m.nl == m.cl) m.label = realloc(m.label, (m.cl = m.cl ? m.cl * 2 : 1024) * sizeof(int)); m.label[m.nl] = -1; return (int)m.nl++; }
static void ir_here(int label) { m.label[label] = (int)m.no; }
static Out *ir_out(int u, int a, int c, i64 k) {
    if (m.no == m.co) m.o = realloc(m.o, (m.co = m.co ? m.co * 2 : 4096) * sizeof(Out));
    m.o[m.no] = (Out){(u32)(ir_first(u) + a * micro_size[u].cols + c), k, -1, -1, NULL};
    return m.o + m.no++;
}
static u16 ir_dist(int v) { return N(v).id ? m.dist[N(v).id] : NEVER; }
static int ir_reg(int v) { // where it is, if it is in a register
    if (ir_fixed(v)) return N(v).op == IR_R ? 9 : 10;
    for (int p = N(v).real ? INTS : 0, e = N(v).real ? REGS : INTS; p < e; p++) if (m.s.at[p] == v) return p;
    return -1;
}
static int ir_slot(int v) { for (int p = REGS; p < PLACES; p++) if (m.s.at[p] == v) return p; return -1; }
static i64 ir_slot_at(int p) { return (i64)offsetof(Th, slot) + (p - REGS) * 8; }
static void ir_move(int to, int from) { // between two places, one of which is a register
    if (to >= REGS) { if (from < INTS) ir_out(U_S8, from, 10, ir_slot_at(to)); else ir_out(U_SD, from - INTS, 10, ir_slot_at(to)); }
    else if (from >= REGS) { if (to < INTS) ir_out(U_L8, to, 10, ir_slot_at(from)); else ir_out(U_LD, to - INTS, 10, ir_slot_at(from)); }
    else if (to < INTS) ir_out(U_MOV, to, from, 0); else ir_out(U_FMOV, to - INTS, from - INTS, 0);
}
static bool ir_pinned(int v) { for (u32 i = 0; i < m.npin; i++) if (m.pin[i] == v) return true; return false; }
static int ir_room_slot(void) {
    for (int p = REGS; p < PLACES; p++) if (!m.s.at[p] || (ir_dist(m.s.at[p]) == NEVER && !ir_pinned(m.s.at[p]))) return p;
    ir_fail("slots");
    return REGS;
}
static int ir_grab(bool real) { // a free register
    int best = -1; u32 dist = 0;
    for (int p = real ? REGS : INTS, e = real ? INTS : 0; p-- > e; ) {
        int v = m.s.at[p];
        if (v && ir_pinned(v)) continue;
        if (!v || ir_dist(v) == NEVER) { m.s.at[p] = 0; return p; }
        u32 d = ir_dist(v) + (ir_isk(v) || ir_slot(v) >= 0 ? 60u : 0u);
        if (d >= dist) { dist = d; best = p; }
    }
    if (best < 0) { ir_fail("registers"); return real ? INTS : 0; }
    int v = m.s.at[best];
    if (!ir_isk(v) && ir_slot(v) < 0) { int q = ir_room_slot(); ir_move(q, best); m.s.at[q] = v; }
    m.s.at[best] = 0;
    return best;
}
static int ir_do(int v);
static void ir_set(int p, i64 k) { ir_out(ir_short(k) ? U_SET : U_SETX, p, 0, k); }
static int ir_need(int v) { // in a register
    int p = ir_reg(v), q;
    if (p >= 0 || !g.ok) return p < 0 ? 0 : p;
    if (ir_isk(v)) {
        if (N(v).real) { q = ir_grab(false); ir_set(q, N(v).k); p = ir_grab(true); ir_out(U_DBL, p - INTS, q, 0); }
        else { p = ir_grab(false); ir_set(p, N(v).k); }
    } else if ((q = ir_slot(v)) >= 0) { p = ir_grab(N(v).real); ir_move(p, q); }
    else if (m.cold && N(v).op >= IR_ADD) return ir_do(v);
#ifdef PH_IRDEBUG
    else { if (g.ok && getenv("PH_IRLOG")) { printf("NOWHERE %d dist %d ", v, ir_dist(v)); ir_say(v); puts(""); } ir_fail("a value is nowhere"); return 0; }
#else
    else { ir_fail("a value is nowhere"); return 0; }
#endif
    m.s.at[p] = v;
    return p;
}
static int ir_loose(int v) { // in one of those that can be anything: not the frame or the machine
    int p = ir_need(v);
    if (!ir_fixed(v)) return p;
    int q = ir_grab(false);
    ir_out(U_MOV, q, p, 0);
    return q;
}
static bool ir_over(int v, int p) { // nobody needs it any more: its register can take the result
    u32 pins = 0;
    for (u32 i = 0; i < m.npin; i++) pins += m.pin[i] == v;
    return p < REGS && ir_dist(v) == NEVER && pins <= 1;
}
static int ir_take(int v, int p) { // a register with the value of v that can be changed
    bool real = N(v).real;
    if ((real || p < INTS) && ir_over(v, p)) { m.s.at[p] = 0; return p; }
    int d = ir_grab(real);
    if (real) ir_out(U_FMOV, d - INTS, p - INTS, 0); else ir_out(U_MOV, d, p, 0);
    return d;
}
static int ir_do(int v) { // computes it
    static const u8 plain[] = {[IR_ADD] = U_ADD, [IR_SUB] = U_SUB, [IR_MUL] = U_MUL, [IR_AND] = U_AND, [IR_OR] = U_OR, [IR_XOR] = U_XOR, [IR_SHL] = U_SHL, [IR_SHR] = U_SHR, [IR_SAR] = U_SAR,
        [IR_SDIV] = U_SDIV, [IR_SREM] = U_SREM, [IR_UDIV] = U_UDIV, [IR_UREM] = U_UREM, [IR_EQ] = U_EQ, [IR_LT] = U_LT, [IR_ULT] = U_ULT,
        [IR_FEQ] = U_FEQ, [IR_FLT] = U_FLT, [IR_FLE] = U_FLE, [IR_FADD] = U_FADD, [IR_FSUB] = U_FSUB, [IR_FMUL] = U_FMUL, [IR_FDIV] = U_FDIV, [IR_FNEG] = U_FNEG, [IR_FABS] = U_FABS, [IR_FROUND] = U_FROUND, [IR_FSGL] = U_FSGL,
        [IR_I2D] = U_I2D, [IR_U2D] = U_U2D, [IR_DBL] = U_DBL, [IR_D2I] = U_D2I, [IR_INT] = U_INT};
    static const u8 imm[] = {[IR_ADD] = U_ADDK, [IR_MUL] = U_MULK, [IR_AND] = U_ANDK, [IR_OR] = U_ORK, [IR_XOR] = U_XORK, [IR_SHL] = U_SHLK, [IR_SHR] = U_SHRK, [IR_SAR] = U_SARK};
    int op = N(v).op, a = N(v).a, b = N(v).b, d, x, y = -1;
    bool low = op == IR_AND && ir_isk(b) && N(b).k == 0xFFFFFFFF;
    bool k = ir_imm(op, b), swaps = op == IR_ADD || op == IR_MUL || op == IR_AND || op == IR_OR || op == IR_XOR || op == IR_EQ || op == IR_FADD || op == IR_FMUL || op == IR_FEQ;
    if (m.npin > 28) { ir_fail("depth"); return 0; }
    u32 pins = m.npin;
    m.pin[m.npin++] = a;
    if (b && !k && b != a) m.pin[m.npin++] = b; // before looking for a register: nobody may need them later
    x = ir_need(a);
    if (b && !k) y = ir_need(b);
    if (m.cold) x = ir_need(a);
    if (y >= 0 && swaps && a != b && (ir_fixed(a) || !ir_over(a, x)) && !ir_fixed(b) && ir_over(b, y)) { int t = a; a = b; b = t; t = x; x = y; y = t; }
    int real = N(a).real ? INTS : 0;
    if (op == IR_I2D || op == IR_U2D || op == IR_DBL) { d = ir_grab(true); ir_out(plain[op], d - INTS, x, 0); }
    else if (op == IR_D2I || op == IR_INT) { d = ir_grab(false); ir_out(plain[op], x - INTS, d, 0); }
    else if (op == IR_FNEG || op == IR_FABS || op == IR_FROUND || op == IR_FSGL) { d = ir_over(a, x) ? x : ir_grab(true); ir_out(plain[op], d - INTS, x - INTS, 0); }
    else if (low) { d = ir_over(a, x) ? x : ir_grab(false); ir_out(U_LOW, d, x, 0); }
    else if (k && op == IR_ADD && (ir_fixed(a) || !ir_over(a, x))) { d = ir_grab(false); ir_out(U_LEA, d, x, N(b).k); }
    else {
        d = ir_take(a, x);
        if (a == b) y = d;
        ir_out(k ? imm[op] : plain[op], d - real, k ? 0 : y - real, k ? N(b).k : 0);
        if (op >= IR_FEQ && op <= IR_FLE) { int i = ir_grab(false); ir_out(U_D2I, d - INTS, i, 0); d = i; }
    }
    m.npin = pins;
    m.s.at[d] = v;
    return d;
}
static void ir_write_back(int base, int off, int size, int v) {
    u32 pins = m.npin;
    m.pin[m.npin++] = base;
    m.pin[m.npin++] = v;
    int x = ir_need(base);
    if (off == MORE) ir_out(U_COUNTK, x, 0, N(v).k);
    else if (size == 4 && ir_isk(v) && (u64)N(v).k < 16) ir_out(U_S4T, (int)N(v).k, x, off);
    else {
        int y = ir_loose(v);
        x = ir_need(base);
        if (N(v).real) ir_out(size == 4 ? U_SF : U_SD, y - INTS, x, off);
        else ir_out(size == 1 ? U_S1 : size == 2 ? U_S2 : size == 4 ? U_S4 : U_S8, y, x, off);
    }
    m.npin = pins;
}
static int ir_wait(Cold c) { // code to be written later
    for (u32 i = m.nc; c.at && c.fix < 0 && i-- && i + 12 > m.nc; ) if (m.c[i].at == c.at && m.c[i].fix < 0 && !memcmp(&m.c[i].st, &m.s, sizeof m.s)) return m.c[i].label;
    if (m.nc == m.cc) m.c = realloc(m.c, (m.cc = m.cc ? m.cc * 2 : 64) * sizeof(Cold));
    c.label = ir_label();
    c.st = m.s;
    m.c[m.nc++] = c;
    return c.label;
}
static void ir_exit(const At *a) { // writes what is still only in registers, and goes on elsewhere
    m.cold = true;
    memset(m.dist, 255, (size_t)(m.nv + 1) * 2);
    m.avail = ir_room(m.words * 8);
    for (int p = 0; p < PLACES; p++) if (m.s.at[p]) m.avail[m.s.at[p] / 64] |= 1ull << m.s.at[p] % 64;
    m.nu = 0;
    ir_all_cold(a);
    for (u32 i = 0; i < m.nu; i++) m.dist[N(m.use[i].v).id] = 1000;
    m.nu = 0;
    for (u32 i = 0; i < a->st->nm && g.ok; i++) { const Fact *f = a->st->m + i; if (f->dirty) ir_write_back(f->base, f->off, f->size, ir_part(f->val, f->size)); }
    Exit *x = calloc(1, sizeof *x);
    *x = (Exit){g.l, m.v, g.f, a->w->fn->code + a->ins, a->w->base, 0, g.l->once ? !a->w->up && a->ins == g.l->start : g.peel && a->path[1] == 1};
    ir_out(U_SETX, 0, 0, (i64)(uintptr_t)x);
    ir_out(U_LEFT, 0, 0, 0);
    m.cold = false;
}
static void ir_shuffle(const Places *t, const Edge *e) { // puts the values where the block that follows wants them
    int want[PLACES], n = 0;
    for (int p = 0; p < PLACES; p++) {
        int v = t->at[p];
        for (u32 i = 0; e && v && i < e->to->nphi; i++) if (e->to->phi[i].node == v) { v = ir_phi_arg(e, e->to->phi + i); break; }
        want[p] = v == m.s.at[p] ? 0 : v;
        n += want[p] != 0;
    }
    while (n && g.ok) {
        bool some = false;
        for (int p = PLACES; p-- > 0; ) {
            int v = want[p], old = m.s.at[p], from = -1;
            if (!v) continue;
            bool held = false;
            for (int q = 0; q < PLACES && old; q++) held |= q != p && want[q] == old;
            for (int q = 0; q < PLACES && held; q++) if (q != p && m.s.at[q] == old) held = false;
            if (held) continue;
            for (int q = 0; q < PLACES && from < 0; q++) if (m.s.at[q] == v) from = q;
            if (from < 0 && ir_isk(v)) { // numbers last
                bool others = false;
                for (int q = 0; q < PLACES; q++) others |= want[q] && !ir_isk(want[q]);
                if (others) continue;
                if (p < INTS) ir_set(p, N(v).k);
                else {
                    int q = -1;
                    for (int i = 0; i < INTS; i++) if (!m.s.at[i] || (!want[i] && !t->at[i])) q = i;
                    bool saved = q < 0;
                    if (saved) { q = 0; ir_out(U_S8, 0, 10, ir_slot_at(PLACES)); }
                    ir_set(q, N(v).k);
                    if (p >= REGS) ir_move(p, q); else ir_out(U_DBL, p - INTS, q, 0);
                    if (saved) ir_out(U_L8, 0, 10, ir_slot_at(PLACES)); else m.s.at[q] = 0;
                }
            } else if (from < 0) { ir_fail("nothing to move"); return; }
            else if (p >= REGS && from >= REGS) { ir_out(U_S8, 0, 10, ir_slot_at(PLACES)); ir_move(0, from); ir_move(p, 0); ir_out(U_L8, 0, 10, ir_slot_at(PLACES)); }
            else ir_move(p, from);
            m.s.at[p] = v; want[p] = 0; n--; some = true;
        }
        if (some) continue;
        for (int p = 0; p < PLACES; p++) if (want[p] && m.s.at[p]) { // they go round: one waits in memory
            int q = ir_room_slot(), v = m.s.at[p];
            if (p >= REGS) { ir_fail("slots that go round"); return; }
            if (want[q] || t->at[q]) { q = REGS; while (q < PLACES && (m.s.at[q] || want[q] || t->at[q])) q++; if (q == PLACES) { ir_fail("slots"); return; } }
            ir_move(q, p);
            m.s.at[q] = v; m.s.at[p] = 0;
            break;
        }
    }
}
static void ir_arrive(Edge *e) { // the first way to reach a block decides where its values are
    Spot *s = e->to;
    Blk *t = s->blk;
    if (t->st) return;
    t->st = ir_room(sizeof *t->st);
    memset(t->st, 0, sizeof *t->st);
    u16 most[2] = {t->most[0], t->most[1]};
    bool calls = false; // then what changes at every turn goes in the registers that calls keep, all the rest to memory, once
    if (s->head) for (u32 i = t->index; i < m.nb && m.b[i]->depth >= t->depth; i++) calls |= m.b[i]->calls && !m.b[i]->cold;
    if (s->head) for (u32 i = t->index; i < m.nb && m.b[i]->depth >= t->depth; i++) for (int q = 0; q < 2; q++) if (m.b[i]->most[q] > most[q]) most[q] = m.b[i]->most[q];
    #define WANTED(v) (N(v).id && t->next[N(v).id] != NEVER)
    for (int p = 0; p < PLACES; p++) {
        int v = m.s.at[p];
        if (!v || !WANTED(v)) continue;
        bool phi = N(v).op == IR_PHI && N(v).a == (int)s->id;
        if (phi) continue;
        if (s->head && p < REGS && t->next[N(v).id] >= 1000 && (ir_isk(v) || ir_slot(v) >= 0)) continue; // the loop does not use it, and it can be had again
        bool real = N(v).real, full = s->head && !ir_isk(v) && (calls || most[real] > (real ? REGS - INTS : INTS));
        if (p < REGS && full && ir_slot(v) < 0) { int q = REGS; while (q < PLACES && (t->st->at[q] || m.s.at[q])) q++; if (q < PLACES) { t->st->at[q] = v; if (t->next[N(v).id] >= 1000) continue; } } // it will have to leave its register: better once, before the loop
        if (!calls || p > 1) t->st->at[p] = v;
    }
    for (u32 i = 0; i < s->nphi; i++) {
        int v = s->phi[i].node, a = ir_phi_arg(e, s->phi + i), p;
        if (!WANTED(v)) continue;
        p = calls && !N(v).real && !t->st->at[0] ? 0 : calls && !N(v).real && !t->st->at[1] ? 1 : ir_reg(a);
        if (p < 0 || p >= REGS || ir_fixed(a) || t->st->at[p]) for (p = N(v).real ? REGS : INTS; p-- > (N(v).real ? INTS : 0) && t->st->at[p]; ) {}
        if (p < (N(v).real ? INTS : 0)) for (p = REGS; p < PLACES && t->st->at[p]; p++) {}
        if (p == PLACES) { ir_fail("slots"); return; }
        t->st->at[p] = v;
    }
}
static bool ir_moves(const Edge *e) { // is there anything to do on this way?
    for (u32 i = 0; i < e->st->nm; i++) if (ir_owed(e, i)) return true;
    const Places *t = e->to->blk->st;
    for (int p = 0; p < PLACES; p++) if (t->at[p]) {
        int v = t->at[p];
        for (u32 i = 0; i < e->to->nphi; i++) if (e->to->phi[i].node == v) { v = ir_phi_arg(e, e->to->phi + i); break; }
        if (m.s.at[p] != v) return true;
    }
    return false;
}
static void ir_cross(Edge *e) { // the code of a way, then the block it leads to
    Blk *t = e->to->blk;
    m.cold = true;
    memcpy(m.dist, t->next, (size_t)(m.nv + 1) * 2);
    for (u32 i = 0; i < e->to->nphi; i++) { int a = ir_phi_arg(e, e->to->phi + i); if (N(a).id && WANTED(e->to->phi[i].node)) m.dist[N(a).id] = 1; }
    for (u32 i = 0; i < e->st->nm; i++) if (ir_owed(e, i)) { const Fact *f = e->st->m + i; int v = ir_part(f->val, f->size); if (!ir_fixed(v)) m.dist[N(v).id] = 1; if (!ir_fixed(f->base)) m.dist[N(f->base).id] = 1; }
    for (u32 i = 0; i < e->st->nm; i++) if (ir_owed(e, i)) { const Fact *f = e->st->m + i; ir_write_back(f->base, f->off, f->size, ir_part(f->val, f->size)); }
    m.cold = false;
    ir_shuffle(t->st, e);
    ir_out(U_JMP, 0, 0, 0)->next = t->label; // none if it comes right after
}
static Out *ir_check(const Mop *o, int *fix, int *reg, int *by, i64 *k) { // the test itself: goes on if it is true. next and away are for who asks
    m.pin[m.npin++] = o->op == M_TAG ? o->b : o->a;
    if (o->op == M_TAG) { int x = ir_need(o->b); return ir_out(U_IFTAG, (int)N(N(o->a).b).k, x, o->off); }
    int c = o->a, op = N(c).op, a = N(c).a, b = N(c).b, x, y = -1;
    if (!((op >= IR_EQ && op <= IR_OVM) || (op >= IR_FEQ && op <= IR_FLE))) { x = ir_need(c); return ir_out(U_IFEQK, x, 0, 0); }
    bool imm = ir_imm_test(op, b);
    m.pin[m.npin++] = a;
    if (!imm) m.pin[m.npin++] = b;
    x = ir_loose(a);
    if (!imm) y = ir_need(b);
    Out *t;
    if (o->op == M_OV) {
        bool cold[2] = {0}, over[2] = {true, true};
        for (int q = 0; q < 2; q++) for (u32 u = 0; u < o->nu; u++) if (o->u[u].v == (q ? b : a)) { cold[q] |= o->u[u].cold; over[q] &= o->u[u].next == NEVER; }
        if (y >= 0 && op != IR_OVS && !(over[0] && x < INTS) && over[1] && y < INTS) { int z = a; a = b; b = z; z = x; x = y; y = z; cold[0] = cold[1]; over[0] = true; }
        bool undo = cold[0] && op != IR_OVM && a != b;
        int d = x;
        if (!over[0] || x >= INTS || (cold[0] && !undo)) { d = ir_grab(false); ir_out(U_MOV, d, x, 0); }
        else if (undo) { *fix = a; *reg = d; *by = y; *k = imm ? N(b).k : op == IR_OVS ? 1 : 0; }
        if (a == b && d != x) y = x;
        t = ir_out(imm ? U_OVAK : op == IR_OVA ? U_OVA : op == IR_OVS ? U_OVS : U_OVM, d, imm ? 0 : y, imm ? N(b).k : 0);
        m.s.at[d] = o->def; // even when it does not fit
    } else if (N(a).real) t = ir_out(op == IR_FEQ ? U_IFFEQ : op == IR_FLT ? U_IFFLT : U_IFFLE, x - INTS, y - INTS, 0);
    else t = ir_out((op == IR_EQ ? U_IFEQ : op == IR_LT ? U_IFLT : U_IFULT) + (imm ? U_IFEQK - U_IFEQ : 0), x, imm ? 0 : y, imm ? N(b).k : 0);
    m.npin = 0;
    return t;
}
static Blk *ir_then(void) { // the block to write now: in order, the cold ones after all the others
    while (m.from < m.nb && m.b[m.from]->done) m.from++;
    for (int cold = 0; cold < 2; cold++) for (u32 i = m.from; i < m.nb; i++) if (m.b[i]->st && !m.b[i]->done && m.b[i]->cold == cold) return m.b[i];
    return NULL;
}
static void ir_emit(Blk *b) {
    b->done = true;
    m.s = *b->st;
    memcpy(m.dist, b->next, (size_t)(m.nv + 1) * 2);
    ir_here(b->label);
    for (u32 i = 0; i < b->n && g.ok; i++) {
        Mop *o = b->op + i;
        if (o->dead) continue;
        m.npin = 0;
        for (u32 u = 0; u < o->nu; u++) if (!o->u[u].cold) m.dist[N(o->u[u].v).id] = o->u[u].next;
        for (u32 u = 0; u < o->nu; u++) if (o->u[u].cold && o->u[u].next == NEVER) m.dist[N(o->u[u].v).id] = (u16)(i + 1);
        if (o->op == M_PURE) ir_do(o->def);
        else if (o->op == M_LOAD) {
            m.pin[m.npin++] = o->a;
            int x = ir_need(o->a);
            m.npin = 0;
            int d = !N(o->def).real && x < INTS && ir_over(o->a, x) ? x : ir_grab(N(o->def).real);
            if (N(o->def).real) ir_out(o->size == 4 ? U_LF : U_LD, d - INTS, x, o->off);
            else ir_out(o->size == 1 ? U_L1 : o->size == 2 ? U_L2 : o->size == 4 ? U_L4 : U_L8, d, x, o->off);
            m.s.at[d] = o->def;
        } else if (o->op == M_STORE) ir_write_back(o->a, o->off, o->size, o->b);
        else if (o->op == M_CALL) {
            Places t = {0};
            for (u32 j = 0; j < o->in->n; j++) t.at[2 + j] = o->args[j];
            for (int p = 0; p < REGS; p++) { // only the first two stay
                int v = m.s.at[p];
                if (p < 2 || !v || ir_isk(v) || ir_dist(v) == NEVER || ir_slot(v) >= 0) continue;
                int q = p >= INTS ? 2 : 0;
                for (; q < 2; q++) { // what is there may be dead, a number, or in memory too
                    int w = m.s.at[q];
                    bool free = !w || ir_isk(w) || ir_slot(w) >= 0 || ir_dist(w) == NEVER;
                    for (u32 u = 0; u < o->nu; u++) free &= o->u[u].v != w || !w || ir_slot(w) >= 0;
                    if (free) break;
                }
                if (q == 2) for (u32 u = 0; u < o->nu; u++) m.pin[m.npin++ % 32] = o->u[u].v;
                if (q == 2) { q = ir_room_slot(); m.npin = 0; }
                ir_move(q, p);
                m.s.at[q] = v;
            }
            for (u32 j = 0; j < o->in->n; j++) if (ir_fixed(o->args[j])) t.at[2 + j] = 0;
            ir_shuffle(&t, NULL);
            for (u32 j = 0; j < o->in->n; j++) if (ir_fixed(o->args[j])) ir_out(U_MOV, 2 + (int)j, N(o->args[j]).op == IR_R ? 9 : 10, 0);
            if (o->in->n == DIRECT) ir_out(U_C_INT + (int)(o->in - ir_direct), 0, 0, 0);
            else ir_out(o->in->bits == 64 ? U_CALL8 : o->in->bits == 32 ? U_CALL4 : U_CALL1, 0, 0, 0)->fn = o->in->fn;
            for (int p = 2; p < REGS; p++) m.s.at[p] = 0;
            m.s.at[N(o->def).real ? INTS : 2] = o->def;
        } else if (o->op == M_GO) {
            m.pin[m.npin++] = o->a;
            m.pin[m.npin++] = o->b;
            int x = ir_need(o->a);
            int y = ir_need(o->b);
            ir_out(U_DYN, y, x, 0);
            m.npin = 0;
            return;
        } else if (o->op == M_EXIT) { ir_exit(o->at); return; }
        else if (o->op == M_END) { ir_out(U_END, 0, 0, 0); return; }
        else if (o->at) { // a guard
            int fix = -1, reg = 0, by = 0; i64 k = 0;
            ir_check(o, &fix, &reg, &by, &k);
            u32 at = m.no - 1;
            int away = ir_wait((Cold){.at = o->at, .fix = fix, .reg = reg, .by = by, .k = k});
            bool want = o->want ^ (o->op == M_TEST && !((N(o->a).op >= IR_EQ && N(o->a).op <= IR_OVM) || (N(o->a).op >= IR_FEQ && N(o->a).op <= IR_FLE))) ^ (o->op == M_OV);
            if (want) m.o[at].away = away; else m.o[at].next = away;
        } else { // the end: two ways
            int fix = -1, reg = 0, by = 0; i64 k = 0;
            ir_check(o, &fix, &reg, &by, &k);
            u32 at = m.no - 1;
            for (u32 u = 0; u < o->nu; u++) m.dist[N(o->u[u].v).id] = o->u[u].next;
            bool want = o->want ^ (o->op == M_TEST && !((N(o->a).op >= IR_EQ && N(o->a).op <= IR_OVM) || (N(o->a).op >= IR_FEQ && N(o->a).op <= IR_FLE))) ^ (o->op == M_OV);
            Edge *e = b->out->out;
            ir_arrive(e); ir_arrive(e + 1);
            if (!g.ok) return;
            bool move[2] = {ir_moves(e), ir_moves(e + 1)};
            int in = e[0].to->blk == ir_then() ? 0 : 1; // the one that follows without a jump
            if (move[!in] && e[!in].to->blk->index <= b->index) in = !in;
            int dist = !move[!in] ? e[!in].to->blk->label : ir_wait((Cold){.e = e + !in, .fix = -1});
            if (want == (in == 0)) m.o[at].away = dist; else m.o[at].next = dist;
            ir_cross(e + in);
            return;
        }
        for (u32 u = 0; u < o->nu; u++) m.dist[N(o->u[u].v).id] = o->u[u].next;
        if (o->def) m.dist[N(o->def).id] = o->next;
    }
    Edge *e = b->out->out + !b->out->out[0].to;
    if (!e->to || !g.ok) return;
    ir_arrive(e);
    if (g.ok) ir_cross(e);
}
#ifdef PH_IRDEBUG
static void ir_show_code(u8 **at, const u8 *how) {
    static const char *const name[] = {
#define X(n, ...) #n,
        MICRO(X, X, X, X, X, X, X)
#undef X
    };
    for (u32 i = 0; i < m.no; i++) {
        for (u32 j = 0; j < m.nl; j++) if (m.label[j] == (int)i) printf("L%u:\n", j);
        int u = 0;
        while (u + 1 < U_COUNT && ir_first(u + 1) <= (i64)m.o[i].id) u++;
        u32 k = m.o[i].id - (u32)ir_first(u);
        printf("%6d %s %u %u %lld next L%d away L%d %s how %d size %d\n", (int)(at[i] - at[0]), name[u], k / micro_size[u].cols, k % micro_size[u].cols, (long long)m.o[i].k, m.o[i].next, m.o[i].away, m.o[i].fn ? m.o[i].fn : "", how[i], (int)(at[i + 1] - at[i]));
    }
    fflush(stdout);
}
#endif
#if defined PH_IRDEBUG && defined _WIN32
static struct { u8 *at, *end; } ir_made[4000]; static u32 ir_nmade;
static LONG CALLBACK ir_crash(EXCEPTION_POINTERS *e) {
    u8 *ip = (u8 *)e->ContextRecord->Rip;
    if (e->ExceptionRecord->ExceptionCode != 0xC0000005) return EXCEPTION_CONTINUE_SEARCH;
    fflush(stdout);
    fprintf(stderr, "crash at %p, address %llx, made %u", (void *)ip, (unsigned long long)e->ExceptionRecord->ExceptionInformation[1], ir_nmade);
    for (u32 i = 0; i < ir_nmade; i++) if (ip >= ir_made[i].at && ip < ir_made[i].end) fprintf(stderr, ", in number %u at %d", i + 1, (int)(ip - ir_made[i].at));
    u64 *sp = (u64 *)e->ContextRecord->Rsp;
    for (int n = 0; n < 600; n++) for (u32 i = 0; i < ir_nmade; i++) if ((u8 *)sp[n] >= ir_made[i].at && (u8 *)sp[n] < ir_made[i].end) fprintf(stderr, ", called from number %u at %d", i + 1, (int)((u8 *)sp[n] - ir_made[i].at));
    fprintf(stderr, ", in ph at %llx\n", (unsigned long long)(ip - (u8 *)GetModuleHandle(NULL)));
    exit(99);
}
#endif
#if defined PH_IRDEBUG && defined _WIN32
#undef clock
static struct { u32 made, base, cmade, cbase, hot[4000], where[4000][64]; HANDLE main, lock; } ir_prof; // where the time goes, by samples (PH_IRPROF=1): printed at every clock()
static int ir_who(u8 *ip) { for (u32 i = 0; i < ir_nmade; i++) if (ip >= ir_made[i].at && ip < ir_made[i].end) return (int)i; return ip >= jit.mem && ip < jit.at ? -1 : -2; }
static DWORD WINAPI ir_sampler(void *arg) {
    (void)arg;
    for (;;) {
        LARGE_INTEGER a, b; QueryPerformanceCounter(&a); do QueryPerformanceCounter(&b); while (b.QuadPart - a.QuadPart < 300);
        WaitForSingleObject(ir_prof.lock, INFINITE); // taken for good at the end: nobody may be left suspended
        SuspendThread(ir_prof.main);
        CONTEXT c = {.ContextFlags = CONTEXT_CONTROL};
        if (GetThreadContext(ir_prof.main, &c)) {
            int w = ir_who((u8 *)c.Rip);
            if (w >= 0) { ir_prof.made++; ir_prof.hot[w]++; }
            else if (w == -1) ir_prof.base++;
            else {
                u8 **sp = (u8 **)c.Rsp;
                for (int n = 0; n < 150 && w == -2; n++) w = ir_who(sp[n]);
                if (w >= 0) { ir_prof.cmade++; ir_prof.hot[w]++; } else ir_prof.cbase++;
            }
        }
        ResumeThread(ir_prof.main);
        ReleaseMutex(ir_prof.lock);
    }
    return 0;
}
static void ir_quiet(void) { WaitForSingleObject(ir_prof.lock, INFINITE); }
static void ir_mark(void) {
    static int on = -1; static u32 last_made;
    if (on < 0 && (on = getenv("PH_IRPROF") != NULL)) {
        DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &ir_prof.main, 0, FALSE, DUPLICATE_SAME_ACCESS);
        ir_prof.lock = CreateMutex(NULL, FALSE, NULL);
        atexit(ir_quiet);
        CreateThread(NULL, 0, ir_sampler, NULL, 0, NULL);
    }
    if (!on) return;
    u32 all = ir_prof.made + ir_prof.base + ir_prof.cmade + ir_prof.cbase, best = 0;
    for (u32 i = 0; i < ir_nmade; i++) if (ir_prof.hot[i] > ir_prof.hot[best]) best = i;
    if (!all) all = 1;
    fprintf(stderr, "prof new %u%% C-of-new %u%% base %u%% C-of-base %u%% (%u samples, %u compiled, hottest %u)\n", ir_prof.made * 100 / all, ir_prof.cmade * 100 / all, ir_prof.base * 100 / all, ir_prof.cbase * 100 / all, all, ir_nmade - last_made, best + 1);
    last_made = ir_nmade;
    ir_prof.made = ir_prof.base = ir_prof.cmade = ir_prof.cbase = 0;
    memset(ir_prof.hot, 0, sizeof ir_prof.hot);
}
#endif
static const char *jit_tail(const Stencil *t) { // where the last instruction jumps to
    for (u32 j = 0; j < t->nrel; j++)
        if (t->rel[j].off == t->off + t->size - 4 && t->code[t->size - 5] == 0xE9) return t->elf->str + t->elf->sym[t->rel[j].sym].name;
    return "";
}
static Op ir_install(void) { // copies the stencils
    u8 **at = ir_room((m.no + 1) * sizeof *at), *p = jit.at, *start = p; // at the beginning of a page
    u8 *how = ir_room(m.no);
    size_t size = 0;
    for (u32 i = 0; i < m.no; i++) size += jit.micro[m.o[i].id].size;
    if (p + size + 4096 >= jit.mem + JIT_SIZE) { ir_fail("no room"); return NULL; }
    for (u32 i = 0; i < m.no; i++) {
        const Stencil *t = jit.micro + m.o[i].id;
        const Out *o = m.o + i;
        bool next = o->next < 0 || m.label[o->next] == (int)i + 1, away = o->away < 0 || m.label[o->away] == (int)i + 1;
        const char *tail = jit_tail(t);
        at[i] = p;
        if (!strcmp(tail, "NEXT") ? next : !strcmp(tail, "LEAVE") && away) how[i] = 1;
#ifdef __x86_64__
        else if (!strcmp(tail, "LEAVE") && next && t->size > 11 && t->code[t->size - 11] == 0x0F && (t->code[t->size - 10] & 0xF0) == 0x80) how[i] = 2; // jump if it holds, then jump: the other way round
#endif
        p += t->size - (how[i] ? 5 : 0);
    }
    at[m.no] = p;
#ifdef PH_IRDEBUG
    if (getenv("PH_IRLOG")) ir_show_code(at, how);
#endif
    jit.at = p;
    for (u32 i = 0; i < m.no; i++) {
        const Out *o = m.o + i;
        Stencil t = jit.micro[o->id];
        const u8 *next = o->next < 0 ? at[i + 1] : at[m.label[o->next]], *away = o->away < 0 ? at[i + 1] : at[m.label[o->away]];
        if (how[i]) t.size -= 5;
        jit_put(at[i], &t, &(Holes){.c = o->k, .next = how[i] == 2 ? away : next, .leave = away, .fn = o->fn ? jit_stub(o->fn) : NULL});
        if (how[i] == 2) at[i][t.size - 5] ^= 1;
    }
    jit_ready(start);
#ifdef PH_IRDEBUG
#ifdef _WIN32
    if (!ir_nmade) AddVectoredExceptionHandler(1, ir_crash);
    ir_made[ir_nmade].at = start; ir_made[ir_nmade++].end = p;
#endif
    if (getenv("PH_IRBIN")) { FILE *f = fopen(getenv("PH_IRBIN"), "wb"); fwrite(start, 1, (size_t)(p - start), f); fclose(f); }
#endif
    return (Op)start;
}
static Op ir_code_of(Version *v) {
    if (!ir_blocks(v)) return NULL;
    for (u32 i = 0; i < m.nb; i++) m.b[i]->label = ir_label();
    if ((size_t)m.nb * (size_t)(m.nv + 1) > 20000000) { ir_fail("too many values for so much code"); return NULL; }
    m.dist = ir_room((size_t)(m.nv + 1) * 2);
    for (u32 i = 0; i < m.nb; i++) m.b[i]->next = memset(ir_room((size_t)(m.nv + 1) * 2), 255, (size_t)(m.nv + 1) * 2);
    for (bool more = true; more; ) { more = false; for (u32 i = m.nb; i--; ) more |= ir_lives(m.b[i], false); }
    for (u32 i = m.nb; i--; ) ir_lives(m.b[i], true);
    m.b[0]->st = ir_room(sizeof(Places));
    for (Blk *b; g.ok && (b = ir_then()); ) ir_emit(b);
    for (u32 i = 0; i < m.nc && g.ok; i++) {
        Cold c = m.c[i];
        m.s = c.st; m.npin = 0;
        ir_here(c.label);
        if (c.fix >= 0) { // the sum did not fit: back to what it was
            if (c.by >= 0) ir_out(c.k ? U_ADD : U_SUB, c.reg, c.by, 0); else ir_out(U_ADDK, c.reg, 0, -c.k);
            m.s.at[c.reg] = c.fix;
        }
        if (c.at) ir_exit(c.at); else ir_cross(c.e);
    }
    Op made = g.ok ? ir_install() : NULL;
    return made;
}
#ifdef PH_IRDEBUG
static void ir_say(int v) {
    static const char *const n[] = {"k", "th", "r", "phi", "out",
#define X(n) #n,
        IR_PURE(X)
#undef X
    };
    Nod *x = g.n + v;
    if (x->op == IR_K) { if (x->k > 1 << 24 || x->k < -(1 << 24)) printf("0x%llx", (long long)x->k); else printf("%lld", (long long)x->k); }
    else if (x->op == IR_VM || x->op == IR_R) printf("%s", n[x->op]);
    else if (x->op == IR_PHI || x->op == IR_OUT) printf("%s%d%s", n[x->op], v, x->real ? "f" : "");
    else { printf("%s(", n[x->op]); ir_say(x->a); if (x->b) { printf(","); ir_say(x->b); } printf(")"); }
}
static void ir_show(void) {
    static const char *const n[] = {"load", "store", "guard", "call", "br", "jmp", "leave", "exit", "dyn", "end"};
    for (u32 i = 0; i < g.ns; i++) {
        Spot *s = g.s[i];
        if (!s->live) continue;
        printf("%u%s %s.%u [", s->id, s->head ? " HEAD" : "", op_names[s->at->w->fn->code[s->at->ins].op], s->bi);
        for (u32 j = 0; j < s->at->np; j++) printf(" %u", s->at->path[j]);
        printf(" ]");
        for (u32 j = 0; j < s->nphi; j++) { printf(" phi%d=%d+%d.%d(", s->phi[j].node, s->phi[j].base, s->phi[j].off, s->phi[j].size); for (u32 q = 0; q < s->nin; q++) { ir_say(ir_phi_arg(s->in[q], s->phi + j)); printf(" "); } printf(")"); }
        puts("");
        for (u32 j = 0; j < s->neff; j++) {
            Eff *e = s->eff + j;
            printf("      %s", n[e->op]);
            if (e->size) printf("%d", e->size);
            if (e->op == E_LOAD) { printf(" %d = ", e->out); ir_say(e->a); printf(" + %d c%d", e->off, e->cls); }
            if (e->op == E_STORE) { printf(" "); ir_say(e->a); printf(" + %d = ", e->off); ir_say(e->b); }
            if (e->op == E_GUARD || e->op == E_BR) { printf(e->want ? " " : " !"); ir_say(e->a); }
            if (e->op == E_CALL) { printf(" %d = %s(", e->out, e->in->fn); for (u32 q = 0; q < e->in->n; q++) { if (q) printf(", "); ir_say(e->args[q]); } printf(")"); }
            puts("");
        }
        printf("      ->"); for (int j = 0; j < 2; j++) if (s->out[j].to) {
            printf(" %u", s->out[j].to->id);
            for (u32 q = 0; q < s->out[j].st->nm; q++) if (ir_owed(s->out + j, q)) { const Fact *f = s->out[j].st->m + q; printf(" {"); ir_say(f->base); printf("+%d.%d=", f->off, f->size); ir_say(f->val); printf("}"); }
        }
        puts("");
    }
}
#endif

#ifdef PH_IRDEBUG
static void ir_print(u32 op) {
    static const char *const n[] = {"k", "th", "r", "phi", "out",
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
