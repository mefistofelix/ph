// JSONata: a language that asks and changes JSON, on the values of ph
$shop = ["name": "Corner", "orders": [
    ["id": 1, "items": [["sku": "pen", "price": 2.5, "n": 4], ["sku": "book", "price": 12, "n": 1]]],
    ["id": 2, "items": [["sku": "ink", "price": 7.25, "n": 2]]],
    ["id": 3, "items": []]]]
foreach (["name", "orders.items.sku", "orders[id = 2].items.price", "\$sum(orders.items.(price * n))", "orders.{\"id\": id, \"total\": \$sum(items.(price * n))}", "orders.items{sku: n}", "nothing.at.all", "orders[0]", "\$count(orders)", "\$.name & \"!\"",
    "\$map(orders, function(\$o) { \$o.id * 10 })", "orders.items^(>price).sku", "\$uppercase(name)", "orders.items[price > 5]"] as $e) echo $e, "\n    ", json_encode(jsonata($e, $shop)), "\n"
// what the expression can use: values and functions of ph
echo json_encode(jsonata("orders.items[price < \$most].sku", $shop, ["most": 10])), "\n"
$rate = 1.5
echo json_encode(jsonata("orders.items.\$tax(price)", $shop, ["tax": fn($p) { return $p * $rate }])), "\n"
echo json_encode(jsonata("\$pair(1, [\"a\", {\"b\": null}])", null, ["pair": fn($a, $b) { return ["first": $a, "then": $b] }])), "\n"
echo type(jsonata("1 + 1")), " ", type(jsonata("1 / 4")), " ", type(jsonata("\"x\"")), " ", type(jsonata("missing", [])), "\n"
// JSON from outside does not have to become a value first
echo jsonata_json("\$sum(a.b)", '{"a": [{"b": 1}, {"b": 2.5}], "other": [1, 2, 3]}'), " ", jsonata_json("a[0]", '{"a": [{"b": "à"}]}'), " ", json_encode(jsonata_json("no", "{}")), "\n"
foreach ([fn() => jsonata("a +"), fn() => jsonata("\$uppercase(1)"), fn() => jsonata("\$f(1)", 1, ["f": fn($x) { throw ["type": "Mine", "message": "no $x"] }]), fn() => jsonata("a", NAN), fn() => jsonata("\$x", 1, ["x": INF]), fn() => jsonata("\$f(1)", 1, ["f": fn($x) => INF]),
    fn() => jsonata("(\$f := function(\$n) { \$f(\$n + 1) + 1 }; \$f(1))"), fn() => jsonata_json("a", "{"), fn() => jsonata("\$error(\"stop\")"), fn() => jsonata("\xff")] as $f) try { echo json_encode($f()), "\n" } catch (Error $e) { echo $e.type, ": ", $e.message, "\n" }
echo jsonata("(\$f := function(\$n) { \$n = 0 ? \"end\" : \$f(\$n - 1) }; \$f(20000))"), "\n"
echo json_encode(jsonata("\$f(3)", 1, ["f": fn($x) { return jsonata("\$g(\$)", $x, ["g": fn($y) => $y + 1]) }])), "\n"
fn work() { $s = 0; for ($j = 0; $j < 300; $j++) $s += jsonata("\$sum(\$.a) + $j", [["a": 1], ["a": $j]]); return $s }
$all = []
for ($i = 0; $i < 4; $i++) $all[] = runco runth work()
echo array_sum(array_map(fn($t) => $t.wait(), $all)), "\n"
