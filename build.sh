#!/bin/sh
# Build the port: the ice-fairy SDK (submodule), then src/*.c *.s -> build/eosd.exe.
#   ./build.sh tests/NAME    builds a test instead: tests/NAME/*.c *.s, with src/ except its main.c,
#                            -> build/NAME.exe
# The compiler is ice-fairy's newscc: link ice-fairy/build/newscc to a prefix, or set NEWSCC (absolute path).
# Game data is never read from or written into the repo except under the ignored game/ and gen/.
set -e
R=$(cd "$(dirname "$0")" && pwd)
D=$R/${1:-src}
NAME=$( [ -z "$1" ] && echo eosd || basename "$1" )
[ -d "$D" ] || { echo "no $D" >&2; exit 1; }
cd "$R/ice-fairy"
. psx/sdk/build.sh
sdk_build
O_PORT=$R/build
mkdir -p "$O_PORT/obj/$NAME" "$R/gen"
objs=""
srcs="$D/*.c $D/*.s"
[ "$D" = "$R/src" ] || srcs="$srcs $R/src/*.c $R/src/*.s"
for f in $srcs; do
    [ -f "$f" ] || continue
    b=$(basename "$f")
    if [ "$D" != "$R/src" ] && [ "$(dirname "$f")" = "$R/src" ]; then
        [ "$b" = main.c ] && continue
        b=src_$b
    fi
    $CC -O2 -I$SDK -I"$D" -I"$R/src" -I"$R/gen" -o "$O_PORT/obj/$NAME/${b%.*}.o" "$f"
    objs="$objs $O_PORT/obj/$NAME/${b%.*}.o"
done
$LD -T 80010000 -e _start -o "$O_PORT/$NAME.out" $O/sdk/crt0.o $objs $O/libpsx.a
python3 tools/mkexe.py "$O_PORT/$NAME.out" "$O_PORT/$NAME.exe"
