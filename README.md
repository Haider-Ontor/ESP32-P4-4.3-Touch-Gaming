# Gaming on ESP32-P4 4.3" Touch

A touch-screen arcade for the **Waveshare ESP32-P4-WIFI6-Touch-LCD-4.3**. It runs a launcher with three games, all written from scratch in C on ESP-IDF, with no game engine.

![Desktop](docs/desktop.png)

| Brawlers '87 | Tic-Tac-Toe |
|---|---|
| ![Brawlers](docs/brawlers.png) | ![Tic-Tac-Toe](docs/tictactoe.png) |

*These screenshots are real frames captured from the board over USB serial (see [Debug console](#debug-console)).*

## Hardware

| Part | Detail |
|---|---|
| Board | Waveshare ESP32-P4-WIFI6-Touch-LCD-4.3 |
| SoC | ESP32-P4, dual-core RISC-V at 360 MHz |
| Memory | 32 MB PSRAM, 32 MB flash |
| Display | 4.3" 480×800 MIPI-DSI LCD (ST7701), used in landscape |
| Touch | GT911 capacitive, up to 5 points |
| Audio | ES8311 codec and the on-board speaker |

## What's done

All of the following was built, flashed and tested on the real board.

### Launcher ("ARCADE P4")
- A retro synthwave desktop with a game icon for each app, a status bar (volume, uptime) and a settings page.
- Games draw to a 400×240 RGB565 screen that is scaled 2× and rotated onto the panel. It runs at about **60 fps**.
- Multi-touch input, a small sound synthesiser (tones and noise through the ES8311), and save data in NVS.

### TOWER: *Iron Bastion* (tower defense)
- **12 levels** on 6 maps: Green Meadow, Twin Bends, Serpent Vale, Long Road, Frost Pass and The Spiral.
- **3 bosses**: Ogre King, Bone Dragon and Dark Lord.
- **6 turret types**: Machine Gun, Saw, Flamer, Bomb, Laser and Rocket. Each has its own upgrades and its own rules for hitting air or ground targets and for ignoring armor.
- **Enemies**: Goblin, Skeleton, Wolf, Bat (flying), Orc and Knight (armored).
- Credits are earned during a level. Gold is earned by winning levels and spent in the **Armory** to unlock turrets and buy perks (Sharper Ammo, War Chest, Thick Walls).
- A world map with a 3-star rating per level, a pause menu (resume, restart, quit) and a saved game.

### BRAWLERS '87 (1-on-1 fighter)
An original fighting game in the style of late-80s arcade fighters.
- You play **KAI** through a ladder of four opponents, each with a different fighting style and AI:
  - **TORA** in the Dojo
  - **BRUNO** at the Harbor
  - **LIN** at the Night Market
  - **KHAN** (boss) at the Mountain Temple
- **Moves**: walk, crouch, jump, punch, kick, low sweep (knocks the opponent down), jump kick, blocking (high, low and air rules), and a ki-blast special that costs meter.
- Each match is best of 3 rounds with a 99-second timer. Announcements include ROUND / FIGHT! / K.O. / TIME / DOUBLE K.O., with hit-stop, sparks and slow motion on the K.O.
- Also includes a versus screen, a continue countdown, a champion ending and your best stage saved in NVS.
- **Touch controls**: a virtual D-pad on the left and P / K / SP buttons on the right (pressing several at once works), plus a pause button.

### TIC TAC TOE
- Play against the CPU on **Easy** (makes random mistakes) or **Hard** (minimax, can't be beaten), or 2 players on one screen.
- Keeps a running score, alternates who starts, and highlights the winning line.

### Verified on hardware
- The launcher boots from flash and all icons and menus respond to touch.
- Tower defense: boots from the desktop and plays (turrets placed and firing at waves).
- Fighter: hits on both sides take health, knockdowns happen, the CPU attacks and wins rounds.
- Tic-Tac-Toe: moves for both sides and the CPU's replies.
- **Not yet tested**: a full 4-opponent fighter run from start to finish, so the difficulty curve is unchecked.

### Explored earlier (not in this repo)
- **Doom** with touch controls ran on this board. It was dropped to free flash and isn't included here because it needs the id Software WAD.
- **A J2ME (Java ME) runtime** (miniJVM with MIDP, M3G 3D and audio APIs) was built to run an old phone `.jar` game. The game started and its menus worked, but the 3D race never displayed, so the effort was shelved. It isn't published because it was built around a commercial game.

## What else this board can do

The ESP32-P4 is much stronger than older ESP32 chips. These ideas look realistic with this code base:

| Idea | Notes |
|---|---|
| More 2D arcade games (shmup, platformer, puzzle, breakout, snake, 2048) | They fit the existing 400×240 platform layer directly. |
| Simple 3D (raycaster, low-poly racer) | The P4 can software-render a low-poly 3D scene at playable frame rates. |
| Emulators (NES, Game Boy, Master System, Game Gear) | Well within reach. Several open-source ESP32 emulators already exist. You must supply your own ROMs. |
| Doom and other source ports (Wolfenstein 3D, Quake at low resolution) | Doom has been proven on this board. |
| Two-player over Wi-Fi 6 | The on-board ESP32-C6 provides Wi-Fi and BLE, which could connect two boards or use BLE gamepads. |
| Bluetooth or USB gamepads | The P4 has USB OTG, and BLE is available through the C6. |
| Loading games from a microSD card | The board has a TF card slot. |
| Camera games (motion or AR) | The board has a MIPI-CSI camera connector. |
| Higher-resolution rendering | The current 2× scale is a style choice. Drawing natively at 800×480 costs about 4× the fill rate. |

## Build and flash

You need **ESP-IDF v5.4 or newer** (developed with v5.5.7). The board support package and codec driver are fetched automatically by the IDF Component Manager.

```powershell
idf.py set-target esp32p4      # first build only
idf.py build
idf.py -p COM12 flash          # full flash: bootloader, partition table, app
```

`flash_arcade.ps1` is a faster script for later updates. It rebuilds and writes only the app image to the `ota_1` slot at 0x420000:

```powershell
.\flash_arcade.ps1 -Port COM12
```

### Partition layout (`partitions.csv`)

| Name | Offset | Size | Use |
|---|---|---|---|
| nvs | 0x9000 | 24 KB | Settings and save games |
| ota_0 | 0x20000 | 4 MB | Spare app slot |
| ota_1 | 0x420000 | 4 MB | Arcade launcher |
| j2me (0x40) | 0x820000 | 6 MB | Spare data partition |

All partitions sit below 16 MB because the bootloader can't address flash above that.

## Debug console

The firmware listens on the USB serial port at 115200 baud. This makes it possible to test the games automatically without touching the screen.

| Command | Action |
|---|---|
| `T x y ms` | Tap at (x, y) in 400×240 coordinates |
| `H x y ms` | Hold at (x, y) for `ms` milliseconds |
| `S` | Dump the current frame as hex (about 35 s) |

Two helper scripts are in `tools/`:
- `tools/shot.py PORT out.hex [tap:x,y] [hold:x,y,ms] [wait:s]` runs a sequence of inputs, then captures the frame.
- `tools/hex2png.py out.hex out.png` turns that capture into a PNG.

## Source layout

```
main/
  main.c        board init, display scale and rotate, touch, audio, NVS, debug console
  platform.h    API the games use (touch, present, sound, save)
  gfx.c/.h      2D drawing: rects, discs, lines, triangles, blending, bitmap font
  launcher.c    desktop, icons, settings
  td.c          TOWER / Iron Bastion
  fighter.c     BRAWLERS '87
  ttt.c         TIC TAC TOE
  app_switch.c  boot the other app slot
tools/          screenshot capture scripts
docs/           screenshots
```

## License

MIT. See [LICENSE](LICENSE).
