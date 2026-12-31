// C calls functions of ph, on the main thread or from its own; runth calls C on another thread
require "ffi.h" as C
$c = lib("build/ffi", C)
memdef Num { int v; }
$l: Num[5] = [[5], [3], [9], [1], [7]]
$c.sort(ref $l, 5, 4, fn($a, $b) => cget($a, "int") - cget($b, Num).v)
echo json_encode($l), "\n"
echo $c.apply(fn($a, $b, $c, $d, $e, $f, $g, $h, $i, $j, $k, $l) { echo json_encode([$a, $b, $c, $d, $e, $f, $g, $h, $i, $j, $k, $l]), "\n"; return $a + $b }, 2), "\n"
echo json_encode($c.turn(fn($p, $v, $c, $m) { echo json_encode([$p, $v, $c, $m]), "\n"; return [$p.y + $v.x, $p.x + $m.d] }, [1, 2])), json_encode($c.grow(fn($b, $n) { $b.v[1] = $n; return $b }, [[1, 2, 3, 4, 5]])), $c.halve(fn($x) => $x / 2, 3), " ", $c.apply(fn() => 1, 3), "\n"

// kept by C, in a layout. Null, an error and what does not fit are zero for C
$globals.seen = 0; $globals.log = []
$c.on_event(["event": fn($data, $e) { $e = cget($e, C.Event); $globals.seen += $e.kind; $globals.log[] = [$e.kind, cstr($e.name)] }, "ask": fn($x) => $x == 3 ? null : $x * 10])
echo $c.emit(1), " ", $c.emit(2), " ", $c.emit(3), " ", $globals.seen, json_encode($globals.log), "\n"
foreach ([fn() => $c.slow_ask(fn($x) { throw error("Bad", "asked " ~ $x) }, 1), fn() => $c.slow_ask(fn($x) => "word", 1), fn() => $c.slow_ask(fn($a, $b) => 1, 1), fn() => $c.any_way(fn() => 1),
          fn() => $c.move(fn() => 1, 1, 2), fn() => $c.absent(fn() => 1), fn() => cget(1, "nothing"), fn() => cput(1, 2)] as $f)
    try { echo $f(), "\n" } catch (Error $e) { echo $e.type, ": ", $e.message, "\n" }

// from a thread of C: the function runs here, in its turn. $done can be given as it is
$got = suspend(fn($done) => $c.later(5, 42, $done)); echo $got, "\n"
echo suspend(fn($done) => $c.say_later(5, "hello", fn($text) => $done($text ~ "!"))), "\n"
echo suspend(fn($done) => $c.survey(4, fn($i) { sleep(0.002); return $i * $i }, $done)), "\n"

// on another thread: only who calls waits
$globals.ticks = 0
$t = runco detached fn() { while (true) { sleep(0.005); $globals.ticks++ } }
$out = 0; $text = "        "
echo runth $c.slow(60, 21), " ", $globals.ticks > 0, " ", runth $c.slow_out(1, ref $out, ref $text), " ", $out, " ", $text, "\n"
$t0 = clock(); $all = [runco runth $c.slow(200, 1), runco runth $c.slow(200, 2), runco runth $c.slow(200, 3)]
echo json_encode([$all[0].wait(), $all[1].wait(), $all[2].wait()]), " ", clock() - $t0 < 0.55, "\n"
echo runth $c.slow_ask(fn($x) => $x + $globals.ticks * 0, 5), "\n"
$texts = []; for ($i = 0; $i < 500; $i++) $texts[] = runco runth $c.mine($i)
$right = 0; foreach ($texts as $i: $x) $right += $x.wait() == "text $i"; echo $right, " texts\n"
foreach ([fn() => runth $c.slow("x", 1), fn() => runth $c.slow_ask(fn($x) { throw error("Bad", "from a thread " ~ $x) }, 1), fn() { $f = fn() => 1; return runth $f() }] as $f)
    try { echo $f(), "\n" } catch (Error $e) { echo $e.type, ": ", $e.message, "\n" }
$slow = runco runth $c.slow(30, 1); sleep(0.005); $slow.cancel()
try { $slow.wait() } catch (Error $e) { echo $e.type, "\n" }

// a compiled loop: C changes what it looks at
$globals.n = 0; $globals.turns = [0, 0, 0]
$c.on_event(["event": fn($data, $e) { $globals.n++; $globals.turns[$globals.n % 3] += 1 }])
fn hot($c, $times) { $sum = 0; for ($i = 0; $i < $times; $i++) { $globals.turns[0] += 2; $globals.n += 1; $c.emit($i); $sum += $globals.n + $globals.turns[0] + $globals.turns[1] } return $sum }
echo hot($c, 3), " ", hot($c, 3000), " ", $globals.n, json_encode($globals.turns), "\n"

// the same, when it changes kinds, sizes and who shares
$globals.v = 0; $globals.list = [0]; $globals.o = ["a": 1, "b": 2]
$c.on_event(["ask": fn($x) { $globals.v = $x % 3 == 0 ? 1.5 : ($x % 3 == 1 ? 7 : "12"); return 0 }])
fn kinds($c, $times) { $sum = 0; for ($i = 0; $i < $times; $i++) { $globals.v = 1; $c.emit($i); $sum += $globals.v } return $sum }
echo kinds($c, 3000), "\n"
$c.on_event(["ask": fn($x) { $globals.list[] = $x; return 0 }])
fn grows($c, $times) { $sum = 0; for ($i = 0; $i < $times; $i++) { $globals.list[$i] = 2; $c.emit($i); $globals.list[] = 5; $sum += $globals.list[$i + 1] + count($globals.list) } return $sum }
echo grows($c, 3000), " ", count($globals.list), "\n"
$c.on_event(["ask": fn($x) { $globals.o = $x % 2 ? ["a": $x, "b": 1] : ["b": 3, "z": 1, "a": 2.5]; return 0 }])
fn shapes($c, $times) { $sum = 0; for ($i = 0; $i < $times; $i++) { $globals.o.b += 1; $c.emit($i); $sum += $globals.o.a + $globals.o.b; $globals.o.a = 1 } return $sum }
echo shapes($c, 3000), json_encode($globals.o), "\n"
$globals.held = [1, 2, 3]; $globals.copies = []
$c.on_event(["ask": fn($x) { $globals.copies[$x % 4] = $globals.held; return 0 }])
fn shares($c, $times) { $sum = 0; for ($i = 0; $i < $times; $i++) { $globals.held[0] += 1; $c.emit($i); $globals.held[0] += 1; $sum += $globals.copies[$i % 4][0] } return $sum }
echo shares($c, 3000), json_encode($globals.held), json_encode($globals.copies), "\n"

fn many_waits($c) { $sum = 0; for ($i = 0; $i < 3000; $i++) $sum += suspend(fn($done) => $c.slow_ask(fn($x) { $done($x); return 0 }, $i)); return $sum }
echo many_waits($c), "\n"
// each with globals of its own, as the requests of a server
fn request($c, $i) { $globals.i = $i; $a = $c.slow_ask(fn($x) => $x * $globals.i, 1); sleep(0); return $a + $c.slow_ask(fn($x) => $globals.i, 1) }
$sum = 0; for ($r = 0; $r < 40; $r++) { $all = []; for ($i = 0; $i < 50; $i++) $all[] = runco request($c, $i) with $globals; foreach ($all as $one) $sum += $one.wait() }
echo $sum, "\n"
$t.cancel()
try { for ($i = 0; $i < 2000; $i++) $c.slow_ask(fn($x) => $i, 1) } catch (Error $e) { echo $e.type, ": ", $e.message, "\n" }
