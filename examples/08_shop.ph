// A small shop: types without a layout. The data stay ordinary arrays, a type only adds methods.
typedef Product: Printable
typedef Cart: Printable, Countable

fn Printable.print() { echo $this.text(), "\n" }          // for whoever has text()
fn Countable.is_empty() => $this.size() == 0

fn Product.text() => "{$this.name} ({$this.price} EUR)"

fn Cart.size() { $n = 0; foreach ($this.lines ?? [] as $l) $n += $l.qty; return $n }
fn Cart.add($product, $qty = 1) {                         // writes $this: the caller's cart changes
    if ($qty < 1) throw error("CartError", "quantity must be positive")
    $id = $product.id
    if (isset($this.lines[$id])) $this.lines[$id].qty += $qty
    else $this.lines[$id] = ["product": $product, "qty": $qty]
}
fn Cart.total() => array_reduce($this.lines ?? [], fn($sum, $l) => $sum + $l.product.price * $l.qty, 0)
fn Cart.text() {
    $s = "cart of {$this.size()}, total {$this.total()}"
    foreach ($this.lines ?? [] as $l) $s ~= "\n  {$l.qty} x {$l.product.text()}"
    return $s
}

$globals.orders = []                                      // all the functions see it
fn checkout(ref $cart) {
    if ($cart.is_empty()) throw error("CartError", "the cart is empty")
    $globals.orders[] = $cart
    $cart = Cart([])                                      // the caller gets an empty cart back
    return count($globals.orders)
}

$book: Product = ["id": "b1", "name": "Book", "price": 12.5]
$pen: Product = ["id": "p1", "name": "Pen", "price": 2]

$cart: Cart = []
$cart.add($book)
$cart.add($pen, 3)
$cart.add($book)
$cart.print()

$saved = $cart                                            // a copy
$cart.add($pen, 100)
echo $saved.total(), " ", $cart.total(), "\n"

echo "order ", checkout(ref $cart), ", now ", $cart.size(), " items\n"
try { checkout(ref $cart) } catch (CartError $e) { echo $e.message, "; still a ", type($cart), "\n" }
try { $saved.add($pen, 0) } catch (CartError $e) { echo $e.message, "; still ", $saved.size(), " items\n" }
echo $cart is Printable ? "printable" : "-", " ", $book is Cart ? "cart" : "not a cart", "\n"
echo json_encode($globals.orders[0].lines["p1"]), "\n"
