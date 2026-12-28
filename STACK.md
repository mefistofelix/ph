# ph: implementation stack

**Confirmed: C, compiled with `zig cc`.** Requirements and design are in [DESIGN.md](DESIGN.md).

## Where the engine stands

Milliseconds, less is better. Windows x64, i7-11800H, 28 December 2026. Programs in `bench/`.
LuaJIT and PHP ran equivalent programs (PHP: best of 3 for `fib`, one run for the others).

| | fib(32) | loop, 20M | sieve, 2M | hash, 1M | text, 3M |
|---|---:|---:|---:|---:|---:|
| ph interpreter | 83 | 126 | 99 | 38 | 31 |
| ph JIT | 16 | 31 | 46 | 33 | 26 |
| ph AOT | 13 | 23 | 38 | 29 | 23 |
| LuaJIT HEAD, interpreter only | 76 | 85 | 129 | 48 | – |
| LuaJIT HEAD, JIT | 13 | 33 | 20 | 19 | 10 |
| PHP 8.6-dev, no opcache | 214 | 257 | 169 | 99 | 81 |

- Rare cases (native functions, captures, extra arguments, releases) live out of line, so a plain call saves no
  registers. Short strings reuse their blocks and are copied without calling `memcpy`.
- A comparison followed by a jump is one operation (`JLT` and the like). Jumps also consume their operands: numbers own
  no memory, so only the slow path has to release a temporary, such as an array element fetched for a condition.

- Equality is decided in line when the two strings are the same block, or differ in length or in the first 8 bytes.
  Longer strings are compared in line too, 8 bytes at a time.
- Powers other than squares, and anything involving strings, `null` or bools, call a helper.
- Compiled C is sensitive to details: integers and floats must be stored by separate code, or clang merges the two and
  moves integers through `xmm` registers; AOT constants are static tables, or they are rebuilt on the stack each time.
- These are small programs. They compare engines, they do not predict applications.

### Against LuaJIT HEAD

Commit `b82d612`, 28 November 2026; measured on 28 December. Times in ms, best of 4 runs; LuaJIT is the mean of several
turns in one run, for its clock is coarse. The last columns are JIT and AOT
over LuaJIT.

| | LuaJIT | ph JIT | ph AOT | ph interpreter | JIT ratio | AOT ratio |
|---|---:|---:|---:|---:|---:|---:|
| array.write | 2.2 | 8.9 | 3.3 | 68.9 | 4.0 | 1.5 |
| array.strings | 2.6 | 10.5 | 5.5 | 24.9 | 4.0 | 2.1 |
| mix.text | 9.6 | 25.9 | 22.9 | 30.9 | 2.7 | 2.4 |
| branch.largest | 4.5 | 11.4 | 4.5 | 64.8 | 2.5 | 1.0 |
| array.matrix | 5.4 | 13.2 | 9.1 | 94.1 | 2.5 | 1.7 |
| array.sieve | 19.6 | 46.5 | 39.0 | 101.0 | 2.4 | 2.0 |
| types.writer | 1.8 | 4.0 | 1.8 | 71.7 | 2.2 | 1.0 |
| branch.strings | 4.4 | 9.2 | 5.5 | 37.3 | 2.1 | 1.2 |
| array.append | 12.6 | 26.2 | 20.6 | 46.0 | 2.1 | 1.6 |
| types.grid_array | 4.4 | 8.9 | 5.8 | 31.8 | 2.0 | 1.3 |
| types.method | 1.6 | 3.1 | 1.8 | 66.9 | 1.9 | 1.1 |
| strings.element | 4.4 | 7.7 | 5.2 | 57.1 | 1.8 | 1.2 |
| mix.hash | 19.0 | 33.3 | 28.5 | 37.9 | 1.8 | 1.5 |
| arith.mandel | 2.7 | 4.6 | 3.4 | 24.4 | 1.7 | 1.3 |
| branch.bits | 5.0 | 8.4 | 5.2 | 52.2 | 1.7 | 1.0 |
| types.call | 1.6 | 2.7 | 1.8 | 48.4 | 1.7 | 1.1 |
| array.small_sieve | 13.0 | 21.8 | 29.2 | 67.5 | 1.7 | 2.2 |
| array.both_keys | 15.4 | 23.9 | 22.8 | 25.9 | 1.6 | 1.5 |
| branch.insertion | 3.6 | 5.1 | 2.3 | 30.4 | 1.4 | 0.6 |
| strings.same | 4.2 | 5.5 | 6.6 | 29.9 | 1.3 | 1.6 |
| array.read | 4.4 | 5.7 | 2.0 | 45.9 | 1.3 | 0.5 |
| array.each | 4.4 | 5.7 | 2.3 | 21.2 | 1.3 | 0.5 |
| fib.fib | 13.0 | 16.3 | 12.6 | 83.3 | 1.2 | 1.0 |
| array.record | 3.4 | 4.1 | 2.2 | 35.7 | 1.2 | 0.6 |
| array.sparse | 1.0 | 1.2 | 1.1 | 1.2 | 1.2 | 1.1 |
| arith.divide | 4.4 | 5.0 | 4.8 | 31.8 | 1.1 | 1.1 |
| arith.exact | 4.4 | 4.7 | 4.6 | 31.7 | 1.1 | 1.0 |
| types.fields_array | 3.4 | 3.5 | 1.8 | 38.0 | 1.0 | 0.5 |
| branch.collatz | 13.4 | 13.8 | 8.2 | 51.9 | 1.0 | 0.6 |
| strings.choose | 15.4 | 15.6 | 13.8 | 73.8 | 1.0 | 0.9 |
| mix.loop | 33.0 | 30.7 | 22.8 | 125.5 | 0.9 | 0.7 |
| array.random | 25.6 | 18.9 | 15.9 | 20.3 | 0.7 | 0.6 |
| arith.square | 8.8 | 5.8 | 4.4 | 54.6 | 0.7 | 0.5 |
| arith.cube | 78.2 | 51.4 | 42.8 | 98.6 | 0.7 | 0.6 |
| arith.scale | 8.7 | 5.3 | 4.4 | 37.9 | 0.6 | 0.5 |
| branch.floats | 15.5 | 8.7 | 8.7 | 56.9 | 0.6 | 0.6 |
| branch.ints | 24.1 | 11.0 | 5.2 | 91.6 | 0.5 | 0.2 |
| branch.mixed | 24.4 | 8.0 | 5.1 | 56.0 | 0.3 | 0.2 |
| branch.logic | 40.1 | 10.7 | 8.6 | 83.1 | 0.3 | 0.2 |

Geometric mean over 39 programs: JIT 1.30 (repeated runs give 1.28 to 1.39), AOT 0.89 (0.85 to 0.89), interpreter 6.1. AOT is built
with `--run`; it was 2.80 before it had loops in registers. Clang keeps in registers what the pieces keep there, and removes the checks it sees twice. Its vectorizers are off:
they gained on one program (0.3 ms against 1.1) and lost on others (15 ms against 1.4, by gathering fields that are far apart).
Pointers to `$lib` functions are known only at run time: a loop finds again, on the way in, the function with the same declaration.

**Calls.** A small function called in a hot loop is copied into it: about 1 ns instead of 7, like LuaJIT. A function of numbers
that calls itself is compiled as a whole (DESIGN.md, section 3). In ms:

| | LuaJIT | ph JIT | ph AOT |
|---|---:|---:|---:|
| fib, integers | 13 | 16 | 13 |
| fib, doubles | 6 | 5.2 | 5.9 |
| tak | 8 | 5.3 | 6.0 |
| ackermann | 15 | 37 | 36 |
| gcd | 17 | 17 | 13 |
| sum to 10,000 | 14 | 23 | 24 |
| factorial | 3 | 6.7 | 6.7 |
| power | 23 | 20 | 17 |
| tree | 1 to 2 | 5.2 | 3.1 |
| tail call to itself, 20 million | 19 | 25 | 10 |
| tail call between two functions, 20 million | 18 | 145 | 136 |

Deep recursion that is a line (ackermann, sum) stays 2 to 3 times slower. Two functions that call each other are not
compiled as a whole yet.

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
What is left is a copy of ready-made code, without an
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
| one int | 1.0 | 5.1 | 1.8 | 30 |
| 13 arguments | 3.0 | 12 | 6.1 | 118 |
| a pointer | 1.0 | 3.5 | 1.5 | 36 |
| a struct by pointer | 1.0 | 3.3 | 2.0 | 47 |
| structs by value | 144 | 89 | 84 | 94 |
| text in and out | 53 | 90 | 94 | 92 |
| 1000 structs by pointer | 800 | 840 | 840 | 910 |

In a loop the piece calls C directly. The JIT writes the registers in use to memory before the call and reads them after it; clang
keeps them where C preserves them, so AOT is twice as fast. Structs by value and text are called from the normal version.

**What each optimization is worth.** One at a time turned off in the JIT, 86 programs: geometric mean, and the program that
loses most.

| | mean | worst |
|---|---:|---:|
| views: what a path finds is checked once | 1.39 | 4.7 |
| small functions copied into the loop | 1.22 | 28 |
| up to 4 versions of a loop | 1.15 | 35 |
| functions that call themselves compiled as a whole | 1.12 | 3.9 |
| variables that are names | 1.07 | 4.3 |
| `foreach` as a position | 1.07 | 2.5 |
| strings in registers | 1.06 | 5.4 |
| views on hashes | 1.04 | 1.4 |
| records written as literals | 1.03 | 2.8 |
| views on the elements of a layout | 1.03 | 1.7 |
| a fixed register for a variable of a function | 1.02 | 3.5 |

Removed, for they gave less than 1% on average: writes without checks after a read, results moved at once, copies of variables tracked,
views kept where branches meet, types guessed while parsing.

Two rules of PHP were dropped for clarity and speed (DESIGN.md, section 4), 5 million operations in the JIT:

| | before | now |
|---|---:|---:|
| `$i / 3`, was an int or a float depending on the values | 24 | 5 |
| `"123" == "1234"`, was a comparison of numbers | 205 | 8 |

Parsing plus code generation: about 2 µs per line. The executable is 0.85 MB, with the stencils inside.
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
