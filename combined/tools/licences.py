#!/usr/bin/env python3
"""LICENCES.txt for the packages"""
import os, sys
h = os.path.dirname(os.path.abspath(__file__)) + '/../'
rd = lambda p: open(h + p, encoding='utf-8', errors='replace').read().strip()
parts = [('SDL2 (window, sound, controllers) - zlib licence', rd('third_party/SDL2-LICENSE.txt')), ('Capstone (reads 68000 instructions)', rd('third_party/capstone/LICENSE.TXT')),
         ('libogg and libvorbis (music files)', rd('third_party/vorbis/COPYING')), ('stb_vorbis, stb_truetype, stb_image, by Sean Barrett', 'Public domain, or the MIT licence: see the end of the source files (github.com/nothings/stb).'),
         ('Zig (the compiler in engine/zig; its own licence is in engine/zig/LICENSE)', 'MIT licence, Copyright (c) Zig contributors. Contains LLVM and Clang (Apache 2.0 with LLVM exceptions).'),
         ('Federo and Barlow (fonts) - SIL Open Font Licence 1.1', rd('art/fonts/OFL-Federo.txt') + '\n\n' + rd('art/fonts/OFL-Barlow.txt').split('\n')[0] + '\n(the same licence)')]
open(sys.argv[1], 'w').write('This program uses the work of others:\n' + ''.join('\n' + '=' * 78 + '\n%s\n' % a + '=' * 78 + '\n\n%s\n' % b for a, b in parts))
