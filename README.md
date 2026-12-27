# Sailfish OS on PinePhone Pro: camera and battery fixes

Fixes for the [sailfish-on-dontbeevil](https://github.com/sailfish-on-dontbeevil)
community port. Tested on one PinePhone Pro with Sailfish OS 5.0.0.77,
kernel 7.0.0 and jolla-camera 1.2.30.3.

| Problem | Fix | Status |
| --- | --- | --- |
| Camera app shows nothing, both cameras | [camera/](camera/) | works |
| Battery percentage freezes after suspend; phone powers off "empty" while charged | [battery/](battery/) | kernel patch, see its README for test status |

## Camera

Works: preview and photos on both cameras (1280x960), correct orientation, auto
exposure, auto white balance, shutter sound and animation.

Not working yet: autofocus (fixed focus), full resolution photos, flash. Video
recording is untested.

### Install

No root needed. Download the release archive on the phone (or run
`camera/build.sh` on a PC with an aarch64 cross compiler and copy `camera/`
over), then as the normal user:

    sh camera/install.sh

Open **Camera PPP** from the launcher; the stock Camera icon is left as it is.
Remove everything with `sh camera/uninstall.sh`.

The Jolla camera app is proprietary, so it is not distributed here. The
installer copies the QML files already on your phone to your home directory and
patches that copy. If the app version differs, it stops without changing
anything.

### What was wrong

- **Black preview.** The rkisp1 driver needs its media pipeline configured before
  streaming, which a plain V4L2 app never does. For 4:2:0 output the resizer
  source pad must be `YUYV8_1_5X8`, otherwise streaming fails with `EPIPE`
  (`start pipeline failed -32`). → `ppp-camera-setup.sh`
- **Shutter button does nothing.** The Qt camerabin plugin listens for
  `notify::ready-for-capture` but never reads the initial value. A source that is
  ready from the start never notifies, so capture stays disabled.
  → `ready-shim.c` works around it; the proper fix is to read the property once
  after connecting, in `CameraBinSession::buildCameraSource()`.
- **Dark, green image.** The ISP does no auto exposure or white balance by itself,
  that is the job of a userspace process (normally libcamera). → `rkisp1-3a.c`, a
  small static daemon that reads the ISP statistics and sets sensor exposure and
  gain, white balance gains, black level and gamma.
- **Rotated and mirrored.** The V4L2 backend reports neither camera position nor
  orientation. → QML patch
- **No shutter feedback.** The V4L2 source never emits `imageExposed`. → QML patch
- **Blue line at the edge.** The last imx258 columns are garbage. → cropped

## License

GPL-2.0-or-later for the code in this repository; the kernel patch is GPL-2.0.
The context lines in `camera/qml/*.patch` belong to Jolla and are included only
to locate the changes.
