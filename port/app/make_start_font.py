"""make_start_font.py -- ISO2 (docs/PORT_ISO.md): start_font.inc, the letters of the first-start screen, from Linux Libertine Regular (OFL 1.1).
    python -I make_start_font.py LinLibertine_R_G.ttf start_font.inc
Keeps the characters of Windows-1252 only, drops the hints and every table a rasteriser does not need. The licence asks that a changed font has
another name: "PB Start Serif". The licence goes along: LICENSE-start_font.txt."""
import struct, sys
FAMILY = 'PB Start Serif'
b = open(sys.argv[1], 'rb').read()
T = {b[12 + 16 * i:16 + 16 * i].decode(): b[slice(*(lambda o, l: (o, o + l))(*struct.unpack('>II', b[20 + 16 * i:28 + 16 * i])))] for i in range(struct.unpack('>H', b[4:6])[0])}
if b'Open Font License' not in T['name'].replace(b'\0', b'').replace(b'-', b' '): sys.exit('this font does not say that it is under the Open Font License')


def cmap():
    t = T['cmap']; m = {}
    for i in range(struct.unpack('>H', t[2:4])[0]):
        p, e, o = struct.unpack('>HHI', t[4 + 8 * i:12 + 8 * i])
        if (p, e) != (3, 1) or struct.unpack('>H', t[o:o + 2])[0] != 4: continue
        n = struct.unpack('>H', t[o + 6:o + 8])[0] // 2
        end, start, delta, ro = (struct.unpack('>%dH' % n, t[o + 14 + 2 * n * k + (2 if k else 0):o + 14 + 2 * n * (k + 1) + (2 if k else 0)]) for k in range(4))
        for k in range(n):
            for c in range(start[k], end[k] + 1):
                if c == 0xffff: continue
                at = o + 16 + 6 * n + 2 * k + ro[k] + 2 * (c - start[k])
                g = struct.unpack('>H', t[at:at + 2])[0] if ro[k] else c
                m[c] = (g + delta[k]) & 0xffff if g else 0
    return m


loca = struct.unpack('>%dI' % (len(T['loca']) // 4), T['loca']) if struct.unpack('>h', T['head'][50:52])[0] else [2 * x for x in struct.unpack('>%dH' % (len(T['loca']) // 2), T['loca'])]
long_ = struct.unpack('>H', T['hhea'][34:36])[0]
old = lambda g: T['glyf'][loca[g]:loca[g + 1]]
hm = lambda g: T['hmtx'][4 * g:4 * g + 4] if g < long_ else T['hmtx'][4 * long_ - 4:4 * long_ - 2] + T['hmtx'][4 * long_ + 2 * (g - long_):][:2]
C = cmap()
chars = sorted({ord(bytes([c]).decode('cp1252')) for c in range(32, 256) if c not in (0x7f, 0x81, 0x8d, 0x8f, 0x90, 0x9d)} & {c for c, g in C.items() if g})
order = [0]
for c in chars:
    if C[c] not in order: order.append(C[c])


def parts(d):
    """the places in a composite glyph where the number of a part stands, and where the parts end"""
    at, more, v = 10, True, []
    while more:
        f, _ = struct.unpack('>HH', d[at:at + 4]); v.append(at + 2)
        at += 4 + (4 if f & 1 else 2) + (2 if f & 8 else 4 if f & 0x40 else 8 if f & 0x80 else 0); more = f & 0x20
    return v, at


i = 0
while i < len(order):                                            # (the parts of the parts too)
    d = old(order[i]); i += 1
    if d and struct.unpack('>h', d[:2])[0] < 0:
        for p in parts(d)[0]:
            g = struct.unpack('>H', d[p:p + 2])[0]
            if g not in order: order.append(g)
glyf, where = b'', []
for g in order:
    where.append(len(glyf)); d = old(g)
    if d:
        n = struct.unpack('>h', d[:2])[0]
        if n >= 0:                                               # (without its instructions)
            at = 10 + 2 * n; l = struct.unpack('>H', d[at:at + 2])[0]; d = d[:at] + b'\0\0' + d[at + 2 + l:]
        else:
            v, end = parts(d); d = bytearray(d[:end])
            for p in v:
                d[p:p + 2] = struct.pack('>H', order.index(struct.unpack('>H', d[p:p + 2])[0]))
                d[p - 2:p] = struct.pack('>H', struct.unpack('>H', d[p - 2:p])[0] & ~0x100)
    glyf += bytes(d) + b'\0' * (-len(d) % 4)
where.append(len(glyf))
seg = []
for c in chars:
    g = order.index(C[c])
    if seg and seg[-1][1] == c - 1 and seg[-1][2] == g - c: seg[-1][1] = c
    else: seg.append([c, c, g - c])
seg.append([0xffff, 0xffff, 1])
n = len(seg); e = 0
while 2 << e <= n: e += 1
h16 = lambda v: b''.join(struct.pack('>H', x & 0xffff) for x in v)
sub = h16([4, 16 + 8 * n, 0, 2 * n, 2 << e, e, 2 * n - (2 << e)] + [s[1] for s in seg] + [0] + [s[0] for s in seg] + [s[2] for s in seg] + [0] * n)
names = {0: 'Changed from Linux Libertine by Philipp H. Poll, 2003-2011. SIL Open Font License 1.1.', 1: FAMILY, 2: 'Regular', 3: FAMILY + ' 1', 4: FAMILY, 5: 'Version 1.0', 6: 'PBStartSerif',
         13: 'This Font Software is licensed under the SIL Open Font License, Version 1.1.', 14: 'http://scripts.sil.org/OFL'}
text, rec = b'', b''
for k, v in sorted(names.items()): u = v.encode('utf-16-be'); rec += h16([3, 1, 0x409, k, len(u), len(text)]); text += u
head = bytearray(T['head']); head[8:12] = b'\0' * 4; head[50:52] = b'\0\1'
new = {'OS/2': T['OS/2'], 'cmap': h16([0, 1, 3, 1, 0, 12]) + sub, 'glyf': glyf, 'head': bytes(head), 'hhea': T['hhea'][:34] + h16([len(order)]), 'hmtx': b''.join(map(hm, order)),
       'loca': struct.pack('>%dI' % len(where), *where), 'maxp': T['maxp'][:4] + h16([len(order)]) + T['maxp'][6:], 'name': h16([0, len(names), 6 + 12 * len(names)]) + rec + text,
       'post': struct.pack('>I', 0x30000) + T['post'][4:32]}
add = lambda d: sum(struct.unpack('>%dI' % ((len(d) + 3) // 4), d + b'\0' * (-len(d) % 4))) & 0xffffffff
k = 3                                                            # (ten tables)
out = b'\0\1\0\0' + h16([len(new), 16 << k, k, 16 * len(new) - (16 << k)]); at = 12 + 16 * len(new); body = b''
for t, d in sorted(new.items()): out += t.encode() + struct.pack('>III', add(d), at + len(body), len(d)); body += d + b'\0' * (-len(d) % 4)
out += body
i = at + sum(len(d) + -len(d) % 4 for t, d in sorted(new.items()) if t < 'head') + 8
out = out[:i] + struct.pack('>I', (0xB1B0AFBA - add(out)) & 0xffffffff) + out[i + 4:]
with open(sys.argv[2], 'w', newline='\n') as f:
    f.write('// start_font.inc -- made by make_start_font.py: "%s", %d characters of Linux Libertine by Philipp H. Poll, changed; SIL Open Font License 1.1 (LICENSE-start_font.txt)\n' % (FAMILY, len(chars)))
    for i in range(0, len(out), 48): f.write(','.join(map(str, out[i:i + 48])) + ',\n')
print('%d characters, %d glyphs, %d bytes' % (len(chars), len(order), len(out)))
