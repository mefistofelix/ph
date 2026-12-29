// Unix sockets, the same on every system: between coroutines, with a server in several threads, given to other processes
if (isset($argv[1])) { $s = fopen("php://fd/3", "r+"); echo "ready\n"; $c = stream_socket_accept($s); fwrite($c, "child got " ~ fgets($c)); exit(0); }
$f = str_replace("\\", "/", sys_get_temp_dir()) ~ "/ph" ~ getmypid() ~ ".sock"; $at = "unix://$f"; $s = stream_socket_server($at, ref $e, ref $m); if (!$s) { echo $m, "\n"; exit(1); }
echo json_encode(stream_socket_get_name($s, false) === $f), stream_get_meta_data($s).stream_type, json_encode([file_exists($f), is_file($f), filetype($f)]), "\n";
$c = stream_socket_client($at); $d = stream_socket_accept($s, 1, ref $peer);
echo json_encode($peer), json_encode(stream_socket_get_name($c, true) === $f), stream_get_meta_data($c).stream_type, "\n";
fwrite($c, "hello\n"); echo fgets($d); $w = runco fn() { fwrite($d, str_repeat("x", 3000000)); fclose($d); }; echo strlen(stream_get_contents($c)), "\n"; $w.wait();
echo json_encode(stream_socket_accept($s, 0.02)), "\n";
$me = str_starts_with(basename(PHP_BINARY), "ph") ? [PHP_BINARY, $argv[0]] : [PHP_BINARY];
$p = proc_open([...$me, "child"], [["pipe", "r"], ["pipe", "w"], 2, $s], ref $io); echo fgets($io[1]); $c = stream_socket_client($at); fwrite($c, "a line\n"); echo fgets($c), proc_close($p), "\n";
$w = []; for ($i = 0; $i < 3; $i++) $w[] = runco runth http_serve($s, fn($r) { echo $r.path, " ", json_encode($r.ip); });
$all = []; for ($i = 0; $i < 60; $i++) $all[] = runco fn() { $c = stream_socket_client($at); fwrite($c, "GET /p$i HTTP/1.0\r\n\r\n"); return str_ends_with(stream_get_contents($c), "/p$i \"\"") ? 1 : 0; };
$n = 0; foreach ($all as $t) $n += $t.wait(); echo $n, " pages\n"; fclose($s); foreach ($w as $t) $t.wait();
$h = curl_init("http://localhost/x"); curl_setopt($h, CURLOPT_UNIX_SOCKET_PATH, $f); echo json_encode(curl_exec($h)), "\n";
echo json_encode([file_exists($f), stream_socket_server($at, ref $e, ref $m), unlink($f), file_exists($f), stream_socket_client($at, ref $e, ref $m)]), "\n";
echo json_encode([stream_socket_server("unix://" ~ str_repeat("a", 200), ref $e, ref $m), $m]), "\n";
