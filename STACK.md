# ph: implementation stack

**Confirmed: C, compiled with `zig cc`.** Requirements and design are in [DESIGN.md](DESIGN.md).

## Where the engine stands

Milliseconds, less is better. Windows x64, i7-11800H, best of 5 runs on 27 December 2026. Programs in `bench/`.
LuaJIT and PHP ran equivalent programs (PHP: best of 3 for `fib`, one run for the others).

| | fib(32) | loop, 20M | sieve, 2M | hash, 1M | text, 3M |
|---|---:|---:|---:|---:|---:|
| ph interpreter | 94 | 124 | 115 | 45 | 31 |
| ph JIT | 75 | 73 | 89 | 40 | 26 |
| ph AOT | 75 | 42 | 78 | 34 | 24 |
| LuaJIT HEAD, interpreter only | 76 | 85 | 129 | 48 | – |
| LuaJIT HEAD, JIT | 13 | 33 | 20 | 19 | – |
| PHP 8.6-dev, no opcache | 214 | 257 | 169 | 99 | 81 |

- Rare cases (native functions, captures, extra arguments, releases) live out of line, so a plain call saves no
  registers. Short strings reuse their blocks and are copied without calling `memcpy`.
- A comparison followed by a jump is one operation (`JLT` and the like). Jumps also consume their operands: numbers own
  no memory, so only the slow path has to release a temporary, such as an array element fetched for a condition.

`bench/branch.ph`, conditions and bit operations:

| | ints | logic | floats | collatz | strings | bits | mixed | largest | insertion |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| ph interpreter | 88 | 73 | 56 | 55 | 70 | 51 | 54 | 63 | 30 |
| ph JIT | 38 | 36 | 40 | 34 | 50 | 31 | 25 | 34 | 18 |
| ph AOT | 20 | 18 | 22 | 18 | 44 | 19 | 17 | 23 | 15 |

`bench/arith.ph`, division, squares and arithmetic between ints and floats:

| | divide | exact | scale | square | cube | mandel |
|---|---:|---:|---:|---:|---:|---:|
| ph interpreter | 32 | 31 | 37 | 50 | 56 | 22 |
| ph JIT | 23 | 21 | 28 | 38 | 48 | 17 |
| ph AOT | 15 | 11 | 14 | 21 | 42 | 9 |

`bench/strings.ph`, equality of strings, 5 million times:

| | same | length | first | last | digits | element | choose |
|---|---:|---:|---:|---:|---:|---:|---:|
| ph interpreter | 28 | 36 | 36 | 72 | 204 | 89 | 103 |
| ph JIT | 21 | 23 | 20 | 52 | 203 | 76 | 78 |
| ph AOT | 14 | 15 | 15 | 48 | 210 | 65 | 67 |

- Equality is decided in line when the two strings are the same block, or differ in length or in the first 8 bytes.
  Longer strings are compared in line too, 8 bytes at a time.
- Powers other than squares, and anything involving strings, `null` or bools, call a helper.
- Compiled C is sensitive to details: integers and floats must be stored by separate code, or clang merges the two and
  moves integers through `xmm` registers; AOT constants are static tables, or they are rebuilt on the stack each time.
- These are small programs. They compare engines, they do not predict applications.

### Against LuaJIT HEAD

Commit `b82d612`, 28 November 2026; measured on 28 December. Times in ms, best of 4 runs; LuaJIT is the mean of several
turns in one run, for its clock is coarse. These numbers replace those of the tables above. The last columns are JIT and AOT
over LuaJIT.

| | LuaJIT | ph JIT | ph AOT | ph interpreter | JIT ratio | AOT ratio |
|---|---:|---:|---:|---:|---:|---:|
| array.write | 2.2 | 7.8 | 3.3 | 49.0 | 3.5 | 1.5 |
| array.append | 12.6 | 40.5 | 19.7 | 40.1 | 3.2 | 1.6 |
| array.strings | 2.6 | 7.9 | 5.8 | 25.3 | 3.0 | 2.2 |
| mix.text | 9.6 | 25.7 | 22.8 | 30.6 | 2.7 | 2.4 |
| types.writer | 1.6 | 4.0 | 1.8 | 70.8 | 2.5 | 1.1 |
| branch.largest | 4.5 | 11.1 | 4.5 | 65.0 | 2.5 | 1.0 |
| array.sieve | 19.0 | 46.6 | 39.2 | 101.3 | 2.5 | 2.1 |
| array.matrix | 5.4 | 12.9 | 9.1 | 82.8 | 2.4 | 1.7 |
| types.grid_array | 4.2 | 8.9 | 5.7 | 31.2 | 2.1 | 1.4 |
| branch.strings | 4.4 | 9.0 | 5.5 | 35.7 | 2.0 | 1.2 |
| array.small_sieve | 12.8 | 25.4 | 11.0 | 67.3 | 2.0 | 0.9 |
| strings.element | 4.4 | 8.3 | 5.3 | 56.5 | 1.9 | 1.2 |
| types.method | 1.8 | 3.1 | 1.8 | 66.8 | 1.7 | 1.0 |
| branch.bits | 5.1 | 8.7 | 4.8 | 50.4 | 1.7 | 0.9 |
| arith.mandel | 2.7 | 4.6 | 3.4 | 20.0 | 1.7 | 1.3 |
| mix.hash | 20.0 | 33.8 | 28.6 | 38.6 | 1.7 | 1.4 |
| types.call | 1.6 | 2.7 | 1.8 | 49.6 | 1.7 | 1.1 |
| array.both_keys | 15.4 | 23.5 | 21.9 | 26.7 | 1.5 | 1.4 |
| branch.insertion | 3.5 | 5.1 | 2.3 | 29.6 | 1.4 | 0.7 |
| array.sparse | 1.0 | 1.3 | 1.0 | 1.2 | 1.3 | 1.0 |
| array.record | 3.4 | 4.4 | 2.2 | 35.6 | 1.3 | 0.6 |
| fib.fib | 13.0 | 16.6 | 13.1 | 87.7 | 1.3 | 1.0 |
| array.read | 4.4 | 5.6 | 2.0 | 36.2 | 1.3 | 0.5 |
| array.each | 4.4 | 5.6 | 2.3 | 20.0 | 1.3 | 0.5 |
| strings.same | 4.4 | 5.5 | 3.3 | 27.5 | 1.3 | 0.8 |
| types.fields_array | 3.4 | 3.6 | 1.8 | 42.7 | 1.1 | 0.5 |
| arith.exact | 4.2 | 4.4 | 4.7 | 30.5 | 1.0 | 1.1 |
| branch.collatz | 13.4 | 13.7 | 8.1 | 58.5 | 1.0 | 0.6 |
| strings.choose | 15.8 | 15.9 | 15.2 | 71.7 | 1.0 | 1.0 |
| arith.divide | 4.4 | 4.4 | 6.9 | 30.8 | 1.0 | 1.6 |
| mix.loop | 33.0 | 30.7 | 22.8 | 124.6 | 0.9 | 0.7 |
| arith.square | 8.7 | 6.4 | 4.4 | 51.3 | 0.7 | 0.5 |
| array.random | 25.6 | 16.9 | 15.9 | 19.5 | 0.7 | 0.6 |
| arith.cube | 78.2 | 49.8 | 42.8 | 56.8 | 0.6 | 0.6 |
| branch.floats | 15.4 | 8.8 | 8.7 | 55.8 | 0.6 | 0.6 |
| arith.scale | 8.8 | 4.4 | 4.4 | 36.8 | 0.5 | 0.5 |
| branch.ints | 24.4 | 11.8 | 5.3 | 87.8 | 0.5 | 0.2 |
| branch.mixed | 24.4 | 8.5 | 5.1 | 53.3 | 0.3 | 0.2 |
| branch.logic | 39.7 | 10.7 | 7.9 | 73.0 | 0.3 | 0.2 |

Geometric mean over 39 programs: JIT 1.30 (repeated runs give 1.29 to 1.39), AOT 0.86, built with `--run`. AOT was 2.80 before it had loops
in registers. Clang keeps in registers what the pieces keep there, and removes the checks it sees twice. Its vectorizers are off:
they gained on one program (0.3 ms against 1.1) and lost on others (15 ms against 1.4, by gathering fields that are far apart).
Pointers to `$lib` functions are known only at run time: a loop finds again, on the way in, the function with the same declaration.

**Calls.** A small function called in a hot loop is copied into it: about 1 ns instead of 7, like LuaJIT. A function of numbers
that calls itself is compiled as a whole (DESIGN.md, section 3). In ms:

| | LuaJIT | ph JIT | ph AOT |
|---|---:|---:|---:|
| fib, integers | 13 | 16 | 13 |
| fib, doubles | 5.0 | 5.3 | 5.9 |
| tak | 7.0 | 6.0 | 6.0 |
| ackermann | 15 | 44 | 45 |
| gcd | 17 | 21 | 19 |
| sum to 10,000 | 14 | 23 | 24 |
| factorial | 3.0 | 7.5 | 5.7 |
| power | 22 | 20 | 16 |
| tree | 1 to 2 | 5.1 | 3.3 |

Deep recursion that is a line (ackermann, sum) stays 2 to 3 times slower.

**Why arrays are slower.** `$a[$i] = $a[$i] + 1`, 5 million times: 15.4 ms against 2.2. A model in C, removing one cost at
a time:

| | ms |
|---|---:|
| Every check repeated for the read and for the write, as our pieces do | 11.3 |
| The cursor `vm->ref` in a register instead of in memory | 7.8 |
| Read and write share the checks | 5.5 |
| The header of the array checked once, before the loop | 3.3 |
| Values of 8 bytes instead of 16 | 2.8 |
| Array of plain integers, as in a layout | 1.8 |

So it is neither copy-on-write (one comparison) nor, for the most part, the size of values. The checks on the header now
happen once, on the way into the loop (DESIGN.md, section 3): `write` went from 15.5 ms to 8.8, `record` from 18.2 to 4.4.
An element that has just been read is written without checks. What is left is a copy of ready-made code, without an
optimizer that sees the whole loop.

Layouts in a loop, 2 million turns, in ms. LuaJIT uses `ffi` structs:

| | LuaJIT | ph JIT, before | ph JIT | ph AOT | ph interpreter |
|---|---:|---:|---:|---:|---:|
| `$p.x = $p.y + $i; $s += $p.x + $p.z`, a layout | 3.5 | 107 | 2.2 | 70 | 83 |
| `$a[$i].x = $a[$i].y + $i`, an array inside a layout | 0.8 | 113 | 3.1 | 100 | 107 |
| the same on ordinary arrays | 4.2 | 15 | 12.5 | 21 | 35 |

**Records**, 1000 of them, 2 million turns (`bench/layout.ph`), in ms. LuaJIT has two ways, tables and `ffi` structs:

| | LuaJIT table | LuaJIT `ffi` | ph layout, JIT | ph array, JIT | ph layout, interpreter |
|---|---:|---:|---:|---:|---:|
| particles: position += velocity, a test | 6.0 | 1.0 | 5.0 | 18.1 | 222.3 |
| bodies: nested structs | 8.0 | 1.0 | 3.6 | 22.9 | 212.8 |
| pixels: bytes | 6.0 | 4.0 | 5.3 | 13.1 | 140.2 |
| numbers: `double v[1000]`, 3 million | 1.0 | 1.0 | 3.7 | 4.6 | 111.6 |
| create: 2 million temporary records | 5.0 | 5.0 | 107.7 | 82.1 | 106.2 |
| keep: 300,000 records kept | 20.0 | 8.0 | 27.2 | 51.2 | 54.6 |

The ways to go through 1000 ordinary records (`bench/names.ph`), 2 million turns, in ms:

| | LuaJIT | ph JIT, before | ph JIT | ph interpreter |
|---|---:|---:|---:|---:|
| `$l[$i].x`, 4 fields | 6.8 | 15.2 | 15.7 | 70 |
| `$p = $l[$i]`, then the same | 6.8 | 38.7 | 13.9 | 50 |
| `foreach ($l as $p)`, the same | 6.9 | 37.1 | 13.8 | 45 |
| `foreach`, a method | 5.4 | 45.7 | 10.8 | 67 |
| `foreach`, a record inside: `$q = $p.pos` | 7.4 | 34.7 | 17.1 | 48 |
| `foreach`, a test on a number and a string | 6.4 | 20.3 | 8.4 | 27 |

A layout is as fast as the tables of LuaJIT or faster, except on plain numbers; its structs are up to 5 times faster. Lists of
ordinary records are 2 to 3 times slower than its tables (they were 3 to 4 times before an element was checked once per turn):
what is left is mostly the number of instructions, which its optimizer removes, and only in part memory: with 1000 records each
one costs 30% more than with 10.
Temporary records are the open gap: LuaJIT removes the allocation, we make it (about 50 ns). Outside loops in registers a
field of a layout costs twice that of an array.

**Calls to C** (`bench/ffi.ph`), in ns per call:

| | LuaJIT | ph JIT, in a loop | ph AOT | ph interpreter |
|---|---:|---:|---:|---:|
| one int | 1.0 | 4.1 | 2.0 | 29 |
| 13 arguments | 3.0 | 12 | 5.9 | 122 |
| a pointer | 1.0 | 3.5 | 1.6 | 30 |
| a struct by pointer | 1.0 | 3.3 | 2.0 | 46 |
| structs by value | 144 | 90 | 86 | 95 |
| text in and out | 53 | 97 | 87 | 93 |
| 1000 structs by pointer | 800 | 840 | 830 | 910 |

In a loop the piece calls C directly. The JIT writes the registers in use to memory before the call and reads them after it; clang
keeps them where C preserves them, so AOT is twice as fast. Structs by value and text are called from the normal version.

Two rules of PHP were dropped for clarity and speed (DESIGN.md, section 4), 5 million operations in the JIT:

| | before | now |
|---|---:|---:|
| `$i / 3`, was an int or a float depending on the values | 24 | 5 |
| `"123" == "1234"`, was a comparison of numbers | 205 | 8 |

Parsing plus code generation: about 2 µs per line. The executable is 0.86 MB, with the stencils inside.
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
- AddressSanitizer, on Linux: the tests in all three forms, 240 random programs and about 700 cut sources, no errors. In
  the JIT the stencils are instrumented as well (`-Xclang -fsanitize=address -mllvm
  -asan-instrumentation-with-call-threshold=0`), so the generated machine code checks its own accesses. Zig has no ASan
  runtime: it compiles the objects, gcc links them with its own.
- Linux x86-64: `build.sh` and `test.sh` pass unchanged, with glibc; musl passes too but its allocator makes `append`
  twice as slow. Tried on Ubuntu 24.04 under WSL.
- Loops on nested arrays and layouts: 2,200 random programs, JIT against interpreter. Two errors put in on purpose were found.
- C headers: 180 garbled copies of a test header and of `sqlite3.h`, without crashes or hangs. SQLite, through its own
  header, runs queries. `tests/ffi.ph` also passes on Linux with AddressSanitizer.
- **Missing**: a real fuzzer.
