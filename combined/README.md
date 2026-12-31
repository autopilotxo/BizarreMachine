# The Chaos Engine 1 & 2 in one program

`ChaosEngine.exe` holds both ports and starts with a game selection: left / right moves the light, fire chooses, Esc
closes the program. CHANGE GAME in either main menu comes back to it. It uses the folders the separate programs use
(`chaos1_cd32`, `chaos_ocs`, `music`, `chaos2_aga`, `chaos2_ocs`) and the same saved games.

* `src/shell.c`: the window, `ChaosEngine.ini`, the selection, and entering and leaving a game.
* `src/combined.h` goes in front of every source file of the games: their window, exit and memory calls go to the shell.
* The games' own code is in `../recomp` and `../recomp2`; what differs in this build is under `#ifdef COMBINED`. The
  separate `chaos.exe` and `chaos2.exe` can still be built from the same files with CMake.
* `art/game_select.png` is the picture (320 x 200). After changing it run `tools/art.py` (Python with Pillow).
  The light is the one of the first game's EXIT button (`lamp` in `shell.c`).

## The release: setup, and compiling on the first start

`tools/release.sh windows | linux | mac-arm | mac-intel | all` makes `release/BizarreMachine-v100-SYSTEM_PROCESSOR`, which has no game
code or data in it (`tools/check_release.py` makes sure). Its parts:

* `ChaosEngineSetup` (`setup/`): takes the game files out of the player's own images. `extract.c` reads IPF and ADF floppies,
  BIN/CUE and ISO discs and the DOS version's CHAOS.DAT, unpacks them, and writes the CD music as 256 kbps Ogg Vorbis.
  Tests: `ChaosEngineSetup --go FILES...` does everything at once, `--find FOLDER` searches, `--shot FILE` saves the window.
* `ChaosEngine`: the same shell, compiled with `GAME_LIBS`. The games are libraries, `build/ce1` and `build/ce2`. At the first
  start (or when the program file or `VERSION` in `src/build.c` changes) `translate/translate.c` turns ACHAOS or SEVEN into C,
  the same as `recomp/tools/m68k2c.py` does, and the bundled Zig compiles it with the port's code in `engine/`.
* `translate/maps/*.map`: what is known about each program (addresses only), made by `tools/makemaps.py` from the analysis
  files. Run it, and raise `VERSION`, after changing what is translated or hooked.
* Everything but one game is optional: `shell_has()` says what is there, and the menus dim and skip the rest.

Wine 9 can't run the bundled compiler (its NtLockFile doesn't know all parameters), so test the first start on Windows itself.

## Building (the games inside the program, for development)

* `tools/build.sh linux`
* `SDL2_MINGW=... tools/build.sh windows` (on Linux or WSL with mingw-w64)
* `SDL2_FRAMEWORK=... tools/build.sh mac` (on a Mac with Xcode's command line tools; or on Linux, see the script). Makes
  `out-mac/ChaosEngine.app` for Apple silicon and Intel, macOS 11 or later, with SDL2 inside, and a zip of it.

The games share hundreds of names, so each is linked into one object in which only its `main` and the marks around its
variables stay visible. On Windows it must be compiled with `-mcmodel=small`: otherwise the compiler makes `.refptr`
stubs that the linker merges by name between the games (the script checks).

When a game is entered again its variables are first put back to their state at the program's start (marks
`ceN_data_a` .. `ceN_bss_z`), and all its memory is freed when it is left. Leaving uses `__builtin_longjmp`, since Windows'
own `longjmp` gets stuck unwinding these objects.

On a Mac a game can't be joined into one object like that. There every name both could use gets a prefix
(`src/names_1.h` and `names_2.h`, written by the Linux build: run that after adding functions), and each game's variables
have sections of their own (`tools/apart.h`).

## On a Mac

Put `ChaosEngine.app` in one folder with `chaos1_cd32`, `chaos_ocs`, `chaos2_aga`, `chaos2_ocs`, `music` and
`STATUS.GFX`; settings and saved games go there too. (`Library/Application Support/Chaos Engine` in the home folder works as
well.) Keyboard: fire is right Option (player 2: left Option), and Cmd + Enter switches fullscreen, because MacBooks have no
right Ctrl and macOS uses Ctrl + arrows. The app isn't notarized by Apple: if macOS refuses it, allow it under System
Settings > Privacy & Security, or run `xattr -cr ChaosEngine.app`.

## Settings

`[video]` and `[audio]` in `ChaosEngine.ini` are for both games (fullscreen, resolution, scaling, filter, frame rate,
volumes); `[chaos engine 1]` and `[chaos engine 2]` have the rest. Only what the options screens can change is there (the list is
`editable()` in `shell.c`); other lines are dropped, and those values are the defaults in each game's `config.c`. In
the first game GAME MODE, HUD and WIDESCREEN restart it when the options are left, straight to its menu. The first start copies them from `chaos2.ini` and
`chaos.ini`; these are not changed.

## Tests

`--select KEYS` plays the selection by itself (L R F(ire) Q, `.` = wait, a tenth of a second each), `--selshots DIR` saves its
pictures. `--ce1 ARGS` / `--ce2 ARGS` start a game directly; with `--select` the arguments are for that game when it is
chosen, and a second `--ce1 ARGS` for the time after. Checked with `CHAOS_MEMDUMP`: a game played after changing back
and forth four times ends with the same memory and picture as one started first.
