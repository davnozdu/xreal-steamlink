#!/bin/sh
set -eu
cd "$(dirname "$0")"
base=https://dl-cdn.alpinelinux.org/alpine/v3.22/main/aarch64
mkdir -p .deps/sysroot
fetch() {
    name=$1
    expected=$2
    curl -fsSL "$base/$name.apk" -o ".deps/$name.apk"
    printf '%s  %s\n' "$expected" ".deps/$name.apk" | shasum -a 256 -c -
    tar -xzf ".deps/$name.apk" -C .deps/sysroot usr
}
fetch mbedtls-dev-3.6.8-r0 3064272aa7111258045692a9d448c96686486bbbbb06f4ade7162debe44941e8
fetch mbedtls-static-3.6.8-r0 ad5080d85b46ef45643fd0da43dae3bb59ca89ffa96ebc9f420e5aa4a83a109a
# Static fixed-point libopus for Steam audio (no static package in Alpine).
if [ ! -f .deps/opus/lib/libopus.a ]; then
    curl -fsSL https://downloads.xiph.org/releases/opus/opus-1.5.2.tar.gz -o .deps/opus-1.5.2.tar.gz
    printf '%s  %s\n' 65c1d2f78b9f2fb20082c38cbe47c951ad5839345876e46941612ee87f9a7ce1 .deps/opus-1.5.2.tar.gz | shasum -a 256 -c -
    rm -rf .deps/opus-1.5.2 && tar -xzf .deps/opus-1.5.2.tar.gz -C .deps
    (cd .deps/opus-1.5.2 &&
        CC="zig cc -target aarch64-linux-musl -mcpu=cortex_a53" AR="zig ar" RANLIB="zig ranlib" \
        ./configure --host=aarch64-linux-musl --enable-fixed-point --disable-shared --enable-static \
            --disable-doc --disable-extra-programs --prefix="$PWD/../opus" >/dev/null &&
        make -j4 >/dev/null && make install >/dev/null)
fi
