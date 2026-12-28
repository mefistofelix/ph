fn divide($n) { $s = 0; for ($i = 1; $i <= $n; $i++) $s += $i / 3; return $s }
fn exact($n) { $s = 0; for ($i = 0; $i < $n; $i += 4) $s += $i / 4; return $s }
fn scale($n) { $s = 0; for ($i = 0; $i < $n; $i++) $s += $i * 0.5 - 1; return $s }
fn square($n) { $s = 0.0; for ($i = 0; $i < $n; $i++) { $x = $i * 0.001; $s += $x ** 2 + $i ** 2 } return $s }
fn cube($n) { $s = 0; for ($i = 0; $i < $n; $i++) $s += ($i % 1000) ** 3; return $s }
fn mandel($n) { $t = 0; for ($y = 0; $y < $n; $y++) for ($x = 0; $x < $n; $x++) { $cr = 2 * $x / $n - 1.5; $ci = 2 * $y / $n - 1; $r = 0; $i = 0; $k = 0; while ($k < 50 && $r * $r + $i * $i < 4) { $q = $r * $r - $i * $i + $cr; $i = 2 * $r * $i + $ci; $r = $q; $k++ } $t += $k } return $t }
foreach (["divide" => fn() => divide(5000000), "exact" => fn() => exact(20000000), "scale" => fn() => scale(5000000), "square" => fn() => square(5000000), "cube" => fn() => cube(5000000), "mandel" => fn() => mandel(200)] as $name => $f) {
    $t = clock(); $r = $f(); echo $name, " ", clock() - $t, " ", $r, "\n"
}
