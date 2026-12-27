#!/bin/sh
# Starts the patched copy of the Jolla camera with auto exposure and white balance.
D=$HOME/.local/share/ppp-camera
kill $(ps -eo pid,args | grep "[r]kisp1-3a /dev" | awk '{print $1}') 2>/dev/null
sh "$D/ppp-camera-setup.sh"
PIDS=
while read -r stats params sensor w h target; do
    WIDTH=$w HEIGHT=$h TARGET=$target "$D/rkisp1-3a" "$stats" "$params" "$sensor" &
    PIDS="$PIDS $!"
done < "${XDG_RUNTIME_DIR:-/tmp}/ppp-camera.nodes"
trap 'kill $PIDS 2>/dev/null' EXIT
trap 'kill $APP 2>/dev/null' TERM INT
QML2_IMPORT_PATH="$D/qml" LD_PRELOAD="$D/ready-shim.so" /usr/bin/jolla-camera &
APP=$!
wait $APP
