#!/bin/sh
set -eu
cd "$(dirname "$0")"
: "${XREAL_MBEDTLS_ROOT:=$PWD/.deps/sysroot}"
: "${XREAL_OPUS_ROOT:=$PWD/.deps/opus}"
mkdir -p dist
zig cc -target aarch64-linux-musl -mcpu=cortex_a53 -static -pthread -O2 -D_GNU_SOURCE -include sys/time.h \
    -I ihslib/include -I ihslib/src -I protobuf-c -isystem "$XREAL_MBEDTLS_ROOT/usr/include" -isystem "$XREAL_OPUS_ROOT/include/opus" \
    src/*.c ihslib/src/*.c ihslib/src/client/*.c ihslib/src/session/*.c \
    ihslib/src/session/channels/*.c ihslib/src/session/channels/video/*.c \
    ihslib/src/session/channels/control/*.c \
    ihslib/src/crypto/impl_mbedtls.c ihslib/src/hid/*.c ihslib/src/protobuf/*.c \
    ihslib/src/platforms/ihs_ip_posix.c ihslib/src/platforms/ihs_udp_posix.c \
    protobuf-c/protobuf-c/protobuf-c.c "$XREAL_MBEDTLS_ROOT/usr/lib/libmbedcrypto.a" "$XREAL_OPUS_ROOT/lib/libopus.a" \
    -o dist/xreal-steamlink

# Supply the AArch64 toolchain and FFmpeg 6 headers used for MiniPlay.
# Without them only the Steam receiver is rebuilt.
if [ -n "${XREAL_GAME_FFMPEG_INC:-}" ]; then
    python3 ../xreal-one-pro-player/build.py \
        --clang "${XREAL_GAME_CLANG:-clang}" \
        --sysroot "${XREAL_GAME_SYSROOT:-/usr/aarch64-linux-gnu}" \
        --ffmpeg-inc "$XREAL_GAME_FFMPEG_INC" \
        --output "$PWD/dist/xreal_miniplay"
fi
