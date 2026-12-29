#!/usr/bin/env bash
# ./build.sh                    -> out/ph
# ./build.sh file.ph out/name         -> native executable of the program
# ./build.sh file.ph out/name --run   -> the same, after running it once to see the types of its loops
# Compiler: $ZIG, or tools/zig (downloaded the first time).
set -euo pipefail
cd "$(dirname "$0")"
version=0.17.0-dev.2313+5b9147ed5
mkdir -p tools build out
os=linux; exe=; ext=tar.xz; arch=$(uname -m)
case "$(uname -s)" in
  MINGW*|MSYS*) os=windows; exe=.exe; ext=zip ;;
  Darwin) os=macos ;;
esac
if [[ $arch == arm64 ]]; then arch=aarch64; fi
ZIG=${ZIG:-tools/zig-$arch-$os-$version/zig$exe}
if [[ ! -x $ZIG ]]; then
  curl -fL "https://ziglang.org/builds/zig-$arch-$os-$version.$ext" -o "tools/zig.$ext"
  if [[ $ext == zip ]]; then unzip -q tools/zig.zip -d tools; else tar -xf tools/zig.tar.xz -C tools; fi
fi
common="-std=gnu23 -O2 -Isrc -fno-sanitize=all -fno-stack-protector -fomit-frame-pointer"
warn="-Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers"
# The libraries of others: their sources, in deps/, and an archive of each, made with our options and not with their build systems.
fetch() { [[ -d deps/$1 ]] || { echo "$2"; mkdir -p "deps/$1"; curl -fL "$2" | tar -xz --strip-components=1 -C "deps/$1"; }; }
lib() { [[ -f build/$1.a ]] || "$ZIG" build-lib -O ReleaseFast -lc -femit-bin="build/$1.a" -cflags -w -fno-sanitize=all $2 -- "${@:3}"; }
if [[ ! -d deps/timelib ]]; then # from PHP, that has the files made by re2c
  curl -fL --create-dirs "https://raw.githubusercontent.com/php/php-src/php-8.6.1/ext/date/lib/{LICENSE.rst,astro.c,astro.h,dow.c,duration.c,fallbackmap.h,interval.c,parse_date.c,parse_iso_intervals.c,parse_posix.c,parse_tz.c,timelib.c,timelib.h,timelib_private.h,timezonedb.h,timezonemap.h,tm2unixtime.c,unixtime2tm.c}" -o "deps/timelib/#1"
fi
fetch pcre2 https://github.com/PCRE2Project/pcre2/releases/download/pcre2-10.50/pcre2-10.50.tar.gz
[[ -f deps/pcre2/src/pcre2.h ]] || cp deps/pcre2/src/pcre2.h.generic deps/pcre2/src/pcre2.h
[[ -f deps/pcre2/src/pcre2_chartables.c ]] || cp deps/pcre2/src/pcre2_chartables.c.dist deps/pcre2/src/pcre2_chartables.c
lib timelib "" deps/timelib/*.c &
lib pcre2 "-DPCRE2_CODE_UNIT_WIDTH=8 -DPCRE2_STATIC -DPCRE2_EXPORT= -DHAVE_MEMMOVE=1 -DSUPPORT_PCRE2_8=1 -DSUPPORT_UNICODE=1 -DSUPPORT_JIT=1 -DHEAP_LIMIT=20000000 -DLINK_SIZE=2 -DMATCH_LIMIT=10000000 \
  -DMATCH_LIMIT_DEPTH=10000000 -DMAX_NAME_COUNT=10000 -DMAX_NAME_SIZE=128 -DMAX_VARLOOKBEHIND=255 -DNEWLINE_DEFAULT=2 -DPARENS_NEST_LIMIT=250 -Ideps/pcre2/src" \
  $(ls deps/pcre2/src/*.c | grep -vE '_(dftables|fuzz\w*|jit_match|jit_misc|jit_test|printint|ucptables)\.c|pcre2(demo|grep|posix|posix_test|test)\.c')
wait $!
libs="-DPH_X -isystem deps/timelib -isystem deps/pcre2/src"; link="build/timelib.a build/pcre2.a -lm -lpthread"
if [[ $# -ge 2 ]]; then
  "out/ph$exe" build ${3:-} "$1" "$2.c"
  "$ZIG" cc $common -fno-vectorize -fno-slp-vectorize ${CFLAGS:-} -DPH_AOT $libs -ffp-contract=off -I. "$2.c" src/ph.c -o "$2$exe" $link
  exit
fi
jit=; win=; [[ $os == windows ]] && win=-DPH_WIN
if [[ $arch == x86_64 ]]; then # the stencils: the same ph.c compiled on its own, always as ELF
  stencil="-target x86_64-freestanding-none $common -DPH_STENCIL $win -g0 -ffreestanding -fno-pic -fno-pie \
    -mcmodel=small -mno-red-zone -fno-jump-tables -fno-asynchronous-unwind-tables -fno-unwind-tables"
  "$ZIG" cc $stencil -c src/ph.c -o build/stencil.o &
  first=$!
  "$ZIG" cc $stencil -O1 -mcmodel=kernel -DPH_IR -c src/micro.c -o build/micro.o &
  "$ZIG" cc $stencil -fno-vectorize -fno-slp-vectorize -DPH_IR -S -emit-llvm src/ph.c -o build/ir.txt
  tr -d "\r" < build/ir.txt > build/ir.ll
  wait $first $!
  jit="-DPH_JIT --embed-dir=build"
fi
"$ZIG" cc $common $warn ${CFLAGS:-} $jit $libs src/ph.c -o "out/ph$exe" $link
