# The Chaos Engine (CD32) – native port

A native C + SDL2 port of the Amiga CD32 version of *The Chaos Engine* (The Bitmap Brothers, 1994;
CD32 conversion by Mike Montgomery), built from a disassembly of the original executable.
Targets: Windows, Linux (incl. Steam Deck) and macOS.

## Status

The whole game runs natively. The original 68020 code is **statically recompiled to C**
(`tools/m68k2c.py` -> `gen/`), the AmigaOS calls are replaced by native code (`src/os.c`), and the
AGA chipset is emulated (`src/chipset.c`, `src/paula.c`). Tested so far: the full intro, the
title and menus, character selection, the attract demo on several levels, and starting a
one-player game on World 1 with CD music, Paula sound effects and in-game music.

## Goals

1. **Faithful port of the CD32 version** – same game logic, graphics, timing, CD music and sound.
   Later, possibly borrow the best bits of the Mega Drive / SNES versions.
2. **INI file for settings** (as in the Deluxe Galaga port): video scale/filter, fullscreen,
   volumes, controller mapping, language.
3. **Modern controller support** through SDL2's GameController API (Xbox/PlayStation/Switch pads,
   Steam Deck, A500 Mini pad), with keyboard fallback.
4. **Two players on two pads.** The CD32 version already supports two players; the port maps
   one SDL pad to each CD32 port.

## Layout

```
C:\Chaos Engine\           original CD32 data files (untouched)
  music\Track02-14.ogg     CD audio tracks
  recomp\
    tools\unpack_achaos.py   RNC ProPack-1 unpacker for the crunched ACHAOS executable
    tools\disasm.py          recursive-descent 68020 disassembler (uses the reloc table)
    tools\listing.py         annotated listing + hardware/OS report generator
    build\ACHAOS.unpacked    clean single-hunk Amiga executable (loads in IRA/Ghidra/WinUAE)
    build\ACHAOS.bin         flat unpacked image (696,328 bytes; code+data ends at $A77FC)
    build\ACHAOS.relocs.txt  2,559 absolute relocations (all hunk-internal)
    build\achaos.s           annotated, labelled listing
    build\achaos_report.txt  OS calls, custom-chip/CIA usage, file names
    tools\symbols.txt        names for known routines/variables (used by listing.py)
    tools\cg.py              query helper: callers, callees, loops, address ranges
    docs\program-structure.md  start-up, frame structure, input path, files and audio
    tools\m68k2c.py          static recompiler: 68020 -> C
    tools\seeds.txt          extra code entry points
    gen\                     generated C for the whole game (do not edit; regenerate)
    src\                     native port (C + SDL2): runtime, chipset, OS replacements, platform
    third_party\stb_vorbis.c Ogg decoder for the CD tracks (public domain)
    CMakeLists.txt
    build-win\               prebuilt Windows test build (chaos.exe, chaos_selftest.exe, SDL2.dll)
```

Regenerate everything:

```
python3 tools/unpack_achaos.py ../ACHAOS build
python3 tools/disasm.py   build/ACHAOS.bin build/ACHAOS.relocs.txt build/achaos
python3 tools/listing.py  build/ACHAOS.bin build/ACHAOS.relocs.txt build/achaos.pkl build/achaos.s
```

## What the executable looks like

* `ACHAOS` is crunched with **Rob Northen ProPack method 1**: a 572-byte stub hunk unpacks a
  696 KB code hunk in place, then applies a HUNK_RELOC32 table appended to the packed data.
  The unpacker reproduces this and checks both RNC CRCs.
* About 105 KB of 68020 code (~30,000 instructions, ~940 routines), all below `$2C000`;
  the rest is tables, text, graphics, samples and BSS.
* **`$0000–$06CC`: CD32 system layer**, the only part that uses the OS:
  * `exec`: memory, cache control, task priority, `cd.device` / `input.device` I/O
  * `lowlevel.library`: `ReadJoyPort` for both ports (`$0252`), timer and VBlank interrupts,
    `SetJoyPortAttrsA`
  * `dos.library`: one whole-file loader (`$02D4`, `Open` + `Read`)
  * `graphics.library`: only `OwnBlitter` / `DisownBlitter` / `WaitBlit`
  * jumps to the game at `$17A0`
* **Everything else hits the hardware directly**: the blitter (most register writes), the copper
  (`COP1LC`), Paula (4 channels: `AUDxLC/LEN/VOL`), `DMACON`/`INTENA`/`INTREQ`, and the CIAs.
  Display modes, bitplanes and palette are set through copper lists.
* Data files: 116 raw, 14 RNC-1 packed (`*.PIC`, `LEVSDAT.BIN`, `COUNTRY.BIN`, …),
  4 IFF ILBM (`*.ANI`); `SNGARC*.BIN` contain RNC-packed music/SFX banks; `*.CAS` are
  offset-indexed archives.

## Port architecture

```
 gen/*.c  recompiled game: one C function per 68k routine (1,083 routines, ~32,000 instructions)
    │ rd/wr to $DFFxxx/$BFxxxx            │ jsr -LVO(a6) into the fake library bases
    ▼                                     ▼
 src/chipset.c  blitter, copper,      src/os.c  exec, lowlevel, dos, graphics,
   AGA display, CIAs                     cd.device, input.device (native)
 src/paula.c    4-channel audio                 │
    └────────────── src/runtime.c: memory, dispatch, interrupts, 50 Hz frames ──┘
                                  │
               SDL2 platform layer: video, audio, controllers, files, chaos.ini
```

* **Memory**: 2 MB of emulated chip RAM; ACHAOS is unpacked and relocated to `$010000`
  exactly as the CD32 loader would place it, so every data structure is where the code expects.
* **CPU**: registers and flags live in `cpu`; routines push real 68k return addresses, so code
  that manipulates its own stack works unchanged. Handled idioms: computed jumps via
  `move.l #x,-(a7); rts`, stack resets back to an outer level, branch tables, offset tables,
  return trampolines.
* **Timing**: a 68EC020 cycle estimate per instruction; every 283,750 cycles (one PAL frame) the
  frame is rendered, input and events handled, and the game's 50 Hz timer and VBlank handlers
  are called, just as lowlevel.library did.
* **Display**: the copper runs line by line (horizontal waits respected) while the bitplanes are
  fetched with AGA fetch modes (1x/2x/4x), 1-8 planes, dual playfield, EHB, HAM and the AGA
  scroll bits. The blitter is exact (all minterms, shifts, masks, fill and line modes).
* **OS**: the CD32 system layer at `$0000-$06CC` runs as recompiled code; only the library calls
  underneath it are native. cd.device `CD_PLAYTRACK` streams `music/TrackNN.ogg` and reports
  completion, because the game waits for some tracks to finish.

### Regenerating the C code

```
python3 tools/unpack_achaos.py ../chaos1_cd32/ACHAOS build
python3 tools/disasm.py   build/ACHAOS.bin build/ACHAOS.relocs.txt build/achaos
python3 tools/m68k2c.py   build/ACHAOS.bin build/ACHAOS.relocs.txt build/achaos.pkl tools/symbols.txt gen
```

`disasm.py` finds code by following control flow, pointer tables and jump tables, then sweeps the
gaps for routines that are only reached through level data. If the game ever jumps somewhere
that wasn't translated, it stops with `dispatch to unknown address XXXXXX`: add that address
(minus `$10000`) to `tools/seeds.txt` and regenerate.

### Debugging options

`--trace` (file/CD/OS log; twice for register writes), `--ftrace N` (every routine entered in
frame N), `--regdump N` (display registers per line in frame N), `--shot-every N DIR`
(screenshot every N frames), `--press FRAME:PORT:HEXBITS:FRAMES` (scripted joypad input, e.g.
`--press 2000:1:400000:6` presses red on port 1), `--frames N`, `--test` (platform test screen).

## Building the native port

Needs CMake 3.16+, a C compiler and SDL2 (2.0.18 or newer).

**Windows (MSYS2 UCRT64)**
```
pacman -S mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-cmake mingw-w64-ucrt-x86_64-SDL2 make
cmake -S . -B build -G "MSYS Makefiles"
cmake --build build
```
Visual Studio also works: `cmake -S . -B build -DSDL2_DIR=<SDL2-VC>/cmake` and open the solution.

**Linux** (Ubuntu/Debian: `sudo apt install build-essential cmake libsdl2-dev`;
CachyOS/Arch/SteamOS: `sudo pacman -S base-devel cmake sdl2`)
```
cmake -S . -B build && cmake --build build -j
```

**macOS** (`brew install cmake sdl2`): same commands as Linux.

**Windows from Linux/WSL** (cross-compile):
```
cmake -S . -B build-win -DCMAKE_TOOLCHAIN_FILE=cmake/mingw-w64-x86_64.cmake \
      -DSDL2_DIR=<SDL2-devel-mingw>/x86_64-w64-mingw32/lib/cmake/SDL2
cmake --build build-win
```

### Running

`chaos` looks for the CD32 files (`ACHAOS` etc.) next to itself, up to three folders above, and
one folder further down (so `C:\Chaos Engine\chaos1_cd32` is found from `C:\Chaos Engine`), or
use `data_dir` in `chaos.ini`. CD music comes from `music/Track02.ogg … Track14.ogg`, inside
the data folder or next to it. `chaos.ini` is created next to the executable on first run.

The picture is cropped to the 320×200 area the game draws in (every screen except the full-height
"LOADING" picture), keeping the PAL pixel shape (about 1.71:1). `crop = 0` in `chaos.ini` shows the
whole 320×256 PAL screen; `aspect = 16:9` fills a widescreen exactly (the 320×200 picture is 1.71:1 with PAL pixels, so this
widens it by about 4%), `aspect = square` gives 1:1 pixels and `aspect = stretch` fills 4:3.

`tall_view = 1` (the default) makes the in-game playfield fill the whole 320×200 picture instead of
the top 176 lines, with the status bar drawn over the bottom 24 lines (`hud_opacity = 0..100` lets the
playfield show through it). The game's playfield buffers are moved and enlarged (a 208-line ring),
the tile redraw covers 13 rows instead of 11, and the camera centres the player 12 lines lower and
stops at the map's bottom edge. These changes are generated from `tools/tall_patches.txt` and only
take effect when `tall_view = 1`; `tall_view = 0` is the original CD32 picture.

`tall_view = 2` does the same at 320×240: the playfield shows 40 more lines (a 256-line ring, 16 tile
rows, the camera centring the player 20 lines lower still), the CD32 status bar or the DOS HUD's
bottom corners sit at the bottom of the taller picture, and screens that only fill 200 lines (menus,
the shop, the intro) are shown centred with 20 lines above and below. The playfield runs from PAL
line $38 to $127, past line 255, where the copper's 8-bit WAITs wrap round: the renderer reads the
playfield's ring-wrap WAITs as lines 256 and up (`cop_v9` in `src/chipset.c`), and on an NTSC
machine (`refresh = 60`, 263-line frames) it draws on past the end of the frame. Two values that
only mattered at this size are patched as well: the ring's "never wraps" marker ($10F6 = 255) and
the size of the buffer clear at $5E18 (which the 200-line view now also clears in full).

`hud = dos` (with `tall_view = 1` or `2`) replaces the CD32 status bar with the PC version's HUD: portraits,
scores, health and lives in the top corners, nodes and money at the top centre and the special
weapons in the bottom corners, exactly where the DOS game draws them. It uses the DOS game's own
graphics, read from its `CHAOS.DAT`: set `dos_data` to the DOS game's folder, or put `CHAOS.DAT` in a
`dos` folder next to `chaos.exe`. Details in `docs/dos-hud.md`.

`refresh = 60` makes the CD32 behave like an NTSC (60 Hz) machine: the game then updates at 30 fps
instead of 25, but everything moves 20% faster because the game moves things a fixed distance per
update (exactly as on NTSC Amigas). Music tempo is unaffected (it runs off the 50 Hz timer).

Keys: `F11` or `Alt+Enter` fullscreen, `Shift+Esc` quit. The CD32 Play button (Start) pauses.
`chaos --test` shows the platform test screen (both CD32 ports, CD track list).

Default controls (all changeable in `chaos.ini`):

| CD32 | Controller | Keyboard P1 | Keyboard P2 |
|---|---|---|---|
| D-pad | D-pad / left stick | arrows | W A S D |
| Red (fire) | A | Right Ctrl | Left Ctrl |
| Blue | B | Right Shift | Left Shift |
| Yellow / Green | X / Y | `/` / `.` | Q / E |
| Reverse / Forward | LB / RB | PgUp / PgDn | F / R |
| Play | Start | Enter | Tab |

The first controller connected is player 1 and the second is player 2 (`swap_players = 1` reverses this).

**Special powers.** The CD32 game cycles specials with its green and yellow buttons (routine
$1636E): green cycles player 1's special, yellow cycles player 2's (from player 1's pad when player
2 is the CPU partner). Swapping the two characters' specials, as in the Mega Drive version, is the
Select / Back button alone (`pad_swap = back`; keyboard: A): the CD32 game's green + yellow
combination is switched off in this port (specials_frame in src/twinstick.c). On a controller the
defaults are Square / X = green (`pad_green = x`) and Triangle / Y = yellow (`pad_yellow = y`).

**Twin stick** (`controls = modern`): in gameplay a controller's A B X Y aim and fire in eight
directions (Y up, A down, X left, B right, two together for a diagonal; the right stick aims too)
while the left stick or d-pad moves the character on its own. RB fires your special, Select swaps
specials with the CPU partner (in both control schemes), LB + up/down cycles your special and LB + left/right the CPU
partner's (the stick doesn't move you while LB is held). Menus keep the classic buttons, and the
keyboard keeps its keys. This follows Scott Chegg's twin stick mod (1.4) for the floppy version's
WHDLoad slave (src/twinstick.c says how): the character keeps its standing or firing pose for the
aim while its legs walk. The mod's file isn't needed: the Gentleman's and the Preacher's legs are cut
from the game's own walking frames while playing (`clean_legs`), the others use whole walking frames.

**Front-end speed** (`menu_fps = 25`, the default): the main menu, character select and shop release a
finished frame on every VBlank (handler $58FE), so on a fast machine they run at 50 fps where the CD32
couldn't keep up. With 25 each finished frame is held for a second VBlank, as the game itself does;
`menu_fps = 50` gives the old behaviour.

**16:9 widescreen** (`wide = 1`): the gameplay view is 426 x 240 with square pixels (it uses the
240-line view of `tall_view = 2`); the menus, shop and other screens stay 4:3 in the middle. The
playfield rows grow from 48 to 64 bytes (384 -> 512 pixels): the map is drawn 29 tile columns wide
(was 21), the display fetches the wider rows (chipset.c, 432 columns, 426 shown), and everything that
knew the old width changes with it (`@wide` lines in tools/tall_patches.txt): the scroll ring and
its fix-ups, the tile and sprite row size (the sprite routines read it from $ABC(a5), as they also
draw the 48-byte status bar), the 21-column dirty-tile masks (rebuilt for 29 columns by
src/wide.c), the sprite clip, the camera (centre 216, stop 27 columns from the map's right edge),
the area where enemies wake up and spawn, and the centred messages. The CD32 status bar stays 320
wide in the middle; the DOS HUD's corners move out to the screen corners.

**50 fps gameplay** (`smooth = 1`, the default): adapted from the fan-made 50 fps patch for the AGA
floppy version (applied to its Disk.1; code appended to the main file at $86F10, toggled there with
F9). The game logic still runs at 25 Hz; between two updates an extra frame is drawn with the camera
and every active character, enemy and object halfway between where they were and where they are now,
and each frame is shown for one VBlank instead of two. Anything that moved more than 32 pixels (a
teleport, a new level) is drawn where it is. In this port it runs from the main loop at $1D90
(src/interp50.c); the AGA addresses map one to one onto the CD32 ones. One small addition: an object
that has just appeared in a reused slot isn't blended with the one that was there before.
`smooth = 0` gives the original 25 fps.

**60 Hz** (`refresh = 60`): the game keeps its PAL speed of 25 updates a second. In gameplay an
update lasts 12/5 VBlanks, so updates get 2 or 3 VBlanks in the pattern 2,2,3,2,3; with
`smooth = 1` every VBlank shows a frame drawn where things are at that moment (5/12 of an update
apart: 60 fps), with `smooth = 0` each update is simply held for 2 or 3 VBlanks. Everything else
the game times by VBlanks keeps 50 a second: outside gameplay one VBlank in six is left out, and in
gameplay the VBlank handler's counters (fire-button delays, the play clock, screen flashes, fades)
are put back on one VBlank in six (os_frame in src/os.c). Before this, 60 Hz meant the NTSC speed:
30 updates a second, 20% faster.

Command line: `--data DIR`, `--ini FILE`, `--track N` (start a CD track), `--frames N` (quit after N
ticks), `--shot FILE.bmp` (save the last frame, for comparing against WinUAE).

`chaos_selftest <data dir> [build/ACHAOS.bin]` checks the platform layer against the real files:
RNC unpacking of every packed file and embedded block, the C unpack of ACHAOS against the Python
one, decoding of every CD track, CD-audio looping, INI round trip and the joyport bit layout.

## Native port source

| File | Replaces / does |
|---|---|
| `src/main.c` | entry point, fixed 50 Hz tick (the original's 20 ms timer interrupt), event loop |
| `src/input.c` | `cd32_read_joyports`: SDL controllers + keyboard → lowlevel `ReadJoyPort` words, hot-plug |
| `src/files.c` | `cd32_load_file`: `cd0:NAME` → case-insensitive file in the data folder |
| `src/rnc.c` | RNC ProPack-1 decoder (bit-exact with the game's decruncher, CRC-checked) |
| `src/cdaudio.c` | `cd32_play_cd_track` / `cd32_poll`: streams `TrackNN.ogg`, loops, resamples |
| `src/audio.c` | SDL audio device and mixer (CD audio + Paula hook) with volume settings |
| `src/video.c` | 320×256 framebuffer → window/fullscreen, 4:3 or square pixels, whole-number scaling |
| `src/config.c` | `chaos.ini` |
| `src/runtime.c` | emulated memory, ACHAOS loading/relocation, dispatch, interrupts, frame pacing |
| `src/m68k.h` | CPU state, flags, shifts, memory access used by the generated code |
| `src/os.c` | exec/lowlevel/dos/graphics/cd.device/input.device calls of the CD32 layer |
| `src/chipset.c` | custom registers, blitter, copper, AGA bitplane display, CIAs |
| `src/paula.c` | Paula: 4 DMA sound channels mixed into the SDL stream |
| `src/game_stub.c` | the `--test` platform test screen |
| `src/cd32.h` | joyport bit definitions, PAL timing, framebuffer size |

## Known gaps / next steps

1. Play through all four worlds (the attract demo and World 1 are tested) and add any routines
   reported as `dispatch to unknown address` to `tools/seeds.txt`.
2. Hardware sprites are not drawn yet (the game only clears them at start-up so far; check the
   shops and password screen).
3. The keyboard handler (level 2 interrupt) isn't emulated: on a CD32 that only matters for Esc.
4. Compare frames and timing against WinUAE; tune the cycle estimate if gameplay speed differs.
5. Optional: Paula low-pass filter (CIA LED bit), stereo separation setting, save passwords/scores.

## Extracting the OCS/ECS (floppy) version

`tools/extract_chaos.py OUTDIR disk1.ipf disk2.ipf` reads the original Amiga floppies (IPF or ADF).
The disks use normal AmigaDOS sectors but no AmigaDOS directory: the game's loader keeps its own
file table at sector 22 (`chaos1`/`chaos2`, then start/length pairs and names). Files are RNC
ProPack method 1 or 2; the tool unpacks them (CRC-checked) and keeps the packed originals and
decoded ADF images in `OUTDIR/packed`. `ipf2mfm.py`, `mfm2adf.py` and `rnc.py` are the pieces.

## Sound channels: `[audio] channels`

The game's music driver (Andi Smithers' Millennium driver, $2ADB8) plays music and sound effects on
the same four Paula voices: a voice playing an effect skips its music notes until the effect ends,
so effects cut music parts out. With `channels = 8` (the default) the emulated Paula has eight
channels and effects get their own (`src/sound8.c`): effects start in, and play from, a second set
of voice records, with their writes to AUDx and to DMACON's audio bits redirected to channels 4-7,
while the four real voices play only music, every frame. `channels = 4` is the original sharing.

## CD32 or floppy version: `[video] graphics`

`graphics = cd32` (default) is the CD32 game with its CD audio tracks. `graphics = ocs` is the
original Amiga floppy version throughout: its graphics (below) and its music, with no CD audio at
all (every CD track request is silent; the floppy version has none). The Amiga music: the intro and first menu play the floppy intro tune `title.mod` (from a `chaos_ocs`
folder next to the game, or `ocs_data`; the intro itself plays it with the game's own ProTracker
player, the first menu with a built-in one, `src/modplay.c`);
the select-game screen plays the floppy title theme and the shop (hire/equipment screen) the
Amiga shop tune, both with the game's own music driver (songs 4 and $E, as the floppy version
does), patched in at $105EE/$105F6 and $DC48/$DC56 (`tools/tall_patches.txt`).

The graphics: `graphics = ocs` uses the floppy version's sprites, level graphics and palettes
(`src/ocsgfx.c`, files from `chaos_ocs`): sprite files are converted to the CD32 layout as they
load, and during gameplay all sprite colour sets are drawn with the floppy's shared 16-colour
world palette. Palettes: worlds 1-4, read from screenshots of the floppy version.

The front end follows the floppy version too (`src/ocsmenu.c`, patches in `tools/tall_patches.txt`):

- **Intro**: the CD32 game still holds the floppy intro (entry $A2DA, a script at $A77A timed to
  `title.mod` by frame cues, ProTracker player $62EC). It runs in place of the CD32 intro ($7AD4),
  with the floppy's `sngarc2.bin` (its logo cards and intro pictures) and `title.mod` from
  `chaos_ocs`; the floppy palettes for it are unchanged in the CD32 game. It loops until fire.
- **Players menu**: the floppy screen (gears background, "SELECT PLAYERS", two options) in place of
  the CD32 one over the group picture (sub_00F88A); it calls the game's own routines like "select
  game" does, with the floppy's text records, and keeps the CD32 behaviour (the logo then a demo
  after about 40 seconds). The gears screens use the floppy's palette ($0B).
- **Title logo**: `sngarc.bin` member 28 from `chaos_ocs/sngarc/28.bin`.
- **Character select, shop, dead-character screen**: the floppy backgrounds (`sngarc/27`,
  `am_equip.bin`, `am_dead.bin`), icon bank (`sngarc/06`) and palette ($13, which the CD32 had
  recoloured into $13/$2B/$2D). The floppy bank is laid out differently, so the CD32 item tables
  get the floppy offsets (paired table by table with the floppy executable's) and so do the offsets
  written in code; and items the CD32 draws as 4 bitplanes plus a colour set ($7F6/$7F8) are drawn
  from the floppy's 5-bitplane frames with the 5-plane blit setup of the same width.
- In play: the per-world graphics `sngarc/23`-`26` come from the floppy too.

Findings on using the floppy graphics: `docs/ocs-graphics.md`.
