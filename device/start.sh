#!/bin/sh
# Menu item of the launcher. HEVC needs a player that knows --game-hevc; with an older one
# the client is told to ask the host for H.264 at once instead of failing first.
# exec keeps the process name xreal-steamlink, by which xreal_audiod knows a game.
P=/usrdata/opt/packages/player/xreal_miniplay
mkdir -p /usrdata/opt/var/steamlink
if grep -q -- --game-hevc "$P" 2>/dev/null; then
    exec /usrdata/opt/bin/xreal-steamlink "$@"
fi
exec /usrdata/opt/bin/xreal-steamlink --h264 "$@"
