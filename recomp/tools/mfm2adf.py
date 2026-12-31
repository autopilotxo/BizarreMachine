#!/usr/bin/env python3
"""Decode AmigaDOS MFM sectors from ipf2mfm.py output into an ADF (80 cyl x 2 heads x 11 x 512).
Usage: mfm2adf.py in.pkl out.adf   (prints tracks with missing/bad sectors)"""
import pickle, sys, struct

SYNC = '0100010010001001' * 2

def to_words(bits, pos, nlongs):
    # read nlongs*32 MFM bits -> list of 32-bit raw longs (with clocks)
    out = []
    for i in range(nlongs):
        s = bits[pos + 32 * i: pos + 32 * i + 32]
        out.append(int(s, 2) if len(s) == 32 else 0)
    return out

def odd_even(odd, even):
    return ((odd & 0x55555555) << 1) | (even & 0x55555555)

def decode_track(bits):
    b = ''.join('1' if x else '0' for x in bits)
    b2 = b + b                                      # sectors may wrap past the index
    secs = {}; bad = []
    i = b2.find(SYNC)
    while i != -1 and i < len(b):
        p = i + 32
        raw = to_words(b2, p, 2 + 8 + 2 + 2 + 256)
        info = odd_even(raw[0], raw[1])
        fmt, trk, sec, gap = info >> 24, info >> 16 & 255, info >> 8 & 255, info & 255
        hdr_ck = odd_even(raw[10], raw[11])
        chk = 0
        for w in raw[0:10]: chk ^= w
        chk &= 0x55555555
        dat_ck = odd_even(raw[12], raw[13])
        odd, even = raw[14:14 + 128], raw[14 + 128:14 + 256]
        data = b''.join(struct.pack('>I', odd_even(o, e)) for o, e in zip(odd, even))
        dchk = 0
        for w in raw[14:14 + 256]: dchk ^= w
        dchk &= 0x55555555
        if fmt == 0xFF and sec < 11:
            ok = chk == hdr_ck and dchk == dat_ck
            if sec not in secs or ok: secs[sec] = (trk, data, ok)
        i = b2.find(SYNC, i + 64)
    return secs

if __name__ == '__main__':
    t = pickle.load(open(sys.argv[1], 'rb'))
    adf = bytearray(80 * 2 * 11 * 512)
    for cyl in range(80):
        for hd in range(2):
            tn = cyl * 2 + hd
            if (cyl, hd) not in t: print('missing track', tn); continue
            secs = decode_track(t[(cyl, hd)])
            probs = []
            for s in range(11):
                if s not in secs: probs.append('%d:none' % s); continue
                trk, data, ok = secs[s]
                if not ok: probs.append('%d:crc' % s)
                if trk != tn: probs.append('%d:trk%d' % (s, trk))
                adf[(tn * 11 + s) * 512:(tn * 11 + s + 1) * 512] = data
            if probs: print('track', tn, ' '.join(probs))
    open(sys.argv[2], 'wb').write(adf)
    print('wrote', sys.argv[2])
