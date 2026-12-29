require "geo.ph" as Geo

state $posts = []
fn publish($post: Post) { $post.at = Geo.Point($post.at); $posts[] = $post }
fn all() => $posts
fn latest() => $posts[count($posts) - 1]
fn count_posts() => count($posts)
fn Post.title() => htmlspecialchars($this["title"])
