// TLS: sockets, http_serve and WebSocket. The certificates were made for this test and nobody trusts them: one is for localhost and 127.0.0.1, the other for *.second.it
$one = tempnam(sys_get_temp_dir(), "pht"); $two = tempnam(sys_get_temp_dir(), "pht");
file_put_contents($one, "-----BEGIN CERTIFICATE-----\nMIIBljCCAT2gAwIBAgIUBirxB5buNBCRXL4GTFl0+k/6Ha4wCgYIKoZIzj0EAwIw\nEjEQMA4GA1UEAwwHcGggdGVzdDAgFw0yNjEyMzAwODM0MzJaGA8yMTI2MTIwNjA4\nMzQzMlowEjEQMA4GA1UEAwwHcGggdGVzdDBZMBMGByqGSM49AgEGCCqGSM49AwEH\nA0IABLQD+bYGB8NupNGOepFgIXJ7VYTxyBxGuYCRwwi0mVZpUu6wS93jsFua+a0b\n97B3GVLWFaWXxO5AzyyraoYZ3NajbzBtMB0GA1UdDgQWBBRCli+/aD0ujBvmn7yC\nY5zjJDAaPzAfBgNVHSMEGDAWgBRCli+/aD0ujBvmn7yCY5zjJDAaPzAPBgNVHRMB\nAf8EBTADAQH/MBoGA1UdEQQTMBGCCWxvY2FsaG9zdIcEfwAAATAKBggqhkjOPQQD\nAgNHADBEAiBZcdFtWpLOOiPwvanLwoRm29dM+TMY9/5cgxF1d8tPlwIgV8uc0Qty\n0y/oaQlkJ13D1Q5snmfxnAR45c7nwnHqQDQ=\n-----END CERTIFICATE-----\n-----BEGIN PRIVATE KEY-----\nMIGHAgEAMBMGByqGSM49AgEGCCqGSM49AwEHBG0wawIBAQQgoq3MqhyFAUJTPPhS\nGkZYfYjIzhyI5pv5X6XbmXJf+kehRANCAAS0A/m2BgfDbqTRjnqRYCFye1WE8cgc\nRrmAkcMItJlWaVLusEvd47BbmvmtG/ewdxlS1hWll8TuQM8sq2qGGdzW\n-----END PRIVATE KEY-----\n");
file_put_contents($two, "-----BEGIN CERTIFICATE-----\nMIIBkTCCATegAwIBAgIUJbCHUX+VfB1bT/0vJqktg4ulTBQwCgYIKoZIzj0EAwIw\nETEPMA0GA1UEAwwGc2Vjb25kMCAXDTI2MTIzMDA4MzYxMFoYDzIxMjYxMjA2MDgz\nNjEwWjARMQ8wDQYDVQQDDAZzZWNvbmQwWTATBgcqhkjOPQIBBggqhkjOPQMBBwNC\nAAQlAaIQJbL+8UX0q6xKG3bzHNVM8KXjXkjGtmD50oPdxb+DkEEK51sh9ul5yH9c\n4gJ/z8FkZqYyCStv3a8eWjRno2swaTAdBgNVHQ4EFgQUWCzRmTnzw9Av89Lo0E/a\ntth7yHMwHwYDVR0jBBgwFoAUWCzRmTnzw9Av89Lo0E/atth7yHMwDwYDVR0TAQH/\nBAUwAwEB/zAWBgNVHREEDzANggsqLnNlY29uZC5pdDAKBggqhkjOPQQDAgNIADBF\nAiBw8C3SPtkVZd0Vjc4rOVbw3mCUF6O3nInnAx9ieb3yrAIhAIJX+Nqe43OE8B/H\nHjFBfeKpFOCqJwHzPoMqOWneJ3Vn\n-----END CERTIFICATE-----\n-----BEGIN PRIVATE KEY-----\nMIGHAgEAMBMGByqGSM49AgEGCCqGSM49AwEHBG0wawIBAQQgr6LYwGx4wODAoURW\n/24ptZu5BjUEHRJoUPa0NnvQrVehRANCAAQlAaIQJbL+8UX0q6xKG3bzHNVM8KXj\nXkjGtmD50oPdxb+DkEEK51sh9ul5yH9c4gJ/z8FkZqYyCStv3a8eWjRn\n-----END PRIVATE KEY-----\n");
$pem = ["local_cert": $one]; $mine = ["ssl": ["cafile": $one]]; $say = fn($why) => str_replace("self-signed", "self signed", $why);

echo "-- both sides\n";
$s = stream_socket_server("tls://127.0.0.1:0", ref $no, ref $why, 12, ["ssl": $pem]); $at = stream_socket_get_name($s, false); $port = substr(strrchr($at, ":"), 1);
$t = runco fn() { while ($c = stream_socket_accept($s)) runco fn() { while (($l = fgets($c)) !== false) fwrite($c, strtoupper($l)); fclose($c); }; };
$none = ["verify_peer": false];
foreach ([["tls://$at", $mine.ssl], ["ssl://localhost:$port", $mine.ssl], ["tls://$at", null], ["tls://$at", $none], ["tls://$at", ["peer_name": "other.it", ...$mine.ssl]], ["tls://$at", ["verify_peer_name": false, "peer_name": "other.it", ...$mine.ssl]], ["tlsv1.2://$at", $mine.ssl], ["tlsv1.3://$at", $mine.ssl], ["tls://$at", ["allow_self_signed": true]]] as [$a, $o]) {
    $c = stream_socket_client($a, ref $no, ref $why, 5.0, 4, ["ssl": $o]); if (!$c) { echo $say($why), "\n"; continue; }
    fwrite($c, "hello\n"); echo trim(fgets($c)), " ", stream_get_meta_data($c).crypto.protocol, "\n"; fclose($c);
}
$big = str_repeat("0123456789", 100000) ~ "\n"; $c = stream_socket_client("tls://$at", ref $no, ref $why, 5.0, 4, $mine); $w = runco fwrite($c, $big); echo strlen(fgets($c)), " ", $w.wait(), "\n";
stream_socket_shutdown($c, 1); echo json_encode([stream_get_contents($c), feof($c)]), "\n"; fclose($c);
$c = stream_socket_client($at); fwrite($c, "GET / HTTP/1.0\r\n\r\n"); echo json_encode(strlen(stream_get_contents($c)) < 20), "\n"; fclose($c);
$c = stream_socket_client($at); $t0 = clock(); try { fwrite($c, "\x16"); stream_set_timeout($c, 0, 50000); fgets($c); echo "it answered\n"; } catch (TimeoutError $e) { echo $e.message, "\n"; } fclose($c); fclose($s); $t.wait();
$s = stream_socket_server("tls://127.0.0.1:0", ref $no, ref $why, 12, ["ssl": $pem]); $at = stream_socket_get_name($s, false); // who writes and closes at once
$t = runco fn() { foreach (["good day\n", $big] as $x) { $c = stream_socket_accept($s); $n = fwrite($c, $x); fclose($c); echo $n, " written\n"; } $c = stream_socket_accept($s); echo json_encode(fwrite($c, "lost")), " to who goes away\n"; };
foreach ([1, 2] as $i) { $c = stream_socket_client("tls://$at", ref $no, ref $why, 5.0, 4, $mine); echo strlen(stream_get_contents($c)), " read\n"; fclose($c); } $c = stream_socket_client($at); fclose($c); $t.wait(); fclose($s);
$s = stream_socket_server("127.0.0.1:0"); $deaf = stream_socket_get_name($s, false); echo json_encode([stream_socket_client("tls://$deaf", ref $no, ref $why, 0.05), $no, $why]), "\n"; fclose($s);

echo "-- http_serve\n";
$s = stream_socket_server("127.0.0.1:0"); $at = stream_socket_get_name($s, false); $port = substr(strrchr($at, ":"), 1);
$t = runco http_serve($s, fn($r) { switch ($r.path) {
    case "/": echo $r.scheme, " ", $r.method, " ", strlen($r.body); break;
    case "/big": echo str_repeat("0123456789", 300000); break;
    case "/pieces": foreach ([1, 2, 3] as $i) { echo "piece $i;"; flush(); sleep(0.01); } break;
    case "/ws": $w = websocket($r); while (($m = $w.recv()) !== null) $w.send(strtoupper($m)); break;
} }, ["ssl": [...$pem, "SNI_server_certs": ["*.second.it": $two]]]);
$get = fn($path, $more = []) => file_get_contents("https://$at$path", false, ["ssl": $mine.ssl, "http": $more]);
echo $get("/"), "\n", strlen($get("/big")), "\n", $get("/pieces"), "\n", $get("/", ["method": "POST", "content": str_repeat("a", 100000)]), "\n", file_get_contents("https://localhost:$port/", false, $mine), "\n";
$c = curl_init("https://$at/"); curl_setopt_array($c, [CURLOPT_RETURNTRANSFER: true, CURLOPT_CAINFO: $one]); echo curl_exec($c), ", ", curl_exec($c), ", connections: ", curl_getinfo($c, CURLINFO_NUM_CONNECTS), ", ", curl_getinfo($c, CURLINFO_HTTP_VERSION) === CURL_HTTP_VERSION_2 ? "HTTP/2" : "?", "\n"; unset($c);
$w = websocket("wss://$at/ws", [], $mine); $w.send("hello"); echo $w.recv(), " "; $w.send(str_repeat("a", 200000)); echo strlen($w.recv()), "\n"; $w.close();
foreach (["a.second.it", "second.it", "localhost"] as $n) { $c = stream_socket_client("tls://$at", ref $no, ref $why, 5.0, 4, ["ssl": ["peer_name": $n, "cafile": $n === "localhost" ? $one : $two]]); echo $n, ": ", $c ? stream_get_meta_data($c).crypto.alpn_protocol ?? "ok" : $say($why), "\n"; }
$c = stream_socket_client("tls://$at", ref $no, ref $why, 5.0, 4, ["ssl": ["alpn_protocols": "h9,http/1.1", ...$mine.ssl]]); echo stream_get_meta_data($c).crypto.alpn_protocol, "\n"; fclose($c);
$c = stream_socket_client($at); $c2 = stream_socket_client($at); fwrite($c2, "\x16\x03"); echo $get("/"), " while two say nothing\n"; fclose($c); fclose($c2);
echo json_encode(stream_socket_enable_crypto($s, true, null, null, ["ssl": ["local_cert": $two]])), " the certificate changes: ", stream_socket_client("tls://$at", ref $no, ref $why, 5.0, 4, $mine) ? "no" : $say($why), ", who had one goes on: ", $get("/"), "\n"; fclose($s); $t.wait();

echo "-- who comes shows who it is\n";
$s = stream_socket_server("tls://127.0.0.1:0", ref $no, ref $why, 12, ["ssl": [...$pem, "verify_peer": true, "cafile": $two]]); $at = stream_socket_get_name($s, false);
$t = runco fn() { while ($c = stream_socket_accept($s)) { $l = fgets($c); if ($l) fwrite($c, "welcome\n"); fclose($c); } };
foreach ([[], ["local_cert": $two], $pem] as $x) { $c = stream_socket_client("tls://$at", ref $no, ref $why, 5.0, 4, ["ssl": ["cafile": $one, ...$x]]); fwrite($c, "hi\n"); echo json_encode(fgets($c)), "\n"; fclose($c); }
fclose($s); $t.wait();

echo "-- from text to TLS\n";
$s = stream_socket_server("127.0.0.1:0"); $at = stream_socket_get_name($s, false);
$t = runco fn() { for ($i = 0; $i < 2; $i++) { $c = stream_socket_accept($s); fwrite($c, "220 hello\n"); $l = fgets($c); fwrite($c, "220 go\n"); $on = stream_socket_enable_crypto($c, true, STREAM_CRYPTO_METHOD_TLS_SERVER, null, ["ssl": $pem]); echo trim($l), " ", json_encode($on), "\n"; while ($on && ($l = fgets($c)) !== false) fwrite($c, "secret " ~ $l); fclose($c); } };
$c = stream_socket_client("tcp://$at", ref $no, ref $why, 5.0, 4, $mine); fgets($c); fwrite($c, "STARTTLS\n"); fgets($c); $on = stream_socket_enable_crypto($c, true, STREAM_CRYPTO_METHOD_TLSv1_2_CLIENT); echo json_encode($on), " ", stream_get_meta_data($c).crypto.protocol, "\n"; fwrite($c, "a\n"); echo fgets($c); fclose($c);
$c = stream_socket_client($at); fgets($c); fwrite($c, "STARTTLS\nslipped in\n"); echo fgets($c); echo json_encode(str_contains(stream_get_contents($c), "slipped")), "\n"; fclose($c); $t.wait(); fclose($s);

echo "-- wrong ways\n";
$open = fn($o) => stream_socket_server("tls://127.0.0.1:0", ref $no, ref $why, 12, $o);
foreach ([fn() => $open(null), fn() => $open(["ssl": ["local_cert": "nowhere.pem"]]), fn() => $open(["ssl": ["local_cert": $one, "local_pk": $two]]), fn() => $open(["ssl": [...$pem, "peer_fingerprint": "x"]]), fn() => $open(["ssl": [...$pem, "crypto_method": 8]]), fn() => http_serve("127.0.0.1:0", fn($r) => 1, ["ssl": ["verify_peer": false]])] as $f) {
    try { echo json_encode($f()), " ", str_replace([$one, $two], ["one", "two"], error_get_last().message), "\n"; } catch (Error $e) { echo $e.message, "\n"; }
}
unlink($one); unlink($two);
