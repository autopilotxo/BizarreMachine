#!/usr/bin/env python3
"""sdl_tbd.py FOLDER_WITH_SDL2.framework OUT.tbd: what the games' libraries need to know about SDL2 to be linked on a Mac"""
import glob, subprocess, sys
nm = sorted(glob.glob('/usr/bin/llvm-nm*'))[0]
t = subprocess.run([nm, '-gU', '--arch=arm64', sys.argv[1] + '/SDL2.framework/Versions/A/SDL2'], capture_output=True, text=True).stdout
s = sorted({l.split()[-1] for l in t.splitlines() if l.strip() and l.split()[-1].startswith('_SDL')}); assert len(s) > 700
open(sys.argv[2], 'w').write("--- !tapi-tbd\ntbd-version:     4\ntargets:         [ x86_64-macos, arm64-macos ]\ninstall-name:    '@rpath/SDL2.framework/Versions/A/SDL2'\n"
    "current-version: 3001\ncompatibility-version: 3001\nexports:\n  - targets:     [ x86_64-macos, arm64-macos ]\n    symbols:     [ " + ', '.join(s) + " ]\n...\n")
