"""make_icon.py: draws pb_game.ico (our own drawing, nothing of the game's art).  python make_icon.py OUT.ico [PREVIEW.png]"""
import sys, math
from PIL import Image, ImageDraw, ImageFilter
N = 1024
def P(x, y): return (N * x, N * y)
im = Image.new('RGBA', (N, N), (0, 0, 0, 0)); d = ImageDraw.Draw(im)
# a closed box seen from a corner, its lid a little open, light coming out
top, right, bottom, left, mid = P(.50, .30), P(.90, .45), P(.50, .95), P(.10, .45), P(.50, .60)
lr, ll = P(.86, .76), P(.14, .76)
glow = Image.new('RGBA', (N, N), (0, 0, 0, 0)); g = ImageDraw.Draw(glow)
g.polygon([P(.14, .47), P(.02, .06), P(.98, .06), P(.86, .47), mid], fill=(255, 205, 90, 150)); g.ellipse([*P(.2, .1), *P(.8, .62)], fill=(255, 240, 180, 210))
im.alpha_composite(glow.filter(ImageFilter.GaussianBlur(N * .045)))
d.polygon([top, right, mid, left], fill=(255, 236, 150, 255))
d.polygon([left, mid, bottom, ll], fill=(132, 30, 22, 255)); d.polygon([mid, right, lr, bottom], fill=(92, 16, 14, 255))
gold, dark, w = (238, 178, 62, 255), (150, 92, 20, 255), int(N * .05)
for a, b in ((left, top), (top, right)): d.line([a, b], fill=dark, width=w)
for a, b in ((left, mid), (mid, right), (left, ll), (right, lr), (ll, bottom), (bottom, lr), (mid, bottom)): d.line([a, b], fill=gold, width=w)
for p in (left, right, mid, bottom, ll, lr, top): d.ellipse([p[0] - w * .85, p[1] - w * .85, p[0] + w * .85, p[1] + w * .85], fill=gold)
def star(cx, cy, r, c):
    d.polygon([(cx + (r if k % 2 == 0 else r * .36) * math.sin(k * math.pi / 4), cy - (r if k % 2 == 0 else r * .36) * math.cos(k * math.pi / 4) * 1.15) for k in range(8)], fill=c)
star(N * .30, N * .70, N * .10, gold); star(N * .69, N * .70, N * .10, (214, 150, 46, 255))
sizes = [16, 20, 24, 32, 40, 48, 64, 128, 256]
im.resize((256, 256), Image.LANCZOS).save(sys.argv[1], sizes=[(s, s) for s in sizes])
if len(sys.argv) > 2:
    p = Image.new('RGB', (560, 280), (32, 32, 36)); x = 10
    for s in (256, 64, 48, 32, 16):
        i = im.resize((s, s), Image.LANCZOS); p.paste(i, (x, 12), i); x += s + 14
    p.save(sys.argv[2])
