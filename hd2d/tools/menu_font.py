#!/usr/bin/env python3
"""Makes hd2d/menu_font.h: the Japanese, Korean and Chinese letters the menu uses, and no others.
Give it the folder with the BDF files of Fusion Pixel Font, 8px monospaced (OFL, github.com/TakWolf/fusion-pixel-font)."""
import pathlib, re, sys

here = pathlib.Path(__file__).resolve().parent.parent
source = (here / 'texts.c').read_text(encoding='utf-8')
quoted = r'"((?:[^"\\]|\\.)*)"'
rows = [re.findall(quoted, line) for line in source.splitlines() if line.startswith('  { "')]
rows = [r for r in rows if len(r) == 11]
names = re.findall(quoted, source[source.index('kNames'):source.index('return kNames')])

def font(path):
    glyphs, code, bits = {}, None, None
    ascent = 7
    for line in path.read_text(encoding='utf-8').splitlines():
        word = line.split()
        if not word: continue
        if word[0] == 'FONT_ASCENT': ascent = int(word[1])
        elif word[0] == 'ENCODING': code = int(word[1])
        elif word[0] == 'BBX': box = [int(n) for n in word[1:]]
        elif word[0] == 'BITMAP': bits = []
        elif word[0] == 'ENDCHAR':
            w, h, x, y = box
            cell = [0] * 8
            for i, text in enumerate(bits):
                row = int(text, 16) >> (len(text) * 4 - w)  # the w bits of the line
                at = ascent - y - h + i
                if 0 <= at < 8: cell[at] |= (row << (8 - w - x)) & 0xff
            glyphs[code], bits = cell, None
        elif bits is not None: bits.append(word[0])
    return glyphs

out = ['// Made by hd2d/tools/menu_font.py, do not edit. Letters of Fusion Pixel Font, Copyright (c) 2022 TakWolf,',
       '// SIL Open Font License 1.1, see menu_font_LICENSE.txt.']
for short, file, column in (('Ja', 'ja', 8), ('Ko', 'ko', 9), ('Zh', 'zh_hans', 10)):
    glyphs = font(pathlib.Path(sys.argv[1]) / f'fusion-pixel-8px-monospaced-{file}.bdf')
    wanted = sorted({c for r in rows for c in r[column] if ord(c) >= 0x2000} | {c for n in names for c in n if ord(c) >= 0x2000})
    missing = [c for c in wanted if ord(c) not in glyphs]
    if missing: print(file, 'lacks', ''.join(missing))
    out.append('const Wide k%s[] = {' % short)
    for c in wanted:
        if ord(c) in glyphs:
            out.append('  { 0x%04x, { %s } },' % (ord(c), ', '.join('0x%02x' % b for b in glyphs[ord(c)])))
    out.append('};')
    print(file, len(wanted), 'letters')
(here / 'menu_font.h').write_text('\n'.join(out) + '\n', encoding='utf-8')
