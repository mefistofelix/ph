# ph: design

The name and the `.ph` extension are provisional.
Status: **[done]** runs today, **[decided]** settled but not written, **[proposed]** needs confirmation, **[open]**.

## 1. Rules of the project

- Simplicity and minimalism come first, in the code, the build and the number of files. Big files are fine.
- A header only where two files share something. The engine is `src/ph.h`, `src/ph.c`, `src/ir.h`, `src/micro.*`;
  the library is `src/stdlib.c` (ours) and `src/stdlibx.c` (what needs the sources of others). They are included by `ph.c`: one program to compile.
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

Native functions that call back into ph (`array_map`, `usort`) are written in ph. A callback called by a C library is a
coroutine like the others: if it waits, C gets null at once and it goes on later. So no native stack is ever needed; only a callback
whose result C uses cannot wait.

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
- **Values help.** No array holds itself, so the counters of a record and of what is in it are never the same memory.
- **Counting is one operation**, and the optimizer knows it: `ph_up`, `ph_many` (is there somebody else that holds it?), `ph_less`, and `ph_down` for the last one. What is added or taken
  away waits as a sum, without looking at how much there was nor at whether other threads have the value too: a value taken for a moment and left again is never counted. Before, it saw
  the load, the mark, two ways and a call, and everything had to be written back before each of them: loops over records took up to twice the time.
- **What is behind a constant can be looked at while compiling**, even on a way that is never taken. So the places that a list of names does not use yet are zero, and zero is no address.
- **Machine code**: `src/micro.h` is a table of about 80 small operations in C. Clang compiles each one for every choice of registers, so
  there is no encoder: allocating registers is choosing which one to copy. Nothing there is about x86 except a few shifts.
- **Executables** have no values to look at. `ph build --run` runs the program first and takes what it saw. Without it, a **dry run** takes its place.
  Every instruction is executed, by the same C, in the order they are written and not in that in which they would run, on whatever values come by; a loop goes
  round as long as it shows something new. What is seen there (types, shape of records, which function a name is) is noted as if it had run. Nothing gets
  out: a builtin that would touch the world gives an example of what it returns (it is the `!` in the tables of the library, and who forgets it has it run while a program is compiled), C libraries are not opened, output is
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

**Syntax [done unless noted]**: `$x`, `.`, `~`, `??`, `["x": 1, "y": 2]`, `foreach ($a as $k: $v)`, `fn` for every function, `=>` bodies, destructuring,
`<? ?>` and `<?= ?>`, optional `;`. Closures copy the outer variables they use. Differences from PHP to know about:

- a key is followed by `:`, in an array and in `foreach`. `=>` is only for the body of a function, so `["f": fn($x) => $x + 1]` has one meaning for each sign;
- in a string, `$x` inserts only the variable; paths need braces: `"{$x["a"]}"`;
- named functions are declared at file level;
- `foreach` always sees the array as it was at the start.

**Tail calls [done]**: `return f(...)` takes the place of the function that runs it, in all three forms, so recursion of this kind
has no depth. What follows from it:
- a function that calls itself forever this way hangs, it does not end with an error;
- the functions replaced are not there to be seen by whoever looks at the stack;
- it stays a normal call inside `try`, in a function with `ref` parameters, in the body of a file, when what is called is C or
  native, and for `$this.f()` inside a method.

**Also as in PHP [done]**: `fn f($a, $b = 1, ...$rest)`, `f(...$list)`, `f(b: 2)`, `match`, `switch`, `finally`, `break 2`, `const`, heredoc and nowdoc,
`0b11`, `0o17`, `1_000`, `(int) $x`, `exit()`, `"\x41\101\u{e8}"`. A `ref` parameter may have a default: when it is not given it is a variable like the others.
Limits: `ref` does not go together with `...` in the same call, and a method takes neither `...` nor names yet.

**Numbers as text [done]** are written as PHP does: the shortest digits that read back the same, `1.0E+25`, `1.0E-5`; in JSON `1.0e+25`. Both ways are ours (Schubfach to write, one product of 128 bits to read, the exact way only when
that one cannot decide), because those of C take most of the time of a JSON with numbers: a million floats are written in 68 ms instead of 2,194, and read in 47 instead of 429. 1.6 million random ones are read as PHP reads them.

Errors are arrays with `type`, `message`, `file`, `line`.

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
$v: Vec2 = ["x": 3, "y": 4]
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
8. What functions share is in `$globals`. `state $x = 0`, a variable of the file, is disabled: its design will be done again now that
   there are threads, and so `persist`, the same on disk.
9. A name belongs to the file that defines it. `as` only chooses what the file that requires it calls it, so a type is
   the same type for everybody. Without `as` the names enter the file directly; a clash is an error.
10. `require` runs a file once, at file level; `include` runs it every time and gives it a copy of the variables of the
    caller. Paths are relative to the file that contains them.
11. A C header only describes: layouts, constants, signatures. `lib("SDL3", SDL)` loads the library. See section 10.

## 5. Memory

**Reference counting [done]**, not atomic for what stays on its thread; a value that goes to another one is marked, and from then on its counter is atomic (section 11). It is also what makes copy-on-write cheap: count 1 means modify in place.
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

## 6. Async [done, all three forms]

What waits suspends only its coroutine; there is no `async`/`await`. Coroutines switch only where one waits, so code between two waits is atomic. A coroutine stays on the thread where it began.

```php
$t = runco load($url)                   // runs until it waits, then who made it goes on. $t is a task
$t.wait()                               // its value, or its error; $t.wait(5) throws TimeoutError after 5 seconds. $t() is $t.wait()
$t.cancel()                             // throws Cancelled where it waits
runco fn() { ... }                      // also a function on the spot
runco load($url) with $globals          // with globals of its own
runco detached log($text)               // nobody waits for it
$n = runth $c.compress($data)           // on another thread, a function of C or of ph: only this coroutine waits. Gives its value
$t = runco runth $c.compress($data)     // both: a task, while we go on
sleep(0.1)
$x = suspend(fn($done) => $player.on_end($done))   // waits until somebody calls $done(value)
```

- **`$globals`** belongs to the coroutine, not to the process: `$globals.user`. Without `with` a child has the same as who made it, and what one writes the other sees. `with` gives it a copy of an
  array, usually `$globals` itself: a server does so for each request.
- **Children end before their parent does.** A task ends when its body and its children have. If the body fails, the children are cancelled. An error that nobody waited for goes to the parent, at its
  next wait or at its end: never lost. `detached` has no parent: its error is printed, and the exit code of the process is 1.
- `catch (Error $e)` does not catch `Cancelled`, or a coroutine could not be stopped; `catch (Cancelled $e)` does, to clean up. Who waits for a cancelled task gets an `Error`.
- **When all wait and nothing can happen** the oldest one gets an error that says where each of them waits.
- `ob_start` belongs to the coroutine; a child writes in the buffer that was open when it was made.
- The program ends when no coroutine is left.

**How it is made.** A task is something that will end with a value. A coroutine is a task with a stack; a promise, what `suspend` waits for, is a task without one. No C function of ph calls ph code
(section 2), so to change coroutine it is enough to change the stack, the registers and the instruction: `call` already allows it, for errors and for a stack that grows. It is the same
in the three forms, and compiled code did not change. No Boost, no assembly, nothing for each system. A coroutine takes 2 KB, and its stack grows. Making one and waiting for its value takes
about 120 ns, 900 when ten thousand are made together; `sleep(0)` 20 ns: it goes after the others that can go on, without a timer and without asking the system. Up to 1024 stacks (1.5 MB) wait for the next coroutines.

**A callback is a coroutine.** When C calls ph (section 10, or `ph_callback` from C), the function runs at once on a stack of its own. If it waits, C gets null and it goes on later.

**`runco` and `runth`** are the same kind of word, before a call, and say where it runs: in a coroutine, on a thread. `runco` gives a task, because its purpose is to go on meanwhile; `runth` gives the value,
like any function that waits, so `ref` arguments of C work. Both kinds of function go to the same threads: see section 11.

**Channels**: `$c = channel($size)`, `send`, `recv` (null when it is closed and empty), `close`, `closed`, `count`; `send` and `recv` take a time limit. `lock ($c) { ... }` is for one at a time: it puts something in a channel of one
place, and takes it out at the end, whatever happens. They work the same way between coroutines of one thread and of many.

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

## 9. Event loop, components and OS APIs [decided]

| Need | Choice | Why |
|---|---|---|
| Event loop | **One of ours, small, always there**: anything else that has a loop is added to it | The same from the terminal and with a GUI, on every system |
| Sockets, processes, pipes, console, DNS, files, directories | The functions of PHP over **libuv** [done]: section 12 | The de facto standard, solved on all five systems; about 200 KB, only where it is linked |
| C calls that block | A pool of ours, that starts when it is first used | The one of libuv has 4 threads for the whole process: a slow call would stop files and DNS |
| `io_uring`, `IoRing` | **No** | A second I/O path to maintain; only with a measured gain |
| Executable memory | `VirtualAlloc`/`VirtualProtect`, `mmap`/`mprotect` | Direct: a few lines |
| Journal and local database | **SQLite** | One file, transactional, and users want it anyway |
| Serializer, arrays, strings, JSON, parser | Ours | They work directly on our values |

### The loop [done]

```c
void ph_loop(ph) { while (ph_run(ph)) wait(x, fd, n); }     // wait is the only place where ph sleeps
bool ph_run(ph);                                            // goes on with who can, never waits. False: no coroutine is left
void ph_done(ph, ticket, value);                            // from any thread: this happened
bool ph_add(ph, (PhLoop){.fd, .step, .wait, .x});           // something else that has a loop. Each part is optional
```

| Part | What it is | Who gives it |
|---|---|---|
| `fd` | what to look at while we sleep | libuv, any library with a descriptor |
| `step` | goes on without waiting, and says after how many seconds it wants to be called again | libuv, curl, a game, a library that wants to be called now and then |
| `wait` | sleeps in the loop of a GUI, for its events and for our descriptors | a GUI. `ph_new` puts the one of the terminal, and a GUI takes its place |

In ph it is `loop.add(["fd": $fd, "step": fn() => ..., "wait": fn($fds) => ...])`: a window of Windows was driven this way, with nothing written in C.
From the terminal and with a GUI, on every system, the program is the same and the loop is the same: only the function in `wait` changes. ph does not know libuv, that is added like the others.

| | What wakes us | `wait` of the terminal | `wait` of a GUI |
|---|---|---|---|
| Windows | a list: an event, a timer, the handles of the libraries; at most 62 | `WaitForMultipleObjects` | `MsgWaitForMultipleObjectsEx`, then the messages |
| Linux, Android | one `epoll`, that holds `eventfd`, `timerfd` and the rest | `epoll_wait` | `g_main_context_iteration` for GTK |
| macOS, iOS | one `kqueue`, that holds `EVFILT_USER`, `EVFILT_TIMER` and the rest | `kevent` | `CFRunLoopRunInMode` |

The differences are in one block of `ph.c`, seven small functions for each system. Where a program cannot give us its main thread (`[NSApp run]`, the looper of Android) it does not call `ph_loop`:
it watches the same descriptors, and calls `ph_run` when one is ready.

A function of C that waits takes a ticket (`ph_ticket`) and returns: its coroutine waits until `ph_done`. `ph_done` puts the value in a list with one atomic pointer, with no lock, and wakes the loop.

**A library with no descriptor** has three ways: it calls us back, and the callback calls `ph_done`, from any thread; it wants to be called now and then, and that is `step`; it never tells, and a thread
of the pool looks every few ms, then calls `ph_done`. In ph, `$done` of `suspend` is `ph_done`.

Things to know about the systems:
- On Windows the queue of libuv must be in the list: it cannot be put inside another one (`NtAssociateWaitCompletionPacket` refuses it, 0xC00000F1).
- On macOS timers need `NOTE_CRITICAL`: without it 20 ms became 61 to 71, to save battery; with it 23 to 24.5.
- A deadline that has passed rings the event, it does not set a timer: that would lose half a millisecond.

### Why it is like this

| Choice | Why | What was left out |
|---|---|---|
| One loop, always there, in which others are added | A script, a server and a GUI work the same way: no function behaves differently because there is no loop | No loop at all, with `sleep` that blocks; libuv as the loop, with a special case for Windows and one for the terminal |
| ph does not know libuv | A GUI, a game, a server have theirs already, and a program may not want it | libuv in the core |
| The program runs on the main thread, and only what `runth` starts runs elsewhere | A GUI may only be touched from there; phones give nothing else | A thread of ours that waits and wakes the GUI: it worked, but slower (44 µs against 38 on Windows, 58 against 46 on Linux) |
| Loops take turns only because something happened | Nothing runs when nothing happens, and there is no delay. A `sleep` that ends is an event too | Time slices; a timer of 10 ms while Windows has a dialog open |
| Something is ready, then we read or write | Nobody else holds a buffer of ours: a coroutine can be cancelled at any time, and its state can be saved | Completion: IOCP reads and writes, `io_uring` |
| On Windows sockets are watched with AFD (it is inside `uv_poll`; for a socket that listens, see section 11) | It says "ready", also for a socket that belongs to another library | `ProcessSocketNotifications`: only sockets, only recent Windows. For any other handle, the handle itself is waited on |
| One queue for all, with `ph_done` | A program uses many libraries at once, each with its own way: who takes from the queue does not know who rang | `uv_async_send` alone: it carries no value, and joins calls (of 100,000 the loop saw 4,297 on Windows, 124 on Linux). A handle for each wait: 340 µs with 50,000 waiting on Linux, against 44 |
| Descriptors **and** callbacks | With a descriptor the kernel wakes us, with no thread; a callback is the general case, because most libraries show no descriptor. Both end in the queue | Only one of the two |
| A synchronous call stops everybody | `MessageBox`, a file dialog, any C function that returns only when it is over: one uses the asynchronous form, or `runth` | A trick for each kind of dialog |

**In reserve: a macro on the one place where libuv waits.** libuv sleeps in a single call on each system, so when it is compiled that call can be given another name, and it is our function that waits,
for libuv and for all the rest:

| | The call (libuv 1.52.1) | |
|---|---|---|
| Windows | `GetQueuedCompletionStatusEx`, `win/core.c:476` | tried with `-DGetQueuedCompletionStatusEx=ph_uv_take`: timers, processes, DNS, directories, window messages in one wait |
| Linux | `epoll_pwait`, `unix/linux.c:1451` | not tried |
| macOS, BSD | `kevent`, `unix/kqueue.c:270` | not tried. The other six calls of `kevent` only register: the macro must leave them alone (they ask for no events) |

It is not used because libuv as it is does the same, also one that is already in the system, and is only 1 or 2 µs slower. It would be the way out if on Windows waiting on the queue
in `uv_loop_t` stopped working, since that is not documented. Where the system loops it does not help: there nobody but the system may wait.

### Who loops, on each system

A loop gets into another with three things: a descriptor to watch, a deadline, and a function that goes on without waiting (for libuv `uv_backend_fd`, `uv_backend_timeout`, `uv_run` with
`UV_RUN_NOWAIT`). Each loop goes in by itself, nothing has to be put inside something else.
**Only one loop ever sleeps, the one of the GUI.** libuv is called like any function, never waits, and returns: going from one loop to the other is a call and a return.

On Windows `uv_backend_fd` is -1, also in libuv 1.53. There we are the loop, so nothing has to be given to the system: we wait on `loop.iocp` ourselves. It is a field of the public header, and we
compile libuv. [Slint](https://slint.dev/blog/slint-and-the-nodejs-event-loop) waits on the same queue, but reads it at a fixed offset, because it is a guest of the libuv that is inside Node.
No patch of libuv is needed (`UV_LOOP_INTERRUPT_ON_IO_CHANGE`): ph takes the original.
The six libraries at once were tried with the original 1.53.0 on Windows, Linux with GTK and macOS: the same results. On Windows 1.53 also needs `synchronization.lib`. `loop.iocp` must be looked at again
with each new version.

| Where | Who loops | How ours gets in | What to know |
|---|---|---|---|
| the terminal | **we do** | it is the loop | |
| Windows | **we do, by hand** | `MsgWaitForMultipleObjectsEx`: messages and handles together, at most 62 | libuv shows no descriptor, but the queue in `uv_loop_t` is a handle like the others (not documented). While a window is moved, or a menu or dialog is open, Windows is in a loop of its own: we wait in `WM_ENTERIDLE`, `WM_ENTERSIZEMOVE` and `WM_WINDOWPOSCHANGED`, until there is a message for it |
| macOS, iOS | **the system** (run loop) | `CFFileDescriptor` and `CFRunLoopTimer`, in the common modes: they also work while a dialog is open | It tells once, then it has to be asked again: *after* reading, and before running coroutines. Asked before reading, it woke for the first event and never again |
| Android | **the system** (looper) | `ALooper_addFd`, a `timerfd` | Not tried |
| GTK | its loop | `g_unix_fd_source_new`, a `timerfd` | `g_source_set_can_recurse`, or it stops while a dialog is open |
| Qt | its loop | `QSocketNotifier`, `QWinEventNotifier` | Not tried |

### How a library tells us

| The library | Who wakes the main thread | Example |
|---|---|---|
| has a loop, and shows its descriptor | the kernel | libuv, any epoll or kqueue |
| has no loop: it says which sockets to look at, and when to call it | the kernel: its sockets go in `uv_poll` | curl (`curl_multi_socket_action`), libpq, c-ares |
| has threads of its own, or blocks | `ph_done`, from its callback or at the end of a `runth` | tokio, Turso, audio |
| never tells | `ph_done`, from a thread of the pool that calls it every few ms | few, and old |

**A function of ph, given to any library [done, section 10].** It depends on who calls it:

| Who calls it | What it does |
|---|---|
| the main thread, during a call of ours (`qsort`) | it runs at once. If it waits, C gets null and it goes on later |
| another thread, and nobody wants a result | its arguments go in the queue of `ph_done`, and that thread goes on. No ph code runs there |
| another thread, and the library wants a result, or passes a pointer that is only good now | the same, then that thread waits for the main one |

**Threads only for what blocks**: a call with `runth`, a library that never tells, and the ones of libuv for files and DNS. They start when they are first used, and run ph code only if `runth` says so. A library that
wants all its calls from the same thread gets one for itself.

**It gets stuck in one case**: the main thread is inside a C function, that waits for a thread, that waits for an answer from ph. That function must be called with `runth`.

### Rules

1. What libuv calls never runs ph code: it only says `ph_done`. `uv_run` cannot be inside itself, while a coroutine may open a dialog, that has a loop inside.
2. The next deadline is set, and Apple is asked again, before running coroutines: that dialog may last for long, and the others must go on.
3. `ph_run` lets coroutines go on 512 times, four times over, then rings and returns: threads that never stop kept the GUI out for hundreds of ms.
4. When the GUI calls ph code, a click for example, and that leaves something to do, `ph_callback` rings: libuv must run once, because only then it tells the kernel about a new socket. Without it
   nobody was ever woken.
5. `uv_update_time` before starting a timer from there, or `sleep` counts from the last time libuv has run.
6. A libuv loop that is watched must always have something active (never `uv_unref` the handle of `uv_async_send`): with nothing active `uv_run` reads nothing, the descriptor stays ready for ever,
   and the main thread runs for nothing: 430,000 calls instead of 1,300.
7. A ticket has a number that changes each time it is used: completed twice, or when nobody waits any more, it is ignored.

### Tried

**With the engine**: a process, a timer and TCP of libuv, a call that blocks, a library that calls back from its thread, one that wants to be called every 20 ms, one that never tells, and `sleep`: the
same program from the terminal and with a window of Windows or GTK 3, on Windows and Linux. `tests/host.c` has the kinds of library without libuv, a dialog that keeps a C function open while the others go
on, and 200 threads. On macOS the engine is only compiled; the same system calls were run there on their own. 700 random programs that wait in the middle of loops
give the same results as the interpreter.

**Before, with a program in C in place of the engine.** Six libraries at once: a socket, the timers of a second loop, a process, a callback on the main thread, one from 4 threads, one that is only looked at by the pool; 110,091 events. On Windows with a
window, on Linux in GTK 3, on macOS 26 and in the iOS simulator in `CFRunLoop`: none lost, twice, or out of order, all on the main thread. The GUI waited 11 ms at most in GTK, 12 on iOS, 32 on
Windows, where its own timer takes 16, 45 on macOS, on a virtual machine. In GTK and on macOS also three downloads of curl; there and on iOS a dialog of a coroutine while the others go on;
on macOS that was a real modal window in `[NSApp run]` of AppKit. Nothing runs in 500 ms with nothing to do.

| Times in µs | Windows | Linux (WSL) | macOS (virtual) | iOS (simulator) |
|---|---:|---:|---:|---:|
| one byte back and forth, libuv alone | 35 to 36 | 43 to 44 | | |
| the same, in the loop of the GUI | 38 to 39 | 44 to 47 | | |
| `ph_done` from another thread and back, `wake` is `uv_async_send` | 6 to 9 | 42 | 7 | 12 |
| the same, `wake` is the one of the GUI | 11 to 12 | 43 | 9 | 5 |

Not tried: Android, Qt, a window moved with the mouse (only with the keyboard), Turso (there was a thread in its place), a real iPhone.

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
- **Text that C gives** is copied by the thread that called it: with `runth`, a library may keep it in the memory of that thread, and write there again at the next call.
- **Headers**: our own preprocessor and declaration reader. No system headers: a missing `<file>` is ignored and the usual
  types are built in. A declaration it cannot read is skipped, and using what it defines is an error: never a wrong layout.
- An executable contains the headers it read, and reads them again for the machine it runs on.

### C calls ph [done]

```php
$c.qsort(ref $list, 5, 4, fn($a, $b) => cget($a, "int") - cget($b, "int"))   // a function where C wants one
$c.on_event(["event": fn($data, $e) { ... }, "data": null])                  // or in a struct
$x = suspend(fn($done) => $c.fetch($url, $done))                             // $done too
cget($at, C.Event); cput($at, [1, 2], C.Point); cstr($at, $length)           // what is at an address
```

1. **C may always call back**: nothing to declare on the call. A compiled loop writes what others can see before each call to C, and forgets afterwards what they can change.
2. **Nothing to close.** A function is good until the program ends, and giving the same one again (same code, same captured values) takes no more room. One that holds the `$done` of a `suspend` goes when
   that has been called. At most 1024 different ones at once, then an error that says so: a function that captures something new each time, given for ever, gets there. What changes goes in `$globals`: it runs
   with those of who gave it, and when that coroutine is over its place is taken by the next one that gives the same function, so a server does not run out.
3. **From another thread** it goes to the main one, and runs there in its turn. That thread waits only if C wants a result, or gives an address, that may be good only until the function returns.
4. An error goes to the coroutine that called C, as soon as C returns, and C gets zero. If nobody did it is printed.

Arguments and results convert as in calls, structs by value too. `const char *` becomes text, any other pointer an address. A function with fewer parameters than C gives is fine; one with more is an error.

| | Declares it | Ends | Other threads |
|---|---|---|---|
| **ph** | no | by itself, or with the program | by itself |
| LuaJIT | compiled calls that call back crash, unless the JIT is off there | `cb:free()`; 500 to 1000 | no |
| Deno | no, any more | `close()` | the thread waits |
| Bun | `threadsafe: true` | `close()` | the result is not guaranteed |
| Node (`node:ffi`, experimental) | no | by hand | no |
| PHP | no | leaks until the request ends | no |

**How it is made.** 1024 small pieces of code are in the executable, each knows only its number: 16 bytes each, no code is made while running (iOS forbids it). They end in the only assembly of ph, 15 lines for
x86-64 and 10 for ARM64, which puts the registers in memory in the order of `Regs`; the rest is in C and uses the same rules as a call (`c_next`, `c_places`). When C calls back from a compiled loop, that one
still needs what it left at the beginning of `Vm`: `inside` puts it away, `outside` back. A loop that calls C pays 0.1 to 0.5 ns more per call; a callback takes about 180 ns, almost all to make its coroutine;
a call with `runth` 9 µs.

Once C has a function of ph, a program in which all wait gets no error any more: C could still call it.

**Tried**: `tests/back.ph`, in the three forms, on Windows and Linux: 12 mixed arguments, structs by value of every kind, functions kept by C, called from its threads, in compiled loops that they change under their feet.
935 random loops give the same results as the interpreter; with the rule of before, 5 of 120 did not. On ARM64 it is only compiled.

**The libraries of the language are not used through FFI**: libuv, curl, Turso are compiled in, and bound in C with `ph_def`, `ph_ticket`, `ph_done`, `ph_callback`, `ph_work`. FFI is for those that a program adds.

Not written yet: bit fields, `long double`, structs by value on ARM64.

## 11. Embedding and threads

A program can be made more than once, in one thread or in many: they share only the area of the JIT's code. The host keeps its own loop, if it
has one, or gives us the main thread. See section 9.

### Threads [done, all three forms]

**One program (`Vm`), many threads (`Th`).** The program holds functions, types and compiled code, once. Each thread has a loop, coroutines, a stack and free blocks of its own.

```php
$sum = runth add_up($list)                              // the list goes there as it is, and so does the value that comes back
$t = runco runth http_serve($socket, fn($req) { ... })  // a server on another thread, while we go on
```

- **What crosses is shared, not copied.** Arrays, strings, functions with what they captured are marked: from then on their counter is atomic, and who writes in one gets a copy, as with any value that two hold. So no thread
  ever sees another one's changes, and there is nothing to lock. What is tied to its loop does not go: a connection, a database, a task give a `TypeError` that names them. Channels and sockets that listen do.
- `$globals` is empty there, unless `with $globals` gives a copy. What two threads must both see goes through a channel, and `lock` is one.
- **One pool** for the functions of ph and for the calls that block. It starts empty, takes a thread that rests or makes a new one, at most 256, and one that rests for 10 seconds ends. With the thread its `Th` is put aside, for the next.
- Cancelling the task that waits cancels the one on the other side. That all wait for ever is noticed only while there is one thread: with more, a time limit is up to the program.

| Choice | Why | Instead of |
|---|---|---|
| One program for all | Functions and compiled code exist once, and a request goes to who is free | A VM in each thread, with messages: every value written out and read again |
| A mark in the counter | Who uses one thread does not pay: up and down costs 3.5 ns, 9 if atomic, 85 if four threads fight for the same one | Atomic counters for all |
| Constants of the code are never counted | They are the values that all threads touch: with four threads a loop that chose strings was 11 times slower | |
| **The JIT has no locks** | One thread compiles, the others go on with the code there is. When it is ready, one write puts it in place. What was published is never changed nor freed, and each version looks at its data when it is entered, so it does not matter who finds which | Stopping everybody |
| Names of functions and types under one lock | Only `require` and the first use of a type take it | |

To go there and back takes about 15 µs, a value through a channel between two threads 0.5 µs. Everything was run with the thread sanitizer of clang.

### Workers: a socket that listens [done]

A socket that listens belongs to the program, not to a thread: any number of threads, and of processes, can wait on it. **Everybody looks, and who is free takes.** There is no thread that accepts for the others.

- On Linux and macOS "never wait" belongs to the socket and not to who has it, and libuv takes it away from what it gives to a child: for a moment `accept` in the other processes would wait. ph puts it back at once, and the socket has a limit of a millisecond, for who was inside just then.
- `proc_open` gives it to a child, as any number; the child opens `php://fd/3`, or `php://handle/N` with the native number (that is how ooth gives it, in `OOTH_LISTEN_HANDLE`). A connection does not go to another process.
- `stream_select` says that somebody is waiting, without accepting: so a parent can start its first worker only when it is needed.
- **`fclose` on it, from any thread, is the soft stop**: all of them stop to accept, pages in progress end, connections that rest are closed. WebSockets are not: the program knows when.
- `$argv` and `PHP_BINARY` are there, so a program can be its own worker. `examples/11_workers.ph` is a parent and its workers, all in ph; the same workers were run under ooth. `http_serve` does the part of the worker by itself, see section 12.
- **Unix sockets are the same thing on every system**, Windows too: `unix://path`, one listens, many threads and processes take. libuv has them on Windows only as named pipes (issue 2537, open since 2019), but it takes one that is open already as if it were TCP:
  so we make and connect them, and it does the rest. `connect` goes on a thread of the pool, since each system has its own way to say that the line is full. A path that begins with `\\` is still a named pipe.

| Choice | Why | Instead of |
|---|---|---|
| Ready, then accept | Who computes does not look, so it takes nothing | `uv_listen`: on Windows it asks in advance, and all goes to the last thread that asked. With that one busy for a second and another free, 8 connections waited 0.9 seconds; this way 1 ms at most. It cannot look without taking, either |
| On Windows the request to AFD is ours, for these sockets only (about 35 lines) | It is not exclusive, as in `select` and in ooth | `uv_poll`, that asks to be the only one, to cancel its own requests: its documentation says one for each socket. Three processes that waited on one woke each other for ever, and took most of a processor each |
| On Windows `AcceptEx`, taken back at once if nobody is there | It never blocks | `accept`: if another process is faster it can wait, even on a socket that does not block |

## 12. Library

**Same names, same arguments, same results as PHP [done]** for numbers, texts, arrays, JSON, `serialize`, `sprintf`, output buffers, dates,
regular expressions, files, sockets, processes, databases and HTTP: who knows PHP has nothing to learn. A function is one line in a table, its PHP prototype and the C that does it:

    {"str_pad(string $string, int $length, string $pad_string = \" \", int $pad_type = STR_PAD_RIGHT): string", f_str_pad}

The prototype gives the conversions, the defaults, the names of the arguments and the texts of the errors, so the C receives values that are already right.
A function exists for a VM from the first time a program names it: hundreds of lines cost nothing at start. What calls back into the program
(`usort`, `array_map`, `preg_replace_callback`) is written in ph in the same table, so the callback may wait like any other code (section 2).

Where ph is different, and why:
- a wrong pattern of a regular expression is an error, not a warning and `false`: ph has no warnings;
- `date("B")`, `idate("U")` and the like are right for dates after 2038 also where PHP for Windows has 32-bit numbers;
- no classes, so no `DateTime`: the functions and the `DATE_*` constants;
- not there yet: `compact`, `extract`, `array_multisort`, `array_diff_ukey`, `array_intersect_ukey`, `metaphone`, `strip_tags`, `htmlentities`,
  `html_entity_decode`, `sscanf`; `flock`, `opendir`, `parse_ini_file`; `curl_multi_*` and `curl_share_*`, that coroutines make useless;
- `mb_strtoupper` and the like take the tables of PCRE2: they differ from PHP for a few letters (`mb_ucfirst` of digraphs and ligatures, lower case of `İ`,
  the final sigma in titles).

It is checked against the real PHP: random calls, with arguments of every type, run in both; `tests/library.ph`, `tests/regex.ph`, `tests/dates.ph`, `tests/pdo.ph`,
`tests/files.ph` and `tests/curl.ph` are calls on which the two agree. The extension for YAML was not there to compare with: its rules were read in its source.

### Things of C [done]

A database, an open file, a transfer are a value too: a pointer with a type, that is shared and never copied, is equal only to itself, and closes when
nobody has it any more. A type of C may have fields, with two functions that read and write one: `$node.textContent = "x"` is a call, and works at any depth of a path, also after a call, `$d.querySelector("p").id = "a"`.
To write inside an array that a field gave is an error, since it would change only the copy. `PDO(...)` without `new`: ph has no classes, and a function is enough. The methods are lines of the same table, `"PDO.exec(object $this, ...)"`.
`gettype` says `object` for all of them, also where PHP still says `resource`; `get_debug_type` says which one. `STDIN`, `STDOUT` and `STDERR` are the numbers 0, 1 and 2.

### What waits, and where [done]

Nothing here stops the other coroutines, except what is written in this table. Who calls sees a function that returns when it has finished, as in PHP.

| | Where the work is | |
|---|---|---|
| Content of a file | another thread, or here if nobody else is alive | a file cannot tell when it is ready |
| Names: `is_file`, `rename`, `scandir` | here, at once | microseconds, against the 20 of a thread |
| Sockets, pipes, console, processes, DNS | the loop of libuv | |
| HTTP | curl, with its sockets and its timer in the loop of libuv | one group for each VM, so connections are kept from a request to the next |
| SQLite | here, at once | a statement is mostly shorter than the way to a thread and back. A long one stops the others: `runth fn() { ... }` that opens its own database is for that |

**The world gives `false`, the program throws.** A file that is not there, a refused connection, a page that answers 404 give `false`, as in PHP, and since ph has no
warnings the reason is in `error_get_last()`. Wrong arguments, a closed stream, a stream that another coroutine is reading are errors; writes get in line, each piece whole. A read that takes longer than
`stream_set_timeout` is an error too, while PHP returns what it has: half an answer looks like a whole one.

**Functions called by a library run in who is waiting.** curl never calls ph: what it brings for `CURLOPT_WRITEFUNCTION`, `CURLOPT_FILE` and the like is put in a list, and
`curl_exec`, that is written in ph, empties it. So those functions can wait, throw and use anything, and the transfer stops by itself while they are slow. The names of the
`CURLOPT_*` and what each one wants are asked to curl, so a new version brings its own.

**Databases.** `PDO` with two drivers: `sqlite:file.db` and `turso:file.db`, both with `:memory:`. [Turso](https://github.com/tursodatabase/turso) is SQLite done again in Rust: the same language, the same files, and two things more:
`pragma journal_mode = 'mvcc'` with `begin concurrent`, that is many who write together, and its `step` that can stop in the middle. A driver is one row of functions (`Driver` in `stdlibx.c`), and the rest of PDO does not know which one it has.

- *Who finds the file taken waits alone.* If somebody is writing, the coroutine waits, up to `PDO.ATTR_TIMEOUT` seconds (60, as in PHP), and the others of its thread go on: a handler that sleeps, as everybody does with SQLite,
  would stop the very coroutine that has to commit. After 1, 3, 7… 63 ms it tries again. With Turso also a long query lets the others go on, each 2 ms, while it reads from the disk.
- *They are asked here, not in another thread*: most answers take less than the way there and back.
- *A connection is of a thread*, and each thread opens its own. Another process can open the same file with SQLite, not with Turso, that keeps it for itself.
- *A commit*: SQLite is compiled with `synchronous = normal`, that with `journal_mode = wal` can lose the last commits if the power goes, never the file; Turso begins with `full`. With the same choice they cost the same: 300 commits 5 ms or 105 ms.

| ms, file of 300 thousand rows, median of three | SQLite 3.53.2 | Turso 0.8.4 |
|---|---|---|
| 300 thousand `insert` in a transaction | 226 | 710 |
| `create index` | 82 | 421 |
| `sum` over all the rows | 41 | 48 |
| 100 thousand `select` by index | 774 | 700 |
| 100 thousand `select` by id | 308 | 126 |
| 200 thousand rows to an array | 66 | 70 |
| `order by` without an index | 27 | 85 |
| `group by` | 95 | 171 |
| `update` of 100 thousand rows with an index | 751 | 1384 |

So SQLite stays the one to begin with, and Turso is for many who write together.

`execute` binds each value with its own type, while PHP makes them all texts. The default of `fetch` is `FETCH_BOTH`, as in PHP: every column twice,
by name and by number: `FETCH_ASSOC` takes a quarter less. `foreach` on a statement takes all the rows first; `fetch` takes one at a time.

**YAML.** `yaml_parse`, `yaml_emit` and those for files, with the rules of the extension of PHP, that are those of YAML 1.1: `no` is false, `1:30` is 90, and `yaml_emit` puts quotes around the texts
that would be read as something else. Different from PHP: a float is read back as a float (`1.0`, `.inf`), a number too big for an int becomes a float, an alias is a copy and not a reference, `<<: {a: 1}`
works, and a wrong key stops instead of being skipped. The argument with the callbacks for the tags is not there yet.

**JSON** is ours, about 200 lines, with the options and the errors of PHP. It makes our values while it reads, and nothing else. A library makes a tree of its own that has to be copied: [yyjson](https://github.com/ibireme/yyjson), the fastest in C, is two or three times faster
up to its tree, and there the work that remains is most of ours.

| MB a second, read / written | ph | PHP 8.6 | yyjson, its tree only |
|---|---|---|---|
| messages, mixed | 314 / 304 | 114 / 161 | 892 / 1,355 |
| floats | 221 / 210 | 120 / 23 | 717 / 593 |
| integers | 262 / 456 | 112 / 533 | 999 / 1,946 |
| long texts | 2,355 / 1,474 | 766 / 791 | 2,374 / 1,531 |

**JSONata.** `jsonata($expression, $data, $bindings)` for values; `jsonata_json` for a text that is already JSON and for an answer that stays JSON, without making values on the way. What is in `$bindings` is a variable of the expression, and a function of ph is a function: it cannot wait, because the
expression is on the stack of Rust. Expressions already compiled are kept, 256 for each thread. On a big text, and only without functions of ph, the library can take more threads for itself while it works. Numbers are floats of 64 bits, as JSONata says.

### HTML, XML, CSS selectors and XPath [done]

    $page = HTMLDocument.createFromString($html);                 // createFromFile, createEmpty; XMLDocument has the same three
    foreach ($page.querySelectorAll("ul > li:not(.old)") as $li) $li.classList.add("seen");
    $page.body.append($page.createElement("hr"), "the end");
    $links = XPath($page).evaluate('for $a in //a[@href] return concat($a, " ", $a/@href)');
    echo $page.saveHtml();

It is the new DOM of PHP (`Dom\HTMLDocument` and the others of 8.4) without `Dom\`, `new` and `->`: the same names, the same results, the same errors. A node is one thing: `$a.parentNode === $b.parentNode`. A tree that was taken out of the page
lives as long as somebody has one of its nodes. HTML is parsed as browsers do, its encoding is found as PHP finds it. The whole tree and what works on it are in Rust: ph has a pointer to a node, and nothing is copied.

What is not as in PHP:
- **lists are arrays**: `count($l)` and `$l[0]`, not `$l.length` and `$l.item(0)`. They are what was there at that moment, and do not change with the page;
- **XPath is 3.1**, not 1.0: `for`, `if`, `=>`, sequences, regular expressions, `string-join`, dates. A name without a prefix is one of HTML in a page of HTML, so `//p` works; in XML the prefixes of the document are known. `query` always
  gives an array, and so does `evaluate` for nodes, even one or none; of the values, one comes alone, none or many are an array. Where 1.0 took the first of many nodes in silence, 3.1 says it is an error: `string((//a)[1])`. Maps and arrays do not come out: `?*` takes what is inside. No functions of ph in an expression;
- a document has no node for its `<!DOCTYPE>`, that is kept and written again; CDATA becomes text; what is in a `<template>` is a child of it like any other, so selectors and XPath find it too, and those of PHP and of browsers do not;
- not there: `compareDocumentPosition`, `Attr` made by itself, canonical XML, the validation of a DTD or a schema, the old `DOMDocument`, SimpleXML. A document can have 65,536 different names at most.

The best of several runs, in ms, Windows x86-64, against PHP 8.6 (lexbor and libxml2, all in C):

| | news, 31 KB | documentation, 162 KB | encyclopedia, 1.3 MB | a specification, 2.6 MB |
|---|---:|---:|---:|---:|
| parse | 1.3 / 0.5 | 2.9 / 1.3 | 28 / 23 | 55 / 39 |
| write | 0.2 / 0.3 | 0.4 / 1.2 | 5 / 14 | 11 / 27 |
| `a[href]` | 0.04 / 0.03 | 0.06 / 0.03 | 0.6 / 0.4 | 2.2 / 1.3 |
| `//a[contains(@href, "http")]` | 1.9 / 0.1 | 3.5 / 0.2 | 34 / 2 | 115 / 11 |

XPath costs 1 to 2 ms for a thousand nodes each time it goes down with `//`, and 6 ms more the first time in a program. A selector is much faster where it is enough. Parentheses and calls inside each other cost double at each level in its parser: 12 levels are 27 ms, 16 are half a second,
once for each expression, since those already compiled are kept, 256 for each thread. An expression cannot read files, the environment or the network. Even so it must not come from outside: a text from outside goes in it through `XPath.quote`.

### Images [done]

    $r = image("photo.jpg").resize(720).webp(["quality": 80]).toFile("small.webp");   // ["format": "webp", "width": 720, ...]
    $b = image(["bytes": $upload]).resize(200, 200, ["fit": "cover"]).composite([["input": "logo.svg", "gravity": "southeast"]]).avif().toBuffer();

The names are those of [sharp](https://sharp.pixelplumbing.com), the library that everybody uses in JavaScript: GD has an interface that nobody likes. `image()` only takes note of what to do, and `toBuffer`, `toFile` and `metadata` do it all on another thread,
so the others go on. It reads JPEG, PNG, WebP, AVIF, GIF, TIFF, BMP, ICO and SVG, and writes them all but SVG. A picture is turned as its EXIF data say, its colours become sRGB if it has a profile, and one with more than 268 million points is refused, as in sharp.

- An SVG is drawn at 72 points to the inch, or at `density`. Its text uses the fonts of the system. It can bring pictures inside itself, but it cannot open files or addresses: it may come from anybody.
- Of an animation only the first picture is taken. No HEIC, because of its patents. The profile of colours is not kept in what is written.
- AVIF is slow to write for everybody: `effort`, from 0 to 9, says how much; 4 if nothing is said.

### Files that change [done]

    $w = watch("src", fn($e) { echo $e.type, " ", $e.path, "\n"; }, ["ignore": ["*.tmp", "node_modules"]]);   // until $w.close()
    $w = watch(["src", "conf.yaml"]); while ($events = $w.next()) { ... }                                      // or a list at a time

`type` is `add`, `change`, `unlink`, `move` (with `from`), `lost` when the system could not keep up, or `error`. Folders are followed all the way down, unless `recursive` is false. What happens to one path within `delay` seconds, 0.1 if nothing is said, comes once; a file that is moved is one event, not
one that goes and one that comes. A path that does not exist yet can be watched if its folder does. `poll` looks every so many seconds, for the disks of a network, that do not tell.

### Archives [done]

`ZipArchive()` has the methods of PHP, and opens and writes more than zip: tar, alone or in gzip, bzip2, xz and zstd, 7z and cpio, by the name of the file when it makes one and by what is inside when it reads. It also reads RAR, CAB, ISO and the others that libarchive knows.
`bzcompress`, `zstd_compress`, `brotli_compress`, `xzencode` and their opposites are for a text.

- A change writes the whole archive again when it is closed, next to the old one and then in its place: libarchive goes only forward. `close()` must be called: who forgets it changes nothing.
- A name such as `../../etc/passwd` or `C:\x` is made harmless when it is taken out, and a link never leads outside.
- `encrypt($password)` is for a whole zip, with AES-256: the other formats cannot be written with a password. No comments, no `getStream`. In a solid archive (7z, `tar.gz`) to take one thing at a time starts from the beginning each time: `extractTo` takes all of them at once.

### Mail [done]

`mail_parse($text)` gives an array: `from`, `to`, `subject`, `date`, `text`, `html`, `attachments`, `headers`; `mail_build($mail)` makes a text from the same array. What one gives the other takes. `mb_decode_mimeheader` and `mb_encode_mimeheader` are for a header alone.
Everything that is not the text is an attachment, also a picture inside the page, that has its `cid`. A new line in a subject, in an address or in a header becomes a space, so nobody adds headers of their own. Without `message_id` one is made with the domain of who writes.

### DNS [done]

`dns_get_record`, `checkdnsrr`, `getmxrr`, `gethostbyaddr`, with the arrays of PHP, on all systems, without stopping the other coroutines. Also `DNS_HTTPS`, `DNS_SVCB` and `DNS_TLSA`, that PHP does not have. `dns_options(["servers": ["1.1.1.1"], "tcp": true, "timeout": 2, "tries": 1])` is for this thread.
Addresses are still asked to the system (`gethostbyname`, and who connects), because only the system knows its own file of names, its VPN and so on.

### A curl that passes for a browser [done]

    $c = curl_impersonate_init("https://example.com", "chrome");    // firefox, safari, safari_ios, tor, or one version: "chrome146"
    curl_setopt($c, CURLOPT_RETURNTRANSFER, true); $page = curl_exec($c);

Many sites look at how a connection begins, the order of what it offers in TLS and HTTP/2, and turn away who is not a browser. [curl-impersonate](https://github.com/lexiforest/curl-impersonate) begins as browsers do. It is a second set of curl inside ph with its own TLS, and only `curl_impersonate_init` is new: all the other `curl_*`
functions take both kinds of handle. The third argument is false for who wants to give all the headers. Its own options (`CURLOPT_HTTP2_SETTINGS`, `CURLOPT_TLS_EXTENSION_ORDER`...) work on it alone. The names without a version are the last ones that the library knows.

### C compiled while the program runs [done]

    require "fast.c" as C;                 // the constants and the types, as from a header
    $c = cc(C);                            // and the functions, compiled now
    echo $c.sum([1, 2, 3], 3);
    $d = cc("int twice(int x) { return 2 * x; }");

Like `cc` of Bun, with [TinyCC](https://repo.or.cz/tinycc.git): 5 ms for a small file, 20 with `windows.h`, and no compiler on the computer. The header is the source itself, so there is no list of functions to write twice; a `static` function stays inside. After that it is the same as any library: section 10.
A mistake is an `Error` with the text of the compiler. In a native executable the source is inside, and is compiled when it runs.

- TinyCC does not optimize: its code is some times slower than that of clang. It is for joining things, not for speed.
- On Linux and macOS with x86-64 a struct of 9 to 16 bytes that has both integers and floats cannot be given or returned by value: TinyCC puts it in other registers than all the others. ph says so when the file is compiled; a pointer to it works, and so does everything inside a `static` function.
- What is compiled stays in memory until the end. Not on iOS, where a program cannot make code.
- Its own headers and, on Windows, those of the system are inside ph. On Linux and macOS `stdio.h` and the like are those of the computer, if it has them; without them a function can be declared by hand. In a ph linked with musl, functions of the C library cannot be found.
- Its licence is LGPL 2.1: who gives away a ph with it inside must let others change that part. Without `tcc.a` and that section of `stdlibx.c` there is nothing of it.

**Certificates** are the ones of the system: on Windows its store, elsewhere the file where each distribution keeps them, or `SSL_CERT_FILE`.

### TLS [done]

    $c = stream_socket_client("tls://example.com:443");
    $s = stream_socket_server("tls://0.0.0.0:8443", ref $no, ref $why, 12, ["ssl": ["local_cert": "site.pem", "local_pk": "site.key"]]);

The names and the options are those of PHP: `tls://`, `ssl://`, `tlsv1.2://`, `tlsv1.3://`, `stream_socket_enable_crypto` for who begins with plain text (STARTTLS), and in the context `local_cert`, `local_pk`, `passphrase`,
`cafile`, `capath`, `verify_peer`, `verify_peer_name`, `peer_name`, `allow_self_signed`, `verify_depth`, `ciphers`, `crypto_method`, `alpn_protocols`, `SNI_server_certs`. `stream_get_meta_data($c).crypto` says what the two sides agreed.

- **It is between the stream and its socket.** What comes is opened in the one place where a stream reads, what goes is closed in the one where it writes, so `fgets`, `http_serve`, WebSocket and all the rest do not know about it.
  The library never touches the socket: it reads from the buffer that the loop has just filled and writes in one that goes out with a single write.
- **Who accepts does not wait for the two sides to agree**, or one that connects and says nothing would stop all the others. Only who reads or writes waits for that, with the time limit of the stream: closing right after a write loses nothing.
- A client looks at the certificate and at its name, a server asks for one only with `verify_peer`. A wrong one closes the connection, and the message says why.
- What a client sends in plain text right after `STARTTLS` is not taken for something said under TLS: it goes to the library, that refuses it.
- `stream_socket_enable_crypto` on the socket that listens changes the certificate for who comes from then on, without stopping: the threads share it.

Where it is different from PHP: only TLS 1.2 and 1.3; an option that is not there (`peer_fingerprint`, `capture_peer_cert`) stops instead of being ignored, since it is about security; a context may be the last argument of
`stream_socket_enable_crypto`; TLS stays until the stream is closed.

Measured (2026-12-30) with [oha](https://github.com/hatoo/oha) on the same computer, one thread for the server, requests a second:

| | Windows | with TLS | Linux | with TLS |
|---|---:|---:|---:|---:|
| a small page, 64 connections | 41,500 | 37,800 | 67,500 | 59,100 |
| 100 KB, 16 connections | 20,800 | 12,400 | 33,200 | 20,300 |
| a new connection each time, 32 at once | 5,800 | 2,000 | 24,500 | 5,100 |

### HTTP server and WebSocket [done]

    http_serve(8080, fn($req) { echo "hello ", $req.query.name ?? "you"; });

**What the function writes is the answer.** `echo`, templates, `include`, `readfile`, output buffers, `header`, `http_response_code`, `setcookie`, `headers_sent` do what they do in PHP
behind a web server, so a page of PHP is a function here. There is no object for the answer. How it works: the output of a coroutine is a buffer, its children write in the same one, and that
buffer knows its request. `header()` finds it there, wherever it is called from, and `ob_start` changes nothing.

- **The request is an array**, an argument and not a global: `method`, `path`, `query`, `uri`, `headers` (small letters), `cookies`, `post`, `files`, `body`, `ip`, `scheme`, `protocol` (`"HTTP/3.0"`). The names are built by the same code as `parse_str`.
- **A coroutine for each request**, with a copy of the `$globals` of the server. A connection has none: it is a struct that is always at one of four points (a request comes, the function runs, the answer goes, all has gone) and goes on when
  the loop says so. With HTTP/2 and 3 it has many requests, each at its own point. One that waits takes 2.5 KB: what it reads goes in a buffer that all share, and it has its own only if something is left there.
- The answer goes when the function ends, with its length and in one write, and at once if the function never waited: so one big buffer, that the next page takes, is enough for all. With 64 requests at once a page of 100 KB went from
  10,000 to 23,000 a second: the time was in new memory, that the system has to clear, and not in the copies. `flush()` sends what there is, in pieces, and waits if who asked is slow; `readfile` does so for every megabyte.
- An error is a 500, with nothing of what it had written, and its text goes to `stderr`, never to who asked. After a `flush()` the connection is cut, or half a page would look like a whole one.
- **Who asked goes away: the coroutine is cancelled** at its next `flush()`. `finally` runs.
- Limits: 64 KB for the head, `max_body` (8 MB) for the body, `timeout` (60 seconds) for a read. HTTP that two programs could understand in two ways is refused with 400: the strict mode of llhttp, a missing or double `Host`.

Where it is different from PHP: `exit` ends the request, not the server; the files of a form are in memory, `["name", "type", "size", "data"]`, not on the disk, since `max_body` limits them already;
a header that cannot be set any more gives nothing, and the reason is in `error_get_last()`.

`$ws = websocket($req)` makes the request a WebSocket, `websocket("ws://host/path")`, or `wss://`, asks for one: the same value, with `send`, `recv` (null at the end), `binary`, `close`, `closed`. `recv` in a `while` instead of
`on_message`, since a coroutine can wait. `send` waits only when a megabyte is still on its way. Dropping the value closes it.

With TLS it is `https` and `wss`: `http_serve(443, $page, ["ssl": ["local_cert": "site.pem", "local_pk": "site.key"]])`.

**HTTP/2 and HTTP/3 are there without asking**: with `ssl` the two sides choose, and the function does not see a difference but in `$req.protocol`. HTTP/2 goes without TLS too, for who begins with it (a proxy, gRPC). HTTP/3 is on the UDP port with the same
number, and the other answers say so with `Alt-Svc`; `"http3": false` leaves it out, `true` makes it an error if it cannot be. One table of seven functions (`How`) is all that the rest of the server knows of a protocol.

A QUIC connection is not a socket: all of them share one, and it is for us to know whose a packet is.

- **One socket, and the first thread reads it.** It looks at the packet only enough to know the thread it is for, and passes it on. Each thread does its own encryption and writes by itself. It is the same on every system, but to wake another thread for one
  packet costs: with 4 threads and one request at a time a page takes 48 µs instead of 25. Linux could give each thread a socket of its own (`SO_REUSEPORT`), and what is here would remain for the packets that come to the wrong one; Windows and macOS have nothing like it for UDP.
- **The name of a connection is chosen by us, so it says where it is**: thread, place and turn, encrypted in one block of AES. No table of names that threads must share and lock, and who looks from outside cannot tell that two names are of the same one.
  A client that changes network, from Wi-Fi to a mobile one, keeps its connection.
- Many packets go with one call, and come with one, where the system can (GSO and GRO on Linux, USO and URO on Windows).
- They go at the pace that the congestion control asks for, a few at a time, or the network would drop them.
- A connection that is over is forgotten at once: who still writes to it gets a reset that needs no memory (it is computed from the name). QUIC would keep it for a while only to repeat the same goodbye.
- Asking a client to prove its address (Retry) costs it a round trip, so it is done only for one that begins with what cannot be a beginning. Until then it gets at most three times the bytes it sent, as QUIC wants.
- A client can go away without a word, and with UDP nobody says so. When the server is closing it waits for ten times what an acknowledgement takes, and then no more.

Not there yet: WebSocket over HTTP/2 and 3, the first request inside the first packet (0-RTT, that somebody could repeat), ECN, `SO_REUSEPORT`, HTTP/3 on a socket that comes from a parent, compressed answers, ranges of a file. A proxy in front does them today.

Measured with one thread, 64 connections and the client on the same computer (2026-12-29), in requests a second; next to it TrueAsync 1.2.6, a PHP with coroutines and a server in C, with its JIT and one worker:

| Page | Windows | TrueAsync | Linux (WSL) | TrueAsync |
|---|---|---|---|---|
| `hello` | 51,400 | 33,800 | 63,200 | 62,600 |
| JSON | 49,500 | 31,800 | 59,800 | 61,500 |
| a form of 3 KB | 41,800 | 25,400 | 52,700 | 25,300 |
| 100 KB, one string | 23,900 | 17,600 | 32,200 | 16,100 |
| 100 KB, 6000 `echo` | 12,200 | 4,100 | 11,500 | 7,200 |
| making a coroutine and waiting for it | 120 ns | 620 ns | 80 ns | 500 ns |
| going from one to another | 20 ns | 110 ns | 20 ns | 90 ns |

Of a small page 70% is the system call that sends it: with one thread there is not much left to gain.

With each protocol, and with one and four threads for both (2026-12-30), thousands of requests a second. TrueAsync 1.2.6 is the one of its official Docker image on Linux, since the archives have no HTTP/3, and the one of its archive on Windows:

| | Connections × requests at once | Linux, 1 thread | TrueAsync | 4 threads | TrueAsync | Windows, 1 thread | TrueAsync | 4 threads | TrueAsync |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| `hello`, HTTP/1 | 64 × 1 | 92 | 72 | 252 | 222 | 42 | 27 | 122 | 83 |
| HTTP/1, TLS | 64 × 1 | 84 | 60 | 210 | 143 | 38 | 18 | 108 | 57 |
| HTTP/2, TLS | 64 × 1 | 76 | 52 | 193 | 130 | 35 | 17 | 99 | 50 |
| HTTP/2, TLS | 8 × 32 | 298 | 239 | 770 | 526 | 217 | 20 | 453 | 62 |
| HTTP/3 | 64 × 1 | 39 | 38 | 81 | **99** | | | | |
| HTTP/3 | 8 × 32 | 255 | 91 | 526 | 283 | | | | |
| 100 KB, HTTP/1, TLS | 16 × 1 | 23.5 | 4.5 | 53 | 17 | 12.7 | 3.3 | 23 | 9.9 |
| 100 KB, HTTP/2, TLS | 8 × 2 | 19.7 | 9.2 | 44 | 29 | 7.9 | 4.4 | 17.2 | 14.9 |
| 100 KB, HTTP/3 | 8 × 2 | 11.4 | 4.8 | 23 | 9.9 | | | | |

The clients are [h2load](https://nghttp2.org/documentation/h2load-howto.html) on Linux and [oha](https://github.com/hatoo/oha) on Windows, on the same computer. One run of 2 seconds each: a difference below 10% says nothing.
The only row behind is the one where each packet of HTTP/3 is alone and goes to another thread: see below, one socket.

An echo by WebSocket, 32 bytes, 64 connections that send at a fixed pace, on Linux with [tcpkali](https://github.com/satori-com/tcpkali): the messages a second that come back, and how late 95 in 100 of them are:

| | 1 thread | | 4 threads | |
|---|---:|---:|---:|---:|
| ph | 129,000 | 4 ms | 510,000 | 37 ms |
| TrueAsync | 65,000 | 11 ms | 259,000 | 18 ms |
| ph, the most | 297,000 | | 773,000 or more | |
| TrueAsync, the most | 70,000 | | 259,000 or more | |

A client that sends without a pause is slowed down by ph, that reads no more until its answers have gone. TrueAsync goes on reading, until its memory is over.

**`http_serve` does it all, or a part.** What the first argument is says how much:

| `http_serve(...)` | |
|---|---|
| `8080`, `"127.0.0.1:8080"`, `"unix:///run/a.sock"` | it listens there, unless a parent has given a socket: then it takes that one. So the same program works alone and under a parent, without a line about it |
| a socket that listens | it takes its connections, until somebody closes it. Many threads and processes can do it with the same one |
| a connection | it serves that one, and returns when it is over: `while ($c = stream_socket_accept($s)) runco http_serve($c, $page)` is a server written in ph |

- **The socket of a parent** is found as systemd gives it (`LISTEN_FDS`: number 3) or as ooth does (`OOTH_LISTEN_HANDLE`, a native number: on Windows there is nothing usual). What parent and child say to each other, how many processes
  there are and when they stop is not a thing of `http_serve`: it is a program in ph, as `examples/11_workers.ph`. To stop, it closes the socket.
- **Threads: as many as they are worth**, at most `threads`, by default one for each processor. It starts with one, or with `min_threads`, and never has less. Requests that wait cost nothing, however many: only when the loops compute for more than 80% of the time others are added, on trial.
  They stay if there are more pages in a second (at least 30% of what they could add), or as many but each sooner by 30% and a millisecond. If not they go away, and the next trial is later, from 4 to 256 windows, unless the pages grow
  meanwhile. They go 1, 2, 4, 8 while it is worth it, and away one at a time when the others would be busy for less than half of the time. No thread is added with less than a tenth of the memory left. So it stops by itself where pages fight for a
  lock, wait for a database, or the processors are over. A window is `every`, 0.5 seconds.
  If something else on the computer disturbs a trial, a thread that is not needed can stay: it costs little, and goes away when there is less to do.
- A connection is closed in two steps, with HTTP/2 and 3: first "ask no more here", then, when what was on its way has come, the real end. So who asks loses nothing, and has nothing to ask again.
- A connection stays on the thread that accepted it. When a thread is added, each of the others closes some of those that are kept open, after an answer: who had them opens a new one, that goes to who is free.
- **`$globals` are copied to a thread when it is added**: what changes later in the main program is seen only by the pages of that thread. What all must see goes through a channel.
- A function that captured something that cannot leave its thread, a database that is open or a file, is served by one thread, in silence; with `threads` above 1 it is an error at the start.

| Choice | Why | Instead of |
|---|---|---|
| The connection is a state machine in C | About 4% more pages, since most of the time is in the system, and no stack for who waits | A coroutine that reads, calls and writes, in ph. It was so before |
| One buffer to read, that all share | It was 128 KB for each connection, also for one that says nothing | One for each |
| One hook in a task, `tell` | C knows that a coroutine has ended, or that who waits for C was cancelled and it has to end first. The same for a page, for `http_serve`, for a function on another thread | A coroutine for each thing that C follows |
| The gain is measured, not guessed | Neither the processor nor the line say whether one more thread helps: with 16 threads on this computer there were fewer pages than with 8 | One for each processor from the start |

### The libraries of others

Compiled from source into ph, static, bound in C and never through the FFI. Their build systems are never used: the files, the options, the address of the
sources are in `Taskfile.yml`, a few lines each, and one archive is made for each target. What counts is the feature, not the library.

A library is taken only if it is well maintained, well known and used by important projects; its sources are never changed, and what joins it to ph is short. What it cannot do that way, ph does not have.

| Core | How | |
|---|---|---|
| Dates | timelib, the one of PHP | done |
| Regular expressions, `mb_strtoupper` and the like | PCRE2, the one of PHP | done |
| Processes, sockets, files, addresses | libuv | done |
| DNS | c-ares | done |
| Files that change | notify | done |
| C compiled while the program runs | TinyCC | done |
| HTTP client | libcurl + nghttp2; ngtcp2 + nghttp3 for HTTP/3 | done |
| HTTP server | llhttp; nghttp2 for HTTP/2; ngtcp2 + nghttp3 for HTTP/3 | done |
| HTTP client that passes for a browser | curl-impersonate | done |
| WebSocket, server and client | our own, 100 lines on the streams | done |
| TLS, `hash` | AWS-LC | done; `openssl_*` and `hash_hmac` not yet. `crc32` is of zlib-rs |
| SQL | SQLite, turso | done |
| HTML, XML and their DOM, CSS selectors | html5ever, selectors, xot | done |
| XPath 3.1 | xee | done |
| YAML | libyaml | done |
| JSONata | jsonata-rs | done |
| Passwords, encryption | libsodium | |
| Compression, archives | zlib-rs, zstd, brotli, bzip2, liblzma; libarchive | done |
| Images | image, fast_image_resize, jpeg-encoder, libwebp, dav1d + libavif, ravif, resvg | done |
| Mail | mail-parser, mail-builder | done |

**Why PCRE2.** `preg_*` must give what PHP gives, and this is its engine; it is only C, it has its own JIT, and its tables of Unicode are also what
`mb_strtoupper`, `mb_strtolower` and `mb_convert_case` need. RE2 is C++ and has neither backreferences nor lookaround. The one of QuickJS has the rules of JavaScript
and no JIT. ICU would only add its data, tens of megabytes.

**Why llhttp, nghttp2, ngtcp2 and nghttp3.** llhttp is strict and is the parser of Node; reading a request is a small part of the 3 µs of our own code in a small page, out of 22, so a faster one would not be seen. nghttp2 is inside already, for curl, and has
a server too. ngtcp2 and nghttp3 are by the same author, only C, without dependencies, and are what curl uses for HTTP/3: one library for both sides. quiche is Rust, lsquic wants BoringSSL, msquic has no HTTP/3.

**Why jsonata-rs.** It passes the whole suite of the language, 2,006 cases of 2,006, and a page of 5 MB takes 6 to 33 ms. [jsonata-cpp](https://github.com/rayokota/jsonata-cpp) is 60 to 80 times slower and stopped on some of the cases; the original is JavaScript.

**Why html5ever, selectors, xot and xee.** [html5ever](https://github.com/servo/html5ever) is the parser of Servo, [selectors](https://crates.io/crates/selectors) the engine of Firefox: nothing in use is more tried. [xee](https://github.com/Paligo/xee) is XPath 3.1,
92% of the cases of the W3C by its own count, and it works on the tree of [xot](https://github.com/Paligo/xot): the page is parsed straight into that tree, so one tree serves all three and nothing is copied. Its limits are those written above, speed first; they are accepted, because its sources are not changed.
Left out: Lexbor, the one of PHP, faster but without XPath; libxml2 and pugixml, with XPath 1.0 only; Blitz, Ladybird and the XPath of Servo, that bring a browser along; two trees, one for HTML and one for XPath, because of the copy. ph is 6 MB larger.
150,000 random expressions gave a value or an error, and never stopped the program. Even so a library in Rust has hundreds of places where it may give up (`panic`): for JSONata and the documents that is an error of ph like the others, not the end of a server. This is 2.8 MB more in the executable, for all the libraries in Rust.

**Why these for images.** libvips, that sharp uses, brings GLib and is LGPL; ImageMagick has a long list of holes; stb reads few formats and is not made for files from outside. The crates of [image-rs](https://github.com/image-rs) are in most programs in Rust and read files without touching memory that is not theirs.
Around them: libwebp of Google, since the one in Rust writes only without loss; dav1d and libavif for AVIF, as in Chrome and Firefox, since the reader in Rust is 6 MB and has not changed for a year and a half; ravif, on rav1e, writes it; resvg for SVG. All the rest is resizing, and fast_image_resize is the fastest there is.
A JPEG of 2725x2225 brought to a width of 720 and written, in milliseconds, one picture at a time, best of some runs:

| | ph | sharp 0.35.6 | Bun 1.5 |
|---|---|---|---|
| JPEG | 25 | 20 | 8 |
| PNG | 101 (634 KB) | 34 (975 KB) | 13 (705 KB) |
| WebP | 53 | 51 | 16 |
| AVIF, on all processors | 199 (19 KB) | 211 (26 KB) | not tried |
| JPEG at full size | 75 | 43 | 14 |


**Why notify.** libuv sees changes too, but not in the folders below on Linux, does not join what belongs together and does not see that a file was moved. [notify](https://github.com/notify-rs/notify) is what rust-analyzer, Deno and cargo-watch use.

**Why zlib-rs.** It has the interface of zlib, so curl, libarchive and `gzencode` use it without knowing, and it is in Firefox since version 151. Compared here on two texts of 1 MB and on a program of 8 MB, level 6, in milliseconds:

| | zlib 1.4 | zlib-rs 0.6 | libdeflate 1.27 |
|---|---|---|---|
| text | 4.9 (10.6%) | 3.1 (10.6%) | 4.6 (8.9%) |
| JSON | 6.8 (15.3%) | 3.6 (15.3%) | 6.0 (11.1%) |
| program | 276 (45.2%) | 110 (46.3%) | 80 (44.9%) |
| back, text | 0.66 | 0.57 | 0.21 |

libdeflate makes smaller files and reads them 3 times faster, but only knows texts that are all in memory: it would be one more library beside zlib, not instead of it. zlib-ng makes its headers with its own build system. Bun has rewritten its own from those two.

**Why libarchive.** It is the `tar` of Windows, macOS and FreeBSD, and has one interface for all formats. libzip, the one of PHP, has only zip. minizip and miniz the same.

**Why mail-parser and mail-builder.** They are of [Stalwart](https://stalw.art), a mail server: they are tried on mail that breaks every rule.

**Why c-ares.** Node and curl use it, and so does Bun; it asks for any kind of record and works with sockets that the loop looks at. libuv only has the two calls of the system for addresses, on a thread each.

**Why curl-impersonate as it is given.** Its authors make a static archive for each of our systems, and what makes it work is a set of changes to curl and BoringSSL that they keep up to date: here it is only taken. Its curl, nghttp2 and the others have the same names as ours, so in each archive every name that is defined there
gets `ci_` in front: a few lines of C read the names in the index of the archive, and `rust-objcopy`, that comes with Rust, changes them. The archive for Windows comes from the compiler of Microsoft and wants ten small things from its library: they are in `stdlibx.c`.

**Why AWS-LC.** The same interface as OpenSSL, that curl and the others know, and what QUIC asks for. OpenSSL makes a part of its sources with Perl, here it is made already. It is the one that [HAProxy](https://www.haproxy.com/blog/state-of-ssl-stacks)
recommends for speed. Each new connection of a server is one signature. LibreSSL, that was here before, and AWS-LC on the same computer, in a second, on Windows and on Linux:

| | LibreSSL | AWS-LC | OpenSSL 3 |
|---|---:|---:|---:|
| P-256, signatures | 690, 1,270 | 61,400, 67,200 | 55,000 |
| RSA-2048, signatures | 180, 380 | 4,260, 4,040 | 4,000 |
| AES-128-GCM, GB | 3.3, 3.4 | 7.1, 12.7 | 13.4 |

ph is 0.8 MB larger. Its TLS half is C++ without exceptions, and needs nothing of the C++ library at run time. The sources come from [the package for Rust](https://crates.io/crates/aws-lc-sys), that has no tests and has the list of the files
for each system: `Taskfile.yml` reads those lists. The entropy that it can take from the timing of the processor is left out: the one of the system is used.

Optional modules, linked only if used: libpq, libssh2, a webview. MySQL and Redis protocols can be written in ph.
Left out: oniguruma, libffi, libiconv, openldap, mpir. Licenses and sizes are checked before anything goes in.

The executable is 59 MB on Windows, 64 on Linux, 61 on macOS and 53 on Linux with ARM64. Turso, JSONata and the documents are 25 of them; images without AVIF, archives, mail, DNS and files that change 11; AVIF, SVG and TinyCC another 11; the curl that passes for a browser 4.

### Building

`Taskfile.yml`, run by [Task](https://taskfile.dev): one program without dependencies whose shell is its own, so the same lines work on every system.
The only thing to install is Task. In an empty folder, `task -t https://raw.githubusercontent.com/mefistofelix/ph/main/Taskfile.yml` does all the rest, each thing the first time it is needed and at a fixed version:

1. `curl` or `wget` of the system take `hx`, one program that takes and unpacks anything. From here on it is always `hx`. It is ready for Windows and Linux on x86-64 only: elsewhere the variable `HX` must say where one is.
2. The sources of ph, if that file came alone.
3. zig, ready made: the compiler and the linker of everything, from any system to any other, `task TARGET=aarch64-macos`.
4. NASM, only to build for x86-64: dav1d has its assembler for it in that language, and so has AWS-LC for Windows. The compiler reads all the others by itself. It is compiled by zig from its sources: ready there is not one for each system.
5. The sources of the libraries. A library that gives official static archives for all our systems is taken as it is: today only curl-impersonate does.
6. Rust, by rustup, for Turso, JSONata, the documents, images, mail and files that change: all in `tools/rust` (0.9 GB), without touching the Rust of the computer, if there is one.

**A library in Rust** is the only one built with its own build system, cargo: nothing else resolves its crates. It gives one static archive, its C is compiled by zig, and zig links it with the rest, so neither
Visual Studio nor gcc are needed. For Windows the archive is made for the target `gnullvm`, the ABI of zig, by a compiler for `gnu`, the only one that has a linker of its own for the programs that cargo runs on the way; on Linux that linker is zig.
Turso is taken from its official C interface (`sdk-kit`), with a `Cargo.toml` of ours, because its own makes a DLL too, and for that wants `windres`. At each new run of a statement it forgets the values bound to it, that SQLite and PHP keep: ph remembers them and gives them again.
Whole-program optimization takes 3 minutes more and gives 5% less; the profile for size gives 3 MB less, and inserts take 30% more: neither is used. All the libraries in Rust are in one archive, or the library of Rust would be there many times: `src/stdlibx.rs` is its only file, a few lines for each library, and `Taskfile.yml` says which ones and at which version.

What is on the computer already is used if the variables `ZIG`, `HX` and `NASM` say where it is.

For macOS the names of what is in its frameworks are written in `Taskfile.yml` (`apple`): the linker needs nothing else, and Apple's SDK cannot be given away.

Compiled this way from Windows, with all the libraries: Linux x86-64 (all the tests pass there too), Linux ARM64 with musl and macOS ARM64 (never run yet). Android and iOS need the headers of
their system, that zig does not have.

## 13. Roadmap

A step is finished when its examples run in all three forms.

1. Engine, parser, arrays, closures, errors, templates, JIT, AOT. **Done**, except the gaps in section 4.
2. JIT on ARM64. Linux x64 is done.
3. Types, layouts, `ref`, `require` (first version done); `finally`, `match`. **Done.**
4. Async (`04`): coroutines, `runco`, `runth`, `$globals`, `suspend`, the loop, threads, channels, workers (`11`). **Done.** The library of PHP: **done**. libuv, SQLite, HTTP client, HTTP server (`05`), WebSocket, YAML, TLS, HTTP/2, HTTP/3, Turso, JSONata, HTML and XPath: **done**.
5. Version table, watcher, reload.
6. FFI (`06`), also C that calls ph. **Done.** Embedding.
7. Serializer, `step`, `persist` (`07`).
8. Mobile, optional modules, snapshots.

## 14. Open questions

1. A name with no methods that looks like a type is an error only if nothing defines it: `fn Usr.greet()` is not noticed.
2. `state` and `persist`, now that there are threads: whose is a variable of the file?
3. Declared base types, `$x: Int`, convert as the fields of a layout do and fail on what does not fit: `"12"` and `2.9` become ints,
   `"abc"` is an error, `null` is 0. Or should they refuse any other type?
4. Automatic HTML escaping in templates, for example `<?~ ?>`?
5. An error that nobody catches in the main program, while a `detached` coroutine goes on: it is printed, and the process ends only when that one does. Good for a server; a program whose `detached` never ends stays there. Should it end at once?
