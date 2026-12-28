fn read($n) { $a = []; for ($i = 0; $i < 1000; $i++) $a[] = $i; $s = 0; for ($r = 0; $r < $n; $r++) for ($i = 0; $i < 1000; $i++) $s += $a[$i]; return $s }
fn write($n) { $a = []; for ($i = 0; $i < 1000; $i++) $a[] = $i; for ($r = 0; $r < $n; $r++) for ($i = 0; $i < 1000; $i++) $a[$i] = $a[$i] + 1; return $a[7] }
fn append($n) { $c = 0; for ($r = 0; $r < $n; $r++) { $a = []; for ($i = 0; $i < 1000; $i++) $a[] = $i; $c += count($a) } return $c }
fn each($n) { $a = range(1, 1000); $s = 0; for ($r = 0; $r < $n; $r++) foreach ($a as $v) $s += $v; return $s }
fn matrix($n) { $a = []; $b = []; for ($i = 0; $i < $n; $i++) for ($j = 0; $j < $n; $j++) { $a[$i][$j] = $i + $j * 0.5; $b[$i][$j] = $i - $j } $t = 0; for ($i = 0; $i < $n; $i++) for ($j = 0; $j < $n; $j++) { $s = 0; for ($k = 0; $k < $n; $k++) $s += $a[$i][$k] * $b[$k][$j]; $t += $s } return $t }
fn sieve($n) { $a = []; for ($i = 0; $i <= $n; $i++) $a[] = true; for ($i = 2; $i * $i <= $n; $i++) if ($a[$i]) for ($j = $i * $i; $j <= $n; $j += $i) $a[$j] = false; $c = 0; for ($i = 2; $i <= $n; $i++) if ($a[$i]) $c++; return $c }
fn small_sieve($r) { $c = 0; for ($i = 0; $i < $r; $i++) $c += sieve(20000); return $c }
fn record($n) { $p = ["x" => 1, "y" => 2, "z" => 3]; $s = 0; for ($i = 0; $i < $n; $i++) { $p["x"] = $p["y"] + $i; $s += $p["x"] + $p["z"] } return $s }
fn strings($n) { $h = []; for ($i = 0; $i < 1000; $i++) $k[] = "key" ~ $i; for ($r = 0; $r < $n; $r++) for ($i = 0; $i < 1000; $i++) $h[$k[$i]] = $i; return count($h) }
fn sparse($n) { $h = []; for ($i = 0; $i < $n; $i++) $h[$i * 1024] = $i; $s = 0; for ($i = 0; $i < $n; $i++) $s += $h[$i * 1024]; return $s }
fn random($n) { $h = []; $x = 1; for ($i = 0; $i < $n; $i++) { $x = ($x * 1103515245 + 12345) & 1073741823; $h[$x] = $i } return count($h) }
fn mixed($n) { $h = ["name" => 1]; for ($i = 0; $i < $n; $i++) { $h[] = $i; if ($i % 4 == 0) $h["k" ~ $i] = $i } $s = 0; foreach ($h as $k => $v) $s += $v; return $s }
foreach (["read" => fn() => read(5000), "write" => fn() => write(5000), "append" => fn() => append(5000), "each" => fn() => each(5000), "matrix" => fn() => matrix(160), "sieve" => fn() => sieve(2000000), "small_sieve" => fn() => small_sieve(100), "record" => fn() => record(2000000), "strings" => fn() => strings(2000), "sparse" => fn() => sparse(20000), "random" => fn() => random(300000), "both_keys" => fn() => mixed(300000)] as $name => $f) {
    $t = clock(); $r = $f(); echo $name, " ", clock() - $t, " ", $r, "\n"
}
