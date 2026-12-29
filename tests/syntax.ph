// syntax: parameters, match, switch, finally, constants, long texts
// syntax
fn sum(...$n) { $t = 0; foreach ($n as $x) $t += $x; return $t }
echo sum(), sum(1), sum(1, 2, 3), sum(...[4, 5], ...[6]), "\n";
fn who($name, $age = 3, $city = "Rome") { return "$name $age $city" }
echo who("a"), "|", who("b", city: "Paris"), "|", who(age: 9, name: "c"), "|", who(...["city": "X", "name": "d"]), "\n";
try { who("a", nope: 1) } catch (Error $e) { echo $e.type, " ", $e.message, "\n" }
try { who() } catch (Error $e) { echo $e.type, " ", $e.message, "\n" }
fn kind($x) { switch ($x) { case 1: case 2: return "few"; case "a": $r = "A"; break; default: $r = "other"; } return $r }
echo kind(1), kind(2), kind("a"), kind(7), "\n";
fn m($x) => match (true) { $x < 0 => "neg", $x == 0 => "zero", $x > 100 => throw error("TooBig", "no"), default => "pos" };
echo m(-1), m(0), m(5), "\n";
try { m(101) } catch (Error $e) { echo $e.type, "\n" }
try { echo match (5) { 1 => 2 } } catch (Error $e) { echo $e.type, ": ", $e.message, "\n" }
for ($i = 0; $i < 3; $i++) { for ($j = 0; $j < 3; $j++) { if ($j == 1) continue 2; if ($i == 2) break 2; echo "$i$j " } } echo "\n";
fn fin($k) { try { if ($k == 0) return "r"; if ($k == 1) throw "t"; foreach ([1, 2] as $q) { try { if ($k == 2) break; if ($k == 3) continue } finally { echo "[in $q]" } } return "end" } catch (Error $e) { return "caught " ~ $e.message } finally { echo "[fin $k]" } }
for ($i = 0; $i < 5; $i++) echo fin($i), "\n";
fn over() { try { return 1 } finally { return 2 } } echo over(), "\n";
const LIMIT = 10; const NAME = "x" ~ LIMIT; echo LIMIT + 1, NAME, PHP_INT_MAX, "\n";
echo 0b101, " ", 0o17, " ", 0xff, " ", 1_000, "\n";
$n = "w"; echo <<<END
  hello $n
    two {$n}
  END;
echo "\n", <<<'END'
raw $n
END, "\n";
var_dump((int)"12abc", (float)"1.5", (string)1.0, (bool)"0", (array)"x");
$f = strtoupper(...); echo $f("abc"), " ", 'ucfirst'("abc"), "\n";
$a = [3, 1, 2]; usort(ref $a, fn($x, $y) => $y - $x); print_r($a);
print_r(array_filter([1, 0, 2, null, 3])); echo json_encode(array_map(null, [1, 2], ["a", "b"])), json_encode(array_map(fn($a, $b) => $a * $b, [1, 2], [3, 4])), "\n";
$w = ["a": 1, "b": 2]; array_walk(ref $w, fn(ref $v, $k) { $v = "$k=$v" }); echo implode(",", $w), "\n";
echo json_encode([...[1, 2], ...["k": 3], 4]), "\n";

fn inc($x, ref $n = 5, $z = 1) { $n += $z; return "$x$n" }
$k = 1; echo inc("a"), inc("b", ref $k), $k, inc("c", ref $k, 10), $k, "\n";
fn bad(ref $q = [1]) { $q[] = 2; throw error("E", "x") }
try { bad() } catch (Error $e) { echo $e.message, "\n" } try { $l = [7]; bad(ref $l) } catch (Error $e) { echo $e.message, json_encode($l), "\n" }
echo mb_strtoupper("straße ὀδυσσεύς"), " ", mb_strtolower("ÀÉ"), " ", mb_convert_case("ÉCOLE d'été", MB_CASE_TITLE), " ", mb_substr("àèìòù", 1, 3), mb_strlen("àèì"), "\n";
fn last() { try { exit("bye\n") } catch (Error $e) { echo "never\n" } finally { echo "finally\n" } }
last();
echo "never\n";
