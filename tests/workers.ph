// A socket that listens given to other processes, stream_select and $argv. The program is its own worker
if (($argv[1] ?? "") === "worker") {
    $s = fopen($argv[2], "r+"); echo "event=ready ", stream_get_meta_data($s).stream_type, " ", json_encode(array_slice($argv, 3)), "\n";
    runco fn() { while (($l = fgets(STDIN)) !== false && !str_contains($l, "event=stop")) {} fclose($s); };
    $used = fn() { $u = getrusage(); return $u["ru_utime.tv_sec"] + $u["ru_stime.tv_sec"] + ($u["ru_utime.tv_usec"] + $u["ru_stime.tv_usec"]) / 1e6; };
    $idle = runco fn() { sleep(0.1); $u = $used(); sleep(0.4); return $used() - $u < 0.1 ? "idle" : "busy with nothing to do"; }; // three that look at one socket must not wake each other
    http_serve($s, fn($r) { echo getmypid(); });
    echo "event=over ", $idle.wait(), "\n"; exit(0);
}
$me = str_starts_with(basename(PHP_BINARY), "ph") ? [PHP_BINARY, $argv[0]] : [PHP_BINARY];
$s = stream_socket_server("127.0.0.1:0"); $at = stream_socket_get_name($s, false);
$p = []; $io = []; for ($i = 0; $i < 3; $i++) $p[$i] = proc_open([...$me, "worker", "php://fd/3", "a b", "\"c\""], [["pipe", "r"], ["pipe", "w"], 2, $s], ref $io[$i]);
$out = array_column($io, 1); $n = 0; while ($n < 3) { $r = $out; stream_select(ref $r); foreach ($r as $x) { $n++; echo fgets($x); } }
sleep(0.6); $seen = []; $all = []; for ($i = 0; $i < 60; $i++) $all[] = runco file_get_contents("http://$at/"); foreach ($all as $t) $seen[$t.wait()] = 1; echo count($seen) > 1 ? "several workers\n" : "only one\n";
$r = $out; $t0 = clock(); echo stream_select(ref $r, ref $none, ref $none2, 0, 50000), count($r), clock() - $t0 > 0.04 ? " waited\n" : " too soon\n";
$r = [$s]; echo stream_select(ref $r, ref $none, ref $none2, 0), "\n";
foreach ($io as $x) { fwrite($x[0], "v=1 event=stop\n"); fclose($x[0]); } foreach ($io as $i : $x) echo trim(stream_get_contents($x[1])), " ", proc_close($p[$i]), "\n";
$c = runco stream_socket_client($at); $r = ["door": $s, "in": $f = fopen("php://memory", "r")]; echo stream_select(ref $r), json_encode(array_keys($r)), "\n";
$r = [$s]; while (!stream_select(ref $r)) {} $d = stream_socket_accept($s, 0); echo is_resource($d) ? "accepted" : "nobody", "\n"; $c = $c.wait();
$r = [$d]; $w = runco stream_select(ref $r); sleep(0.01); fwrite($c, "hello\nyou"); echo $w.wait(), fgets($d), json_encode(fopen("php://fd/9999", "r")), "\n";
$io = null; try { proc_open([...$me, "worker", "php://fd/3"], [["pipe", "r"], ["pipe", "w"], 2, $c], ref $io); } catch (TypeError $e) { echo $e.message, "\n"; }
