// The same texts in every way there is to sort them: the output is that of PHP
fn show($a) { $h = ""; foreach ($a as $k: $v) $h = $h ~ $k ~ "=" ~ $v ~ ";"; return strlen($h) < 200 ? $h : md5($h) }
fn ways($a, $n) {
    foreach ([0, 2, 10, 1, 6] as $f) {
        $x = $a; sort(ref $x, $f); $y = $a; rsort(ref $y, $f); $z = $a; asort(ref $z, $f); $w = $a; arsort(ref $w, $f);
        echo $n, " ", $f, "\n  ", show($x), "\n  ", show($y), "\n  ", show($z), "\n  ", show($w), "\n";
    }
    $k = []; foreach ($a as $i: $v) $k["" ~ $v] = $i;
    $x = $k; ksort(ref $x); $y = $k; krsort(ref $y); $z = $k; ksort(ref $z, 2); echo "  ", show($x), "\n  ", show($y), "\n  ", show($z), "\n";
}
ways(["b", "a", "", "abcdefgh", "abcdefghi", "abcdefg", "abcdefgh", "\xff", "z", "B", "a"], "short");
ways(["10", "9", "010", "-3", "9223372036854775807", "-9223372036854775808", "0", "10"], "whole");
ways(["10", "9", "9.5", "1e1", "-3"], "numbers");
ways([5, -7, 0, 5, 9223372036854775807, -9223372036854775807], "ints");
$l = []; $m = []; $n = []; $x = 7;
for ($i = 0; $i < 3000; $i++) { $x = ($x * 1103515245 + 12345) % 2147483648; $l[] = "/usr/share/" ~ $x % 1000; $m[] = "k" ~ $x; $n[] = "" ~ $x % 5000 }
ways($l, "same beginning"); ways($m, "names"); ways($n, "many whole");
