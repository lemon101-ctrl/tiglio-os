"""Turns build/winstub.obj (COFF) into src/winstub.h: the code bytes of the
Windows-function stubs and the offset of each public name.
Usage: python stub2c.py winstub.obj winstub.h
SPDX-License-Identifier: MIT"""
import struct
import sys

data = open(sys.argv[1], 'rb').read()
machine, nsec, _, symptr, nsym, opt, _ = struct.unpack_from('<HHIIIHH', data, 0)
sections = []
for i in range(nsec):
    off = 20 + opt + i * 40
    name = data[off:off + 8].rstrip(b'\0').decode()
    size, rawptr, relptr, _, nrel = struct.unpack_from('<IIIIH', data, off + 16)
    sections.append((name, size, rawptr, relptr, nrel))
text = next(i for i, s in enumerate(sections) if s[0].startswith('.text'))
name, size, rawptr, relptr, nrel = sections[text]
code = bytearray(data[rawptr:rawptr + size])

strtab = symptr + nsym * 18
symbols = {}
index = 0
names = {}
while index < nsym:
    off = symptr + index * 18
    raw = data[off:off + 8]
    if raw[:4] == b'\0\0\0\0':
        start = strtab + struct.unpack_from('<I', raw, 4)[0]
        sym = data[start:data.index(b'\0', start)].decode()
    else:
        sym = raw.rstrip(b'\0').decode()
    value, secnum, _, cls, aux = struct.unpack_from('<IhHBB', data, off + 8)
    names[index] = (sym, value, secnum)
    if secnum == text + 1 and cls in (2, 3, 6):
        symbols[sym] = value
    index += 1 + aux

for i in range(nrel):
    va, sym, kind = struct.unpack_from('<IIH', data, relptr + i * 10)
    target, value, secnum = names[sym]
    if secnum != text + 1:
        sys.exit('relocation to another section: ' + target)
    if kind == 4:                                   # IMAGE_REL_AMD64_REL32
        addend = struct.unpack_from('<i', code, va)[0]
        struct.pack_into('<i', code, va, value + addend - (va + 4))
    else:
        sys.exit('unsupported relocation %d' % kind)

with open(sys.argv[2], 'w') as out:
    out.write('/* Generato da tools/stub2c.py da src/winstub.asm: non modificare. */\n')
    out.write('static const unsigned char ws_code[%d] = {\n' % len(code))
    for i in range(0, len(code), 16):
        out.write('    ' + ', '.join('0x%02x' % b for b in code[i:i + 16]) + ',\n')
    out.write('};\n')
    for sym in sorted(symbols):
        if sym.startswith('ws_'):
            out.write('#define WS_%s %d\n' % (sym[3:].upper(), symbols[sym]))
print('Funzioni Windows: %d byte, %d nomi' % (len(code), len(symbols)))
