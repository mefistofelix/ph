// ph inside another program, with the four kinds of library: calls back from its own thread, has a descriptor, wants to be called now and then, opens a loop of its own
#define PH_HOST
#include "../src/ph.c"
#ifdef _WIN32
#define THREAD(name) static DWORD WINAPI name(void *x)
static void start(LPTHREAD_START_ROUTINE f, void *x) { CloseHandle(CreateThread(0, 0, f, x, 0, 0)); }
static void nap(int ms) { Sleep((DWORD)ms); }
static PhFd fd_new(void) { return CreateEventA(0, 0, 0, 0); }
static void fd_ring(PhFd f) { SetEvent(f); }
static void fd_read(PhFd f) {}
#else
#include <pthread.h>
#define THREAD(name) static void *name(void *x)
static void start(void *(*f)(void *), void *x) { pthread_t t; pthread_create(&t, 0, f, x); pthread_detach(t); }
static void nap(int ms) { usleep((useconds_t)ms * 1000); }
static int ends[2];
static PhFd fd_new(void) { (void)!pipe(ends); return ends[0]; }
static void fd_ring(PhFd f) { (void)!write(ends[1], "x", 1); }
static void fd_read(PhFd f) { char c; (void)!read(f, &c, 1); }
#endif
static Vm *vm;
typedef struct { PhTicket who; int ms; } Job;

// 1. Calls back from a thread of its own
THREAD(job) { Job j = *(Job *)x; free(x); if (j.ms > 0) nap(j.ms); char s[40]; int n = snprintf(s, sizeof s, "after %d", j.ms); ph_done(vm, j.who, j.ms < 0 ? (PhValue){PH_ERROR, .s = "bad time", .len = 8} : (PhValue){PH_TEXT, .s = s, .len = (size_t)n}); return 0; }
static Value later(Vm *vm, int n, Value *v) { Job *j = malloc(sizeof *j); *j = (Job){ph_ticket(vm), (int)v[0].i}; start(job, j); return NIL; }

// 2. Has a descriptor: the step looks at what is ready
static PhFd fd; static PhTicket reader; static atomic_bool arrived;
THREAD(sender) { nap(20); arrived = true; fd_ring(fd); return 0; }
static double fd_step(void *x) {
    if (atomic_exchange(&arrived, false)) { fd_read(fd); ph_done(vm, reader, (PhValue){PH_INT, .i = 7}); }
    return -1;
}
static Value fd_wait(Vm *vm, int n, Value *v) { reader = ph_ticket(vm); start(sender, NULL); return NIL; }

// 3. Wants to be called every 5 ms
static PhTicket player; static int beats;
static double play_step(void *x) {
    static double next;
    if (!beats) return -1;
    double now = ph_now();
    if (now >= next) { next = now + .005; if (!--beats) { ph_done(vm, player, (PhValue){PH_FLOAT, .d = 1.5}); return -1; } }
    return next - now;
}
static Value play(Vm *vm, int n, Value *v) { player = ph_ticket(vm); beats = 6; return NIL; }

// 4. A dialog: a loop inside a function called by ph. The others go on
static bool closed;
static Value dialog(Vm *vm, int n, Value *v) { closed = false; do { ph_run(vm); if (!closed) vm->sys->gui.wait(vm->sys->gui.x, vm->sys->fd, vm->sys->nfd); } while (!closed); return INT(n); }
static Value close_dialog(Vm *vm, int n, Value *v) { closed = true; return NIL; }

// 5. Calls a function of ph, that waits: C gets null, and the function goes on later. If it does not wait C gets what it returns
static Value click(Vm *vm, int n, Value *v) {
    Value a = INT(20), now = ph_callback(vm, v, 1, &a), later = ph_callback(vm, v + 1, 1, &a);
    bool good = later.t == T_NULL;
    drop(vm, later);
    return good ? now : NIL;
}

static const char program[] =
    "echo click(fn($x) => $x + 1, fn($x) { sleep(0.001); echo \"clicked \", $x, \"\\n\"; return 5; }), \" \"; sleep(0.05);\n"
    "try { click(fn($x) { throw error(\"Bad\", \"in a click\"); }, fn() => null); sleep(0.001); } catch (Bad $e) { echo $e.message, \"\\n\"; }\n"
    "$a = spawn fn() => later(40);\n$b = spawn fn() => fd_wait();\n$c = spawn fn() => play();\n"
    "$d = spawn fn() { try { return later(-1); } catch (Error $e) { return $e.message; } };\n"
    "$s = $a.wait() ~ \",\" ~ $b.wait() ~ \",\" ~ $c.wait() ~ \",\" ~ $d.wait();\n"
    "$n = 0; spawn fn() { sleep(0.01); echo \"in \"; sleep(0.01); echo later(5), \" \"; close_dialog(); };\n"
    "dialog(); echo \"closed \", $s, \"\\n\";\n"
    "$all = []; for ($i = 0; $i < 200; $i++) $all[] = spawn fn() => later($i % 10); foreach ($all as $t) $n += strlen($t.wait()); echo $n, \"\\n\";\n";
int main(void) {
    FILE *f = fopen("build/host.ph", "wb"); fwrite(program, 1, sizeof program - 1, f); fclose(f);
    vm = ph_new();
    fd = fd_new();
    ph_def(vm, (PhDef){"later", later, 1, 1}); ph_def(vm, (PhDef){"fd_wait", fd_wait}); ph_def(vm, (PhDef){"play", play}); ph_def(vm, (PhDef){"click", click, 2, 2});
    ph_def(vm, (PhDef){"dialog", dialog}); ph_def(vm, (PhDef){"close_dialog", close_dialog});
    ph_add(vm, (PhLoop){.fd = &fd, .step = fd_step});
    ph_add(vm, (PhLoop){.step = play_step});
    Fn *main = ph_load(vm, "build/host.ph");
    if (!main) { puts(vm->msg); return 1; }
    ph_start(vm, main);
    ph_loop(vm);
    int code = vm->code;
    return ph_end(vm) ? 70 : code;
}
