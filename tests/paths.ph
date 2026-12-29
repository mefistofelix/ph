// Loops with several paths into nested arrays and layouts: what was checked once must be checked again when a key changes.
memdef In { double x; int y; }
memdef Rec { int a; In in; float w[3]; }
fn records($n, $other = false) {
    $l = []
    for ($i = 0; $i < $n; $i++) $l[] = $other && $i % 2 ? ["v": $i, "pos": ["y": 1, "x": 2], "x": 1] : ["x": $i, "v": 1.5, "pos": ["x": 0, "y": $i]]
    return $l
}
fn deep($l, $n) { for ($r = 0; $r < 100; $r++) for ($i = 0; $i < $n; $i++) { $l[$i].pos.x += $l[$i].v; $l[$i].pos.y -= $l[$i].x; $l[$i].x = $l[$i].pos.x } return $l }
fn moved($l, $n) { $s = 0; for ($r = 0; $r < 100; $r++) for ($i = 0; $i < $n; $i++) { $j = $i; $s += $l[$j].x; $j = $n - 1 - $i; $s += $l[$j].x * 2; $l[$j].x = $i; $s += $l[$i].x } return [$s, $l] }
fn branches($l, $n) { $s = 0; $j = 0; for ($r = 0; $r < 100; $r++) for ($i = 0; $i < $n; $i++) { if ($i % 3 == 0) { $s += $l[$j].x; $j = 1 } else $s += $l[$j].v; $s += $l[$j].x; $j = 0 } return $s }
fn alias($l, $n) { $j = 2; for ($r = 0; $r < 100; $r++) for ($i = 0; $i < $n; $i++) { $l[$i].x = 1; $l[$j].x = 0.5; $l[$i].x += 1; $l[$j].v += $l[$i].x } return $l }
fn inner($m, $n) { $s = 0; for ($r = 0; $r < 50; $r++) for ($i = 0; $i < $n; $i++) for ($j = 0; $j < $n; $j++) { $m[$i][$j] += $m[$j][$i] * 0.5; $s += $m[$i][0] - $m[$j][1] } return [$s, $m] }
fn layouts($q, $n) { for ($r = 0; $r < 100; $r++) for ($i = 0; $i < $n; $i++) { $q[$i].in.x += $q[$i].a; $q[$i].w[$r % 3] = $i; $q[$n - 1 - $i].in.y = $q[$i].a; $q[$i].a = $q[0].in.y } return $q }
$a = records(4)
echo json_encode(deep($a, 4)), "\n", json_encode(deep(records(4, true), 4)), "\n", json_encode(moved($a, 4)), "\n", json_encode(branches($a, 4)), "\n", json_encode(alias(records(4, true), 4)), "\n"
echo json_encode(inner([[1, 2.5, 3], [0, 1, 0], [2, 2, 0.5]], 3)), "\n"
$q: Rec[4]; for ($i = 0; $i < 4; $i++) $q[$i].a = $i
echo json_encode(layouts($q, 4)), "\n"
$a[1] = $a[2]; $a[3].pos = $a[0].pos; $keep = $a[0]   // shared records: a write must not reach the others
echo json_encode(deep($a, 4)), "\n", json_encode($a), json_encode($keep), "\n"
$a[2] = 5
try { deep($a, 4) } catch (Error $e) { echo $e.message, "\n" }
