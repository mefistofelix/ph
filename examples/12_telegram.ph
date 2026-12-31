// Telegram, with an account and not a bot: TDLib, https://core.telegram.org/tdlib. Four functions of C, and all the rest is JSON.
// ph 12_telegram.ph [folder]: takes the library ready made, asks what can be asked without an account, and says what the next step is.

fn td_file($dir) { // the library, from npm the first time
    $os = PHP_OS_FAMILY == "Windows" ? "win32" : strtolower(PHP_OS_FAMILY)
    $name = ["win32": "tdjson.dll", "darwin": "libtdjson.dylib", "linux": "libtdjson.so"][$os]
    if (!file_exists("$dir/$name")) {
        $of = "https://registry.npmjs.org/@prebuilt-tdlib/$os-" ~ (php_uname("m") == "x86_64" ? "x64" : "arm64") ~ ($os == "linux" ? "-glibc" : "")
        $about = json_decode(file_get_contents($of), true)
        $dist = $about.versions[$about["dist-tags"].latest].dist
        $all = file_get_contents($dist.tarball)
        if ($dist.integrity != "sha512-" ~ base64_encode(hash("sha512", $all, true))) throw error("Error", "what came is not what npm says")
        file_put_contents("$dir/td.tgz", $all)
        $z = ZipArchive()
        $z.open("$dir/td.tgz")
        for ($i = 0; $i < $z.count(); $i++) if (basename($z.getNameIndex($i)) == $name) file_put_contents("$dir/$name", $z.getFromIndex($i))
        $z.close()
        unlink("$dir/td.tgz")
    }
    return "$dir/$name"
}

fn td_open($dir, $update) { // $update gets what nobody asked for
    $c = lib(td_file($dir), "int td_create_client_id(void); void td_send(int client, const char *request); const char *td_receive(double timeout); const char *td_execute(const char *request);")
    $c.td_execute(json_encode(["@type": "setLogVerbosityLevel", "new_verbosity_level": 1]))
    $globals.td = ["c": $c, "id": $c.td_create_client_id(), "asked": 0, "wait": []]
    runco fn() {
        while (true) { // on another thread, since it waits
            $x = json_decode(runth $c.td_receive(5) ?? "null", true)
            $n = $x["@extra"] ?? null
            if ($n !== null) { $done = $globals.td.wait[$n]; unset($globals.td.wait[$n]); $done($x) } else if ($x) $update($x)
        }
    }
}

fn td($type, $with = []) { // asks, and only this coroutine waits for the answer
    $x = suspend(fn($done) {
        $n = ++$globals.td.asked
        $globals.td.wait[$n] = $done
        $globals.td.c.td_send($globals.td.id, json_encode(["@type": $type, "@extra": $n, ...$with]))
    })
    if ($x["@type"] == "error") throw error("Telegram", $x.message)
    return $x
}

$dir = $argv[1] ?? sys_get_temp_dir() ~ "/ph_tdlib"
if (!is_dir($dir)) mkdir($dir)
td_open($dir, fn($x) { if ($x["@type"] == "updateAuthorizationState") echo "state: ", $x.authorization_state["@type"], "\n" })

$version = td("getOption", ["name": "version"]).value
echo "TDLib ", $version, "\n"
$all = []; for ($i = 1; $i <= 1000; $i++) $all[] = runco td("testSquareInt", ["x": $i]) // all together, each gets its own
$sum = 0; foreach ($all as $x) $sum += $x.wait().value
echo "sum of 1000 squares: ", $sum, "\n"
foreach (td("getTextEntities", ["text": "hello @telegram, see https://telegram.org #ph"]).entities as $e) echo $e.type["@type"], " ", $e.offset, "+", $e.length, "\n"
try { td("getMe") } catch (Error $e) { echo "getMe: ", $e.message, "\n" }
// from here on: setTdlibParameters with the api_id and api_hash of my.telegram.org, then setAuthenticationPhoneNumber and checkAuthenticationCode
exit()
