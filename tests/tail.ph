// return f(...) takes the place of the function it is in: as deep as needed
fn down($n) { if ($n == 0) return "end"; return down($n - 1) }
fn add($n, $sum) => $n == 0 ? $sum : add($n - 1, $sum + $n)
fn typed($n: Int, $sum: Float): Float { if ($n < 1) return $sum; return typed($n - 1, $sum + 0.5) }
fn even($n) => $n == 0 ? true : odd($n - 1)
fn odd($n) => $n == 0 ? false : even($n - 1)
fn gcd($a, $b) => $b == 0 ? $a : gcd($b, $a % $b)
fn swap($n, $a, $b) => $n == 0 ? [$a, $b] : swap($n - 1, $b, $a)
echo down(40000000), " ", add(20000000, 0), " ", typed(20000000, 0), " ", json_encode([even(30000001), odd(30000001)]), " ", gcd(1071, 462), " ", json_encode(swap(20000001, 1, 2)), "\n"

// what the caller owns is released, what it passes stays
fn build($n, $list, $text) { $own = [$n, $text]; if (!$n) return [count($list), strlen($text), $own]; $list[] = $n; return build($n - 1, $list, $text ~ "x") }
echo json_encode(build(300, [], "")), "\n"
fn more($n, $a = 5, $b = 7) { if ($n == 0) return $a * $b; return more($n - 1) }
fn fewer($n, $a, $b, $c) { if ($n == 0) return $a; $x = [$a, $b, $c]; return one($n - 1, $x) }
fn one($n, $x) => fewer($n, $x[1], $x[2], $x[0])
echo more(20000000), " ", json_encode([fewer(6000000, "a", "b", "c"), fewer(6000001, "a", "b", "c")]), "\n"

// closures, also from a variable of the function that ends
fn step($f, $n) { $g = $f; return $g($n) }
$k = 10; $f = fn($n) => $n + $k
echo step($f, 5), " ", step(fn($n) { $t = [$n, $k]; return $t }, 6)[1], "\n"
fn chain($n, $f) { if ($n == 0) return $f(1); $h = fn($x) => $x + $n; return chain($n - 1, $h) }
echo chain(100000, $f), "\n"
fn each_($l, $n) { foreach ($l as $v) if ($v > $n) return strlen_($l, $v); return 0 }
fn strlen_($l, $v) => count($l) * 100 + $v
echo each_([1, 5, 9], 4), "\n"

// methods that only read. $this.f() may change $this, which then has to come back: that one is not in place
typedef Node
fn Node.last($n) { if ($n == 0) return $this.name; return walk($this, $n - 1) }
fn walk($o, $n) => $o.last($n)
fn Node.slow($n) { if ($n == 0) return $this.name; return $this.slow($n - 1) }
$node: Node = ["name": "leaf"]
echo $node.last(9000000), " ", $node.slow(1000), "\n"

// not in place: there is something left to do
fn plus($n) => $n == 0 ? 0 : 1 + plus($n - 1)
fn conv($n): Str => add($n, 0)
fn safe($n) { try { return bad($n) } catch (Error $e) { return "caught " ~ $e["message"] } }
fn bad($n) { if ($n == 0) throw ["type": "Error", "message": "bottom"]; return bad($n - 1) }
fn grow(ref $l, $n) { $l[] = $n; return count($l) }
fn refs($n) { $l = [1]; return grow(ref $l, $n) }
echo plus(10000), " ", json_encode(conv(10)), " ", safe(1000000), " ", refs(3), "\n"
try { bad(5) } catch (Error $e) { echo $e["message"], "\n" }
try { more() } catch (ArgumentCountError $e) { echo $e["message"], "\n" }
fn wrong($f) { return $f(1, 2) }
try { wrong(3) } catch (Error $e) { echo $e["message"], "\n" }
fn forever($n) => 1 + forever($n + 1)
try { forever(0) } catch (Error $e) { echo $e["message"], "\n" }
// a type that changes on the way
fn mix($n, $x) { if ($n == 0) return $x; return mix($n - 1, $n % 1000 == 0 ? $x + 0.5 : $x + 1) }
fn big($n, $x) => $n == 0 ? $x : big($n - 1, $x * 3)
echo json_encode([mix(100000, 0), big(50, 1)]), "\n"
for ($i = 0; $i < 1000; $i++) $total += gcd($i, 36) + add($i % 7, 1)
echo $total, "\n"
