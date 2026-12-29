// calls to C: the header describes, lib() loads
require "ffi.h" as C
$c = lib("build/ffi", C)
echo C.VERSION, C.FLAG_A, " ", C.FLAGS, " ", C.LETTER, " ", C.HALF, " ", C.NEGATIVE, " ", C.SIZE, " ", C.GOOD, " ", C.GREEN, " ", C.LAST, "\n"

echo $c.sum_ints(-1, 2, -3, 4, 5, 6, 7, 8), " ", $c.mix(1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13), " ", $c["tiny"](200), " ", $c.huge(), " "
echo $c.flip(false) === true ? "true" : "?", " ", $c.next_color(C.RED), " ", $c.many(4, 1, 2.5, 3, 4.5), "\n"

// structs by value, given as layouts or as arrays
$p: C.Point = [1, 2]
echo json_encode($c.middle($p, ["x": 3, "y": 6])), json_encode($c.scale(["x": 1.5, "y": -2], 2)), json_encode($c.invert([1, 2, 3, 4])), json_encode($c.mixed([7, 1.5, 2.25], 3)), json_encode($c.big([[1, 2, 3, 4, 5]], 10)), $c.tight([1, 1000]), "\n"

// pointers: const ones are only read, the others want ref
typedef Spot = C.Point
fn Spot.norm() => $this.x ** 2 + $this.y ** 2
$s: Spot = $p; $before = $s
$c.move(ref $s, 10, 20)
echo json_encode($s), json_encode($before), $s.norm(), " ", type($s), "\n"
$list = [[1, 2], [3, 4]]
$c.move(ref $list[1], 0.5, 0.5)
$ints = [1, 2, 3]; $same = $ints
$c.twice(ref $ints, 3)
echo $c.total([[1, 2], $s, [3, 4]], 3), " ", $c.sum([1, 2.5, 3], 3), " ", json_encode($list), json_encode($ints), json_encode($same), "\n"
$c.divide(17, 5, ref $q, ref $r)
echo $q, " ", $r, "\n"
$text = "????????????????"; $old = $text
echo $c.fill(ref $text, 12), " ", cstr(null) === null ? "null" : "?", " ", strlen($text), " ", $old, "\n"
echo $c.greet("you"), " ", $c.greet(null) === null ? "null" : "?", "\n"
$room: C.Node = null
$c.fill(ref $room.name, 16); echo $room.name, " ", strlen($room.name), "\n"
try { $c.fill(ref $nothing, 9) } catch (Error $e) { echo $e.message, "\n" }
$node: C.Node = ["value": 5, "name": "four"]
echo $c.length($node), " ", json_encode($node), "\n"
$h = $c.hidden_new(42); $c.hidden_out(43, ref $other)
echo $c.hidden_get($h), " ", $c.hidden_get($other), "\n"
$c.hidden_free($h); $c.hidden_free($other)

$t = 0
for ($i = 0; $i < 1000; $i++) $t += $c.tiny($i) + $c.middle([$i, 0], [0, $i]).x
echo $t, "\n"

foreach ([fn() => $c.tiny(), fn() => $c.move($p, 1, 2), fn() => $c.move(null, "x", 2), fn() => $c.tiny(1e30), fn() => $c.tiny(ref $i),
          fn() => $c.length([1, 2, 3]), fn() => $c.absent(1), fn() => C.tiny(1), fn() => $c.scale("x", 1),
          fn() => lib("nowhere", C), fn() => lib("build/ffi", "int nothing(void);"), fn() => lib("build/ffi", "int f(Unknown *);"), fn() => $c.greet(1.5)] as $f)
    try { $f(); echo "no error\n" } catch (Error $e) { echo $e.message, "\n" }
$i = 7
try { $c.tiny(ref $i) } catch (Error $e) { echo $i, "\n" }

// calls in a hot loop stay in machine registers; what does not fit there goes the usual way, errors included
fn hot($c, $n) {
    $p: Spot = [0, 0]; $q = $p; $h = $c.hidden_new(3); $s = 0; $w = "abc" ~ $n
    for ($i = 0; $i < $n; $i++) {
        $s += $c.tiny($i) + $c.mix(1, 2, 3, $i, 5, 6, 7, 8, 9, 10, 11, 12, 13) + $c.hidden_get($h)
        $c.move(ref $p, 1, $i)
        if ($c.flip($i > 150)) $s += $c.half($i, $i > 9) + $c.letters($w, 1) + $c.letters("four", 0) + $c.letters(null, 0)
        $s += $p.x
    }
    $c.hidden_free($h)
    return json_encode([$s, $p, $q])
}
fn narrow($c, $n) { $s = 0; try { for ($i = 0; $i < $n; $i++) $s += $c.sum_ints($i, 2, 3, 4, 5, 6, 7, 8) } catch (Error $e) { return $e.message ~ " " ~ $i ~ " " ~ $s } return $s }
fn both($c, $n) { $p: C.Point = [1, 2]; $s = 0; for ($i = 0; $i < $n; $i++) { $old = $p; $c.move(ref $p, 1, 1); $s += $c.total($p, 1) - $c.total($old, 1) } return $s }
fn other($c, $n) { $s = 0; for ($i = 0; $i < $n; $i++) { if ($i == 200) $c["tiny"] = fn($x) => 1000; $s += $c["tiny"](3); if ($i < 200) $s += $c.tiny(1) } return $s }
fn between($c, $n) { $s = 0; $l = 0; for ($i = 0; $i < $n; $i++) { $s += $c.half($i % 3 / 2, $i % 5 == 0); $l += strlen($c.greet($i % 2 ? "you" : "all of you")); if ($c.huge() < 0) $s++ } return [$s, $l] }
echo hot($c, 100), hot($c, 300), narrow($c, 100), " ", narrow($c, 300), " ", both($c, 300), " ", other($c, 300), json_encode(between($c, 300)), "\n"
