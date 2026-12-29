// files and names, as in PHP
fn show($x) { echo json_encode($x, 1024 + 256 + 64), "\n"; }
fn why() { $e = error_get_last(); error_clear_last(); return $e ? $e["message"] : null; }
$d = sys_get_temp_dir() ~ "/ph_files"; $f = "$d/a.txt";
foreach (glob("$d/*/*") as $x) unlink($x); foreach (glob("$d/*") as $x) if (is_dir($x)) rmdir($x); else unlink($x); if (is_dir($d)) rmdir($d);
show([is_dir($d), mkdir("$d/x/y/", 511, true), is_dir("$d/x"), rmdir("$d/x/y"), rmdir("$d/x"), scandir($d)]);
show([file_put_contents($f, "one\ntwo\r\n\nthree"), file_get_contents($f), filesize($f), is_file($f), is_dir($f), file_exists($f), filetype($f), filetype($d), is_link($f)]);
show([file($f), file($f, FILE_IGNORE_NEW_LINES), file($f, FILE_IGNORE_NEW_LINES | FILE_SKIP_EMPTY_LINES)]);
show([file_get_contents($f, false, null, 4), file_get_contents($f, false, null, 4, 3), file_get_contents($f, false, null, 0, 0), file_get_contents($f, false, null, 100)]);
show([file_put_contents($f, ["a", 1, 2.5], FILE_APPEND), file_get_contents($f), file_put_contents($f, ""), file_get_contents($f), file($f), file_put_contents($f, 12.5), file_get_contents($f)]);
$h = fopen($f, "w+"); show([is_resource($h), fwrite($h, "line 1\nline 2\nlast"), ftell($h), feof($h), fgets($h), feof($h), rewind($h), ftell($h), fgets($h), ftell($h), feof($h)]);
show([fread($h, 3), ftell($h), fgetc($h), fgets($h, 3), fgets($h), feof($h), fgets($h), feof($h), fgets($h), fread($h, 5), feof($h)]);
show([fseek($h, 2), fread($h, 4), fseek($h, -4, SEEK_END), fread($h, 4), feof($h), fread($h, 1), feof($h), fseek($h, 1, SEEK_CUR), ftell($h), fseek($h, -100, SEEK_CUR), ftell($h)]);
show([rewind($h), fgets($h), fwrite($h, "LINE"), ftell($h), fgets($h), rewind($h), stream_get_contents($h), stream_get_contents($h, 3, 7), stream_get_contents($h, null, 0)]);
show([ftruncate($h, 5), rewind($h), stream_get_contents($h), fstat($h)["size"], fflush($h), fclose($h), is_resource($h)]);
try { fgets($h); } catch (Error $e) { echo $e.type, ": ", $e.message, "\n"; }
$h = fopen($f, "a+"); show([fwrite($h, "+more"), rewind($h), fread($h, 100), fwrite($h, "!"), file_get_contents($f)]); fclose($h);
$h = fopen($f, "r"); show([fwrite($h, "no"), stream_get_contents($h, 4), feof($h), fread($h, 7), feof($h), fread($h, 1), feof($h)]); fclose($h);
$h = fopen($f, "w"); show([fread($h, 5), fwrite($h, "abcdef", 3)]); fclose($h); $h = fopen($f, "c+"); show([fwrite($h, "Z"), stream_get_contents($h)]); fclose($h); show(fopen($f, "x"));
$h = fopen("php://memory", "w+"); show([fwrite($h, "a,b\nc"), rewind($h), fgets($h), ftell($h), fwrite($h, "XYZ"), rewind($h), stream_get_contents($h), feof($h), fseek($h, 2), fread($h, 2), fgets($h), feof($h), ftruncate($h, 2), rewind($h), fread($h, 9)]);
$h = fopen("php://temp", "w+"); foreach ([["a", "b c", 'say "hi"', "", 5, 1.5, "x,y", "back\\", "tab\t", null], ["one"], [""]] as $r) show(fputcsv($h, $r)); rewind($h); show(stream_get_contents($h)); rewind($h); while (($r = fgetcsv($h)) !== false) show($r);
file_put_contents($f, "a,\"b\nc\"\n\n\"x\"\"y\",z\n"); $h = fopen($f, "r"); while (($r = fgetcsv($h)) !== false) show($r); fclose($h);
show([copy($f, "$d/b.log"), rename("$d/b.log", "$d/c.log"), file_exists("$d/b.log"), filesize("$d/c.log"), scandir($d), scandir($d, 1), touch("$d/.new", 1000000000), filemtime("$d/.new"), unlink("$d/c.log")]);
show([array_map(fn($x) => basename($x), glob("$d/*")), count(glob("$d/{a,b,.n}*", GLOB_BRACE)), glob("$d/zz*"), count(glob("$d/a.txt")), glob("$d/none")]);
show([file_get_contents("$d/none") === false, unlink("$d/none"), rmdir("$d/none"), filesize("$d/none"), mkdir($d), scandir("$d/none"), fopen("$d/no/x", "w"), rename("$d/none", "$d/z"), realpath("$d/none"), is_readable($f), is_writable($f), is_writable("$d/none")]);
show(str_replace("\\", "/", substr(realpath("$d/./a.txt"), -14)));
foreach (["/a/b/c.txt", "c.txt", "a/b/", "/", "", "a", "/a", "a//b//", "a.b.c", ".x", "x.", "./a", "../a/.."] as $p) show([$p, basename($p), basename($p, ".txt"), str_replace("\\", "/", dirname($p)), str_replace("\\", "/", dirname("$p/x/y", 2)), pathinfo($p, PATHINFO_EXTENSION), pathinfo($p, PATHINFO_FILENAME), array_keys(pathinfo($p))]);
foreach ([["*.txt", "a.txt"], ["*.txt", "a.TXT"], ["a?c", "abc"], ["[a-c]x", "bx"], ["[!a-c]x", "bx"], ["*", ""], ["a*b*c", "aXbYc"], ["a*b*c", "aXbY"], ["\\*", "*"], ["a/*", "a/b/c"]] as $x) echo fnmatch($x[0], $x[1]) ? 1 : 0; echo "\n";
putenv("PH_TEST=è 1"); show([getenv("PH_TEST"), getenv("PH_NONE"), getenv()["PH_TEST"], putenv("PH_TEST"), getenv("PH_TEST")]);
$h = fopen("$d/big", "w+"); for ($i = 0; $i < 5000; $i++) fwrite($h, "$i:" ~ str_repeat("x", $i % 97) ~ "\n"); show(ftell($h)); rewind($h); $n = 0; $z = 0; while (($l = fgets($h)) !== false) { $n++; $z += strlen($l) * $n; } show([$n, $z, ftell($h)]); fclose($h); show(md5(file_get_contents("$d/big")));
foreach (scandir($d) as $x) if ($x[0] != "." || $x == ".new") unlink("$d/$x"); show(rmdir($d));
