# ph: design

The name and the `.ph` extension are provisional.
Status: **[done]** runs today, **[decided]** settled but not written, **[proposed]** needs confirmation, **[open]**.

## 1. Rules of the project

- Simplicity and minimalism come first, in the code, the build and the number of files. Big files are fine.
- A header only where two files share something. Today: `src/ph.h`, `src/ph.c`, `build.sh`, `test.sh`.
- One mechanism serves many features. A new mechanism must remove more than it adds.
- Everything is in English. Dependencies are bleeding edge, but pinned.

## 2. Frames are data [done]

Calls between ph functions never use the C stack. A coroutine is a chain of frames in VM memory: function,
execution point, registers. Most requirements follow from this:

| Requirement | Why it becomes simple |
|---|---|
| Implicit async | Suspending = saving the execution point and moving to another chain |
| Saveable state | A suspended coroutine is data like any other |
| Code reload | Each frame knows which code it runs |
| Garbage collection | The roots are exact, no scanning of C stacks |
| iOS, Android | No assembly to switch stacks |

Native functions that call back into ph (`array_map`, `usort`) are written in ph. One case remains: a C library
calling a ph callback that suspends. It needs a separate native stack (fcontext), and that coroutine cannot be saved
until the C call returns.

## 3. One source, three forms [done on Windows x64]

Each operation is one inline C function in `ph.h`.

- **Interpreter**: one handler per operation, chained by tail calls. `Ins` holds the handler's address.
- **JIT**: `ph.c` is compiled a second time with `-DPH_STENCIL` to an ELF object, embedded with `#embed`. At startup a
  small reader finds the stencils; to compile a function, their bytes are copied and the operands filled in. The only
  effect is that `Ins.fn` now points to native code, so interpreted and native code mix freely.
- **AOT**: `ph build` writes C that calls the same functions with constant operands. The program's source is embedded
  and parsed again at startup to get constants and tables.
  Loops in registers are the same lists of pieces the JIT uses, written as C.

The JIT is x86-64 only for now; elsewhere the interpreter runs. iOS does not allow a JIT in distributed apps.
AOT needs Zig on the machine that builds, never on the one that runs.

### Loops in registers [done in the JIT and in AOT]

LuaJIT 3.0 plans the same principle: one definition for interpreter and compiler, to avoid semantic mismatches, through
a single executable IR (LuaJIT issue 1092). Ours is `op_X`.

- A hot loop gets a second version while it runs, for the types it has at that moment. It is made of **pieces**: the same
  `op_X`, compiled on local values of a known type. 6 integers or bools and 8 doubles stay in machine registers.
- The slow path of an operation means "leave": registers go back to the frame and the normal version runs the same
  instruction again. A piece writes nothing before leaving, so no state has to be rebuilt and no rule is written twice.
- The loop is entered only from its jump back, through `Ins.fn` of its first instruction. No machine code is patched.
- A loop that leaves too often, or changes types too often, goes back to the normal version for good.
- Inside: numbers and bools, conditions, `foreach`, `==` between strings, and **accesses**: a variable followed by up to 8
  keys that ends on a number or a string, whether it goes through arrays, layouts or both.
- **What is found along the path is a view**, made from the one before it: `$l`, `$l[$i]`, `$l[$i].pos`. It points to an element
  and to what is inside it: the elements of an array, a record, or the memory of a layout. All the accesses that begin with
  the same keys share it, so `$l[$i]` is checked once, however many fields are used.
- If its keys do not change in the loop, a view is made on the way in. Otherwise it is made where it is first needed, and
  again after one of its keys is written. Where a jump arrives, all of them are made again when needed. There is no
  limit on how many paths a loop mixes, except 24 views.
- A field of a record is looked for where the record seen when compiling had it, then by name.
- **A variable can be a name.** `$p = $l[$i]` and `foreach ($l as $p)` copy nothing in the loop: `$p` is a view that moves to the
  element. It is not counted, and becomes a value again on the way out, like a borrowed string. This holds only if the loop
  writes neither to `$p` nor to where it comes from; otherwise a real copy is needed and the loop stays out of the registers.
- A view cannot go stale, by construction: a piece never allocates, frees or separates an array. What needs that leaves
  the loop and comes back through the way in, which makes the views again. No rule about aliasing is needed.
- **Strings are borrowed**: since nothing is released inside a loop, a register holds the pointer without counting it. On
  the way out the strings are counted first, then what the variables held before is released.
- `foreach` on a packed array is a view plus a position in a register.
- **Small functions are copied into the loop**, methods and `ref` arguments included. The registers of a call are already a
  window above those of the caller, so instructions only shift and arguments are in place. Frames are made only when the loop is
  left inside a function. Not copied: functions that call themselves, more than 4 levels of calls, more than 64 instructions, `try`, closures with captures.
- **Calls to C** (`$lib.f()`) stay in the loop when arguments are numbers, handles, constant text or layouts. Everything that can
  fail is checked before the call, because a call cannot be repeated.
  The piece calls C directly, with the registers in use kept above the frame. In AOT this needs `--run`. A result of type `size_t`, `uint64_t` or pointer is not done yet.
- Not yet: concatenation, new arrays, native functions such as `count`, `state` variables, loops that contain a `foreach`,
  more variables than registers. One such operation excludes the whole loop, but not the loops inside it.
- **One list, two forms.** The compiler of loops makes a list of pieces: which one, on which registers, where it jumps. A piece is
  written once, in `ph.h`, and calls the same `op_X`. The JIT copies the machine code of the pieces; AOT writes the list as C, where
  they are inline functions on local variables, and clang optimizes the loop as a whole. What improves the list improves both.
  One function, `loop_ins`, knows for each instruction both the type of its result and its pieces; tables pair the operations with
  the pieces. Loops and whole functions share one allocator of registers, by the span in which a variable is needed.
- **AOT has no values to look at.** `ph build --run` runs the program first, with the JIT, and takes the lists it made. Without
  `--run` types come from what is declared and from what is assigned before the loop. A wrong guess costs speed, never the result:
  the way in checks, as in the JIT, and the normal code runs.
- What a list knows only for today (addresses, types, functions) is written as where to find it, and is filled in at startup.
- **A loop keeps up to 4 versions, in a chain**, one for each way the data was. Where the last cannot get in, the one before it
  tries, and in the end the normal code.

### Constants and shapes [done, all three forms]

- What is known when compiling is computed there, by the same `op_X`. If it is an error it stays for the program to run. A number
  on the left of a commutative operation or of a comparison moves to the right, where instructions have room for it.
- A record written as a literal is a constant with holes: it is copied, then the holes are filled.
- There are no hidden classes. A constant key remembers where it was found last: records made in the same way have it in the same
  place, so one comparison replaces the search. A wrong guess costs the usual search and nothing has to be undone.

Random programs, compared with the plain interpreter, found errors that the hand-written tests had missed.

### Specialization by types and shapes [done]

A loop is compiled for the types it finds, or that are declared. A function copied into a loop is specialized at each place that calls
it. Arrays with keys in a different order cost nothing. 2 million turns in the JIT:

| the same loop receives | always one | two in turn | before the chain | interpreter |
|---|---:|---:|---:|---:|
| int, float | 2 ms | 2 | 5 to 6 | 9 |
| two layouts | 1.8 ms | 1.8 | 32 | 30 |

Declared types are not needed for speed in the JIT, which sees the values. In AOT they do the work of `--run` where they are written.
In the interpreter the operation and the conversion are one instruction each, on the same register, and no conversion is made when
the result is already known to have the type. A declared Float costs nothing; a declared Int still has to check for overflow.

### Functions that call themselves [done, JIT and AOT]

- A function that calls itself, with parameters and variables that are only numbers or bools, is one list like a loop, from its
  first instruction to every `return`. Arguments go straight to the frame of the call, results come back in a register, and
  registers are shared by variables that are not needed at the same time.
- It uses the machine stack, but nothing outside ever sees it: when an instruction has to leave, every native call returns, each one
  writing the frame of the function it had called, and the normal version goes on from a complete stack. So errors, `try` in the
  callers and, later, coroutines need no special case.
- Depth is limited, and the end of the stack is the usual error.
- A call to itself in `return` starts the function again, as a loop.
- Not yet: arrays, strings, `ref`, `try` and captures inside such functions; two functions that call each other.

Not proposed: hidden classes, or versions for every combination of types.

## 4. Language

**Conversions [done]**, as in PHP 8: `"10" + 5` is `15`, `"abc" + 1` is an error, `0 == "abc"` is false, an int that
overflows becomes a float. Two rules are ours:
- `/` always gives a float: `6 / 2` is `3.0`, equal but not identical to `3`. `~/` divides integers and rounds toward
  zero, so that `($a ~/ $b) * $b + $a % $b == $a`. `//` was taken by comments.
- `==` between two strings compares the text: `"10" == "1e1"` is false. Between a string and a number it converts:
  `"10" == 10` is true. `<` and `<=>` still compare two numeric strings as numbers.

**Arrays [done]**: one type, list and hash together, ordered, copy-on-write. Missing paths read as `null`; missing
levels appear when written. Writing into a scalar is an error. A variable that is never assigned is a parse error.

**Syntax [done unless noted]**: `$x`, `.`, `~`, `??`, `foreach … as`, `fn` for every function, `=>` bodies, destructuring,
`<? ?>` and `<?= ?>`, optional `;`. Closures copy the outer variables they use. Differences from PHP to know about:

- in a string, `$x` inserts only the variable; paths need braces: `"{$x["a"]}"`;
- named functions are declared at file level;
- `foreach` always sees the array as it was at the start.

**Tail calls [done]**: `return f(...)` takes the place of the function that runs it, in all three forms, so recursion of this kind
has no depth. What follows from it:
- a function that calls itself forever this way hangs, it does not end with an error;
- the functions replaced are not there to be seen by whoever looks at the stack;
- it stays a normal call inside `try`, in a function with `ref` parameters, in the body of a file, when what is called is C or
  native, and for `$this.f()` inside a method.

**Not written yet**: `match`, `finally`, named arguments. Errors are arrays with `type`, `message`, `file`, `line`.

### Types, memory, files [hypothesis; a first version runs in all three forms]

Try it: `examples/08_shop.ph`, `09_particles.ph`, `10_site.ph`, `tests/types.ph`. Not written yet: `persist`,
`include` of a path computed at run time, states with a type, flexible arrays and bit fields in layouts, calling a ph
function kept in a field with `$x.f()` (use `$x["f"]()`), reading bytes as a layout. In loops in registers a field is at a
known offset; elsewhere it is looked up by name, at twice the cost of an array (STACK.md).

There are no classes. Four words, each with one job; none requires the others.

| Word | Defines |
|---|---|
| `fn Name.method()` | a behaviour. The name exists as soon as it is used |
| `typedef Name = Memory: A, B` | where to take more methods from, in order, and at most one memory. Both parts are optional |
| `memdef Name { ... }` | a memory layout: C declarations plus `any`, a ph value. Only memory, no methods |
| `require "file" as Name` | the names of another file, ph or C header |

```php
memdef XY { double x, y; }        // as in C, a layout comes before the layouts and the typedefs that use it
typedef Vec2 = XY: Printable
fn Vec2.len() => ($this.x ** 2 + $this.y ** 2) ** 0.5
$v: Vec2 = ["x" => 3, "y" => 4]
```

1. `.` reads fields and calls methods: `$u.name` is `$u["name"]`. `~` concatenates.
2. A type belongs to the value and follows it. Methods: the type itself, then its list, depth first, then the base type
   (`Str`, `Int`, `Float`, `Bool`, `Array`, `Function`). The first found wins.
3. `$v: T` and `fn f($v: T)` keep the variable a `T`: whatever is assigned is converted. `fn f(): T` converts the result. By name into a layout; missing
   fields are zero, unknown ones become extra fields; a list fills the fields in order. A scalar is an error.
4. Fields of a layout are C memory, converted as PHP does; what does not fit is an error, never cut.
5. Extra fields belong to a whole value, in a table made only when needed. A nested struct or an element of `Vec2[1000]`
   cannot have any: C may move them, and the extras would stay behind.
6. **Everything is copied on assignment.** `ref` exists only on arguments, in the definition and in the call:
   `add(ref $list, 5)`. The value moves into the function and back when it ends, also after an error. No value can hold a
   reference, so there are no cycles and no cycle collector, and every value can be saved as it is.
7. `$this` is an implicit `ref`. A method that does not write it leaves shared arrays alone.
8. `state $x = 0` at file level is shared by all the functions of the file; `persist` will be the same, on disk.
9. A name belongs to the file that defines it. `as` only chooses what the file that requires it calls it, so a type is
   the same type for everybody. Without `as` the names enter the file directly; a clash is an error.
10. `require` runs a file once, at file level; `include` runs it every time and gives it a copy of the variables of the
    caller. Paths are relative to the file that contains them.
11. A C header only describes: layouts, constants, signatures. `lib("SDL3", SDL)` loads the library. See section 10.

## 5. Memory

**Reference counting [done]**, not atomic. It is also what makes copy-on-write cheap: count 1 means modify in place.
Temporaries are released by instructions the compiler emits, and every test fails if one block is left at exit.

**Arrays [done]**. Packed while keys are 0..n-1; otherwise entries in insertion order plus an index of chains, as in PHP 7.
Integer keys are mixed before indexing, or multiples of a power of two would share a chain. Literal strings exist once,
so a literal key is found by comparing addresses; a key found by content takes the address it was looked up with.

**Free registers never own memory**, and the stack starts zeroed: a call only clears variables, not temporaries.

**No cycles, no collector.** Arrays, closures and layouts copy by value and `ref` cannot be stored, so no value can
contain itself. Memory reached through C pointers is the program's own business.

**Last use moves [proposed]**. When a variable is read for the last time, move it instead of copying: fewer counter
updates and more in-place writes. This is the useful idea behind V's autofree and Koka's Perceus. V itself has nothing
else for us: its default collector is Boehm (conservative), and its documentation still calls autofree a work in
progress.

## 6. Async [decided]

I/O suspends only the current coroutine; there is no `async`/`await`. Tasks switch only on I/O, waits or `yield`, so code
between two I/O operations is atomic. A child task does not outlive its parent unless `spawn detached`.

## 7. Code: loading, versions, reload [decided]

**No AST is kept.** A file is parsed whole, turned into bytecode, and the tree is thrown away. Parsing and code
generation take about 2 µs per line (100,000 lines in 0.2 s), so incremental parsing, lazy trees and a bytecode cache
on disk would all be code with nothing to gain. What is lazy is loading: a file is parsed at its first `include`.

**A program version is a table of function slots.**

1. Each named function has a slot number. `CALL` reads the slot from the version the current task holds.
2. When a file changes, only that file is parsed. A syntax error is reported and the running version stays.
3. The slot table is copied, the changed functions replaced, and the new table published with one pointer write.
4. New tasks take the new table; running ones keep theirs. A version is freed when no task or closure holds it.
5. Endless tasks move to the new version explicitly, with `reload_point()`.

Today calls bind directly to the function; the slot is one more load per call.

**Watching files.** Watch only the *directories of the files that are loaded*, never a recursive tree: the same code on
every system, no recursion on Linux, few handles. After an event wait 50 ms, then compare the hash of the content: a
touch or a double save does nothing. If the system reports lost events, hash all the loaded files again.

## 8. Durable state

One serializer, written by us, is used for everything that leaves memory: step results, `persist`, messages between
threads, snapshots. It walks values keeping shared references; functions are written as (source hash, index).

One SQLite file, four tables:

| Table | Content |
|---|---|
| `job` | id, function, arguments, source hash, status, wake-up time, result |
| `step` | job, sequence number, name, result |
| `persist` | name, value |
| `code` | source hash, source text |

`code` keeps old sources only while a job refers to them. Compiling is deterministic, so source plus ph version is
enough to rebuild the exact bytecode: no bytecode format to keep compatible. AOT already relies on this.

**Steps, as in DBOS [decided, first].** The result of each `step` is written to the journal. After a crash the function
runs again from the top and completed steps return the saved result.

- A step runs **at least once**: a crash between the effect and the write repeats it. `step_key()` is stable across
  attempts, to be passed to external services. "Exactly once" only holds if the step writes to the same database.
- Code outside steps must be deterministic. If name or order do not match the journal, the job stops with an error.
- A job continues on the source it started with; moving it to new code is explicit.
- Writes go to one thread, which groups all pending steps in one transaction with `synchronous=FULL`. A coroutine resumes
  only after its step is on disk.

**Snapshots of suspended coroutines [proposed, later].** Section 2 allows saving the frames themselves, so a job would
resume where it was, with no replay and no determinism rule. In exchange it only resumes on the same source, and live
resources (sockets, C pointers) must be reopened. Same serializer, same tables.

## 9. Components and OS APIs [decided]

| Need | Choice | Why |
|---|---|---|
| Event loop, sockets, files, processes, DNS | **libuv** | IOCP, epoll, kqueue already solved on all five systems |
| Readiness of foreign sockets (curl, libpq) | `uv_poll` | On Windows it uses AFD underneath |
| `afd.sys` directly | **No** | Undocumented, Windows only, and libuv already pays that price |
| `io_uring`, `IoRing` directly | **No** | A second I/O path to maintain; only with a measured gain |
| File watching | `uv_fs_event` on directories | See section 7 |
| Timers | `uv_timer` | |
| Embedding in a foreign loop | One waiting thread that wakes the host | libuv has no loop descriptor on Windows |
| Executable memory | `VirtualAlloc`/`VirtualProtect`, `mmap`/`mprotect` | Direct: a few lines |
| Journal and local database | **SQLite** | One file, transactional, and users want it anyway |
| Serializer, arrays, strings, JSON, parser | Ours | They work directly on our values |

The rest of ph sees libuv through a handful of functions (wait for a socket, a file, a timer, a wake-up), so replacing it
later touches one section of one file.

## 10. FFI [first version done]

```php
require "sqlite3.h" as Sql
$s = lib("sqlite3", Sql)                          // or lib("m", "double hypot(double, double);")
$s.sqlite3_open(":memory:", ref $db)
if ($s.sqlite3_step($q) == Sql.SQLITE_ROW) echo $s.sqlite3_column_text($q, 1)
```

- **A library is an ordinary array**, name => function. `$s.f(...)` calls it without a `$this`.
- **What C may write needs `ref`**; a pointer to `const` takes the value. So a signature says the same thing in both
  languages, and copies made before the call never change.
- Arguments convert as everywhere: an array becomes a struct by name or in order, a list becomes a C array, text goes to
  `char *`. Structs pass by value too. A pointer that comes back is an address, an int; `char *` is copied into a string,
  and `cstr($address)` does the same by hand. A string given with `ref` must be as long as what C writes in it.
- **No libffi and no generated code.** One C call with room for every register and 16 words of stack fits all signatures,
  because a function only reads the arguments it knows and the caller cleans up. The same code serves the three forms.
- **Headers**: our own preprocessor and declaration reader. No system headers: a missing `<file>` is ignored and the usual
  types are built in. A declaration it cannot read is skipped, and using what it defines is an error: never a wrong layout.
- An executable contains the headers it read, and reads them again for the machine it runs on.

Not written yet: C calling ph (callbacks), bit fields, `long double`, reading a struct at an address, structs by value on
ARM64, `blocking` calls on a thread pool.

## 11. Embedding and threads

No global state except the JIT's code area, to be moved into a shared context before threads arrive.
**One VM per thread, no shared memory [proposed]**: counters stay non-atomic, with no locks and no global collector. VMs
exchange messages through the serializer. The host keeps its own loop: `ph_pump(vm, ms)` runs for a limited time and
returns, `ph_next_deadline(vm)` says when to call again.

## 12. Batteries

What counts is the feature, not the library.

| Core | How |
|---|---|
| Regex | PCRE2 |
| HTTP client, WebSocket | libcurl + nghttp2 |
| HTTP server | llhttp + nghttp2 |
| TLS | OpenSSL; evaluate mbedTLS for mobile |
| Passwords, encryption | libsodium |
| Compression | zlib, zstd, brotli |
| Dates | timelib, if it works well outside PHP |
| UTF-8, case, normalization | utf8proc or small tables, not ICU |
| CSV, base64, URL, query strings | In ph where possible |

Optional modules, linked only if used: Lexbor (HTML, CSS selectors; first candidate), libpq, libzip, libxml2, image
codecs, ICU, ngtcp2 + nghttp3, libssh2, a webview. MySQL and Redis protocols can be written in ph.
Left out: oniguruma, libffi, libiconv, openldap, mpir. Licenses and sizes are checked before anything goes in.

## 13. Roadmap

A step is finished when its examples run in all three forms.

1. Engine, parser, arrays, closures, errors, templates, JIT, AOT. **Done**, except the gaps in section 4.
2. ARM64 stencils. Linux x64 is done.
3. Types, layouts, `ref`, `state`, `require` (first version done); `finally`, `match`.
4. Async on libuv, HTTP client and server (`04`, `05`).
5. Version table, watcher, reload (`05`).
6. FFI (`06`, first version done): callbacks. Embedding.
7. Serializer, `step`, `persist` (`07`).
8. Mobile, optional modules, snapshots.

## 14. Open questions

1. A name with no methods that looks like a type is an error only if nothing defines it: `fn Usr.greet()` is not noticed.
2. One VM per thread with no shared memory?
3. Declared base types, `$x: Int`, convert as the fields of a layout do and fail on what does not fit: `"12"` and `2.9` become ints,
   `"abc"` is an error, `null` is 0. Or should they refuse any other type?
4. Automatic HTML escaping in templates, for example `<?~ ?>`?
