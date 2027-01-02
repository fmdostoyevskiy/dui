#!/bin/sh
# Builds Dostoyevsky UI, 32-bit Windows, with clang + lld; no Windows SDK or mingw needed.
# build/dui.dll is the mod; build/version.dll is the loader the game picks up (src/loader/loader.c).
set -e
cd "$(dirname "$0")"
LLVM=${LLVM:-/usr/lib/llvm/20/bin}   # clang, lld and the rest all come from here; releases use 20 as well
VERSION=${VERSION:-dev}              # the release tag, shown on the log's first line
mkdir -p build
"$LLVM/llvm-dlltool" -m i386 -k -d src/core/kernel32.def -l build/kernel32.lib

compile() {   # source object [extra flags]
    src=$1; obj=$2; shift 2
    "$LLVM/clang" -target i686-pc-windows-msvc -Isrc -O2 -ffreestanding -fno-builtin -fno-stack-protector -msse2 -mfpmath=sse \
          -fno-vectorize -fno-slp-vectorize -fno-asynchronous-unwind-tables -Wall -Wextra -Wno-unused-parameter \
          "$@" -c "$src" -o "$obj"
}
link() {   # output.dll object resource-script [extra flags]
    out=$1; obj=$2; rc=$3; shift 3
    "$LLVM/llvm-rc" /no-preprocess /fo "build/${out%.dll}.res" "$rc"
    "$LLVM/lld-link" /dll /nologo /machine:x86 /nodefaultlib /entry:DllMain /subsystem:windows \
          "$@" /out:"build/$out" /map:"build/${out%.dll}.map" "$obj" "build/${out%.dll}.res" build/kernel32.lib
}

compile src/core/wgmod.c build/dui.obj "-DWG_VERSION=\"$VERSION\""
link dui.dll build/dui.obj src/core/dui.rc
compile src/loader/loader.c build/loader.obj -Wno-unused-function
link version.dll build/loader.obj src/loader/loader.rc /def:src/loader/version.def
echo "built $(pwd)/build/version.dll and dui.dll"
