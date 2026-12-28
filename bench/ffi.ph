// Calls to C; the library is tests/ffi.c, which ./test.sh builds.
require "../tests/ffi.h" as C
$c = lib("../build/ffi", C)
fn int_($c, $n) { $s = 0; for ($i = 0; $i < $n; $i++) $s += $c.tiny($i); return $s }
fn many($c, $n) { $s = 0; for ($i = 0; $i < $n; $i++) $s += $c.mix(1, 2, 3, $i, 5, 6, 7, 8, 9, 10, 11, 12, 13); return $s }
fn handle($c, $n) { $h = $c.hidden_new(3); $s = 0; for ($i = 0; $i < $n; $i++) $s += $c.hidden_get($h); $c.hidden_free($h); return $s }
fn struct_ref($c, $n) { $p: C.Point = [0, 0]; for ($i = 0; $i < $n; $i++) $c.move(ref $p, 1, 2); return $p.x + $p.y }
fn struct_value($c, $n) { $p: C.Point = [1, 2]; $s = 0; for ($i = 0; $i < $n; $i++) $s += $c.middle($p, $p).x; return $s }
fn string_out($c, $n) { $s = 0; for ($i = 0; $i < $n; $i++) $s += strlen($c.greet("you")); return $s }
fn list($c, $n) { $l: C.Point[1000]; for ($i = 0; $i < 1000; $i++) { $l[$i].x = $i; $l[$i].y = 1 } $s = 0; for ($i = 0; $i < $n; $i++) $s += $c.total($l, 1000); return $s }
fn list_array($c, $n) { for ($i = 0; $i < 1000; $i++) $l[] = ["x" => $i, "y" => 1]; $s = 0; for ($i = 0; $i < $n; $i++) $s += $c.total($l, 1000); return $s }
foreach (["int" => fn() => int_($c, 2000000), "many" => fn() => many($c, 1000000), "handle" => fn() => handle($c, 2000000), "struct_ref" => fn() => struct_ref($c, 1000000),
    "struct_value" => fn() => struct_value($c, 500000), "string_out" => fn() => string_out($c, 300000),
    "list" => fn() => list($c, 10000), "list_array" => fn() => list_array($c, 1000)] as $name => $f) {
    $t = clock(); $r = $f(); echo $name, " ", clock() - $t, " ", $r, "\n"
}
