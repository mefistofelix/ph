// Variables that a loop sets to elements: $p = $l[$i] and foreach. In registers they are names, outside they are values.
memdef ObjM { double x; int y; }
typedef A = ObjM
typedef B = ObjM
fn A.sum() => $this.x + $this.y
fn B.sum() => $this.x * 100
fn Array.sum() => $this.x
fn two($a, $b) => $a.x * 3 - $b.x
fn total($l) { $s = 0.0; foreach ($l as $p) $s += $p.sum(); return [$s, $p] }
fn walk($l, $n) { $s = 0; for ($r = 0; $r < 50; $r++) for ($i = 0; $i < $n; $i++) { $p = $l[$i]; $q = $p.pos; $s += $p.x * $q.y; if ($s > 5000) return [$s, $i, $p, $q] } return [$s, $p, $q] }
fn before($l, $n) { $p = $l[0]; $s = 0; for ($r = 0; $r < 50; $r++) for ($i = 0; $i < $n; $i++) { $s += $p.x * 2; $p = $l[$i]; $s += two($p, $p = $l[0]) } return [$s, $p] }
fn snapshot($l, $n) { $s = 0; for ($r = 0; $r < 50; $r++) for ($i = 0; $i < $n; $i++) { $p = $l[$i]; $l[$i].x += 1; $s += $p.x } return [$s, $l[1], $p] }
fn own($l, $n) { $s = 0; for ($r = 0; $r < 50; $r++) for ($i = 0; $i < $n; $i++) { $p = $l[$i]; $p.x += 1; $s += $p.x } return [$s, $l[1], $p] }
fn names($l) { $last = ""; $s = 0; for ($r = 0; $r < 30; $r++) foreach ($l as $k: $p) { if ($p.name == "n2") $last = $p.name; $s += $k * $p.x } return [$last, $s, $p.name] }
for ($i = 0; $i < 200; $i++) { $a: A = [$i, 1]; $b: B = [1, 1]; $mix[] = $i < 150 || $i % 2 ? $a : $b; $one[] = $a; $l[] = ["x": $i, "name": "n$i", "pos": ["y": 2, "z": 0]] }
echo json_encode(total($one)), json_encode(total($mix)), json_encode(total($l)[0]), "\n"
$mix[190] = ["x": 0.5]; echo json_encode(total($mix)), "\n"
$l = [$l[0], $l[1], $l[2], $l[3]]
echo json_encode(walk($l, 4)), "\n", json_encode(before($l, 4)), "\n", json_encode(snapshot($l, 4)), "\n", json_encode(own($l, 4)), "\n", json_encode(names($l)), "\n", json_encode($l), "\n"
$l[2] = 7
try { walk($l, 4) } catch (Error $e) { echo $e.message, "\n" }

// a record with only one name, gone through while others come and go: there is nothing to look at after the last one
fn one_a($n) { $l = $h = $q = [1, 2, 3, 4, 5, 6, 7, 8, 9, 10]; $u = "user"; for ($i = 0; $i < $n; $i++) { $y -= $c[$u] = $i; $t = $s = $u } return json_encode([$s, $t, $u, $y, $c, $l, $h, $q, $i]) }
fn one_b($n) { $t = "bb"; for ($i = 0; $i < $n; $i++) { $y = $y ^ $i; $c[$t] += $y; foreach ($c as $k: $v) { if ($v == "user") $s = $v } } return json_encode([$s, $c]) }
for ($k = 0; $k < 9; $k++) { $one = one_a(400) ~ one_b(10) }
echo $one, "\n";
