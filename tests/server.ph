// The HTTP server and WebSocket, with a client made of sockets. The pages of examples/05_server.ph are tested by hand: it does not end.
$log = tempnam(sys_get_temp_dir(), "phl"); fn note($log, $what) => file_put_contents($log, json_encode($what) ~ "\n", FILE_APPEND); fn notes($log) { $all = file($log); $new = array_slice($all, $globals.seen ?? 0); $globals.seen = count($all); return array_map(fn($line) => json_decode($line, true), $new); } // a file: requests have nothing else in common
$s = stream_socket_server("tcp://127.0.0.1:0"); $at = $globals.at = stream_socket_get_name($s, false);
$globals.name = "server";
fn who() { sleep(0.02); return $globals.name; }
fn long($n) { $s = ""; for ($i = 0; $i < $n; $i++) $s ~= $i ~ ","; return $s; }
$server = runco http_serve($s, fn($req) {
    switch ($req.path) {
        case "/show": unset($req.headers, $req.ip); echo json_encode($req); break;
        case "/heads": echo json_encode($req.headers); break;
        case "/who": $was = $globals.name; $globals.name = $req.query.n; echo $was, " ", who(); break;
        case "/pieces": foreach ([1, 2, 3] as $i) { echo "piece $i;"; flush(); } break;
        case "/long": if ($req.query.p) foreach ([1, 2, 3] as $i) { echo long($i * 20000); flush(); } else echo "a", long(400000), "z"; break;
        case "/length": header("Content-Length: 6"); echo "abc"; flush(); echo "def"; break;
        case "/short": header("Content-Length: 60"); echo "abc"; flush(); break;
        case "/child": $t = runco fn() { echo "child "; }; $t.wait(); echo "parent"; break;
        case "/set": header("X-One: 1"); header("X-One: 2", false); header("x-two: 1"); header("X-Two: 2"); header("X-Three: 3"); header_remove("x-three"); header("X-Bad: a\r\nb"); header("no colon"); header("Content-Type: text/plain", true, 201);
            setcookie("a", "x y;"); setcookie("b"); setrawcookie("c", "r%w", ["path": "/p", "domain": "h.it", "secure": true, "httponly": true, "samesite": "Lax"]);
            echo count(headers_list()), " ", http_response_code(), " ", json_encode(headers_sent()); flush(); header("X-Late: 1"); echo " ", json_encode(headers_sent()); break;
        case "/moved": header("Location: /x"); break;
        case "/moved/307": header("Location: /x", true, 307); break;
        case "/tea": header("HTTP/1.1 418 Tea"); echo http_response_code(); break;
        case "/none/204": http_response_code(204); echo "nobody sees it"; break;
        case "/exit": try { runco fn() { echo "in"; exit; }; sleep(1); echo "never"; } finally { note($log, "finally"); } break;
        case "/half": echo "half"; flush(); throw error("Error", "half way");
        case "/error": ob_start(); echo "lost"; header("X-Lost: 1"); throw error("Error", "a page that fails");
        case "/forever": try { while (true) { echo str_repeat("x", 1000); flush(); sleep(0.001); } } finally { note($log, "it went away"); } break;
        case "/readfile": header("Content-Type: application/octet-stream"); readfile($req.query.f); break;
        case "/upper": $w = websocket($req); while (($m = $w.recv()) !== null) $w.send(strtoupper($m), $w.binary()); note($log, $w.closed()); break;
        default: http_response_code(404); echo "no ", $req.method, " ", $req.path;
    }
}, ["max_body": 200000, "timeout": 5, "threads": 1]);

fn raw($text, $wait = true) { // what comes back, until the server closes
    $c = stream_socket_client("tcp://{$globals.at}"); fwrite($c, str_replace("\n", "\r\n", $text));
    if ($wait) stream_socket_shutdown($c, 1);
    return preg_replace("/Date: [^\n]*\n/", "", str_replace("\r\n", "\n", stream_get_contents($c)));
}
fn get($path, $more = "") => raw("GET $path HTTP/1.1\nHost: h\n$more\n");
fn title($s) { echo "\n## $s\n"; }

title("requests"); echo get("/show?a[]=1&a[k]=2&b.c=%26&d"), "\n";
echo raw("POST http://h/show%20me/../x?q=1 HTTP/1.1\nHost: h\nContent-Length: 0\n\n"), "\n";
echo raw("POST /show HTTP/1.1\nHost: h\nContent-Type: application/x-www-form-urlencoded; charset=utf-8\nTransfer-Encoding: chunked\nCookie: a=1; b=x%20y\nCookie: c=3\n\n4\nx=1&\n5;ext=1\ny[]=2\n0\nTrailer: 1\n\n"), "\n";
echo get("/heads", "X-One: 1\nx-one: 2\nX-Empty:\n"), "\n";
title("one after the other, on the same connection");
echo raw("GET /who?n=1 HTTP/1.1\nHost: h\n\nPOST /none HTTP/1.1\nHost: h\nContent-Length: 3\n\nabcGET /who?n=2 HTTP/1.1\nHost: h\nConnection: close\n\nGET /who?n=3 HTTP/1.1\nHost: h\n\n", false), "\n";
title("each one has its own globals"); $all = []; foreach ([1, 2, 3] as $i) $all[] = runco file_get_contents("http://$at/who?n=$i"); foreach ($all as $t) echo $t.wait(), "\n"; echo $globals.name, "\n";
title("answers"); echo get("/pieces"), "\n"; echo raw("GET /pieces HTTP/1.0\n\n"), "\n"; echo raw("GET /none HTTP/1.0\nConnection: keep-alive\n\n"), "\n"; echo raw("HEAD /none HTTP/1.1\nHost: h\n\n"), "\n"; echo raw("HEAD /pieces HTTP/1.1\nHost: h\n\n"), "\n";
echo get("/length"), "\n"; echo get("/short"), "\n"; echo get("/child"), "\n"; echo get("/exit"), "\n"; print_r(notes($log));
title("headers"); foreach (["set", "moved", "moved/307", "tea", "none/204"] as $p) echo get("/$p"), "\n"; var_dump(http_response_code(), headers_sent(), headers_list());
title("refused"); foreach (["GET / HTTP/1.1\n\n", "GET / HTTP/1.1\nHost: a\nHost: b\n\n", "hello\n\n", "GET / HTTP/1.1\nHost: h\nContent-Length: 1\nTransfer-Encoding: chunked\n\n", "POST / HTTP/1.1\nHost: h\nContent-Length: 200001\n\n",
    "GET / HTTP/1.1\nHost: h\nX: " ~ str_repeat("x", 70000) ~ "\n\n", "POST / HTTP/1.1\nHost: h\nTransfer-Encoding: chunked\n\n30d41\n" ~ str_repeat("x", 200001) ~ "\n0\n\n", "GET / HTTP/1.1\nHost : h\n\n", "GET /a b HTTP/1.1\nHost: h\n\n"] as $r) echo explode("\n", raw($r, false))[0], "\n";
title("a form with files"); $b = "--B\nContent-Disposition: form-data; name=\"a[x]\"\n\n1\n--B\nContent-Disposition: form-data; name=\"f\"; filename=\"one; \xC3\xA8.txt\"\nContent-Type: a/b\nContent-Type: text/plain\n\nline\n--b\n\n--B\nContent-Disposition: form-data; name=g[]; filename=two\n\n\n--B\nContent-Disposition: form-data; name=\"h\"; filename=\"\"\n\n\n--B--\n";
$b = str_replace("\n", "\r\n", $b); $r = file_get_contents("http://$at/show", false, ["http": ["method": "POST", "header": "Content-Type: multipart/form-data; boundary=\"B\"", "content": $b]]); $r = json_decode($r, true); print_r($r.post); print_r($r.files);
title("who asks can go away"); $c = stream_socket_client("tcp://$at"); fwrite($c, "GET /forever HTTP/1.1\r\nHost: h\r\n\r\n"); fread($c, 100); fclose($c); while (!($seen = notes($log))) sleep(0.01); echo $seen[0], "\n";
title("a file in pieces"); $f = tempnam(sys_get_temp_dir(), "phs"); file_put_contents($f, random_bytes(3000000)); echo md5(file_get_contents("http://$at/readfile?f=" ~ urlencode($f))) === md5_file($f) ? "the same" : "different", "\n"; unlink($f);
title("long pages"); $p = "a" ~ long(400000) ~ "z"; $all = []; for ($i = 0; $i < 4; $i++) $all[] = runco file_get_contents("http://$at/long"); foreach ($all as $t) echo $t.wait() === $p ? "the same" : "different", "\n";
echo file_get_contents("http://$at/long?p=1") === long(20000) ~ long(40000) ~ long(60000) ? "the same" : "different", "\n";
$c = stream_socket_client("tcp://$at"); fwrite($c, "GET /long HTTP/1.1\r\nHost: h\r\n\r\nHEAD /long HTTP/1.1\r\nHost: h\r\n\r\nGET /child HTTP/1.1\r\nHost: h\r\nConnection: close\r\n\r\n"); sleep(0.05); // who reads late gets it all, and what comes after
$r = explode("\r\n\r\n", stream_get_contents($c)); echo count($r), " ", str_starts_with($r[1], $p ~ "HTTP/1.1 200 OK\r\n") ? "the same" : "different", " ", str_contains($r[2], "Content-Length: 12\r\n") ? "" : "?", $r[3], "\n";

title("WebSocket"); $w = websocket("ws://$at/upper"); foreach (["ciao", "", str_repeat("a", 126), str_repeat("b", 65536), "\u{e8}"] as $m) { $w.send($m); echo strlen($w.recv()), $w.binary() ? " binary" : " text", "\n"; }
$w.send("\xff\x00a", true); echo bin2hex($w.recv()), $w.binary() ? " binary" : " text", "\n"; try { $w.recv(0.01); } catch (TimeoutError $e) { echo $e.message, "\n"; }
$w.close(3000, "enough"); var_dump($w.recv(), $w.send("late")); while (!($seen = notes($log))) sleep(0.01); echo json_encode([$w.closed(), $seen]), "\n";
fn frames($hex) { // by hand: the mask is zero. What comes back
    $c = stream_socket_client("tcp://{$globals.at}"); fwrite($c, "GET /upper HTTP/1.1\r\nHost: h\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\nSec-WebSocket-Version: 13\r\n\r\n" ~ hex2bin(str_replace([" ", "_"], ["", "00000000"], $hex))); stream_socket_shutdown($c, 1);
    $head = ""; while (($l = fgets($c)) !== "\r\n") $head ~= $l;
    return [$head, bin2hex(stream_get_contents($c))];
}
echo frames("8880_")[0]; foreach (["in pieces, with a ping between them": "0182_6162 8981_70 8081_63 8882_03e8", "no mask": "810161", "a reserved bit": "c181_61", "nothing to go on with": "8081_61", "not UTF-8": "8181_ff", "too long": "82ff0000000001000001_", "the other goes away": "8181_61"] as $what: $x) echo "$what: ", frames($x)[1], "\n";
echo get("/upper"), "\n";
title("the errors, that also go to stderr"); echo get("/error"), "\n"; echo get("/half"), "\n"; echo get("/show"), "\n";
$server.cancel(); try { $server.wait(); } catch (Error $e) { echo $e.message, "\n"; } $server = $s = null; unlink($log); var_dump(stream_socket_client("tcp://$at", ref $code, ref $why, 1.0));
exit(0);
