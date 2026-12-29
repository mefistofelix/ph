// Every operator on every pair of numbers, at the limits of both types.
$min = -9223372036854775807 - 1
$inf = 1e999
$all = [0, 1, -1, 2, -2, 3, 7, 10, 4294967295, 4294967296, 3037000500, 9007199254740993, 9223372036854775807, $min, 0.0, -0.0, 0.5, 1.5, -2.5, 2.0, 1e10, 1e300, 5e-324, $inf, $inf - $inf]
fn try_div($a, $b) { try { return $a / $b } catch (DivisionByZeroError $e) { return "div0" } }
foreach ($all as $a) {
    foreach ($all as $b) echo $a + $b, " ", $a - $b, " ", $a * $b, " ", try_div($a, $b), " ", $a ** $b, "; "
    echo type($a / 2), type($a / 1), type($a * 1.0), type($a ** 2), " ", $a / 2, " ", $a / 0.5, " ", $a + 0.5, " ", 1 / 3 * $a, " ", $a ** 2, " ", $a ** 0.5, "\n"
}
foreach (["8", "2.5", null, true] as $x) echo $x / 2, " ", $x * 1.5, " ", $x ** 2, " ", 3 - $x, "\n"
foreach ([fn() => "a" / 2, fn() => [] * 1.5, fn() => 5 / "0", fn() => 1.5 / 0, fn() => 0 / -0.0, fn() => "x" ** 2] as $f) try { echo $f(), "\n" } catch (Error $e) { echo $e["type"], ": ", $e["message"], "\n" }
$i = 7; $i /= 2; echo $i, " "; $i *= 2; echo $i, " ", type($i), " "; $i **= 2; echo $i, " "; $i -= 1; echo $i / 8, " "; $z["n"]["x"] += 1.5; $z["n"]["x"] /= 3; echo json_encode($z), "\n"
// ~/ rounds toward zero and gives an int; / always gives a float
fn idiv($a, $b) { try { return $a ~/ $b } catch (Error $e) { return $e["type"] } }
foreach ([7, -7, 0, 1, 9223372036854775807, -9223372036854775807 - 1, 4294967296, "9", 7.9, null, "x", 1e300] as $x) { foreach ([2, -2, 1, -1, 0, 4294967297, 2.9, "3"] as $y) echo idiv($x, $y), " "; echo "\n" }
$i = 100; $i ~/= 7; echo $i, type($i), 2 + 9 ~/ 3 * 2, type(6 / 2), json_encode(6 / 2), type(8 / 2 * 2), 6 / 2 === 3 ? "y" : "n", 6 / 2 == 3 ? "y" : "n", "\n"
fn digits($n) { $s = 0; for ($i = 0; $i < $n; $i++) { $k = $i * 7919; while ($k) { $s += $k % 10; $k ~/= 10 } } return $s }
fn round_trip($n, $d) { $bad = 0; for ($i = -$n; $i < $n; $i++) if ($i ~/ $d * $d + $i % $d !== $i) $bad++; return $bad }
fn lowest($n, $d) { $x = -9223372036854775807 - 1; $r = 0; for ($i = 0; $i < $n; $i++) { $r = $x ~/ $d; if ($i == 200) $d = -1 } return $r }
fn by_zero($n) { $i = 0; $s = 0; try { for (; $i < $n; $i++) $s += 1000 ~/ (300 - $i) } catch (DivisionByZeroError $e) { return [$i, $s, $e["message"]] } return $s }
fn halves($n) { $s = 0; for ($i = 0; $i < $n; $i++) $s += $i / 4 + $i / 2; return [$s, type($s)] }
echo json_encode([digits(2000), round_trip(500, 7), round_trip(500, -3), lowest(400, 3), by_zero(400), halves(300)]), "\n"
