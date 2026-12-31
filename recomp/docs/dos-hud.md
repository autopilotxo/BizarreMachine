# DOS-style HUD (`hud = dos`)

The PC (DOS) version of The Chaos Engine (1993) dropped the Amiga status bar and drew small
pieces over the 320x200 playfield instead, like the Mega Drive version. With `tall_view = 1`
and `hud = dos` the port draws that HUD, using the DOS game's own graphics, read from the
player's copy of `CHAOS.DAT` (`dos_data` in `chaos.ini`, or a `dos` folder next to the game).
Nothing from the DOS game is included with the port.

## DOS data

* `CHAOS.DAT`: u32 directory size, then `{ u8 len; char name[len]; u32 offset; u32 size }`.
* Each file is LZHUF-packed (Okumura/Yoshizaki 1988: 4 KB window filled with spaces, 60-byte
  lookahead, adaptive Huffman over 314 symbols), preceded by its unpacked size (u32 LE).
  Decoder: `src/lzhuf.c` (the game's own is at 472C:0000 of the unpacked EXE).
* `CHAOS.EXE` is PKLITE-compressed; running its stub in an x86 emulator until it jumps to
  1000:0000 gives the unpacked program (DS = 4A55).
* `STATUS.GFX` (15,488 bytes): an 8-bit chunky sheet, 320 pixels wide. The HUD's palette
  (colours 32..79, 6-bit VGA) is at offset 0x39E0 (144 bytes); all pieces use only those.

## Pieces (sheet x,y w x h) and where the DOS game puts them

| Piece | Sheet | Screen (P1 / P2) |
|---|---|---|
| Portrait (character n = 1..6: Brigand, Mercenary, Gentleman, Navvie, Thug, Preacher) | (n-1)*16,3 16x25 | 8,4 / 243,4 |
| Skull (no player / out) | 230,2 16x25 | as portrait |
| Small digits 0-9 | 140+8d,2 8x8 | score 34,4 / 269,4 (5 digits); lives 9,29 / 244,29 |
| Health bar: frame, red, yellow rows | 251,2 / 251,10 / 251,18 42x8 | 32,20 / 267,20 (44x8) |
| Orange half segment | 223,2 4x8 | |
| Special box | 96,2 32x32 | 8,170 / 280,170 (32x28) |
| Special icons (id 1..) | (id-1)*16,31 16x15 | box + 3,7 |
| Charge segment | 226,43 16x3 | box + 19, 22-4k |
| Pawn + big digits (nodes) | 128,18 8x13; 140+8d,10 8x16 | 146,4 (digits at +9, +18) |
| Coin + small digits (money) | 128,10 8x8 | 137,28 (digits at +8..) |

Health bar width comes from a 101-entry table (DOS 2107:1A18): bits 2.. are the lit width in
pixels, bit 1 adds the orange half segment. Each piece is built in a scratch buffer and copied
to the screen with colour 0 transparent (routines at 2107:1848-20D4).

## CD32 values used (A5-relative; A5 is captured by a patch at $1DD4E)

| Value | Where |
|---|---|
| Player records | P1 `$48E0`, P2 `$4957` (0x77 bytes); `+$40` bit 0 picks the slot record |
| Slot records | `$115E` / `$1186`: `+$04` second bar value, `+$18` special weapon id |
| Character | `$E0E` / `$E10` (1..6, 0/7 = none) |
| Score | long `$48` / `$4C` (bit 31 = redraw flag) |
| Lives | word `$50` / `$52` (bit 15 = redraw flag); shown as value-1 |
| Health | player `+$48` (byte, 0..100) |
| Special charges | player `+$58` |
| Special overrides | `$D6E` >= 0 shows 9, `$D80` >= 0 shows 8 (as the CD32 bar) |
| Nodes | `$AEC`, or `$DF8` / `$120F`+90 depending on `$DEE` bits 4 and 2 |
| Money | low word of `$E0A` |
| Centre hidden | `$E7A` != 0 |
