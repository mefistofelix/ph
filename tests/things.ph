// things of C: one object, however many names it has; it ends when nobody has it
fn t($name, $f) { try { $r = $f(); echo $name, ": ", json_encode($r), "\n"; } catch (Error $e) { echo $name, ": ", $e.type, ": ", $e.message, "\n"; } }
$db = PDO("sqlite::memory:"); $two = $db; $two.exec("create table t (a)"); $two.exec("insert into t values (1), (2), (3)");
t("same one", fn() => $db.query("select count(*) from t").fetchColumn());
t("equal", fn() => [$db == $two, $db === $two, $db == PDO("sqlite::memory:"), $db == null, !$db]);
t("no method", fn() => $db.nothing());
t("read a field", fn() => $db.x);
t("isset", fn() => isset($db.x));
t("read an element", fn() => $db["a"]);
try { $db.x = 1; echo "wrote\n"; } catch (Error $e) { echo "write a field: ", $e.type, ": ", $e.message, "\n"; }
try { $db["k"]["j"] = 1; echo "wrote\n"; } catch (Error $e) { echo "write an element: ", $e.type, ": ", $e.message, "\n"; }
try { $db[] = 1; echo "wrote\n"; } catch (Error $e) { echo "append: ", $e.type, ": ", $e.message, "\n"; }
try { unset($db.x); echo "unset fine\n"; } catch (Error $e) { echo "unset: ", $e.type, ": ", $e.message, "\n"; }
t("json", fn() => $db);
t("count", fn() => count($db));
t("text", fn() => "$db");
t("sum", fn() => $db + 1);
t("too few", fn() => $db.exec());
t("too many", fn() => $db.exec("select 1", 2, 3));
t("in an array", fn() => [["d": $db]][0]["d"].query("select max(a) from t").fetchColumn());
$copy = [$db, "x": $db]; $copy["x"] = null; unset($copy[0]);
fn rows($d) { return $d.query("select a from t order by a"); }
foreach (rows($db) as $k: $r) echo $k, "=", $r.a, " "; echo "\n";
foreach (rows($db) as $r) { if ($r.a == 2) break; echo $r.a, "\n"; }
$q = rows($db); $db = null; $two = null; // the statement keeps the database
echo json_encode($q.fetchAll(PDO.FETCH_COLUMN)), "\n"; $q = null;
echo gettype($q), " ", is_array($q) ? "array" : "not array", "\n";
$d = PDO("sqlite::memory:"); var_dump($d); print_r($d); echo "\n";
$db = PDO("sqlite::memory:"); $a = [$db, 1];
echo json_encode($a), "\n"; var_dump($a); print_r($a); echo serialize([1]), count($a, 1), "\n";
echo in_array($db, $a) ? "in" : "out", " ", array_search(1, $a), "\n"; $b = $a; echo $a == $b ? "eq" : "ne", "\n"; sort(ref $a); echo count($a), "\n";
fn f($x) { $x[] = 5; return $x; } echo count(f($a)), "\n"; echo $a[0] === $db || $a[1] === $db ? "same" : "other", "\n";
$globals.keep = null; $globals.keep = $db; $globals.globals_test = $db; fn g() { return $globals.globals_test.query("select 7").fetchColumn(); } echo g(), "\n";
runco g() with $globals; echo "end\n";
fn h($f) { try { echo json_encode($f()), "\n"; } catch (Error $e) { echo $e.type, ": ", $e.message, "\n"; } }
h(fn() => count($db)); h(fn() => strlen($db)); h(fn() => array_keys($db)); h(fn() => [gettype($db), get_debug_type($db), is_object($db), is_array($db)]); h(fn() => serialize([$db])); h(fn() => array_unique([$db, $db]).length ?? count(array_unique([$db, $db])));
$db.exec("create table z (a); insert into z values (1)");
h(fn() => json_encode($db.query("select a, json('{') from z").fetchAll()));
fn bad($db) { $s = $db.query("select 1 as a union all select json('{')"); foreach ($s as $r) echo "row ", json_encode($r), "\n"; } h(fn() => bad($db));
memdef P { int x; int y; }
$p = P(["x": 1, "y": 2]); var_dump([$p]); print_r([$p]); var_export([$p]); echo serialize([$p]), gettype($p), "\n";
