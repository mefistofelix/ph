$s = stream_socket_server("127.0.0.1:0");
$at = stream_socket_get_name($s, false);
$w = []; for ($i = 0; $i < 4; $i++) $w[] = runco runth http_serve($s, fn($r) { if ($r.path === "/slow") sleep(0.3); echo "page ", $r.path; });
$ok = 0; $all = []; for ($i = 0; $i < 200; $i++) $all[] = runco file_get_contents("http://$at/p$i");
foreach ($all as $i : $t) if ($t.wait() === "page /p$i") $ok++;
echo $ok, " pages\n";
$slow = runco file_get_contents("http://$at/slow");
$c = stream_socket_client($at); fwrite($c, "GET /keep HTTP/1.1\r\nHost: x\r\n\r\n"); echo strlen(fread($c, 4096)) > 50 ? "kept open\n" : "no answer\n";
sleep(0.1); $t0 = clock(); echo is_resource($s) ? "open" : "closed", "\n"; fclose($s); echo is_resource($s) ? "open" : "closed", "\n";
echo $slow.wait(), "\n"; foreach ($w as $t) $t.wait(); echo clock() - $t0 < 1 ? "all over\n" : "late\n";
echo json_encode(fread($c, 10)), feof($c) ? " end" : "", "\n";
echo stream_socket_client($at, ref $e, ref $m, 1) ? "still listening\n" : "nobody listens\n";
try { runth fn() => fread($c, 1); } catch (TypeError $e) { echo $e.message, "\n"; }
$s = stream_socket_server("127.0.0.1:0"); echo json_encode(stream_socket_accept($s, 0)), json_encode(stream_socket_accept($s, 0.02)), "\n";
