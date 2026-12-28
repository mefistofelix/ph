// A site in several files: each one owns its names.
require "10_site/model.ph" as Blog
require "10_site/geo.ph"                             // without `as` the names enter this file

typedef Post                                         // not Blog.Post: the two do not mix

fn Blog.Post.link() => "/post/{$this.id}"            // a method added from outside
fn Post.title() => "mine"

Blog.publish(["id" => 1, "title" => "First <post>", "at" => [45.0, 9.0]])
Blog.publish(["id" => 2, "title" => "Second", "at" => ["lat" => 41.9, "lon" => 12.5]])

$title = "Posts"
include "10_site/page.phtml"
echo $title, " ", Blog.count_posts(), " ", type(Blog.latest().at), " ", distance([0, 0], [3, 4]), "\n"
