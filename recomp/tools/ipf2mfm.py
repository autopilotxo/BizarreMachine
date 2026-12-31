#!/usr/bin/env python3
"""Minimal IPF (SPS/CAPS) reader: rebuilds each track's MFM bitstream.

Usage: ipf2mfm.py disk.ipf out.pkl
Writes {(cyl, head): bytes-of-bits ('0'/'1' string packed as bytes)} via pickle.
Handles CAPS + SPS encoders with MFM data, sync, raw and gap elements (fuzzy -> zeros).
"""
import struct, sys, pickle

def u32(d, p): return struct.unpack_from('>I', d, p)[0]

def mfm_encode(data, prev):
    out = []
    for b in data:
        for i in range(7, -1, -1):
            bit = (b >> i) & 1
            clk = 1 if (prev == 0 and bit == 0) else 0
            out.append(clk); out.append(bit); prev = bit
    return out, prev

def bits_of(data, nbits):
    out = []
    for i in range(nbits):
        out.append((data[i >> 3] >> (7 - (i & 7))) & 1)
    return out

def read(path):
    d = open(path, 'rb').read()
    p = 0; imges = {}; datas = {}
    while p < len(d):
        t = d[p:p+4]; ln = u32(d, p+4)
        if t == b'IMGE':
            f = [u32(d, p+12+4*i) for i in range(17)]
            imges[f[13]] = f
            p += ln
        elif t == b'DATA':
            dlen, bitsize, crc, key = (u32(d, p+12+4*i) for i in range(4))
            datas[key] = d[p+28:p+28+dlen]
            p += ln + dlen
        else:
            p += ln
    tracks = {}
    for key, f in imges.items():
        cyl, head, dens, sig, tbytes, sbyte, sbit, dbits, gbits, tbits, nblk, enc, tflags = f[:13]
        ext = datas.get(key, b'')
        bits = []; prev = 0
        for b in range(nblk):
            bd = [u32(ext, 32*b + 4*i) for i in range(8)]
            blk_dbits, blk_gbits = bd[0], bd[1]
            if enc == 1:   # CAPS encoder
                dbytes, gbytes = bd[2], bd[3]; etype, bflags, gdef, doff = bd[4], bd[5], bd[6], bd[7]
            else:          # SPS encoder
                goff, ctype = bd[2], bd[3]; etype, bflags, gdef, doff = bd[4], bd[5], bd[6], bd[7]
            q = doff; blk = []
            in_bits = bool(bflags & 2) if enc != 1 else False
            while q < len(ext):
                h = ext[q]; q += 1
                if h == 0: break
                typ, sw = h & 0x1f, h >> 5
                n = 0
                for _ in range(sw): n = n << 8 | ext[q]; q += 1
                nb = n if in_bits else n * 8
                raw = ext[q:q + (nb + 7) // 8]
                if typ in (1, 4):                     # sync / raw: already MFM
                    blk += bits_of(raw, nb); prev = blk[-1] if blk else prev
                    q += (nb + 7) // 8
                elif typ == 2:                        # data: MFM-encode
                    e, prev = mfm_encode(raw[:nb // 8], prev); blk += e
                    q += (nb + 7) // 8
                elif typ == 3:                        # gap
                    e, prev = mfm_encode(raw[:max(1, nb // 8)], prev)
                    q += (nb + 7) // 8
                elif typ == 5:                        # fuzzy: no stored sample
                    blk += [0] * (nb * (1 if in_bits else 2))
            # gap after the block: default value repeated
            g = []
            gv = gdef & 0xff
            while len(g) < blk_gbits:
                e, prev = mfm_encode([gv], prev); g += e
            bits += blk + g[:blk_gbits]
        tracks[(cyl, head)] = bytes(bits)
    return tracks

if __name__ == '__main__':
    t = read(sys.argv[1])
    pickle.dump(t, open(sys.argv[2], 'wb'))
    for k in sorted(t)[:6]: print(k, len(t[k]))
    print(len(t), 'tracks')
