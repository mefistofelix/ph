# ph: implementation stack

**Confirmed: C, compiled with `zig cc`.** Requirements and design are in [DESIGN.md](DESIGN.md).

## Where the engine stands

Windows x64, i7-11800H, 28 December 2026. LuaJIT is HEAD, commit `b82d612` of 28 November 2026. Programs in `bench/`, the same ones
written in Lua. **Every program runs 10 times in the same process, for both engines; times are the mean of the 10, compilation included.**
Ratios are over LuaJIT, less than 1 is faster: its interpreter (`-joff`) for the interpreter, its JIT for all the others.

| geometric mean | programs | JIT | JIT, first run | AOT, `--run` | AOT | interpreter |
|---|---:|---:|---:|---:|---:|---:|
| the language | 40 | 0.90 | 1.00 | 0.72 | 1.42 | 1.09 |
| calls to C | 8 | 1.37 | 1.49 | 1.23 | 3.40 | 0.54 |
| all | 48 | 0.97 | 1.07 | 0.79 | 1.64 | 0.97 |

The first run costs about 1 ms more than the others, in both engines. Repeating everything moves a mean by 0.03 and a single
small program by up to 40%.

| | LuaJIT, ms | ph JIT, ms | JIT | first run | AOT, `--run` | AOT | interpreter |
|---|---:|---:|---:|---:|---:|---:|---:|
| ffi.int | 2.81 | 7.42 | 2.64 | 1.87 | 2.17 | 13.21 | 0.40 |
| mix.sieve | 19.38 | 48.20 | 2.49 | 2.35 | 1.89 | 1.85 | 0.75 |
| mix.text | 9.84 | 24.05 | 2.44 | 2.41 | 2.28 | 2.36 | 0.53 |
| array.matrix | 5.42 | 12.99 | 2.40 | 3.40 | 1.83 | 5.05 | 1.56 |
| array.append | 13.01 | 30.27 | 2.33 | 2.51 | 1.43 | 1.04 | 0.37 |
| ffi.handle | 3.28 | 7.04 | 2.15 | 2.20 | 1.35 | 9.41 | 0.36 |
| array.write | 2.23 | 4.71 | 2.11 | 2.04 | 1.17 | 1.98 | 2.26 |
| array.sieve | 21.25 | 43.51 | 2.05 | 2.35 | 1.99 | 2.26 | 0.77 |
| types.writer | 1.87 | 3.59 | 1.92 | 2.18 | 1.54 | 16.40 | 1.29 |
| ffi.many | 4.30 | 7.82 | 1.82 | 3.25 | 2.02 | 14.74 | 0.33 |
| branch.largest | 4.57 | 7.83 | 1.71 | 1.82 | 0.83 | 1.62 | 1.29 |
| array.strings | 4.04 | 6.74 | 1.67 | 2.05 | 1.80 | 6.92 | 2.47 |
| types.grid_array | 4.46 | 7.38 | 1.65 | 2.10 | 1.32 | 3.71 | 1.74 |
| mix.hash | 19.41 | 30.45 | 1.57 | 1.50 | 1.35 | 1.64 | 0.75 |
| ffi.string_out | 17.61 | 25.24 | 1.43 | 1.30 | 1.31 | 1.44 | 0.61 |
| arith.mandel | 2.70 | 3.55 | 1.32 | 2.12 | 0.94 | 1.31 | 1.56 |
| array.both_keys | 16.05 | 19.43 | 1.21 | 1.12 | 1.38 | 1.32 | 1.28 |
| ffi.struct_ref | 3.02 | 3.64 | 1.21 | 2.03 | 1.17 | 11.24 | 0.41 |
| ffi.list_array | 26.54 | 28.41 | 1.07 | 1.13 | 1.05 | 1.07 | 1.10 |
| arith.divide | 4.39 | 4.55 | 1.04 | 1.37 | 1.15 | 1.20 | 1.96 |
| ffi.list | 8.35 | 8.54 | 1.02 | 1.11 | 0.99 | 1.05 | 0.94 |
| array.small_sieve | 14.69 | 14.91 | 1.02 | 0.97 | 1.88 | 1.85 | 0.56 |
| branch.bits | 5.08 | 4.96 | 0.98 | 0.99 | 0.91 | 0.98 | 0.52 |
| types.call | 1.86 | 1.79 | 0.97 | 0.89 | 1.00 | 4.29 | 1.43 |
| types.method | 1.88 | 1.81 | 0.96 | 1.31 | 1.00 | 13.54 | 1.09 |
| strings.choose | 17.34 | 16.44 | 0.95 | 1.04 | 0.51 | 2.13 | 1.18 |
| fib.fib | 13.82 | 12.58 | 0.91 | 1.21 | 0.72 | 1.78 | 0.95 |
| arith.exact | 4.98 | 4.41 | 0.89 | 0.56 | 1.05 | 0.98 | 1.99 |
| branch.insertion | 3.63 | 3.21 | 0.88 | 1.12 | 0.38 | 0.81 | 1.28 |
| array.sparse | 1.17 | 1.03 | 0.88 | 1.12 | 0.70 | 0.98 | 0.86 |
| array.read | 4.75 | 4.06 | 0.86 | 0.78 | 0.61 | 1.23 | 2.46 |
| mix.loop | 35.03 | 26.45 | 0.75 | 0.79 | 0.62 | 0.75 | 1.48 |
| array.each | 4.40 | 3.04 | 0.69 | 0.76 | 0.52 | 0.82 | 0.89 |
| branch.collatz | 14.13 | 9.82 | 0.69 | 0.46 | 0.46 | 0.51 | 0.65 |
| array.random | 26.33 | 16.80 | 0.64 | 0.64 | 0.56 | 0.68 | 0.19 |
| ffi.struct_value | 76.27 | 48.00 | 0.63 | 0.56 | 0.55 | 0.53 | 0.61 |
| strings.same | 5.60 | 3.24 | 0.58 | 1.94 | 0.31 | 4.42 | 2.13 |
| branch.floats | 15.49 | 9.02 | 0.58 | 0.59 | 0.51 | 0.51 | 0.85 |
| arith.cube | 83.57 | 45.82 | 0.55 | 0.49 | 0.55 | 0.54 | 0.55 |
| arith.square | 8.75 | 4.63 | 0.53 | 0.56 | 0.51 | 0.52 | 0.31 |
| arith.scale | 8.76 | 4.55 | 0.52 | 0.52 | 0.55 | 0.50 | 2.04 |
| branch.strings | 4.37 | 2.23 | 0.51 | 0.52 | 0.24 | 0.80 | 1.68 |
| strings.element | 4.46 | 2.21 | 0.50 | 0.55 | 0.25 | 3.65 | 1.65 |
| types.fields_array | 4.01 | 1.86 | 0.46 | 0.75 | 0.52 | 2.12 | 1.48 |
| array.record | 3.59 | 1.58 | 0.44 | 0.55 | 0.30 | 1.66 | 1.57 |
| branch.ints | 26.36 | 7.93 | 0.30 | 0.34 | 0.23 | 0.31 | 1.16 |
| branch.mixed | 25.64 | 7.38 | 0.29 | 0.28 | 0.22 | 0.27 | 1.58 |
| branch.logic | 40.36 | 8.67 | 0.21 | 0.23 | 0.15 | 0.21 | 1.16 |

- These are small programs. They compare engines, they do not predict applications.
- **Where it is slower**: `sieve`, `append`, `hash` move values of 16 bytes where LuaJIT moves 8; `text` builds strings. A small call to C goes
  through one common function. Without `--run`, methods and layouts on parameters with no type stay in the plain code.
- PHP 8.6-dev without opcache, on the programs of `mix` and `fib`: 1.7 to 2.6 times the time of our interpreter.

**Records**, 1000 of them, 2 million turns (`bench/layout.ph`), in ms. LuaJIT has two ways, tables and `ffi` structs:

| | LuaJIT table | LuaJIT `ffi` | ph array, JIT | ph layout, JIT |
|---|---:|---:|---:|---:|
| particles: position += velocity, a test | 6.0 | 1.0 | 26.7 | 5.2 |
| bodies: nested structs | 8.0 | 1.0 | 31.8 | 4.5 |
| pixels: bytes | 6.0 | 4.0 | 19.7 | 5.9 |
| numbers: `double v[1000]`, 3 million | 1.0 | 1.0 | 3.2 | 3.0 |
| create: 2 million temporary records | 5.0 | 5.0 | 66.2 | 60.0 |
| keep: 300,000 records kept | 20.0 | 8.0 | 55.7 | 28.4 |

A layout is as fast as the tables of LuaJIT, except on plain numbers. Large lists of ordinary records are 3 to 4.5 times slower than its tables, and
temporary records are the widest gap: LuaJIT removes the allocation, we make it.

Two rules of PHP were dropped for clarity and speed (DESIGN.md, section 4), 5 million operations in the JIT:

| | before | now |
|---|---:|---:|
| `$i / 3`, was an int or a float depending on the values | 24 | 5 |
| `"123" == "1234"`, was a comparison of numbers | 205 | 8 |

Parsing plus code generation: about 2 µs per line. The executable is 1.7 MB: 0.6 are the IR of the operations, as text.
An empty program takes about 27 ms from bash on Windows, mostly process creation.

## Why C

| Requirement | C | Go | Graal / Truffle |
|---|---|---|---|
| Interpreter, JIT, AOT from one source | Yes, running | No guaranteed tail calls, code not usable as stencils | Interpreter and JIT yes, AOT of user programs no |
| In-place copy-on-write | Natural: count is 1 | The collector gives no counts | Like Go |
| Runtime FFI | Direct | Dearer call (6–30 ns against 1.3 ns, measured) | More layers |
| Embedding, GUI loops | The host controls everything | The runtime has its own threads and scheduler | Like Go |
| iOS / Android | Yes | Yes | Uncertain |
| Standard library | Libraries to integrate | Excellent | Large |
| Memory safety | **None**: sanitizers and fuzzing needed | Good | Good |

Go would win for a server-only language without JIT, cheap FFI and light embedding. Graal was judged from its
documentation, not measured.

## Jai, Rattle, Blood

The engine rests on three things: guaranteed tail calls (`musttail`), a calling convention that keeps VM state in
registers (`preserve_none`), and object files with relocations for the stencils. It also has to reach five systems.

| | What it offers | Why not here |
|---|---|---|
| Jai | Compile-time metaprogramming would replace our `OPS` macros | Closed beta: users could not build ph |
| Rattle | Code proved correct down to the x86 bytes | Its README: x86-64 Linux only, research preview, not maintained, not for production |
| Blood (`anomalyco/blood`) | Ownership checked at compile time, no collector | Its README: early pre-alpha, no compatibility before 1.0, Windows experimental, Android and iOS not listed |

Neither README mentions tail calls or custom calling conventions. What each would add (generated code, proofs, checked
ownership) is real, but none removes a problem we have today. An idea worth taking from Rattle is to state the invariants
and check them mechanically: the leak check at exit and the comparison of the three forms are a small version of it.

Zig as a language stays an option for new parts, since the compiler is already here; it still changes often.

## Bleeding edge

- Zig master, pinned in `build.sh`. What matters is the clang inside it. Development builds may disappear from
  ziglang.org, so the archive must be kept.
- C23 with clang extensions; only clang is supported.
- OpenSSL, libcurl and SQLite follow the latest release rather than master, for their security fixes.

## Checks

- `./test.sh aot`: every test in all three forms, compared with the expected output. A block not released is a failure.
- A UBSan build ran the full test suite and sources cut at arbitrary points, without crashes.
- AddressSanitizer, on Linux, **before the new optimizer and not repeated since**: the tests in all three forms, 240 random programs and about 700 cut sources, no errors. In
  the JIT the stencils are instrumented as well (`-Xclang -fsanitize=address -mllvm
  -asan-instrumentation-with-call-threshold=0`), so the generated machine code checks its own accesses. Zig has no ASan
  runtime: it compiles the objects, gcc links them with its own.
- Linux x86-64, Ubuntu under WSL, compiled from Windows: the tests and 275 random programs pass, interpreter and JIT. Executables and musl were
  tried only before the new optimizer; with musl the allocator makes `append` twice as slow.
- The optimizer: 1,500 random programs of 12 kinds, JIT against interpreter, and over 100 as executables, with and without `--run`.
- C headers: 180 garbled copies of a test header and of `sqlite3.h`, without crashes or hangs. SQLite, through its own
  header, runs queries. `tests/ffi.ph` also passes on Linux with AddressSanitizer.
- **Missing**: a real fuzzer.
