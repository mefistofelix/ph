// methods on base types, chains, inheritance order, lookup on a shared value
fn Str.twice() => $this ~ $this
fn Int.double() => $this * 2
fn Array.second() => $this[1]
echo "ab".twice()
    .twice(), " ", (21).double(), " ", [1, [5, 6]].second().second(), "\n"
typedef A: B, C
fn B.who() => "B"
fn C.who() => "C"
fn C.only() => "only C, " ~ $this.who()
$a: A = ["n": 1]
echo $a.who(), " ", $a.only(), " ", $a is C ? "is C" : "not C", " ", $a is Array ? "array" : "-", " ", B.who($a), "\n"

// a method that writes gives the value back, everywhere it can be stored
fn A.inc($by = 1) { $this.n += $by; return $this.n }
fn A.fail_after() { $this.n = 100; throw error("Oops", "after") }
fn A.both(ref $other) { $this.n++; $other.n++; return $this.n + $other.n }
$copy = $a
$list = ["k": [$a, $a]]; $shared = $list
$list.k[1].inc(5); $a.inc(); $a.inc(10)
echo $a.n, $copy.n, " ", json_encode($list), json_encode($shared), "\n"
try { $list.k[0].fail_after() } catch (Oops $e) { echo $e.message, " ", json_encode($list), "\n" }
$b = $a
echo $a.both(ref $list.k[0]), " ", $a.n, " ", $list.k[0].n, " ", $b.n, "\n"
echo A(["n": 7]).inc(), " ", type($list.k[1]), "\n"

// ref: nested calls, errors, wrong use, dynamic functions
fn push(ref $l, $x) { $l[] = $x; return count($l) }
fn twice(ref $l, $x) { push(ref $l, $x); push(ref $l, $x); if ($x == 3) throw error("Three", "no 3"); return $l }
$l = [0]; $old = $l
echo push(ref $l, 1), json_encode(twice(ref $l, 2)), json_encode($l), json_encode($old), "\n"
try { twice(ref $l, 3) } catch (Three $e) { echo json_encode($l), "\n" }
push(ref $new.a.b, "deep"); echo json_encode($new), "\n"
$f = fn(ref $x) => $x++
$n = 1; $f(ref $n); echo $n, "\n"
foreach ([fn() => $f($n), fn() => strlen(ref $n), fn() => $n.nothing(), fn() => push(ref $n, 1)] as $g)
    try { $g() } catch (Error $e) { echo $e.message, "\n" }
fn deep($n, ref $sum) { $sum += $n; if ($n) deep($n - 1, ref $sum); return $n }
$sum = 0; deep(20000, ref $sum); echo $sum, "\n"

// what the functions share
$globals.count = 10
$globals.log = []
fn hit($who) { $globals.log[$who][] = ++$globals.count; return $globals.count }
hit("x"); hit("y"); hit("x")
$snapshot = $globals.log; $globals.log.x[0] = 0
echo $globals.count, " ", json_encode($globals.log), json_encode($snapshot), " ", (fn() => $globals.count + 1)(), "\n"
push(ref $globals.log.y, 9); echo json_encode($globals.log), "\n"

// layouts
memdef In { short a, b; }
memdef Out { char c; In in[2]; any v; double d; union { uint32_t u; uint8_t bytes[4]; }; int (*cb)(void *, int); }
$o: Out = ["in": [[1, 2], ["b": 4]], "v": ["list": [1]], "d": "2.5"]
$p = $o
$o.v.list[] = 2; $o.in[1].a = -7; $o.u = 0x01020304; $o.in[0].b += 40; $o.v.list[0] ~= "!"
echo json_encode($o), "\n", json_encode($p), "\n"
echo $o == $p ? "eq" : "ne", " ", $o === $o ? "eq" : "ne", " ", $o.bytes[0], " ", count($o), " ", isset($o.nope) ? 1 : 0, "\n"
unset($o.v, $o.in[0].a); echo json_encode($o.v), json_encode($o.in), "\n"
$in = $o.in[1]; $in.b = 9; echo $o.in[1].b, $in.b, " ", type($in), "\n"
$in.extra.deep = 1; $keep = $in; $in.extra.deep = 2; echo json_encode($keep), json_encode($in), "\n"
try { $o.in[0] = $in } catch (Error $e) { echo $e.message, "\n" }
$x: In = [5, 6]; $x = ["b": 1]; echo json_encode($x)
foreach (["text", ["a": 40000], [1, 2, "q": 1]] as $bad) try { $x = $bad } catch (Error $e) { echo " ", $e.message }
echo " ", json_encode($x), "\n"
foreach ($x as $k: $v) echo $k, "=", $v, " "
fn area($s: In) => $s.a * $s.b
fn grow(ref $s: In) { $s.a++; $s.b++ }
$plain = ["b": 3, "a": 2]; echo area($plain), area([4, 5]); grow(ref $x); echo json_encode($x), "\n"
memdef Plain { double x; }
$lay: Plain = [1]; ob_start(); try { $lay.nope() } catch (Error $e) { $m = $e.message } ob_get_clean(); echo $m, "\n"
