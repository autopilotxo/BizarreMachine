#!/usr/bin/env python3
"""Stops a release that has game files, or code made from them, in it."""
import os, re, sys
root = sys.argv[1]; here = os.path.dirname(os.path.abspath(__file__)) + '/../../'; bad = []
data = {}                                             # 32-byte pieces of the games' files
for d in os.environ.get('GAMEDATA', 'chaos1_cd32:chaos_ocs:chaos2_aga:chaos2_ocs').split(':') + ['recomp/build', 'recomp2/build', 'recomp2/build_ocs']:
    for r, _, fs in os.walk(os.path.join(here, d)):
        for f in fs:
            if f.endswith(('.py', '.txt', '.pkl', '.s', '.json')): continue
            b = open(os.path.join(r, f), 'rb').read()
            for k in range(0, len(b) - 32, 64):
                c = b[k:k + 32]
                if len(set(c)) > 20: data[c] = f
if len(data) < 20000: print('*' * 70 + '\ncheck_release: no game files to compare with (GAMEDATA, or the chaos folders in the\nmain folder), so only translated code is looked for\n' + '*' * 70)
gen = re.compile(rb'void [fo]_[0-9A-F]{6}\(u32 esp_\) \{')
skip = os.path.join(root, 'engine', 'zig')
for r, _, fs in os.walk(root):
    if r.startswith(skip): continue
    for f in fs:
        p = os.path.join(r, f)
        if os.path.islink(p) or f in ('SDL2', 'SDL2.dll', 'libSDL2-2.0.so.0', 'libSDL2.dll.a', 'default.metallib'): continue        # (SDL's own files)
        b = open(p, 'rb').read()
        if gen.search(b): bad.append(p + ': translated game code')
        for k in range(len(b) - 32):
            if b[k:k + 32] in data: bad.append('%s: bytes of %s at %d' % (p, data[b[k:k + 32]], k)); break
if bad: print('\n'.join(bad)); sys.exit(1)
print('no game code or data in', root)
