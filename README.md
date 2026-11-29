# FakeR36S-HeartGold

Pokemon HeartGold on the fake R36S (GA36-MB, Allwinner A23, 2x Cortex-A7, 512 MB), for
[FakeR36S-OS](https://github.com/Eeman1113/FakeR36S-OS). One game, tuned for this device.

It runs on DraStic's armv7 Linux build (r2.5.0.4). First test on the device: it **runs at full
speed**. The picture came out striped and blue, a pixel format mismatch between this DraStic
build (made for 16-bit Raspberry Pi screens) and the device's 32-bit display.

## What is here

- `shim/hgshim.c`: an `LD_PRELOAD` layer between DraStic and SDL2. For now it logs what DraStic
  asks SDL for and can report the display as 16-bit (`HG_FORCE16=1`). It is where the screen
  layout will live: the top screen big and sharp, the touch screen as a side panel, and later
  a game-aware "FullDex-lite" layout, borrowing what [FullDex](https://github.com/mamesj/fulldex)
  (GPL-3.0) knows about HeartGold.
- `app/`: the launcher, DraStic config (controls for the GA36 pad) and the Ports menu entry.

## Not here

No ROM and no DraStic binary. DraStic is closed source (by Exophase); its armv7 build comes
from Retro-Arena's binaries repo. Bring your own HeartGold dump.

## Controls

A B X Y L R Start Select as on a DS. R2 hold: fast forward. L2: swap screens. Left stick click:
DraStic menu (save states, exit). Right stick click: touch.
