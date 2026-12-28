fn ints($n) { $c = 0; for ($i = 0; $i < $n; $i++) { if ($i < 5000000) $c++; if ($i >= 9000000) $c++; if ($i == 77) $c++ } return $c }
fn logic($n) { $c = 0; for ($i = 0; $i < $n; $i++) if ($i > 100 && $i < 9000000 || $i == 5) $c++; return $c }
fn floats($n) { $c = 0; $x = 0.0; while ($x < $n) { if ($x > 5e6) $c++; $x += 1.0 } return $c }
fn collatz($n) { $m = 0; for ($i = 1; $i < $n; $i++) { $x = $i; $s = 0; while ($x != 1) { $x = $x & 1 ? 3 * $x + 1 : $x >> 1; $s++ } if ($s > $m) $m = $s } return $m }
fn strings($n) { $c = 0; $s = "abc"; for ($i = 0; $i < $n; $i++) if ($s == "abd") $c++; else $c += 2; return $c }
foreach (["ints" => fn() => ints(10000000), "logic" => fn() => logic(10000000), "floats" => fn() => floats(10000000), "collatz" => fn() => collatz(50000), "strings" => fn() => strings(5000000)] as $name => $f) {
    $t = clock(); $r = $f(); echo $name, " ", clock() - $t, " ", $r, "\n"
}
fn bits($n) { $h = 1; for ($i = 0; $i < $n; $i++) $h = (($h << 5) ^ ($h >> 3) ^ $i) & 0xffffff; return $h }
fn mixed($n) { $c = 0; $lim = 5e6; for ($i = 0; $i < $n; $i++) if ($i < $lim) $c++; return $c }
fn fill($n) { $x = 42; for ($i = 0; $i < $n; $i++) { $x = ($x * 1103515245 + 12345) & 0x7fffffff; $a[] = $x } return $a }
fn largest($n) { $a = fill(1000); $m = 0; for ($r = 0; $r < $n; $r++) for ($i = 0; $i < 1000; $i++) if ($a[$i] > $m) $m = $a[$i]; return $m }
fn insertion($n) { $a = fill($n); for ($i = 1; $i < $n; $i++) { $x = $a[$i]; $j = $i - 1; while ($j >= 0 && $a[$j] > $x) { $a[$j + 1] = $a[$j]; $j-- } $a[$j + 1] = $x } return $a[0] }
foreach (["bits" => fn() => bits(5000000), "mixed" => fn() => mixed(10000000), "largest" => fn() => largest(10000), "insertion" => fn() => insertion(3000)] as $name => $f) {
    $t = clock(); $r = $f(); echo $name, " ", clock() - $t, " ", $r, "\n"
}
