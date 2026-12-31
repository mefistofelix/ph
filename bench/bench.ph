// The programs of `task bench`. bench.lua, bench.js and bench.php do the same things, each as it is done there.
//   bench.ph "mix lib" 10             each program of those groups 10 times in one process: its name, its microseconds, its result
//   bench.ph web port threads seconds certificate   the server
//   bench.ph ready port                              waits for a server
//   bench.ph ws port seconds                         messages in a second that a server sends back: 64 connections, one message at a time on each

// ---- mix
fn mix_loop() { $s = 0; for ($i = 0; $i < 20000000; $i++) $s += $i % 7; return $s }
fn mix_sieve($n) { $a = []; for ($i = 0; $i <= $n; $i++) $a[] = true; for ($i = 2; $i * $i <= $n; $i++) if ($a[$i]) for ($j = $i * $i; $j <= $n; $j += $i) $a[$j] = false; $c = 0; for ($i = 2; $i <= $n; $i++) if ($a[$i]) $c++; return $c }
fn mix_hash($n) { $h = []; for ($i = 0; $i < $n; $i++) $h["k" ~ $i % 1000] += $i; $s = 0; foreach ($h as $k: $v) $s += $v; return $s }
fn mix_text($n) { $s = ""; for ($i = 0; $i < $n; $i++) $s ~= "ab"; return strlen($s) }

// ---- array
fn array_read($n) { $a = []; for ($i = 0; $i < 1000; $i++) $a[] = $i; $s = 0; for ($r = 0; $r < $n; $r++) for ($i = 0; $i < 1000; $i++) $s += $a[$i]; return $s }
fn array_write($n) { $a = []; for ($i = 0; $i < 1000; $i++) $a[] = $i; for ($r = 0; $r < $n; $r++) for ($i = 0; $i < 1000; $i++) $a[$i] = $a[$i] + 1; return $a[7] }
fn array_append($n) { $c = 0; for ($r = 0; $r < $n; $r++) { $a = []; for ($i = 0; $i < 1000; $i++) $a[] = $i; $c += count($a) } return $c }
fn array_each($n) { $a = range(1, 1000); $s = 0; for ($r = 0; $r < $n; $r++) foreach ($a as $v) $s += $v; return $s }
fn array_matrix($n) { $a = []; $b = []; for ($i = 0; $i < $n; $i++) for ($j = 0; $j < $n; $j++) { $a[$i][$j] = $i + $j * 0.5; $b[$i][$j] = $i - $j } $t = 0; for ($i = 0; $i < $n; $i++) for ($j = 0; $j < $n; $j++) { $s = 0; for ($k = 0; $k < $n; $k++) $s += $a[$i][$k] * $b[$k][$j]; $t += $s } return $t }
fn array_sieve($n) { $a = []; for ($i = 0; $i <= $n; $i++) $a[] = true; for ($i = 2; $i * $i <= $n; $i++) if ($a[$i]) for ($j = $i * $i; $j <= $n; $j += $i) $a[$j] = false; $c = 0; for ($i = 2; $i <= $n; $i++) if ($a[$i]) $c++; return $c }
fn array_small_sieve($r) { $c = 0; for ($i = 0; $i < $r; $i++) $c += array_sieve(20000); return $c }
fn array_record($n) { $p = ["x": 1, "y": 2, "z": 3]; $s = 0; for ($i = 0; $i < $n; $i++) { $p["x"] = $p["y"] + $i; $s += $p["x"] + $p["z"] } return $s }
fn array_strings($n) { $h = []; for ($i = 0; $i < 1000; $i++) $k[] = "key" ~ $i; for ($r = 0; $r < $n; $r++) for ($i = 0; $i < 1000; $i++) $h[$k[$i]] = $i; return count($h) }
fn array_sparse($n) { $h = []; for ($i = 0; $i < $n; $i++) $h[$i * 1024] = $i; $s = 0; for ($i = 0; $i < $n; $i++) $s += $h[$i * 1024]; return $s }
fn array_random($n) { $h = []; $x = 1; for ($i = 0; $i < $n; $i++) { $x = ($x * 1103515245 + 12345) & 1073741823; $h[$x] = $i } return count($h) }
fn array_mixed($n) { $h = ["name": 1]; for ($i = 0; $i < $n; $i++) { $h[] = $i; if ($i % 4 == 0) $h["k" ~ $i] = $i } $s = 0; foreach ($h as $k: $v) $s += $v; return $s }

// ---- branch
fn branch_ints($n) { $c = 0; for ($i = 0; $i < $n; $i++) { if ($i < 5000000) $c++; if ($i >= 9000000) $c++; if ($i == 77) $c++ } return $c }
fn branch_logic($n) { $c = 0; for ($i = 0; $i < $n; $i++) if ($i > 100 && $i < 9000000 || $i == 5) $c++; return $c }
fn branch_floats($n) { $c = 0; $x = 0.0; while ($x < $n) { if ($x > 5e6) $c++; $x += 1.0 } return $c }
fn branch_collatz($n) { $m = 0; for ($i = 1; $i < $n; $i++) { $x = $i; $s = 0; while ($x != 1) { $x = $x & 1 ? 3 * $x + 1 : $x >> 1; $s++ } if ($s > $m) $m = $s } return $m }
fn branch_strings($n) { $c = 0; $s = "abc"; for ($i = 0; $i < $n; $i++) if ($s == "abd") $c++; else $c += 2; return $c }
fn branch_bits($n) { $h = 1; for ($i = 0; $i < $n; $i++) $h = (($h << 5) ^ ($h >> 3) ^ $i) & 0xffffff; return $h }
fn branch_mixed($n) { $c = 0; $lim = 5e6; for ($i = 0; $i < $n; $i++) if ($i < $lim) $c++; return $c }
fn branch_fill($n) { $x = 42; for ($i = 0; $i < $n; $i++) { $x = ($x * 1103515245 + 12345) & 0x7fffffff; $a[] = $x } return $a }
fn branch_largest($n) { $a = branch_fill(1000); $m = 0; for ($r = 0; $r < $n; $r++) for ($i = 0; $i < 1000; $i++) if ($a[$i] > $m) $m = $a[$i]; return $m }
fn branch_insertion($n) { $a = branch_fill($n); for ($i = 1; $i < $n; $i++) { $x = $a[$i]; $j = $i - 1; while ($j >= 0 && $a[$j] > $x) { $a[$j + 1] = $a[$j]; $j-- } $a[$j + 1] = $x } return $a[0] }

// ---- strings
fn strings_same($n) { $c = 0; $s = "abc" ~ 1; $t = $s; for ($i = 0; $i < $n; $i++) if ($s == $t) $c++; return $c }
fn strings_length($n) { $c = 0; $s = "abc"; for ($i = 0; $i < $n; $i++) if ($s == "abcd") $c++; else $c += 2; return $c }
fn strings_first($n) { $c = 0; $s = "xbc"; for ($i = 0; $i < $n; $i++) if ($s === "abc") $c++; else $c += 2; return $c }
fn strings_last($n) { $c = 0; $s = "abc"; for ($i = 0; $i < $n; $i++) if ($s == "abd") $c++; else $c += 2; return $c }
fn strings_digits($n) { $c = 0; $s = "123"; for ($i = 0; $i < $n; $i++) if ($s == "1234") $c++; else $c += 2; return $c }
fn strings_element($n) { $c = 0; $a = ["type": "user"]; for ($i = 0; $i < $n; $i++) if ($a["type"] == "admin") $c++; else $c += 2; return $c }
fn strings_choose($n) { $c = 0; $ops = ["add", "sub", "multiply", "div"]; for ($i = 0; $i < $n; $i++) { $o = $ops[$i & 3]; if ($o == "add") $c++; elseif ($o == "multiply") $c += 2; elseif ($o == "sub") $c += 3; else $c += 4 } return $c }

// ---- arith
fn arith_divide($n) { $s = 0; for ($i = 1; $i <= $n; $i++) $s += $i / 3; return $s }
fn arith_exact($n) { $s = 0; for ($i = 0; $i < $n; $i += 4) $s += $i / 4; return $s }
fn arith_scale($n) { $s = 0; for ($i = 0; $i < $n; $i++) $s += $i * 0.5 - 1; return $s }
fn arith_square($n) { $s = 0.0; for ($i = 0; $i < $n; $i++) { $x = $i * 0.001; $s += $x ** 2 + $i ** 2 } return $s }
fn arith_cube($n) { $s = 0; for ($i = 0; $i < $n; $i++) $s += ($i % 1000) ** 3; return $s }
fn arith_mandel($n) { $t = 0; for ($y = 0; $y < $n; $y++) for ($x = 0; $x < $n; $x++) { $cr = 2 * $x / $n - 1.5; $ci = 2 * $y / $n - 1; $r = 0; $i = 0; $k = 0; while ($k < 50 && $r * $r + $i * $i < 4) { $q = $r * $r - $i * $i + $cr; $i = 2 * $r * $i + $ci; $r = $q; $k++ } $t += $k } return $t }

// ---- fib
fn fib($n) { return $n < 2 ? $n : fib($n - 1) + fib($n - 2) }

// ---- types
memdef M3 { double x, y, z; }
typedef P = M3
typedef U
fn P.sum() => $this.x + $this.y + $this.z
fn U.sum() => $this.x + $this.y + $this.z
fn U.inc() { $this.x += 1 }
fn types_sum($p) => $p.x + $p.y + $p.z
fn types_inc(ref $p) { $p.x += 1 }
fn types_fields($p, $n) { $s = 0; for ($i = 0; $i < $n; $i++) { $p.x = $p.y + $i; $s += $p.x + $p.z } return $s }
fn types_calls($p, $n) { $s = 0; for ($i = 0; $i < $n; $i++) $s += types_sum($p); return $s }
fn types_methods($p, $n) { $s = 0; for ($i = 0; $i < $n; $i++) $s += $p.sum(); return $s }
fn types_refs($p, $n) { for ($i = 0; $i < $n; $i++) types_inc(ref $p); return $p.x }
fn types_writers($p, $n) { for ($i = 0; $i < $n; $i++) $p.inc(); return $p.x }
fn types_grid($n) { $a: P[1000]; for ($r = 0; $r < $n; $r++) for ($i = 0; $i < 1000; $i++) $a[$i].x = $a[$i].y + $i; return $a[999].x }
fn types_grid_array($n) { for ($i = 0; $i < 1000; $i++) $a[] = ["x": 0.0, "y": 0.0, "z": 0.0]; for ($r = 0; $r < $n; $r++) for ($i = 0; $i < 1000; $i++) $a[$i].x = $a[$i].y + $i; return $a[999].x }

// ---- names: the ways to go through records
fn Array.area() => $this.w * $this.h
fn names_path($l, $n) { $s = 0.0; for ($r = 0; $r < $n; $r++) for ($i = 0; $i < 1000; $i++) $s += $l[$i].x * $l[$i].w + $l[$i].y * $l[$i].h; return $s }
fn names_variable($l, $n) { $s = 0.0; for ($r = 0; $r < $n; $r++) for ($i = 0; $i < 1000; $i++) { $p = $l[$i]; $s += $p.x * $p.w + $p.y * $p.h } return $s }
fn names_each($l, $n) { $s = 0.0; for ($r = 0; $r < $n; $r++) foreach ($l as $p) $s += $p.x * $p.w + $p.y * $p.h; return $s }
fn names_method($l, $n) { $s = 0.0; for ($r = 0; $r < $n; $r++) foreach ($l as $p) $s += $p.area(); return $s }
fn names_nested($l, $n) { $s = 0.0; for ($r = 0; $r < $n; $r++) foreach ($l as $p) { $q = $p.pos; $s += $q.x * $q.y + $p.x } return $s }
fn names_filter($l, $n) { $c = 0; for ($r = 0; $r < $n; $r++) foreach ($l as $p) if ($p.x > 500 && $p.kind == "a") $c++; return $c }

// ---- layout: records in memory as C has them, and the same ones in arrays
memdef Part { double x, y, vx, vy; int alive; }
memdef V3 { double x, y, z; }
memdef Px { uint8_t r, g, b, a; }
memdef Nums { double v[1000]; }
memdef Body { V3 pos, vel; double mass; }
fn layout_particles($l, $n) { for ($r = 0; $r < $n; $r++) for ($i = 0; $i < 1000; $i++) { $l[$i].x += $l[$i].vx * 0.01; $l[$i].y += $l[$i].vy * 0.01; if ($l[$i].x > 50) $l[$i].x = 0.0 } return $l[999].x + $l[999].y }
fn layout_pixels($l, $n) { $s = 0; for ($r = 0; $r < $n; $r++) for ($i = 0; $i < 1000; $i++) { $l[$i].r = $l[$i].g + $i % 100; $s += $l[$i].r + $l[$i].b } return $s }
fn layout_bodies($l, $n) { $e = 0; for ($r = 0; $r < $n; $r++) for ($i = 0; $i < 1000; $i++) { $l[$i].pos.x += $l[$i].vel.x * 0.5; $e += $l[$i].mass * $l[$i].pos.x } return $e }
fn layout_numbers($l, $n) { for ($r = 0; $r < $n; $r++) for ($i = 0; $i < 1000; $i++) $l[$i] += $i; return $l[999] }
fn layout_numbers_in($l, $n) { for ($r = 0; $r < $n; $r++) for ($i = 0; $i < 1000; $i++) $l.v[$i] += $i; return $l.v[999] }
fn layout_create($n) { $s = 0; for ($i = 1; $i <= $n; $i++) { $p: V3 = ["x": $i, "y": 2, "z": 3]; $s += $p.x + $p.y + $p.z } return $s }
fn layout_create_array($n) { $s = 0; for ($i = 1; $i <= $n; $i++) { $p = ["x": $i, "y": 2, "z": 3]; $s += $p.x + $p.y + $p.z } return $s }
fn layout_keep($n) { $l: V3[300000]; for ($i = 0; $i < $n; $i++) { $l[$i].x = $i; $l[$i].y = 2; $l[$i].z = 3 } return count($l) }
fn layout_keep_array($n) { $l = []; for ($i = 0; $i < $n; $i++) $l[] = ["x": $i, "y": 2, "z": 3]; return count($l) }

// ---- ffi: tests/ffi.c
require "../tests/ffi.h" as C
fn ffi_int($c, $n) { $s = 0; for ($i = 0; $i < $n; $i++) $s += $c.tiny($i); return $s }
fn ffi_many($c, $n) { $s = 0; for ($i = 0; $i < $n; $i++) $s += $c.mix(1, 2, 3, $i, 5, 6, 7, 8, 9, 10, 11, 12, 13); return $s }
fn ffi_handle($c, $n) { $h = $c.hidden_new(3); $s = 0; for ($i = 0; $i < $n; $i++) $s += $c.hidden_get($h); $c.hidden_free($h); return $s }
fn ffi_struct_ref($c, $n) { $p: C.Point = [0, 0]; for ($i = 0; $i < $n; $i++) $c.move(ref $p, 1, 2); return $p.x + $p.y }
fn ffi_struct_value($c, $n) { $p: C.Point = [1, 2]; $s = 0; for ($i = 0; $i < $n; $i++) $s += $c.middle($p, $p).x; return $s }
fn ffi_string_out($c, $n) { $s = 0; for ($i = 0; $i < $n; $i++) $s += strlen($c.greet("you")); return $s }
fn ffi_list($c, $n) { $l: C.Point[1000]; for ($i = 0; $i < 1000; $i++) { $l[$i].x = $i; $l[$i].y = 1 } $s = 0; for ($i = 0; $i < $n; $i++) $s += $c.total($l, 1000); return $s }
fn ffi_list_array($c, $n) { for ($i = 0; $i < 1000; $i++) $l[] = ["x": $i, "y": 1]; $s = 0; for ($i = 0; $i < $n; $i++) $s += $c.total($l, 1000); return $s }

// ---- async: coroutines
fn async_nop() {}
fn async_turns($k) { for ($i = 0; $i < $k; $i++) sleep(0); }
fn async_nap() { sleep(0.01); }
fn async_wait($n) { for ($i = 0; $i < $n; $i++) { $t = runco async_nop(); $t.wait() } return $n }
fn async_all($n, $k) { $a = []; for ($i = 0; $i < $n; $i++) $a[] = runco async_turns($k); foreach ($a as $t) $t.wait(); return $n * $k }
fn async_naps($n) { $a = []; for ($i = 0; $i < $n; $i++) $a[] = runco async_nap(); foreach ($a as $t) $t.wait(); return $n }

// ---- lib: what the library of each one does
fn lib_people($n) { $l = []; for ($i = 0; $i < $n; $i++) $l[] = ["id": $i, "name": "name " ~ $i, "price": $i + 0.5, "tags": ["one", "two", "three"], "ok": $i % 2 == 0]; return $l }
fn lib_lines($n) { $s = ""; for ($i = 0; $i < $n; $i++) $s ~= "user" ~ $i ~ "@example.com did " ~ $i * 7 % 1000 ~ " things at 12:30:45\n"; return $s }
fn lib_numbers($n) { $x = 42; $a = []; for ($i = 0; $i < $n; $i++) { $x = ($x * 1103515245 + 12345) & 0x7fffffff; $a[] = $x } return $a }
fn lib_sort($a) { sort(ref $a); return $a[1000] }
fn lib_insert($n) { $d = PDO("sqlite::memory:"); $d.exec("CREATE TABLE t (id INTEGER PRIMARY KEY, name TEXT, n INTEGER)"); $d.beginTransaction(); $q = $d.prepare("INSERT INTO t VALUES (?, ?, ?)"); for ($i = 0; $i < $n; $i++) $q.execute([$i, "name " ~ $i, $i * 2]); $d.commit(); $globals.db = $d; return $n }
fn lib_select($n) { $q = $globals.db.prepare("SELECT name, n FROM t WHERE id = ?"); $s = 0; for ($i = 0; $i < $n; $i++) { $q.execute([$i]); $r = $q.fetch(PDO.FETCH_ASSOC); $s += $r.n } return $s }
fn lib_scan($n) { $s = 0; for ($i = 0; $i < $n; $i++) foreach ($globals.db.query("SELECT id, name, n FROM t").fetchAll(PDO.FETCH_ASSOC) as $r) $s += $r.n; return $s }

// ---- web: the server. PORT, and PORT + 1 with TLS; it ends by itself
fn web_page($req) {
    switch ($req.path) {
        case "/": echo "hello"; break;
        case "/json": header("Content-Type: application/json"); echo json_encode(["id": 1, "name": $req.query.name, "list": [1, 2, 3]]); break;
        case "/big": echo $globals.big; break;
        case "/ws": $w = websocket($req); while (($m = $w.recv()) !== null) $w.send($m); break;
    }
}
fn web($port, $threads, $seconds, $pem) {
    $globals.big = str_repeat("0123456789abcdef", 6400); $o = ["threads": $threads, "min_threads": $threads];
    runco http_serve("127.0.0.1:" ~ $port, fn($r) => web_page($r), $o); runco http_serve("127.0.0.1:" ~ ($port + 1), fn($r) => web_page($r), [...$o, "ssl": ["local_cert": $pem]]);
    sleep($seconds); exit;
}
fn web_talk($port, $until) { $w = websocket("ws://127.0.0.1:" ~ $port ~ "/ws"); $n = 0; while (microtime(true) < $until) { $w.send("0123456789abcdef0123456789abcdef"); $w.recv(); $n++ } return $n }
fn web_talks($port, $until) { $a = []; for ($i = 0; $i < 16; $i++) $a[] = runco web_talk($port, $until); $n = 0; foreach ($a as $t) $n += $t.wait(); return $n }
fn web_client($port, $seconds) { $a = []; for ($i = 0; $i < 4; $i++) $a[] = runco runth web_talks($port, microtime(true) + $seconds); $n = 0; foreach ($a as $t) $n += $t.wait(); return intdiv($n, $seconds) }

switch ($argv[1] ?? "") {
    case "web": web((int)$argv[2], (int)$argv[3], (int)$argv[4], $argv[5]);
    case "ready": while (!($s = stream_socket_client("127.0.0.1:" ~ $argv[2]))) sleep(0.02); exit;
    case "ws": echo web_client($argv[2], (int)$argv[3]), "\n"; exit;
}
$groups = $argv[1] ?? "mix array branch strings arith fib types names layout ffi async lib"; $times = (int)($argv[2] ?? 1); $all = [];
$wanted = fn($g) => str_contains(" $groups ", " $g ");
if ($wanted("mix")) {
    $all.mix = ["loop": fn() => mix_loop(), "sieve": fn() => mix_sieve(2000000), "hash": fn() => mix_hash(1000000), "text": fn() => mix_text(3000000)];
}
if ($wanted("array")) {
    $all.array = ["read": fn() => array_read(5000), "write": fn() => array_write(5000), "append": fn() => array_append(5000), "each": fn() => array_each(5000), "matrix": fn() => array_matrix(160), "sieve": fn() => array_sieve(2000000), "small_sieve": fn() => array_small_sieve(100), "record": fn() => array_record(2000000), "strings": fn() => array_strings(2000), "sparse": fn() => array_sparse(20000), "random": fn() => array_random(300000), "both_keys": fn() => array_mixed(300000)];
}
if ($wanted("branch")) {
    $all.branch = ["ints": fn() => branch_ints(10000000), "logic": fn() => branch_logic(10000000), "floats": fn() => branch_floats(10000000), "collatz": fn() => branch_collatz(50000), "strings": fn() => branch_strings(5000000), "bits": fn() => branch_bits(5000000), "mixed": fn() => branch_mixed(10000000), "largest": fn() => branch_largest(10000), "insertion": fn() => branch_insertion(3000)];
}
if ($wanted("strings")) {
    $all.strings = ["same": fn() => strings_same(5000000), "length": fn() => strings_length(5000000), "first": fn() => strings_first(5000000), "last": fn() => strings_last(5000000), "digits": fn() => strings_digits(5000000), "element": fn() => strings_element(5000000), "choose": fn() => strings_choose(5000000)];
}
if ($wanted("arith")) {
    $all.arith = ["divide": fn() => arith_divide(5000000), "exact": fn() => arith_exact(20000000), "scale": fn() => arith_scale(5000000), "square": fn() => arith_square(5000000), "cube": fn() => arith_cube(5000000), "mandel": fn() => arith_mandel(200)];
}
if ($wanted("fib")) {
    $all.fib = ["fib": fn() => fib(32)];
}
if ($wanted("types")) {
    $u: U = ["x": 1.0, "y": 2.0, "z": 3.0]
    $p: P = $u
    $all.types = ["fields_array": fn() => types_fields($u, 2000000), "fields_layout": fn() => types_fields($p, 2000000), "call": fn() => types_calls($u, 2000000), "method": fn() => types_methods($u, 2000000), "method_layout": fn() => types_methods($p, 2000000), "ref": fn() => types_refs($u, 2000000), "writer": fn() => types_writers($u, 2000000), "grid_array": fn() => types_grid_array(2000), "grid_layout": fn() => types_grid(2000)];
}
if ($wanted("names")) {
    for ($i = 0; $i < 1000; $i++) $l[] = ["x": $i * 1.0, "y": 2.0, "w": 3.0, "h": 4.0, "kind": $i % 2 ? "a" : "b", "pos": ["x": 1.0, "y": 2.0]]
    $all.names = ["path": fn() => names_path($l, 2000), "variable": fn() => names_variable($l, 2000), "each": fn() => names_each($l, 2000), "method": fn() => names_method($l, 2000), "nested": fn() => names_nested($l, 2000), "filter": fn() => names_filter($l, 2000)];
}
if ($wanted("layout")) {
    $part: Part[1000]; $px: Px[1000]; $body: Body[1000]; $num: Nums = null
    for ($i = 0; $i < 1000; $i++) { $anum[] = 0; $part[$i] = [0, 0, 1, 2, 1]; $px[$i] = [1, 2, 3, 4]; $body[$i] = [[1, 2, 3], [1, 1, 1], 1] }
    for ($i = 0; $i < 1000; $i++) $apart[] = ["x": 0.0, "y": 0.0, "vx": 1.0, "vy": 2.0, "alive": 1]
    for ($i = 0; $i < 1000; $i++) $apx[] = ["r": 1, "g": 2, "b": 3, "a": 4]
    for ($i = 0; $i < 1000; $i++) $abody[] = ["pos": ["x": 1.0, "y": 2, "z": 3], "vel": ["x": 1.0, "y": 1, "z": 1], "mass": 1.0]
    $all.layout = ["particles": fn() => layout_particles($part, 2000), "particles_array": fn() => layout_particles($apart, 2000), "pixels": fn() => layout_pixels($px, 2000), "pixels_array": fn() => layout_pixels($apx, 2000), "bodies": fn() => layout_bodies($body, 2000), "bodies_array": fn() => layout_bodies($abody, 2000), "numbers": fn() => layout_numbers_in($num, 3000), "numbers_array": fn() => layout_numbers($anum, 3000), "create": fn() => layout_create(2000000), "create_array": fn() => layout_create_array(2000000), "keep": fn() => layout_keep(300000), "keep_array": fn() => layout_keep_array(300000)];
}
if ($wanted("ffi")) {
    $c = lib("../build/ffi", C)
    $all.ffi = ["int": fn() => ffi_int($c, 2000000), "many": fn() => ffi_many($c, 1000000), "handle": fn() => ffi_handle($c, 2000000), "struct_ref": fn() => ffi_struct_ref($c, 1000000), "struct_value": fn() => ffi_struct_value($c, 500000), "string_out": fn() => ffi_string_out($c, 300000), "list": fn() => ffi_list($c, 10000), "list_array": fn() => ffi_list_array($c, 1000)];
}
if ($wanted("async")) {
    $all.async = ["spawn": fn() => async_wait(200000), "many": fn() => async_all(10000, 1), "switch": fn() => async_all(2, 200000), "crowd": fn() => async_all(1000, 400), "sleep": fn() => async_naps(10000)];
}
if ($wanted("lib")) {
    $people = lib_people(5000); $json = json_encode($people); $text = lib_lines(20000); $long = str_repeat($text, 8); $numbers = lib_numbers(200000); $names = array_map(fn($x) => "k" ~ $x, array_slice($numbers, 0, 100000)); $packed = gzencode($text, 6);
    $all.lib = ["json_encode": fn() => strlen(json_encode($people)), "json_decode": fn() => count(json_decode($json)), "sort": fn() => lib_sort($numbers), "sort_text": fn() => strlen(lib_sort($names)), "match": fn() => preg_match_all("/(\w+)@(\w+)\.com/", $text), "match_replace": fn() => strlen(preg_replace("/\d+/", "#", $text)), "replace": fn() => strlen(str_replace("example", "sample", $text)), "split": fn() => strlen(implode("\r\n", explode("\n", $text))), "sha256": fn() => hexdec(substr(hash("sha256", $long), 0, 8)), "gzip": fn() => strlen(gzencode($text, 6)) > 1000 ? 1 : 0, "gunzip": fn() => strlen(gzdecode($packed)), "sqlite_insert": fn() => lib_insert(100000), "sqlite_select": fn() => lib_select(50000), "sqlite_scan": fn() => lib_scan(1)];
}
foreach ($all as $group: $list) foreach ($list as $name: $f) for ($k = 0; $k < $times; $k++) { $t = clock(); $r = $f(); echo $group, ".", $name, " ", round((clock() - $t) * 1e6), " ", sprintf("%.5e", $r), "\n" }
