# The Chaos Engine 2 (Amiga AGA) - native port

A native C + SDL2 port of the Amiga AGA version of *The Chaos Engine 2* (The Bitmap Brothers, 1996), made the
same way as the Chaos Engine 1 port in `..\recomp`: the game's own 68020 code is statically recompiled to C
and runs on an emulated AGA chipset. Targets: Windows, Linux (incl. Steam Deck) and macOS.

`chaos2.exe` and `chaos2.ini` live in `C:\Chaos Engine`; the game files are read from `chaos2_aga` (A1200 version) and
`chaos2_ocs` (A500 version, optional) beside them.

## How it works

* `seven.bin` is the game: a ProPack-crunched 216,820-byte 68020 program (about 141 KB of code, 42,800
  instructions, 1,225 routines). `tools/m68k2c.py` turns it into `gen/*.c`.
* It is started the way its own hard-disk loader starts it (a "SCHD" block with the memory to use and a disk
  read routine). `src/host.c` rebuilds the three floppies in memory from the extracted files and serves the
  reads; the game leaves its interrupt handlers in the block.
* **Level code:** every level loads the behaviour of its enemies and of the computer player as compiled 68k
  object code (`lNNN_int.int`), linked at run time. That code can't be translated in advance, so
  `src/interp68k.c`, a small 68020 interpreter, runs it. It also runs any routine of the main program the
  recompiler didn't find, and prints its address so it can be added to `tools/seeds.txt`.
* **Display:** as in the CE1 port, plus hardware sprites (64 pixels wide, own colour banks, visible in the
  border): the status panels and the radar are sprites. The split screen is 267 lines high; menus are 200
  lines and shown centred.
* **Sound:** the same Andi Smithers driver as in CE1 at other addresses, so `channels = 8` works the same way.

Two things are changed on purpose (`tools/patches.txt`, `host_original_disk` in `src/host.c`):

1. The start-up check for the original floppy's special track is answered by the port; there is no floppy drive.
2. After start-up the game is told it runs from floppy. Its hard-disk mode has a bug: the loader for the level
   behaviour ($1EA72) loses its object list, and the computer player and all enemies stand still.

## The A500 version (`[game] game_mode = a500`, or GAME MODE in the options)

This is the A500 program itself with its own graphics, maps, music and sounds, not the A1200 one with other pictures.
Both `seven.bin` are recompiled (`gen/`, `gen_ocs/`) and either can be started; changing GAME MODE starts the other one
in the same window (`platform_restart()`).

* The two programs come from the same source. `tools/align.py` lines them up instruction by instruction (41,396 of
  42,637 match), so everything in `src/` and `tools/patches.txt` is written for the A1200 program and translated:
  `I(address)` and `V(variable)` in `src/program.h`, the hooks in `tools/m68k2c.py`. After adding an `I(0x...)` run
  `tools/addrmap.py`; addresses it can't find go into `tools/addrs_ocs.txt`.
* `src/scene.c` knows the differences in the display: 16 colours, scores and messages in a strip between the views, small
  rooms at another place. `src/menu.c`: menu pictures of 5 bitplanes instead of 8.
* Saved games work in both versions: the characters' records and tables are the same.

## Smooth motion and the wide view (`src/scene.c`)

`[video] smooth = 1` and `wide = 1` redraw the levels' playfields natively; the game itself runs as always
(50 emulated frames and 25 updates a second) and its memory is never touched, so play is identical with
either setting on or off.

* At each update, when the game is about to draw (`$208C`, see `tools/patches.txt`), `scene_capture()` notes
  the camera, the tiles around it and every object's picture and position, in the game's drawing order.
* `scene_compose(t)` draws the picture for any moment `t`: the last-but-one update, with camera and objects on
  their way to the last one. That adds no delay: the original shows an update only at the next one, because
  it draws into a hidden buffer first. Jumps of more than 40 pixels aren't blended.
* `main.c` presents these at the screen's rate (vsync, else a timer). 60 Hz gives 60 pictures a second,
  faster screens more.
* `lines = 240` (the default): 426 x 240 square pixels, 6 x on a 1440p screen, also with the views one above the other
  (`stacked()`): two views of 114 lines (the original has 128), the scores between them, the radar at the right edge because
  the panels need the whole left side. The views follow the players as the game's own camera does. `lines = 268` is the
  original's height; the next line and the comparison with the emulated picture are for that.
* Wide: 446 x 268 Amiga pixels (476 with `aspect = square`). The view stays inside the room or map; a room
  narrower than the view gets black sides, as small rooms do in the original. The panel and radar sit at the
  left edge. Menus and score screens stay 4:3 in the middle. The game's own idea of what is "on screen" (which
  sounds play, what the screen-wide specials hit) is still the original 320 pixels.
* `split = vertical`: the two views side by side. The picture is 426 x 240 with square pixels (6 x on a 1440p screen),
  each view 212 x 240 with a 2-pixel line between, centred on its player and kept inside the room (`place()`). Player
  1's panel is on the left, player 2's on the right with its two columns swapped, radar and scores bottom middle
  (`side_panels()`), messages above their player. Boss levels have one 426 x 240 view. `wide` and `aspect` have no
  effect. The game's rules still use the original 320 x 128 views.
* Colours and the panel's sprites come from the emulated display, so fades and flashes are the original's.
* `CHAOS_SCENECHECK=1` compares the redraw at 320 pixels with the emulated picture on every frame. Differences
  left: a few pixels of objects cut off by the left or right edge, where the original clips roughly.
  `CHAOS_SUBDUMP=FROM:TO` with `--shot-every 0 DIR` saves the 60 Hz pictures.

## Controls

| | Controller | Keyboard P1 | Keyboard P2 |
|---|---|---|---|
| Move | d-pad / left stick | arrows | W A S D |
| Fire | A | Right Ctrl | Left Ctrl |
| Use special (Amiga: Alt, or stand still and hold fire) | B / RB | Right Shift | Left Shift |
| Next special (Amiga: Shift) | X / LB | / | Tab |
| Pause menu | Start | P or Esc | P or Esc |

Passwords can be typed. `F11` or `Alt+Enter`: fullscreen; `Shift+Esc`: leave the program.

## Twin stick (`src/twinstick.c`)

`[input] controls = modern`: in the levels A B X Y (Y up, A down, X left, B right, two for a diagonal) or the right stick
aim and fire, the left stick or d-pad moves. RB uses the selected special, LB selects the next, RT is a plain shot where
the character faces; the `twin_*` lines change the buttons. Menus, GET READY and the prompts keep the classic buttons, and
the keyboard and the computer player are as before. The shots themselves (cooldown, ammunition, damage, punches at close
range, levers) are the game's own; what is new is that the character can walk, at 3/4 speed, while aiming and firing. The
source says how it is done.

## Main menu (`src/menu.c`)

ONE PLAYER & CPU, TWO PLAYER, OPTIONS and QUIT, drawn over the game's own menu ($D696). CHEATS appears below them after
up, up, down, down, left, right, left, right (as in the Chaos Engine 1 port) and stays until the program is closed.

* The first two open a page with START NEW GAME (asks first if a saved game would be replaced), LOAD SAVED GAME, ENTER
  PASSWORD (the original's; Esc, Back or B leaves it) and BACK.
* OPTIONS: the settings of `chaos2.ini`, written there when the page is left. Everything works without a restart; GAME
  MODE starts the other version, from its menu. With SPLIT SCREEN VIEW = VERTICAL the picture is always wide.
* REDEFINE CONTROLS: the controller's buttons of the layout in use. A button that another row has changes places.
* CHEATS: the world (1-4) and level (1-5, 5 = the boss) a new game starts on, and infinite lives, health and
  ammunition for player 1 and player 2 (also the computer player). They last until the program is closed. Two-player
  games play a random list of levels, world by world: they start at the chosen world, with the chosen level first, and
  a boss there is player 1's alone.

## Pause menu (`src/menu.c`, `pause_menu()`)

CONTINUE, OPTIONS, RETRY and QUIT over the darkened level, in place of the game's PAUSED and its R RETRY / Q QUIT prompt.
RETRY starts the level again and costs a life, as in the original; like there it isn't offered with two players. The options
are those of the main menu except GAME MODE; the picture changes behind them. Music and sound are held, except on the
options pages so that the volumes can be heard.

## Saved games (`src/savegame.c`)

`chaos2_1p.dat` and `chaos2_2p.dat`, next to `chaos2.ini`: written after each completed level, when the next one is about
to start. They hold the level, both players' characters with health, speed, lives, experience and score, the score for
the next extra life, the two-player list of levels and the last password. Loading starts that level again. To check it,
`CHAOS_STARTDUMP=prefix` writes the memory as each level begins: a loaded game's players and records are the same bytes
as the original run's.

## Regenerating the C code (needs Python 3 and `pip install capstone`)

```
sh tools/gen.sh          # both programs; "sh tools/gen.sh quick" after changing tools/patches.txt only
```

## Building

Windows (MSYS2 UCRT64): `pacman -S mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-cmake mingw-w64-ucrt-x86_64-SDL2 make`, then
`cmake -S . -B build-out -G "MSYS Makefiles" && cmake --build build-out`.
Linux / macOS (SDL2 and cmake installed): `cmake -S . -B build-out && cmake --build build-out -j`.
Windows from Linux: add `-DCMAKE_TOOLCHAIN_FILE=cmake/mingw-w64-x86_64.cmake -DSDL2_DIR=<SDL2-mingw>/x86_64-w64-mingw32/lib/cmake/SDL2`.

## Testing

`--interpret` runs the whole game through the interpreter, which decodes the instructions independently of the
recompiler, without the hooks of `tools/patches.txt`. With `channels = 4`, and the recompiled code made with only the
`0188BC` line of `patches.txt`, both ways must leave identical memory (`CHAOS_MEMDUMP=file` with `--frames N`).
Other options: `--fast` (no pacing), `--frames N`, `--shot FILE.bmp`, `--shot-every N DIR`, `--trace`,
`--press FRAME:PORT:BITS:FRAMES` (1 right, 2 left, 4 down, 8 up, 10 fire, 20 special, 40 next, 80 pause, 100 menu;
port 1 = player 1), `--key FRAME:AMIGACODE`, `--tap N`, `--monkey SEED:FRAME`, `--win-after N`,
`--poke FRAME:+ADDR:BYTE`, `--ftrace FRAME+COUNT`, `--regdump FRAME`.

## Not done

* No play-through by hand yet: all 20 levels were run with random input and the campaign with levels skipped.
* The Amiga's audio filter and the border blank details of the copper are not emulated.
