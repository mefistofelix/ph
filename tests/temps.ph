// Bit operations at their limits, mixed comparisons, and conditions on temporaries of every type.
$min = -9223372036854775807 - 1
foreach ([0, 1, -1, 5, $min, "6", 3.9, true, null] as $x) echo $x & 3, " ", $x | 8, " ", $x ^ -1, " ", $x << 1, " ", $x >> 1, " ", $x << 63, " ", $x >> 63, " ", $x << 64, " ", $x >> 64, " ", $x >> 1000, "\n"
foreach ([fn() => 1 << -1, fn() => 1 >> -1, fn() => "x" & 1, fn() => [] | 1, fn() => 1e300 & 1] as $f) try { echo $f(), "\n" } catch (Error $e) { echo $e["type"], ": ", $e["message"], "\n" }

$big = 9007199254740993
foreach ([[1, 1.0], [1, 1.5], [2, 1.5], [$big, 9007199254740992.0], [0, -0.0], [5, 1e999], [5, 1e999 - 1e999]] as [$i, $d]) {
    echo $i < $d ? 1 : 0, $i <= $d ? 1 : 0, $i > $d ? 1 : 0, $i >= $d ? 1 : 0, $i == $d ? 1 : 0, $i != $d ? 1 : 0, $i === $d ? 1 : 0, $i !== $d ? 1 : 0, $d < $i ? 1 : 0, $d >= $i ? 1 : 0
    $v = [$i < $d, $i <= $d, $i > $d, $i >= $d, $i == $d, $i != $d]
    echo " ", json_encode($v), "\n"
}

// Elements fetched for a condition: owned strings and arrays must be released, and stay usable in the array.
$s = "str" ~ 1
$a = [1, 2.5, $s, "", "0", [1, [2]], [], null, true, false, fn($q) => $q ~ $s, "k": ["n": ["deep" ~ 1]]]
for ($round = 0; $round < 3; $round++) {
    $c = 0
    foreach ($a as $k: $v) {
        if ($a[$k]) $c += 1; if (!$a[$k]) $c += 10; if ($a[$k] == $v) $c += 100
        if ($a[$k] === $a[$k]) $c += 1000; if ($a[$k] !== $v || $a[$k] != $a[$k]) $c += 100000
        if ($a[$k] == $s ~ "") $c += 10000; if ("str" ~ 1 == $a[$k]) $c += 10000
        $c += $a[$k] ? 0 : 1; while ($a[$k] && $k === 2) { break }
        if ($a["none"][$k] ?? $a[$k]) $c++
    }
    echo $c, " "
}
if ($a["k"]["n"][0] == "deep1") echo "deep "; if ($a["k"]["n"]) echo "arr "; if ($a["no"]["n"]) echo "no"; else echo "missing "
if ($t = $s ~ "x") echo $t, " "; if (($u = $a["k"]) == $a["k"]) echo count($u), " "; if ($w["p"] = $s ~ "y") echo $w["p"], " "
if ([$p, $q] = [$s ~ "1", $s ~ "2"]) echo $p, $q, " "
echo ($a[2] ?: "no"), " ", ($a[3] ?: $s ~ "!"), " ", ($a["zz"] ?: $a["k"]["n"][0]), " ", json_encode($a[5] ?: 0), " ", ($a[2] && $a[5] ? "both" : "no"), "\n"
fn make($n) { return "m" ~ $n }
fn find($list, $x) { foreach ($list as $k: $v) if (make($v) == $x) return make($k) ~ "!"; return null }
echo find([1, 2, 3], "m2"), " ", find([1], "z") ?? "none", " "
do { $n++ } while (make($n) != "m5" && make($n) < "m9"); echo $n, "\n"
echo json_encode($a[5]), json_encode($a["k"]), $a[2], $a[10]("z"), "\n"

fn sort_quick($a) {
    if (count($a) < 2) return $a
    $p = $a[0]; $l = []; $r = []
    for ($i = 1; $i < count($a); $i++) if ($a[$i] < $p) $l[] = $a[$i]; else $r[] = $a[$i]
    $out = sort_quick($l); $out[] = $p; foreach (sort_quick($r) as $v) $out[] = $v
    return $out
}
echo json_encode(sort_quick([3, 1.5, 2, 9, -1, 2.5])), json_encode(sort_quick(["pear", "apple", "fig" ~ "s", "apple"])), "\n"
// strings as numbers or as text
foreach ([["10", "1e1"], ["10", "9"], ["a", "b"], ["10", "9a"], [" 1", "1"], ["1", "01"], ["-1", "-1.0"], [".5", "0.5"], ["", "a"], ["", "0"], ["é", "e"], [":", "9"], ["INF", "1e999"], ["abc", "abc"]] as [$x, $y]) echo $x == $y ? "=" : "!", $x < $y ? "<" : "-", $x <=> $y, " "
echo "\n"
