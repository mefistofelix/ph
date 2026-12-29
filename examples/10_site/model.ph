require "geo.ph" as Geo

$globals.posts = []
fn publish($post: Post) { $post.at = Geo.Point($post.at); $globals.posts[] = $post }
fn all() => $globals.posts
fn latest() => $globals.posts[count($globals.posts) - 1]
fn count_posts() => count($globals.posts)
fn Post.title() => htmlspecialchars($this["title"])
