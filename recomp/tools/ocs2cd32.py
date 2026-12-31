#!/usr/bin/env python3
"""Convert The Chaos Engine OCS (floppy) sprite files to the CD32 file layout.

CD32 sprite files of types 4 (32x32 frames) and 8 (32x48) hold 4-bit chunky pixels, two per
byte; the CD32 game turns them into planar frames after loading (routine $2A3E). The floppy
files hold those frames already planar: per line, left 16 pixels (4 plane words) then right
16 pixels (4 plane words). Other types are stored the same way on both versions."""
import numpy as np

LINES = {4: 32, 8: 48}

def ocs_to_cd32(data, typ):
    if typ not in LINES: return bytes(data)
    d = np.frombuffer(bytes(data), np.uint8)
    lines = len(d) // 16
    fr = d[:lines * 16].reshape(lines, 2, 4, 2)            # line, half, plane, byte
    pix = np.zeros((lines, 32), np.uint8)
    for p in range(4):
        pix |= np.unpackbits(fr[:, :, p, :].reshape(lines, 4), axis=1) << p
    out = (pix[:, 0::2] << 4) | pix[:, 1::2]               # high nibble = left pixel
    return out.tobytes() + bytes(data[lines * 16:])

def cd32_pixels(data, typ):
    d = np.frombuffer(bytes(data), np.uint8)
    lines = len(d) // 16
    x = d[:lines * 16].reshape(lines, 16)
    pix = np.zeros((lines, 32), np.uint8); pix[:, 0::2] = x >> 4; pix[:, 1::2] = x & 15
    return pix
