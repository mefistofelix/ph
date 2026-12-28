// Records that live for a moment: made, dropped, passed, swapped, kept. Each function runs often enough to be compiled.
memdef V { double x, y, z; }
memdef W { int x; double y; int8_t z; }
fn dropped($n) { $s = 0; for ($i = 1; $i <= $n; $i++) { $p = ["x" => $i, "y" => 2, "z" => 3]; $s += $p.x + $p.y + $p.z } return $s }
fn typed($n) { $s = 0; for ($i = 1; $i <= $n; $i++) { $p: V = ["x" => $i, "y" => 2.5, "z" => -1]; $s += $p.x + $p.y + $p.z } return [$s, $p] }
fn kept($n) { $l = []; for ($i = 0; $i < $n; $i++) { $p = ["x" => $i, "y" => 1]; if ($i % 100 == 0) $l[] = $p; $p.y += 1 } return [$l, $p] }
fn inside($n) { $s = 0; for ($i = 0; $i < $n; $i++) { $p = ["a" => ["x" => $i], "b" => [$i, 1]]; $p.a.x += $p.b[1]; $s += $p.a.x } return [$s, $p] }
fn swapped($n) { // the same record is known by two names, then by none
    $s = 0; $t = 1; $l = 2; $p = ["x" => 1, "y" => 2]; $w = $p
    for ($i = 0; $i < $n; $i++) { $x = $p; $p = $q; $q = $x; if (($w.y * ($s * 2) % 1000) % 1000 > $w.x) { $q.y += $w.x } else { $s += 3 } }
    return [$s, $t, $l, $p, $q, $w]
}
fn next_($p, $v) => ["x" => $p.x + $v.x, "y" => $p.y + $v.y]
fn turns($n) { $p = ["x" => 0, "y" => 0]; $v = ["x" => 1, "y" => 2]; for ($i = 0; $i < $n; $i++) $p = next_($p, $v); return $p }
fn missing($n) { // a field that the layout does not have, and a variable that is not there the first time
    for ($i = 0; $i < $n; $i++) { $q: V = [($q.y * $i) % 1000, 1, 6]; $s += $q.none ?? 1 }
    return [$s, $q]
}
fn fails($n) { // a value that does not fit leaves the variable as it was
    for ($i = 0; $i < $n; $i++) { try { $w: W = ["x" => $i, "y" => $i, "z" => $i] } catch (Error $e) { $bad++ } }
    return [$bad, $w]
}
fn grown($n) { // the names are shared until one is added or taken away
    $s = 0
    for ($i = 0; $i < $n; $i++) { $a = ["x" => 1, "y" => 2]; $b = $a; $b.z = $i; $a.w = 5; unset($b.x); $s += count($a) + count($b) + $b.y }
    return [$s, $a, $b]
}
foreach ([fn() => dropped(300), fn() => typed(300), fn() => kept(300), fn() => inside(300), fn() => swapped(100), fn() => turns(300), fn() => missing(300), fn() => fails(300), fn() => grown(300)] as $f) {
    for ($k = 0; $k < 3; $k++) $r = $f()
    echo json($r), "\n"
}
