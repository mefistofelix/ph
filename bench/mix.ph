// Everything inside functions, as real programs do.
fn loop() { $s = 0; for ($i = 0; $i < 20000000; $i++) $s += $i % 7; return $s }
fn sieve($n) { $a = []; for ($i = 0; $i <= $n; $i++) $a[] = true; for ($i = 2; $i * $i <= $n; $i++) if ($a[$i]) for ($j = $i * $i; $j <= $n; $j += $i) $a[$j] = false; $c = 0; for ($i = 2; $i <= $n; $i++) if ($a[$i]) $c++; return $c }
fn hash($n) { $h = []; for ($i = 0; $i < $n; $i++) $h["k" ~ $i % 1000] += $i; $s = 0; foreach ($h as $k => $v) $s += $v; return $s }
fn text($n) { $s = ""; for ($i = 0; $i < $n; $i++) $s ~= "ab"; return strlen($s) }
foreach (["loop" => fn() => loop(), "sieve" => fn() => sieve(2000000), "hash" => fn() => hash(1000000), "text" => fn() => text(3000000)] as $name => $f) {
    $t = clock(); $r = $f(); echo $name, " ", clock() - $t, " ", $r, "\n"
}
