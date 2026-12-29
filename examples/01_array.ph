// Ordered arrays, copy-on-write, autovivification, missing paths.
$user = ["name": "Ada", "tags": ["math"]];
$copy = $user;
$copy["tags"][] = "code";
echo count($user["tags"]), " ", count($copy["tags"]), "\n";      // 1 2

echo $user["address"]["city"] ?? "unknown", "\n";            // unknown

$visits = [["it", 3], ["fr", 1], ["it", 4]];
foreach ($visits as [$country, $n]) {
    $stats[$country]["total"] += $n;
    $stats[$country]["list"][] = $n;
}
foreach ($stats as $country: $s) {
    echo "{$country}: {$s["total"]} (" ~ implode(",", $s["list"]) ~ ")\n";
}
// it: 7 (3,4)
// fr: 1 (1)

$mixed = [10, 20, "k": "v", 30];
echo json_encode($mixed), "\n";                                         // {"0":10,"1":20,"k":"v","2":30}
