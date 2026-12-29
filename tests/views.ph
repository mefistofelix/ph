// loops in registers: what is checked once on the way in must stay true
fn grow($n) { $b = [[1], [2]]; $t = 0; for ($i = 0; $i < $n; $i++) { $b[$i & 1][] = $i; $b[$i & 1][0] = $i; $t += $b[0][0] } return [$t, count($b[0])] }
echo json_encode(grow(5000)), "\n"
fn row($n) { $b = [[1, 2], [3, 4]]; $t = 0; for ($i = 0; $i < $n; $i++) { $b[0][$i] = $i; $t += $b[0][$i & 1] + $b[1][1] } return [$t, count($b[0])] }
echo json_encode(row(5000)), "\n"
fn shared($n) { $a = [1, 2, 3]; $b = $a; $t = 0; for ($i = 0; $i < $n; $i++) { $b[$i % 3] += 1; $t += $a[$i % 3] } return [$a, $b, $t] }
echo json_encode(shared(3000)), "\n"
fn inner($n) { $a = [[1, 2], [3, 4]]; $b = $a; for ($i = 0; $i < $n; $i++) $b[$i & 1][0] += 1; return [$a, $b] }
echo json_encode(inner(3000)), "\n"
fn alias($n, $p, $q) { $a = [[0, 0], [0, 0]]; $t = 0; for ($i = 0; $i < $n; $i++) { $a[$p][$i & 1] = $i; $t += $a[$q][0] } return [$a, $t] }
echo json_encode(alias(300, 1, 1)), json_encode(alias(300, 0, 1)), "\n"
fn named($n, $k) { $a = ["x": 1, "y": 0.5]; $t = 0; for ($i = 0; $i < $n; $i++) { $a[$k] += 1; $t += $a["x"] } return [$a, $t] }
echo json_encode(named(300, "x")), json_encode(named(300, "y")), json_encode(named(300, "z")), json_encode(named(300, 4)), "\n"

memdef Dot { uint8_t c; float x; int v[4]; }
typedef Point = Dot
fn wrap($n) { $d: Point = null; try { for ($i = 0; $i < $n; $i++) { $d.c = $i; $d.x += 0.5; $d.v[$i & 3] += $i } } catch (Error $e) { echo $e.message, " " } return $d }
echo json_encode(wrap(200)), json_encode(wrap(300)), "\n"
fn many($n) { $d: Point = null; for ($i = 0; $i < 4; $i++) $ps[$i] = $d; $old = $ps[1]; for ($i = 0; $i < $n; $i++) { $ps[$i & 3].v[1] += $i; $ps[1].x += $ps[$i & 3].v[1] * 0.25 } return [$ps, $old] }
echo json_encode(many(400)), "\n"
fn past($n) { $d: Point = null; $t = 0; try { for ($i = 0; $i < $n; $i++) $t += $d.v[$i ~/ 50] + 1 } catch (Error $e) { echo $e.message } return $t }
echo json_encode(past(400)), "\n"
fn self() { $l = [1]; $l[] = $l; $l[0] = $l; $m = ["a": ["b": 1]]; $m["a"]["b"] = $m; $x = $m["c"] = $m; $l[5] ??= $l; return [$l, $m, $x] } // a copy, never itself
echo json_encode(self()), "\n"
