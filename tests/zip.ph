// archives, with the methods of PHP for all the formats, and the other compressions
$dir = str_replace("\\", "/", sys_get_temp_dir()) ~ "/ph_zip_" ~ getmypid();
mkdir("$dir/src/sub", 0o777, true); file_put_contents("$dir/src/a.txt", "from a file"); file_put_contents("$dir/src/sub/b.bin", str_repeat("\x00\xff", 50000));
fn names($z) { $n = []; for ($i = 0; $i < $z.count(); $i++) $n[] = $z.getNameIndex($i); return json_encode($n, JSON_UNESCAPED_SLASHES | JSON_UNESCAPED_UNICODE); }
foreach (["zip", "tar", "tar.gz", "tar.bz2", "tar.xz", "tar.zst", "7z", "cpio"] as $ext) {
    $z = ZipArchive();
    echo $ext, ": ", json_encode([$z.open("$dir/x.$ext"), $z.open("$dir/x.$ext", ZipArchive.CREATE), $z.addFromString("t.txt", "hello"), $z.addFromString("è/ü.txt", "names"), $z.addEmptyDir("empty"), $z.addFile("$dir/src", "src"), $z.close()]), " ";
    $z.open("$dir/x.$ext"); echo names($z), " ", $z.getFromName("t.txt"), " ", $z.getFromName("è/ü.txt"), " ", $z.getFromName("src/a.txt"), " ", $z.getFromName("src/sub/b.bin") === str_repeat("\x00\xff", 50000) ? "same" : "different";
    // changes: the others stay
    echo " ", json_encode([$z.deleteName("è/ü.txt"), $z.renameName("t.txt", "u.txt"), $z.addFromString("src/a.txt", "again"), $z.close(), $z.open("$dir/x.$ext")]), names($z), $z.getFromName("u.txt"), " ", $z.getFromName("src/a.txt"), " ", strlen($z.getFromName("src/sub/b.bin"));
    echo " ", json_encode($z.extractTo("$dir/out")), " ", file_get_contents("$dir/out/src/a.txt"), " ", filesize("$dir/out/src/sub/b.bin"), " ", is_dir("$dir/out/empty") ? "dir" : "no", "\n"; $z.close();
}
$z = ZipArchive();
echo json_encode([$z.open("$dir/none.zip"), $z.getStatusString(), $z.open("$dir/src/a.txt"), $z.open("$dir/x.zip", ZipArchive.CREATE | ZipArchive.EXCL)]), "\n";
$z.open("$dir/x.zip"); $s = $z.statName("u.txt"); echo json_encode([$s.name, $s.index, $s.size, $s.mtime > 1700000000, $z.locateName("U.TXT"), $z.locateName("U.TXT", ZipArchive.FL_NOCASE), $z.locateName("a.txt", ZipArchive.FL_NODIR), $z.getFromName("nothing"), $z.getFromIndex(99), $z.statIndex(99), $z.deleteName("nothing"), $z.renameName("u.txt", "src/a.txt")]), "\n"; $z.close();
$z.open("$dir/x.tar"); echo json_encode([$z.setMtimeName("u.txt", 1000000000), $z.close(), $z.open("$dir/x.tar"), $z.statName("u.txt").mtime]), "\n"; $z.close();
foreach (["STORE": 0, "DEFLATE": 8, "BZIP2": 12, "LZMA": 14, "ZSTD": 93, "XZ": 95] as $k: $m) { // inside of a zip
    $z.open("$dir/m.zip", ZipArchive.CREATE | ZipArchive.OVERWRITE); $z.addFromString("x", str_repeat("compress me ", 1000)); $z.setCompressionName("x", $m); $z.close();
    $z.open("$dir/m.zip"); echo $k, " ", filesize("$dir/m.zip") < 1000 ? "small" : "whole", " ", strlen($z.getFromName("x")), ", "; $z.close();
}
$z.open("$dir/s.zip", ZipArchive.CREATE); $z.addFromString("secret.txt", "nobody knows"); $z.encrypt("key"); $z.close();
$z.open("$dir/s.7z", ZipArchive.CREATE); $z.addFromString("secret.txt", "nobody knows"); $z.encrypt("key"); echo "\nnot in a 7z: ", json_encode([$z.close(), str_replace("$dir/", "", $z.getStatusString()), file_exists("$dir/s.7z")]);
$z.open("$dir/s.zip"); echo "\nencrypted: ", json_encode([$z.statIndex(0).encrypted, $z.getFromIndex(0), $z.getStatusString() !== "", $z.setPassword("wrong"), $z.getFromIndex(0), $z.setPassword("key"), $z.getFromIndex(0)]), "\n"; $z.close();
$z = ZipArchive(); $z.open("$dir/evil.zip", ZipArchive.CREATE); $z.addFromString("../evil.txt", "out"); $z.close(); $z.open("$dir/evil.zip"); echo "going out: ", json_encode([$z.extractTo("$dir/out"), file_exists("$dir/evil.txt")]), "\n"; $z.close();
$z.open("$dir/abs.zip", ZipArchive.CREATE); $z.addFromString("/abs.txt", "in"); $z.addGlob("$dir/src/*.txt", 0, ["remove_all_path": true, "add_path": "g/"]); $z.close(); $z.open("$dir/abs.zip"); echo "inside: ", names($z), json_encode([$z.extractTo("$dir/out", "/abs.txt"), file_get_contents("$dir/out/abs.txt"), $z.extractTo("$dir/out", ["none"]), $z.deleteIndex(0), $z.deleteIndex(1), $z.close(), file_exists("$dir/abs.zip")]), "\n";
$all = array_map(fn($i) => runco fn() { $z = ZipArchive(); $z.open("$dir/x.zip"); return strlen($z.getFromName("src/sub/b.bin")); }(), [1, 2, 3]); echo "together: ", implode(" ", array_map(fn($t) => $t.wait(), $all)), "\n";
// texts
$t = str_repeat("the quick brown fox ", 500);
foreach (["bz": [fn($x) => bzcompress($x), fn($x) => bzdecompress($x)], "zstd": [fn($x) => zstd_compress($x, 19), fn($x) => zstd_uncompress($x)], "brotli": [fn($x) => brotli_compress($x), fn($x) => brotli_uncompress($x)], "xz": [fn($x) => xzencode($x), fn($x) => xzdecode($x)]] as $k: $f) {
    $c = $f[0]($t); echo $k, " ", strlen($c) < 200 ? "small" : strlen($c), " ", $f[1]($c) === $t ? "same" : "different", " ", $f[1]($f[0]("")) === "" ? "empty" : "?", " ", json_encode([$f[1]("nonsense"), $f[1](substr($c, 0, 20))]), " ", error_get_last().message, "\n";
}
fn clear($d) { foreach (scandir($d) as $f) if ($f !== "." && $f !== "..") { if (is_dir("$d/$f")) clear("$d/$f"); else unlink("$d/$f"); } rmdir($d); }
clear($dir);
