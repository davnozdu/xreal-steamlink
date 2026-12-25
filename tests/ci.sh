#!/bin/sh
# The tests that need neither glasses nor a host nor sample videos, on Linux (each file's own
# header has the macOS command).
set -eu
cd "$(dirname "$0")/.."; t=$(mktemp -d)
CC="${CC:-gcc} -g -w -D_GNU_SOURCE -include time.h -include sys/time.h -Iihslib/include -Iihslib/src -Iihslib/src/session -Iihslib/src/session/channels -Iprotobuf-c"
# the tests do not free their own windows at exit (macOS has no leak check): look for bad accesses only
export ASAN_OPTIONS=detect_leaks=0
LOOSE="-Wl,--unresolved-symbols=ignore-all -no-pie"
W="ihslib/src/session/window.c ihslib/src/ihs_buffer.c"
for n in late_frames lost_packets lost_start; do
    $CC -fsanitize=address tests/$n.c $W $LOOSE -o "$t/$n"; "$t/$n"; echo "ok $n"
done
$CC -fsanitize=address -Werror=implicit-function-declaration -Werror=int-conversion tests/lost_in_burst.c src/thread.c $W ihslib/src/protobuf/*.c protobuf-c/protobuf-c/protobuf-c.c $LOOSE -lpthread -o "$t/lost_in_burst"
"$t/lost_in_burst"; echo "ok lost_in_burst"
$CC tests/client_caps.c ihslib/src/protobuf/remoteplay.pb-c.c protobuf-c/protobuf-c/protobuf-c.c -o "$t/client_caps"
"$t/client_caps" > "$t/caps.bin"; echo "ok client_caps"
rm -rf "$t"
