// How many threads http_serve takes: more if the pages compute, one if they wait or if more threads do not help, and one again at the end
$s = stream_socket_server("127.0.0.1:0"); $at = stream_socket_get_name($s, false); $turn = channel();
$srv = runco http_serve($s, fn($r) {
    $work = fn() { $e = clock() + 0.002; while (clock() < $e) {} };
    if ($r.path === "/compute") $work(); else if ($r.path === "/wait") sleep(0.02);
    else { while (true) { try { $turn.send(1, 0); break; } catch (TimeoutError $e) {} } $work(); $turn.recv(); }
    echo "x";
}, ["every": 0.1, "threads": 2]);
fn ask($at, $path, $for) { $e = clock() + $for; $c = null; while (clock() < $e) { $c ??= stream_socket_client($at); fwrite($c, "GET $path HTTP/1.1\r\nHost: x\r\n\r\n"); $h = ""; while (($l = fgets($c)) !== false && trim($l) !== "") $h ~= $l; if ($h !== "") fread($c, 1); if ($h === "" || str_contains($h, "Connection: close")) $c = null; } }
foreach (["/compute", "/wait", "/turn"] as $path) for ($try = 0; $try < 4; $try++) { // it depends on what else the computer does
    $all = []; for ($i = 0; $i < 6; $i++) $all[] = runco runth ask($at, $path, 1.6);
    $two = 0; for ($i = 0; $i < 140; $i++) { sleep(0.01); if (_http_load($s)[0] === 2) $two++; } foreach ($all as $t) $t.wait();
    for ($i = 0; $i < 300 && _http_load($s)[0] > 1; $i++) sleep(0.01); // a trial that something else disturbed is not made again while there is work
    if ($try < 3 && ($path === "/compute" ? $two <= 50 : $two >= 90)) continue;
    echo $path, " ", $path === "/compute" ? $two > 50 ? "two threads" : "one thread, $two" : ($two < 100 ? "one thread" : "two threads, $two"), "\n";
    echo _http_load($s)[0], "\n"; break;
}
$f = fopen("php://memory", "r"); try { http_serve("127.0.0.1:0", fn($r) => $f, ["threads": 2]); } catch (TypeError $e) { echo $e.message, "\n"; }
fclose($s); $srv.wait(); echo "over\n";
foreach ([["min_threads": 3], ["min_threads": 2, "threads": 3], ["min_threads": 2, "threads": 1]] as $o) { // at least so many from the start, also if nobody asks
    $s = stream_socket_server("127.0.0.1:0"); $srv = runco http_serve($s, fn($r) { echo "x"; }, [...$o, "every": 0.02]);
    for ($i = 0; $i < 300 && _http_load($s)[0] < $o.min_threads; $i++) sleep(0.01);
    ask(stream_socket_get_name($s, false), "/", 0.2); echo _http_load($s)[0], " threads\n"; fclose($s); $srv.wait();
}
$f = fopen("php://memory", "r"); try { http_serve("127.0.0.1:0", fn($r) => $f, ["min_threads": 2]); } catch (TypeError $e) { echo $e.message, "\n"; }
