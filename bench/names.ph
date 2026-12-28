// The usual ways to go through records: by path, with a variable, with foreach, with a method.
fn Array.area() => $this.w * $this.h
fn path($l, $n) { $s = 0.0; for ($r = 0; $r < $n; $r++) for ($i = 0; $i < 1000; $i++) $s += $l[$i].x * $l[$i].w + $l[$i].y * $l[$i].h; return $s }
fn variable($l, $n) { $s = 0.0; for ($r = 0; $r < $n; $r++) for ($i = 0; $i < 1000; $i++) { $p = $l[$i]; $s += $p.x * $p.w + $p.y * $p.h } return $s }
fn each($l, $n) { $s = 0.0; for ($r = 0; $r < $n; $r++) foreach ($l as $p) $s += $p.x * $p.w + $p.y * $p.h; return $s }
fn method($l, $n) { $s = 0.0; for ($r = 0; $r < $n; $r++) foreach ($l as $p) $s += $p.area(); return $s }
fn nested($l, $n) { $s = 0.0; for ($r = 0; $r < $n; $r++) foreach ($l as $p) { $q = $p.pos; $s += $q.x * $q.y + $p.x } return $s }
fn filter($l, $n) { $c = 0; for ($r = 0; $r < $n; $r++) foreach ($l as $p) if ($p.x > 500 && $p.kind == "a") $c++; return $c }
for ($i = 0; $i < 1000; $i++) $l[] = ["x" => $i * 1.0, "y" => 2.0, "w" => 3.0, "h" => 4.0, "kind" => $i % 2 ? "a" : "b", "pos" => ["x" => 1.0, "y" => 2.0]]
foreach (["path" => fn() => path($l, 2000), "variable" => fn() => variable($l, 2000), "each" => fn() => each($l, 2000), "method" => fn() => method($l, 2000), "nested" => fn() => nested($l, 2000), "filter" => fn() => filter($l, 2000)] as $name => $f) {
    $t = clock(); $r = $f(); echo $name, " ", clock() - $t, " ", $r, "\n"
}
