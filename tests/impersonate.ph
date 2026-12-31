// the second curl: the functions are those of curl, but who receives sees a browser
$one = tempnam(sys_get_temp_dir(), "pht"); // of localhost, made for this test: nobody trusts it
file_put_contents($one, "-----BEGIN CERTIFICATE-----\nMIIBljCCAT2gAwIBAgIUBirxB5buNBCRXL4GTFl0+k/6Ha4wCgYIKoZIzj0EAwIw\nEjEQMA4GA1UEAwwHcGggdGVzdDAgFw0yNjEyMzAwODM0MzJaGA8yMTI2MTIwNjA4\nMzQzMlowEjEQMA4GA1UEAwwHcGggdGVzdDBZMBMGByqGSM49AgEGCCqGSM49AwEH\nA0IABLQD+bYGB8NupNGOepFgIXJ7VYTxyBxGuYCRwwi0mVZpUu6wS93jsFua+a0b\n97B3GVLWFaWXxO5AzyyraoYZ3NajbzBtMB0GA1UdDgQWBBRCli+/aD0ujBvmn7yC\nY5zjJDAaPzAfBgNVHSMEGDAWgBRCli+/aD0ujBvmn7yCY5zjJDAaPzAPBgNVHRMB\nAf8EBTADAQH/MBoGA1UdEQQTMBGCCWxvY2FsaG9zdIcEfwAAATAKBggqhkjOPQQD\nAgNHADBEAiBZcdFtWpLOOiPwvanLwoRm29dM+TMY9/5cgxF1d8tPlwIgV8uc0Qty\n0y/oaQlkJ13D1Q5snmfxnAR45c7nwnHqQDQ=\n-----END CERTIFICATE-----\n-----BEGIN PRIVATE KEY-----\nMIGHAgEAMBMGByqGSM49AgEGCCqGSM49AwEHBG0wawIBAQQgoq3MqhyFAUJTPPhS\nGkZYfYjIzhyI5pv5X6XbmXJf+kehRANCAAS0A/m2BgfDbqTRjnqRYCFye1WE8cgc\nRrmAkcMItJlWaVLusEvd47BbmvmtG/ewdxlS1hWll8TuQM8sq2qGGdzW\n-----END PRIVATE KEY-----\n");
$page = fn($req) { if ($req.path === "/late") sleep(0.05); if ($req.path === "/zip") { header("Content-Encoding: gzip"); echo gzencode("was small"); } else echo json_encode($req) }
$s = stream_socket_server("tcp://127.0.0.1:0"); $at = "https://" ~ stream_socket_get_name($s, false); $t = runco http_serve($s, $page, ["threads": 1, "ssl": ["local_cert": $one]])
fn ask($c, $path, $o = []) {
    curl_setopt_array($c, array_replace([CURLOPT_URL: $path, CURLOPT_RETURNTRANSFER: true, CURLOPT_SSL_VERIFYPEER: false, CURLOPT_SSL_VERIFYHOST: 0], $o))
    $r = curl_exec($c)
    return $r === false ? curl_error($c) : json_decode($r) ?? $r
}
fn seen($r) => is_array($r) ? implode(" ", [preg_match("~(Chrome|Firefox|Version|OPR)/\\d+~", $r.headers["user-agent"] ?? "") ? "browser" : ($r.headers["user-agent"] ?? "nobody"), isset($r.headers["sec-ch-ua"]) ? "hints" : "-", $r.headers["accept-encoding"] ?? "-"]) : $r
foreach ([curl_init(), curl_impersonate_init(), curl_impersonate_init(null, "chrome146"), curl_impersonate_init(null, "firefox"), curl_impersonate_init(null, "safari"), curl_impersonate_init(null, "chrome", false)] as $c) echo seen(ask($c, "$at/")), "\n"
$c = curl_impersonate_init("$at/"); curl_setopt($c, CURLOPT_HTTPHEADER, ["X-Mine: 1", "User-Agent: me", "Accept-Language:"]); $r = ask($c, "$at/")
echo $r.headers["x-mine"], " ", $r.headers["user-agent"], " ", isset($r.headers["accept-language"]) ? "?" : "without", " ", isset($r.headers["sec-ch-ua"]) ? "the others stay" : "?", "\n"
echo ask($c, "$at/zip"), " ", curl_getinfo($c, CURLINFO_HTTP_CODE), " ", curl_getinfo($c).http_version == CURL_HTTP_VERSION_2_0 ? "HTTP/2" : "?", "\n"
$d = curl_copy_handle($c); echo seen(ask($d, "$at/")), "; "; curl_reset($d); echo seen(ask($d, "$at/")), "\n"
$r = ask(curl_impersonate_init(), "$at/form", [CURLOPT_POSTFIELDS: ["a": "1", "f": CURLStringFile("text", "a.txt", "text/plain")]]); echo $r.method, " ", str_starts_with($r.headers["content-type"], "multipart/form-data") ? "a form" : "?", "\n"
$all = array_map(fn($i) => runco fn($i) { return ask($i % 2 ? curl_init() : curl_impersonate_init(), "$at/late").path; }($i), range(1, 20)); echo implode("", array_unique(array_map(fn($x) => $x.wait(), $all))), " together\n"
$c = curl_impersonate_init("$at/zip"); curl_setopt_array($c, [CURLOPT_SSL_VERIFYPEER: false, CURLOPT_WRITEFUNCTION: fn($c, $s) { echo "[$s]"; return strlen($s); }]); echo curl_exec($c) ? " to a function" : "?", "\n"
$c = curl_impersonate_init(); ask($c, "$at/", [CURLOPT_SSL_VERIFYPEER: true]); echo curl_errno($c) == 60 ? "nobody vouches for it" : curl_error($c), "\n"
try { curl_impersonate_init(null, "netscape4") } catch (Error $e) { echo $e.type, " ", $e.message, "\n" }
$t.cancel(); unlink($one)
