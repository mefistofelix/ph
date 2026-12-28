# ph: implementation stack

**Confirmed: C, compiled with `zig cc`.** Requirements and design are in [DESIGN.md](DESIGN.md).

## Where the engine stands

Windows x64, i7-11800H, 28 December 2026. LuaJIT is HEAD, commit `b82d612` of 28 November 2026. Programs in `bench/`, the same ones
written in Lua. **Every program runs 10 times in the same process, for both engines; times are the mean of the 10, compilation included.** The JIT
was measured twice, and these are the means.
Ratios are over LuaJIT, less than 1 is faster: its interpreter (`-joff`) for the interpreter, its JIT for all the others.

| geometric mean | programs | JIT | JIT, first run | AOT, `--run` | AOT | interpreter |
|---|---:|---:|---:|---:|---:|---:|
| the language | 40 | 0.94 | 1.08 | 0.73 | 1.35 | 1.05 |
| calls to C | 8 | 1.16 | 1.44 | 1.09 | 3.92 | 0.58 |
| all | 48 | 0.97 | 1.13 | 0.78 | 1.61 | 0.95 |

The first run costs about 1 ms more than the others, in both engines. Repeating everything moves a mean by 0.03 and a single
small program by up to 40%.

| | LuaJIT, ms | ph JIT, ms | JIT | first run | AOT, `--run` | AOT | interpreter |
|---|---:|---:|---:|---:|---:|---:|---:|
| array.strings | 3.09 | 8.70 | 2.81 | 3.27 | 2.20 | 6.16 | 2.15 |
| array.matrix | 5.76 | 15.28 | 2.65 | 3.14 | 1.77 | 4.75 | 1.58 |
| array.sieve | 24.04 | 59.80 | 2.49 | 2.34 | 2.18 | 2.78 | 0.89 |
| mix.text | 10.50 | 25.44 | 2.42 | 2.57 | 2.24 | 2.22 | 0.53 |
| mix.sieve | 23.84 | 56.03 | 2.35 | 2.71 | 2.11 | 2.49 | 0.89 |
| types.writer | 1.85 | 3.65 | 1.97 | 2.27 | 0.67 | 9.61 | 1.31 |
| ffi.many | 3.46 | 6.74 | 1.95 | 2.79 | 1.84 | 21.46 | 0.41 |
| array.both_keys | 18.26 | 33.62 | 1.84 | 1.58 | 1.44 | 1.41 | 1.14 |
| branch.largest | 5.25 | 8.72 | 1.66 | 1.51 | 1.09 | 1.68 | 1.19 |
| mix.hash | 21.67 | 33.33 | 1.54 | 1.27 | 1.47 | 1.64 | 0.77 |
| array.write | 2.91 | 4.14 | 1.43 | 1.56 | 1.17 | 1.98 | 1.82 |
| array.append | 14.43 | 20.32 | 1.41 | 1.40 | 1.24 | 0.96 | 0.31 |
| ffi.struct_ref | 2.05 | 2.86 | 1.39 | 1.90 | 0.99 | 13.48 | 0.48 |
| ffi.string_out | 18.40 | 24.45 | 1.33 | 1.76 | 1.62 | 1.72 | 0.58 |
| ffi.int | 2.83 | 3.71 | 1.31 | 1.76 | 1.14 | 12.93 | 0.45 |
| array.small_sieve | 15.83 | 19.54 | 1.23 | 1.84 | 1.09 | 0.90 | 0.46 |
| types.method | 1.80 | 2.17 | 1.21 | 2.07 | 1.31 | 14.38 | 1.19 |
| ffi.handle | 2.71 | 3.27 | 1.21 | 1.24 | 0.99 | 12.83 | 0.41 |
| arith.mandel | 3.01 | 3.62 | 1.20 | 1.98 | 0.95 | 1.05 | 1.34 |
| array.sparse | 1.52 | 1.82 | 1.20 | 1.38 | 1.15 | 1.30 | 0.69 |
| strings.choose | 16.94 | 17.46 | 1.03 | 1.12 | 0.58 | 2.32 | 1.13 |
| ffi.list_array | 29.76 | 30.00 | 1.01 | 1.07 | 1.09 | 1.03 | 1.06 |
| array.read | 4.77 | 4.75 | 1.00 | 2.33 | 0.63 | 1.08 | 1.90 |
| types.call | 1.88 | 1.86 | 0.99 | 1.25 | 1.00 | 5.88 | 1.29 |
| types.grid_array | 4.37 | 4.24 | 0.97 | 1.33 | 0.88 | 2.32 | 1.60 |
| branch.bits | 5.21 | 5.01 | 0.96 | 0.99 | 0.70 | 0.81 | 0.50 |
| ffi.list | 10.06 | 9.44 | 0.94 | 1.30 | 1.01 | 1.09 | 0.91 |
| arith.divide | 4.95 | 4.63 | 0.94 | 1.14 | 0.96 | 1.02 | 1.92 |
| fib.fib | 14.79 | 13.75 | 0.93 | 0.90 | 0.91 | 2.05 | 0.98 |
| array.random | 32.36 | 29.43 | 0.91 | 0.83 | 0.72 | 0.70 | 0.20 |
| arith.exact | 4.98 | 4.47 | 0.90 | 1.02 | 0.85 | 0.83 | 1.80 |
| branch.insertion | 4.02 | 3.54 | 0.88 | 1.29 | 0.60 | 1.27 | 1.13 |
| array.record | 3.71 | 2.69 | 0.72 | 0.76 | 0.35 | 2.37 | 1.83 |
| array.each | 4.58 | 3.09 | 0.67 | 0.76 | 0.52 | 1.08 | 0.75 |
| branch.collatz | 14.00 | 8.86 | 0.63 | 0.80 | 0.51 | 0.55 | 0.65 |
| branch.floats | 16.63 | 10.06 | 0.61 | 0.60 | 0.53 | 0.54 | 0.91 |
| ffi.struct_value | 81.96 | 49.73 | 0.61 | 0.65 | 0.53 | 0.60 | 0.63 |
| mix.loop | 47.98 | 28.09 | 0.59 | 0.67 | 0.45 | 0.48 | 1.47 |
| arith.cube | 91.89 | 48.84 | 0.53 | 0.52 | 0.46 | 0.52 | 0.47 |
| types.fields_array | 3.84 | 1.95 | 0.51 | 0.88 | 0.44 | 2.06 | 1.63 |
| strings.same | 4.79 | 2.42 | 0.51 | 0.75 | 0.39 | 1.05 | 2.03 |
| strings.element | 4.64 | 2.37 | 0.51 | 0.55 | 0.43 | 4.35 | 1.89 |
| branch.strings | 4.52 | 2.25 | 0.50 | 0.53 | 0.26 | 0.90 | 1.85 |
| arith.square | 9.17 | 4.50 | 0.49 | 0.52 | 0.49 | 0.49 | 0.29 |
| arith.scale | 9.23 | 4.57 | 0.49 | 0.53 | 0.37 | 0.43 | 1.51 |
| branch.ints | 28.15 | 11.79 | 0.42 | 0.42 | 0.19 | 0.26 | 1.18 |
| branch.logic | 43.02 | 13.83 | 0.32 | 0.35 | 0.16 | 0.25 | 1.12 |
| branch.mixed | 26.11 | 7.08 | 0.27 | 0.23 | 0.24 | 0.27 | 1.70 |

- These are small programs. They compare engines, they do not predict applications.
- **Where it is slower**: `sieve`, `append`, `hash` move values of 16 bytes where LuaJIT moves 8; `text` builds strings. A call to C with more than
  four arguments passes the others through memory. Without `--run`, calls to C, methods and layouts on parameters with no type stay in the plain code.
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
