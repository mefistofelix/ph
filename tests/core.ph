// The output is compared with core.out
fn fib($n) { return $n < 2 ? $n : fib($n - 1) + fib($n - 2) }
echo fib(20), "\n"
fn deep($n) { if ($n == 0) return 0; return 1 + deep($n - 1) }
echo deep(100000), "\n"

// arithmetic
echo 9223372036854775807 + 1, " ", 7 / 2, " ", 6 / 2, " ", 7 % 3, " ", -7 % 3, " ", 2 ** 10, " ", 2 ** -1, " ", -2 ** 2, "\n"
echo 0.1 + 0.2, " ", 1.0, " ", 1e100, " ", 0xff, " ", 1_000, " ", 5 & 3, " ", 5 | 3, " ", 1 << 4, "\n"
echo 1 <=> 2, " ", "a" <=> "b", " ", [1, 2] == [1, 2] ? "eq" : "ne", " ", [1, 2] === [2: 1] ? "eq" : "ne", "\n"
echo "10" == "1e1" ? "y" : "n", "abc" == 0 ? "y" : "n", null == false ? "y" : "n", "" == null ? "y" : "n", null === false ? "y" : "n", "\n"

// nested copy-on-write
$a = ["x": ["y": [1, 2]]]
$b = $a
$b["x"]["y"][] = 3
$c = $b["x"]
$c["y"][0] = 9
echo json_encode($a), json_encode($b), json_encode($c), "\n"
$m["a"]["b"]["c"] ??= 5; $m["a"]["b"]["c"] ??= 6
$m["a"]["n"]++; ++$m["a"]["n"]; $m["a"]["s"] ~= "ab"; $m["a"]["s"] ~= "cd"
echo json_encode($m), " ", $m["no"]["no"]["no"] ?? "missing", " ", $m["a"]["s"][1], $m["a"]["s"][-1], "\n"
unset($m["a"]["b"], $m["zz"]["q"])
echo json_encode($m), " ", isset($m["a"]["s"]) ? 1 : 0, isset($m["a"]["b"]["c"]) ? 1 : 0, empty($m["q"]) ? 1 : 0, "\n"

// order, keys, deletions
$k = ["1": "a", "01": "b", 1.7: "c", true: "d", null: "e", -5: "f"]
$k[] = "g"
echo json_encode($k), "\n"
$l = [1, 2, 3, 4]; unset($l[1]); $l[] = 5; $l[1] = "x"
echo json_encode($l), " ", count($l), "\n"
for ($i = 0; $i < 1000; $i++) $big["k{$i}"] = $i
for ($i = 0; $i < 1000; $i++) if ($i % 10) unset($big["k{$i}"])
for ($i = 0; $i < 2000; $i++) $big["n$i"] = $i
$sum = 0; foreach ($big as $v) $sum += $v
echo count($big), " ", $sum, " ", $big["k990"], " ", $big["k991"] ?? "-", "\n"

// foreach sees the initial version
$f = [1, 2, 3]
foreach ($f as $i: $v) { $f[] = $v * 10; if ($v == 2) continue; echo $i, "=", $v, " " }
echo json_encode($f), "\n"
foreach (["p": [1, [2, 3]], "q": [4, [5, 6]]] as $n: [$x, [$y, $z]]) { if ($n == "z") break; echo $n, $x + $y + $z, " " }
["b": $x, "a": $y] = ["a": 1, "b": 2]; [$x, $y] = [$y, $x]
echo $x, $y, "\n"

// closures: copied by value
$n = 10
$add = fn($x) => $x + $n
$n = 20
$count = fn($start = 5, $step = 1 + 1) { return $start + $step }
echo $add(1), " ", $count(), " ", $count(1), " ", $count(1, 1), " ", (fn($a) => fn($b) => $a ~ $b)("x")("y"), "\n"
echo json_encode(array_map(fn($x) => $x * $x, [1, 2, 3])), json_encode(array_filter([1, 2, 3, 4], fn($x) => $x % 2 == 0)), array_reduce([1, 2, 3], fn($a, $b) => $a + $b), "\n"

// errors
fn risky($n) { foreach ([1, 2, 3] as $v) { $tmp = ["a": "t{$v}"]; if ($v == $n) throw error("Mine", "case {$tmp["a"]}") } return "ok" }
foreach ([2, 9] as $n) {
    try { echo risky($n), "\n" } catch (TypeError $e) { echo "no" } catch (Mine $e) { echo $e["message"], " line ", $e["line"], "\n" }
}
try { try { $q = 5; $q["a"] = 1 } catch (Other $e) { echo "no" } } catch (Error $e) { echo $e["message"], "\n" }
try { echo 1 / 0 } catch (DivisionByZeroError $e) { echo $e["message"], "\n" }
try { count(5) } catch (Error $e) { echo $e["message"], "\n" }
try { fib() } catch (Error $e) { echo $e["message"], "\n" }
$s = "a"; $s ~= $s; $s ~= $s ~ "b"; $t = $s; $t ~= "!"
echo $s, " ", $t, " ", 'x\n$s', " \$s \"q\" $s[0]\n"
$i = 5; $j = $i++ + ++$i; echo $i, " ", $j, " ", !$i ?: "short", " ", ($i > 3 && $j < 3) || false ? "v" : "f", "\n"
do { $i-- } while ($i > 0); echo $i, "\n"
$z = [] ?: ["full"]; echo $z[0], " ", null ?? fib(5), "\n"
