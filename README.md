# ph

A small dynamic language that feels like PHP, with coroutines everywhere, an interpreter, a JIT and native executables from the same source in C.
The name is provisional and everything can still change.

    http_serve(8080, fn($req) { echo "hello ", $req.query.name ?? "you"; });

    $pages = [runco file_get_contents("https://example.com"), runco file_get_contents("https://example.org")]; // both at once
    foreach ($pages as $p) echo strlen($p.wait()), "\n";

- The arrays, the conversions and the library of PHP: strings, dates, `preg_*`, files, streams, curl, DNS, PDO with SQLite and Turso, YAML, HTML and XML with CSS selectors and XPath 3.1.
- And what PHP does not have, or not like this: images with the interface of sharp, archives of any format behind `ZipArchive`, mail, folders that tell what changes, a curl that passes for a browser.
- A call that waits stops only its coroutine. Threads and channels, `http_serve`, WebSocket and TLS are inside.
- C libraries are called from their header, without glue, and a file in C can be compiled while the program runs.
- One executable without dependencies, for Windows, Linux and macOS.

## Build

Only [Task](https://taskfile.dev) is needed, and `curl` or `wget`, that Windows and most systems have. In an empty folder:

    task -t https://raw.githubusercontent.com/mefistofelix/ph/main/Taskfile.yml

or, in a copy of this repository, `task`; then `out/ph examples/01_array.ph`. `task TARGET=aarch64-linux-musl` compiles for another system, `task test` runs the tests, `task bench` measures ph against LuaJIT, Bun and PHP with TrueAsync.
Today the build starts from Windows or Linux on x86-64, where [hx](https://github.com/mefistofelix/hx), that takes everything else, is ready; from there it compiles for macOS and ARM64 too.

[DESIGN.md](DESIGN.md) says how it works and why, [STACK.md](STACK.md) how fast it is. The programs in `examples/` show the language.
