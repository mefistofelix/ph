// Equality of strings: every pair, as a value and as a jump, from variables, constants and temporaries.
$all = ["", "0", "1", "10", "1e1", "10.0", " 10", "010", "+10", "-0", "0.0", ".5", "0.5", "abc", "abd", "abcd", "b", "ABC", "1x", "x1", ":", "9", "INF", "é", "a\0b", "a\0c", "a", "long string number one", "long string number two"]
$n = 0; $eq = 0; $id = 0; $bad = 0
foreach ($all as $i: $a) foreach ($all as $j: $b) {
    $w = "" ~ $b // same text, another block
    foreach ([$b, $w] as $c) {
        $v = [$a == $c, $a != $c, $a === $c, $a !== $c]
        if ($a == $c) $x = [true, false]; else $x = [false, true]
        if ($a === $c) { $x[] = true; $x[] = false } else { $x[] = false; $x[] = true }
        if ($all[$i] == $c) $y = [true]; else $y = [false]
        if ($a != $all[$j] ~ "") $y[] = true; else $y[] = false
        if ($all[$i] === $all[$j]) $y[] = true; else $y[] = false
        if ($a ~ "" !== $c ~ "") $y[] = true; else $y[] = false
        $n++; if ($v[0]) $eq++; if ($v[2]) $id++
        if ($v !== $x || $v !== $y || $v[0] === $v[1] || $v[2] === $v[3] || $v[2] !== ($i == $j)) { $bad++; echo json_encode($a), " ", json_encode($c), json_encode([$v, $x, $y]), "\n" }
    }
}
echo $n, " ", $eq, " ", $id, " ", $bad, "\n"
foreach (["10", "abc", "", "1e1", "abcd", "xbc", null, 10, 0] as $s) echo $s == "abc" ? "a" : "-", $s != "abc" ? "b" : "-", $s === "abc" ? "c" : "-", $s == "10" ? "d" : "-", $s === "10" ? "e" : "-", $s !== "" ? "f" : "-", $s == "" ? "g" : "-", " "
echo "\n"
// A temporary decided without reading must be released: the call right after reuses its register.
fn id($x) { return $x }
fn owned($n) { return "own" ~ $n }
for ($k = 0; $k < 3; $k++) {
    if (owned($k) == "other") echo id("no"); else echo id("a")
    if (owned($k) != "other") echo id("b")
    if (owned($k) === "x") echo id("no"); else echo id("c")
    if ("x" ~ $k !== owned($k)) echo id("d")
    if ("x" == owned($k)) echo id("no"); else echo id("e")
    if ("" ~ $k ~ "x" == owned($k) ~ "y") echo id("no"); else echo id("f")
    echo owned($k) == "z" ? id("no") : id("g"), " "
}
echo "\n"
// == between strings compares the text, also past the first 8 bytes and inside arrays; against a number it converts
fn at($n, $i) { $s = ""; for ($j = 0; $j < $n; $j++) $s ~= $j == $i ? "X" : "a"; return $s }
fn equal_in_loop($a, $b, $n) { $c = 0; for ($i = 0; $i < $n; $i++) if ($a == $b) $c++; else $c += 1000; return $c }
$bad = 0; for ($n = 0; $n < 40; $n++) { $a = at($n, -1); for ($i = -1; $i < $n; $i++) { $b = at($n, $i); if (($a == $b) !== ($i < 0) || ($a != $b) !== ($i >= 0) || ($a === $b) !== ($i < 0)) $bad++ } }
echo $bad, " ", equal_in_loop(at(30, -1), at(30, -1), 200), " ", equal_in_loop(at(30, -1), at(30, 29), 200), " ", equal_in_loop("10", "1e1", 200), " ", equal_in_loop("10", 10, 200), "\n"
echo "10" == "10.0" ? "y" : "n", "10" == 10.0 ? "y" : "n", "0" == "" ? "y" : "n", ["10"] == ["1e1"] ? "y" : "n", ["10"] == [10] ? "y" : "n", ["a": [1, "b"], "c": 2] == ["c": "2", "a": [1.0, "b"]] ? "y" : "n", ["a": 1] == ["b": 1] ? "y" : "n", [null] == [""] ? "y" : "n", "\n"
