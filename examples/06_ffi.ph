// C libraries. A header (require "SDL.h" as SDL) or a text only describes; lib() loads the functions.
memdef Pair { double x, y; }
typedef Point = Pair
fn Point.len($m) => $m.hypot($this.x, $this.y)

$m = lib("m", "double hypot(double x, double y); double frexp(double x, int *exp);")
$p: Point = [3, 4]
echo $m.hypot(5, 12), " ", $p.len($m), "\n"

// what C may write is passed with ref, as everywhere else
echo $m.frexp(40, ref $exp), " ", $exp, "\n"

$c = lib("c", "size_t strlen(const char *s); char *strerror(int); char *strcpy(char *to, const char *from);
void qsort(void *base, size_t n, size_t size, int (*compare)(const void *a, const void *b));")
memdef Line { char text[16]; }
typedef Label = Line
$l: Label = null
$c.strcpy(ref $l.text, "from C")
echo $l.text, ", ", $c.strlen($l.text), " bytes\n"

// a function of ph where C wants one. It gets addresses, and cget reads what is there
memdef Num { int v; }
$n: Num[5] = [[5], [3], [9], [1], [7]]
$c.qsort(ref $n, 5, 4, fn($a, $b) => cget($b, "int") - cget($a, "int"))
foreach ($n as $i: $x) echo $i ? ", " : "", $x.v; echo "\n"

// on another thread, for what is slow: only this coroutine waits, and gets the value
echo runth $c.strlen("hello"), "\n"
