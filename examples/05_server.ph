// Editing this file updates the server without a restart:
// running requests finish on the old code.
persist $hits = 0;                            // survives reloads and restarts

http.serve(8080, fn($req) {
    $hits += 1;
    match ($req.path) {
        "/"      => render("03_template.phtml"),
        "/hits"  => print($hits),             // the output is the response
        default  => $req.respond(404, "not found"),
    };
});
