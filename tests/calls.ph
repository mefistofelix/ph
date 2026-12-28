// Calls outside the common case: captures, extra and optional arguments, a stack that grows while entering.
fn chain($g) { return fn() => $g() + 1 }
$f = fn() => 0
for ($i = 0; $i < 60000; $i++) $f = chain($f)
echo $f(), "\n"
fn wide($n, $s, $o = "o") { $x = [$n]; $y = $s ~ $n; if ($n == 0) return $y ~ $o; return wide($n - 1, $s, $o ~ "") }
echo wide(30000, "s"), " ", wide(30000, "s", "p", "extra", [1, 2]), "\n"
fn deep($n) { $keep = "k" ~ $n; if ($n == 0) throw error("Deep", "bottom"); $r = deep($n - 1); return $keep ~ $r }
try { deep(50000) } catch (Deep $e) { echo $e["message"], "\n" }
fn forever($n) { return 1 + forever($n + 1) }
try { forever(0) } catch (Error $e) { echo $e["message"], "\n" }
$add = fn($a, $b = 2) { return $a + $b + $i }
$i = 5
echo $add(1), " ", $add(1, 1), " ", $add(1, 1, "ignored" ~ $i), "\n"
fn early($a) { foreach ($a as $k => $v) { $t = "x" ~ $v; if ($v == 2) return $t ~ $k } return null }
echo early(["p" => 1, "q" => 2]), " ", early([]) ?? "none", "\n"
try { $n = 5; $n(1) } catch (Error $e) { echo $e["message"], "\n" }
echo -9223372036854775807 - 1, " ", 0, " ", -10, " ", strlen("a" ~ 1234567890123456789), "\n"
for ($i = 0; $i < 40; $i++) { $s ~= "x"; $t = $s ~ "yz"; $h[$s] = strlen($t); $h[$t] = $i }
echo count($h), " ", $h["xxxxxxxxxxxxxxxxx"], " ", $h[$s], " ", $h["xyz"], " ", $h[$s ~ "yz"], "\n"
