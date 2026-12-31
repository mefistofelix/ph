# ph: implementation stack

**Confirmed: C, compiled with `zig cc`.** Requirements and design are in [DESIGN.md](DESIGN.md).

## Where the engine stands

`task bench` measures all this: it takes the others ready, runs the programs of `bench/`, the same in ph, Lua, JavaScript and PHP, checks that
the results are equal, and prints these tables. `task bench ONLY="mix lib web" TIMES=3` for some of it. Windows x64, i7-11800H, 31 December 2026:

- **LuaJIT** 2.1.1795877850, HEAD of 28 November 2026.
- **Bun** 1.5.0, JavaScriptCore.
- **PHP** 8.6-dev with TrueAsync 1.2.6, opcache and its tracing JIT.

**Every program runs 10 times in the same process; times are the mean of the 10, compilation included.** Repeating everything moves a mean by 0.03
and a single small program by up to 40%. These are small programs: they compare engines, they do not predict applications.

The time of ph over that of the others, geometric mean. **Less than 1, ph is faster**:

| | LuaJIT | Bun | PHP | first run, LuaJIT | native, LuaJIT | native, Bun | native, PHP | interpreters, LuaJIT | interpreters, Bun | interpreters, PHP |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| mix | 1.72 | 0.86 | 0.58 | 1.61 | 1.42 | 0.71 | 0.48 | 0.83 | 0.41 | 0.53 |
| array | 1.22 | 0.97 | 0.49 | 1.32 | 1.11 | 0.88 | 0.45 | 0.93 | 0.68 | 0.60 |
| branch | 0.57 | 1.29 | 0.56 | 0.59 | 0.41 | 0.92 | 0.40 | 1.02 | 0.88 | 0.52 |
| strings | 0.74 | 1.41 | 0.60 | 0.84 | 0.46 | 0.88 | 0.35 | 1.60 | 0.46 | 0.85 |
| arith | 0.80 | 1.17 | 0.27 | 0.91 | 0.73 | 1.07 | 0.25 | 1.07 | 0.59 | 0.52 |
| fib | 0.94 | 1.33 | 0.22 | 1.17 | 0.77 | 1.09 | 0.18 | 1.00 | 0.54 | 0.45 |
| types | 1.09 | 1.56 | 0.15 | 1.43 | 0.86 | 1.24 | 0.11 | 1.48 | 0.94 | 0.69 |
| names | 1.30 | 2.12 | 0.42 | 1.54 | 1.15 | 1.87 | 0.37 | 1.33 | 0.87 | 0.63 |
| layout | 1.19 | 1.49 | 0.16 | 1.65 | 0.90 | 1.10 | 0.14 | 0.52 | 0.92 | 0.53 |
| ffi | 1.33 | 0.87 | 0.13 | 1.47 | 1.36 | 0.89 | 0.13 | 0.63 |  | 0.44 |
| async | 1.38 | 1.85 | 0.13 | 1.51 | 1.38 | 1.87 | 0.13 | 1.87 | 0.96 | 0.14 |
| lib |  | 1.78 | 0.89 |  |  | 1.81 | 0.90 |  | 1.24 | 0.93 |
| the language, 66 programs | 1.02 | 1.29 | 0.37 | 1.19 | 0.83 | 1.04 | 0.30 | 0.94 | 0.74 | 0.60 |

*native* is `ph build --run`. *interpreters*: `--nojit`, `-joff`, `BUN_JSC_useJIT=0`, `opcache.jit=off`. Lua has no library to compare, and Bun no FFI
without its JIT.

- **Where it is slower than LuaJIT**: `sieve`, `append`, `hash` move values of 16 bytes where LuaJIT moves 8. Records taken out of a list (`names`)
  are counted, and since 29 December 2026 each count also looks whether the record belongs to more threads: that alone is 12 to 35% of these programs, and
  twice the time of `names.method` (measured with the same engine and plain counters). LuaJIT has a collector and one thread.
- **Where it is slower than Bun**: `sha256`, plain C here, 12 times, and PHP is as fast as Bun; `json_encode`, `gzip` and `sort` of texts, 4 times; thousands of
  coroutines created together, 6 times.
- Temporary records (`layout.create_array`) had become 25 times slower on 29 December, and nobody had seen it: `task bench` exists for this.

Milliseconds. With a - at the end of the name: without the compiler. In `layout`, the names without `_array` use a memory layout: `memdef` in ph, `ffi` structs
in LuaJIT, typed arrays in Bun:

| | ph | native | LuaJIT | Bun | PHP | ph- | LuaJIT- | Bun- | PHP- |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| mix.loop | 26.60 | 19.58 | 27.51 | 20.86 | 44.17 | 127.21 | 92.63 | 172.30 | 203.14 |
| mix.sieve | 46.56 | 45.08 | 22.12 | 19.13 | 58.80 | 110.30 | 142.99 | 91.33 | 164.18 |
| mix.hash | 37.18 | 29.47 | 21.68 | 91.04 | 65.08 | 41.69 | 50.31 | 156.10 | 83.79 |
| mix.text | 26.76 | 22.43 | 10.62 | 60.64 | 60.56 | 34.63 | 61.78 | 273.35 | 85.93 |
| array.read | 4.06 | 2.67 | 4.45 | 4.94 | 6.54 | 40.15 | 20.46 | 45.66 | 52.47 |
| array.write | 3.95 | 2.60 | 2.23 | 3.43 | 12.02 | 52.73 | 30.50 | 62.02 | 73.96 |
| array.append | 18.50 | 17.12 | 14.94 | 12.55 | 25.44 | 41.56 | 150.09 | 104.00 | 58.35 |
| array.each | 3.07 | 2.52 | 4.39 | 6.36 | 6.75 | 22.08 | 26.21 | 45.64 | 46.08 |
| array.matrix | 16.12 | 11.40 | 5.41 | 7.54 | 18.55 | 89.97 | 50.58 | 91.19 | 114.06 |
| array.sieve | 46.51 | 48.87 | 19.39 | 16.84 | 57.33 | 109.93 | 135.90 | 89.67 | 164.99 |
| array.small_sieve | 13.46 | 31.45 | 15.66 | 9.48 | 18.84 | 66.03 | 124.56 | 85.17 | 96.70 |
| array.record | 1.57 | 1.32 | 3.51 | 2.28 | 11.27 | 35.51 | 23.06 | 41.45 | 47.74 |
| array.strings | 7.14 | 5.16 | 2.80 | 37.61 | 13.39 | 26.12 | 12.41 | 73.57 | 37.06 |
| array.sparse | 1.30 | 1.30 | 1.20 | 1.28 | 36.80 | 1.33 | 1.69 | 2.00 | 38.63 |
| array.random | 21.43 | 20.27 | 29.34 | 14.95 | 12.02 | 24.69 | 101.16 | 24.79 | 13.71 |
| array.both_keys | 22.62 | 22.78 | 15.17 | 33.72 | 15.30 | 25.44 | 20.65 | 62.34 | 22.12 |
| branch.ints | 8.67 | 4.87 | 24.88 | 7.77 | 14.15 | 93.60 | 80.31 | 92.70 | 267.06 |
| branch.logic | 8.77 | 6.40 | 39.53 | 7.26 | 24.98 | 75.12 | 68.17 | 75.38 | 160.53 |
| branch.floats | 8.88 | 8.77 | 15.59 | 4.57 | 16.82 | 58.28 | 68.66 | 62.31 | 144.78 |
| branch.collatz | 10.57 | 7.58 | 13.48 | 8.22 | 11.77 | 51.78 | 87.27 | 71.65 | 104.40 |
| branch.strings | 2.22 | 1.94 | 4.41 | 2.37 | 3.69 | 39.00 | 22.98 | 73.35 | 41.98 |
| branch.bits | 5.11 | 4.65 | 5.08 | 5.32 | 5.86 | 55.48 | 101.36 | 51.15 | 75.41 |
| branch.mixed | 7.10 | 5.52 | 25.33 | 4.47 | 17.04 | 56.30 | 36.72 | 53.85 | 126.74 |
| branch.largest | 7.81 | 3.92 | 4.69 | 5.74 | 12.45 | 67.79 | 56.22 | 75.37 | 158.42 |
| branch.insertion | 3.14 | 1.78 | 3.70 | 2.06 | 7.13 | 30.76 | 27.71 | 34.12 | 44.45 |
| strings.same | 2.68 | 1.87 | 4.47 | 1.73 | 3.29 | 29.00 | 14.44 | 65.84 | 39.37 |
| strings.length | 2.47 | 1.15 |  |  | 3.50 | 37.77 |  |  | 41.90 |
| strings.first | 2.22 | 1.11 |  |  | 3.49 | 38.29 |  |  | 42.83 |
| strings.last | 2.20 | 1.14 |  |  | 3.50 | 38.92 |  |  | 41.87 |
| strings.digits | 2.42 | 1.87 |  |  | 3.51 | 36.92 |  |  | 42.81 |
| strings.element | 2.64 | 1.86 | 4.39 | 2.90 | 3.65 | 49.01 | 28.98 | 86.02 | 42.00 |
| strings.choose | 17.42 | 8.60 | 15.57 | 8.76 | 66.19 | 77.05 | 62.92 | 186.99 | 127.39 |
| arith.divide | 4.46 | 4.43 | 4.42 | 4.58 | 33.68 | 31.94 | 18.35 | 92.69 | 64.87 |
| arith.exact | 4.58 | 4.38 | 4.39 | 7.95 | 26.79 | 33.45 | 18.23 | 95.92 | 70.52 |
| arith.scale | 4.80 | 4.38 | 8.78 | 4.57 | 5.04 | 39.41 | 21.79 | 55.83 | 57.24 |
| arith.square | 4.43 | 4.38 | 8.77 | 4.64 | 127.37 | 63.30 | 186.28 | 91.89 | 202.84 |
| arith.cube | 53.53 | 51.71 | 75.44 | 14.10 | 46.75 | 68.21 | 123.76 | 58.43 | 93.26 |
| arith.mandel | 3.57 | 2.57 | 2.73 | 2.89 | 6.85 | 22.31 | 15.63 | 32.68 | 39.36 |
| fib.fib | 13.08 | 10.70 | 13.85 | 9.78 | 57.54 | 80.29 | 79.96 | 148.26 | 176.37 |
| types.fields_array | 1.90 | 1.76 | 3.59 | 2.37 | 19.10 | 38.63 | 22.75 | 54.88 | 74.94 |
| types.fields_layout | 1.78 | 1.79 |  |  |  | 54.05 |  |  |  |
| types.call | 1.80 | 1.79 | 1.77 | 1.52 | 19.97 | 56.81 | 36.09 | 64.59 | 83.43 |
| types.method | 1.81 | 1.90 | 1.75 | 1.51 | 13.46 | 63.31 | 55.21 | 64.66 | 77.96 |
| types.method_layout | 1.81 | 1.93 |  |  |  | 68.70 |  |  |  |
| types.ref | 3.85 | 1.86 |  |  | 18.05 | 48.81 |  |  | 63.20 |
| types.writer | 4.22 | 1.77 | 1.75 | 1.29 | 22.06 | 61.33 | 44.90 | 51.94 | 67.72 |
| types.grid_array | 5.28 | 4.08 | 4.46 | 2.08 | 16.03 | 31.78 | 18.30 | 30.72 | 55.61 |
| types.grid_layout | 2.06 | 0.79 |  |  |  | 40.93 |  |  |  |
| names.path | 6.98 | 5.67 | 7.15 | 5.45 | 25.38 | 68.02 | 53.48 | 97.60 | 102.86 |
| names.variable | 9.60 | 8.94 | 7.17 | 4.77 | 23.86 | 48.58 | 34.69 | 61.99 | 88.57 |
| names.each | 8.88 | 8.43 | 7.24 | 5.19 | 24.76 | 45.58 | 31.82 | 47.53 | 77.85 |
| names.method | 13.21 | 10.82 | 6.97 | 3.90 | 17.19 | 61.63 | 48.13 | 56.61 | 74.04 |
| names.nested | 11.47 | 10.44 | 8.51 | 4.38 | 24.27 | 46.95 | 35.85 | 44.81 | 79.61 |
| names.filter | 8.29 | 7.26 | 6.88 | 3.49 | 20.59 | 24.87 | 18.55 | 32.75 | 40.70 |
| layout.particles | 3.42 | 1.59 | 1.69 | 2.91 |  | 111.97 | 471.56 | 188.15 |  |
| layout.particles_array | 9.43 | 6.24 | 7.03 | 7.14 | 37.94 | 93.92 | 50.83 | 85.12 | 165.36 |
| layout.pixels | 4.16 | 2.34 | 3.72 | 3.42 |  | 78.84 | 311.16 | 113.95 |  |
| layout.pixels_array | 7.39 | 5.60 | 6.51 | 3.79 | 32.95 | 62.20 | 34.52 | 56.90 | 116.11 |
| layout.bodies | 2.70 | 1.83 | 1.87 | 2.32 |  | 123.40 | 753.78 | 125.57 |  |
| layout.bodies_array | 10.01 | 8.54 | 9.38 | 6.91 | 44.88 | 93.58 | 54.36 | 76.27 | 141.60 |
| layout.numbers | 2.40 | 1.06 | 1.39 | 1.95 |  | 45.42 | 150.73 | 45.67 |  |
| layout.numbers_array | 2.37 | 1.66 | 1.74 | 3.21 | 5.13 | 29.38 | 19.39 | 40.82 | 39.98 |
| layout.create | 3.58 | 3.43 | 5.29 |  |  | 79.81 | 330.59 |  |  |
| layout.create_array | 1.39 | 1.64 | 5.25 | 2.57 | 119.74 | 58.85 | 114.78 | 99.63 | 154.67 |
| layout.keep | 15.60 | 17.11 | 1.49 | 1.07 |  | 24.53 | 63.85 | 9.40 |  |
| layout.keep_array | 11.36 | 13.35 | 31.82 | 6.22 | 37.09 | 15.71 | 44.48 | 24.09 | 37.72 |
| ffi.int | 4.60 | 4.47 | 1.78 | 6.51 | 133.44 | 53.81 | 112.85 |  | 168.63 |
| ffi.many | 6.29 | 7.55 | 3.47 | 20.24 | 226.45 | 85.93 | 175.61 |  | 269.97 |
| ffi.handle | 4.03 | 4.25 | 1.93 | 7.06 | 137.11 | 54.29 | 128.82 |  | 167.50 |
| ffi.struct_ref | 2.57 | 2.36 | 2.09 | 3.94 | 92.12 | 36.82 | 71.84 |  | 104.68 |
| ffi.struct_value | 44.79 | 47.16 | 76.80 |  | 111.67 | 51.96 | 68.55 |  | 123.38 |
| ffi.string_out | 25.75 | 26.54 | 17.68 | 25.19 | 46.34 | 34.62 | 59.31 |  | 48.46 |
| ffi.list | 9.29 | 8.53 | 8.37 | 8.45 | 10.23 | 9.76 | 9.49 |  | 9.66 |
| ffi.list_array | 31.80 | 33.45 | 34.88 | 7.40 | 60.01 | 34.10 | 30.70 |  | 71.93 |
| async.spawn | 25.67 | 25.40 | 21.50 | 5.39 | 107.36 | 30.17 | 22.91 | 20.45 | 117.39 |
| async.many | 8.12 | 7.84 | 1.95 | 1.30 | 151.56 | 8.93 | 1.70 | 3.07 | 148.17 |
| async.switch | 8.84 | 9.06 | 10.22 | 11.15 | 45.51 | 11.26 | 8.86 | 25.33 | 51.05 |
| async.crowd | 9.61 | 9.95 | 11.30 | 11.11 | 75.35 | 11.71 | 8.38 | 28.04 | 79.50 |
| async.sleep | 15.75 | 16.16 |  | 14.47 | 103.79 | 15.35 |  | 14.69 | 106.49 |
| lib.json_encode | 1.56 | 1.57 |  | 0.42 | 2.63 | 1.56 |  | 0.83 | 2.64 |
| lib.json_decode | 1.88 | 1.86 |  | 1.46 | 5.83 | 1.92 |  | 1.52 | 5.83 |
| lib.sort | 22.17 | 22.05 |  | 33.83 | 40.04 | 21.90 |  | 58.80 | 41.13 |
| lib.sort_text | 25.36 | 25.32 |  | 6.83 | 29.22 | 26.52 |  | 6.78 | 28.83 |
| lib.match | 3.25 | 3.20 |  | 2.49 | 1.32 | 3.27 |  | 3.03 | 1.23 |
| lib.match_replace | 3.04 | 3.03 |  | 2.37 | 2.15 | 3.04 |  | 5.37 | 1.94 |
| lib.replace | 0.60 | 0.62 |  | 0.73 | 0.87 | 0.60 |  | 1.18 | 0.79 |
| lib.split | 1.01 | 1.19 |  | 0.53 | 1.20 | 1.24 |  | 1.69 | 1.14 |
| lib.sha256 | 51.64 | 53.19 |  | 4.43 | 4.59 | 50.74 |  | 4.59 | 4.64 |
| lib.gzip | 5.20 | 5.07 |  | 1.43 | 6.54 | 5.10 |  | 1.53 | 6.36 |
| lib.gunzip | 0.91 | 1.11 |  | 0.66 | 0.77 | 1.10 |  | 1.19 | 0.75 |
| lib.sqlite_insert | 41.68 | 40.08 |  | 47.69 | 92.70 | 43.78 |  | 68.75 | 94.48 |
| lib.sqlite_select | 29.23 | 28.13 |  | 19.38 | 51.34 | 26.27 |  | 24.62 | 48.37 |
| lib.sqlite_scan | 18.30 | 17.50 |  | 12.82 | 45.20 | 18.08 |  | 15.36 | 50.19 |

**Servers**, thousands of requests in a second, by oha 1.17.0 on the same computer: 64 connections, 16 for the pages of 100 KB, 8 with 32 requests each
for the last but one. WebSocket: messages that go and come back, 64 connections, one at a time on each. On Windows Bun cannot share a port among threads.

| | hello | JSON | 100 KB | TLS | TLS, 100 KB | HTTP/2, TLS | HTTP/2, 8 x 32 | WebSocket |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| ph, 1 thread | 49.4 | 49.6 | 23.4 | 45.6 | 16.2 | 43.3 | 266.9 | 63.4 |
| bun, 1 thread | 49.7 | 46.4 | 15.9 | 43.3 | 15.3 | 42.0 | 372.9 | 63.3 |
| php, 1 thread | 32.8 | 31.0 | 17.8 | 24.5 | 4.1 | 22.4 | 29.0 | 41.2 |
| ph, 4 threads | 127.5 | 122.8 | 60.6 | 115.4 | 41.1 | 106.0 | 552.3 | 160.2 |
| php, 4 threads | 93.2 | 87.0 | 49.4 | 69.3 | 12.5 | 67.4 | 79.3 | 100.9 |

At one request at a time the client weighs as much as the server. With heavier clients ph and TrueAsync are further apart: see DESIGN.md.

Two rules of PHP were dropped for clarity and speed (DESIGN.md, section 4), 5 million operations in the JIT:

| | before | now |
|---|---:|---:|
| `$i / 3`, was an int or a float depending on the values | 24 | 5 |
| `"123" == "1234"`, was a comparison of numbers | 205 | 8 |

Parsing plus code generation: about 2 µs per line. Of the executable, the language is 1.8 MB, and 0.6 of these are the IR of the operations, as text: the rest is libraries.
A program of one line, from its start to its end, median of 20 on Windows: ph 12 ms, LuaJIT 7, Bun 18, PHP 48. `task bench` was tried on Windows only; on Linux and macOS
the others come from their own archives, and on macOS there is no LuaJIT ready.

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
