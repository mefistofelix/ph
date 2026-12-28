// If the process dies, completed steps are not repeated after the restart.
durable fn checkout($order) {
    $payment = step "payment" {
        // key stable across attempts: avoids charging twice
        http.post("https://pay.example.com/charge", json: [
            "amount" => $order["total"],
            "idempotency_key" => step_key(),
        ]).json();
    };
    step "receipt" { mail.send($order["email"], "Receipt {$payment["id"]}"); };
    sleep(days: 3);                           // lasts across restarts too
    step "survey" { mail.send($order["email"], "How did it go?"); };
}

// The id makes starting idempotent as well: two calls, one job.
start checkout(["id" => 42, "total" => 1990, "email" => "a@example.com"], id: "order-42");
