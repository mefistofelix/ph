memdef M3 { double x, y, z; }
typedef P = M3
typedef U
fn P.sum() => $this.x + $this.y + $this.z
fn U.sum() => $this.x + $this.y + $this.z
fn U.inc() { $this.x += 1 }
fn sum($p) => $p.x + $p.y + $p.z
fn inc(ref $p) { $p.x += 1 }
fn fields($p, $n) { $s = 0; for ($i = 0; $i < $n; $i++) { $p.x = $p.y + $i; $s += $p.x + $p.z } return $s }
fn calls($p, $n) { $s = 0; for ($i = 0; $i < $n; $i++) $s += sum($p); return $s }
fn methods($p, $n) { $s = 0; for ($i = 0; $i < $n; $i++) $s += $p.sum(); return $s }
fn refs($p, $n) { for ($i = 0; $i < $n; $i++) inc(ref $p); return $p.x }
fn writers($p, $n) { for ($i = 0; $i < $n; $i++) $p.inc(); return $p.x }
fn grid($n) { $a: P[1000]; for ($r = 0; $r < $n; $r++) for ($i = 0; $i < 1000; $i++) $a[$i].x = $a[$i].y + $i; return $a[999].x }
fn grid_array($n) { for ($i = 0; $i < 1000; $i++) $a[] = ["x" => 0.0, "y" => 0.0, "z" => 0.0]; for ($r = 0; $r < $n; $r++) for ($i = 0; $i < 1000; $i++) $a[$i].x = $a[$i].y + $i; return $a[999].x }
$u: U = ["x" => 1.0, "y" => 2.0, "z" => 3.0]
$p: P = $u
foreach (["fields_array" => fn() => fields($u, 2000000), "fields_layout" => fn() => fields($p, 2000000), "call" => fn() => calls($u, 2000000), "method" => fn() => methods($u, 2000000), "method_layout" => fn() => methods($p, 2000000), "ref" => fn() => refs($u, 2000000), "writer" => fn() => writers($u, 2000000), "grid_array" => fn() => grid_array(2000), "grid_layout" => fn() => grid(2000)] as $name => $f) {
    $t = clock(); $r = $f(); echo $name, " ", clock() - $t, " ", $r, "\n"
}
