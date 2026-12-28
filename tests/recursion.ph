// Functions that call themselves, in registers: whatever leaves halfway must find the stack as the normal version left it.
fn fib($n) { return $n < 2 ? $n : fib($n - 1) + fib($n - 2) }
fn tak($x, $y, $z) { if ($y >= $x) return $z; return tak(tak($x - 1, $y, $z), tak($y - 1, $z, $x), tak($z - 1, $x, $y)) }
fn ack($m, $n) { if ($m == 0) return $n + 1; if ($n == 0) return ack($m - 1, 1); return ack($m - 1, ack($m, $n - 1)) }
fn fact($n) { return $n < 2 ? 1 : $n * fact($n - 1) } // becomes a float at 21
fn sum($n) { if ($n == 0) return 0; return $n + sum($n - 1) }
fn deep($n, $at) { if ($n == $at) throw new_error($n); if ($n == 0) return 0; return 1 + deep($n - 1, $at) }
fn new_error($n) => ["type" => "Error", "message" => "at " ~ $n]
fn say($n) { if ($n == 3) echo "[three]"; if ($n <= 0) return 0; return say($n - 1) + say($n - 3) + 1 }
fn turns($n) { if ($n == 0) return 1; if ($n == 5) return 0.5; return turns($n - 1) * 2 } // int or float
fn tree($d) { $s = 1; for ($i = 0; $i < 3; $i++) if ($d > 0) $s += tree($d - 1); return $s }
fn typed($n: Int, $x: Float): Float { if ($n <= 0) return $x; return typed($n - 1, $x + 1) + typed($n - 2, $x / 2) }
fn half($x) => $x ~/ 2
fn helped($n) { if ($n < 2) return $n; return helped(half($n)) + helped($n - 2) }
fn even($n) { if ($n == 0) return true; return odd($n - 1) }
fn odd($n) { if ($n == 0) return false; return even($n - 1) }
fn flag($n) { if ($n == 0) return true; return !flag($n - 1) ? true : false }
fn locals($n) { $a = $n * 2; if ($n > 0) { $b = locals($n - 1); $a = $a + $b % 1000 } $c = $n > 1 ? locals($n - 2) : 7; return $a + $c }
fn many($a, $b, $c, $d, $e, $f, $g) { if ($a <= 0) return $b + $c * $d - $e + $f * $g; return many($a - 1, $c, $b, $e, $d, $g, $f) + many($a - 2, $g, $f, $e, $d, $c, $b) }
fn divide($n) { if ($n == -1) return 0; return 100 % $n + divide($n - 1) }

for ($round = 0; $round < 3; $round++) {
    echo fib(20), " ", fib(20.0), " ", tak(12, 8, 4), " ", ack(2, 40), "\n"
    echo fact(20), " ", fact(25), " ", sum(100), " ", sum(50000), "\n"
    echo turns(4), " ", turns(8), " ", tree(6), " ", typed(12, 1), " ", helped(60), "\n"
    echo even(1000) ? "even" : "odd", " ", flag(100) ? "yes" : "no", " ", locals(18), " ", many(12, 1, 2, 3, 4, 5, 6), "\n"
    for ($i = 0; $i < 60; $i++) $said = say(1)
    echo say(6), "\n"
    try { echo deep(5000, 200), "\n" } catch (Error $e) { echo $e.message, "\n" }
    for ($i = 0; $i < 60; $i++) { $last = "none"; try { deep(20, 10) } catch (Error $e) { $last = $e.message } }
    echo $last, " ", deep(20, -1), "\n"
    try { echo divide(30), "\n" } catch (Error $e) { echo $e.type, ": ", $e.message, "\n" }
}
for ($i = 0; $i < 60; $i++) $z = no_end_not($i)
fn no_end_not($n) { if ($n > 100) return 0; return no_end_not($n + 1) + 1 }
echo $z, "\n"
