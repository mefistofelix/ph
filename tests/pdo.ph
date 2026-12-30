// PDO: what PHP gives, on SQLite and on Turso
fn show($x) { echo json_encode($x, 1024 + 256), "\n"; }
fn try_it($f) { try { show($f()); } catch (Error $e) { echo $e.type, ": ", $e.message, "\n"; } }
foreach (["sqlite", "turso"] as $driver) {
$db = PDO("$driver::memory:");
show($db.exec("create table t (id integer primary key, name text unique, price real, data blob); create table u (a, b)"));
$s = $db.prepare("insert into t (name, price, data) values (?, ?, ?)");
foreach ([["one", 1.5, null], ["two", 2, "x"], ["three", null, "è"]] as $row) show([$s.execute($row), $s.rowCount(), $db.lastInsertId()]);
$q = $db.query("select * from t order by id");
show($q.fetch()); show($q.fetch(PDO.FETCH_ASSOC)); show($q.fetch(PDO.FETCH_NUM)); show($q.fetch()); show($q.columnCount());
show($db.query("select name, id from t", PDO.FETCH_KEY_PAIR).fetchAll());
show($db.query("select id, name, price from t").fetchAll(PDO.FETCH_UNIQUE + PDO.FETCH_ASSOC));
show($db.query("select id % 2, name, price from t").fetchAll(PDO.FETCH_GROUP + PDO.FETCH_NUM));
show($db.query("select id % 2, name, price from t").fetchAll(PDO.FETCH_GROUP + PDO.FETCH_BOTH));
show($db.query("select id % 2, name, price from t").fetchAll(PDO.FETCH_GROUP + PDO.FETCH_COLUMN));
show($db.query("select id % 2, name, price from t").fetchAll(PDO.FETCH_UNIQUE + PDO.FETCH_COLUMN));
show($db.query("select name from t order by 1").fetchAll(PDO.FETCH_COLUMN));
show($db.query("select id, name from t").fetchAll(PDO.FETCH_COLUMN, 1));
show($db.query("select 1, 'a' as x, 2.5 as x, null as '7'").fetchAll(PDO.FETCH_ASSOC));
show($db.query("select 1, 'a' as x, 2.5 as x, null as '7'").fetch(PDO.FETCH_BOTH));
$s = $db.prepare("select name from t where id = :id or name = :name order by id desc");
$s.bindValue("id", 2, PDO.PARAM_INT); $s.bindValue(":name", "one"); show($s.execute()); show($s.fetchAll(PDO.FETCH_COLUMN));
show($s.execute([":id": 3, "name": "two"])); show($s.fetchColumn()); show($s.fetchColumn()); show($s.fetchColumn());
$s.execute([":id": 1, "name": "?"]); $s.setFetchMode(PDO.FETCH_NUM); foreach ($s as $row) show($row);
$db.setAttribute(PDO.ATTR_DEFAULT_FETCH_MODE, PDO.FETCH_ASSOC); show($db.query("select id, name from t limit 1").fetchAll());
show([$db.inTransaction(), $db.beginTransaction(), $db.inTransaction(), $db.exec("delete from t"), $db.query("select count(*) from t").fetchColumn(), $db.rollBack(), $db.query("select count(*) from t").fetchColumn()]);
show([$db.beginTransaction(), $db.exec("update t set price = 9 where id < 3"), $db.commit(), $db.query("select sum(price) from t").fetchColumn()]);
show([$db.quote("it's"), $db.quote(""), $db.getAttribute(PDO.ATTR_DRIVER_NAME)]);
show($db.query("select 9223372036854775807, -1, 1e300, '', x'410042'").fetch(PDO.FETCH_NUM));
try_it(fn() => $db.commit()); try_it(fn() => $db.query("select * from nothing")); try_it(fn() => $db.exec("insert into t (name) values ('one')"));
try_it(fn() => $db.prepare("select")); try_it(fn() => $db.prepare("select ?").execute(["a", "b"])); try_it(fn() => $db.prepare("select :a").execute(["c": 1])); try_it(fn() => $db.query(""));
try_it(fn() => $db.query("select 1").fetchAll(PDO.FETCH_COLUMN, 4)); try_it(fn() => $db.query("select 1").fetchAll(PDO.FETCH_KEY_PAIR)); try_it(fn() => $db.query("select 1").fetchColumn(3));
try_it(fn() => PDO("$driver:/no/such/dir/x.db")); try_it(fn() => PDO("nothing:x")); try_it(fn() => $db.exec([]));
$db.beginTransaction(); try_it(fn() => $db.beginTransaction()); $db.rollBack();
$db.exec("insert into u values (1, 2), (3, 4)"); foreach ($db.query("select * from u") as $i: $row) show([$i, $row]);
$s = $db.prepare("select :a, :b, typeof(:c)"); $s.bindValue("a", 1); $s.bindValue(":b", "one"); $s.bindValue("c", "\x00\xff", PDO.PARAM_LOB); // the values stay for the next runs
$s.execute(); show($s.fetch(PDO.FETCH_NUM)); $s.bindValue("a", 2.5); $s.execute(); show($s.fetch(PDO.FETCH_NUM)); $s.execute(); $s.bindValue("c", null); $s.execute(); show($s.fetchAll(PDO.FETCH_NUM));
show($db.prepare("select ?, ?").execute([1, 2])); show($db.query("select a from u where a > 5").fetchAll()); show($db.query("select a from u where a > 5").fetch());
}
