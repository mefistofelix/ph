// Strings in loops: machine registers borrow them, whoever owns them must keep them, and nothing may leak.
fn swap($n) { $a = "a" ~ $n; $b = "b" ~ $n; for ($i = 0; $i < $n; $i++) { $t = $a; $a = $b; $b = $t } return [$a, $b, $t] }
fn last($l, $n) { $s = "own" ~ $n; for ($i = 0; $i < $n; $i++) { if ($s == "nothing") $i++; $s = $l[$i % 3] } $l = null; return $s }
fn leave($l, $n) { for ($i = 0; $i < $n; $i++) if ($l[$i % 3] == "z" ~ 1) return $i; else if ($l[$i % 3] === "c" && $i > 170) return $l[$i % 3]; return "end" }
fn until($l, $n) { $i = 0; do { $i++ } while ($l[$i] == "a"); return $i }
fn replace($l, $n) { $c = 0; for ($i = 0; $i < $n; $i++) { $s = $l[$i % 3]; if ($i % 50 == 49) $l[$i % 3] = "new" ~ $i; if ($s == "b") $c++ } return [$c, $s, $l] }
fn change($l, $n) { for ($i = 0; $i < $n; $i++) { $s = $l[$i % 3]; if ($i == 150) $l[1] = 7 } return [$s, $l] }
fn keys($k, $n) { for ($i = 0; $i < $n; $i++) { $h[$k[$i % 3]] += $i; $h[$i % 5] = $i } return $h }
fn hash($n) { $h = ["x" => "1", "y" => "2", 5 => "3"]; for ($r = 0; $r < $n; $r++) foreach ($h as $k => $v) { if ($k == "y") $c++; if ($v === "3") $d++ } return [$c, $d, $k, $v] }
fn list($l, $n) { for ($r = 0; $r < $n; $r++) foreach ($l as $k => $v) { if ($v == "b") { $at = $k; continue } if ($v == "c") break } return [$at, $k, $v] }
fn mixed($n) { $l = [1, 2, 3, "4", 5.5, 6]; for ($r = 0; $r < $n; $r++) foreach ($l as $v) $s += $v; return $s }
fn drop($n) { $s = ["array"]; for ($i = 0; $i < $n; $i++) if ($i == 180) { $s = $i; break } return $s }
fn twice($n) { $a = [1, 2, 3, 4]; for ($i = 0; $i < $n; $i++) { $j = $i & 3; $x = $a[$j]; if ($i % 7 == 0) $j = 0; $a[$j] = $x + 1 } return $a }
foreach ([0, 1, 60, 200, 400] as $n) {
    $l = ["a", "b" ~ "", "c"]
    foreach ([swap($n), last(["p" ~ $n, "q", "r"], $n), leave($l, $n), until(["a", "a", "b"], $n), replace($l, $n), change($l, $n), keys($l, $n), hash($n), list($l, $n), mixed($n), drop($n), twice($n)] as $i => $v) echo $i, " ", json($v), "\n"
}
