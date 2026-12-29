// A comparison that jumps must agree with the same comparison used as a value, for every pair of values.
$inf = 1e999
$nan = $inf - $inf
$all = [null, false, true, 0, 1, -1, 1.5, $nan, $inf, "", "0", "1", "abc", [], [1, 2]]
$bad = 0; $n = 0; $yes = 0
foreach ($all as $a) foreach ($all as $b) {
    $v = $a == $b; $n++; if ($v) $yes++
    if ($a == $b) $x = true; else $x = false
    if (!($a == $b)) $y = false; else $y = true
    $z = $a == $b ? true : false
    $w = false; while ($a == $b) { $w = true; break }
    $d = 0; do { $d++; if ($d == 2) break } while ($a == $b)
    if ($v !== $x || $v !== $y || $v !== $z || $v !== $w || ($d == 2) !== $v) { $bad++; echo "== ", json_encode($a), " ", json_encode($b), "\n" }
    $v = $a != $b; $n++; if ($v) $yes++
    if ($a != $b) $x = true; else $x = false
    if (!($a != $b)) $y = false; else $y = true
    $z = $a != $b ? true : false
    $w = false; while ($a != $b) { $w = true; break }
    $d = 0; do { $d++; if ($d == 2) break } while ($a != $b)
    if ($v !== $x || $v !== $y || $v !== $z || $v !== $w || ($d == 2) !== $v) { $bad++; echo "!= ", json_encode($a), " ", json_encode($b), "\n" }
    $v = $a === $b; $n++; if ($v) $yes++
    if ($a === $b) $x = true; else $x = false
    if (!($a === $b)) $y = false; else $y = true
    $z = $a === $b ? true : false
    $w = false; while ($a === $b) { $w = true; break }
    $d = 0; do { $d++; if ($d == 2) break } while ($a === $b)
    if ($v !== $x || $v !== $y || $v !== $z || $v !== $w || ($d == 2) !== $v) { $bad++; echo "=== ", json_encode($a), " ", json_encode($b), "\n" }
    $v = $a !== $b; $n++; if ($v) $yes++
    if ($a !== $b) $x = true; else $x = false
    if (!($a !== $b)) $y = false; else $y = true
    $z = $a !== $b ? true : false
    $w = false; while ($a !== $b) { $w = true; break }
    $d = 0; do { $d++; if ($d == 2) break } while ($a !== $b)
    if ($v !== $x || $v !== $y || $v !== $z || $v !== $w || ($d == 2) !== $v) { $bad++; echo "!== ", json_encode($a), " ", json_encode($b), "\n" }
    $v = $a < $b; $n++; if ($v) $yes++
    if ($a < $b) $x = true; else $x = false
    if (!($a < $b)) $y = false; else $y = true
    $z = $a < $b ? true : false
    $w = false; while ($a < $b) { $w = true; break }
    $d = 0; do { $d++; if ($d == 2) break } while ($a < $b)
    if ($v !== $x || $v !== $y || $v !== $z || $v !== $w || ($d == 2) !== $v) { $bad++; echo "< ", json_encode($a), " ", json_encode($b), "\n" }
    $v = $a <= $b; $n++; if ($v) $yes++
    if ($a <= $b) $x = true; else $x = false
    if (!($a <= $b)) $y = false; else $y = true
    $z = $a <= $b ? true : false
    $w = false; while ($a <= $b) { $w = true; break }
    $d = 0; do { $d++; if ($d == 2) break } while ($a <= $b)
    if ($v !== $x || $v !== $y || $v !== $z || $v !== $w || ($d == 2) !== $v) { $bad++; echo "<= ", json_encode($a), " ", json_encode($b), "\n" }
    $v = $a > $b; $n++; if ($v) $yes++
    if ($a > $b) $x = true; else $x = false
    if (!($a > $b)) $y = false; else $y = true
    $z = $a > $b ? true : false
    $w = false; while ($a > $b) { $w = true; break }
    $d = 0; do { $d++; if ($d == 2) break } while ($a > $b)
    if ($v !== $x || $v !== $y || $v !== $z || $v !== $w || ($d == 2) !== $v) { $bad++; echo "> ", json_encode($a), " ", json_encode($b), "\n" }
    $v = $a >= $b; $n++; if ($v) $yes++
    if ($a >= $b) $x = true; else $x = false
    if (!($a >= $b)) $y = false; else $y = true
    $z = $a >= $b ? true : false
    $w = false; while ($a >= $b) { $w = true; break }
    $d = 0; do { $d++; if ($d == 2) break } while ($a >= $b)
    if ($v !== $x || $v !== $y || $v !== $z || $v !== $w || ($d == 2) !== $v) { $bad++; echo ">= ", json_encode($a), " ", json_encode($b), "\n" }
}
echo $n, " ", $yes, " ", $bad, "\n"
// constants on the right
foreach ([$nan, 1, 2, 3, "2", "x", null] as $a) echo $a < 2 ? "a" : "-", $a <= 2 ? "b" : "-", $a > 2 ? "c" : "-", $a >= 2 ? "d" : "-", $a == "2" ? "e" : "-", $a === 2 ? "f" : "-", $a !== null ? "g" : "-", !($a < 2) ? "h" : "-", " "
echo "\n"
// && || ! together, with side effects: only the needed sides run
fn t($v, $name) { echo $name; return $v }
foreach ([0, 1] as $a) foreach ([0, 1] as $b) foreach ([0, 1] as $c) {
    if (t($a, "a") && (t($b, "b") || !t($c, "c"))) echo "+"; else echo "-"
    if (!(t($a, "a") || t($b, "b")) || t($c, "c") && true) echo "+"; else echo "-"
    $v = $a && ($b || !$c); $w = !($a || $b) || $c && true
    if ($a == 1 && ($b == 1 || !($c == 1))) $x = true; else $x = false
    if (!($a == 1 || $b == 1) || $c == 1 && true) $y = true; else $y = false
    echo $v === $x && $w === $y ? "= " : "DIFFERENT "
}
echo "\n"
// constant conditions, temporaries that own memory, continue
while (true) { $k++; if ($k > 5) break; if ($k % 2) continue; echo $k }
for (;;) { if (++$k >= 9) break }
if (false) echo "no"; if (!false || t(1, "no")) echo " yes "
do { $k-- } while (false)
$words = ["b", "a", "c"]
for ($i = 0; $i < count($words); $i++) if ($words[$i] < "b" ~ "") echo $words[$i], $i; elseif ($words[$i] ~ "x" == "cx") echo "c!"
echo " ", $k, " ", 1 <=> 2, 2 <=> 1, $nan <=> 1, "\n"
