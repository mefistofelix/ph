// who writes in a file waits for who is writing already: its coroutine, not the others. On both the databases
fn show($x) { echo json_encode($x, 1024 + 256), "\n"; }
fn later($db) { $n = $db.exec("insert into t (who) values ('b')"); $globals.log[] = "b wrote $n"; return $db.lastInsertId(); }
fn many($at, $name) { $db = PDO($at); $s = $db.prepare("insert into t (who) values (?)"); for ($i = 0; $i < 50; $i++) $s.execute(["$name $i"]); return $i; }
foreach (["sqlite", "turso"] as $driver) {
    echo "-- $driver\n";
    $file = tempnam(sys_get_temp_dir(), "phw"); unlink($file); $at = "$driver:$file";
    $a = PDO($at); $b = PDO($at);
    show($a.query("pragma journal_mode = wal").fetchColumn()); $a.exec("create table t (id integer primary key, who text); insert into t (who) values ('first'), ('second')");
    show($b.query("select who from t order by id").fetchAll(PDO.FETCH_COLUMN));
    $a.exec("begin immediate"); $a.exec("insert into t (who) values ('a')");
    $b.setAttribute(PDO.ATTR_TIMEOUT, 0); $t = clock();
    try { $b.exec("insert into t (who) values ('too early')"); echo "??\n"; } catch (Error $e) { echo $e.message, " ", clock() - $t < 0.5 ? "at once" : "late", "\n"; }
    $b.setAttribute(PDO.ATTR_TIMEOUT, 1); $t = clock();
    try { $b.exec("insert into t (who) values ('not in time')"); echo "??\n"; } catch (Error $e) { echo $e.message, " ", clock() - $t > 0.9 ? "after a while" : "early", "\n"; }
    $b.setAttribute(PDO.ATTR_TIMEOUT, 10);
    $s = $b.prepare("insert into t (who) values ('cancelled')"); $gone = runco $s.execute(); sleep(0.02);
    try { $s.execute(); echo "??\n"; } catch (Error $e) { echo $e.message, "\n"; }
    $gone.cancel(); try { $gone.wait(); } catch (Error $e) { echo $e.message, "\n"; }
    $globals.log = []; $other = runco later($b);
    for ($i = 0; $i < 3; $i++) { sleep(0.02); $globals.log[] = "tick $i"; }
    $globals.log[] = "a commits"; $a.commit();
    show($other.wait()); show($globals.log);
    show($a.query("select who from t order by id").fetchAll(PDO.FETCH_COLUMN));
    $all = []; foreach (["x", "y", "z"] as $name) $all[] = runco runth many($at, $name); foreach (["u", "v"] as $name) $all[] = runco many($at, $name);
    foreach ($all as $i: $x) $all[$i] = $x.wait(); show($all);
    show($a.query("select substr(who, 1, 1), count(*) from t where length(who) > 2 and who not in ('first', 'second') group by 1 order by 1").fetchAll(PDO.FETCH_KEY_PAIR));
    $a = $b = $s = $gone = $other = $all = $x = null; foreach (["", "-wal", "-shm"] as $end) if (is_file("$file$end")) unlink("$file$end"); show(is_file($file));
}
