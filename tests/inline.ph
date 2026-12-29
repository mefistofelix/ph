// Small functions called in a hot loop are copied into it: nothing may change.
memdef Point { double x, y; }
typedef P = Point
typedef Obj
fn add($a, $b) => $a + $b
fn twice($a) => add($a, $a)
fn sign($x) { if ($x < 100) return -1; if ($x == 100) return 0; return 1 }
fn maybe($x) { if ($x % 3 == 0) return; return $x }
fn swap(ref $a, ref $b) { $t = $a; $a = $b; $b = $t }
fn put(ref $l, $i) { $l[$i % 4] = $i }
fn change($l, $i) { $l[0] = $i; return $l[0] + $l[1] }
fn name($s, $i) { if ($i % 2) return $s; return "even" }
fn check($i) { if ($i == 250) throw error("Late", "at {$i}"); return 1 }
fn outer($i) => check($i) + 1
fn down($n) { if ($n == 0) return 0; return 1 + down($n - 1) }
fn P.len2() => $this.x * $this.x + $this.y * $this.y
fn P.move($d) { $this.x += $d; $this.y -= $d }
fn Obj.inc() { $this.n += 1; return $this.n }
fn Obj.both() => $this.inc() + $this.inc()

fn numbers($n) { $s = 0; for ($i = 0; $i < $n; $i++) { $s += twice($i) + sign($i) } return $s }
fn nulls($n) { $c = 0; for ($i = 0; $i < $n; $i++) { $v = maybe($i); if ($v === null) $c++ } return $c }
fn refs($n) { $a = 1; $b = 2; $l = [0, 0, 0, 0]; for ($i = 0; $i < $n; $i++) { swap(ref $a, ref $b); put(ref $l, $i) } return json_encode([$a, $b, $l]) }
fn copies($n) { $l = [5, 6]; $m = $l; $s = 0; for ($i = 0; $i < $n; $i++) $s += change($l, $i); return json_encode([$s, $l, $m]) }
fn strings($n) { $c = 0; $w = "w" ~ $n; for ($i = 0; $i < $n; $i++) { $v = name($w, $i); if ($v == $w) $c++ } return json_encode([$c, $v, $w]) }
fn throws($n) { $s = 0; try { for ($i = 0; $i < $n; $i++) $s += outer($i) } catch (Error $e) { return json_encode([$s, $i, $e.type, $e.message, $e.line]) } return $s }
fn deep($n) { $s = 0; for ($i = 0; $i < $n; $i++) $s += down($i % 9); return $s }
fn points($n) { $p: P = [1, 2]; $q = $p; $s = 0; for ($i = 0; $i < $n; $i++) { $p.move(0.5); $s += $p.len2() } return json_encode([$s, $p, $q]) }
fn objects($n) { $o: Obj = ["n": 0]; $q = $o; $s = 0; for ($i = 0; $i < $n; $i++) $s += $o.both(); return json_encode([$s, $o, $q]) }
fn mixed($n) { $s = 0; for ($i = 0; $i < $n; $i++) { $x = $i < 200 ? $i : $i + 0.5; $s = add($s, $x) } return $s }

foreach ([fn($n) => numbers($n), fn($n) => nulls($n), fn($n) => refs($n), fn($n) => copies($n), fn($n) => strings($n), fn($n) => throws($n),
    fn($n) => deep($n), fn($n) => points($n), fn($n) => objects($n), fn($n) => mixed($n)] as $f) echo $f(7), " ", $f(301), " ", $f(1000), "\n"
