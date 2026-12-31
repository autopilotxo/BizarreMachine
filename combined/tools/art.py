#!/usr/bin/env python3
"""art/game_select.png (320 x 200) -> src/art.h"""
import os
from PIL import Image
here = os.path.dirname(os.path.abspath(__file__)) + '/../'
im = Image.open(here + 'art/game_select.png').convert('RGB')
assert im.size == (320, 200)
px = list(im.getdata()); pal = sorted(set(px)); ix = {c: i for i, c in enumerate(pal)}
with open(here + 'src/art.h', 'w') as f:
    f.write('/* made by tools/art.py */\nstatic const unsigned art_pal[%d] = {\n' % len(pal))
    f.write(','.join('0x%02x%02x%02x' % c for c in pal) + '};\nstatic const unsigned short art_px[64000] = {\n')
    for y in range(200): f.write(','.join(str(ix[c]) for c in px[y * 320:y * 320 + 320]) + ',\n')
    f.write('};\n')
# the fonts and icons of the setup and building screens -> src/uiart.h
with open(here + 'src/uiart.h', 'w') as f:
    f.write('/* made by tools/art.py: Federo and Barlow (SIL Open Font License, art/fonts), the icons */\n')
    for name, path in (('font_title', 'art/fonts/Federo_400Regular.ttf'), ('font_text', 'art/fonts/Barlow_500Medium.ttf'), ('font_bold', 'art/fonts/Barlow_600SemiBold.ttf'),
                       ('icon_game', 'art/game-icon.png'), ('icon_setup', 'art/setup-icon.png')):
        d = open(here + path, 'rb').read()
        f.write('static const unsigned char %s[%d] = {\n' % (name, len(d)) + ',\n'.join(','.join(map(str, d[k:k + 40])) for k in range(0, len(d), 40)) + '};\n')
