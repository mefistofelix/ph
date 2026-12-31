// files that change: what happened, once, whatever the system says
$dir = str_replace("\\", "/", sys_get_temp_dir()) ~ "/ph_watch_" ~ getmypid();
mkdir("$dir/sub", 0o777, true);
fn told($w, $dir) { // all until it is quiet
    $out = []; $limit = 5.0;
    try { while (true) { foreach ($w.next($limit) as $e) $out[] = $e.type ~ " " ~ str_replace("$dir/", "", ($e.from ?? null) ? $e.from ~ " > " ~ $e.path : $e.path ?? $e.message); $limit = 0.4 } } catch (TimeoutError $e) { }
    sort(ref $out); // from different files they can come in any order
    return implode(", ", $out);
}
$w = watch($dir, null, ["delay": 0.05, "ignore": ["*.tmp", "node_modules"]]);
echo get_debug_type($w), "\n";
file_put_contents("$dir/a.txt", "1"); file_put_contents("$dir/a.txt", "2"); echo "new, and written twice: ", told($w, $dir), "\n";
$slow = watch($dir, null, ["delay": 0.5]); for ($i = 0; $i < 20; $i++) file_put_contents("$dir/a.txt", "3$i"); echo "written twenty times: ", told($slow, $dir), "\n"; $slow.close(); told($w, $dir);
file_put_contents("$dir/sub/b.txt", "1"); echo "below: ", told($w, $dir), "\n";
rename("$dir/a.txt", "$dir/sub/c.txt"); echo "moved: ", told($w, $dir), "\n";
rename("$dir/sub/c.txt", "$dir/sub/d.txt"); echo "another name: ", told($w, $dir), "\n";
file_put_contents("$dir/x.tmp", "1"); mkdir("$dir/node_modules"); file_put_contents("$dir/node_modules/y", "1"); file_put_contents("$dir/z", "1"); echo "some do not matter: ", told($w, $dir), "\n";
unlink("$dir/z"); echo "gone: ", told($w, $dir), "\n";
mkdir("$dir/new"); sleep(0.2); file_put_contents("$dir/new/e", "1"); echo "in a new directory: ", told($w, $dir), "\n";
$wait = runco fn() { return $w.next() }(); sleep(0.001);
try { $w.next() } catch (Error $e) { echo $e.message, "\n" }
$w.close(); echo "closed: ", json_encode([$wait.wait(), $w.next()]), "\n";
$seen = channel(10); $w = watch(["$dir/sub"], fn($e) => $seen.send($e.type ~ " " ~ basename($e.path)), ["delay": 0.05]);
file_put_contents("$dir/sub/f", "1"); echo "a function: ", $seen.recv(5.0), "\n"; $w.close();
try { watch("$dir/nothing") } catch (Error $e) { echo str_starts_with($e.message, "watch(): ") ? "not there\n" : $e.message ~ "\n" }
$w = watch($dir, null, ["poll": 0.1, "delay": 0.05]); sleep(0.15); file_put_contents("$dir/g", "1"); echo "looking by itself: ", told($w, $dir), "\n";
$w = null; $w = watch($dir); file_put_contents("$dir/h", "1"); // nobody looks at it: it ends all the same
foreach (["a.txt", "g", "h", "x.tmp", "node_modules/y", "new/e", "sub/b.txt", "sub/d.txt", "sub/f"] as $f) unlink("$dir/$f");
foreach (["node_modules", "new", "sub", ""] as $f) rmdir("$dir/$f");
