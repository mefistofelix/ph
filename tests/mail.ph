// mail and its MIME parts: read as arrays, and written from arrays
$raw = "Received: from a by b; Thu, 31 Dec 2026 10:00:01 +0100\r\nReceived: from c by a; Thu, 31 Dec 2026 10:00:00 +0100\r\nFrom: =?UTF-8?Q?Andr=C3=A9?= <andre@example.org>\r\nTo: Team: Ann <ann@example.org>, bob@example.org;, \"Zed, Q\" <z@example.org>\r\nSubject: =?iso-8859-1?Q?Caff=E8?= at\r\n five\r\nDate: Thu, 31 Dec 2026 10:00:00 +0100\r\nMessage-ID: <1@example.org>\r\nReferences: <a@x> <b@x>\r\nContent-Type: multipart/mixed; boundary=\"b\"\r\n\r\n--b\r\nContent-Type: multipart/alternative; boundary=\"c\"\r\n\r\n--c\r\nContent-Type: text/plain; charset=iso-8859-1\r\nContent-Transfer-Encoding: quoted-printable\r\n\r\nCaff=E8?\r\n--c\r\nContent-Type: text/html; charset=utf-8\r\n\r\n<p>Coffee?</p>\r\n--c--\r\n--b\r\nContent-Type: application/octet-stream; name*0*=UTF-8''men%C3%B9; name*1=.bin\r\nContent-Disposition: attachment\r\nContent-Transfer-Encoding: base64\r\n\r\nAAEC/w==\r\n--b\r\nContent-Type: message/rfc822\r\n\r\nSubject: inside\r\n\r\nhello\r\n--b--\r\n";
$m = mail_parse($raw);
$show = fn($x) { echo json_encode($x, JSON_UNESCAPED_UNICODE | JSON_UNESCAPED_SLASHES), "\n"; };
$show([$m.subject, $m.date, $m.message_id, $m.references, $m.from, $m.to, $m.cc]);
$show([$m.text, $m.html, count($m.headers.received), $m.headers.subject]);
foreach ($m.attachments as $a) $show([$a.name, $a.type, $a.inline, strlen($a.data), bin2hex(substr($a.data, 0, 4))]);
echo mail_parse($m.attachments[1].data).subject, "\n";
$show([mail_parse(""), mail_parse("no header here"), mail_parse("Subject: only\r\n\r\n").subject]);
// writing
$file = sys_get_temp_dir() ~ "/ph_mail_" ~ getmypid() ~ ".bin"; $big = str_repeat("\x00\xfe", 5000); file_put_contents($file, $big);
$new = mail_build(["from": "Ann <ann@example.org>", "to": ["bob@example.org", ["name": "Zoë", "address": "zoe@example.org"]], "cc": "\"A, B\" <ab@example.org>, c@example.org", "subject": "Perché no? ☕", "date": 1798707600, "message_id": "2@example.org", "text": "Ciao è\n.\nend", "html": "<b>Ciao</b> <img src='cid:pic'>", "headers": ["X-One": "1", "X-Many": ["a", "è"], "Subject": "not this"],
    "attachments": [["name": "naïve.txt", "type": "text/plain", "data": "some text"], ["name": "p.png", "type": "image/png", "cid": "pic", "inline": true, "data": "\x89PNG\x00\xff"], ["path": $file]]]);
$b = mail_parse($new);
$show([$b.from, $b.to, $b.cc, $b.subject, $b.date, $b.message_id, str_replace("\r\n", "\n", $b.text), $b.html, $b.headers["x-many"], $b.headers["x-one"], $b.headers["mime-version"]]);
foreach ($b.attachments as $a) $show([strlen($a.data) > 100 ? "a file" : $a.name, $a.type, $a.cid, $a.inline, strlen($a.data) > 100 ? $a.data === $big : bin2hex($a.data)]);
echo strpos($new, "multipart/alternative") !== false ? "alternative " : "", preg_match("/[^\\x00-\\x7f]/", $new) ? "8 bits" : "7 bits", " ", max(array_map(fn($l) => strlen($l), explode("\r\n", $new))) <= 78 ? "short lines" : "long lines", "\n";
$again = mail_parse(mail_build($b)); $show([$again.subject === $b.subject, $again.to === $b.to, $again.attachments === $b.attachments, $again.html === $b.html]);
$id = fn($from) => preg_replace("/^.*@/", "", mail_parse(mail_build(["from": $from, "text": "t"])).message_id); $show([$id("Ann <ann@example.org>"), $id([["name": "Zoë", "address": "zoe@example.net"]]), $id(null)]); // where it comes from, and not the name of this computer
// nobody can add headers from a value
$x = mail_parse(mail_build(["from": "a@example.org", "to": "b@example.org\r\nBcc: spy@example.org", "subject": "hi\r\nBcc: spy@example.org", "headers": ["X\r\nBcc": "spy@example.org", "Y": "1\r\nBcc: spy@example.org"], "text": "t"])); $show([isset($x.headers.bcc), $x.bcc]);
$show([mb_encode_mimeheader("plain"), mb_encode_mimeheader("Perché ☕"), mb_decode_mimeheader(mb_encode_mimeheader("Perché ☕")), mb_decode_mimeheader("=?iso-8859-1?Q?Caff=E8?= =?UTF-8?B?4piV?= x")]);
unlink($file);
