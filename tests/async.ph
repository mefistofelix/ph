fn work($name, $s) { sleep($s); echo $name, " "; return $name ~ "!"; }
$a = runco work("a", 0.3);
$b = runco work("b", 0.01);
echo "main ";
echo $a.wait(), " ", $b.wait(), "\n";
$globals.user = "Ada";
fn who($tag) { echo $tag, ":", $globals.user ?? "none", " "; sleep(0.01); echo $tag, ":", $globals.user ?? "none", " "; $globals.user = "from " ~ $tag; }
$t = runco who("shared"); $t.wait(); echo $globals.user, "\n";
$t = runco who("copy") with $globals; $t.wait(); echo $globals.user, "\n";
$t = runco who("own") with ["user": "Bob"]; $t.wait(); echo $globals.user, "\n";
$t = runco who("empty") with []; $t.wait(); echo $globals.user, "\n";
$x = suspend(fn($done) => $done(5)); echo $x, "\n";
$x = suspend(fn($done) { runco fn() { sleep(0.01); $done("later"); }; }); echo $x, "\n";
$t = runco fn() { sleep(0.01); throw error("Boom", "inside"); };
try { $t.wait(); } catch (Boom $e) { echo $e.type, " ", $e.message, " ", $e.line, "\n"; }
try { runco fn() { sleep(0.01); throw error("Lost", "nobody waits"); }; sleep(1); echo "no\n"; } catch (Lost $e) { echo $e.message, " ", $e.line, "\n"; }
$t = runco fn() { try { sleep(5); } catch (Error $e) { echo "never\n"; } };
$t.cancel(); try { $t.wait(); } catch (Error $e) { echo $e.message, "\n"; }
$t = runco fn() { try { sleep(5); } catch (Cancelled $e) { echo "cleaning "; } return 7; };
$t.cancel(); echo $t.wait(), "\n";
$t = runco fn() { sleep(0.3); return 8; };
try { $t.wait(0.01); } catch (TimeoutError $e) { echo $e.type, " ", $e.line, "\n"; }
echo $t.wait(), " ", $t(), "\n";
try { suspend(fn($done) => 1); } catch (Error $e) { echo $e.message, " ", $e.line, "\n"; }
ob_start(); echo "in "; $t = runco fn() { echo "child "; ob_start(); echo "mine"; $m = ob_get_clean(); sleep(0.01); echo "[", $m, "] "; }; echo "main "; $t.wait(); $s = ob_get_clean(); echo "<", $s, ">\n";

// Loops that were compiled, and stop in the middle
fn sum($n, $every) { $s = 0; $a = []; for ($i = 0; $i < $n; $i++) { $s += $i % 7; $a[] = $i; if ($i % $every == 0) sleep(0); $s += count($a) % 3; } return $s + count($a); }
$all = []; for ($i = 1; $i <= 20; $i++) $all[] = runco sum(3000, $i * 37);
$s = 0; foreach ($all as $t) $s += $t.wait(); echo $s, "\n";
// A stack that grows, and is left in the middle
fn deep($n) { if ($n == 0) { sleep(0.001); return 0; } $x = deep($n - 1); return $x + 1; }
$a = runco deep(5000); $b = runco deep(3000); echo $a.wait(), " ", $b.wait(), " ", deep(20000), "\n";
// Many
$n = 0; $all = []; for ($i = 0; $i < 5000; $i++) $all[] = runco fn() { sleep(0.001); return $i; };
foreach ($all as $t) $n += $t.wait(); echo $n, "\n"; $all = [];
// Children end before who made them; one that fails takes the others with it
$t = runco fn() { runco fn() { sleep(0.01); echo "child "; }; echo "body "; return 1; }; echo $t.wait(), "\n";
$t = runco fn() { runco fn() { try { sleep(9); } catch (Cancelled $e) { echo "stopped "; } }; runco fn() { sleep(0.005); throw error("Bad", "one failed"); }; sleep(9); };
try { $t.wait(); } catch (Bad $e) { echo $e.message, "\n"; }
$t = runco fn() { runco fn() { sleep(0.001); throw error("Bad", "after the body"); }; return 1; };
try { echo $t.wait(); } catch (Bad $e) { echo $e.message, "\n"; }
// Several wait for the same one
$t = runco fn() { sleep(0.002); return "same"; };
$w = []; for ($i = 0; $i < 3; $i++) $w[] = runco fn() => $t.wait() ~ $i; foreach ($w as $x) echo $x.wait(), " "; echo "\n";
// In methods, with arguments of all kinds
fn Array.later($x) { sleep(0.001); return $this.n + $x; }
$o = ["n": 4]; $t = runco $o.later(3); $u = runco $o.later(4) with $globals; echo $t.wait() + $u.wait(), "\n";
// Often enough to be compiled: the function of a coroutine, who makes it, who waits
fn same($i) { return $i; }
$s = 0; for ($i = 0; $i < 3000; $i++) { $h = runco same($i); $s += $h.wait(); $s += suspend(fn($done) => $done($i)); } echo $s, "\n";
$t = runco fn() { for ($i = 0; $i < 3000; $i++) sleep(0); return $i; }; for ($i = 0; $i < 2000; $i++) sleep(0); echo $i, " ", $t.wait(), "\n";
$t = runco fn() { while (true) sleep(0); }; for ($i = 0; $i < 3; $i++) sleep(0); $t.cancel(); try { $t.wait(); } catch (Error $e) { echo $e.message, "\n"; }
// Called twice, or too late: ignored
$keep = null; echo suspend(fn($done) { $done("first"); $done("second"); $keep = $done; }), "\n";
$late = []; $x = suspend(fn($done) { runco fn() { sleep(0.001); $done(1); sleep(0.001); $done(2); }; }); sleep(0.01); echo $x, "\n";
// Something that wants to be called now and then
$calls = [0]; $globals.seen = 0;
loop.add(["step": fn() { $globals.seen++; return $globals.seen < 5 ? 0.001 : null; }]);
while ($globals.seen < 5) sleep(0.001); echo "called ", $globals.seen >= 5 ? "enough" : $globals.seen, "\n";
foreach ([fn() => loop.add(5), fn() => loop.add(["step": 3]), fn() { $t = runco same(1) with 5; }, fn() => sleep("x"), fn() { $g = fn() => 1; $g.wait(); }] as $f) try { $f(); } catch (Error $e) { echo $e.type, ": ", $e.message, "\n"; }
// the last one to end has globals of its own, and what is called from outside has those of the program
loop.add(["step": fn() { if ($globals.left) { $globals.left = false; echo "step ", $globals.name, "\n" } return -1 }])
$globals.name = "program"
runco detached fn() { sleep(0.3); echo "last ", $globals.name, "\n"; } with ["name": "own"]
$globals.left = true
