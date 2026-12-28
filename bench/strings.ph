fn same($n) { $c = 0; $s = "abc" ~ 1; $t = $s; for ($i = 0; $i < $n; $i++) if ($s == $t) $c++; return $c }
fn length($n) { $c = 0; $s = "abc"; for ($i = 0; $i < $n; $i++) if ($s == "abcd") $c++; else $c += 2; return $c }
fn first($n) { $c = 0; $s = "xbc"; for ($i = 0; $i < $n; $i++) if ($s === "abc") $c++; else $c += 2; return $c }
fn last($n) { $c = 0; $s = "abc"; for ($i = 0; $i < $n; $i++) if ($s == "abd") $c++; else $c += 2; return $c }
fn digits($n) { $c = 0; $s = "123"; for ($i = 0; $i < $n; $i++) if ($s == "1234") $c++; else $c += 2; return $c }
fn element($n) { $c = 0; $a = ["type" => "user"]; for ($i = 0; $i < $n; $i++) if ($a["type"] == "admin") $c++; else $c += 2; return $c }
fn choose($n) { $c = 0; $ops = ["add", "sub", "multiply", "div"]; for ($i = 0; $i < $n; $i++) { $o = $ops[$i & 3]; if ($o == "add") $c++; elseif ($o == "multiply") $c += 2; elseif ($o == "sub") $c += 3; else $c += 4 } return $c }
foreach (["same" => fn() => same(5000000), "length" => fn() => length(5000000), "first" => fn() => first(5000000), "last" => fn() => last(5000000), "digits" => fn() => digits(5000000), "element" => fn() => element(5000000), "choose" => fn() => choose(5000000)] as $name => $f) {
    $t = clock(); $r = $f(); echo $name, " ", clock() - $t, " ", $r, "\n"
}
