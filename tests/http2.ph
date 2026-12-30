// HTTP/2 and HTTP/3 of the server: many requests at once on one connection. The client is curl, that has them from the same libraries, so what matters is what the page gets and what comes back
$one = tempnam(sys_get_temp_dir(), "pht"); // of localhost, made for this test: nobody trusts it
file_put_contents($one, "-----BEGIN CERTIFICATE-----\nMIIBljCCAT2gAwIBAgIUBirxB5buNBCRXL4GTFl0+k/6Ha4wCgYIKoZIzj0EAwIw\nEjEQMA4GA1UEAwwHcGggdGVzdDAgFw0yNjEyMzAwODM0MzJaGA8yMTI2MTIwNjA4\nMzQzMlowEjEQMA4GA1UEAwwHcGggdGVzdDBZMBMGByqGSM49AgEGCCqGSM49AwEH\nA0IABLQD+bYGB8NupNGOepFgIXJ7VYTxyBxGuYCRwwi0mVZpUu6wS93jsFua+a0b\n97B3GVLWFaWXxO5AzyyraoYZ3NajbzBtMB0GA1UdDgQWBBRCli+/aD0ujBvmn7yC\nY5zjJDAaPzAfBgNVHSMEGDAWgBRCli+/aD0ujBvmn7yCY5zjJDAaPzAPBgNVHRMB\nAf8EBTADAQH/MBoGA1UdEQQTMBGCCWxvY2FsaG9zdIcEfwAAATAKBggqhkjOPQQD\nAgNHADBEAiBZcdFtWpLOOiPwvanLwoRm29dM+TMY9/5cgxF1d8tPlwIgV8uc0Qty\n0y/oaQlkJ13D1Q5snmfxnAR45c7nwnHqQDQ=\n-----END CERTIFICATE-----\n-----BEGIN PRIVATE KEY-----\nMIGHAgEAMBMGByqGSM49AgEGCCqGSM49AwEHBG0wawIBAQQgoq3MqhyFAUJTPPhS\nGkZYfYjIzhyI5pv5X6XbmXJf+kehRANCAAS0A/m2BgfDbqTRjnqRYCFye1WE8cgc\nRrmAkcMItJlWaVLusEvd47BbmvmtG/ewdxlS1hWll8TuQM8sq2qGGdzW\n-----END PRIVATE KEY-----\n");
fn ask($path, $o = []) { // status, text
    $c = curl_init(($globals.version === CURL_HTTP_VERSION_3ONLY ? "https" : "http") ~ "://{$globals.at}$path");
    curl_setopt_array($c, array_replace([CURLOPT_RETURNTRANSFER: true, CURLOPT_SSL_VERIFYPEER: false, CURLOPT_HTTP_VERSION: $globals.version], $o));
    $r = curl_exec($c);
    return curl_getinfo($c, CURLINFO_HTTP_CODE) ~ " " ~ ($r === false ? preg_replace("/^.*stream \\d+/", "stream", curl_error($c)) : $r) ~ "\n";
}
fn trial($version, $options) {
    $globals.version = $version; $globals.log = channel(9);
    $page = fn($req) {
        switch ($req.path) {
            case "/big": echo str_repeat("0123456789", 100000); break;
            case "/pieces": foreach ([1, 2, 3] as $i) { echo "piece $i;"; flush(); } break;
            case "/large": foreach ([1, 2, 3] as $i) { echo str_repeat("$i", 1000000); flush(); } break;
            case "/fail": echo "x"; flush(); throw error("Error", "half way");
            case "/error": echo "lost"; throw error("Error", "at once");
            case "/none": http_response_code(204); break;
            case "/set": header("X-One: 1"); header("X-One: 2", false); header("Connection: close"); header("Content-Type: text/plain"); setcookie("a", "b"); echo "set"; break;
            case "/forever": try { while (true) { echo str_repeat("x", 1000); flush(); sleep(0.001); } } catch (TimeoutError $e) {} finally { $globals.log.send("it went away"); } break;
            case "/slow": sleep(0.05); echo $req.query.n; break;
            default: unset($req.headers.accept, $req.headers.host); echo json_encode($req, JSON_UNESCAPED_SLASHES);
        }
    };
    while (true) { // the port is any that is free, but HTTP/3 wants the same one for UDP too, and Windows keeps some for itself
        $s = stream_socket_server("tcp://127.0.0.1:0"); $globals.at = stream_socket_get_name($s, false); $t = runco http_serve($s, $page, $options);
        try { $t.wait(0.01); } catch (TimeoutError $e) { break; } catch (Error $e) {}
    }
    if ($options.threads === 1) {
        echo ask("/a%20b?x=1&y[]=2"), ask("/form", [CURLOPT_POSTFIELDS: "a=1&b[]=2", CURLOPT_COOKIE: "q=1; r=2", CURLOPT_HTTPHEADER: ["X-Mine: 1", "X-Mine: 2"]]), ask("/put", [CURLOPT_CUSTOMREQUEST: "PUT", CURLOPT_POSTFIELDS: str_repeat("x", 20)]);
        echo ask("/pieces"), ask("/none"), ask("/error"), ask("/fail"), ask("/head", [CURLOPT_NOBODY: true]), ask("/a", [CURLOPT_POSTFIELDS: str_repeat("x", 200000)]), ask("/a", [CURLOPT_HTTPHEADER: array_map(fn($i) => "X-$i: " ~ str_repeat("x", 15000), range(1, 5))]);
        echo preg_replace("/date: .*/", "date", str_replace("\r", "", ask("/set", [CURLOPT_HEADER: true])));
        echo ask("/big") === "200 " ~ str_repeat("0123456789", 100000) ~ "\n" ? "the same\n" : "different\n";
    }
    foreach ($options.threads === 1 ? [true] : [true, false] as $one) { // on one connection, or on a new one for each
        $all = []; for ($i = 0; $i < 100; $i++) $all[] = runco ask($i % 10 ? "/slow?n=$i" : "/large", $one ? [CURLOPT_PIPEWAIT: true] : [CURLOPT_FRESH_CONNECT: true, CURLOPT_FORBID_REUSE: true]);
        $ok = 0; foreach ($all as $i : $x) $ok += $i % 10 ? $x.wait() === "200 $i\n" : md5($x.wait()) === md5("200 " ~ str_repeat("1", 1000000) ~ str_repeat("2", 1000000) ~ str_repeat("3", 1000000) ~ "\n");
        echo "$ok pages at once\n";
    }
    if ($options.threads === 1) echo substr(ask("/forever", [CURLOPT_TIMEOUT_MS: 100]), 0, 4), ask("/slow?n=then"), $globals.log.recv(5.0), "\n"; // curl tells it with the next request
    else echo substr(ask("/forever", [CURLOPT_TIMEOUT_MS: 100, CURLOPT_FRESH_CONNECT: true, CURLOPT_FORBID_REUSE: true]), 0, 4), $globals.log.recv(5.0), "\n"; // or it does not, and with UDP only the silence says it
    $last = runco ask("/slow?n=last", [CURLOPT_FRESH_CONNECT: true]); sleep(0.02); fclose($s); $t.wait(); echo $last.wait(), "over\n"; // it answers what has been asked
}
$o = ["max_body": 100000, "threads": 1]; $tls = [...$o, "ssl": ["local_cert": $one], "http3": true];
echo "-- HTTP/2\n"; trial(CURL_HTTP_VERSION_2_PRIOR_KNOWLEDGE, $o);
echo "-- HTTP/3\n"; trial(CURL_HTTP_VERSION_3ONLY, $tls);
echo "-- many threads\n"; trial(CURL_HTTP_VERSION_3ONLY, [...$tls, "threads": 3, "every": 0.02, "timeout": 1]);
unlink($one);
