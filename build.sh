#!/bin/sh
# Build the port: the ice-fairy SDK (submodule), then src/*.c *.s -> build/eosd.exe.
# The compiler is ice-fairy's newscc: link ice-fairy/build/newscc to a prefix, or set NEWSCC (absolute path).
# Game data is never read from or written into the repo except under the ignored game/ and gen/.
set -e
R=$(cd "$(dirname "$0")" && pwd)
cd "$R/ice-fairy"
. psx/sdk/build.sh
sdk_build
O_PORT=$R/build
mkdir -p "$O_PORT/obj" "$R/gen"
objs=""
for f in "$R"/src/*.c "$R"/src/*.s; do
    [ -f "$f" ] || continue
    b=$(basename "$f")
    $CC -O2 -I$SDK -I"$R/src" -I"$R/gen" -o "$O_PORT/obj/${b%.*}.o" "$f"
    objs="$objs $O_PORT/obj/${b%.*}.o"
done
$LD -T 80010000 -e _start -o "$O_PORT/eosd.out" $O/sdk/crt0.o $objs $O/libpsx.a
python3 tools/mkexe.py "$O_PORT/eosd.out" "$O_PORT/eosd.exe"
