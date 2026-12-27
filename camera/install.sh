#!/bin/sh
# Run on the phone as the normal user. Nothing outside $HOME is modified.
set -e
cd "$(dirname "$0")"
D=$HOME/.local/share/ppp-camera
SYS=/usr/lib64/qt5/qml/com/jolla/camera
[ -f bin/rkisp1-3a ] && [ -f bin/ready-shim.so ] || { echo "bin/ is missing: run build.sh on a PC or use the release archive"; exit 1; }
command -v media-ctl >/dev/null || [ -x /usr/sbin/media-ctl ] || { echo "media-ctl is missing (package v4l-utils)"; exit 1; }
rm -rf "$D.new"; mkdir -p "$D.new/qml/com/jolla"
cp -r "$SYS" "$D.new/qml/com/jolla/camera"
python3 apply_patch.py qml/jolla-camera-1.2.30.3.patch "$D.new/qml/com/jolla/camera"
cp bin/rkisp1-3a bin/ready-shim.so ppp-camera.sh ppp-camera-setup.sh "$D.new/"
chmod 755 "$D.new/rkisp1-3a"
rm -rf "$D"; mv "$D.new" "$D"
dconf write /apps/jolla-camera/deviceId "'/dev/video5'"
dconf write /apps/jolla-camera/previousBackFacingDeviceId "'/dev/video5'"
mkdir -p "$HOME/.local/share/applications"
cat > "$HOME/.local/share/applications/ppp-camera.desktop" <<E
[Desktop Entry]
Type=Application
Name=Camera PPP
Icon=icon-launcher-camera
Exec=/bin/sh $D/ppp-camera.sh

[X-Sailjail]
Sandboxing=Disabled
E
echo "Installed. Open \"Camera PPP\" from the launcher."
