#!/usr/bin/env bash
# Every tests/X.out is the expected output of tests/X.ph or examples/X.ph*.
# ./test.sh runs the interpreter and the JIT; ./test.sh aot the native executables too, built with and without --run.
cd "$(dirname "$0")"
check() { # expected, command...
  local got=build/got.$BASHPID
  "${@:2}" > "$got" 2>&1; local code=$?
  if [[ $code == 0 ]] && diff "$1" "$got" > "$got.diff"; then echo "ok   ${*:2}"
  else echo "FAIL ${*:2} (exit $code)"; diff "$1" "$got" | head -20; touch build/failed; fi
}
zig=${ZIG:-$(echo tools/zig-*/zig)}
case "$(uname -s)" in MINGW*|MSYS*) so=dll ;; Darwin) so=dylib ;; *) so=so ;; esac
"$zig" cc -shared -fPIC -O1 tests/ffi.c -o build/ffi.$so -lpthread # the C library that tests/ffi.ph calls
native() { ./build.sh "$2" "build/$3$4" $4 > "build/$3$4.log" 2>&1 && check "$1" "build/$3$4" || { cat "build/$3$4.log"; touch build/failed; }; }
slot() { while (( $(jobs -rp | wc -l) >= 8 )); do wait -n; done; }
rm -f build/failed
X=${PH_X:-}
host() { "$zig" cc -std=gnu23 -O1 -Isrc -fno-sanitize=all $X tests/host.c -o build/host -lm -lpthread && check tests/host.txt build/host || touch build/failed; }
host &
for out in tests/*.out; do
  name=$(basename "$out" .out)
  for src in tests/$name.ph examples/$name.ph examples/$name.phtml; do
    [[ -f $src ]] || continue
    slot; check "$out" out/ph --nojit "$src" &
    slot; check "$out" out/ph "$src" &
    if [[ ${1:-} == aot ]]; then for run in "" --run; do slot; native "$out" "$src" "$name" "$run" & done; fi
  done
done
wait
[[ ! -e build/failed ]]
