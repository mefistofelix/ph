// What is known when compiling is computed there: the result, and the errors, are those of the running program.
fn show($f) { try { return json_encode([$f()]) } catch (Error $e) { return $e.type ~ ": " ~ $e.message } }
foreach ([
    fn() => 60 * 60 * 24, fn() => 7 / 2, fn() => 7 ~/ 2, fn() => -7 % 3, fn() => -2 ** 2, fn() => 2 ** 0.5 > 1.4, fn() => "12" + "0.5", fn() => 1 ~ 2 ~ "x" ~ 0.5,
    fn() => 9223372036854775807 + 1, fn() => 1 << 4 | 3, fn() => !"0", fn() => 1 && "", fn() => null ?? 4, fn() => 1 ? "yes" : "no", fn() => 1 <=> 2, fn() => 0.1 + 0.2 == 0.3,
    fn() => 1 / 0, fn() => 1 % 0, fn() => 1 << -1, fn() => "a" + 1, fn() => 1 + (2 - "b"),
] as $f) echo show($f), "\n"
fn one($s) { echo $s; return 1 }
$x = 5; $l = [3]
echo 1 + $x, 10 - $x, 3 < $x ? "a" : "b", 3 > $x ? "a" : "b", "5" == $x ? "a" : "b", 2 * $l[0], "\n"
echo $x ~ "a" ~ 1 ~ 0.5, 0 && one("never"), 1 || one("never"), 1 && one("once"), "\n"
try { echo "a" | "" ~ $x } catch (Error $e) { echo $e.message, "\n" }
while (1 < 2) { $x++; if ($x > 9) break }
if (2 < 1) echo "no\n"; else echo $x, "\n"
