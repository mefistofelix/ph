// A web server. What the function writes with echo is the answer; every request has its own coroutine and its own $globals.
state $hits = 0;                              // this one all requests share

echo "http://localhost:8080\n";
http_serve(8080, fn($req) {
    $hits++;
    switch ($req.path) {
        case "/": include "03_template.phtml"; break;
        case "/hits": header("Content-Type: application/json"); echo json_encode(["hits": $hits, "you": $req.ip]); break;
        case "/slow": foreach ([1, 2, 3] as $i) { echo "$i\n"; flush(); sleep(1); } break; // the others do not wait for it
        case "/echo": $ws = websocket($req); while (($text = $ws.recv()) !== null) $ws.send($text); break;
        default: http_response_code(404); echo "not found";
    }
});
