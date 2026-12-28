// Implicit conversions as in PHP 8.
echo "10" + 5, "\n";                     // 15
echo "1.5" + 1, "\n";                    // 2.5
echo 7 ~ "", "\n";                       // 7
echo "10" == 10 ? "yes" : "no", "\n";     // yes
echo "10" === 10 ? "yes" : "no", "\n";    // no
echo 0 == "abc" ? "yes" : "no", "\n";     // no

$a["1"] = "x";
echo $a[1], "\n";                        // x

try {
    echo "abc" + 1;
} catch (TypeError $e) {
    echo "type error\n";             // type error
}
