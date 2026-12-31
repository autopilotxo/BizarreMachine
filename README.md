# BizarreMachine

The Chaos Engine 1 & 2 (Amiga) as native games for Windows, Linux (Steam Deck too) and macOS, in one program.

**There are no game files here or in the downloads.** The setup program takes them from your own copies, and the first
time you play, each game is translated and compiled for your computer.

## Playing

1. Download the package for your system from Releases and unpack the whole folder.
2. Open **ChaosEngineSetup**, choose your files and press **Set up**.
3. Press **Play**. The first start of each game takes a minute or two.

| | Needed | Optional |
|---|---|---|
| The Chaos Engine | CD32 disc image (BIN/CUE with the music, or ISO) | the 2 OCS/ECS floppies, CHAOS.DAT from the DOS version for the DOS HUD. |
| The Chaos Engine 2 | the 3 AGA floppies | the 3 OCS/ECS floppies |

Floppies can be IPF or ADF. Either game works without the other.

New Features:
- 60fps mode interpolated from the original games 25fps.
- Widescreen Mode
- 240 pixel tall view similar to Megadrive and SNES (224) rather than the default 198 roughly pixel view from Amiga.
- DOS HUD support (see screenshots)
- Twin stick style shooting rather than the press fire to shoot in direction
- Saved games to replace passwords
- Switch between OCS/ECS (A500/A600) mode and CD32 mode on the fly depending on your preference. (OCS and AGA available for Chaos Engine 2)
- Vertical and horizontal split screen mode (Chaos Engine 2 only)
- Extended audio driver for 8 channels instead of the default 4 on the Amiga.
- Extended control remapping to make use of modern gamepads rather than just Directions & 1 Button

**Computer:** any 64-bit PC (no AVX or other newer instructions are used) with Windows 10 or later or Linux with glibc 2.28
or later, or a Mac with macOS 11.7 or later. More notes for each system are in the README.txt of the download.

## Building the packages

This makes the four packages under Releases. You don't need it to play. It runs on Linux, or on Windows inside
[WSL](https://learn.microsoft.com/windows/wsl/install) with Ubuntu 24.04; the Windows and Mac packages are made there too.

1. Install the tools:

   ```
   sudo apt update
   sudo apt install git curl zip unzip xz-utils p7zip-full python3 python3-venv binutils gcc-mingw-w64-x86-64 lld llvm
   ```

2. Get the source and the rest of what it needs (SDL2, the Zig compiler for each system, a signing tool for the Mac apps):

   ```
   git clone https://github.com/autopilotxo/BizarreMachine
   cd BizarreMachine/combined
   tools/get_tools.sh
   ```

3. Make the packages, all of them or just one:

   ```
   tools/release.sh all
   tools/release.sh windows        # or linux, mac-arm, mac-intel
   ```

They appear in `combined/release`:

| | |
|---|---|
| `BizarreMachine-v100-Windows_x64.zip` | Windows |
| `BizarreMachine-v100-Linux_x64.tar.xz` | Linux, Steam Deck |
| `BizarreMachine-v100-macOS-AppleSilicon_arm64.zip` | Apple Silicon Macs |
| `BizarreMachine-v100-macOS-Intel_x64.zip` | Intel Macs |

The build stops if a package has translated game code in it, or needs a newer processor than the first 64-bit ones. To have
it look for game data as well, put the folders that setup makes (`chaos1_cd32`, `chaos_ocs`, `chaos2_aga`, `chaos2_ocs`) in
the main folder; git ignores them. Always do this before publishing a package.

For a new version, change `TAG` and `V` in `tools/release.sh`. If the games themselves changed, also raise `VERSION` in
`src/build.c`, so that players' copies are compiled again.

## The source

* `combined/`: the program itself, the setup program, the translator, and `tools/release.sh`, which makes the packages.
  [combined/README.md](combined/README.md) explains how it works.
* `recomp/`: the first game's port ([README](recomp/README.md)), `recomp2/`: the second one's ([README](recomp2/README.md)).

The translated C code of the games isn't here because it is made from their programs. `.gitignore` keeps it and game files out;
`combined/tools/check_release.py` checks the packages.

## Licence and thanks

The port's own code is under the MIT licence (`LICENSE`). Libraries in `third_party` have their own. *The Chaos Engine* and its
artwork belong to their owners; this project isn't connected with them.

Thanks to Scott Chegg, whose twin stick mod for the floppy version gave the idea for the controls, and to the WHDLoad authors.
