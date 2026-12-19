# XREAL Steam Link

Steam Remote Play receiver prototype for XREAL One Pro. It discovers Steam
hosts, pairs with a PIN, receives H.264 video, and forwards it to the device's
MiniPlay game player. Steam Remote Play on the host remains the streaming
server.

## Build

The build produces a static AArch64 Linux receiver in `dist/`. On macOS, the
project was built with Zig 0.17.1 and Alpine 3.22 ARM64 musl development
libraries. Install `zig`, `curl`, `tar`, `shasum`, and Python 3, then run:

```sh
git clone --recurse-submodules https://github.com/davnozdu/xreal-steamlink.git
cd xreal-steamlink
./fetch-deps.sh
./build.sh
```

The scripts pin and checksum the mbedTLS packages. `XREAL_MBEDTLS_ROOT` can
point to a compatible ARM64 musl sysroot instead. To also build the separate
MiniPlay game player, set `XREAL_GAME_FFMPEG_INC`, `XREAL_GAME_CLANG`, and
`XREAL_GAME_SYSROOT` as described in `build.sh`.

## Use

The receiver supports host discovery and menu-driven pairing through the
device app profile, as well as direct commands:

```sh
xreal-steamlink pair HOST_IPV4
xreal-steamlink stream HOST_IPV4 [720p|1080p]
xreal-steamlink replay < video.h264
```

Pairing credentials are stored on-device under
`/usrdata/opt/var/steamlink` with restrictive file permissions. The app
profile in `device/app.conf` is an example for the USB fallback address used
by this device setup; adjust it for your installation.

## Scope

This is an experimental receiver, not a complete Steam Link replacement. The
current implementation handles H.264 video; audio and HID forwarding are not
enabled. Hardware checks documented during development cover specific XREAL
One Pro and host configurations; they do not establish compatibility with all
Steam hosts, networks, firmware versions, or 1080p60 gameplay. See build and
runtime logs on the target device when validating a setup.

The `ihslib` and `protobuf-c` submodules retain their own licenses. This
repository does not currently declare a license for its top-level code.
