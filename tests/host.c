// ph inside another program, with the four kinds of library: blocks, has a descriptor, wants to be called now and then, opens a loop of its own
#define PH_HOST
#include "../src/ph.c"
#ifdef _WIN32
static PhFd fd_new(void) { return CreateEventA(0, 0, 0, 0); }
static void fd_ring(PhFd f) { SetEvent(f); }
static void fd_read(PhFd f) {}
#else
static int pair[2];
static PhFd fd_new(void) { (void)!pipe(pair); return pair[0]; }
static void fd_ring(PhFd f) { (void)!write(pair[1], "x", 1); }
static void fd_read(PhFd f) { char c; (void)!read(f, &c, 1); }
#endif
static void nap(int ms) { nanosleep(&(struct timespec){.tv_nsec = ms * 1000000}, NULL); }
static Th *th;
typedef struct { PhTicket who; int ms; } Job;

// 1. Blocks, so it goes on another thread
static void job(void *x) { Job j = *(Job *)x; free(x); if (j.ms > 0) nap(j.ms); char s[40]; int n = snprintf(s, sizeof s, "after %d", j.ms); ph_done(th, j.who, j.ms < 0 ? (PhValue){PH_ERROR, .s = "bad time", .len = 8} : (PhValue){PH_TEXT, .s = s, .len = (size_t)n}); }
static Value later(Th *th, int n, Value *v) { Job *j = malloc(sizeof *j); *j = (Job){ph_ticket(th), (int)v[0].i}; ph_work(th, job, j); return NIL; }

// 2. Has a descriptor: the step looks at what is ready
static PhFd fd; static PhTicket reader; static atomic_bool arrived;
static void *sender(void *x) { nap(20); arrived = true; fd_ring(fd); return NULL; } // a thread of the library
static double fd_step(void *x) {
    if (atomic_exchange(&arrived, false)) { fd_read(fd); ph_done(th, reader, (PhValue){PH_INT, .i = 7}); }
    return -1;
}
static Value fd_wait(Th *th, int n, Value *v) { reader = ph_ticket(th); pthread_t t; pthread_create(&t, NULL, sender, NULL); pthread_detach(t); return NIL; }

// 3. Wants to be called every 5 ms
static PhTicket player; static int beats;
static double play_step(void *x) {
    static double next;
    if (!beats) return -1;
    double now = ph_now();
    if (now >= next) { next = now + .005; if (!--beats) { ph_done(th, player, (PhValue){PH_FLOAT, .d = 1.5}); return -1; } }
    return next - now;
}
static Value play(Th *th, int n, Value *v) { player = ph_ticket(th); beats = 6; return NIL; }

// 4. A dialog: a loop inside a function called by ph. The others go on
static bool closed;
static Value dialog(Th *th, int n, Value *v) { closed = false; do { ph_run(th); if (!closed) th->sys->gui.wait(th->sys->gui.x, th->sys->fd, th->sys->nfd); } while (!closed); return INT(n); }
static Value close_dialog(Th *th, int n, Value *v) { closed = true; return NIL; }

// 5. Calls a function of ph, that waits: C gets null, and the function goes on later. If it does not wait C gets what it returns
static Value click(Th *th, int n, Value *v) {
    Value a = INT(20), now = ph_callback(th, v, 1, &a), later = ph_callback(th, v + 1, 1, &a);
    bool good = later.t == T_NULL;
    drop(th, later);
    return good ? now : NIL;
}

static const char program[] =
    "echo click(fn($x) => $x + 1, fn($x) { sleep(0.001); echo \"clicked \", $x, \"\\n\"; return 5; }), \" \"; sleep(0.05);\n"
    "try { click(fn($x) { throw error(\"Bad\", \"in a click\"); }, fn() => null); sleep(0.001); } catch (Bad $e) { echo $e.message, \"\\n\"; }\n"
    "$a = runco fn() => later(40);\n$b = runco fn() => fd_wait();\n$c = runco fn() => play();\n"
    "$d = runco fn() { try { return later(-1); } catch (Error $e) { return $e.message; } };\n"
    "$s = $a.wait() ~ \",\" ~ $b.wait() ~ \",\" ~ $c.wait() ~ \",\" ~ $d.wait();\n"
    "$n = 0; runco fn() { sleep(0.01); echo \"in \"; sleep(0.01); echo later(5), \" \"; close_dialog(); };\n"
    "dialog(); echo \"closed \", $s, \"\\n\";\n"
    "$all = []; for ($i = 0; $i < 200; $i++) $all[] = runco fn() => later($i % 10); foreach ($all as $t) $n += strlen($t.wait()); echo $n, \"\\n\";\n";
int main(void) {
    FILE *f = fopen("build/host.ph", "wb"); fwrite(program, 1, sizeof program - 1, f); fclose(f);
    th = ph_new();
    fd = fd_new();
    ph_def(th, (PhDef){"later", later, 1, 1}); ph_def(th, (PhDef){"fd_wait", fd_wait}); ph_def(th, (PhDef){"play", play}); ph_def(th, (PhDef){"click", click, 2, 2});
    ph_def(th, (PhDef){"dialog", dialog}); ph_def(th, (PhDef){"close_dialog", close_dialog});
    ph_add(th, (PhLoop){.fd = &fd, .step = fd_step});
    ph_add(th, (PhLoop){.step = play_step});
    Fn *main = ph_load(th, "build/host.ph");
    if (!main) { puts(th->msg); return 1; }
    ph_start(th, main);
    ph_loop(th);
    int code = th->vm->code;
    return ph_end(th) ? 70 : code;
}
