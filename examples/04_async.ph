// Synchronous code, concurrent execution: no async, no await. What waits lets the others go on, all on one thread.
fn load($name, $seconds) {
    sleep($seconds)                             // suspends only this coroutine
    if ($name == "bad") throw error("LoadError", "cannot load " ~ $name)
    return $name ~ " for " ~ ($globals.user ?? "nobody")
}

$globals.user = "Ada"                           // belongs to the coroutine, not to the process
$a = runco load("posts", 0.02)                  // the same $globals as here
$b = runco load("news", 0.01) with $globals     // a copy of its own
$c = runco load("mail", 0.01) with ["user": "Bob"]
echo $a.wait(), ", ", $b.wait(), ", ", $c.wait(), "\n"

try { $t = runco load("bad", 0.01); $t.wait() } catch (LoadError $e) { echo $e.message, "\n" }
try { $t = runco load("slow", 9); $t.wait(0.01) } catch (TimeoutError $e) { $t.cancel(); echo "too slow, cancelled\n" }

// A library that calls back: suspend gives a function, and waits until somebody calls it
fn later($value, $done) { runco fn() { sleep(0.01); $done($value) } }
echo suspend(fn($done) => later("called back", $done)), "\n"

// A library, or a GUI, that has a loop of its own is added to the one of ph
loop.add(["step": fn() { return null }])
echo "end\n"
