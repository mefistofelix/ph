// Synchronous code, concurrent execution. No async/await.
fn load($url) {
    $res = http.get($url, timeout: 5);        // suspends only this coroutine
    if ($res.status != 200) throw Error("{$url}: {$res.status}");
    return $res.json();
}

// Waits for both; if one fails the other is cancelled.
[$user, $posts] = parallel(
    fn() => load("https://example.com/user/1"),
    fn() => load("https://example.com/posts?user=1"),
);
echo "{$user["name"]}: " . count($posts) . " posts.n";

$ch = channel(10);
spawn fn() {
    foreach (range(1, 3) as $i) { sleep(0.1); $ch.send($i); }
    $ch.close();
};
foreach ($ch as $value) echo $value, "\n";    // 1 2 3
