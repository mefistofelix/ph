fn fib($n) { return $n < 2 ? $n : fib($n - 1) + fib($n - 2) }
$t = clock()
$r = fib(32)
echo "fib      ", clock() - $t, " ", $r, "\n"
