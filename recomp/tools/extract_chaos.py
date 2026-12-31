#!/usr/bin/env python3
"""Extract the files of The Chaos Engine (Amiga OCS/ECS, Bitmap Brothers 1993) from its disks.

Usage: extract_chaos.py OUTDIR disk1.(ipf|adf) [disk2.(ipf|adf)]

The disks have standard AmigaDOS MFM sectors but no AmigaDOS directory: the game's own
loader reads a file table at sector 22:
    char  id[6]                 "chaos1" / "chaos2"
    u16   hdr[6]
    { u16 start_sector; u16 sectors; } ... until (0, 0)
    { u8 len; char name[len]; } ...  (one per entry, NUL-terminated)
Files are RNC ProPack packed (method 1 or 2) or plain hunk executables. Each file is written
as it is stored on disk (NAME) and, when packed, unpacked as well (NAME stays packed form in
'packed/', the unpacked file goes in OUTDIR)."""
import os, struct, sys, pickle
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import rnc, ipf2mfm, mfm2adf

def load_adf(path):
    if path.lower().endswith('.adf'):
        return open(path, 'rb').read(), []
    t = ipf2mfm.read(path)
    adf = bytearray(80 * 2 * 11 * 512); bad = []
    for cyl in range(80):
        for hd in range(2):
            tn = cyl * 2 + hd
            secs = mfm2adf.decode_track(t.get((cyl, hd), b''))
            for s in range(11):
                if s in secs and secs[s][2] and secs[s][0] == tn:
                    adf[(tn * 11 + s) * 512:(tn * 11 + s + 1) * 512] = secs[s][1]
                else:
                    bad.append(tn * 11 + s)
    return bytes(adf), bad

def hunk_len(b):
    """length of a hunk executable (stops at the last HUNK_END)"""
    if struct.unpack_from('>I', b, 0)[0] != 0x3F3: return None
    n = struct.unpack_from('>I', b, 8)[0]; o = 20 + 4 * n; seen = 0
    while seen < n and o + 8 <= len(b):
        t = struct.unpack_from('>I', b, o)[0] & 0x3FFFFFFF; o += 4
        if t in (0x3E9, 0x3EA): o += 4 + 4 * struct.unpack_from('>I', b, o)[0]
        elif t == 0x3EB: o += 4
        elif t == 0x3EC:
            while True:
                c = struct.unpack_from('>I', b, o)[0]; o += 4
                if not c: break
                o += 4 + 4 * c
        elif t == 0x3F2: seen += 1
        else: return None
    return o

def directory(adf):
    p = 22 * 512
    ident = adf[p:p+6].decode('latin1'); p += 6 + 12
    ents = []
    while True:
        s, n = struct.unpack_from('>HH', adf, p); p += 4
        if s == 0 and n == 0: break
        ents.append((s, n))
    names = []
    for _ in ents:
        l = adf[p]; names.append(adf[p+1:p+l].split(b'\0')[0].decode('latin1')); p += 1 + l
    return ident, list(zip(names, ents))

def main():
    out = sys.argv[1]; os.makedirs(os.path.join(out, 'packed'), exist_ok=True)
    report = []
    for path in sys.argv[2:]:
        adf, bad = load_adf(path)
        ident, files = directory(adf)
        base = os.path.splitext(os.path.basename(path))[0]
        open(os.path.join(out, 'packed', ident + '.adf'), 'wb').write(adf)
        report.append('%s: %s, %d files%s' % (os.path.basename(path), ident, len(files),
                      (', unreadable sectors %s' % bad) if bad else ''))
        for name, (s, n) in files:
            raw = adf[s * 512:(s + n) * 512]
            badf = [x for x in bad if s <= x < s + n]
            h = rnc.header(raw)
            if h:
                packed = raw[:18 + h[2]]
                open(os.path.join(out, 'packed', name), 'wb').write(packed)
                try:
                    data = rnc.unpack(packed); kind = 'RNC%d' % h[0]
                except Exception as e:
                    data = None; kind = 'RNC%d FAILED (%s)' % (h[0], e)
            else:
                hl = hunk_len(raw)
                data = raw[:hl] if hl else raw; kind = 'executable' if hl else 'raw'
            if data is not None:
                open(os.path.join(out, name), 'wb').write(data)
            report.append('  %-14s sector %4d x%-4d %-10s %8s bytes%s' % (name, s, n, kind,
                          len(data) if data is not None else '-', '  BAD SECTORS' if badf else ''))
    open(os.path.join(out, 'files.txt'), 'w').write('\n'.join(report) + '\n')
    print('\n'.join(report))

if __name__ == '__main__':
    main()
