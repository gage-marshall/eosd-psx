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
# The SDK's GPU list: two halves of 20480 words (80 KB each, not its default 128 KB). The busiest frame
# measured used 7307 (Stage 5, frame 3000: main.c prints the high water after a test run); 640 bullets, a
# full effect pool, 512 items and the background together come to about 15000.
SDK_CFLAGS=${SDK_CFLAGS--DPK_WORDS=40960}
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
rm -f "$O_PORT/$NAME.out" "$O_PORT/$NAME.exe"     # a failed link leaves nothing to run by mistake
$LD -T 80010000 -e _start -o "$O_PORT/$NAME.out" $O/sdk/crt0.o $objs $O/libpsx.a
python3 tools/mkexe.py "$O_PORT/$NAME.out" "$O_PORT/$NAME.exe" 2>&1 | tee /dev/stderr | python3 -c '
import re, sys
m = re.search(r"bss (0x[0-9a-f]+) \+(0x[0-9a-f]+)", sys.stdin.read())
end = int(m.group(1), 16) + int(m.group(2), 16) if m else 0
if end > 0x801F0000:        # the stack comes down from 0x801FFF00: past 2 MB, clearing bss wraps onto the kernel
    sys.exit("build: the program ends at %#x: less than 64 KB left for the stack" % end)
' || { rm -f "$O_PORT/$NAME.exe"; exit 1; }
python3 "$R/tools/icache.py" "$O_PORT/$NAME.out"         # hot loops sharing I-cache lines with their callees: a warning
