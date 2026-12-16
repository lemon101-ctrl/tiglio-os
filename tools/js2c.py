"""Mette src/dom.js dentro un file C (const char dom_js[]). SPDX-License-Identifier: MIT"""
import sys

src, out = sys.argv[1], sys.argv[2]
data = open(src, 'rb').read()
with open(out, 'w', encoding='ascii') as f:
    f.write('/* generato da tools/js2c.py: non modificare */\n')
    f.write('const int dom_js_len = %d;\nconst char dom_js[] = {\n' % len(data))
    for i in range(0, len(data), 24):
        f.write(','.join(str(b) for b in data[i:i + 24]) + ',\n')
    f.write('0};\n')
