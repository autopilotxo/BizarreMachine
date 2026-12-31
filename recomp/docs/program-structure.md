# ACHAOS program structure (first pass)

Addresses are offsets into the unpacked image (`build/ACHAOS.bin`). Names live in
`tools/symbols.txt` and appear in `build/achaos.s`; names ending in `?` are educated guesses.

## Two layers

| Range | What | Port strategy |
|---|---|---|
| `$0000–$06CC` | **CD32 system layer**: the only code that calls the OS | replaced by `src/` platform layer |
| `$06CC–$17A0` | layer variables, library names, IORequests | – |
| `$17A0–$2C000` | **game**: talks to the custom chips directly | translated to C, running on the emulated chipset |
| `$2BF4A` | `globals`: every game variable is `offset(a5)` from here | one C struct / byte array |

## Start-up

```
cd32_start ($0000)
  OpenLibrary graphics, lowlevel, dos      ; bases at $6CC/$6D4/$6D0
  CacheControl(0, 9)                        ; caches off
  AvailMem/AllocMem chip RAM                ; 4 MB or largest block
  lowlevel AddTimerInt(cd32_timer_trampoline) + StartTimerInt(20000 us, continuous)  -> 50 Hz
  lowlevel AddVBlankInt(cd32_vblank_trampoline)
  OpenDevice cd.device, input.device; SetTaskPri 31; OwnBlitter
  jmp game_entry ($17A0)
game_init ($17D6)
  clear BSS; PAL/NTSC test (counts VPOSR); copy region tables; globals at A5 = $2BF4A
  allocate screen buffers ($A72/$70A/$A7E(a5), 40000 bytes = 320x250x4 bitplanes each)
  load resources (load_resource, $17AFE) -> title / front end (sub_012992)
```

## Frame structure

```
50 Hz lowlevel timer -> cd32_timer_trampoline -> (cd32_timer_handler) = timer_int_50hz ($11D10)
    frame counter $83E(a5)++ ; timer_tick_sound? ($5B0A)
VBlank -> cd32_vblank_trampoline -> (cd32_vblank_handler) = one of:
    vbl_ingame? $5A62, $5648, $56BC, $589E, $58FE, $59EE   (set_vbl_* routines swap these per screen)
    the in-game handler calls read_input ($11F1C) -> cd32_read_joyports ($0252)

new_game ($1994) -> level_start ($19C6) -> main_loop ($1B68)
main_loop:
    cd32_poll                     ; restart the CD track when it ends
    mode = $C8A(a5)               ; 0 normal, 2 and 3 = special modes (TBD)
    key $1B (Esc) -> quit_to_title ($20CE)
    ... game update + draw (blitter) ...
    bra main_loop      ($207E)
level complete -> level_start ; game over / quit -> title_restart ($1988)
```

## Input path (two players)

`cd32_read_joyports` ($0252) reads `ReadJoyPort(1)` into d0 and `ReadJoyPort(0)` into d1.
Each result's direction nibble goes through `cd32_dir_table` ($02C4) and the red button becomes bit 7.
The raw words are kept at `$730` (port 1) and `$72C` (port 0).
`read_input` stores them as `$74(a5)` (player 1, port 1) and `$75(a5)` (player 2, port 0),
the other buttons as `$824/$823(a5)`, and fire edges as bits 0/1 of `$711(a5)`.
So the native port only has to return the same two 32-bit words: `input_read_port()` in `src/input.c`.

## Files and audio

* All file I/O goes through `cd32_load_file` ($02D4): `Open("cd0:NAME")` and one `Read` of the whole file.
  `load_file_cd0` ($17E20) builds the path and retries on cd1:..cd3:. `load_resource` ($17AFE) maps
  resource IDs (`class<<8 | index`, 53 call sites) to file names.
* RNC-packed files are unpacked by the game's own 68k code after loading, so the native loader
  returns raw files, as the original does. `files_load_unpacked()` exists for tools.
* CD music: `cd32_play_cd_track(d0)` ($03BA), where d0 is the CD track number (2–14, 0 = stop), and
  `cd32_poll` restarts a finished track, so tracks loop. In the port this is `cdaudio_play()` with
  `music/TrackNN.ogg`.
* Sound effects and in-game music: 4 Paula channels driven directly (`AUDxLC/LEN/PER/VOL`);
  `audio_silence` ($4BF8). This goes through the chipset layer's Paula mixer (`audio_set_paula_source`).
