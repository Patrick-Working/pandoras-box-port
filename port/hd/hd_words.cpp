// hd_words.cpp -- HDP1: the two words that are in pictures of buttons, RANDOM and PLAY (docs/PORT_HDUI.md, Words): taken off the upscaled plate and set
// again in the game's own font (BKANT.TTF of the player's disc), light one old pixel to the lower right, then dark. The letters' places were found once by
// make_hdui.py's fitting with that font (RANDOM too: made bolder, it is nearer to the old pixels, 14.8 levels, than the bold cut of Windows, 17.3).
#include "hd_shape.h"

#include <ft2build.h>
#include FT_FREETYPE_H

#include <algorithm>
#include <cmath>

namespace pb {
namespace hd {
namespace {
struct Letter { char c; double x, w; };                          // old pixels, from the word's left edge
struct Word { const char *name; int bolderX, bolderY; std::vector<Letter> l; };   // BOLDER: in eighths of an old pixel
const Word kWords[] = {
	{"105", 7, 4, {{'R', 0, 8.023}, {'A', 7.669, 10.693}, {'N', 17.439, 9.545}, {'D', 26.936, 9.267}, {'O', 35.925, 9.193}, {'M', 45.505, 11.495}}},
	{"169", 2, 1, {{'P', -1.5, 10.03}, {'L', 9.73, 8.948}, {'A', 20.544, 13.573}, {'Y', 32.736, 10.764}}}};

struct Glyph { int left = 0, top = 0; Plane a; };                // TOP: above the base line

bool Glyphs(const Word &w, const std::vector<uint8_t> &font, std::vector<Glyph> &out)
{
	FT_Library lib;
	if (font.empty() || FT_Init_FreeType(&lib)) return false;
	FT_Face face;
	bool ok = !FT_New_Memory_Face(lib, font.data(), (FT_Long)font.size(), 0, &face);
	if (ok) {
		ok = !FT_Set_Pixel_Sizes(face, 0, 400);
		for (const Letter &l : w.l) {
			if (!ok || FT_Load_Char(face, (FT_ULong)l.c, FT_LOAD_RENDER | FT_LOAD_NO_BITMAP)) { ok = false; break; }
			const FT_Bitmap &b = face->glyph->bitmap;
			if (b.width < 2 || b.rows < 2 || b.pixel_mode != FT_PIXEL_MODE_GRAY) { ok = false; break; }
			Glyph g;
			g.top = face->glyph->bitmap_top;
			g.a = Plane((int)b.width, (int)b.rows);
			for (int y = 0; y < g.a.h; y++) for (int x = 0; x < g.a.w; x++) g.a.At(x, y) = b.buffer[y * b.pitch + x] / 255.f;
			out.push_back(std::move(g));
		}
		FT_Done_Face(face);
	}
	FT_Done_FreeType(lib);
	return ok;
}

double Middle(std::vector<int> &v)
{
	std::sort(v.begin(), v.end());
	const size_t n = v.size();
	return n % 2 ? v[n / 2] : (v[n / 2 - 1] + v[n / 2]) / 2.0;
}
} // namespace

bool SetWord(const Pictures &p, const State &s, const State &unlit, const std::vector<uint8_t> &font, Rgb &big)
{
	const Word *w = nullptr;
	for (const Word &q : kWords) if (p.name == q.name && !p.folder) w = &q;
	if (!w) return false;
	const int W = s.old.w, H = s.old.h, z = s.z, K = z * 2;
	// the dark letters' pixels (in the lit picture they stand at the same place, paler)
	Mask m(W, H);
	int x0 = W, x1 = 0, y0 = H, y1 = 0;
	for (int y = 5; y < H - 8; y++)
		for (int x = 30; x < W - 30; x++) {
			const uint8_t *c = unlit.old.At(x, y);
			if (!(m.At(x, y) = Light(c[0], c[1], c[2]) < 60)) continue;
			x0 = std::min(x0, x); x1 = std::max(x1, x + 1); y0 = std::min(y0, y); y1 = std::max(y1, y + 1);
		}
	if (x1 - x0 < 20 || y1 - y0 < 5 || x0 < 12 || x1 + 12 > W || y0 < 3 || y1 + 4 > H) return false;   // (another edition's button: left as it is)
	std::vector<int> dark[3], light[3];
	for (int y = 1; y < H; y++)
		for (int x = 1; x < W; x++)
			for (int c = 0; c < 3; c++) {
				if (m.At(x, y)) dark[c].push_back(s.old.At(x, y)[c]);
				else if (m.At(x - 1, y - 1)) light[c].push_back(s.old.At(x, y)[c]);
			}
	std::vector<Glyph> g;
	if (light[0].empty() || !Glyphs(*w, font, g)) return false;
	int top = -10000, bottom = 10000;
	for (const Glyph &q : g) { top = std::max(top, q.top); bottom = std::min(bottom, q.top - q.a.h); }
	Plane ink(W * K, H * K);
	const int hh = (y1 - y0) * K - w->bolderY;
	for (size_t i = 0; i < g.size(); i++) {
		Plane whole(g[i].a.w, top - bottom);
		for (int y = 0; y < g[i].a.h; y++) std::copy(g[i].a.Row(y), g[i].a.Row(y) + g[i].a.w, whole.Row(y + top - g[i].top));
		const int gw = std::max(4, (int)std::lround(w->l[i].w * K) - w->bolderX), X = (int)std::lround((x0 + w->l[i].x) * K);
		const Plane q = Resize(whole, gw, hh, Filter::Lanczos);
		for (int y = 0; y < hh + w->bolderY; y++)
			for (int x = 0; x < gw + w->bolderX; x++) {
				float v = 0;
				for (int b = 0; b <= w->bolderY; b++) for (int a = 0; a <= w->bolderX; a++)
					if (y - b >= 0 && x - a >= 0 && y - b < hh && x - a < gw) v = std::max(v, q.At(x - a, y - b));
				if (X + x < 0 || X + x >= ink.w) continue;
				float &d = ink.At(X + x, y0 * K + y);
				d = std::max(d, std::min(v, 1.f));
			}
	}
	// the plate without its letters: each row from the clean columns beside them
	const int l = (x0 - 4) * z, r = (x1 + 5) * z, n = 6 * z;
	for (int c = 0; c < 3; c++) {
		Plane &q = big.c[c];
		for (int y = (y0 - 2) * z; y < (y1 + 3) * z; y++) {
			float *d = q.Row(y);
			double a = 0, b = 0;
			for (int i = 0; i < n; i++) { a += d[l - n + i]; b += d[r + i]; }
			for (int x = l; x < r; x++) { const double t = (double)(x - l) / (r - l - 1); d[x] = (float)((a * (1 - t) + b * t) / n); }
		}
		const float dk = (float)Middle(dark[c]), hl = (float)Middle(light[c]);
		auto low = [&](int x, int y) { return x < 0 || y < 0 ? 0.f : (ink.At(2 * x, 2 * y) + ink.At(2 * x + 1, 2 * y) + ink.At(2 * x, 2 * y + 1) + ink.At(2 * x + 1, 2 * y + 1)) / 4; };
		for (int y = 0; y < q.h; y++)
			for (int x = 0; x < q.w; x++) {
				const float e = low(x - z, y - z), k = low(x, y);
				float &d = q.At(x, y);
				d = d * (1 - e) + hl * e;
				d = d * (1 - k) + dk * k;
			}
	}
	return true;
}

} // namespace hd
} // namespace pb
