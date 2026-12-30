// processes and sockets: the functions of PHP, and nobody waits for nobody
fn show($x) { echo json_encode($x, 1024 + 256 + 64), "\n"; }
fn why() { $e = error_get_last(); error_clear_last(); return $e ? $e["message"] : null; }
show([exec("echo one&& echo two"), exec("echo one&& echo two&& exit 3", ref $lines, ref $code), $lines, $code, trim(shell_exec("echo hello")), shell_exec("exit 1")]);
ob_start(); $s = system("echo from the system", ref $code); $t = ob_get_clean(); ob_start(); passthru("echo passed"); show([$s, trim($t), $code, trim(ob_get_clean())]);
$p = proc_open("sort", [["pipe", "r"], ["pipe", "w"], 2], ref $pipes); fwrite($pipes[0], "pear\napple\nfig\n"); fclose($pipes[0]);
show([array_map(fn($x) => trim($x), explode("\n", trim(stream_get_contents($pipes[1])))), proc_get_status($p)["command"], proc_close($p)]);

$server = stream_socket_server("tcp://127.0.0.1:0"); $at = stream_socket_get_name($server, false); show(is_resource($server));
fn serve($server) { while ($c = stream_socket_accept($server, 1)) runco talk($c); echo "closed: ", why(), "\n"; }
fn talk($c) { while (($l = fgets($c)) !== false) fwrite($c, strtoupper($l)); fwrite($c, "bye\n"); fclose($c); }
fn ask($at, $name, $wait) { $c = stream_socket_client("tcp://$at"); $r = []; for ($i = 0; $i < 3; $i++) { fwrite($c, "$name $i\n"); $r[] = trim(fgets($c)); sleep($wait); } stream_socket_shutdown($c, STREAM_SHUT_WR); $r[] = trim(fgets($c)); $r[] = fgets($c); $r[] = feof($c); return $r; }
$s = runco serve($server); $a = runco ask($at, "ann", 0.05); $b = runco ask($at, "bob", 0.02); show([$a.wait(), $b.wait()]);
fn big($at) { $c = stream_socket_client("tcp://$at", ref $no, ref $why); $t = str_repeat(str_repeat("x", 1023) ~ "\n", 4000); $w = runco fwrite($c, $t); $n = 0; while ($n < strlen($t)) $n += strlen(fread($c, 100000)); return [$w.wait(), $n]; }
show(big($at)); $s.wait(); fclose($server);
show([stream_socket_client("tcp://$at", ref $no, ref $why, 5), $no > 0, $why, why() === "stream_socket_client(): Unable to connect to tcp://$at (Connection refused)"]);
show([stream_socket_client("nothing", ref $no, ref $why), $why, stream_socket_client("tcp://no.such.name.invalid:80", ref $no, ref $why), $why, gethostbyname("127.0.0.1"), gethostbyname("no.such.name.invalid"), in_array("127.0.0.1", gethostbynamel("localhost") ?: [])]);
$h = fsockopen("127.0.0.1", 1, ref $no, ref $why, 5); show([$h, $why]);

// a stream that is closed, or that does not answer
$server = stream_socket_server("tcp://127.0.0.1:0"); $at = stream_socket_get_name($server, false); $c = stream_socket_client("tcp://$at"); $r = runco fgets($c); sleep(0.02); fclose($c); show($r.wait());
$c = stream_socket_client("tcp://$at"); stream_set_timeout($c, 0, 50000); try { fgets($c); } catch (Error $e) { echo $e.type, ": ", $e.message, "\n"; }
$r = runco fgets($c); sleep(0.01); try { fgets($c); } catch (Error $e) { echo $e.type, ": ", $e.message, "\n"; } try { $r.wait(); } catch (Error $e) { echo $e.type, "\n"; }

// files read by many at the same time
$f = sys_get_temp_dir() ~ "/ph_many" ~ getmypid() ~ "_"; $all = []; for ($i = 0; $i < 20; $i++) $all[] = runco file_put_contents("$f$i", str_repeat("$i ", 50000)); $n = 0; foreach ($all as $t) $n += $t.wait(); show($n);
$all = []; for ($i = 0; $i < 20; $i++) $all[] = runco file_get_contents("$f$i"); $n = 0; foreach ($all as $i: $t) $n += $t.wait() === str_repeat("$i ", 50000); show($n); for ($i = 0; $i < 20; $i++) unlink("$f$i");
fn count_lines($f) { $h = fopen($f, "r"); $n = 0; while (fgets($h) !== false) $n++; return $n; }
foreach ([false, null, "0"] as $x) try { fgets($x); } catch (TypeError $e) { show($e.message); } // not STDIN
file_put_contents($f, str_repeat("a line\n", 10000)); $a = runco count_lines($f); $b = runco count_lines($f); show([$a.wait(), $b.wait()]); unlink($f);
