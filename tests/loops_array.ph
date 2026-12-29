// Loops on array elements: reading, writing, appending, matrices, foreach; and every way of leaving them.
fn total($a, $n) { $s = 0; for ($i = 0; $i < $n; $i++) $s += $a[$i]; return $s }
fn squares($n) { $a = []; for ($i = 0; $i < $n; $i++) $a[] = $i * $i; return $a }
fn indexed($n) { $a = []; for ($i = 0; $i < $n; $i++) $a[$i] = $i * 0.5; return $a }
fn backward($n) { $a = []; for ($i = $n; $i > 0; $i--) $a[$i] = $i; return $a }
fn gap($a, $n) { for ($i = 0; $i < $n; $i++) { $a[$i] = $i; if ($i == 300) unset($a[$i]) } return $a }
fn add($a, $n) { for ($i = 1; $i < $n; $i++) $a[$i] += $a[$i - 1]; return $a }
fn flags($n) { $a = []; for ($i = 0; $i < $n; $i++) $a[] = true; for ($i = 0; $i < $n; $i += 3) $a[$i] = false; $c = 0; for ($i = 0; $i < $n; $i++) if ($a[$i]) $c++; return [$c, $a[0], $a[1]] }
fn matrix($n) { $m = []; for ($i = 0; $i < $n; $i++) for ($j = 0; $j < $n; $j++) $m[$i][$j] = $i * $j + 1; return $m }
fn mul($a, $b, $n) { $c = []; for ($i = 0; $i < $n; $i++) for ($j = 0; $j < $n; $j++) { $s = 0; for ($k = 0; $k < $n; $k++) $s += $a[$i][$k] * $b[$k][$j]; $c[$i][$j] = $s } return $c }
fn each($a) { $s = 0; $k = 0; foreach ($a as $v) { if ($v == 13) continue; $s += $v; $k++ } return [$s, $k] }
fn keyed($a) { $s = 0; foreach ($a as $k: $v) $s += $k * $v; return [$s, $k, $v] }
fn first($a, $x) { foreach ($a as $k: $v) if ($v > $x) return $k; return -1 }
fn shared($a, $n) { $b = $a; for ($i = 0; $i < $n; $i++) $b[$i] = -1; return [total($a, $n), total($b, $n)] }
fn during($a) { $n = 0; foreach ($a as $k: $v) { $a[$k] = $v + 1; $n += $v } return [$n, total($a, 100)] }
fn owned($n) { $a = []; for ($i = 0; $i < $n; $i++) $a[] = "s" ~ $i; for ($i = 0; $i < $n; $i++) $a[$i] = $i; return total($a, $n) }
fn typed($a, $n) { $t = 0; for ($i = 0; $i < $n; $i++) { $x = $a[$i]; if ($x) $t++ } return [$t, $x] }
fn copyout($a, $n) { $b = []; for ($i = 0; $i < $n; $i++) $b[$n - 1 - $i] = $a[$i]; for ($i = 0; $i < $n; $i++) $b[$i] = $a[$i]; return $b }
fn failing($a, $n) { $i = 0; $x = 1; try { while ($i < $n) { $x = 100 / ($a[$i] - 70); $a[$i] = $x; $i++ } } catch (Error $e) { return [$i, $x, $e["message"], $a[$i - 1]] } return $i }
fn into($n) { $x = 5; $i = 0; try { while ($i < $n) { $i++; if ($i == 200) $x[$i] = 1 } } catch (Error $e) { return [$i, $e["message"]] } return $i }
fn sort3($a, $n) { for ($i = 1; $i < $n; $i++) { $x = $a[$i]; for ($j = $i - 1; $j >= 0 && $a[$j] > $x; $j--) $a[$j + 1] = $a[$j]; $a[$j + 1] = $x } return $a }
$ints = squares(400); $flts = indexed(400); $s = 0
$mix = []; for ($i = 0; $i < 400; $i++) $mix[] = $i % 7 == 3 ? $i * 0.25 : $i
$odd = $ints; $odd[390] = "12"; $odd[391] = null; $odd[392] = true; $txt = $ints; $txt[200] = "abc" ~ $s
$holes = $ints; unset($holes[250]); unset($holes[60]); $hash = ["a": 1, "b": 2.5]; for ($i = 0; $i < 300; $i++) $hash["k" ~ $i] = $i
foreach ([$ints, $flts, $mix, $holes, $hash, backward(300), $odd] as $i: $a) {
    echo $i, " ", json_encode([total($a, 395), total($a, 600)]), " ", json_encode(each($a)), " ", first($a, 1000), " ", json_encode(typed($a, 380)), "\n"
    if ($i != 4) echo json_encode(keyed($a)), " ", json_encode(during($a)), " ", json_encode(shared($a, 390)), " ", total(add($a, 380), 380), " ", total(copyout($a, 200), 200), "\n"
}
echo json_encode(squares(130)), json_encode(indexed(130)), json_encode(backward(70)), json_encode(gap([], 310)), json_encode(gap([1, 2, 3], 60)), "\n"
echo json_encode([flags(1), flags(500), owned(120), failing($ints, 300), failing([70], 1), failing($flts, 300), into(300)]), "\n"
$m = matrix(60); $p = mul($m, $m, 60); echo json_encode($p[59]), json_encode($p[7]), json_encode(mul([[1, 2.5], [3, 4]], [[0.5, 1], [1, 2]], 2)), "\n"
try { echo total($txt, 400) } catch (Error $e) { echo $e["message"], "\n" }
$r = []; $x = 7; for ($i = 0; $i < 300; $i++) { $x = ($x * 1103 + 12345) % 65536; $r[] = $x } echo json_encode(sort3($r, 300)), "\n"
$r[5] = 0.5; $r[100] = -3.25; echo total(sort3($r, 300), 300), " ", json_encode([total("0123456789", 60), total(null, 60)]), "\n"
// Between two indexes, keys that are not literals, returns with open loops, rows shared and changed.
fn between($m, $n) { $s = 0; for ($i = 0; $i < $n; $i++) for ($j = 0; $j < 5; $j++) $s += $m[$i][$j + 1] - $m[($i + 3) % $n][$j * 2 % 7]; return $s }
fn table($n) { $p = ["x": 1, "y": 2.5, "z": "k" ~ $n]; for ($i = 0; $i < $n; $i++) { $p["x"] = $p["x"] + $i; $p["y"] += 0.5; $p["new"] = $i; if ($i == 150) $p["x"] = "7" } return $p }
fn inside($a, $x) { foreach ($a as $k: $v) foreach ($a as $j: $w) if ($v ~ $w == $x) return [$k, $j]; return null }
fn words($n) { $c = []; $w = ["a", "bb", "abcdefgh", "abcdefghi", "abcdefghj", "10", "1e1"]; $s = 0; for ($i = 0; $i < $n; $i++) { $k = $w[$i % 7]; $c[$k] += 1; if ($k == "abcdefghi") $s++; if ($k === "10") $s += 10; if ($k == "1e1") $s += 100 } return [$c, $s] }
fn compare($s, $n) { $r = 0; for ($i = 0; $i < $n; $i++) { if ($s == "abc") $r += 1; if ($s != "abd") $r += 2; if ($s === "10") $r += 4; if ($s == "1e1") $r += 8; if ($s !== "abcdefghij") $r += 16 } return $r }
fn deep($n, $a) { if ($n == 0) throw error("Deep", "x" ~ $a[0]); foreach ($a as $v) { $t = "t" ~ $n ~ $v; deep($n - 1, [$t]) } return 1 }
fn many($n) { return $n < 2 ? ["v" ~ $n] : many($n - 1) }
$wide = []; for ($i = 0; $i < 90; $i++) $wide[] = [$i, $i * 2, $i + 1, $i - 1, 5, 6, 7]
echo json_encode([between($wide, 90), table(100), table(300), inside(["a", "b", "c", "d"], "cb"), words(700)]), "\n"
foreach (["abc", "ab" ~ "d", "10", "1" ~ "0", "", "abcdefghij", "abcdefghi" ~ "j", "abcdefghik", 10] as $s) echo compare($s, 200), " "
try { deep(40, ["q"]) } catch (Deep $e) { echo $e["message"], "\n" }
echo json_encode(many(100)), count(many(50000)), "\n"
$h = []; for ($i = 0; $i < 3000; $i++) { $h[$i * 4096] = $i; $h[-$i * 65536] = $i; $h["k" ~ $i] = $i } for ($i = 0; $i < 3000; $i += 2) unset($h[$i * 4096]); $s = 0; foreach ($h as $k: $v) $s += $v; echo count($h), " ", $s, " ", $h[4096], json_encode($h[8192]), "\n"
// The second index is computed where the first one was; the inner array is sometimes missing, or not numbers.
fn again($m, $n) { $s = 0; for ($i = 0; $i < $n; $i++) $s += $m[$i % 32][$i % 3]; return $s }
fn thrice($m, $n) { $s = 0; for ($i = 0; $i < $n; $i++) { $j = $i % 4; $s += $m[$j][$i % 3 + 1][$i & 1] + $m[$i & 3][$j][1] } return $s }
$rows = []; for ($i = 0; $i < 32; $i++) $rows[] = [$i, $i % 5 == 0 ? 0.5 : $i * 100, $i * 10000]
$cube = []; for ($i = 0; $i < 4; $i++) for ($j = 0; $j < 4; $j++) $cube[$i][$j] = [$i * 10 + $j, $i == 2 ? 0.25 : $j]
echo json_encode([again($rows, 500), thrice($cube, 500)]), " "; $rows[9] = 5; $rows[20][1] = null; unset($rows[31]); echo again($rows, 500), "\n"
fn store($a, $n) { $p = []; for ($i = 0; $i < $n; $i++) $p[$i] = $a; return $p }
fn nulls($n) { $p = []; for ($i = 0; $i < $n; $i++) $p[] = null; for ($i = 0; $i < $n; $i += 2) $p[$i] = false; return $p }
echo json_encode([store(1, 60)[59], store(null, 160)[159], store(true, 160)[159], store("s", 160)[159], nulls(130)[128], nulls(130)[129]]), "\n"
