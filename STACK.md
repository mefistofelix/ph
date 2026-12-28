# ph: implementation stack

**Confirmed: C, compiled with `zig cc`.** Requirements and design are in [DESIGN.md](DESIGN.md).

## Where the engine stands

Windows x64, i7-11800H, 28 December 2026. LuaJIT is HEAD, commit `b82d612` of 28 November 2026. Programs in `bench/`, the same ones
written in Lua. **Every program runs 10 times in the same process, for both engines; times are the mean of the 10, compilation included.**
Ratios are over LuaJIT, less than 1 is faster: its interpreter (`-joff`) for the interpreter, its JIT for all the others.

| geometric mean | programs | JIT | JIT, first run | AOT, `--run` | AOT | interpreter |
|---|---:|---:|---:|---:|---:|---:|
| the language | 40 | 0.93 | 1.02 | 0.69 | 1.29 | 1.07 |
| calls to C | 8 | 1.54 | 1.77 | 1.35 | 3.54 | 0.52 |
| all | 48 | 1.01 | 1.12 | 0.77 | 1.53 | 0.95 |

The first run costs about 1 ms more than the others, in both engines. Repeating everything moves a mean by 0.03 and a single
small program by up to 40%.

| | LuaJIT, ms | ph JIT, ms | JIT | first run | AOT, `--run` | AOT | interpreter |
|---|---:|---:|---:|---:|---:|---:|---:|
| ffi.int | 2.74 | 9.11 | 3.32 | 2.90 | 2.15 | 12.66 | 0.38 |
| mix.sieve | 23.31 | 69.42 | 2.98 | 2.59 | 2.20 | 2.60 | 0.88 |
| array.strings | 2.68 | 7.68 | 2.86 | 3.07 | 1.72 | 8.23 | 2.29 |
| array.matrix | 5.60 | 14.92 | 2.66 | 3.35 | 1.91 | 4.65 | 1.54 |
| ffi.handle | 3.27 | 8.46 | 2.59 | 2.70 | 1.35 | 9.25 | 0.33 |
| ffi.many | 3.46 | 8.15 | 2.35 | 4.66 | 2.17 | 16.05 | 0.33 |
| array.sieve | 24.38 | 54.30 | 2.23 | 2.59 | 1.82 | 1.99 | 0.86 |
| branch.largest | 4.64 | 9.93 | 2.14 | 1.82 | 0.83 | 1.76 | 1.28 |
| mix.text | 11.63 | 24.79 | 2.13 | 2.03 | 2.23 | 2.38 | 0.48 |
| ffi.struct_ref | 2.02 | 4.27 | 2.12 | 2.35 | 1.60 | 10.95 | 0.35 |
| types.writer | 1.79 | 3.62 | 2.02 | 2.33 | 1.00 | 12.98 | 1.21 |
| array.write | 2.36 | 4.60 | 1.95 | 1.85 | 1.17 | 1.96 | 1.75 |
| ffi.string_out | 17.69 | 27.94 | 1.58 | 1.63 | 1.77 | 1.62 | 0.62 |
| mix.hash | 20.11 | 30.28 | 1.51 | 1.49 | 1.42 | 1.62 | 0.72 |
| array.append | 16.46 | 23.16 | 1.41 | 2.35 | 1.03 | 0.81 | 0.34 |
| arith.mandel | 2.75 | 3.77 | 1.37 | 2.72 | 0.85 | 0.84 | 1.23 |
| arith.divide | 4.42 | 5.42 | 1.23 | 1.18 | 0.97 | 1.03 | 1.89 |
| branch.bits | 5.14 | 5.99 | 1.17 | 1.02 | 0.85 | 0.97 | 0.53 |
| array.both_keys | 20.20 | 23.00 | 1.14 | 0.95 | 1.22 | 1.31 | 1.22 |
| ffi.list | 9.18 | 9.93 | 1.08 | 1.10 | 1.01 | 1.05 | 0.95 |
| arith.exact | 4.52 | 4.61 | 1.02 | 1.04 | 1.03 | 0.95 | 1.82 |
| types.call | 1.84 | 1.84 | 1.00 | 1.04 | 1.15 | 3.36 | 1.64 |
| types.grid_array | 4.40 | 4.29 | 0.98 | 1.28 | 0.85 | 2.12 | 1.61 |
| array.small_sieve | 15.33 | 14.50 | 0.95 | 0.76 | 0.85 | 1.01 | 0.51 |
| array.read | 4.50 | 4.22 | 0.94 | 1.42 | 0.55 | 0.99 | 1.68 |
| array.sparse | 1.22 | 1.14 | 0.94 | 1.41 | 0.84 | 0.93 | 0.84 |
| strings.choose | 19.24 | 17.64 | 0.92 | 0.63 | 0.53 | 2.35 | 1.11 |
| array.each | 4.47 | 4.04 | 0.90 | 1.23 | 0.53 | 0.82 | 0.81 |
| types.method | 2.09 | 1.85 | 0.89 | 0.73 | 1.01 | 11.35 | 1.21 |
| branch.insertion | 3.66 | 3.16 | 0.87 | 1.14 | 0.48 | 1.23 | 1.33 |
| fib.fib | 15.29 | 13.31 | 0.87 | 1.09 | 0.79 | 1.69 | 1.03 |
| ffi.list_array | 41.98 | 31.96 | 0.76 | 0.87 | 1.13 | 1.13 | 0.96 |
| branch.collatz | 13.42 | 10.11 | 0.75 | 0.76 | 0.53 | 0.49 | 0.66 |
| strings.same | 4.50 | 3.08 | 0.69 | 1.16 | 0.26 | 0.89 | 2.58 |
| mix.loop | 50.91 | 31.85 | 0.63 | 0.55 | 0.40 | 0.48 | 1.47 |
| branch.strings | 4.45 | 2.58 | 0.58 | 0.75 | 0.26 | 0.94 | 1.61 |
| arith.cube | 86.53 | 49.81 | 0.58 | 0.66 | 0.48 | 0.54 | 0.50 |
| strings.element | 4.58 | 2.60 | 0.57 | 0.56 | 0.32 | 3.53 | 1.79 |
| branch.floats | 16.09 | 9.11 | 0.57 | 0.58 | 0.55 | 0.77 | 0.88 |
| array.random | 37.29 | 20.81 | 0.56 | 0.66 | 0.75 | 0.68 | 0.24 |
| ffi.struct_value | 83.26 | 46.62 | 0.56 | 0.71 | 0.54 | 0.62 | 0.66 |
| arith.scale | 8.91 | 4.69 | 0.53 | 0.51 | 0.47 | 0.47 | 1.62 |
| types.fields_array | 3.55 | 1.88 | 0.53 | 0.80 | 0.39 | 1.62 | 1.73 |
| arith.square | 8.93 | 4.54 | 0.51 | 0.53 | 0.47 | 0.48 | 0.29 |
| array.record | 3.61 | 1.62 | 0.45 | 0.54 | 0.33 | 2.06 | 1.56 |
| branch.ints | 25.36 | 8.74 | 0.34 | 0.35 | 0.18 | 0.33 | 1.19 |
| branch.mixed | 28.78 | 8.62 | 0.30 | 0.27 | 0.22 | 0.28 | 1.52 |
| branch.logic | 43.66 | 10.25 | 0.23 | 0.23 | 0.18 | 0.24 | 1.12 |

- These are small programs. They compare engines, they do not predict applications.
- **Where it is slower**: `sieve`, `append`, `hash` move values of 16 bytes where LuaJIT moves 8; `text` builds strings. A small call to C goes
  through one common function. Without `--run`, methods and layouts on parameters with no type stay in the plain code.
- PHP 8.6-dev without opcache, on the programs of `mix` and `fib`: 1.7 to 2.6 times the time of our interpreter.

**Records**, 1000 of them, 2 million turns (`bench/layout.ph`), in ms, mean of 10 as above. LuaJIT has two ways, tables and `ffi` structs; so has
ph, arrays and layouts:

| | LuaJIT table | ph array, JIT | AOT, `--run` | LuaJIT `ffi` | ph layout, JIT | AOT, `--run` |
|---|---:|---:|---:|---:|---:|---:|
| particles: position += velocity, a test | 7.2 | 7.4 | 5.9 | 1.8 | 3.0 | 1.9 |
| bodies: records in records | 9.4 | 9.8 | 8.2 | 1.8 | 2.8 | 1.8 |
| pixels: small integers, bytes in a layout | 8.2 | 6.9 | 5.0 | 5.6 | 4.2 | 2.3 |
| numbers: a list, `double v[1000]`, 3 million | 1.6 | 2.4 | 1.6 | 1.4 | 2.4 | 1.0 |
| create: 2 million temporary records | 5.4 | 1.8 | 1.2 | 5.4 | 3.2 | 2.7 |
| keep: 300,000 records kept | 34.3 | 13.0 | 12.2 | 11.3 | 16.0 | 14.9 |

Two rules of PHP were dropped for clarity and speed (DESIGN.md, section 4), 5 million operations in the JIT:

| | before | now |
|---|---:|---:|
| `$i / 3`, was an int or a float depending on the values | 24 | 5 |
| `"123" == "1234"`, was a comparison of numbers | 205 | 8 |

Parsing plus code generation: about 2 µs per line. The executable is 1.8 MB: 0.6 are the IR of the operations, as text.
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
- Linux x86-64, Ubuntu under WSL, compiled from Windows: the tests and about 300 random programs pass, interpreter and JIT. Executables and musl were
  tried only before the new optimizer; with musl the allocator makes `append` twice as slow.
- The optimizer: over 7,000 random programs of 14 kinds, JIT against interpreter, and about 200 as executables, with and without `--run`.
- C headers: 180 garbled copies of a test header and of `sqlite3.h`, without crashes or hangs. SQLite, through its own
  header, runs queries. `tests/ffi.ph` also passes on Linux with AddressSanitizer.
- **Missing**: a real fuzzer.
