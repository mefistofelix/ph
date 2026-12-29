// curl, against a small server written here: no network is needed
fn show($x) { echo json_encode($x, 1024 + 256 + 64), "\n"; }
fn try_it($f) { try { show($f()); } catch (Error $e) { echo $e.type, ": ", $e.message, "\n"; } }
fn answer($c) { // one connection: more requests, one after the other
    while (($l = fgets($c)) !== false && $l !== "") {
        [$method, $path] = explode(" ", $l); $h = [];
        while (($l = rtrim(fgets($c))) !== "") { [$k, $x] = explode(": ", $l, 2); $h[strtolower($k)] = $x }
        if (($h["expect"] ?? "") !== "") fwrite($c, "HTTP/1.1 100 Continue\r\n\r\n");
        $body = "";
        if (isset($h["content-length"])) while (strlen($body) < (int)$h["content-length"]) $body = $body ~ fread($c, (int)$h["content-length"] - strlen($body));
        elseif (isset($h["transfer-encoding"])) { while (($n = hexdec(rtrim(fgets($c)))) > 0) { $n += strlen($body); while (strlen($body) < $n) $body = $body ~ fread($c, $n - strlen($body)); fgets($c) } fgets($c) }
        $code = "200 OK"; $more = ""; $r = "";
        if (!strncmp($path, "/slow", 5)) { sleep(0.15); $r = "slow" }
        elseif ($path === "/big") $r = str_repeat("0123456789abcdef", 200000);
        elseif ($path === "/go") { $code = "302 Found"; $more = "Location: /there\r\n" }
        elseif ($path === "/gz") { $more = "Content-Encoding: gzip\r\n"; $r = gzencode(str_repeat("small ", 1000)) }
        elseif ($path === "/no") { $code = "404 Not Found"; $r = "nothing here" }
        elseif ($path === "/cookie") { $more = "Set-Cookie: a=1; Path=/\r\nSet-Cookie: b=2; Path=/\r\n"; $r = $h["cookie"] ?? "none" }
        else { unset($h["host"]); if (isset($h["content-type"])) $h["content-type"] = explode(";", $h["content-type"])[0]; if (strlen($body) > 500) { $body = strlen($body) } $r = json_encode([$method, $path, $h, $body], 64) }
        fwrite($c, "HTTP/1.1 $code\r\nX-Test: yes\r\n{$more}Content-Length: " ~ strlen($r) ~ "\r\n\r\n" ~ ($method === "HEAD" ? "" : $r));
        if (($h["connection"] ?? "") === "close") { fclose($c); return }
    }
}
fn serve($s) { while ($c = stream_socket_accept($s, 5)) runco answer($c); }
$s = stream_socket_server("tcp://127.0.0.1:0"); $at = "http://" ~ stream_socket_get_name($s, false); runco serve($s);
fn get($url, $o = []) { $h = curl_init($url); curl_setopt_array($h, array_replace([CURLOPT_RETURNTRANSFER: true], $o)); return curl_exec($h) }

show(json_decode(get("$at/a?b=1", [CURLOPT_USERAGENT: "ph", CURLOPT_HTTPHEADER: ["X-One: 1", "Accept: text/plain"]]), true));
show(json_decode(get("$at/post", [CURLOPT_POSTFIELDS: "a=1&b=2"]), true));
show(json_decode(get("$at/del", [CURLOPT_CUSTOMREQUEST: "DELETE"]), true));
$f = tempnam(sys_get_temp_dir(), "phc"); file_put_contents($f, "of a file");
$r = json_decode(get("$at/form", [CURLOPT_POSTFIELDS: ["x": "1", "list": ["p", "q"], "f": CURLFile($f, "text/plain", "f.txt"), "s": CURLStringFile("text", "s.txt")]]), true); show([$r[2]["content-type"], $r[3]]);

$h = curl_init(); show([curl_errno($h), curl_error($h), $h === $h, get_debug_type($h)]);
curl_setopt($h, CURLOPT_URL, "$at/no"); curl_setopt($h, CURLOPT_RETURNTRANSFER, true);
show([curl_exec($h), curl_getinfo($h, CURLINFO_RESPONSE_CODE), curl_errno($h)]);
curl_setopt($h, CURLOPT_FAILONERROR, true); show([curl_exec($h), curl_errno($h), curl_error($h)]);
$k = curl_copy_handle($h); curl_setopt($k, CURLOPT_URL, "$at/copied"); show([json_decode(curl_exec($k), true)[1], curl_exec($h)]);
curl_reset($h); curl_setopt($h, CURLOPT_URL, "$at/out"); echo "to the output: "; show(curl_exec($h));
curl_setopt_array($h, [CURLOPT_URL: "$at/go", CURLOPT_RETURNTRANSFER: true, CURLOPT_FOLLOWLOCATION: true, CURLINFO_HEADER_OUT: true]); $r = json_decode(curl_exec($h), true);
$i = curl_getinfo($h); show([$r[1], $i["redirect_count"], substr($i["url"], strlen($at)), $i["http_code"], $i["effective_method"], explode("\r\n", $i["request_header"])[0]]);
show(strlen(get("$at/gz", [CURLOPT_ENCODING: ""]))); show(get("$at/gz") === gzencode(str_repeat("small ", 1000)));
$h = curl_init("$at/cookie"); curl_setopt_array($h, [CURLOPT_RETURNTRANSFER: true, CURLOPT_COOKIEFILE: ""]); show([curl_exec($h), curl_exec($h), count(curl_getinfo($h, CURLINFO_COOKIELIST))]);
show(get("$at/x", [CURLOPT_HEADER: true, CURLOPT_NOBODY: true]));

// functions and files of the program: they run in the coroutine that called curl_exec, and can wait
$globals.n = 0; $globals.heads = [];
$h = curl_init("$at/big");
curl_setopt($h, CURLOPT_HEADERFUNCTION, fn($h, $l) { $globals.heads[] = trim($l); return strlen($l) });
curl_setopt($h, CURLOPT_WRITEFUNCTION, fn($h, $s) { if (!$globals.n) sleep(0.05); $globals.n += strlen($s); return strlen($s) });
show([curl_exec($h), $globals.n, $globals.heads, curl_error($h)]);
curl_setopt($h, CURLOPT_WRITEFUNCTION, fn($h, $s) => 1); show([curl_exec($h), curl_errno($h)]);
curl_setopt($h, CURLOPT_WRITEFUNCTION, fn($h, $s) { throw error("Error", "enough") }); try { curl_exec($h) } catch (Error $e) { show([$e.type, $e.message]) }
$o = fopen($f, "w"); curl_setopt($h, CURLOPT_FILE, $o); show(curl_exec($h)); fclose($o); show(filesize($f));
$globals.parts = ["one ", "two ", "three"]; $h = curl_init("$at/up");
curl_setopt_array($h, [CURLOPT_RETURNTRANSFER: true, CURLOPT_UPLOAD: true, CURLOPT_READFUNCTION: fn($h, $file, $n) { sleep(0.01); return array_shift(ref $globals.parts) ?? "" }]); $r = json_decode(curl_exec($h), true); show([$r[0], $r[3]]);
$o = fopen($f, "r"); curl_setopt_array($h, [CURLOPT_READFUNCTION: null, CURLOPT_INFILE: $o, CURLOPT_INFILESIZE: filesize($f)]); $r = json_decode(curl_exec($h), true); show([$r[0], $r[3]]); fclose($o);
$globals.seen = 0; $h = curl_init("$at/big"); curl_setopt_array($h, [CURLOPT_RETURNTRANSFER: true, CURLOPT_NOPROGRESS: false, CURLOPT_XFERINFOFUNCTION: fn($h, $all, $now, $up, $sent) { $globals.seen = max($globals.seen, $now); return 0 }]);
show([strlen(curl_exec($h)), $globals.seen > 0]); curl_setopt($h, CURLOPT_XFERINFOFUNCTION, fn($h, ...$x) => 1); show([curl_exec($h), curl_errno($h), curl_error($h)]);

// many at once: they wait together, on connections that are kept
$t = hrtime(true); $all = []; for ($i = 0; $i < 20; $i++) $all[] = runco get("$at/slow$i");
$r = array_map(fn($x) => $x.wait(), $all); show([count($r), array_unique($r), (hrtime(true) - $t) / 1e9 < 1.5]);
show([get("$at/slow", [CURLOPT_TIMEOUT_MS: 40]), "after"]);
$h = curl_init("$at/slow"); curl_setopt($h, CURLOPT_RETURNTRANSFER, true); $a = runco curl_exec($h); try_it(fn() => curl_exec($h)); show($a.wait());

// file_get_contents, with the context of PHP
$c = stream_context_create(["http": ["method": "PUT", "header": "Content-Type: text/plain\r\nX-A: b", "content": "text", "user_agent": "me"]]);
show(json_decode(file_get_contents("$at/ctx", false, $c), true)); show(http_get_last_response_headers());
show([file_get_contents("$at/no"), error_get_last()["message"], file_get_contents("$at/no", context: ["http": ["ignore_errors": true]])]);
show([strlen(file_get_contents("$at/big", false, null, 10, 5)), file("$at/gone") !== false]);
show([file_get_contents("http://127.0.0.1:1/"), str_starts_with(error_get_last()["message"], "file_get_contents(): Failed to open stream: ")]);

// errors of the program
$h = curl_init("$at/x");
foreach ([fn() => curl_setopt($h, 123456, 1), fn() => curl_setopt($h, CURLOPT_HTTPHEADER, "x"), fn() => curl_setopt($h, CURLOPT_URL, "a\0b"), fn() => curl_setopt($h, CURLOPT_FILE, 7), fn() => curl_setopt_array($h, ["x": 1]),
    fn() => curl_exec(3), fn() => curl_getinfo($h, 77), fn() => curl_setopt($h, CURLOPT_SSLVERSION, 99)] as $f2) try_it($f2);
show([curl_escape($h, "a b&è/"), curl_unescape($h, "a%20b%26"), curl_strerror(6), CURLOPT_URL, CURLE_OPERATION_TIMEDOUT]);
show(get("nothing://x")); $k = curl_init("nothing://x"); curl_exec($k); show([curl_errno($k), curl_error($k)]);
unlink($f);

// zlib
$t = str_repeat("some text ", 500);
show([gzuncompress(gzcompress($t)) === $t, gzinflate(gzdeflate($t, 9)) === $t, gzdecode(gzencode($t)) === $t, zlib_decode(gzencode($t)) === $t, bin2hex(gzdeflate("abc")), bin2hex(gzcompress("abc", 1))]);
show([gzinflate("not this"), error_get_last()["message"], gzuncompress(gzcompress($t), 10)]); try_it(fn() => gzcompress("x", 12));
exit(0); // the connections that curl keeps would leave the server waiting
