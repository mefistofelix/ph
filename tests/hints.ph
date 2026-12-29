// Declared base types convert what they get by the rules of the fields of a layout, or refuse it.
memdef P { double x; int y; }
fn f($x: Int, $y: Float = 1): Float { return $x + $y }
$a: Int = 3; $a = "12"; echo json_encode($a); $a += 1.75; echo json_encode($a); $a /= 2; echo json_encode($a); $a++; echo json_encode($a), "\n"
echo json_encode([f(2, 3), f("2.9", "3"), f(true), f(null)]), "\n"
fn str($s: Str): Str => $s ~ "!"
fn yes($b: Bool): Bool => $b
fn list($l: Array): Array => $l
fn none($x: Int): Int { if ($x) return "7" }
$p: P = [1, 2]
echo json_encode([str(12), str(1.5), str(true), yes("0"), yes([1]), yes(2), none(1), none(0), list([1]), list($p), Int("42"), Float(7), Str(8), Bool("")]), "\n"
foreach ([fn() => f("abc"), fn() => f([1]), fn() => f(1e30), fn() => str([1]), fn() => list(5), fn() => Int("x")] as $g)
    try { echo json_encode($g()), "\n" } catch (Error $e) { echo $e.type, ": ", $e.message, "\n" }
try { $a = "no" } catch (Error $e) { echo $e.message, " ", $a, "\n" }
fn swap(ref $x: Int, $y) { $x = $y; return $x }
$z = "5"; echo swap(ref $z, 6.7), json_encode($z), "\n"
$k: Str = ""; $v: Float = 0; foreach ([1: 2, 3: 4] as $k: $v) echo json_encode([$k, $v]); echo "\n"
// in loops
fn half($x: Float): Float => $x / 2
fn whole($x: Int): Int => $x / 2
fn sums($n: Int): Float {
    $s: Float = 0; $i: Int = 0; $c: Int = 0; $q = 0
    for (; $i < $n; $i++) { $s += half($i); $c = $s; $c = $c / 3; $s = $c + whole($i); $q += whole(7.9) + half(3); $s = $s - $q }
    return $s + $c
}
echo json_encode(sums(1000)), json_encode(sums("500")), "\n"
fn big($n) { $x: Int = 3; for ($i = 0; $i < $n; $i++) { try { $x = $x * 1.5 } catch (Error $e) { return [$e.message, $i, $x] } } return $x }
echo json_encode(big(40)), json_encode(big(400)), "\n"
fn mix($n) { $s = 0; $t: Float = 0; for ($i = 0; $i < $n; $i++) { $v = $i % 7 ? $i : "$i.5"; $t = $v; $s += $t } return $s }
echo json_encode(mix(700)), "\n"
// the same loop for several layouts and types in turn, and one that compares with a literal string
memdef Q { int32_t y; float x; }
fn is($a, $b) => $a == $b
fn sum($l, $n) { $s = 0; for ($i = 0; $i < $n; $i++) $s += $l[$i % 3].x * 2; return $s }
fn words($n: Int): Int { $w = ["a", "b", "c"]; $s: Str = "b"; $c: Int = 0; $i: Int = 0; for (; $i < $n; $i++) { if (is($s, "b")) $c++; $s = $w[$i % 3] } return $c }
fn fields($n: Int): Float { $l: P[10]; $t: Float = 0; $i: Int = 0; for (; $i < $n; $i++) { $l[$i % 10].x = $i; $l[$i % 10].y = $i * 1.5; $t += $l[$i % 7].x + $l[$i % 7].y } return $t }
$ps: P[3]; $qs: Q[3]; for ($i = 0; $i < 3; $i++) { $ps[$i].x = $i + 0.5; $qs[$i].x = $i; $rs[] = ["x": $i]; $ts[] = ["z": 0, "x": $i * 1.5] }
for ($r = 0; $r < 60; $r++) foreach ([$ps, $qs, $rs, $ts, [["x": "1"], ["x": 2], ["x": 3.5]]] as $k: $l) $sums[$k] += sum($l, 200)
echo json_encode($sums), " ", words(1000), " ", fields(1000), "\n"
fn nested($n: Int) { $s: Float = 0; for ($i = 0; $i < $n; $i++) { if ($i % 3) { $x: Int = $i * 1.0; $s += $x } $k: Int = $i; unset($k); $s += $k + 0.5 } return [$s, $k] } // without a value it is 0
echo json_encode(nested(500)), "\n"
