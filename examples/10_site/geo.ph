memdef LatLon { double lat, lon; }
typedef Point = LatLon
fn distance($a: Point, $b: Point) => (($a.lat - $b.lat) ** 2 + ($a.lon - $b.lon) ** 2) ** 0.5
fn Point.text() => "{$this.lat}, {$this.lon}"
echo "geo loaded\n"
