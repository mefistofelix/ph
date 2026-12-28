// C libraries. A header (require "SDL.h" as SDL) or a text only describes; lib() loads the functions.
memdef Pair { double x, y; }
typedef Point = Pair
fn Point.len($m) => $m.hypot($this.x, $this.y)

$m = lib("m", "double hypot(double x, double y); double frexp(double x, int *exp);")
$p: Point = [3, 4]
echo $m.hypot(5, 12), " ", $p.len($m), "\n"

// what C may write is passed with ref, as everywhere else
echo $m.frexp(40, ref $exp), " ", $exp, "\n"

$c = lib("c", "size_t strlen(const char *s); char *strerror(int); char *strcpy(char *to, const char *from);")
memdef Line { char text[16]; }
typedef Label = Line
$l: Label = null
$c.strcpy(ref $l.text, "from C")
echo $l.text, ", ", $c.strlen($l.text), " bytes\n"
