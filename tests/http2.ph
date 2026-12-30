// HTTP/2 of the server: many requests at once on one connection. The client is curl, that has it from the same library, so what matters is what the page gets and what comes back
$log = []; $s = stream_socket_server("tcp://127.0.0.1:0"); $at = $globals.at = stream_socket_get_name($s, false); $globals.log = channel(9);
$t = runco http_serve($s, fn($req) {
    switch ($req.path) {
        case "/big": echo str_repeat("0123456789", 100000); break;
        case "/pieces": foreach ([1, 2, 3] as $i) { echo "piece $i;"; flush(); } break;
        case "/large": foreach ([1, 2, 3] as $i) { echo str_repeat("$i", 3000000); flush(); } break;
        case "/fail": echo "x"; flush(); throw error("Error", "half way");
        case "/error": echo "lost"; throw error("Error", "at once");
        case "/none": http_response_code(204); break;
        case "/set": header("X-One: 1"); header("X-One: 2", false); header("Connection: close"); header("Content-Type: text/plain"); setcookie("a", "b"); echo "set"; break;
        case "/forever": try { while (true) { echo str_repeat("x", 1000); flush(); sleep(0.001); } } finally { $globals.log.send("it went away"); } break;
        case "/slow": sleep(0.05); echo $req.query.n; break;
        default: unset($req.headers.accept, $req.headers.host, $req.ip); echo json_encode($req, JSON_UNESCAPED_SLASHES);
    }
}, ["max_body": 100000, "threads": 1]);
fn ask($path, $o = []) { // status, text
    $c = curl_init("http://{$globals.at}$path");
    curl_setopt_array($c, array_replace([CURLOPT_RETURNTRANSFER: true, CURLOPT_HTTP_VERSION: CURL_HTTP_VERSION_2_PRIOR_KNOWLEDGE], $o));
    $r = curl_exec($c);
    return curl_getinfo($c, CURLINFO_HTTP_CODE) ~ " " ~ ($r === false ? preg_replace("/stream \\d+/", "stream", curl_error($c)) : $r) ~ "\n";
}
echo ask("/a%20b?x=1&y[]=2"), ask("/form", [CURLOPT_POSTFIELDS: "a=1&b[]=2", CURLOPT_COOKIE: "q=1; r=2", CURLOPT_HTTPHEADER: ["X-Mine: 1", "X-Mine: 2"]]), ask("/put", [CURLOPT_CUSTOMREQUEST: "PUT", CURLOPT_POSTFIELDS: str_repeat("x", 20)]);
echo ask("/pieces"), ask("/none"), ask("/error"), ask("/fail"), ask("/head", [CURLOPT_NOBODY: true]), ask("/a", [CURLOPT_POSTFIELDS: str_repeat("x", 200000)]), ask("/a", [CURLOPT_HTTPHEADER: array_map(fn($i) => "X-$i: " ~ str_repeat("x", 15000), range(1, 5))]);
echo preg_replace("/date: .*/", "date", str_replace("\r", "", ask("/set", [CURLOPT_HEADER: true])));
echo ask("/big") === "200 " ~ str_repeat("0123456789", 100000) ~ "\n" ? "the same\n" : "different\n";
$from = microtime(true); $all = []; for ($i = 0; $i < 100; $i++) $all[] = runco ask($i % 10 ? "/slow?n=$i" : "/large", [CURLOPT_PIPEWAIT: true]); $ok = 0;
foreach ($all as $i : $x) $ok += $i % 10 ? $x.wait() === "200 $i\n" : md5($x.wait()) === md5("200 " ~ str_repeat("1", 3000000) ~ str_repeat("2", 3000000) ~ str_repeat("3", 3000000) ~ "\n");
echo "$ok pages at once\n";
echo substr(ask("/forever", [CURLOPT_TIMEOUT_MS: 100]), 0, 4), $globals.log.recv(), "\n";
$last = runco ask("/slow?n=last"); sleep(0.02); fclose($s); $t.wait(); echo $last.wait(), "over\n"; // it answers what has been asked
