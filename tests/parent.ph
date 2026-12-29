// examples/11_workers.ph: from no worker to more than one, and back. This program is who asks, the parent and the workers
if (isset($argv[1])) { include "../examples/11_workers.ph"; exit(0); }
$me = str_starts_with(basename(PHP_BINARY), "ph") ? [PHP_BINARY, $argv[0]] : [PHP_BINARY];
$p = proc_open([...$me, 0, 3, 0.3], [["pipe", "r"], ["pipe", "w"], 2], ref $io);
$at = "127.0.0.1:" ~ (int)substr(fgets($io[1]), 18); $said = channel(1000); runco fn() { while (($l = fgets($io[1])) !== false) $said.send(trim($l)); };
$get = fn($wait = 0) => trim(preg_replace("/\\d+/", "N", file_get_contents("http://$at/?wait=$wait")));
echo $get(), "\n", $said.recv(), "\n";
$all = []; for ($i = 0; $i < 30; $i++) { $all[] = runco $get(0.3); sleep(0.02); } $n = []; foreach ($all as $t) $n[$t.wait()] = ($n[$t.wait()] ?? 0) + 1; echo json_encode($n), "\n";
$most = 1; while (($l = $said.recv(5.0)) !== "- 0") $most = max($most, (int)substr($l, 2)); echo $most > 1 ? "it grew" : "it did not grow", ", and nobody is left\n";
echo $get(), "\n", $said.recv(), "\n"; proc_terminate($p); proc_close($p);
