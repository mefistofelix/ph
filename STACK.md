# ph: implementation stack

**Confirmed: C, compiled with `zig cc`.** Requirements and design are in [DESIGN.md](DESIGN.md).

## Where the engine stands

`task bench` measures all this: it takes the others ready, runs the programs of `bench/`, the same in ph, Lua, JavaScript and PHP, checks that
the results are equal, and prints these tables. `task bench ONLY="mix lib web" TIMES=3` for some of it. Windows x64, i7-11800H, 31 December 2026:

- **LuaJIT** 2.1.1795877850, HEAD of 28 November 2026.
- **Bun** 1.5.0, JavaScriptCore.
- **PHP** 8.6-dev with TrueAsync 1.2.6, opcache and its tracing JIT.

**Every program runs 10 times in the same process; times are the mean of the 10, compilation included.** Repeating everything moves the mean against LuaJIT by 0.03,
that against Bun by up to 0.15, and a single small program by up to 40%. These are small programs: they compare engines, they do not predict applications.

The time of ph over that of the others, geometric mean. **Less than 1, ph is faster**:

| | LuaJIT | Bun | PHP | first run, LuaJIT | native, LuaJIT | native, Bun | native, PHP | interpreters, LuaJIT | interpreters, Bun | interpreters, PHP |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| mix | 1.74 | 0.78 | 0.54 | 1.59 | 1.49 | 0.67 | 0.46 | 0.85 | 0.39 | 0.54 |
| array | 1.28 | 1.01 | 0.50 | 1.41 | 1.15 | 0.90 | 0.45 | 0.90 | 0.63 | 0.60 |
| branch | 0.57 | 1.06 | 0.54 | 0.60 | 0.39 | 0.73 | 0.37 | 1.10 | 0.81 | 0.54 |
| strings | 0.67 | 1.30 | 0.56 | 0.79 | 0.39 | 0.77 | 0.33 | 1.69 | 0.50 | 0.84 |
| arith | 0.79 | 1.01 | 0.25 | 0.90 | 0.75 | 0.95 | 0.24 | 1.01 | 0.56 | 0.49 |
| fib | 0.95 | 1.34 | 0.26 | 0.76 | 0.83 | 1.16 | 0.23 | 0.99 | 0.50 | 0.40 |
| types | 1.04 | 1.01 | 0.13 | 1.37 | 0.85 | 0.82 | 0.10 | 1.44 | 0.87 | 0.69 |
| names | 0.88 | 1.35 | 0.28 | 1.08 | 0.73 | 1.12 | 0.23 | 1.30 | 0.90 | 0.60 |
| layout | 1.24 | 1.39 | 0.15 | 1.63 | 0.80 | 0.91 | 0.11 | 0.50 | 0.75 | 0.55 |
| ffi | 1.28 | 0.72 | 0.11 | 1.43 | 1.25 | 0.70 | 0.11 | 0.62 |  | 0.45 |
| async | 1.38 | 1.28 | 0.13 | 1.46 | 1.42 | 1.38 | 0.14 | 1.91 | 0.79 | 0.13 |
| lib |  | 1.17 | 0.63 |  |  | 1.23 | 0.67 |  | 0.71 | 0.69 |
| the language, 66 programs | 0.99 | 1.12 | 0.34 | 1.14 | 0.77 | 0.87 | 0.27 | 0.93 | 0.68 | 0.60 |

*native* is `ph build --run`. *interpreters*: `--nojit`, `-joff`, `BUN_JSC_useJIT=0`, `opcache.jit=off`. Lua has no library to compare, and Bun no FFI
without its JIT.

- **Where it is slower than LuaJIT**: `sieve`, `append`, `hash` move values of 16 bytes where LuaJIT moves 8. Values are counted, while LuaJIT has
  a collector and one thread: where a value is taken out of a list and used at once most counts cancel out, as in `names`, and one that stays costs 0.5 to 1 ns more since
  values may belong to more threads. `array.strings` is where it shows most.
- **Where it is slower than Bun**: `json_encode` and `gzip`, a little over twice, and `sort` of texts, 1.5 times; thousands of
  coroutines created together, 2 to 3 times.
- Temporary records (`layout.create_array`) had become 25 times slower on 29 December, and nobody had seen it: `task bench` exists for this.

Milliseconds. With a - at the end of the name: without the compiler. In `layout`, the names without `_array` use a memory layout: `memdef` in ph, `ffi` structs
in LuaJIT, typed arrays in Bun:

| | ph | native | LuaJIT | Bun | PHP | ph- | LuaJIT- | Bun- | PHP- |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| mix.loop | 27.66 | 22.17 | 28.54 | 21.94 | 47.17 | 130.81 | 87.82 | 172.72 | 198.92 |
| mix.sieve | 46.97 | 41.19 | 21.81 | 20.96 | 60.52 | 107.07 | 159.64 | 101.35 | 154.89 |
| mix.hash | 35.21 | 30.28 | 21.55 | 94.81 | 71.02 | 47.15 | 48.93 | 169.57 | 90.73 |
| mix.text | 27.38 | 24.39 | 9.95 | 74.21 | 68.55 | 34.51 | 61.84 | 303.80 | 94.09 |
| array.read | 4.13 | 3.11 | 4.46 | 5.08 | 8.57 | 38.69 | 21.61 | 49.64 | 49.82 |
| array.write | 3.95 | 2.97 | 2.31 | 3.42 | 13.80 | 52.95 | 34.69 | 59.89 | 73.06 |
| array.append | 19.14 | 25.33 | 16.08 | 9.90 | 27.72 | 42.03 | 148.95 | 125.90 | 57.68 |
| array.each | 2.99 | 2.97 | 4.65 | 7.39 | 10.41 | 23.71 | 28.39 | 48.44 | 46.82 |
| array.matrix | 12.20 | 10.66 | 6.19 | 7.77 | 23.98 | 83.97 | 52.55 | 94.44 | 104.20 |
| array.sieve | 51.95 | 44.97 | 19.56 | 16.76 | 60.27 | 106.67 | 135.86 | 98.57 | 151.53 |
| array.small_sieve | 14.78 | 31.87 | 14.93 | 11.83 | 18.06 | 72.96 | 125.13 | 88.40 | 99.80 |
| array.record | 1.75 | 1.31 | 3.50 | 2.27 | 9.87 | 38.15 | 23.76 | 47.78 | 50.57 |
| array.strings | 14.33 | 9.27 | 3.08 | 42.46 | 13.32 | 25.41 | 12.52 | 76.85 | 37.57 |
| array.sparse | 1.54 | 1.23 | 1.44 | 1.66 | 40.83 | 1.47 | 1.76 | 2.17 | 37.92 |
| array.random | 27.22 | 18.30 | 30.46 | 17.33 | 10.33 | 19.98 | 101.55 | 24.51 | 12.62 |
| array.both_keys | 26.30 | 21.46 | 17.50 | 37.71 | 17.80 | 22.47 | 19.18 | 64.31 | 24.29 |
| branch.ints | 8.53 | 5.07 | 24.09 | 8.05 | 15.63 | 95.86 | 85.05 | 96.76 | 268.29 |
| branch.logic | 8.83 | 6.39 | 40.35 | 8.34 | 23.89 | 78.08 | 69.84 | 80.94 | 165.02 |
| branch.floats | 8.87 | 8.77 | 15.40 | 4.94 | 16.75 | 57.13 | 66.59 | 75.19 | 133.06 |
| branch.collatz | 9.53 | 7.59 | 13.17 | 10.50 | 13.61 | 58.06 | 81.92 | 81.45 | 103.42 |
| branch.strings | 2.21 | 1.14 | 4.78 | 3.62 | 3.50 | 42.12 | 22.60 | 88.64 | 41.98 |
| branch.bits | 4.92 | 4.43 | 5.07 | 5.58 | 5.86 | 59.55 | 99.35 | 59.86 | 76.37 |
| branch.mixed | 7.37 | 5.63 | 24.55 | 5.92 | 18.23 | 61.54 | 36.15 | 64.32 | 128.89 |
| branch.largest | 8.59 | 4.14 | 4.55 | 5.69 | 12.43 | 71.68 | 54.83 | 92.61 | 193.76 |
| branch.insertion | 3.11 | 1.79 | 3.58 | 3.25 | 8.23 | 34.65 | 27.72 | 37.65 | 44.44 |
| strings.same | 2.28 | 1.83 | 4.37 | 1.89 | 3.31 | 30.34 | 15.02 | 64.72 | 41.61 |
| strings.length | 2.21 | 1.93 |  |  | 3.51 | 37.37 |  |  | 46.05 |
| strings.first | 2.21 | 1.14 |  |  | 3.49 | 40.39 |  |  | 45.53 |
| strings.last | 2.23 | 1.12 |  |  | 3.51 | 39.68 |  |  | 45.11 |
| strings.digits | 2.22 | 1.13 |  |  | 3.58 | 40.35 |  |  | 42.78 |
| strings.element | 2.21 | 1.12 | 4.37 | 2.83 | 3.62 | 55.37 | 28.06 | 89.51 | 46.13 |
| strings.choose | 19.00 | 9.55 | 16.46 | 8.01 | 68.22 | 79.26 | 64.69 | 179.37 | 139.36 |
| arith.divide | 4.49 | 4.37 | 4.38 | 6.61 | 29.24 | 34.15 | 17.90 | 104.96 | 71.37 |
| arith.exact | 4.38 | 4.37 | 4.37 | 7.87 | 28.58 | 34.96 | 19.05 | 97.60 | 73.76 |
| arith.scale | 4.40 | 4.37 | 8.74 | 4.59 | 5.19 | 42.58 | 23.15 | 56.60 | 56.27 |
| arith.square | 4.38 | 4.53 | 8.76 | 4.87 | 140.55 | 51.40 | 190.80 | 92.14 | 197.70 |
| arith.cube | 55.39 | 52.93 | 73.72 | 14.11 | 56.77 | 66.10 | 120.77 | 59.39 | 99.02 |
| arith.mandel | 3.58 | 2.66 | 2.69 | 4.29 | 7.36 | 20.49 | 17.72 | 33.41 | 43.94 |
| fib.fib | 14.55 | 12.59 | 15.16 | 10.85 | 54.11 | 78.51 | 79.26 | 155.16 | 194.48 |
| types.fields_array | 1.91 | 1.75 | 3.53 | 3.09 | 21.77 | 36.55 | 24.48 | 55.30 | 73.52 |
| types.fields_layout | 1.77 | 1.75 |  |  |  | 49.23 |  |  |  |
| types.call | 1.79 | 1.75 | 1.75 | 2.30 | 22.01 | 55.74 | 39.66 | 76.01 | 88.56 |
| types.method | 1.80 | 1.75 | 1.75 | 1.98 | 16.36 | 63.63 | 56.42 | 72.92 | 88.04 |
| types.method_layout | 1.80 | 1.74 |  |  |  | 67.18 |  |  |  |
| types.ref | 3.55 | 1.75 |  |  | 20.03 | 53.67 |  |  | 62.90 |
| types.writer | 3.54 | 1.75 | 1.75 | 1.53 | 20.33 | 64.64 | 45.97 | 58.16 | 74.45 |
| types.grid_array | 4.34 | 3.74 | 4.10 | 4.12 | 17.25 | 37.17 | 19.48 | 33.78 | 53.07 |
| types.grid_layout | 1.95 | 0.66 |  |  |  | 42.74 |  |  |  |
| names.path | 7.53 | 5.47 | 7.04 | 6.64 | 26.70 | 67.63 | 54.00 | 105.60 | 113.00 |
| names.variable | 7.25 | 6.05 | 8.11 | 4.95 | 25.37 | 50.99 | 41.00 | 56.10 | 91.31 |
| names.each | 6.81 | 5.99 | 8.48 | 6.59 | 24.68 | 46.20 | 36.57 | 47.01 | 80.02 |
| names.method | 5.85 | 5.10 | 6.93 | 3.97 | 18.38 | 64.07 | 45.53 | 54.81 | 83.23 |
| names.nested | 8.35 | 6.72 | 9.26 | 5.61 | 26.80 | 47.21 | 36.14 | 47.32 | 85.86 |
| names.filter | 5.72 | 5.00 | 6.92 | 3.51 | 24.13 | 26.99 | 20.04 | 33.12 | 42.97 |
| layout.particles | 3.36 | 1.74 | 1.66 | 4.38 |  | 115.73 | 485.22 | 237.44 |  |
| layout.particles_array | 7.33 | 5.77 | 6.97 | 6.40 | 40.08 | 89.77 | 51.07 | 102.68 | 165.63 |
| layout.pixels | 4.11 | 2.25 | 3.63 | 3.38 |  | 82.54 | 324.20 | 153.03 |  |
| layout.pixels_array | 7.36 | 5.06 | 7.50 | 4.03 | 32.47 | 70.12 | 35.52 | 94.95 | 111.67 |
| layout.bodies | 3.26 | 1.84 | 1.76 | 2.31 |  | 120.01 | 864.17 | 174.46 |  |
| layout.bodies_array | 11.27 | 7.99 | 9.34 | 6.91 | 56.34 | 92.07 | 51.27 | 93.94 | 170.02 |
| layout.numbers | 2.40 | 1.00 | 1.80 | 1.86 |  | 44.46 | 166.73 | 54.85 |  |
| layout.numbers_array | 3.16 | 1.56 | 1.60 | 3.63 | 6.21 | 30.28 | 17.74 | 48.88 | 35.17 |
| layout.create | 4.75 | 2.62 | 5.28 |  |  | 86.40 | 471.95 |  |  |
| layout.create_array | 1.40 | 1.34 | 5.24 | 4.75 | 126.53 | 71.86 | 137.37 | 113.66 | 160.42 |
| layout.keep | 17.00 | 13.66 | 1.44 | 0.97 |  | 26.27 | 79.20 | 10.66 |  |
| layout.keep_array | 10.80 | 10.42 | 30.15 | 7.38 | 38.75 | 15.16 | 43.88 | 27.94 | 36.98 |
| ffi.int | 4.08 | 3.80 | 1.76 | 7.01 | 133.75 | 58.81 | 113.79 |  | 163.39 |
| ffi.many | 6.98 | 6.01 | 3.39 | 21.00 | 229.94 | 86.09 | 175.22 |  | 273.12 |
| ffi.handle | 3.53 | 3.52 | 2.10 | 7.68 | 137.05 | 64.03 | 135.63 |  | 167.50 |
| ffi.struct_ref | 2.14 | 2.16 | 1.99 | 4.19 | 100.29 | 34.92 | 70.39 |  | 105.41 |
| ffi.struct_value | 44.27 | 45.62 | 74.59 |  | 112.37 | 61.07 | 75.07 |  | 124.23 |
| ffi.string_out | 26.53 | 27.21 | 16.31 | 27.71 | 52.29 | 34.23 | 60.01 |  | 49.76 |
| ffi.list | 8.48 | 8.38 | 8.33 | 9.45 | 10.12 | 8.96 | 10.90 |  | 10.25 |
| ffi.list_array | 32.19 | 32.28 | 37.25 | 11.68 | 67.16 | 31.72 | 33.03 |  | 73.51 |
| async.spawn | 28.70 | 23.94 | 23.55 | 8.53 | 117.63 | 28.80 | 21.58 | 23.97 | 128.64 |
| async.many | 8.42 | 7.71 | 1.92 | 4.29 | 145.53 | 8.12 | 1.56 | 4.53 | 148.14 |
| async.switch | 8.79 | 10.50 | 11.10 | 11.04 | 43.55 | 10.94 | 8.50 | 35.04 | 56.47 |
| async.crowd | 9.67 | 11.86 | 11.11 | 12.15 | 73.77 | 12.26 | 8.10 | 27.69 | 95.34 |
| async.sleep | 15.78 | 19.89 |  | 18.60 | 119.20 | 17.26 |  | 15.94 | 115.57 |
| lib.json_encode | 1.07 | 1.29 |  | 0.45 | 2.59 | 1.19 |  | 0.96 | 2.55 |
| lib.json_decode | 1.84 | 1.78 |  | 1.51 | 5.80 | 1.76 |  | 1.73 | 5.79 |
| lib.sort | 18.68 | 19.03 |  | 33.70 | 40.24 | 18.79 |  | 61.90 | 40.00 |
| lib.sort_text | 10.16 | 11.97 |  | 6.59 | 28.17 | 10.03 |  | 9.17 | 29.63 |
| lib.match | 3.44 | 3.24 |  | 3.59 | 1.20 | 4.43 |  | 5.77 | 1.24 |
| lib.match_replace | 2.99 | 3.02 |  | 2.60 | 2.00 | 3.49 |  | 9.40 | 3.11 |
| lib.replace | 0.60 | 0.59 |  | 0.82 | 0.93 | 0.62 |  | 1.95 | 0.76 |
| lib.split | 0.94 | 1.26 |  | 0.51 | 1.10 | 1.18 |  | 1.66 | 0.99 |
| lib.sha256 | 4.11 | 4.19 |  | 4.38 | 4.56 | 4.13 |  | 5.53 | 4.23 |
| lib.gzip | 3.13 | 3.14 |  | 1.43 | 6.75 | 3.19 |  | 3.04 | 6.26 |
| lib.gunzip | 1.06 | 1.05 |  | 0.65 | 0.74 | 1.12 |  | 1.40 | 0.74 |
| lib.sqlite_insert | 42.23 | 38.71 |  | 56.07 | 101.52 | 42.77 |  | 87.92 | 95.67 |
| lib.sqlite_select | 24.54 | 24.99 |  | 25.03 | 51.89 | 26.48 |  | 26.65 | 46.60 |
| lib.sqlite_scan | 15.71 | 18.37 |  | 14.62 | 50.38 | 18.16 |  | 15.79 | 47.74 |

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
