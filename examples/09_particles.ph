// Layouts: the same methods as on an array, over C memory.
memdef XY { double x, y; }
typedef Vec2 = XY: Printable                        // as in C, a layout comes before those that contain it
memdef Particle {
    Vec2 pos, vel;
    float mass;
    uint8_t color[3];
    char tag[8];
    union { int32_t i; float f; } bits;
}
typedef Size = XY                                   // same memory, other methods

fn Printable.print() { echo $this.text(), "\n" }
fn Vec2.text() => "({$this.x}, {$this.y})"
fn Vec2.len() => ($this.x ** 2 + $this.y ** 2) ** 0.5
fn Vec2.add($o: Vec2) { $this.x += $o.x; $this.y += $o.y }
fn Size.area() => $this.x * $this.y

$v: Vec2 = ["y": 4, "x": "3"]                   // by name, converted
echo $v.len(), " ", type($v), "\n"
$v.add([1, 1])                                      // a list fills the fields in order
$v.print()
$s: Size = $v
echo $s.area(), "\n"

$ps: Particle[3]                                    // one block of memory, zeroed
for ($i = 0; $i < 3; $i++) {
    $ps[$i].pos = [$i, $i * 2]
    $ps[$i].vel = ["x": 0.5]
    $ps[$i].tag = "p$i"
    $ps[$i].color[2] = 255
}
$before = $ps                                       // a copy, made at the first write
for ($step = 0; $step < 4; $step++)
    for ($i = 0; $i < count($ps); $i++) $ps[$i].pos.add($ps[$i].vel)
foreach ($ps as $i: $p) echo $p.tag, " ", $before[$i].pos.text(), " -> ", $p.pos.text(), "\n"
echo json_encode($ps[2]), "\n"

$ps[0].bits.f = 1.0                                 // a union: the same bytes, read as an integer
echo $ps[0].bits.i, "\n"

$v.label = "home"                                   // an extra field, outside the layout
echo json_encode($v), "\n"
foreach ([fn() => $ps[0].color[0] = 300, fn() => $ps[0].pos.z = 1, fn() => $ps[9].mass = 1, fn() => $ps[0].tag = "too long a tag"] as $wrong)
    try { $wrong() } catch (Error $e) { echo $e.message, "\n" }
