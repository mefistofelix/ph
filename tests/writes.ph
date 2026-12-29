// Many coroutines that write in one stream: each piece whole, in the order of the calls. What was written before exit() is not lost
if (isset($argv[1])) { for ($i = 0; $i < 200; $i++) { runco fn() { fwrite(STDOUT, "out $i\n"); }; runco fn() { fwrite(STDERR, "err $i\n"); }; } sleep(0); exit(3); }
$n = tempnam(sys_get_temp_dir(), "ph"); $f = fopen($n, "w+"); $all = []; $want = ""; for ($i = 0; $i < 300; $i++) { $all[] = runco fn() { fwrite($f, "line $i\n"); fwrite($f, "again $i\n"); }; $want ~= "line $i\n"; } foreach ($all as $t) $t.wait();
rewind($f); $l = stream_get_contents($f); echo str_starts_with($l, $want) ? "in order, " : "mixed, ", substr_count($l, "\n"), " lines\n"; fclose($f); unlink($n);
$me = str_starts_with(basename(PHP_BINARY), "ph") ? [PHP_BINARY, $argv[0]] : [PHP_BINARY];
$p = proc_open([...$me, "child"], [["pipe", "r"], ["pipe", "w"], ["pipe", "w"]], ref $io); $e = runco stream_get_contents($io[2]); $o = stream_get_contents($io[1]);
foreach (["out": $o, "err": $e.wait()] as $k : $t) { $w = ""; for ($i = 0; $i < 200; $i++) $w ~= "$k $i\n"; echo $k, " ", $t === $w ? "whole" : "wrong: " ~ substr_count($t, "\n"), "\n"; } echo proc_close($p), "\n";
