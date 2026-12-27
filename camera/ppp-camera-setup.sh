#!/bin/sh
# Configures the rkisp1 media pipelines of both PinePhone Pro cameras.
# Applications that only speak plain V4L2 cannot do this themselves.
PATH=$PATH:/usr/sbin:/sbin
RUN=${XDG_RUNTIME_DIR:-/tmp}/ppp-camera.nodes
OW=1280; OH=960   # YU12 output; the app must use exactly this size
: > "$RUN"

config() { # sensor width height ae_target controls
    S=$1; W=$2; H=$3; M=
    CW=$((H * 4 / 3))   # 4:3 crop; also hides the garbage in the last imx258 columns
    for m in /dev/media*; do media-ctl -d $m -p 2>/dev/null | grep -q "$S" && { M=$m; break; }; done
    [ -n "$M" ] || { echo "$S: not found"; return; }
    E=$(media-ctl -d $M -p | grep -oE "$S [0-9]+-[0-9a-f]+" | head -1)
    s() { media-ctl -d $M --set-v4l2 "$1" >/dev/null || echo "FAILED $1"; }
    s "\"$E\":0[fmt:SBGGR10_1X10/${W}x${H}]"
    C=$(media-ctl -d $M --get-v4l2 "\"$E\":0" | grep -oE 'S[BGR]{4}10_1X10' | head -1)
    s "\"rkisp1_csi\":0[fmt:$C/${W}x${H}]"
    s "\"rkisp1_isp\":0[fmt:$C/${W}x${H} crop:(0,0)/${W}x${H}]"
    s "\"rkisp1_isp\":2[fmt:YUYV8_2X8/${W}x${H} crop:(0,0)/${W}x${H}]"
    s "\"rkisp1_resizer_mainpath\":0[fmt:YUYV8_2X8/${W}x${H} crop:($(((W-CW)/2)),0)/${CW}x${H}]"
    # 4:2:0 output needs a 1_5X8 bus format, otherwise streaming fails with EPIPE
    s "\"rkisp1_resizer_mainpath\":1[fmt:YUYV8_1_5X8/${OW}x${OH}]"
    D=$(media-ctl -d $M -e "$E"); V=$(media-ctl -d $M -e rkisp1_mainpath)
    v4l2-ctl -d $D -c "$5"
    v4l2-ctl -d $V --set-fmt-video=width=$OW,height=$OH,pixelformat=YU12
    L=$(media-ctl -d $M -p | grep -A3 dw9714 | grep -oE '/dev/v4l-subdev[0-9]+' | head -1)
    [ -n "$L" ] && v4l2-ctl -d $L -c focus_absolute=300   # no autofocus yet
    echo "$(media-ctl -d $M -e rkisp1_stats) $(media-ctl -d $M -e rkisp1_params) $D $W $H $4" >> "$RUN"
    echo "$S: $V ${OW}x${OH}"
}
config imx258 2104 1560 42 analogue_gain=300,digital_gain=1024
config ov8858 1632 1224 60 analogue_gain=300
