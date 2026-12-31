# ph: implementation stack

**Confirmed: C, compiled with `zig cc`.** Requirements and design are in [DESIGN.md](DESIGN.md).

## Where the engine stands

Windows x64, i7-11800H, 28 December 2026. LuaJIT is HEAD, commit `b82d612` of 28 November 2026. Programs in `bench/`, the same ones
written in Lua. **Every program runs 10 times in the same process, for both engines; times are the mean of the 10, compilation included.** The JIT
was measured twice, and these are the means.
Ratios are over LuaJIT, less than 1 is faster: its interpreter (`-joff`) for the interpreter, its JIT for all the others.

| geometric mean | programs | JIT | JIT, first run | AOT, `--run` | AOT | interpreter |
|---|---:|---:|---:|---:|---:|---:|
| the language | 40 | 0.90 | 1.03 | 0.72 | 0.87 | 1.05 |
| calls to C | 8 | 1.13 | 1.18 | 1.02 | 1.08 | 0.58 |
| all | 48 | 0.94 | 1.06 | 0.77 | 0.90 | 0.95 |

The first run costs about 1 ms more than the others, in both engines. Repeating everything moves a mean by 0.03 and a single
small program by up to 40%.

| | LuaJIT, ms | ph JIT, ms | JIT | first run | AOT, `--run` | AOT | interpreter |
|---|---:|---:|---:|---:|---:|---:|---:|
| mix.text | 10.26 | 28.93 | 2.82 | 2.46 | 2.33 | 2.14 | 0.52 |
| array.strings | 3.02 | 7.50 | 2.48 | 1.97 | 1.86 | 8.41 | 2.37 |
| mix.sieve | 23.07 | 56.91 | 2.47 | 2.48 | 2.10 | 3.24 | 0.89 |
| array.sieve | 27.53 | 58.05 | 2.11 | 2.39 | 2.12 | 2.94 | 0.90 |
| types.writer | 1.86 | 3.88 | 2.08 | 2.53 | 0.78 | 0.80 | 1.28 |
| array.matrix | 7.28 | 14.50 | 1.99 | 3.80 | 1.45 | 1.31 | 1.69 |
| branch.largest | 4.61 | 8.57 | 1.86 | 1.83 | 0.86 | 1.00 | 1.24 |
| array.write | 2.54 | 4.09 | 1.61 | 1.59 | 1.17 | 1.17 | 1.58 |
| ffi.many | 3.95 | 6.36 | 1.61 | 1.62 | 1.03 | 1.04 | 0.44 |
| mix.hash | 21.55 | 33.27 | 1.54 | 1.24 | 1.55 | 2.18 | 0.79 |
| array.append | 14.93 | 22.70 | 1.52 | 1.45 | 1.16 | 1.20 | 0.34 |
| ffi.int | 2.70 | 3.80 | 1.41 | 1.60 | 1.41 | 1.47 | 0.45 |
| types.call | 1.79 | 2.37 | 1.33 | 1.30 | 1.35 | 1.01 | 1.46 |
| ffi.string_out | 17.94 | 23.25 | 1.30 | 1.43 | 1.23 | 1.21 | 0.49 |
| ffi.handle | 2.86 | 3.59 | 1.26 | 1.01 | 1.08 | 1.47 | 0.39 |
| array.both_keys | 20.81 | 25.52 | 1.23 | 1.19 | 1.22 | 1.27 | 1.22 |
| arith.mandel | 2.99 | 3.63 | 1.21 | 1.93 | 0.92 | 0.95 | 1.46 |
| array.sparse | 1.23 | 1.46 | 1.19 | 1.42 | 1.07 | 0.63 | 0.66 |
| ffi.struct_ref | 2.02 | 2.33 | 1.15 | 1.32 | 0.98 | 1.00 | 0.48 |
| branch.bits | 5.21 | 5.62 | 1.08 | 1.57 | 0.82 | 0.79 | 0.56 |
| ffi.list | 8.66 | 9.14 | 1.05 | 1.39 | 1.03 | 1.05 | 1.00 |
| ffi.list_array | 29.09 | 30.61 | 1.05 | 0.82 | 1.04 | 1.08 | 1.10 |
| types.method | 1.81 | 1.89 | 1.04 | 1.49 | 1.30 | 1.00 | 1.12 |
| arith.divide | 4.58 | 4.74 | 1.03 | 1.43 | 1.01 | 1.01 | 1.75 |
| strings.choose | 17.88 | 17.62 | 0.99 | 1.29 | 0.48 | 1.84 | 1.14 |
| array.read | 5.14 | 5.03 | 0.98 | 1.41 | 0.77 | 0.67 | 1.91 |
| arith.exact | 5.05 | 4.75 | 0.94 | 1.04 | 1.23 | 1.02 | 1.57 |
| array.each | 4.71 | 4.36 | 0.93 | 1.17 | 0.53 | 0.70 | 0.76 |
| fib.fib | 14.25 | 13.11 | 0.92 | 1.02 | 0.82 | 0.89 | 0.99 |
| array.small_sieve | 15.74 | 14.02 | 0.89 | 1.01 | 1.18 | 2.82 | 0.56 |
| types.grid_array | 4.96 | 4.28 | 0.86 | 1.05 | 0.96 | 0.89 | 1.84 |
| branch.insertion | 3.71 | 3.20 | 0.86 | 1.15 | 0.49 | 0.55 | 1.09 |
| branch.collatz | 13.63 | 10.22 | 0.75 | 0.74 | 0.54 | 0.67 | 0.65 |
| array.random | 31.52 | 21.68 | 0.69 | 0.99 | 0.93 | 0.74 | 0.21 |
| mix.loop | 45.41 | 28.09 | 0.62 | 0.63 | 0.47 | 0.44 | 1.49 |
| branch.floats | 16.88 | 10.25 | 0.61 | 0.59 | 0.55 | 0.55 | 0.82 |
| ffi.struct_value | 83.05 | 46.59 | 0.56 | 0.65 | 0.57 | 0.60 | 0.61 |
| arith.cube | 85.44 | 47.24 | 0.55 | 0.52 | 0.47 | 0.52 | 0.47 |
| strings.same | 4.97 | 2.65 | 0.53 | 0.89 | 0.24 | 0.66 | 2.12 |
| arith.scale | 9.56 | 4.93 | 0.52 | 0.41 | 0.50 | 0.65 | 1.87 |
| strings.element | 4.56 | 2.26 | 0.50 | 0.55 | 0.33 | 0.47 | 1.59 |
| branch.strings | 4.72 | 2.28 | 0.48 | 0.48 | 0.24 | 0.67 | 1.68 |
| arith.square | 9.28 | 4.48 | 0.48 | 0.51 | 0.45 | 0.46 | 0.28 |
| types.fields_array | 4.10 | 1.90 | 0.46 | 0.84 | 0.50 | 0.50 | 1.54 |
| array.record | 3.91 | 1.58 | 0.40 | 0.54 | 0.33 | 0.55 | 1.59 |
| branch.ints | 29.34 | 9.41 | 0.32 | 0.36 | 0.21 | 0.21 | 1.20 |
| branch.mixed | 26.85 | 7.47 | 0.28 | 0.25 | 0.21 | 0.25 | 1.49 |
| branch.logic | 40.44 | 8.94 | 0.22 | 0.23 | 0.16 | 0.18 | 1.12 |

- These are small programs. They compare engines, they do not predict applications.
- **Where it is slower**: `sieve`, `append`, `hash` move values of 16 bytes where LuaJIT moves 8; `text` builds strings. A call to C with more than
  four arguments passes the others through memory. Without `--run`, reading and writing arrays with
  string keys that change (`array.strings`), and a choice between strings, are 2 to 4 times slower than with it.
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

Parsing plus code generation: about 2 µs per line. Of the executable, the language is 1.8 MB, and 0.6 of these are the IR of the operations, as text: the rest is libraries.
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
| Blood (`anomalyco/blood`) | Ownership checked at compile time, no collector, many libraries | No guaranteed tail calls and no choice of calling convention, see below |

Blood 0.0.26, from its documentation and sources on 29 December 2026, nothing was run:

- `docs/guide/traps.md`: "No guaranteed tail calls". The request for them (issue 9628) is open. No way to choose a calling convention was found.
  Without the two there are no stencils, so no JIT from the same source: only an interpreter with a loop and a `match`.
- No shared values with copy-on-write, no mutable globals, no closures with captures that can be stored. Values with a count in memory of ours would be
  raw pointers under `std.Unsafe`, where nothing is checked.
- Tasks are threads of the system; our loop is on the main thread and wants readiness.
- `docs/targets.md`: static libraries only for Apple ARM64 and Linux, so not for Windows and Android. Windows is experimental and wants Clang and the
  Build Tools of Visual Studio.
- Early pre-alpha, no compatibility before 1.0; the ownership checker still accepts some unsafe programs.

To look at again if guaranteed tail calls and calling conventions arrive, and static libraries on Windows.

Rattle's README does not mention tail calls or custom calling conventions. What each would add (generated code, proofs, checked
ownership) is real, but none removes a problem we have today. An idea worth taking from Rattle is to state the invariants
and check them mechanically: the leak check at exit and the comparison of the three forms are a small version of it.

Zig as a language stays an option for new parts, since the compiler is already here; it still changes often.

## Bleeding edge

- The last release of zig, pinned in `Taskfile.yml`, and not a development build: those disappear from ziglang.org after some
  weeks. What matters is the clang inside it, and it is the same.
- C23 with clang extensions; only clang is supported.
- AWS-LC, libcurl and SQLite follow the latest release rather than master, for their security fixes.

## Checks

- `task test-aot`: every test in all three forms, compared with the expected output. A block not released is a failure.
- A UBSan build ran the full test suite and sources cut at arbitrary points, without crashes.
- AddressSanitizer, on Linux, **before the new optimizer and not repeated since**: the tests in all three forms, 240 random programs and about 700 cut sources, no errors. In
  the JIT the stencils are instrumented as well (`-Xclang -fsanitize=address -mllvm
  -asan-instrumentation-with-call-threshold=0`), so the generated machine code checks its own accesses. Zig has no ASan
  runtime: it compiles the objects, gcc links them with its own.
- Linux x86-64, Ubuntu under WSL, compiled from Windows: the tests and about 300 random programs pass, interpreter and JIT. Executables and musl were
  tried only before the new optimizer; with musl the allocator makes `append` twice as slow.
- The optimizer: over 7,000 random programs of 14 kinds, JIT against interpreter, and about 400 as executables, with and without `--run`.
- C headers: 180 garbled copies of a test header and of `sqlite3.h`, without crashes or hangs. SQLite, through its own
  header, runs queries. `tests/ffi.ph` also passes on Linux with AddressSanitizer, and so do the ones of files, sockets, PDO and curl.
- **Missing**: a real fuzzer.
