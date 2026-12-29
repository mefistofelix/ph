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
if [[ $# -ge 2 ]]; then
  "out/ph$exe" build ${3:-} "$1" "$2.c"
  "$ZIG" cc $common -fno-vectorize -fno-slp-vectorize ${CFLAGS:-} -DPH_AOT -ffp-contract=off -I. "$2.c" src/ph.c -o "$2$exe" -lm -lpthread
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
  jit=-DPH_JIT
fi
"$ZIG" cc $common $warn ${CFLAGS:-} $jit src/ph.c -o "out/ph$exe" -lm -lpthread
