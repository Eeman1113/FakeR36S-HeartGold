# FakeR36S-HeartGold

Pokemon HeartGold on the fake R36S (GA36-MB, Allwinner A23, 2x Cortex-A7, 512 MB), for
[FakeR36S-OS](https://github.com/Eeman1113/FakeR36S-OS). One game, tuned for this device.

It runs on DraStic's armv7 Linux build (r2.5.0.4), as a **Nintendo DS** system in
EmulationStation (any DS game works; HeartGold gets its own layout). On the device it runs at
**full speed**, with room to spare (the intro ran at 188%).

### The striped picture, and its cause
DraStic creates its screen textures with no pixel format, so SDL picked ABGR8888. DraStic writes
B,G,R,A bytes (XRGB8888): red and blue swapped. It also leaves the alpha byte as junk (0xff on
every 4th pixel, 0x00 elsewhere), and this display honours alpha, so those pixels showed its blue
background as stripes. Found by dumping a raw frame on the device. hgshim creates the textures as
XRGB8888 instead.

### Auto-save
Like RetroArch on this OS: the game resumes where it was left. hgshim saves a state to slot 10
when DraStic's menu is opened (the way out), on power off and low battery, and every 5 minutes,
and loads it on the game's first frame. It calls DraStic's own save_state_index /
load_state_index, at fixed addresses in this exact build (checked byte for byte first), from the
same point in its game loop its hotkeys use.

## What is here

- `shim/hgshim.c`: an `LD_PRELOAD` layer between DraStic and SDL2. For now it logs what DraStic
  asks SDL for and can report the display as 16-bit (`HG_FORCE16=1`). It is where the screen
  layout will live: the top screen big and sharp, the touch screen as a side panel, and later
  a game-aware "FullDex-lite" layout, borrowing what [FullDex](https://github.com/mamesj/fulldex)
  (GPL-3.0) knows about HeartGold.
- `app/`: `launch.sh` (EmulationStation's nds system runs it) and the DraStic config (controls for the GA36 pad). Install: DraStic in `HOME/emus/drastic`, with `hgshim.so` and `launch.sh` beside it, games in `HOME/roms/nds`.

## Not here

No ROM and no DraStic binary. DraStic is closed source (by Exophase); its armv7 build comes
from Retro-Arena's binaries repo. Bring your own HeartGold dump.

## Controls

A B X Y L R Start Select as on a DS. R2 hold: fast forward. L2: swap screens. Left stick click:
DraStic menu (save states, exit; opening it auto-saves). Right stick click: touch.
