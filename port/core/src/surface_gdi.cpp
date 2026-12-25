// surface_gdi.cpp -- software replacement of the GDI calls of the surface code (see pb/surface_gdi.h for the rules).
#include "pb/surface_gdi.h"
#include "pb/text_notes.h"

#include <algorithm>
#include <cstdlib>

namespace pb {
namespace gdi {

// rows as GDI sees them (SurfaceData::GdiRow: a bottom-up heap block appears upside down)
uint32_t ReadPixel(const Surface &s, int x, int y)
{
	const uint8_t *p = s.Data().GdiRow(y);
	switch (s.Depth()) {
	case 1: return (p[x >> 3] >> (7 - (x & 7))) & 1;
	case 4: return (x & 1) ? p[x >> 1] & 0xf : p[x >> 1] >> 4;
	case 8: return p[x];
	case 16: return p[2 * x] | p[2 * x + 1] << 8;
	case 24: return p[3 * x] | p[3 * x + 1] << 8 | p[3 * x + 2] << 16;
	case 32: return p[4 * x] | p[4 * x + 1] << 8 | p[4 * x + 2] << 16 | (uint32_t)p[4 * x + 3] << 24;
	}
	return 0;
}

void WritePixel(Surface &s, int x, int y, uint32_t v)
{
	uint8_t *p = s.Data().GdiRow(y);
	switch (s.Depth()) {
	case 1: {
		uint8_t m = (uint8_t)(0x80 >> (x & 7));
		if (v & 1) p[x >> 3] |= m; else p[x >> 3] &= (uint8_t)~m;
		break;
	}
	case 4:
		if (x & 1) p[x >> 1] = (uint8_t)((p[x >> 1] & 0xf0) | (v & 0xf));
		else p[x >> 1] = (uint8_t)((p[x >> 1] & 0x0f) | (v & 0xf) << 4);
		break;
	case 8: p[x] = (uint8_t)v; break;
	case 16: p[2 * x] = (uint8_t)v; p[2 * x + 1] = (uint8_t)(v >> 8); break;
	case 24: p[3 * x] = (uint8_t)v; p[3 * x + 1] = (uint8_t)(v >> 8); p[3 * x + 2] = (uint8_t)(v >> 16); break;
	case 32: p[4 * x] = (uint8_t)v; p[4 * x + 1] = (uint8_t)(v >> 8); p[4 * x + 2] = (uint8_t)(v >> 16);
		p[4 * x + 3] = (uint8_t)(v >> 24); break;
	}
}

static inline uint32_t Expand5(uint32_t v) { return (v << 3) | (v >> 2); }

ColorRef PixelToColor(const Surface &s, uint32_t v)
{
	switch (s.Depth()) {
	case 1: case 4: case 8: {
		uint32_t q = s.Data().colors[v & 0xff];     // B | G << 8 | R << 16
		return Rgb((q >> 16) & 0xff, (q >> 8) & 0xff, q & 0xff);
	}
	case 16: return Rgb(Expand5((v >> 10) & 31), Expand5((v >> 5) & 31), Expand5(v & 31));
	case 24: case 32: return Rgb((v >> 16) & 0xff, (v >> 8) & 0xff, v & 0xff);
	}
	return 0;
}

uint32_t ColorToPixel(const Surface &s, ColorRef c)
{
	switch (s.Depth()) {
	case 1: case 4: case 8: {
		int n = 1 << s.Depth();
		int best = 0;
		int64_t bestD = -1;
		for (int i = 0; i < n; i++) {
			uint32_t q = s.Data().colors[i];
			int dr = (int)RedOf(c) - (int)((q >> 16) & 0xff);
			int dg = (int)GreenOf(c) - (int)((q >> 8) & 0xff);
			int db = (int)BlueOf(c) - (int)(q & 0xff);
			int64_t d = (int64_t)dr * dr + (int64_t)dg * dg + (int64_t)db * db;
			if (bestD < 0 || d < bestD) { bestD = d; best = i; }
		}
		return (uint32_t)best;
	}
	case 16: return (RedOf(c) >> 3) << 10 | (GreenOf(c) >> 3) << 5 | BlueOf(c) >> 3;
	case 24: case 32: return BlueOf(c) | GreenOf(c) << 8 | RedOf(c) << 16;
	}
	return 0;
}

static inline uint32_t FormatMask(int depth)
{
	switch (depth) {
	case 1: return 1;
	case 4: return 0xf;
	case 8: return 0xff;
	case 16: return 0xffff;
	case 24: return 0xffffff;
	}
	return 0xffffffffu;
}

// ROP3: bit i of the code byte is the result for (P, S, D) = (i >> 2 & 1, i >> 1 & 1, i & 1).
static inline uint32_t Rop3(uint32_t code, uint32_t p, uint32_t s, uint32_t d)
{
	uint32_t r = 0;
	for (int i = 0; i < 8; i++) {
		if (!(code >> i & 1)) continue;
		r |= ((i & 4) ? p : ~p) & ((i & 2) ? s : ~s) & ((i & 1) ? d : ~d);
	}
	return r;
}

static bool SameTable(const Surface &a, const Surface &b)
{
	int n = 1 << a.Depth();
	return std::equal(a.Data().colors.begin(), a.Data().colors.begin() + n, b.Data().colors.begin());
}

bool BitBlt(Surface &dst, int x, int y, int w, int h, const Surface *src, int sx, int sy, uint32_t rop, ColorRef brush,
	const Rect *clip)
{
	if (!dst.HasPixels()) return false;
	uint32_t code = (rop >> 16) & 0xff;
	bool usesSrc = ((code >> 2) & 0x33) != (code & 0x33);
	if (usesSrc && (!src || !src->HasPixels())) return false;
	// clip to the destination
	int x0 = x, y0 = y, x1 = x + w, y1 = y + h;
	x0 = std::max(x0, 0); y0 = std::max(y0, 0);
	x1 = std::min(x1, dst.Width()); y1 = std::min(y1, dst.Height());
	if (clip) {
		x0 = std::max(x0, clip->left); y0 = std::max(y0, clip->top);
		x1 = std::min(x1, clip->right); y1 = std::min(y1, clip->bottom);
	}
	if (usesSrc) {   // and to the source
		x0 = std::max(x0, x - sx); y0 = std::max(y0, y - sy);
		x1 = std::min(x1, x - sx + src->Width()); y1 = std::min(y1, y - sy + src->Height());
	}
	if (x0 >= x1 || y0 >= y1) return true;
	uint32_t fmask = FormatMask(dst.Depth());
	uint32_t pat = ColorToPixel(dst, brush);
	bool raw = usesSrc && src->Depth() == dst.Depth() && (dst.Depth() > 8 || SameTable(dst, *src));
	// M11: Windows 98 maps a palette DIB's colours into a 16-bit DIB as it maps solid colours: (c - 4) >> 3 per channel, 0
	// below 4 (measured on the rebuilt exe's Focus Point start picture = retail's: the palette PNG border.png, 153 / 102 / 51
	// -> 18 / 12 / 5, where c >> 3 gives 19 / 12 / 6; 24-bit sources keep c >> 3: the 312.png backdrops equal retail)
	bool palette98 = usesSrc && !raw && src->Depth() <= 8 && dst.Depth() == 16 && Win98Brushes();
	auto ch98 = [](uint32_t c) { return c < 4 ? 0u : (c - 4) >> 3; };
	for (int yy = y0; yy < y1; yy++) {
		for (int xx = x0; xx < x1; xx++) {
			uint32_t s = 0;
			if (usesSrc) {
				uint32_t v = ReadPixel(*src, xx - x + sx, yy - y + sy);
				if (palette98) {
					ColorRef c = PixelToColor(*src, v);
					s = ch98(RedOf(c)) << 10 | ch98(GreenOf(c)) << 5 | ch98(BlueOf(c));
				} else {
					s = raw ? v : ColorToPixel(dst, PixelToColor(*src, v));
				}
			}
			uint32_t d = ReadPixel(dst, xx, yy);
			WritePixel(dst, xx, yy, Rop3(code, pat, s, d) & fmask);
		}
	}
	if (code == 0xcc) textnotes::Copied(dst, x0, y0, x1 - x0, y1 - y0, *src, x0 - x + sx, y0 - y + sy, false);
	else if (code == 0x00 || code == 0xff || code == 0xf0) textnotes::Wiped(dst, Rect{x0, y0, x1, y1});
	return true;
}

// M5: Windows 98's solid brushes on 16-bit surfaces (measured on the retail pictures, build/BASE1; docs/PORT_M5.md):
// per channel c, h = c >> 3, r = c & 7: out = h - 1 + (d(x, y) >= 8 - r), d a level 0 .. 7 per cell of a 4 x 4 table in surface
// coordinates (M5's cells fitted to three brushes: the scroll thumb 0x2874c4, the message-box fill 0x2d85dd, the name box 0x8081e; they
// fix only the remainders 4, 5, 6). The display (the edit control on the screen) leaves exact colours (r = 0) undithered; the DIB engine
// does not.
// GDI1 (docs/GDI_M1.md rule 4, MEASURED; one table and one low end for every surface, the local copies deleted):
//  * the TABLE kT is PORT28's, measured level by level on Image Hole's fields (row 1 0x5454a9, row 13 0x454545, Madrid 3 0x0392de;
//    docs/PORT_M28.md): it equals M5's Bayer cells for r = 4, 5, 6 and fixes r = 1, 2, 3 (the order of the levels 0 / 1, r = 7, unseen:
//    PORT28's choice); it also gives docs/PORT_M10.md's retail New York plate (blue r 2: 20 at the even / even cells);
//  * the LOW END on the DIB engine: h = 0 -> (d >= 8 - r) (Madrid's blue 3: 1 at the cells d >= 5); h = 1 -> 1 at every cell (M22's
//    list_band_blue, blue 8; PORT-JS2's shadow tile 0x0d0d0d, docs/PORT_M35.md: the old LANE JS2 block for the value 13 is this case);
//    the display's low end is not measured (the model kept there);
//  * M12: a channel of 255 stays 31 at every pixel (measured: the stack buttons' key colour 0xff00ff, cleared by FillRect on a 16-bit
//    DIB, keyed out at every pixel of retail's build/BASE2 04_overlap_start; the formula gave 30 at the cells d = 0).
static bool g_win98Brushes = false;
void SetWin98Brushes(bool on) { g_win98Brushes = on; }
bool Win98Brushes() { return g_win98Brushes; }

uint32_t BrushPixel(const Surface &s, int x, int y, ColorRef c, bool display)
{
	if (!g_win98Brushes || s.Depth() != 16) return ColorToPixel(s, c);
	static const uint8_t kT[4][4] = {{7, 1, 6, 0}, {3, 5, 2, 4}, {6, 0, 7, 1}, {2, 4, 3, 5}};
	int d = kT[y & 3][x & 3];
	auto ch = [&](uint32_t v) {
		int h = (int)(v >> 3), r = (int)(v & 7);
		if (display && r == 0) return (uint32_t)h;
		if (v == 255) return 31u;
		if (!display && h == 0) return (uint32_t)(d >= 8 - r ? 1 : 0);
		if (!display && h == 1) return 1u;
		int o = h - 1 + (d >= 8 - r ? 1 : 0);
		return (uint32_t)(o < 0 ? 0 : o > 31 ? 31 : o);
	};
	return ch(RedOf(c)) << 10 | ch(GreenOf(c)) << 5 | ch(BlueOf(c));
}

bool FillRect(Surface &dst, const Rect &r, ColorRef c)
{
	if (!dst.HasPixels()) return false;
	int x0 = std::max(r.left, 0), y0 = std::max(r.top, 0);
	int x1 = std::min(r.right, dst.Width()), y1 = std::min(r.bottom, dst.Height());
	uint32_t v = ColorToPixel(dst, c);
	bool dither = g_win98Brushes && dst.Depth() == 16;
	for (int y = y0; y < y1; y++)
		for (int x = x0; x < x1; x++)
			WritePixel(dst, x, y, dither ? BrushPixel(dst, x, y, c, false) : v);
	textnotes::Wiped(dst, Rect{x0, y0, x1, y1});
	return true;
}

// the six 8x8 hatch patterns of GDI (bit 7 = x 0; a set bit is drawn in the foreground colour)
static const uint8_t kHatch[6][8] = {
	{0x00, 0x00, 0x00, 0xff, 0x00, 0x00, 0x00, 0x00},   // HS_HORIZONTAL
	{0x08, 0x08, 0x08, 0x08, 0x08, 0x08, 0x08, 0x08},   // HS_VERTICAL
	{0x80, 0x40, 0x20, 0x10, 0x08, 0x04, 0x02, 0x01},   // HS_FDIAGONAL
	{0x01, 0x02, 0x04, 0x08, 0x10, 0x20, 0x40, 0x80},   // HS_BDIAGONAL
	{0x08, 0x08, 0x08, 0xff, 0x08, 0x08, 0x08, 0x08},   // HS_CROSS
	{0x81, 0x42, 0x24, 0x18, 0x18, 0x24, 0x42, 0x81},   // HS_DIAGCROSS
};

bool PatBltHatch(Surface &dst, int x, int y, int w, int h, int style, ColorRef fg, ColorRef bk, uint32_t rop)
{
	if (!dst.HasPixels() || style < 0 || style > 5) return false;
	int x0 = std::max(x, 0), y0 = std::max(y, 0);
	int x1 = std::min(x + w, dst.Width()), y1 = std::min(y + h, dst.Height());
	uint32_t code = (rop >> 16) & 0xff;
	uint32_t fmask = FormatMask(dst.Depth());
	uint32_t pf = ColorToPixel(dst, fg), pb = ColorToPixel(dst, bk);
	for (int yy = y0; yy < y1; yy++)
		for (int xx = x0; xx < x1; xx++) {
			uint32_t p = (kHatch[style][yy & 7] >> (7 - (xx & 7)) & 1) ? pf : pb;
			WritePixel(dst, xx, yy, Rop3(code, p, 0, ReadPixel(dst, xx, yy)) & fmask);
		}
	return true;
}

// ================================================================ GDI1: the raster rules of Windows 98 (pb/surface_gdi.h), each once
static inline int64_t FloorDiv(int64_t a, int64_t b)   // b > 0
{
	int64_t q = a / b;
	if ((a % b) != 0 && (a < 0)) q--;
	return q;
}

// Rule 3. MEASURED (docs/GDI_M1.md rule 3; first PORT-IL, docs/PORT_M33.md / PORT_M39.md): fitted to the exe's GetRgnBox results (38 picks /
// turns of REF29's logs: all equal; crossings at y + 1/2 or the X11 rule [ceil(xl), ceil(xr)) fail 18 / 4), to the brush fill of every
// Interlock piece (ties UP: decided by the pictures, PORT_M39.md) and, through rule 1, to the width-2 pens of three types.
bool ConvexSpan(const IPoint *p, int n, int y, int &x0, int &x1)
{
	int64_t lo = 0, hi = 0;
	int k = 0;
	for (int i = 0; i < n; i++) {
		IPoint a = p[i], b = p[(i + 1) % n];
		if (a.y == b.y) continue;
		if (a.y > b.y) std::swap(a, b);
		if (y < a.y || y >= b.y) continue;
		// round(a.x + (b.x - a.x) (y - a.y) / dy) = floor((2 (a.x dy + (b.x - a.x) (y - a.y)) + dy) / (2 dy)): exact
		int64_t dy = b.y - a.y;
		int64_t q = FloorDiv(2 * ((int64_t)a.x * dy + (int64_t)(b.x - a.x) * (y - a.y)) + dy, 2 * dy);
		if (k == 0) lo = hi = q;
		else { lo = std::min(lo, q); hi = std::max(hi, q); }
		k++;
	}
	if (k < 2 || lo >= hi) return false;
	x0 = (int)lo;
	x1 = (int)hi;
	return true;
}

void ScanConvex(const IPoint *p, int n, const SpanFn &f)
{
	if (n < 3) return;
	int y0 = p[0].y, y1 = p[0].y;
	for (int i = 1; i < n; i++) { y0 = std::min(y0, p[i].y); y1 = std::max(y1, p[i].y); }
	for (int y = y0; y < y1; y++) {
		int a, b;
		if (ConvexSpan(p, n, y, a, b)) f(a, b, y);
	}
}

// Rule 1. MEASURED (docs/GDI_M1.md rule 1; first PORT-IL2, docs/PORT_M39.md: the 8 drag images of REF29's inputs1, every pixel; a round pen
// (capsules of radius 1 .. 1.5) leaves 88 .. 256 px of i01 wrong). The same pixels as PORT28's quad rule (docs/PORT_M28.md) on 0 / 45 / 90
// degree segments and as PORT-JS2's axis-aligned lines (docs/PORT_M35.md: c - 1 and c across, start - 1 .. end along); at Image Hole's
// other slopes (the scaled holes) it is the exe's pixels where the quad rule was 1 - 8 px off per hole (GDI_M1: pic_ih_scaled 0 px).
void WideSegment(int x0, int y0, int x1, int y1, int width, const SpanFn &f)
{
	int h = width / 2;
	IPoint c[8] = {{x0 - h, y0 - h}, {x0 + h, y0 - h}, {x0 + h, y0 + h}, {x0 - h, y0 + h},
	               {x1 - h, y1 - h}, {x1 + h, y1 - h}, {x1 + h, y1 + h}, {x1 - h, y1 + h}};
	// the convex hull (Andrew's monotone chain; collinear points dropped)
	std::sort(c, c + 8, [](const IPoint &p, const IPoint &q) { return p.x != q.x ? p.x < q.x : p.y < q.y; });
	auto cross = [](const IPoint &o, const IPoint &p, const IPoint &q) {
		return (int64_t)(p.x - o.x) * (q.y - o.y) - (int64_t)(p.y - o.y) * (q.x - o.x);
	};
	IPoint hl[16];
	int k = 0;
	for (int i = 0; i < 8; i++) {
		while (k >= 2 && cross(hl[k - 2], hl[k - 1], c[i]) <= 0) k--;
		hl[k++] = c[i];
	}
	for (int i = 6, lo = k + 1; i >= 0; i--) {
		while (k >= lo && cross(hl[k - 2], hl[k - 1], c[i]) <= 0) k--;
		hl[k++] = c[i];
	}
	k--;   // the first point closes the chain
	ScanConvex(hl, k, f);
}

// Rule 2. MEASURED (docs/GDI_M1.md rule 2; first PORT-FF2, docs/PORT_M34.md difference 1): the segment walked along its major axis in the
// INCREASING direction (x-major when |dx| >= |dy|), the minor coordinate the nearest one, an exact half rounded toward -y for an x-major
// segment and toward the walk's start x for a y-major one; the call's end point (x1, y1) left out. Fitted on Find and Fill's turning outline
// (pic_ff_ball b11: 230 points, 606 px, 0 off; Bresenham variants 1,000+ off) and held at every station of m34 AND of Interlock's m39
// (Polygon outlines; PORT-IL2's own rule, Bresenham from the left / top end, differs only at falling x-major ties). Axis-aligned
// segments are pbwin's old LineTo pixels.
void ThinSegment(int x0, int y0, int x1, int y1, const PixelFn &plot)
{
	int dx = x1 - x0, dy = y1 - y0;
	if (!dx && !dy) return;
	bool xmajor = std::abs(dx) >= std::abs(dy);
	bool flip = xmajor ? dx < 0 : dy < 0;
	int pa = flip ? x1 : x0, pb = flip ? y1 : y0, qa = flip ? x0 : x1, qb = flip ? y0 : y1;   // p = the walk's start, q its end
	int64_t n = xmajor ? qa - pa : qb - pb;                     // > 0
	int64_t dm = xmajor ? qb - pb : qa - pa;                    // the minor step over the walk
	int64_t m0 = xmajor ? pb : pa;                              // the start's minor coordinate
	for (int64_t i = 0; i <= n; i++) {
		int64_t num = 2 * i * dm + n;
		int64_t up = FloorDiv(num, 2 * n);                      // round half up of i dm / n
		bool tie = ((num % (2 * n)) + 2 * n) % (2 * n) == 0;
		int64_t m = up;
		// a tie (the exact value is up - 1/2): x-major toward -y (up - 1); y-major toward the walk's start x m0 (up - 1 when up > 0)
		if (tie && (xmajor || up > 0)) m = up - 1;
		int px = xmajor ? (int)(pa + i) : (int)(m0 + m);
		int py = xmajor ? (int)(m0 + m) : (int)(pb + i);
		if (px == x1 && py == y1) continue;
		plot(px, py);
	}
}

} // namespace gdi
} // namespace pb
