# RK818 battery gauge

Patch for `drivers/power/supply/rk818_battery.c` in
[kernel-megi](https://github.com/sailfish-on-dontbeevil/kernel-megi), branch
`orange-pi-7.0` (d3d04d82284e).

## Symptoms

- After the first suspend the percentage, voltage and charging state freeze until
  the next boot. The phone kept reporting "93 %, charging, 4.31 V" while it was
  unplugged and the PMIC itself read 3.63 V at -1.45 A.
- The phone announces an empty battery and powers off while well charged.

## Cause

- The polling work is queued again on resume but was seen to never run again. It
  uses a freezable workqueue although the suspend callback already cancels it. The
  patch uses a normal one. The exact reason for the stall is not known.
- One voltage sample below 3.4 V sets the capacity to 0 %. Load spikes cause such
  dips (camera on: about 5 W and hundreds of low voltage interrupts). Sailfish's
  dsme powers off at 0-1 %, even when charging. The patch requires six consecutive
  low samples, about 30 seconds.

The power off itself was not captured in a log; the second cause comes from
reading the driver and dsme.

## Status

Compiles. **Not tested on a phone yet.**
