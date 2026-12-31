// DNS: the functions of PHP, against a server that is here
fn n16($x) => chr($x >> 8 & 255) ~ chr($x & 255)
fn n32($x) => n16($x >> 16) ~ n16($x)
fn text($s) => chr(strlen($s)) ~ $s
fn name($s) => $s === "" ? "\0" : implode("", array_map(fn($l) => text($l), explode(".", $s))) ~ "\0"
fn answer($q, $asked) {
    $l = []; for ($at = 12; $n = ord($q[$at]); $at += $n + 1) $l[] = substr($q, $at + 1, $n)
    $host = implode(".", $l); $type = ord($q[$at + 1]) << 8 | ord($q[$at + 2])
    $asked.send("$host $type")
    $all = [
        "a.test 1": [[1, "\x01\x02\x03\x04"], [1, "\x05\x06\x07\x08"]], "a.test 28": [[28, str_repeat("\0", 15) ~ "\x01"]], "a.test 2": [[2, name("ns.test")]],
        "www.test 1": [[5, name("a.test")]], "a.test 15": [[15, n16(10) ~ name("mail.test")], [15, n16(20) ~ name("other.test")]], "a.test 16": [[16, text("one ") ~ text("two")], [16, text("\xff\x00")]],
        "_x._tcp.a.test 33": [[33, n16(1) ~ n16(2) ~ n16(8080) ~ name("srv.test")]], "a.test 6": [[6, name("ns.test") ~ name("root.test") ~ n32(2026) ~ n32(2) ~ n32(3) ~ n32(4) ~ n32(5)]],
        "a.test 257": [[257, "\x80" ~ text("issue") ~ "ca.test"]], "a.test 35": [[35, n16(1) ~ n16(2) ~ text("u") ~ text("E2U+sip") ~ text("!^.*\$!sip:x!") ~ name("")]],
        "a.test 65": [[65, n16(1) ~ name("") ~ n16(1) ~ n16(3) ~ text("h2") ~ n16(3) ~ n16(2) ~ n16(443) ~ n16(4) ~ n16(8) ~ "\x01\x02\x03\x04\x05\x06\x07\x08"]], "4.3.2.1.in-addr.arpa 12": [[12, name("a.test")]],
    ]
    $r = $all["$host $type"] ?? []; $code = $host === "broken.test" ? 2 : ($host === "none.test" ? 3 : 0)
    $out = substr($q, 0, 2) ~ n16(0x8180 | $code) ~ n16(1) ~ n16(count($r)) ~ n16($r ? 1 : 0) ~ n16(0) ~ substr($q, 12, $at + 5 - 12)
    foreach ($r as $x) $out ~= "\xc0\x0c" ~ n16($x[0]) ~ n16(1) ~ n32(300) ~ n16(strlen($x[1])) ~ $x[1]
    if ($r) $out ~= name("test") ~ n16(2) ~ n16(1) ~ n32(60) ~ n16(strlen(name("ns.test"))) ~ name("ns.test")
    return n16(strlen($out)) ~ $out
}
fn serve($s, $asked) {
    while ($c = stream_socket_accept($s, -1)) runco fn($c) {
        while (strlen($h = stream_get_contents($c, 2)) == 2) fwrite($c, answer(stream_get_contents($c, ord($h[0]) << 8 | ord($h[1])), $asked))
        fclose($c)
    }($c)
}
$s = stream_socket_server("tcp://127.0.0.1:0"); $asked = channel(100); $job = runco serve($s, $asked)
echo json_encode(dns_options(["servers": ["127.0.0.1:" ~ explode(":", stream_socket_get_name($s, false))[1]], "tcp": true, "timeout": 5, "tries": 1])), "\n"
fn show($r) { echo json_encode($r, JSON_UNESCAPED_SLASHES), "\n"; }
foreach ([DNS_A, DNS_AAAA, DNS_NS, DNS_MX, DNS_SOA, DNS_CAA, DNS_NAPTR, DNS_HTTPS] as $t) show(array_map(fn($x) { unset($x.host); unset($x.class); unset($x.ttl); return $x; }, dns_get_record("a.test", $t)))
$r = dns_get_record("a.test", DNS_TXT); show([$r[0], bin2hex($r[1].txt)])
show(dns_get_record("_x._tcp.a.test", DNS_SRV)[0]); show(dns_get_record("www.test", DNS_A))
$r = dns_get_record("a.test", DNS_A | DNS_MX, ref $ns, ref $more); show([count($r), $ns, $more])
echo count(dns_get_record("a.test", DNS_ALL)), " ", count(dns_get_record("a.test")), "\n"
show([dns_get_record("none.test", DNS_A), dns_get_record("empty.test", DNS_A), dns_get_record("broken.test", DNS_A), error_get_last().message])
show([checkdnsrr("a.test"), checkdnsrr("a.test", "aaaa"), dns_check_record("none.test", "A"), checkdnsrr("a.test", "WHAT")])
show([getmxrr("a.test", ref $hosts, ref $weights), $hosts, $weights, dns_get_mx("none.test", ref $hosts), $hosts])
show([gethostbyaddr("1.2.3.4"), gethostbyaddr("1.2.3.5"), gethostbyaddr("here")])
$all = array_map(fn($i) => runco checkdnsrr("n$i.test", "A"), range(1, 20)); foreach ($all as $t) $t.wait()
show([dns_options(["servers": ["what is this"]]), dns_get_record("a.test", DNS_A)])
$job.cancel(); $asked.close(); $n = []; while (($x = $asked.recv()) !== null) $n[$x] = ($n[$x] ?? 0) + 1
echo $n["a.test 15"], " ", $n["none.test 1"], " ", count($n), "\n"
