// http_serve with a socket that a parent gave, with one connection at a time, and how it ends. The program is its own worker
if (($argv[1] ?? "") === "worker") {
    http_serve("127.0.0.1:1", fn($r) { if ($r.path === "/slow") sleep(0.3); echo "from the worker ", $r.path; }, json_decode($argv[2], true));
    exit(0);
}
$me = str_starts_with(basename(PHP_BINARY), "ph") ? [PHP_BINARY, $argv[0]] : [PHP_BINARY];
fn ask($at, $path) { $c = stream_socket_client($at); if (!$c) return "nobody"; fwrite($c, "GET $path HTTP/1.0\r\n\r\n"); $x = stream_get_contents($c); return substr($x, (int)strpos($x, "\r\n\r\n") + 4); }
$tidy = fn($l) => trim(preg_replace("/(ts|id|duration_ns)=\\d+/", "\$1=N", (string)$l));

$s = stream_socket_server("127.0.0.1:0"); $at = stream_socket_get_name($s, false);
echo "-- a parent that follows it\n";
putenv("LISTEN_FDS=1"); $p = proc_open([...$me, "worker", '{"report": true}'], [["pipe", "r"], ["pipe", "w"], 2, $s], ref $io);
echo $tidy(fgets($io[1])), "\n", ask($at, "/a"), "\n", $tidy(fgets($io[1])), "\n", $tidy(fgets($io[1])), "\n";
$slow = runco ask($at, "/slow"); echo $tidy(fgets($io[1])), "\n"; fwrite($io[0], "v=1 event=stop ts=1\n"); echo $slow.wait(), "\n", $tidy(stream_get_contents($io[1])), "\n", proc_close($p), "\n";
echo "-- a parent that dies\n";
$p = proc_open([...$me, "worker", '{"report": 1, "threads": 1}'], [["pipe", "r"], ["pipe", "w"], 2, $s], ref $io); echo $tidy(fgets($io[1])), "\n"; fclose($io[0]); echo json_encode(stream_get_contents($io[1])), proc_close($p), "\n"; putenv("LISTEN_FDS");

echo "-- a loop of our own, that gives it one connection at a time\n"; $all = [];
$own = runco fn() { for ($i = 0; $i < 3; $i++) { $c = stream_socket_accept($s); $all[] = runco fn() { http_serve($c, fn($r) { echo $r.path, " by hand"; }); echo is_resource($c) ? "open" : "closed", "\n"; }; } };
$c = stream_socket_client($at); foreach (["/1", "/2"] as $x) { fwrite($c, "GET $x HTTP/1.1\r\nHost: h\r\n\r\n"); $n = 0; while (($l = fgets($c)) !== "\r\n") if (str_starts_with($l, "Content-Length: ")) $n = (int)substr($l, 16); echo fread($c, $n), "\n"; } fclose($c);
echo ask($at, "/3"), "\n", ask($at, "/4"), "\n"; $own.wait();

echo "-- cancelled in the middle\n"; $note = channel(10);
$t = runco http_serve($s, fn($r) { try { sleep(5); } finally { $note.send("the page ended"); } }, ["threads": 1]);
$c = stream_socket_client($at); $a = runco ask($at, "/x"); sleep(0.05); $t0 = clock(); $t.cancel(); try { $t.wait(); } catch (Error $e) { echo $e.message, "\n"; }
echo $note.recv(1.0), "\n", json_encode([$a.wait(), stream_get_contents($c), is_resource($s)]), clock() - $t0 < 1 ? "" : " late", "\n";

echo "-- processes that have enough let the others go first\n"; putenv("LISTEN_FDS=1"); $p = []; $io = [];
for ($i = 0; $i < 3; $i++) { $p[$i] = proc_open([...$me, "worker", '{"report": true, "concurrency": 2, "threads": 1}'], [["pipe", "r"], ["pipe", "w"], 2, $s], ref $io[$i]); fgets($io[$i][1]); }
$all = []; for ($i = 0; $i < 6; $i++) { $all[] = runco ask($at, "/slow"); sleep(0.02); } foreach ($all as $x) $x.wait(); foreach ($io as $x) fclose($x[0]);
$n = []; foreach ($io as $i : $x) { $n[] = substr_count(stream_get_contents($x[1]), "event=start"); proc_close($p[$i]); } putenv("LISTEN_FDS"); echo array_sum($n), max($n) < 5 ? " pages, shared" : " pages, nearly all to one", "\n";

echo "-- who says nothing, and who does not read\n";
$t = runco http_serve($s, fn($r) { echo str_repeat("x", 20000000); }, ["timeout": 0.3, "threads": 1]);
$c = stream_socket_client($at); fwrite($c, "GET / HT"); $d = stream_socket_client($at); fwrite($d, str_repeat("GET / HTTP/1.1\r\nHost: h\r\n\r\n", 10)); $t0 = clock(); echo json_encode(stream_get_contents($c)); $x = clock() - $t0; echo $x > 0.2 && $x < 1 ? " in time\n" : " $x\n";
sleep(0.5); echo strlen(stream_get_contents($d)) < 200000000 ? "cut\n" : "it got everything\n"; echo strlen(ask($at, "/")), "\n";
try { http_serve($s, fn($r) => 1); } catch (Error $e) { echo $e.message, "\n"; } fclose($s); $t.wait();
try { http_serve(fopen("php://memory", "r"), fn($r) => 1); } catch (TypeError $e) { echo $e.message, "\n"; }
echo ask($at, "/"), "\n";
$at = "unix://\\\\.\\pipe\\ph" ~ getmypid(); $s = stream_socket_server($at) ?: stream_socket_server($at = "unix://" ~ ($f = sys_get_temp_dir() ~ "/ph" ~ getmypid() ~ ".pipe")); $t = runco http_serve($s, fn($r) { sleep(0.01); echo "a pipe"; }); $all = []; for ($i = 0; $i < 20; $i++) $all[] = runco ask($at, "/"); $n = 0; foreach ($all as $x) if ($x.wait() === "a pipe") $n++; echo $n; fclose($s); $t.wait(); if (isset($f)) unlink($f); echo " over\n";
