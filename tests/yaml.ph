// YAML: the rules are those of the extension of PHP
fn show($s, $pos = 0) { $r = yaml_parse($s, $pos, ref $n); echo json_encode($r, JSON_PRESERVE_ZERO_FRACTION | JSON_PARTIAL_OUTPUT_ON_ERROR | JSON_UNESCAPED_SLASHES | JSON_UNESCAPED_UNICODE), " ", $n, $r === false ? " " ~ (error_get_last().message ?? "") : "", "\n"; }
fn title($s) { echo "\n## $s\n"; }

title("scalars"); foreach (["", "~ null Null NULL nULL", "y Y yes Yes YES true True TRUE on On ON yEs t", "n N no No NO false False FALSE off Off OFF 0", "0 1 -1 +1 1_000 1,000 _1 ,1 1_", "0b101 0B1 0b 0b12 0x1F 0xfg 0X1 017 08 00 0_7 0o17 -0x10",
    "1:30 190:20:30 1:5:3 -1:30 0:30 1:60 1:234 1: 01:30 1:30.5 1_0:30", "1.5 .5 5. . 1.5e3 1.5e+3 1.5E-3 1e+3 1_0.2_5 1,000.5 1.000,5 0.5 -0.5 1.2.3 +.5", ".inf .Inf -.INF +.inf .nan .NaN -.nan .iNF", "2001-12-14 2001-1-1 1-2", "9223372036854775807 9223372036854775808 -9223372036854775808 0xffffffffffffffff"] as $words) {
    echo "$words =>"; foreach ($words === "" ? [""] : explode(" ", $words) as $w) { $v = yaml_parse("- $w")[0]; echo " ", is_string($v) ? "'$v'" : (is_float($v) ? var_export($v, true) : json_encode($v)); } echo "\n"; }
title("quotes and tags"); show("[\"1\", 'yes', '', \"\\x41\\u00e8\\n\", 'it''s', ! 12]"); show("[!!str 1, !!int \"12\", !!int 1.9, !!int abc, !!float 1, !!null x, !!bool \"0\", !!bool \"x\", !!bool yes, !!bool maybe, !foo 12, !!binary aGk=]");
title("text over many lines"); show("a: |\n  one\n   two\n\n  three\n\nb: >\n  one\n  two\n\n  three\nc: |-\n  end\nd: |+\n  end\n\ne: one\n  two\n\n  three\nf: 'one\n  two'");
title("lists and maps"); show("a:\n- 1\n- b: 2\n  c: [3, {d: 4}]\n- - 5\n  - 6\n"); show("{1: a, '2': b, 03: c, 1.7: d, yes: e, ~: f, x: g, 1: again}"); show("? [a, b]\n: c"); show("- []\n- {}\n-\n- a: \n"); show("a: 1 # no\n#b: 2\nc: 'x # y'");
title("anchors"); show("a: &x {k: 1, l: [1]}\nb: *x\nc: &y 5\nd: [*y, *y]"); show("base: &b {k: 1, l: 2}\none: {<<: *b, l: 3}\ntwo: {l: 3, <<: *b}\nthree: {<<: {k: 9, m: 1}, k: 0}"); show("a: &a {k: 1}\nb: &b {k: 2, l: 2}\nc: {<<: [*a, *b]}\n'<<': 1"); show("a: *no"); show("&a [*a]");
title("documents"); $s = "--- 1\n--- 2\n...\n---\na: 3\n"; foreach ([0, 1, 2, 3, -1] as $i) show($s, $i); show("", -1); show("# nothing"); show("", 1);
title("wrong"); foreach (["a: [1, 2", "a: b: c", "\ta: 1", "a: 1\n b: 2", "'open", "%YAML 3.0\n--- 1", "a\x01", "\xff", "{a: 1}}", "- 1\n2", "--- 1\n--- [", str_repeat("[", 3000)] as $s) show($s, -1);

title("writing"); $all = ["null": null, "t": true, "f": false, "i": -5, "x": 1.0, "e": 1.0e25, "z": [INF, -INF, NAN, 0.1], "s": "text", "empty": "", "list": [], "map": ["a": 1, "b": ["c": [1, [2, 3], ["d": 4, "e": 5]]]], 7: "seven", "no": "no",
    "words": ["yes", "1", "1.5", "1,000", "0x1F", "1:30", "~", "2001-12-14", "2001-12-14 10:00:00", "2001-12-14x", " space", "end ", "a: b", "a #b", "- a", "'q'", "\"q\"", "tab\t", "*x", "&x", "!x", "%x", "@x", "[x", "{x", "x]", "?", "-", ":", "a:", "...", "---", "\x07"], "lines": "one\ntwo\n", "lines2": "one\n two\n\nthree", "lines3": "\n", "uni": "\u{e8}\u{1F600}"];
echo $y = yaml_emit($all); echo $u = yaml_emit($all["uni"], YAML_UTF8_ENCODING), yaml_emit([]), yaml_emit("a"), yaml_emit(5), yaml_emit([[], [[]]]); unset($all["z"][2]); var_dump(yaml_parse(yaml_emit($all)) === $all, yaml_parse($u) === $all["uni"]);
echo yaml_emit(str_repeat("word ", 40) ~ "end"); echo bin2hex($w = yaml_emit(["a"], YAML_UTF16LE_ENCODING, YAML_CRLN_BREAK)), json_encode(yaml_parse($w)), "\n"; echo json_encode(yaml_parse(yaml_emit(["\u{e8}"], YAML_UTF8_ENCODING, YAML_CRLN_BREAK))), "\n";
var_dump(yaml_emit("\xff")); echo error_get_last().message, "\n"; var_dump(yaml_emit(fn() => 1)); echo error_get_last().message, "\n"; try { yaml_emit(1, 9); } catch (Error $e) { echo $e.message, "\n"; }
$f = tempnam(sys_get_temp_dir(), "phy"); var_dump(yaml_emit_file($f, ["a": 1]), file_get_contents($f), yaml_parse_file($f)); unlink($f); var_dump(yaml_parse_file($f));
