# Working on ph

For whoever takes over, person or program. [README.md](README.md) says what ph is, [DESIGN.md](DESIGN.md) how each part works and why it is so, [STACK.md](STACK.md) how fast it is.
Read section 1 of DESIGN.md, then only the section of what you are going to change: the reasons and what was tried without success are there.

## Rules

- **Small first**: code, design, build, number of files. Big files are fine. A new mechanism must remove more than it adds. A practice is not followed because it is famous.
- **One source, three forms**: an operation is one C function, `op_X` in `src/ph.h`. Interpreter, JIT and executables come from it. Never write what an operation does a second time.
- **Libraries of others are never changed**: no patches, not even a line from the recipe. The bridge is short. A library is taken if it is famous, maintained and used by important projects; official static archives if there are for every system.
  What it cannot do that way, ph does not have. Each choice is weighed alone: speed against lines, size and upkeep, with numbers.
- They are static and bound in C, never through the FFI. Their build systems are not used, except cargo for Rust.
- **The library is that of PHP**: same names, arguments, results. When in doubt run PHP and compare.
- No `if Windows` or `if command line` scattered around: one mechanism for all, that of libuv where there is one. libuv is a library that was added, not "the loop": ph runs without it.
- One program (`Vm`), many threads (`Th`), never a VM for each thread. What is shared goes through a channel or `lock`.
- Everything here is in English, in plain words. A comment says why, or what is not seen from the code.
- One `Taskfile.yml`, no other build files, no variables of the environment to set. Only `task` is required. Versions are the latest, and pinned.
- When something is slow because of what the language means, do not change the meaning: say what it costs and what else could be done. The owner decides on the language, on libraries and on anything visible.

## Where things are

| | |
|---|---|
| `src/ph.h` | values, arrays, counters, frames, and every operation |
| `src/ph.c` | everything else of the engine, in this order: memory, strings, arrays, types, calls to C, coroutines and the loop, threads and channels, lexer, parser, C headers, bytecode, interpreter, JIT, AOT, embedding, `main` |
| `src/ir.h` | the optimizer: reads the IR that clang gives for the operations, makes x86-64, or C for executables |
| `src/micro.h`, `src/micro.c` | the small pieces of machine code that it puts together, compiled by clang |
| `src/stdlib.c` | the library without dependencies: text, arrays, numbers, JSON, sort |
| `src/stdlibx.c`, `src/stdlibx.rs` | the library over the sources of others, in C and in Rust. Only with `PH_X` |
| `tests/` | `x.ph` and what it must write, `x.out`. Some `.out` are of programs in `examples/` |
| `bench/` | the same programs for ph, LuaJIT, Bun and PHP |

Sections begin with `// ----`: `grep -n "^// ----" src/*` is the index. `build/`, `out/`, `deps/`, `tools/` are made by the build and are not in git.

**Written here and not by a library**, so to be kept up here: JSON, sort, `serialize`, `sprintf`, random numbers as in PHP, floats as text (Schubfach), WebSocket, the rules of YAML over libyaml, the streams, the HTTP server around its parsers.

## Commands

| | |
|---|---|
| `task` | builds `out/ph`. The first time it takes everything from the network; then about 20 s |
| `task test`, `task test ONLY=json` | each test in the interpreter and in the JIT; `ONLY` is how the name begins |
| `task test-aot` | the same as executables: 7-10 minutes, touch nothing meanwhile |
| `task TARGET=aarch64-macos` | for another system; also `x86_64-linux-gnu.2.28`, `aarch64-linux-musl` |
| `task bench ONLY="lib web" TIMES=3` | the measures, all of them in 6 minutes. Nothing else may run |
| `out/ph --nojit x.ph` | only the interpreter |

The library in C of `tests/ffi.c` is compiled by `task test` for the computer it runs on: to try another system compile it for that one too.

Before `main` is pushed: `test` on Windows and on Linux, `test-aot`, the build for the other systems. `main` is what the remote Taskfile builds, so it must always build. A running `ph` keeps its file busy on Windows.

## How to

- **A function of the library**: `STD(name) { … }`, with `v` the arguments and `th` the thread, and a row `{"name(int $x, ?string $y = null): bool", f_name}` in the table at the end of the file: arguments arrive already converted. `!` before the name says that it is not pure:
  without it the optimizer may compute it once, or never. `RAISE("ValueError", …)` for an error. What waits must stop only its coroutine: see "What waits, and where".
- **An operation**: `op_X` in `ph.h` and where the bytecode is made in `ph.c`. The JIT and executables have it by themselves; the optimizer too, if clang's IR for it has nothing new, otherwise `PH_IRWHY=1` says what it did not understand.
- **A library of others**: a task that calls `lib` in `Taskfile.yml` with its files, a line in `LIBS`, the bridge in `stdlibx.c`; in Rust a dependency in `rustlibs` and a few lines in `stdlibx.rs`. All the Rust is one archive. Then why that one, in "The libraries of others".
- **A library that a program adds** is not our matter: `lib()` and its header are enough. `examples/12_telegram.ph` takes a ready one from the network, checks it and talks to it, in 40 lines.
- **A test**: the output must be the same at each run and on each system, and come from PHP when PHP has the thing.

## The optimizer

It is where a mistake costs most: a wrong assumption is a wrong result in someone's program, without any message.

- After each change, besides the tests, run random programs, JIT against `--nojit`: loops, arrays, records, strings, calls, and compare what they write. They found what no test had.
- `PH_IRWHY=1` says what was compiled and why not, `PH_IRLOG=1` shows it, `PH_IRMAX=n` stops after n pieces, to find by halves which one is wrong.
- A counter is not touched by hand: `ph_up`, `ph_many`, `ph_less`, `ph_down` are what the optimizer knows. A count from `FOREVER` up is of something never freed, or shared between threads (`SHARED`).
- What it reads from a structure it may read before the check that allows it: unused places must be zero.
- x86-64 only. On ARM64 the interpreter and executables run.

## Where it stands

Done: the language in its three forms, FFI both ways, coroutines, threads, channels, workers, HTTP/1-2-3 and WebSocket servers, and the library listed in "The libraries of others".

- `state` is switched off in the whole language until it is designed again, so `examples/07_durable.ph` does not compile.
- Not begun: reload of code, a public header for who embeds ph, a profiler, Android and iOS, the JIT on ARM64.
- Missing in the library: `openssl_*`, `hash_hmac`, sodium, most of `mb_*` and `iconv`, UDP, `unpack`, SimpleXML; Postgres, MySQL and Redis.
- Tests never ran on macOS and on ARM64, it only compiles there.
- No licence has been chosen; TinyCC inside is LGPL 2.1.
- Known slow points are in STACK.md, "Where it is slower than Bun".

## Git

`main` only, public. Small commits, whose message says what changes for who uses ph and why. Author `ph <ph@localhost>`. No names of people, of tools that wrote the code, of computers or folders: look for them before each push.
