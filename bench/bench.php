<?php // The programs of `task bench` for PHP, with TrueAsync: see bench.ph

// ---- mix
function mix_loop() { $s = 0; for ($i = 0; $i < 20000000; $i++) $s += $i % 7; return $s; }
function mix_sieve($n) { $a = []; for ($i = 0; $i <= $n; $i++) $a[] = true; for ($i = 2; $i * $i <= $n; $i++) if ($a[$i]) for ($j = $i * $i; $j <= $n; $j += $i) $a[$j] = false; $c = 0; for ($i = 2; $i <= $n; $i++) if ($a[$i]) $c++; return $c; }
function mix_hash($n) { $h = []; for ($i = 0; $i < $n; $i++) { $k = "k" . $i % 1000; $h[$k] = ($h[$k] ?? 0) + $i; } $s = 0; foreach ($h as $k => $v) $s += $v; return $s; }
function mix_text($n) { $s = ""; for ($i = 0; $i < $n; $i++) $s .= "ab"; return strlen($s); }

// ---- array
function array_read($n) { $a = []; for ($i = 0; $i < 1000; $i++) $a[] = $i; $s = 0; for ($r = 0; $r < $n; $r++) for ($i = 0; $i < 1000; $i++) $s += $a[$i]; return $s; }
function array_write($n) { $a = []; for ($i = 0; $i < 1000; $i++) $a[] = $i; for ($r = 0; $r < $n; $r++) for ($i = 0; $i < 1000; $i++) $a[$i] = $a[$i] + 1; return $a[7]; }
function array_append($n) { $c = 0; for ($r = 0; $r < $n; $r++) { $a = []; for ($i = 0; $i < 1000; $i++) $a[] = $i; $c += count($a); } return $c; }
function array_each($n) { $a = range(1, 1000); $s = 0; for ($r = 0; $r < $n; $r++) foreach ($a as $v) $s += $v; return $s; }
function array_matrix($n) { $a = []; $b = []; for ($i = 0; $i < $n; $i++) for ($j = 0; $j < $n; $j++) { $a[$i][$j] = $i + $j * 0.5; $b[$i][$j] = $i - $j; } $t = 0; for ($i = 0; $i < $n; $i++) for ($j = 0; $j < $n; $j++) { $s = 0; for ($k = 0; $k < $n; $k++) $s += $a[$i][$k] * $b[$k][$j]; $t += $s; } return $t; }
function array_sieve($n) { $a = []; for ($i = 0; $i <= $n; $i++) $a[] = true; for ($i = 2; $i * $i <= $n; $i++) if ($a[$i]) for ($j = $i * $i; $j <= $n; $j += $i) $a[$j] = false; $c = 0; for ($i = 2; $i <= $n; $i++) if ($a[$i]) $c++; return $c; }
function array_small_sieve($r) { $c = 0; for ($i = 0; $i < $r; $i++) $c += array_sieve(20000); return $c; }
function array_record($n) { $p = ["x" => 1, "y" => 2, "z" => 3]; $s = 0; for ($i = 0; $i < $n; $i++) { $p["x"] = $p["y"] + $i; $s += $p["x"] + $p["z"]; } return $s; }
function array_strings($n) { $h = []; for ($i = 0; $i < 1000; $i++) $k[] = "key" . $i; for ($r = 0; $r < $n; $r++) for ($i = 0; $i < 1000; $i++) $h[$k[$i]] = $i; return count($h); }
function array_sparse($n) { $h = []; for ($i = 0; $i < $n; $i++) $h[$i * 1024] = $i; $s = 0; for ($i = 0; $i < $n; $i++) $s += $h[$i * 1024]; return $s; }
function array_random($n) { $h = []; $x = 1; for ($i = 0; $i < $n; $i++) { $x = ($x * 1103515245 + 12345) & 1073741823; $h[$x] = $i; } return count($h); }
function array_mixed($n) { $h = ["name" => 1]; for ($i = 0; $i < $n; $i++) { $h[] = $i; if ($i % 4 == 0) $h["k" . $i] = $i; } $s = 0; foreach ($h as $k => $v) $s += $v; return $s; }

// ---- branch
function branch_ints($n) { $c = 0; for ($i = 0; $i < $n; $i++) { if ($i < 5000000) $c++; if ($i >= 9000000) $c++; if ($i == 77) $c++; } return $c; }
function branch_logic($n) { $c = 0; for ($i = 0; $i < $n; $i++) if ($i > 100 && $i < 9000000 || $i == 5) $c++; return $c; }
function branch_floats($n) { $c = 0; $x = 0.0; while ($x < $n) { if ($x > 5e6) $c++; $x += 1.0; } return $c; }
function branch_collatz($n) { $m = 0; for ($i = 1; $i < $n; $i++) { $x = $i; $s = 0; while ($x != 1) { $x = $x & 1 ? 3 * $x + 1 : $x >> 1; $s++; } if ($s > $m) $m = $s; } return $m; }
function branch_strings($n) { $c = 0; $s = "abc"; for ($i = 0; $i < $n; $i++) if ($s == "abd") $c++; else $c += 2; return $c; }
function branch_bits($n) { $h = 1; for ($i = 0; $i < $n; $i++) $h = (($h << 5) ^ ($h >> 3) ^ $i) & 0xffffff; return $h; }
function branch_mixed($n) { $c = 0; $lim = 5e6; for ($i = 0; $i < $n; $i++) if ($i < $lim) $c++; return $c; }
function branch_fill($n) { $x = 42; for ($i = 0; $i < $n; $i++) { $x = ($x * 1103515245 + 12345) & 0x7fffffff; $a[] = $x; } return $a; }
function branch_largest($n) { $a = branch_fill(1000); $m = 0; for ($r = 0; $r < $n; $r++) for ($i = 0; $i < 1000; $i++) if ($a[$i] > $m) $m = $a[$i]; return $m; }
function branch_insertion($n) { $a = branch_fill($n); for ($i = 1; $i < $n; $i++) { $x = $a[$i]; $j = $i - 1; while ($j >= 0 && $a[$j] > $x) { $a[$j + 1] = $a[$j]; $j--; } $a[$j + 1] = $x; } return $a[0]; }

// ---- strings
function strings_same($n) { $c = 0; $s = "abc" . 1; $t = $s; for ($i = 0; $i < $n; $i++) if ($s == $t) $c++; return $c; }
function strings_length($n) { $c = 0; $s = "abc"; for ($i = 0; $i < $n; $i++) if ($s == "abcd") $c++; else $c += 2; return $c; }
function strings_first($n) { $c = 0; $s = "xbc"; for ($i = 0; $i < $n; $i++) if ($s === "abc") $c++; else $c += 2; return $c; }
function strings_last($n) { $c = 0; $s = "abc"; for ($i = 0; $i < $n; $i++) if ($s == "abd") $c++; else $c += 2; return $c; }
function strings_digits($n) { $c = 0; $s = "123"; for ($i = 0; $i < $n; $i++) if ($s == "1234") $c++; else $c += 2; return $c; }
function strings_element($n) { $c = 0; $a = ["type" => "user"]; for ($i = 0; $i < $n; $i++) if ($a["type"] == "admin") $c++; else $c += 2; return $c; }
function strings_choose($n) { $c = 0; $ops = ["add", "sub", "multiply", "div"]; for ($i = 0; $i < $n; $i++) { $o = $ops[$i & 3]; if ($o == "add") $c++; elseif ($o == "multiply") $c += 2; elseif ($o == "sub") $c += 3; else $c += 4; } return $c; }

// ---- arith
function arith_divide($n) { $s = 0; for ($i = 1; $i <= $n; $i++) $s += $i / 3; return $s; }
function arith_exact($n) { $s = 0; for ($i = 0; $i < $n; $i += 4) $s += $i / 4; return $s; }
function arith_scale($n) { $s = 0; for ($i = 0; $i < $n; $i++) $s += $i * 0.5 - 1; return $s; }
function arith_square($n) { $s = 0.0; for ($i = 0; $i < $n; $i++) { $x = $i * 0.001; $s += $x ** 2 + $i ** 2; } return $s; }
function arith_cube($n) { $s = 0; for ($i = 0; $i < $n; $i++) $s += ($i % 1000) ** 3; return $s; }
function arith_mandel($n) { $t = 0; for ($y = 0; $y < $n; $y++) for ($x = 0; $x < $n; $x++) { $cr = 2 * $x / $n - 1.5; $ci = 2 * $y / $n - 1; $r = 0; $i = 0; $k = 0; while ($k < 50 && $r * $r + $i * $i < 4) { $q = $r * $r - $i * $i + $cr; $i = 2 * $r * $i + $ci; $r = $q; $k++; } $t += $k; } return $t; }

// ---- fib
function fib($n) { return $n < 2 ? $n : fib($n - 1) + fib($n - 2); }

// ---- types
function types_sum($p) { return $p['x'] + $p['y'] + $p['z']; }
function types_inc(&$p) { $p['x'] += 1; }
function types_fields($p, $n) { $s = 0; for ($i = 0; $i < $n; $i++) { $p['x'] = $p['y'] + $i; $s += $p['x'] + $p['z']; } return $s; }
function types_calls($p, $n) { $s = 0; for ($i = 0; $i < $n; $i++) $s += types_sum($p); return $s; }
function types_refs($p, $n) { for ($i = 0; $i < $n; $i++) types_inc($p); return $p['x']; }
function types_grid_array($n) { for ($i = 0; $i < 1000; $i++) $a[] = ["x" => 0.0, "y" => 0.0, "z" => 0.0]; for ($r = 0; $r < $n; $r++) for ($i = 0; $i < 1000; $i++) $a[$i]['x'] = $a[$i]['y'] + $i; return $a[999]['x']; }
class U { public function __construct(public float $x, public float $y, public float $z) {} function sum() { return $this->x + $this->y + $this->z; } function inc() { $this->x += 1; } }
function types_methods($p, $n) { $s = 0; for ($i = 0; $i < $n; $i++) $s += $p->sum(); return $s; }
function types_writers($n) { $p = new U(1.0, 2.0, 3.0); for ($i = 0; $i < $n; $i++) $p->inc(); return $p->x; }

// ---- names
function names_path($l, $n) { $s = 0.0; for ($r = 0; $r < $n; $r++) for ($i = 0; $i < 1000; $i++) $s += $l[$i]['x'] * $l[$i]['w'] + $l[$i]['y'] * $l[$i]['h']; return $s; }
function names_variable($l, $n) { $s = 0.0; for ($r = 0; $r < $n; $r++) for ($i = 0; $i < 1000; $i++) { $p = $l[$i]; $s += $p['x'] * $p['w'] + $p['y'] * $p['h']; } return $s; }
function names_each($l, $n) { $s = 0.0; for ($r = 0; $r < $n; $r++) foreach ($l as $p) $s += $p['x'] * $p['w'] + $p['y'] * $p['h']; return $s; }
function names_nested($l, $n) { $s = 0.0; for ($r = 0; $r < $n; $r++) foreach ($l as $p) { $q = $p['pos']; $s += $q['x'] * $q['y'] + $p['x']; } return $s; }
function names_filter($l, $n) { $c = 0; for ($r = 0; $r < $n; $r++) foreach ($l as $p) if ($p['x'] > 500 && $p['kind'] == "a") $c++; return $c; }
class Box { public function __construct(public float $w, public float $h) {} function area() { return $this->w * $this->h; } }
function names_method($l, $n) { $s = 0.0; for ($r = 0; $r < $n; $r++) foreach ($l as $p) $s += $p->area(); return $s; }

// ---- layout
function layout_particles($l, $n) { for ($r = 0; $r < $n; $r++) for ($i = 0; $i < 1000; $i++) { $l[$i]['x'] += $l[$i]['vx'] * 0.01; $l[$i]['y'] += $l[$i]['vy'] * 0.01; if ($l[$i]['x'] > 50) $l[$i]['x'] = 0.0; } return $l[999]['x'] + $l[999]['y']; }
function layout_pixels($l, $n) { $s = 0; for ($r = 0; $r < $n; $r++) for ($i = 0; $i < 1000; $i++) { $l[$i]['r'] = $l[$i]['g'] + $i % 100; $s += $l[$i]['r'] + $l[$i]['b']; } return $s; }
function layout_bodies($l, $n) { $e = 0; for ($r = 0; $r < $n; $r++) for ($i = 0; $i < 1000; $i++) { $l[$i]['pos']['x'] += $l[$i]['vel']['x'] * 0.5; $e += $l[$i]['mass'] * $l[$i]['pos']['x']; } return $e; }
function layout_numbers($l, $n) { for ($r = 0; $r < $n; $r++) for ($i = 0; $i < 1000; $i++) $l[$i] += $i; return $l[999]; }
function layout_create_array($n) { $s = 0; for ($i = 1; $i <= $n; $i++) { $p = ["x" => $i, "y" => 2, "z" => 3]; $s += $p['x'] + $p['y'] + $p['z']; } return $s; }
function layout_keep_array($n) { $l = []; for ($i = 0; $i < $n; $i++) $l[] = ["x" => $i, "y" => 2, "z" => 3]; return count($l); }

// ---- async: TrueAsync
function async_nop() {}
function async_turns($k) { for ($i = 0; $i < $k; $i++) Async\suspend(); }
function async_nap() { Async\delay(10); }
function async_wait($n) { for ($i = 0; $i < $n; $i++) Async\await(Async\spawn('async_nop')); return $n; }
function async_all($n, $k) { $a = []; for ($i = 0; $i < $n; $i++) $a[] = Async\spawn('async_turns', $k); foreach ($a as $t) Async\await($t); return $n * $k; }
function async_naps($n) { $a = []; for ($i = 0; $i < $n; $i++) $a[] = Async\spawn('async_nap'); foreach ($a as $t) Async\await($t); return $n; }

// ---- lib
function lib_people($n) { $l = []; for ($i = 0; $i < $n; $i++) $l[] = ["id" => $i, "name" => "name " . $i, "price" => $i + 0.5, "tags" => ["one", "two", "three"], "ok" => $i % 2 == 0]; return $l; }
function lib_lines($n) { $s = ""; for ($i = 0; $i < $n; $i++) $s .= "user" . $i . "@example.com did " . $i * 7 % 1000 . " things at 12:30:45\n"; return $s; }
function lib_numbers($n) { $x = 42; $a = []; for ($i = 0; $i < $n; $i++) { $x = ($x * 1103515245 + 12345) & 0x7fffffff; $a[] = $x; } return $a; }
function lib_sort($a) { sort($a); return $a[1000]; }
function lib_insert($n) { global $db; $db = new PDO("sqlite::memory:"); $db->exec("CREATE TABLE t (id INTEGER PRIMARY KEY, name TEXT, n INTEGER)"); $db->beginTransaction(); $q = $db->prepare("INSERT INTO t VALUES (?, ?, ?)"); for ($i = 0; $i < $n; $i++) $q->execute([$i, "name " . $i, $i * 2]); $db->commit(); return $n; }
function lib_select($n) { global $db; $q = $db->prepare("SELECT name, n FROM t WHERE id = ?"); $s = 0; for ($i = 0; $i < $n; $i++) { $q->execute([$i]); $r = $q->fetch(PDO::FETCH_ASSOC); $s += $r["n"]; } return $s; }
function lib_scan($n) { global $db; $s = 0; for ($i = 0; $i < $n; $i++) foreach ($db->query("SELECT id, name, n FROM t")->fetchAll(PDO::FETCH_ASSOC) as $r) $s += $r["n"]; return $s; }

// ---- web: the server of TrueAsync
function web($port, $threads, $seconds, $pem) {
    $big = str_repeat("0123456789abcdef", 6400);
    $s = new TrueAsync\HttpServer((new TrueAsync\HttpServerConfig())->addListener('127.0.0.1', $port)->addListener('127.0.0.1', $port + 1, true)->setCertificate($pem)->setPrivateKey($pem)->setBacklog(2048)->setWorkers($threads));
    $s->addHttpHandler(function ($req, $res) use ($big) {
        switch ($req->getPath()) {
            case "/": $res->setBody("hello"); break;
            case "/json": $res->setHeader("Content-Type", "application/json"); $res->setBody(json_encode(["id" => 1, "name" => $req->getQueryParam("name"), "list" => [1, 2, 3]])); break;
            case "/big": $res->setBody($big); break;
        }
    });
    $s->addWebSocketHandler(function ($ws) { foreach ($ws as $m) $ws->send($m->data); });
    Async\spawn(function () use ($seconds) { Async\delay($seconds * 1000); exit; });
    $s->start();
}

[, $groups, $times] = $argv;
if ($groups === "web") { web((int)$times, (int)$argv[3], (int)$argv[4], $argv[5]); exit; }
function programs($group) {
    switch ($group) {
    case "mix":
        return ["loop" => fn() => mix_loop(), "sieve" => fn() => mix_sieve(2000000), "hash" => fn() => mix_hash(1000000), "text" => fn() => mix_text(3000000)];
    case "array":
        return ["read" => fn() => array_read(5000), "write" => fn() => array_write(5000), "append" => fn() => array_append(5000), "each" => fn() => array_each(5000), "matrix" => fn() => array_matrix(160), "sieve" => fn() => array_sieve(2000000), "small_sieve" => fn() => array_small_sieve(100), "record" => fn() => array_record(2000000), "strings" => fn() => array_strings(2000), "sparse" => fn() => array_sparse(20000), "random" => fn() => array_random(300000), "both_keys" => fn() => array_mixed(300000)];
    case "branch":
        return ["ints" => fn() => branch_ints(10000000), "logic" => fn() => branch_logic(10000000), "floats" => fn() => branch_floats(10000000), "collatz" => fn() => branch_collatz(50000), "strings" => fn() => branch_strings(5000000), "bits" => fn() => branch_bits(5000000), "mixed" => fn() => branch_mixed(10000000), "largest" => fn() => branch_largest(10000), "insertion" => fn() => branch_insertion(3000)];
    case "strings":
        return ["same" => fn() => strings_same(5000000), "length" => fn() => strings_length(5000000), "first" => fn() => strings_first(5000000), "last" => fn() => strings_last(5000000), "digits" => fn() => strings_digits(5000000), "element" => fn() => strings_element(5000000), "choose" => fn() => strings_choose(5000000)];
    case "arith":
        return ["divide" => fn() => arith_divide(5000000), "exact" => fn() => arith_exact(20000000), "scale" => fn() => arith_scale(5000000), "square" => fn() => arith_square(5000000), "cube" => fn() => arith_cube(5000000), "mandel" => fn() => arith_mandel(200)];
    case "fib":
        return ["fib" => fn() => fib(32)];
    case "types":
        return ["fields_array" => fn() => types_fields(["x" => 1.0, "y" => 2.0, "z" => 3.0], 2000000), "call" => fn() => types_calls(["x" => 1.0, "y" => 2.0, "z" => 3.0], 2000000), "method" => fn() => types_methods(new U(1.0, 2.0, 3.0), 2000000), "ref" => fn() => types_refs(["x" => 1.0, "y" => 2.0, "z" => 3.0], 2000000), "writer" => fn() => types_writers(2000000), "grid_array" => fn() => types_grid_array(2000)];
    case "names":
        for ($i = 0; $i < 1000; $i++) $l[] = ["x" => $i * 1.0, "y" => 2.0, "w" => 3.0, "h" => 4.0, "kind" => $i % 2 ? "a" : "b", "pos" => ["x" => 1.0, "y" => 2.0]];
        return ["path" => fn() => names_path($l, 2000), "variable" => fn() => names_variable($l, 2000), "each" => fn() => names_each($l, 2000), "method" => fn() => names_method(array_map(fn($o) => new Box($o["w"], $o["h"]), $l), 2000), "nested" => fn() => names_nested($l, 2000), "filter" => fn() => names_filter($l, 2000)];
    case "layout":
        for ($i = 0; $i < 1000; $i++) { $num[] = 0; $part[] = ["x" => 0.0, "y" => 0.0, "vx" => 1.0, "vy" => 2.0, "alive" => 1]; $px[] = ["r" => 1, "g" => 2, "b" => 3, "a" => 4]; $body[] = ["pos" => ["x" => 1.0, "y" => 2, "z" => 3], "vel" => ["x" => 1.0, "y" => 1, "z" => 1], "mass" => 1.0]; }
        return ["particles_array" => fn() => layout_particles($part, 2000), "pixels_array" => fn() => layout_pixels($px, 2000), "bodies_array" => fn() => layout_bodies($body, 2000), "numbers_array" => fn() => layout_numbers($num, 3000), "create_array" => fn() => layout_create_array(2000000), "keep_array" => fn() => layout_keep_array(300000)];
    case "ffi":
        $c = FFI::cdef("typedef struct Point { double x, y; } Point; typedef struct Hidden Hidden; int8_t tiny(int x); double mix(int a, double b, float c, int64_t d, double e, float f, int g, double h, double i, double j, double k, double l, double m);
            Hidden *hidden_new(int v); int hidden_get(const Hidden *h); void hidden_free(Hidden *h); void move(Point *p, double dx, double dy); Point middle(Point a, Point b); const char *greet(const char *name); double total(const Point *p, int n);",
            "./build/ffi." . (["Windows" => "dll", "Darwin" => "dylib"][PHP_OS_FAMILY] ?? "so"));
        return ["int" => function() use ($c) { $s = 0; for ($i = 0; $i < 2000000; $i++) $s += $c->tiny($i); return $s; }, "many" => function() use ($c) { $s = 0; for ($i = 0; $i < 1000000; $i++) $s += $c->mix(1, 2, 3, $i, 5, 6, 7, 8, 9, 10, 11, 12, 13); return $s; },
            "handle" => function() use ($c) { $h = $c->hidden_new(3); $s = 0; for ($i = 0; $i < 2000000; $i++) $s += $c->hidden_get($h); $c->hidden_free($h); return $s; },
            "struct_ref" => function() use ($c) { $p = $c->new("Point"); $a = FFI::addr($p); for ($i = 0; $i < 1000000; $i++) $c->move($a, 1, 2); return $p->x + $p->y; },
            "struct_value" => function() use ($c) { $p = $c->new("Point"); $p->x = 1; $p->y = 2; $s = 0; for ($i = 0; $i < 500000; $i++) $s += $c->middle($p, $p)->x; return $s; },
            "string_out" => function() use ($c) { $s = 0; for ($i = 0; $i < 300000; $i++) $s += strlen($c->greet("you")); return $s; },
            "list" => function() use ($c) { $l = $c->new("Point[1000]"); for ($i = 0; $i < 1000; $i++) { $l[$i]->x = $i; $l[$i]->y = 1; } $s = 0; for ($i = 0; $i < 10000; $i++) $s += $c->total($l, 1000); return $s; },
            "list_array" => function() use ($c) { for ($i = 0; $i < 1000; $i++) $a[] = ["x" => $i, "y" => 1]; $s = 0; for ($j = 0; $j < 1000; $j++) { $l = $c->new("Point[1000]"); foreach ($a as $i => $p) { $q = $l[$i]; $q->x = $p["x"]; $q->y = $p["y"]; } $s += $c->total($l, 1000); } return $s; }];
    case "async":
        return ["spawn" => fn() => async_wait(200000), "many" => fn() => async_all(10000, 1), "switch" => fn() => async_all(2, 200000), "crowd" => fn() => async_all(1000, 400), "sleep" => fn() => async_naps(10000)];
    case "lib":
        $people = lib_people(5000); $json = json_encode($people); $text = lib_lines(20000); $long = str_repeat($text, 8); $numbers = lib_numbers(200000); $names = array_map(fn($x) => "k" . $x, array_slice($numbers, 0, 100000)); $packed = gzencode($text, 6);
        return ["json_encode" => fn() => strlen(json_encode($people)), "json_decode" => fn() => count(json_decode($json, true)), "sort" => fn() => lib_sort($numbers), "sort_text" => fn() => strlen(lib_sort($names)), "match" => fn() => preg_match_all("/(\w+)@(\w+)\.com/", $text), "match_replace" => fn() => strlen(preg_replace("/\d+/", "#", $text)),
            "replace" => fn() => strlen(str_replace("example", "sample", $text)), "split" => fn() => strlen(implode("\r\n", explode("\n", $text))), "sha256" => fn() => hexdec(substr(hash("sha256", $long), 0, 8)), "gzip" => fn() => strlen(gzencode($text, 6)) > 1000 ? 1 : 0, "gunzip" => fn() => strlen(gzdecode($packed)),
            "sqlite_insert" => fn() => lib_insert(100000), "sqlite_select" => fn() => lib_select(50000), "sqlite_scan" => fn() => lib_scan(1)];
    }
}
foreach (explode(" ", $groups) as $group) foreach (programs($group) as $name => $f) for ($k = 0; $k < $times; $k++) { $t = hrtime(true); $r = $f(); echo $group, ".", $name, " ", intdiv(hrtime(true) - $t, 1000), " ", sprintf("%.5e", $r), "\n"; }
