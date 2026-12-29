// functions of ph on other threads, channels and lock
fn fib($n) => $n < 2 ? $n : fib($n - 1) + fib($n - 2);
fn add($a, $b) { $a[] = $b; return $a; }
echo runth fib(20), "\n";
$l = [1, 2, ["x": "y"]]; $m = runth add($l, "four"); echo json_encode($l), json_encode($m), "\n"; $l[] = 5; $m[2].x = "z"; echo json_encode($l), json_encode($m), "\n";
$t0 = clock(); $all = []; for ($i = 0; $i < 4; $i++) $all[] = runco runth fib(32); $sum = 0; foreach ($all as $t) $sum += $t.wait(); echo $sum, "\n"; $four = clock() - $t0;
echo runth fn() { $a = runco fn() { sleep(0.02); return 1; }; $b = runco fn() { sleep(0.01); return 2; }; return $a.wait() + $b.wait(); }, "\n";
$globals.x = 1; echo json_encode(runth fn() => $globals), json_encode(runth fn() { $globals.x++; return $globals; } with $globals), $globals.x, "\n";
try { runth fn() { throw error("Bad", "from there"); } } catch (Bad $e) { echo $e.message, " ", $e.line, "\n"; }
try { runth fib(PDO("sqlite::memory:")); } catch (TypeError $e) { echo $e.message, "\n"; }
try { echo runth fn() => PDO("sqlite::memory:"); } catch (TypeError $e) { echo $e.message, "\n"; }
echo runth strtoupper("native"), " ", runth str_repeat("ab", 3), "\n";
$t = runco runth fn() { try { sleep(5); } finally { echo "stopped\n"; } }; sleep(0.05); $t0 = clock(); $t.cancel(); try { $t.wait(); } catch (Error $e) { echo $e.message, " ", clock() - $t0 < 1 ? "soon" : "late", "\n"; }
$c = channel(2);
$p = runco fn() { for ($i = 0; $i < 5; $i++) { $c.send($i); echo "sent $i\n"; } $c.close(); };
while (($v = $c.recv()) !== null) echo "got $v\n";
$p.wait();
try { $c.send(1); } catch (Error $e) { echo $e.message, "\n"; }
$jobs = channel(4); $out = channel(4);
$w = []; for ($k = 0; $k < 4; $k++) $w[] = runco runth fn() { $n = 0; while (($v = $jobs.recv()) !== null) { $out.send($v * $v); $n++; } return $n; };
$feed = runco fn() { for ($i = 1; $i <= 2000; $i++) $jobs.send($i); $jobs.close(); };
$sum = 0; for ($i = 0; $i < 2000; $i++) $sum += $out.recv();
$n = 0; foreach ($w as $t) $n += $t.wait(); echo $sum, " ", $n, "\n";
$m = channel(); $box = channel(); $box.send(0);
$w = []; for ($k = 0; $k < 4; $k++) $w[] = runco runth fn() { for ($i = 0; $i < 500; $i++) lock ($m) { $box.send($box.recv() + 1); } };
foreach ($w as $t) $t.wait(); echo $box.recv(), " ", $m.count(), "\n";
try { lock ($m) { throw error("Bad", "inside"); } } catch (Bad $e) { echo $e.message, " ", $m.count(), "\n"; }
try { $m.recv(0.02); } catch (Error $e) { echo $e.message, "\n"; }
$m.send("x"); echo $m.recv(), "\n";
$c = channel(); $c.send(["a": [1, 2]]); $r = runth fn() { $x = $c.recv(); $x.a[] = 3; return $x; }; echo json_encode($r), "\n";
$t = runco runth fn() => $c.recv(); sleep(0.02); $t.cancel(); try { $t.wait(); } catch (Error $e) { echo $e.message, "\n"; } $c.send(7); echo $c.recv(), "\n";
try { $d = channel(); $d.send(PDO("sqlite::memory:")); runth fn() => $d.recv(); } catch (TypeError $e) { echo $e.message, "\n"; }

$dead = channel(); try { $dead.recv(); } catch (Error $e) { echo $e.message, "\n"; }
