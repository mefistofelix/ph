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

## 3. One source, three forms [done on x86-64, Windows and Linux]

Each operation is one inline C function in `ph.h`, `op_X`. Nothing else says what an operation does: clang compiles it in three
ways, and every form of the program comes from one of them.

| `op_X` compiled as | gives |
|---|---|
| C, chained by tail calls | the **interpreter**: `Ins` holds the address of its handler |
| machine code to be copied (`build/stencil.o`) | the **plain JIT**: the bytes of each operation, with the operands filled in |
| clang's own IR, as text (`build/ir.ll`) | the **optimizer** (`src/ir.h`), whose result becomes machine code in the JIT and C in an executable |

- All of them do `pc->fn(vm, r, pc)`, so interpreted, copied and optimized code call each other without knowing it.
- `ph build` writes C: every function as calls to `op_X` with constant operands, and its hot parts as the optimizer left them. The
  source of the program is embedded and parsed again at startup, to get constants and tables.
- The JIT is x86-64 only for now; elsewhere the interpreter runs. iOS does not allow a JIT in distributed apps.
  AOT needs Zig on the machine that builds, never on the one that runs.

LuaJIT 3.0 plans the same principle, one definition for interpreter and compiler (LuaJIT issue 1092). There the common definition is a new
IR; ours is C, and clang makes the IR.

### The optimizer [done, JIT and AOT]

It knows almost nothing about ph: which kinds of memory never overlap, and which registers an instruction reads. It sees loads,
stores, tests and calls of C, and follows six rules:

1. Variables, arrays and fields are memory. What is known of memory is not read again, and what is written waits until somebody can look.
2. What is known follows the ways through the code. Where two meet, only what both know stays.
3. A loop has one turn of its own before it. What does not change is found there, and the loop begins knowing it.
4. A way never seen is an exit. It is added when it turns out to be used.
5. What is not understood is called as it is, after writing everything back; what it may have changed is forgotten.
6. A value without a register stays in memory.

What other engines do with a pass each follows from these: checks made once, headers of arrays read once, fields without a search,
counters of copies that cancel out, small functions copied into the loop, strings that are not counted.

**To make something fast, its common path is written inside `op_X`** and the rare one is a call. The optimizer is not touched.
Calls to C are an example: the simple ones are a few lines of the operation (`c_easy`), and all three forms got them at once.

- **A region** is what is compiled as a whole: a loop, or a function, or what comes after a call up to the next loop. Functions
  that call themselves or each other need no case of their own.
- **What it compiles for** is what it sees. When a region is hot, its operations run once step by step, in the IR, noting which ways they
  take. Up to 4 versions are kept, one for each kind of data met on the way in.
- **An exit** puts registers back in the frame and goes on in the plain code, at the same instruction. One used often gets its code.
- **A field costs one comparison.** Records made in the same way share the list of their names (section 5). That address, and the place where
  a constant key was found last, are numbers for the optimizer: checked once, all the fields are in known places.
- **A record that does not outlive its turn is not made.** A block just taken from the free ones is known to nobody else until its address is
  written where others look: until then its writes wait like those of a variable, and if it is free again before, they are dropped. There is no
  analysis for this: taking and giving back are written in the operations (`LIT`, `dispose`), and rule 1 does the rest.
- **Values help.** No array holds itself, so the counters of a record and of what is in it are never the same memory, and those that go up
  and down in the same turn are not written.
- **Machine code**: `src/micro.h` is a table of about 80 small operations in C. Clang compiles each one for every choice of registers, so
  there is no encoder: allocating registers is choosing which one to copy. Nothing there is about x86 except a few shifts.
- **Executables** have no values to look at. `ph build --run` runs the program first and takes what it saw. Without it, a **dry run** takes its place.
  Every instruction is executed, by the same C, in the order they are written and not in that in which they would run, on whatever values come by; a loop goes
  round as long as it shows something new. What is seen there (types, shape of records, which function a name is) is noted as if it had run. Nothing gets
  out: a builtin that would touch the world gives an example of what it returns (the table of builtins says which), C libraries are not opened, output is
  thrown away, and what nobody can know stays unknown. It takes about 0.1 seconds. A wrong guess costs speed, never the result: the same tests are
  there, and the plain code runs.
- What is an address in this process is written as how to find it, and is found at startup.

Known limits: a record kept in a variable and replaced at every turn by one made from it is still created (two blocks that take turns); without `--run`,
an executable knows nothing of values that come from outside, such as what a file contains.

Random programs, compared with the plain interpreter, found errors that the tests written by hand had missed.

### Constants and types [done, all three forms]

- What is known when parsing is computed there, by the same `op_X`. If it is an error it stays for the program to run.
- A record, a short list or a small layout written as a literal is a constant with holes: it is copied in line, then the holes are filled.
- Declared types are not needed for speed in the JIT, which sees the values. In executables they do the work of `--run` where they are written.
  In the interpreter the operation and the conversion are one instruction each. A declared Float costs nothing; a declared Int still
  has to check for overflow.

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
function kept in a field with `$x.f()` (use `$x["f"]()`), reading bytes as a layout. In code that is optimized a field is
at a known offset; elsewhere it is looked up by name, at twice the cost of an array.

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

**Arrays [done]** have three forms, and change by themselves. A **list** while keys are 0..n-1: only values. A **record** while keys are up to 15
strings: the same values, and a pointer to the names, which all the records made in the same way share; a new name is the next one
of that list, or the list is copied. Anything else is a **hash**: entries in insertion order plus an index of chains, as in PHP 7. Small lists and records are one
block, values included.
Integer keys are mixed before indexing, or multiples of a power of two would share a chain. Literal strings exist once,
so a literal key is found by comparing addresses; a key found by content takes the address it was looked up with.

**Small blocks** are taken from the system 16 KB at a time and kept by size: free ones are lists that the operations use directly. They go back
to the system when the VM ends.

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
| Who waits, and in what order things run | **Ours**: a list of sources | It has to live with loops of others: GUI, libraries, what comes later |
| Our own I/O: sockets, timers, processes, pipes, console, DNS, files, directories | **libuv** [proposed], as one of the sources | Solved on all five systems; about 200 KB |
| Sockets of other libraries (curl, libpq) | `uv_poll` | Readiness; on Windows it uses AFD |
| C calls that block | A pool of ours, that starts when it is first used | The one of libuv has 4 threads for the whole process: a slow call would stop files and DNS |
| `io_uring`, `IoRing` | **No** | A second I/O path to maintain; only with a measured gain |
| Executable memory | `VirtualAlloc`/`VirtualProtect`, `mmap`/`mprotect` | Direct: a few lines |
| Journal and local database | **SQLite** | One file, transactional, and users want it anyway |
| Serializer, arrays, strings, JSON, parser | Ours | They work directly on our values |

**One model: something is ready, then we read or write.** Nobody else holds a buffer of ours, so a coroutine can be cancelled at any time and
its state can be saved.

**A loop is a source [proposed].** Whatever has something to wait for gives three things, the same on every system, and libuv is one like the others:

```c
typedef struct { void *x; Handle (*handle)(void *); int (*deadline)(void *); void (*run)(void *); } Source;
```

what it waits on (a descriptor, or a HANDLE), when its next timer ends if it has one, and: go on without waiting.

**Everything is on the main thread [decided].** There is one wait, for all of them: who gets ready does its work, then we wait for any of them again.
**Only events make them take turns**: no time slices, no timer that goes to look. A deadline is an event too, a `sleep` that ends, and with no timers there is none. No
thread waits for us, because on macOS, iOS and Android the main one is all a GUI gives. On Unix the sources and the next deadline go in one descriptor of
ours (an epoll or kqueue inside another, `timerfd` or `EVFILT_TIMER`); on Windows they are a list of handles, one of them a high resolution timer.

| Who owns the main thread | Who waits |
|---|---|
| Nobody else | We do |
| Win32 | We do, with `MsgWaitForMultipleObjectsEx`: messages and handles together |
| macOS, iOS | Its run loop: `CFFileDescriptor` in the common modes. **Not working yet**: with a kqueue inside ours it woke twice, then never again |
| Android | Its looper: our epoll with `ALooper_addFd` |
| GLib, Qt, any loop that takes a descriptor | That loop |

One adapter for each row, a few lines. Any other host calls `ph_run` when our descriptor is ready.

How something of a library makes our descriptor ready. There are four ways, and in all of them the main thread is only woken by something that happened.

| The library | What we put in our descriptor | Example |
|---|---|---|
| has a loop, and shows its descriptor | that descriptor | libuv, any epoll or kqueue |
| has no loop: it says which sockets to look at, and when to call it | its sockets, through `uv_poll`, and its deadline | curl (`curl_multi_socket_action`), libpq, c-ares |
| shows nothing: it has threads of its own, or it blocks | the bell, that `ph_done` rings from any thread | tokio, Turso, audio, a `blocking` call |
| never tells: no descriptor, no callback, no call that waits | the same bell: a thread of the pool calls it every few ms, and rings when there is something [decided] | few, and old |

**One function for all: `ph_done(ticket, value)` [decided].** A program uses many libraries at once, each with its own way; all of them end in one queue, and who takes from it does
not know who rang. It puts the value in the queue and calls `wake`, the function that was given to `ph_new`, from any thread.

**ph does not depend on libuv, nor on having an event loop [decided].** This is all that ph and who uses it say to each other:

```c
typedef struct { void (*wake)(void *x); void *x; } PhHost;  // called from any thread: make the main one call ph_run
Ph  *ph_new(const PhHost *host);                            // NULL: there is no loop
void ph_run(Ph *);                                          // the main thread: goes on with the coroutines that can
void ph_done(Ph *, PhTicket, PhValue);                      // any thread: this happened
```

| Who uses ph | `wake` | There and back, µs: Windows, Linux |
|---|---|---:|
| the `ph` command, with its library over libuv | `uv_async_send` | 6 to 9, 42 |
| a GUI, without libuv | `PostMessage`, `g_idle_add`, `CFRunLoopSourceSignal` | 11 to 12, 43 |
| a program with a loop of its own (a game) | none: it calls `ph_run` once in each turn | its turn |
| who only runs scripts | none, and never calls `ph_run` | |

libuv is a library like the others: it calls `ph_done`, and only the `ph` command links it. Without a loop a function that would suspend, like `sleep` or reading a socket, just blocks [proposed]:
the same script runs in both. The queue is a list with one atomic pointer: no lock, no code for each system, 19 lines that were compiled without libuv.

libuv alone has nothing the same as `ph_done`. One `uv_async_t` for each wait, with the value in it, would need no queue, but many calls on a handle become one (of 100,000 the loop saw 4,297 on
Windows and 124 on Linux), so it is no good for a callback that is called again and again; and on Linux each ring looks at all the handles: 340 µs with 50,000 waiting, against 44 with the queue.

With libuv, the handle of `uv_async_send` must never be `uv_unref`: with nothing else active `uv_run` does not read it, the descriptor stays ready for ever, and the main thread runs for nothing.

Six libraries at once on Windows and in GTK (a socket, timers of a second loop, a process, a callback on the main thread, one from 4 threads, one that is only looked at by the pool), 110,091 events:
none lost, twice, or out of order, all on the main thread; the GUI waited 11 ms at most in GTK, 32 on Windows, where its own timer takes 16.

**A callback of ours, given to any library [proposed].** The function that C receives is always the same, and does one of three things:

| Who calls it | What it does |
|---|---|
| the main thread, during a call of ours (`qsort`) | runs the ph function at once; it cannot suspend |
| another thread, and nobody wants a result | copies the arguments, puts them in a queue, rings, returns. No ph code on that thread |
| another thread, and the library wants a result, or passes a pointer that is only good now | the same, then that thread waits for the answer of the main one |

- One ring for all that is in the queue. The main thread takes 512 of them, then the GUI has its turn: without this limit threads that never stop kept it for hundreds of ms.
- A ticket has a number that changes each time it is used: completed twice, or when nobody waits any more, it is ignored.
- **It gets stuck in one case**: the main thread is inside a C function, that waits for a thread, that waits for an answer from ph. That function must be called with `blocking`.
- A library that wants all its calls from the same thread gets one of the pool for itself.

1. **What a source calls never runs ph code**: it only marks a coroutine as ready, and it runs when all sources are done. `uv_run` cannot be inside itself,
   while a coroutine may open a dialog, that has a loop inside: there `ph_run` is called again, and the other coroutines go on (on GLib with `g_source_set_can_recurse`).
2. The next deadline is set *before* running coroutines, for the same reason.
3. After a few turns it goes back to the GUI even if there is more to do, and leaves our descriptor ready, to be called again.
4. While a window is moved, or a menu or a dialog is open, Windows is in a loop of its own, that hands over to the window: `WM_ENTERIDLE` when a menu or a dialog has nothing
   to do, `WM_ENTERSIZEMOVE` and `WM_WINDOWPOSCHANGED` when a window is moved. There we do the same wait as always, until there is a message for that loop.
5. **A synchronous call stops everybody [decided]**: `MessageBox`, a file dialog, any C function that returns only when it is over. Use the asynchronous form, or `blocking`.
6. Every call from the GUI into ph, such as the handler of a click, ends with `ph_run`: libuv tells the kernel about a new socket only when it runs, so without it nobody
   would ever be woken. And `uv_update_time` comes before starting a timer, or a `sleep` counts from the last time libuv has run.
7. When nobody waits for anything it returns; libuv with nothing to do says 0 and not "for ever", so it has to be asked first.

**Threads only for what blocks**: a C function called with `blocking`, and the ones of libuv for files and DNS. They start when they are first used, never run ph
code, and complete a ticket with `ph_done`. So does a library with threads of its own.

- At most 62 sources on Windows. They are loops, not sockets.
- On Windows libuv shows no descriptor, but the queue it waits on is a field of `uv_loop_t`, and a queue can be waited on like any handle. This is not documented.

Tried with one source file and libuv 1.52.1 as it is, on Windows in a window and on Linux in the main loop of GLib: two loops that do not know each other, a
process, a coroutine that opens a dialog (a loop inside) while the others go on. One wait in 300 ms with nothing to do. One byte back and forth, in µs:

| | Windows | Linux (WSL) |
|---|---:|---:|
| libuv alone | 35 to 36 | 43 to 44 |
| everything in the loop of the GUI | 38 to 39 | 44 to 47 |
| the same, with a thread that waits | 44 | 58 |

Rule 4 on Windows: with a window being moved, a menu or a dialog, a wake-up from another thread is seen after 10 to 150 µs. Tried by moving with the keyboard, not with the mouse.
Android was not tried.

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
- **No libffi and no code for each signature.** One C call with room for every register and 16 words of stack fits all signatures,
  because a function only reads the arguments it knows and the caller cleans up. On Windows the call is that of Linux too: what Windows wants
  is only a matter of which registers. `C_CALL` in `ph.h` is that call, for the three forms: the interpreter fills the registers from memory;
  the optimizer has the arguments already, puts each where it goes and copies the same call in place, so a small function costs what it
  costs in C, plus the checks on what it is given.
- **Headers**: our own preprocessor and declaration reader. No system headers: a missing `<file>` is ignored and the usual
  types are built in. A declaration it cannot read is skipped, and using what it defines is an error: never a wrong layout.
- An executable contains the headers it read, and reads them again for the machine it runs on.

Not written yet: C calling ph (callbacks), bit fields, `long double`, reading a struct at an address, structs by value on
ARM64, `blocking` calls on a thread pool.

## 11. Embedding and threads

No global state except the JIT's code area, to be moved into a shared context before threads arrive.
**One VM per thread, no shared memory [proposed]**: counters stay non-atomic, with no locks and no global collector. VMs
exchange messages through the serializer. The host keeps its own loop, if it
has one, and gives `wake` to `ph_new`. See section 9.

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
2. JIT on ARM64. Linux x64 is done.
3. Types, layouts, `ref`, `state`, `require` (first version done); `finally`, `match`.
4. Async on our loop and libuv, HTTP client and server (`04`, `05`).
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
