// images, with the names of sharp: read, change, write
fn t($f) { try { $r = $f(); echo is_string($r) ? strlen($r) ~ " bytes" : json_encode($r), "\n" } catch (Error $e) { echo $e.type, ": ", $e.message, "\n" } }
fn is($i) { $m = image(["bytes": $i.toBuffer()]).metadata(); return $m.format ~ " " ~ $m.width ~ "x" ~ $m.height ~ "x" ~ $m.channels; }
fn px($i, $x, $y) { $m = $i.clone().extract(["left": $x, "top": $y, "width": 1, "height": 1]).raw().toBuffer(); return implode(",", array_map(fn($c) => ord($c), str_split($m))); }
fn plain($w, $h, $c) => image(["create": ["width": $w, "height": $h, "background": $c]]);
$red = plain(40, 20, "red");
echo get_debug_type($red), " ", px($red, 0, 0), " ", px(plain(2, 2, "#00ff0080"), 1, 1), " ", px(plain(2, 2, ["r": 1, "g": 2, "b": 3, "alpha": 0.5]), 0, 0), "\n";
foreach (["png", "jpeg", "webp", "gif", "tiff", "bmp"] as $f) echo is($red.clone().toFormat($f)), ", ";
echo is(plain(16, 16, "blue").toFormat("ico")), "\n";
echo "webp: ", px(image(["bytes": $red.clone().webp(["lossless": true]).toBuffer()]), 5, 5), " alpha ", px(image(["bytes": plain(9, 9, "#0000ff80").webp(["lossless": true]).toBuffer()]), 5, 5), "\n";
$p = $red.clone().composite([["input": plain(20, 20, "blue"), "left": 20, "top": 0]]).png().toBuffer(); // red on the left, blue on the right
$i = image(["bytes": $p]);
echo "sizes: ", implode(" ", array_map(fn($a) => is($i.clone().resize($a[0], $a[1] ?? null, $a[2] ?? [])), [[20], [null, 10], [10, 10], [10, 10, ["fit": "inside"]], [10, 10, ["fit": "outside"]], [10, 10, ["fit": "contain"]], [80, 80, ["fit": "inside", "withoutEnlargement": true]], [["width": 8, "height": 2]]])), "\n";
echo "contain: ", px($i.clone().resize(20, 20, ["fit": "contain", "background": "white"]), 0, 0), " ", px($i.clone().resize(20, 20, ["fit": "contain", "background": "white"]), 2, 10), "\n";
echo "cover: ", px($i.clone().resize(10, 10, ["position": "left"]), 5, 5), " ", px($i.clone().resize(10, 10, ["position": "right top"]), 5, 5), "\n";
echo "turned: ", is($i.clone().rotate(90)), " ", px($i.clone().rotate(90), 5, 5), " ", px($i.clone().flop(), 5, 5), " ", px($i.clone().rotate(-180), 5, 5), "\n";
echo "extend: ", is($i.clone().extend(["left": 5, "top": 3, "background": "#fff"])), " ", px($i.clone().extend(["left": 5, "background": "#fff"]), 4, 0), " trim: ", is($i.clone().extend(["left": 5, "right": 6, "top": 3, "bottom": 2, "background": "#fff"]).trim()), "\n";
echo "colours: ", px($i.clone().greyscale(), 1, 1), " ", px($i.clone().negate(), 1, 1), " ", px($i.clone().linear(0.5, 10), 1, 1), " ", px($i.clone().modulate(["brightness": 0.5]), 1, 1), " ", px($i.clone().modulate(["saturation": 0]), 1, 1), " ", px($i.clone().gamma(), 1, 1), "\n";
echo "blur: ", px($i.clone().blur(3), 20, 10) != px($i, 20, 10) ? "mixed" : "same", " flatten: ", px(plain(2, 2, "#ff000080").flatten(["background": "white"]), 0, 0), " ", px(plain(2, 2, "red").ensureAlpha(), 0, 0), "\n";
echo "over: ", px($red.clone().composite([["input": plain(4, 4, "white"), "gravity": "southeast"], ["input": plain(2, 2, "black"), "gravity": "center", "opacity": 0.5]]), 39, 19), " ", px($red.clone().composite([["input": plain(2, 2, "black"), "opacity": 0.5]]), 19, 9), " tile ", px($red.clone().composite([["input": plain(3, 3, "lime"), "tile": true]]), 38, 1), "\n";
$j = $i.clone().jpeg(["quality": 90, "chromaSubsampling": "4:4:4"]).toBuffer(); // turned by its EXIF data
$j = substr($j, 0, 2) ~ "\xff\xe1\x00\x22Exif\x00\x00MM\x00*\x00\x00\x00\x08\x00\x01\x01\x12\x00\x03\x00\x00\x00\x01\x00\x06\x00\x00\x00\x00\x00\x00" ~ substr($j, 2);
$m = image(["bytes": $j]).metadata();
echo "exif: ", $m.orientation, " ", $m.width, "x", $m.height, " ", is(image(["bytes": $j])), " ", is(image(["bytes": $j], ["autoOrient": false])), "\n";
$f = sys_get_temp_dir() ~ "/ph_image_" ~ getmypid();
$r = $i.clone().resize(10).toFile("$f.webp"); echo $r.format, " ", $r.width, "x", $r.height, " ", $r.size == filesize("$f.webp") ? "written" : "?", " ", image("$f.webp").metadata().format, "\n"; unlink("$f.webp");
$all = array_map(fn($w) => runco fn() { return is($i.clone().resize($w).webp()) }(), [5, 10, 15]); echo "together: ", implode(" ", array_map(fn($t) => $t.wait(), $all)), "\n";
t(fn() => image("nothing.png").metadata());
t(fn() => image(["bytes": "hello"]).toBuffer());
t(fn() => image(["bytes": substr($p, 0, 60)]).toBuffer());
t(fn() => image(["x": 1]));
t(fn() => $i.clone().resize(0).toBuffer());
t(fn() => $i.clone().resize(10, 10, ["fit": "x"]).toBuffer());
t(fn() => $i.clone().rotate(45).toBuffer());
t(fn() => $i.clone().extract(["left": 30, "top": 0, "width": 20, "height": 5]).toBuffer());
t(fn() => $i.clone().toFormat("txt").toBuffer());
t(fn() => $i.clone().toFile("x.nothing"));
t(fn() => plain(2, 2, "reddish").toBuffer());
t(fn() => image(["bytes": $p], ["limitInputPixels": 100]).toBuffer());
t(fn() => plain(100000, 100000, "red").toBuffer());
t(fn() => plain(16384, 1, "red").webp().toBuffer());
t(fn() => $i.composite([["input": 5]]));
// AVIF both ways, and SVG, that can ask for no file
$a = image(["create": ["width": 64, "height": 32, "background": ["r": 200, "g": 30, "b": 30, "alpha": 0.5]]]).avif(["quality": 90, "effort": 1]).toBuffer(); $m = image(["bytes": $a]).metadata(); $p = image(["bytes": $a]).raw().toBuffer()
echo "avif: ", $m.format, " ", $m.width, "x", $m.height, "x", $m.channels, " ", abs(ord($p[0]) - 200) < 6 && abs(ord($p[1]) - 30) < 6 && abs(ord($p[3]) - 128) < 4 ? "same colour" : json_encode(array_map(fn($i) => ord($p[$i]), [0, 1, 2, 3])), "\n"
$outside = str_replace("\\", "/", realpath(sys_get_temp_dir())) ~ "/ph_outside.png"; plain(4, 4, "red").toFile($outside)
$s = '<?xml version="1.0"?><svg xmlns="http://www.w3.org/2000/svg" width="20" height="10"><rect width="10" height="10" fill="#00f"/><image href="' ~ $outside ~ '" x="10" width="10" height="10"/></svg>'
$m = image(["bytes": $s]).metadata(); $p = image(["bytes": $s], ["density": 144]).png().toBuffer(); $r = image(["bytes": $p]).raw().toBuffer(); $n = image(["bytes": $p]).metadata()
echo "svg: ", $m.format, " ", $m.width, "x", $m.height, " ", $n.format, " ", $n.width, "x", $n.height, " ", json_encode(array_map(fn($i) => ord($r[$i]), [0, 1, 2, 3])), json_encode(ord($r[30 * 4 + 3])), "\n"
foreach (["<svg", "\0\0\0\x1cftypavif\0\0\0\0avifmif1miafAAAA"] as $b) try { image(["bytes": $b]).metadata(); echo "?\n" } catch (Error $e) { echo $e.type, " ", $e.message, "\n" }
unlink($outside)
