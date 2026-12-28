// Records kept in a memory layout, without calling C.
memdef Part { double x, y, vx, vy; int alive; }
memdef V3 { double x, y, z; }
memdef Px { uint8_t r, g, b, a; }
memdef Nums { double v[1000]; }
memdef Body { V3 pos, vel; double mass; }
fn particles($l, $n) { for ($r = 0; $r < $n; $r++) for ($i = 0; $i < 1000; $i++) { $l[$i].x += $l[$i].vx * 0.01; $l[$i].y += $l[$i].vy * 0.01; if ($l[$i].x > 50) $l[$i].x = 0.0 } return $l[999].x + $l[999].y }
fn pixels($l, $n) { $s = 0; for ($r = 0; $r < $n; $r++) for ($i = 0; $i < 1000; $i++) { $l[$i].r = $l[$i].g + $i % 100; $s += $l[$i].r + $l[$i].b } return $s }
fn bodies($l, $n) { $e = 0; for ($r = 0; $r < $n; $r++) for ($i = 0; $i < 1000; $i++) { $l[$i].pos.x += $l[$i].vel.x * 0.5; $e += $l[$i].mass * $l[$i].pos.x } return $e }
fn numbers($l, $n) { for ($r = 0; $r < $n; $r++) for ($i = 0; $i < 1000; $i++) $l[$i] += $i; return $l[999] }
fn numbers_in($l, $n) { for ($r = 0; $r < $n; $r++) for ($i = 0; $i < 1000; $i++) $l.v[$i] += $i; return $l.v[999] }
fn create($n) { $s = 0; for ($i = 1; $i <= $n; $i++) { $p: V3 = ["x" => $i, "y" => 2, "z" => 3]; $s += $p.x + $p.y + $p.z } return $s }
fn create_array($n) { $s = 0; for ($i = 1; $i <= $n; $i++) { $p = ["x" => $i, "y" => 2, "z" => 3]; $s += $p.x + $p.y + $p.z } return $s }
fn keep($n) { $l: V3[300000]; for ($i = 0; $i < $n; $i++) { $l[$i].x = $i; $l[$i].y = 2; $l[$i].z = 3 } return count($l) }
fn keep_array($n) { $l = []; for ($i = 0; $i < $n; $i++) $l[] = ["x" => $i, "y" => 2, "z" => 3]; return count($l) }
$part: Part[1000]; $px: Px[1000]; $body: Body[1000]; $num: Nums = null
for ($i = 0; $i < 1000; $i++) { $anum[] = 0; $part[$i] = [0, 0, 1, 2, 1]; $px[$i] = [1, 2, 3, 4]; $body[$i] = [[1, 2, 3], [1, 1, 1], 1] }
for ($i = 0; $i < 1000; $i++) $apart[] = ["x" => 0.0, "y" => 0.0, "vx" => 1.0, "vy" => 2.0, "alive" => 1]
for ($i = 0; $i < 1000; $i++) $apx[] = ["r" => 1, "g" => 2, "b" => 3, "a" => 4]
for ($i = 0; $i < 1000; $i++) $abody[] = ["pos" => ["x" => 1.0, "y" => 2, "z" => 3], "vel" => ["x" => 1.0, "y" => 1, "z" => 1], "mass" => 1.0]
foreach (["particles" => fn() => particles($part, 2000), "particles_array" => fn() => particles($apart, 2000), "pixels" => fn() => pixels($px, 2000), "pixels_array" => fn() => pixels($apx, 2000),
    "bodies" => fn() => bodies($body, 2000), "bodies_array" => fn() => bodies($abody, 2000), "numbers" => fn() => numbers_in($num, 3000), "numbers_array" => fn() => numbers($anum, 3000),
    "create" => fn() => create(2000000), "create_array" => fn() => create_array(2000000), "keep" => fn() => keep(300000), "keep_array" => fn() => keep_array(300000)] as $name => $f) {
    $t = clock(); $r = $f(); echo $name, " ", clock() - $t, " ", $r, "\n"
}
