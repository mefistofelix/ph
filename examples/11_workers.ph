// A parent that listens and accepts nothing, and its workers, that take the connections by themselves: as many as it takes, each with some threads.
//     ph examples/11_workers.ph 8080 [most] [seconds that a worker stays without work]
// They talk in lines, on stdin and stdout, in the way of ooth: v=1 event=ready|start|end|stop. So the workers of this file can run under ooth too.

fn line($event, $more = "") => sprintf("v=1 event=%s ts=%d000%s\n", $event, (int)(microtime(true) * 1e6), $more);

// ---- a worker, by hand. http_serve(8080, fn($req) { page($req); }) alone does all this: it finds the socket of its parent, takes as many threads as they are worth and says the same lines

fn page($req) { // what the program does. Here: a page that takes some time
    $id = bin2hex(random_bytes(6)); $began = hrtime(true);
    fwrite(STDOUT, line("start", " id=$id"));
    try {
        if (isset($req.query.wait)) sleep((float)$req.query.wait);
        echo "Hello from process ", getmypid(), "\n";
    } finally { fwrite(STDOUT, line("end", " id=$id duration_ns=" ~ (hrtime(true) - $began))); }
}
fn worker($threads) {
    $n = getenv("OOTH_LISTEN_HANDLE");
    $door = fopen($n === false ? "php://fd/3" : "php://handle/$n", "r+");
    if (!$door) throw error("Error", "no socket: " ~ error_get_last().message);
    $all = []; for ($i = 0; $i < $threads; $i++) $all[] = runco runth http_serve($door, fn($req) { page($req); });
    fwrite(STDOUT, line("ready"));
    while (($l = fgets(STDIN)) !== false && !str_contains($l, "event=stop")) {} // it also stops if the parent dies
    fclose($door); // all the threads stop to accept. Those that have a page to end, end it
    foreach ($all as $t) $t.wait();
}

// ---- the parent

fn start($door) {
    $me = str_starts_with(basename(PHP_BINARY), "ph") ? [PHP_BINARY, $globals.file] : [PHP_BINARY];
    $p = proc_open([...$me, "worker", 2], [["pipe", "r"], ["pipe", "w"], 2, $door], ref $io);
    if (!$p) throw error("Error", error_get_last().message);
    return ["process": $p, "in": $io[0], "out": $io[1], "ready": false, "stops": false, "busy": 0, "since": clock()];
}
fn parent($port, $most, $rest, $slots = 4) { // slots: how many pages at once are enough work for one
    $door = stream_socket_server("[::]:$port", ref $code, ref $why);
    if (!$door) throw error("Error", "cannot listen on $port: $why");
    echo "listening on port ", substr(strrchr(stream_socket_get_name($door, false), ":"), 1), "\n";
    $workers = $work = []; // work: those that were not told to stop
    while (true) {
        $read = array_map(fn($w) => $w.out, $workers);
        if (!$work) $read.door = $door; // nobody would take who comes: look if somebody does
        stream_select(ref $read, ref $none, ref $none2, $workers ? max(0.05, $rest / 4) : null);
        foreach ($read as $i : $from) {
            if ($i === "door") { $workers[] = $work[] = start($door); echo "+ ", count($workers), "\n"; continue; }
            $l = fgets($from);
            if ($l === false) { proc_close($workers[$i].process); unset($workers[$i]); echo "- ", count($workers), "\n"; continue; }
            $workers[$i].since = clock();
            if (str_contains($l, "event=ready")) $workers[$i].ready = true;
            else if (str_contains($l, "event=start")) $workers[$i].busy++;
            else if (str_contains($l, "event=end")) $workers[$i].busy--;
        }
        foreach ($workers as $i : $w) if ($w.ready && !$w.stops && !$w.busy && clock() - $w.since > $rest) {
            $workers[$i].stops = true;
            fwrite($w.in, line("stop")); fclose($w.in);
        }
        $work = array_filter($workers, fn($w) => !$w.stops);
        if ($work && min(array_column($work, "busy")) >= $slots && count($workers) < $most) { $workers[] = start($door); echo "+ ", count($workers), "\n"; }
    }
}

$globals.file = $argv[0];
if (($argv[1] ?? "") === "worker") worker((int)$argv[2]);
else parent((int)($argv[1] ?? 8080), (int)($argv[2] ?? 4), (float)($argv[3] ?? 10));
