#!/bin/sh
# make.sh VERSION OUT.tar.gz - package "steamlink" for xreal-installer (paths from /usrdata).
set -eu
here=$(cd "$(dirname "$0")/.." && pwd); s=$(mktemp -d); p=$s/root
mkdir -p "$p/pkg" "$p/opt/bin" "$p/opt/packages/steamlink"
echo steamlink > "$p/pkg/ID"; echo "$1" > "$p/pkg/VERSION"
echo opt/packages/steamlink/app.conf > "$p/pkg/conffiles"      # the fallback address is the user's
install -m 755 "$here/dist/xreal-steamlink" "$p/opt/bin/xreal-steamlink"
install -m 755 "$here/device/start.sh" "$p/opt/packages/steamlink/start.sh"
install -m 644 "$here/device/app.conf" "$p/opt/packages/steamlink/app.conf"
( cd "$p" && tar czf "$2" --owner=0 --group=0 pkg opt ); rm -rf "$s"
