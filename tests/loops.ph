// Loops on numbers: the JIT runs them in registers and must give what the other forms give.
$max = 9223372036854775807; $inf = 1e308 * 10; $nan = $inf - $inf
fn counter($n) { $c = 0; for ($i = 0; $i < $n; $i++) $c += 2; return [$i, $c] }
fn overflow($x, $n) { for ($i = 0; $i < $n; $i++) $x += 1; return $x }
fn overmul($n) { $x = 3; for ($i = 0; $i < $n; $i++) $x = $x * 3; return $x }
fn lcg($n) { $x = 1; $s = 0; for ($i = 0; $i < $n; $i++) { $y = $x * 1103515245 + 12345; $x = $y % 2147483648; $s ^= $x } return [$s, $x] }
fn grow($n) { $x = 9007199254740993; $k = 0; for ($i = 0; $i < $n; $i++) { $k = $i * $x; $x = $x ^ $i } return [$k, $x] }
fn poly($a, $b, $n) { $r = $a; for ($i = 0; $i < $n; $i++) { $r = $r + $b; $r = $r - $a * 0.5; $r = $r * 1.0 } return $r }
fn nested($n) { $t = 0; for ($i = 0; $i < $n; $i++) for ($j = $i; $j < $n; $j++) { if ($j % 3 == 1) continue; if ($j > 90 && $i > 90) break; $t += $i * $j } return [$i, $j, $t] }
fn find($n) { for ($i = 2; $i * $i <= $n; $i++) if ($n % $i == 0) return $i; return $n }
fn both($n) { $i = 0; while ($i < $n) { $i++; if ($i == 777) return; } return $i }
fn div0($n) { $a = 7; $i = 0; try { while ($i < 1000) { $i++; $a = $i % ($n - $i) } } catch (Error $e) { return [$i, $a, $e["message"]] } return [$i, $a] }
fn fdiv0($n) { $a = 7.5; $x = 0.0; try { while ($x < 1000) { $x += 1; $a = $x / ($n - $x) } } catch (Error $e) { return [$x, $a, $e["message"]] } return [$x, $a] }
fn shift($n) { $a = 1; $i = 0; try { while ($i < 1000) { $i++; $a = $i << ($n - $i) } } catch (Error $e) { return [$i, $a, $e["message"]] } return [$i, $a] }
fn order($n) { $c = [0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0]; $a = 0; $b = 0; $d = 0; $e = 0; $f = 0; $g = 0; $h = 0; $k = 0
    for ($i = -$n; $i < $n; $i++) { if ($i < 3) $a++; if ($i <= 3) $b++; if ($i > 3) $d++; if ($i >= 3) $e++; if (!($i < 3)) $f++; if (!($i <= 3)) $g++; if (!($i > 3)) $h++; if (!($i >= 3)) $k++ }
    return [$a, $b, $d, $e, $f, $g, $h, $k] }
fn forder($x, $n) { $a = 0; $b = 0; $d = 0; $e = 0; $i = 0
    while ($i < $n) { $i++; if ($x < 3) $a += 1; if ($x <= 3) $a += 10; if ($x > 3) $b += 1; if ($x >= 3) $b += 10; if (!($x < 3)) $d += 1; if (!($x <= 3)) $d += 10; if (!($x > 3)) $e += 1; if (!($x >= 3)) $e += 10; if ($x == 3) $a += 100; if ($x != 3) $b += 100 }
    return [$a, $b, $d, $e] }
fn ident($x, $y, $n) { $a = 0; for ($i = 0; $i < $n; $i++) { if ($x === $y) $a++; if ($x !== $y) $a += 2; if ($x == $y) $a += 4 } return $a }
fn same($n) { $a = 5; $b = 9; for ($i = 0; $i < $n; $i++) { $a = $b - $a; $b = $a + $a; $a = $b * $a; $a = $a % 1000; $b = $b % 77; $a = 3 + $a; $b = $i % ($b * $b + 1) } return [$a, $b] }
fn fsame($n) { $a = 0.5; $b = 0.25; for ($i = 0; $i < $n; $i++) { $a = $b - $a; $b = $a + $a; $a = $b * $a; $a = $b / ($a + 3); $b = $i / ($b + 100.5); $a = 2 - $a } return [$a, $b] }
fn change($n) { $x = 0; for ($i = 0; $i < $n; $i++) { if ($i == 300) $x += 0.5; if ($i == 600) $x = 7; $x += 1 } return $x }
fn text($n) { $x = "10"; $s = "keep" ~ $n; for ($i = 0; $i < $n; $i++) { if ($i > 500) $x = $i * 2; if ($i == 900) $s = 1 } return [$x, $s] }
fn swap($n) { $a = 0; $b = 1; for ($i = 0; $i < $n; $i++) { $t = $a; $a = $b; $b = ($t + $b) % 1000007 } return [$a, $b, $t] }
fn many($n) { $a = 1; $b = 2; $c = 3; $d = 4; $e = 5; $f = 6; $g = 7; for ($i = 0; $i < $n; $i++) { $a += $b; $b ^= $c; $c += $d & 7; $d += $e; $e ^= $f; $f += $g; $g = $a & 1023 } return [$a, $b, $c, $d, $e, $f, $g] }
fn bits($n) { $h = 1; for ($i = 0; $i < $n; $i++) { $h = (($h << 5) ^ ($h >> 3) ^ $i) & 16777215; $h |= 1; if ($h & 2) $h -= 1; if (!($h & 4)) $h += 3 } return $h }
fn squares($n) { $s = 0; $f = 0.0; for ($i = 0; $i < $n; $i++) { $s += $i ** 2; $f += ($i * 0.5) ** 2; $x = $f; $x = $x ** 2 } return [$s, $f, $x] }
fn bigk($n) { $a = 0; for ($i = 0; $i < $n; $i++) { $a = ($a + 1099511627776) & 281474976710655; if ($a > 70368744177664) $a -= 5; if ($a == -1) $a = 0; $b = -7; $a = $a + $b } return [$a, $b] }
fn pick($n) { $t = 0; for ($i = 0; $i < $n; $i++) { $t += $i % 2 == 0 ? $i : 3; $u = $i > 5 ? 1.5 : 2.5 } return [$t, $u] }
fn down($n) { $c = 0; do { $n--; $c++; if ($n < 10) break } while ($n); return [$n, $c] }
fn reset($n) { $t = 0; for ($i = 0; $i < $n; $i++) { $s = 0; for ($j = 0; $j < 9; $j++) { $s += 0.25; $t += 1 } $s = 0 } return [$t, $s, $j] }
fn wild($n) { $k = 0; for ($i = 0; $i < $n; $i++) { for ($j = 0; $j < 3; $j++) $k++; $a = [$k]; $k = $a[0] } return $k }
fn mandel($n) { $t = 0; for ($y = 0; $y < $n; $y++) for ($x = 0; $x < $n; $x++) { $cr = 2.0 * $x / $n - 1.5; $ci = 2.0 * $y / $n - 1; $r = 0.0; $i = 0.0; $k = 0; while ($k < 50 && $r * $r + $i * $i < 4) { $q = $r * $r - $i * $i + $cr; $i = 2 * $r * $i + $ci; $r = $q; $k++ } $t += $k } return $t }
foreach ([0, 1, 49, 50, 51, 52, 60, 1000] as $n) {
    echo "n=", $n, "\n"
    foreach ([counter($n), overflow($max - 500, $n), overflow($max - 55, $n), overflow(-3.5, $n), overmul($n > 300 ? 300 : $n), lcg($n), grow($n), nested($n > 120 ? 120 : $n), find($n * 7919 + 1), both($n), div0($n), fdiv0($n), shift($n), order($n), same($n), fsame($n), change($n), swap($n + 1), many($n), bits($n), squares($n), pick($n + 1), bigk($n + 1), down($n + 1), reset($n + 1), wild($n), mandel($n > 40 ? 40 : $n)] as $i: $v) echo $i, " ", json_encode($v), "\n"
    if ($n > 0) echo json_encode(text($n)), "\n"
    foreach ([1, 2.5, 3, 3.0, $nan, $inf, -0.0, $max] as $x) echo json_encode([forder($x, $n)]), " "
    echo "\n"
    foreach ([[1, 1], [1, 1.0], [0.0, -0.0], [$nan, $nan], [2, 3], ["a", "a"]] as $p) echo ident($p[0], $p[1], $n), " "
    foreach ([[1, 2], [1.5, 2], [1, 0.5], [-0.0, 0.0], ["1", 2], [$max, $max]] as $p) echo poly($p[0], $p[1], $n), " "
    echo "\n"
}
fn early($a, $b, $n) { for ($i = 0; $i < $n; $i++) { if ($i > 184) return $b; $b -= 1; if ($i == $a) return [$b, $i] } return $b }
echo json_encode([early(-1, 5, 1000), early(150, 0.5, 1000), early(10, 1, 100), early(-1, 1, 100)]), "\n"
// Compiled while $s is null, entered again while it owns a string: the string must be released.
fn owner($s, $n) { for ($i = 0; $i < $n; $i++) if ($i == 200) { $s = $i; break } return $s }
echo json_encode([owner(null, 300), owner("own" ~ $max, 300), owner("own" ~ $max, 100), owner([1, $max], 300)]), "\n"
