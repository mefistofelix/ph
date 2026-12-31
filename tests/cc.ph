// C compiled while the program runs: a file taken with require, or its text
require "cc.c" as C
$c = cc(C)
echo C.SHIFT, " ", C.LETTERS, " ", $c.twice(20), " ", json_encode($c.swap([1, 1 << 40 | 7])), " ", $c.name(), " ", $c.half(1 << 62), " ", isset($c.hidden) ? "?" : "hidden", "\n";
$l = [0.1, 0.2, 0.3]; $c.fill(ref $l, 3); echo json_encode($l), " ", $c.each(10, fn($x) => $x * $x), "\n"
$d = cc("int add(int a, int b) { return a + b; } static int no; unsigned char low(int x) { return x; }")
echo $d.add(2, 3), " ", $d.low(258), " ", json_encode(array_keys($d)), "\n"
foreach (["int x( { }", "int f(void) { return g(; }", "#include \"nothing.h\"\nint f(void) { return 1; }", "int f(void) { return missing_function(); }", 12] as $s) { try { echo json_encode(cc($s)), "\n" } catch (Error $e) { echo $e.type, ": ", $e.message, "\n" } }
try { echo cc("struct s { int a; double b; }; double mixed(struct s x) { return x.b; }").mixed([1, 2.5]) == 2.5 ? "fine\n" : "wrong\n" } catch (Error $e) { echo strpos($e.message, "by value") ? "fine\n" : $e.message } // not the same on each system, see DESIGN.md
echo (fn() { $s = 0; for ($i = 0; $i < 100000; $i++) $s = $d.add($s, 1); return $s; })(), " ", runth $c.twice(4), " ", runth fn() { return cc("int one(void) { return 1; }").one(); }(), "\n"
