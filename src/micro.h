// micro.h: the machine code of the optimizer. One stencil for each operation and each choice of registers: clang does the encoding, for any
// CPU. A and C are the registers, K a number filled in when it is copied. AWAY goes to the other way out: a test that fails, a result that does
// not fit (A has it all the same). Lists, by what the two registers are: II integers, FF doubles, FI and IF one of each, AK one and a number,
// TK one and a small number, NO none.
#define MICRO(II, FF, FI, IF, AK, TK, NO) \
    II(MOV, A = C) II(ADD, A = (i64)((u64)A + (u64)C)) II(SUB, A = (i64)((u64)A - (u64)C)) II(MUL, A = (i64)((u64)A * (u64)C)) II(AND, A &= C) II(OR, A |= C) II(XOR, A ^= C) \
    II(SHL, A = (i64)((u64)A << (C & 63))) II(SHR, A = (i64)((u64)A >> (C & 63))) II(SAR, A >>= C & 63) \
    II(SDIV, A /= C) II(SREM, A %= C) II(UDIV, A = (i64)((u64)A / (u64)C)) II(UREM, A = (i64)((u64)A % (u64)C)) \
    II(EQ, A = A == C) II(LT, A = A < C) II(ULT, A = (u64)A < (u64)C) II(LEA, A = C + K) II(LOW, A = (i64)(u32)C) \
    II(OVA, if (UNLIKELY(__builtin_add_overflow(A, C, &A))) AWAY) II(OVS, if (UNLIKELY(__builtin_sub_overflow(A, C, &A))) AWAY) II(OVM, if (UNLIKELY(__builtin_mul_overflow(A, C, &A))) AWAY) \
    II(IFEQ, UNLESS(SAME(A, C))) II(IFLT, UNLESS(A < C)) II(IFULT, UNLESS((u64)A < (u64)C)) \
    II(L1, A = *(u8 *)(C + K)) II(L2, A = *(u16 *)(C + K)) II(L4, A = *(u32 *)(C + K)) II(L8, A = *(i64 *)(C + K)) \
    II(S1, *(u8 *)(C + K) = (u8)A) II(S2, *(u16 *)(C + K) = (u16)A) II(S4, *(u32 *)(C + K) = (u32)A) II(S8, *(i64 *)(C + K) = A) \
    II(DYN, Ins *pc = (Ins *)A; ONWARD(pc->fn, C, pc)) \
    FF(FMOV, A = C) FF(FADD, A += C) FF(FSUB, A -= C) FF(FMUL, A *= C) FF(FDIV, A /= C) FF(FNEG, A = -C) FF(FABS, A = __builtin_fabs(C)) FF(FROUND, A = (float)C) FF(FSGL, A = single(C)) \
    FF(FEQ, A = A == C) FF(FLT, A = A < C) FF(FLE, A = A <= C) FF(IFFEQ, UNLESS(A == C)) FF(IFFLT, UNLESS(A < C)) FF(IFFLE, UNLESS(A <= C)) \
    FI(I2D, CONVERT) FI(U2D, A = (double)(u64)C) FI(DBL, __builtin_memcpy(&A, &C, 8)) \
    FI(LD, A = *(double *)(C + K)) FI(LF, A = *(float *)(C + K)) FI(SD, *(double *)(C + K) = A) FI(SF, *(float *)(C + K) = (float)A) \
    IF(D2I, C = (i64)A) IF(INT, __builtin_memcpy(&C, &A, 8)) \
    AK(SET, A = K) AK(SETX, WIDE) AK(ADDK, A += K) AK(ANDK, A &= K) AK(ORK, A |= K) AK(XORK, A ^= K) AK(MULK, A *= K) \
    AK(SHLK, SHIFT(shlq, (i64)((u64)A << K))) AK(SHRK, SHIFT(shrq, (i64)((u64)A >> K))) AK(SARK, SHIFT(sarq, A >> K)) AK(OVAK, if (UNLIKELY(__builtin_add_overflow(A, K, &A))) AWAY) \
    AK(COUNTK, rc_add((u32 *)A, (u32)K)) AK(IFEQK, UNLESS(SAME(A, K))) AK(IFLTK, UNLESS(A < K)) AK(IFULTK, UNLESS((u64)A < (u64)K)) \
    TK(IFTAG, UNLESS(*(u32 *)(C + K) == T)) TK(S4T, *(u32 *)(C + K) = T) \
    NO(JMP, ) NO(CALL1, CALLED(u8)) NO(CALL4, CALLED(u32)) NO(CALL8, CALLED(i64)) NO(C_INT, DIRECT_INT(0)) NO(C_F64, DIRECT_REAL(double, 0)) NO(C_F32, DIRECT_REAL(float, 0)) \
    NO(C_INT_MORE, DIRECT_INT(1)) NO(C_F64_MORE, DIRECT_REAL(double, 1)) NO(C_F32_MORE, DIRECT_REAL(float, 1)) \
    NO(LEFT, ONWARD(ir_left_, r, i0)) NO(END, return 0)
#ifdef PH_STENCIL
typedef __UINT32_TYPE__ __attribute__((unused)) unused_;
#undef REGS
#undef TO
#undef GO
#undef II
#undef FF
#undef CALLED
#undef K
#define REGS i64 i0, i64 i1, i64 i2, i64 i3, i64 i4, i64 i5, i64 i6_, i64 i7, i64 i8, double f0, double f1, double f2, double f3, double f4, double f5, double f6, double f7
#undef i6
CC int NEXT_(Th *, Value *, REGS) __asm__("NEXT");
CC int AWAY_(Th *, Value *, REGS) __asm__("LEAVE");
CC int ir_left_(Th *, Value *, REGS) __asm__("ir_left");
API i64 FN(i64, i64, i64, i64, i64, i64);
#define i6 i6_
#define i9 ((i64)r)
#define i10 ((i64)th)
#define TO(way) TAIL way(th, r, i0, i1, i2, i3, i4, i5, i6, i7, i8, f0, f1, f2, f3, f4, f5, f6, f7)
#define AWAY TO(AWAY_)
typedef CC int (*Wide)(Th *, Value *, REGS);
#define ONWARD(fn, r, pc) TAIL ((Wide)(fn))(th, (Value *)(r), (i64)(pc), i1, i2, i3, i4, i5, i6, i7, i8, f0, f1, f2, f3, f4, f5, f6, f7) // to an operation, whose third argument is i0
#define UNLESS(x) if (UNLIKELY(!(x))) AWAY
#define SAME(x, y) ({ i64 x_ = x; __asm__("" : "+r"(x_)); x_ == y; }) // or clang would copy one to the other where they are equal
#define K ((i64)HC)
#if defined __x86_64__
#define CONVERT __asm__("xorps %0, %0\n\tcvtsi2sdq %1, %0" : "=x"(A) : "r"(C)) // or it would wait for the last value of the register, a whole turn of the loop
#define WIDE __asm__("movabsq %1, %0" : "=r"(A) : "i"(HC))
#define SHIFT(name, ...) __asm__(#name " %1, %0" : "+r"(A) : "i"(HC)) // clang would put the number in a register
#else
#define CONVERT A = (double)C
#define WIDE A = K
#define SHIFT(name, ...) A = __VA_ARGS__
#endif
#define CALLED(type) i64 v = (i64)(type)FN(i2, i3, i4, i5, i6, i7), u; double w; TAIL NEXT_(th, r, i0, i1, v, u, u, u, u, u, u, w, w, w, w, w, w, w, w) // the first two are kept
#define TO_C(R, more) Regs *q = &th->regs; void *at = (void *)i8; R v = C_CALL(R, more, i2, i3, i4, i5, i6, i7, f0, f1, f2, f3, f4, f5, f6, f7)
#define DIRECT_INT(more) TO_C(i64, more); i64 u; double w; TAIL NEXT_(th, r, i0, i1, v, u, u, u, u, u, u, w, w, w, w, w, w, w, w)
#define DIRECT_REAL(R, more) TO_C(R, more); i64 u; double w; TAIL NEXT_(th, r, i0, i1, u, u, u, u, u, u, u, (double)v, w, w, w, w, w, w, w)
#define A (*a_)
#define U_(n, ...) U__(n, __VA_ARGS__)
#define U__(n, ...) CC int u_##n(Th *th, Value *r, REGS) { __VA_ARGS__; TO(NEXT_); }
#define T9(F, a, ...) F(a, 0, __VA_ARGS__) F(a, 1, __VA_ARGS__) F(a, 2, __VA_ARGS__) F(a, 3, __VA_ARGS__) F(a, 4, __VA_ARGS__) F(a, 5, __VA_ARGS__) F(a, 6, __VA_ARGS__) F(a, 7, __VA_ARGS__) F(a, 8, __VA_ARGS__)
#define T11(F, a, ...) T9(F, a, __VA_ARGS__) F(a, 9, __VA_ARGS__) F(a, 10, __VA_ARGS__)
#define T8(F, a, ...) F(a, 0, __VA_ARGS__) F(a, 1, __VA_ARGS__) F(a, 2, __VA_ARGS__) F(a, 3, __VA_ARGS__) F(a, 4, __VA_ARGS__) F(a, 5, __VA_ARGS__) F(a, 6, __VA_ARGS__) F(a, 7, __VA_ARGS__)
#define ROWS8(R, ...) R(0, __VA_ARGS__) R(1, __VA_ARGS__) R(2, __VA_ARGS__) R(3, __VA_ARGS__) R(4, __VA_ARGS__) R(5, __VA_ARGS__) R(6, __VA_ARGS__) R(7, __VA_ARGS__)
#define ROWS9(R, ...) ROWS8(R, __VA_ARGS__) R(8, __VA_ARGS__)
#define II1(a, c, ...) U_(__COUNTER__, i64 *a_ = &i##a, C = i##c; __VA_ARGS__)
#define II_ROW(a, ...) T11(II1, a, __VA_ARGS__)
#define FF1(a, c, ...) U_(__COUNTER__, double *a_ = &f##a, C = f##c; __VA_ARGS__)
#define FF_ROW(a, ...) T8(FF1, a, __VA_ARGS__)
#define FI1(a, c, ...) U_(__COUNTER__, double *a_ = &f##a; i64 C = i##c; __VA_ARGS__)
#define FI_ROW(a, ...) T11(FI1, a, __VA_ARGS__)
#define IF1(a, c, ...) U_(__COUNTER__, double *a_ = &f##a; i64 C; __VA_ARGS__; i##c = C)
#define IF_ROW(a, ...) T9(IF1, a, __VA_ARGS__)
#define AK_ROW(a, ...) U_(__COUNTER__, i64 *a_ = &i##a; __VA_ARGS__)
#define TK_ROW(t, ...) T11(TK1, t, __VA_ARGS__)
#define TK1(t, c, ...) U_(__COUNTER__, enum { T = t }; i64 C = i##c; __VA_ARGS__)
#define ROWS16(R, ...) ROWS8(R, __VA_ARGS__) R(8, __VA_ARGS__) R(9, __VA_ARGS__) R(10, __VA_ARGS__) R(11, __VA_ARGS__) R(12, __VA_ARGS__) R(13, __VA_ARGS__) R(14, __VA_ARGS__) R(15, __VA_ARGS__)
#define II(n, ...) ROWS9(II_ROW, __VA_ARGS__)
#define FF(n, ...) ROWS8(FF_ROW, __VA_ARGS__)
#define FI(n, ...) ROWS8(FI_ROW, __VA_ARGS__)
#define IF(n, ...) ROWS8(IF_ROW, __VA_ARGS__)
#define AK(n, ...) ROWS9(AK_ROW, __VA_ARGS__)
#define TK(n, ...) ROWS16(TK_ROW, __VA_ARGS__)
#define NO(n, ...) U_(__COUNTER__, __VA_ARGS__)
_Static_assert(__COUNTER__ == 0, "the first one is 1");
MICRO(II, FF, FI, IF, AK, TK, NO)
#undef A
#undef K
#else
#define X(n, ...) U_##n,
enum { MICRO(X, X, X, X, X, X, X) U_COUNT };
#undef X
#define II(n, ...) {9, 11},
#define FF(n, ...) {8, 8},
#define FI(n, ...) {8, 11},
#define IF(n, ...) {8, 9},
#define AK(n, ...) {9, 1},
#define TK(n, ...) {16, 11},
#define NO(n, ...) {1, 1},
static const struct { u8 rows, cols; } micro_size[] = {MICRO(II, FF, FI, IF, AK, TK, NO)};
#undef II
#undef FF
#undef FI
#undef IF
#undef AK
#undef TK
#undef NO
#endif
