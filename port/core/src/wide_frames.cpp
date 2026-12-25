// wide_frames.cpp -- UIX1 (pb/wide_frames.h), version 1.
#include "pb/wide_frames.h"
#include "pb/text_notes.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace pb {
using namespace pbwin;
bool g_wideScreens = false;

namespace wideframes {
namespace {
constexpr int kClear = 0x1f;

int Raw(const Surface &s, int x, int y)
{
	x = std::min(s.Width() - 1, std::max(0, x));
	y = std::min(s.Height() - 1, std::max(0, y));
	if (s.Depth() == 16) return (int)(s.RawPixel((uint32_t)x, y) & 0x7fff);
	const ColorRef c = s.GetPixel((uint32_t)x, y);
	return (int)(RedOf(c) >> 3 << 10 | GreenOf(c) >> 3 << 5 | BlueOf(c) >> 3);
}

// SRC enlarged: a cubic curve through the solid pixels round U, V; clear where less than half of them is solid
int Enlarged(const Surface &s, const RECT &r, double u, double v)
{
	const int iu = (int)std::floor(u), iv = (int)std::floor(v);
	double sum[3] = {0, 0, 0}, all = 0, near = 0, lo[3] = {31, 31, 31}, hi[3] = {0, 0, 0};
	auto cubic = [](double t) { t = std::fabs(t); return t < 1 ? 1.5 * t * t * t - 2.5 * t * t + 1 : t < 2 ? -.5 * t * t * t + 2.5 * t * t - 4 * t + 2 : 0; };
	for (int b = -1; b <= 2; b++)
		for (int a = -1; a <= 2; a++) {
			const int x = iu + a, y = iv + b;
			if (x < r.left || y < r.top || x >= r.right || y >= r.bottom) continue;
			const int p = Raw(s, x, y);
			if (p == kClear) continue;
			const bool close = a >= 0 && a <= 1 && b >= 0 && b <= 1;
			if (close) near += (1 - std::fabs(u - x)) * (1 - std::fabs(v - y));
			const double k = cubic(u - x) * cubic(v - y);
			all += k;
			for (int z = 0; z < 3; z++) {
				const double c = p >> (10 - 5 * z) & 31;
				sum[z] += c * k;
				if (close) { lo[z] = std::min(lo[z], c); hi[z] = std::max(hi[z], c); }
			}
		}
	if (near < .5 || all < .1) return kClear;
	int o = 0;
	for (int z = 0; z < 3; z++) o = o << 5 | (int)(std::min(hi[z], std::max(lo[z], sum[z] / all)) + .5);
	return o;
}
} // namespace

void Piece(ShownPictures &v, const Surface &s, const RECT &src, int x, int y, const RECT &clip, double zoom, bool flip)
{
	ShownPicture p;
	p.s = &s;
	p.src = src;
	p.x = x;
	p.y = y;
	p.zoom = zoom;
	p.flip = flip;
	const RECT all{x, y, x + (int)std::ceil((src.right - src.left) * zoom), y + (int)std::ceil((src.bottom - src.top) * zoom)};
	if (IntersectRect(&p.clip, &all, &clip)) v.push_back(p);
}

void Piece(ShownPictures &v, const Surface &s, int x, int y, const RECT &clip, bool flip) { Piece(v, s, RECT{0, 0, s.Width(), s.Height()}, x, y, clip, 1, flip); }

bool Compose(Surface &out, int w, int h, const Surface *base, const ShownPictures &v)
{
	Surface o;
	if (!o.Create(w, h, 16)) return false;
	auto put = [&](int x, int y, int c) { *reinterpret_cast<uint16_t *>(o.PixelAddr(x, y)) = (uint16_t)c; };
	for (int y = 0; y < h; y++)
		for (int x = 0; x < w; x++) put(x, y, base ? Raw(*base, x, y) : kClear);
	for (const ShownPicture &p : v) {
		if (!p.s || !p.s->HasPixels()) return false;
		const int high = p.src.bottom - p.src.top;
		for (int y = std::max(0, (int)p.clip.top); y < std::min(h, (int)p.clip.bottom); y++)
			for (int x = std::max(0, (int)p.clip.left); x < std::min(w, (int)p.clip.right); x++) {
				int c;
				if (p.zoom == 1) {
					const int b = p.flip ? high - 1 - (y - p.y) : y - p.y;
					c = Raw(*p.s, p.src.left + x - p.x, p.src.top + b);
				} else {
					const double q = (y + .5 - p.y) / p.zoom;
					c = Enlarged(*p.s, p.src, p.src.left + (x + .5 - p.x) / p.zoom - .5, p.src.top + (p.flip ? high - q : q) - .5);
				}
				if (c != kClear) put(x, y, c);
			}
	}
	out = o;
	return true;
}

void AddPieces(ShownPictures &o, const ShownPictures &v, const Surface &as, int x, int y, bool button)
{
	if (!as.HasPixels()) return;
	for (ShownPicture p : v) {
		p.x += x;
		p.y += y;
		OffsetRect(&p.clip, x, y);
		p.as = &as;
		p.ax = x;
		p.ay = y;
		p.button = button;
		o.push_back(p);
	}
}

void Longer(ShownPictures &v, const Surface &s, int h, int edge)
{
	// down to A, back up to B, down again to the end: H = A + (A - B) + (s.Height() - B)
	const int w = s.Width(), n = s.Height(), more = h - n;
	if (more <= 0) { Piece(v, s, 0, 0, RECT{0, 0, w, h}); return; }
	const int back = std::max(1, more / 2), a = std::min(n - edge, (n + back) / 2);
	Piece(v, s, 0, 0, RECT{0, 0, w, a});
	Piece(v, s, 0, a - (n - a), RECT{0, a, w, a + back}, true);
	Piece(v, s, 0, h - n, RECT{0, a + back, w, h});
}

bool LargerList(CListBox &l, int h, int barW, int barH)
{
	if (!l.m_disc.HasPixels()) {
		l.m_disc = l.m_frame;
		l.m_frame = Surface();
		for (int i = 0; i < 4; i++) l.m_arrowDisc[i] = i < 2 ? l.m_up[i] : l.m_down[i - 2];
	}
	const Surface &d = l.m_disc;
	const int w = d.Width(), was = l.m_arrowDisc[0].Width();
	Surface s;
	ShownPictures v;
	if (!d.HasPixels() || !l.m_arrowDisc[0].HasPixels() || barW < was) return false;
	Longer(v, d, h, 24);
	l.m_pieces.clear();
	const bool beside = d.Width() <= l.m_rc.right - l.m_rc.left - was;   // UIX4: Puzzles Only and the Gallery: the marble ends where the bar begins, the larger bar lies on it
	if (beside) l.m_pieces = v;
	else for (const ShownPicture &p : v)                        // the marble as far as the bar; the trough twice, its left edge at the bar's
		for (int k = 0; k < 3; k++) {
			const int from[4] = {0, w - barW, w - was + 2, w};
			ShownPicture q = p;
			if (k == 1) q.x -= barW - was;
			q.clip.left = from[k];
			q.clip.right = k == 1 ? std::min(from[2], w - barW + was - 2) : from[k + 1];
			if (q.clip.right > q.clip.left) l.m_pieces.push_back(q);
		}
	if (!Compose(s, w, h, nullptr, l.m_pieces)) return false;
	l.m_frame = s;
	Surface arrows[4];
	if (!LargerArrows(l.m_arrowDisc, barW, barH, arrows, l.m_arrowPieces)) return false;
	for (int i = 0; i < 4; i++) (i < 2 ? l.m_up[i] : l.m_down[i - 2]) = arrows[i];
	l.m_barW = barW;
	l.m_barH = barH;
	return true;
}

bool LargerArrows(const Surface disc[4], int barW, int barH, Surface out[4], ShownPictures pieces[4])
{
	for (int i = 0; i < 4; i++) {                                // an arrow: enlarged evenly; what it is to be higher goes into the bare copper above and below its sign
		const Surface &a = disc[i];
		if (!a.HasPixels()) return false;
		const RECT src{0, 0, a.Width(), a.Height()};
		const double zoom = (double)barW / a.Width();
		const int more = std::max(0, barH - barW), edge = (int)(5.5 * zoom);
		pieces[i].clear();
		Piece(pieces[i], a, src, 0, more / 2, RECT{0, edge, barW, barH - edge}, zoom);
		Piece(pieces[i], a, src, 0, 0, RECT{0, 0, barW, edge + more / 2}, zoom);
		Piece(pieces[i], a, src, 0, more, RECT{0, barH - edge - (more + 1) / 2, barW, barH}, zoom);
		if (!Compose(out[i], barW, barH, nullptr, pieces[i])) return false;
	}
	return true;
}

void Folded(ShownPictures &v, const Surface &s, int x, int y, double zoom, int at, int back, const RECT &clip)
{
	const RECT src{0, 0, s.Width(), s.Height()};
	const int l = x, r = x + (int)std::ceil(s.Width() * zoom), end = y + (int)std::ceil(s.Height() * zoom) + 2 * back;
	auto part = [&](int top, int from, int to, bool flip) {
		RECT c{l, from, r, to};
		if (IntersectRect(&c, &c, &clip)) Piece(v, s, src, x, top, c, zoom, flip);
	};
	if (back <= 0) { part(y, y, end, false); return; }
	at += y;
	part(y, y, at, false);
	part((int)std::lround(2 * at - y - s.Height() * zoom), at, at + back, true);
	part(y + 2 * back, at + back, end, false);
}

void LongerScreen(CScreen &s, const std::vector<Fold> &folds)
{
	if (!s.m_surf88.HasPixels()) return;
	int more = 0, from = 0;
	const int w = s.m_surf88.Width(), h = s.m_surf88.Height();
	ShownPictures v;
	Surface t;
	s.m_disc = s.m_surf88;                                      // (shares the pixels; M_SURF88 gets its own)
	for (const Fold &f : folds) {
		const int at = f.at + more, back = f.more / 2;
		Piece(v, s.m_disc, 0, more, RECT{0, from, w, at});
		Piece(v, s.m_disc, 0, more + 2 * f.at - h, RECT{0, at, w, at + back}, true);
		more += 2 * back;
		from = at + back;
	}
	Piece(v, s.m_disc, 0, more, RECT{0, from, w, h + more});
	if (!Compose(t, w, h + more, nullptr, v)) return;
	s.m_surf88 = t;
	s.m_pieces = v;
}

void LongerScreen(CScreen &s, int at, int more) { LongerScreen(s, {Fold{at, more}}); }

int BaseLine(int middle, int em) { return (int)(middle + em * kCapital / 2 + .5); }

int TextWidth(const std::string &s, int em, unsigned face)
{
	static Surface one(1, 1, 16);
	HFONT f = MakeFontFromStrings(0x1f, face, 0x23, 0x24, -em);
	HDC dc = CreateSurfaceDC(one);
	HGDIOBJ old = SelectObject(dc, (HGDIOBJ)f);
	SIZE z{0, 0};
	GetTextExtentPoint32A(dc, s.data(), (int)s.size(), &z);
	SelectObject(dc, old);
	DeleteDC(dc);
	DeleteObject(f);
	return (int)z.cx;
}

namespace {
int WidthOf(HDC dc, const std::string &s)
{
	SIZE z{0, 0};
	GetTextExtentPoint32A(dc, s.data(), (int)s.size(), &z);
	return (int)z.cx;
}
} // namespace

int RowText(HDC dc, const std::string &text, int x, int middle, int room, int em, int step)
{
	std::string a = text, b;
	if (WidthOf(dc, a) > room) {
		size_t at = std::string::npos;
		for (size_t p = a.find(' '); p != std::string::npos; p = a.find(' ', p + 1)) if (WidthOf(dc, a.substr(0, p)) <= room) at = p;
		if (at != std::string::npos) { b = a.substr(at + 1); a.resize(at); }
		std::string &last = b.empty() ? a : b;
		if (WidthOf(dc, last) > room) {
			while (last.size() > 1 && (last.back() == ' ' || WidthOf(dc, last + "...") > room)) last.pop_back();
			last += "...";
		}
	}
	SetTextAlign(dc, TA_BASELINE | TA_LEFT);
	const int y = BaseLine(middle, em) - (b.empty() ? 0 : step / 2);
	TextOutA(dc, x, y, a.data(), (int)a.size());
	if (!b.empty()) TextOutA(dc, x, y + step, b.data(), (int)b.size());
	SetTextAlign(dc, 0);
	return x + std::max(WidthOf(dc, a), b.empty() ? 0 : WidthOf(dc, b));
}

int g_plantEdge = 0;

void SoftEdge::Draw(Surface &to, HFONT font, const std::string &text, unsigned align, int x, int y, const RECT &paint)
{
	if (reach <= 0 || text.empty() || !font || !to.HasPixels() || g_plantEdge == 1) return;
	HDC dc = CreateSurfaceDC(to);
	HGDIOBJ old = SelectObject(dc, (HGDIOBJ)font);
	SIZE sz{0, 0};
	GetTextExtentPoint32A(dc, text.data(), (int)text.size(), &sz);
	SelectObject(dc, old);
	DeleteDC(dc);
	const int m = 2 * reach, w = sz.cx + 2 * m, up = sz.cy + m, h = up + sz.cy / 2 + m;   // (the baseline lies UP from the top)
	if (m_of != text || m_font != font || m_reach != reach || m_depth != depth || !m_mask.HasPixels()) {
		m_of = text; m_font = font; m_reach = reach; m_depth = depth;
		if (!m_black.Create(w, h, 16) || !m_mask.Create(w, h, 8)) return;
		m_mask.SetGrayPalette();
		m_black.Clear(0);
		dc = CreateSurfaceDC(m_black);
		old = SelectObject(dc, (HGDIOBJ)font);
		SetTextAlign(dc, 0x18);
		SetTextColor(dc, 0xffffff);
		SetBkMode(dc, TRANSPARENT);
		const bool blank = textnotes::Blank;                     // (the tests' pictures without letters have the edge: it belongs to the picture)
		textnotes::Blank = false;
		TextOutA(dc, m, up, text.data(), (int)text.size());
		textnotes::Blank = blank;
		SelectObject(dc, old);
		DeleteDC(dc);
		// the letters, made wider by a third of REACH, then blurred three times (as a bell curve): full beside the letters, nothing at REACH
		std::vector<float> a((size_t)w * h), b(a.size());
		const int wide = std::max(1, reach / 3), soft = std::max(1, (2 * reach / 3 + 1) / 3);
		for (int j = 0; j < h; j++)
			for (int i = 0; i < w; i++) {
				if (!(m_black.RawPixel((uint32_t)i, j) & 0x7fff)) continue;
				for (int q = -wide; q <= wide; q++)
					for (int p = -wide; p <= wide; p++)
						if (p * p + q * q <= wide * wide + 1 && i + p >= 0 && i + p < w && j + q >= 0 && j + q < h) a[(size_t)(j + q) * w + (i + p)] = 1;
			}
		for (int turn = 0; turn < 6; turn++) {
			const bool across = turn % 2 == 0;
			for (int j = 0; j < h; j++)
				for (int i = 0; i < w; i++) {
					float sum = 0;
					for (int k = -soft; k <= soft; k++) {
						const int p = across ? i + k : i, q = across ? j : j + k;
						if (p >= 0 && p < w && q >= 0 && q < h) sum += a[(size_t)q * w + p];
					}
					b[(size_t)j * w + i] = sum / (float)(2 * soft + 1);
				}
			a.swap(b);
		}
		for (int j = 0; j < h; j++)
			for (int i = 0; i < w; i++) *m_mask.PixelAddr(i, j) = (uint8_t)(std::min(1.f, a[(size_t)j * w + i] * 1.35f) * (float)depth + .5f);
		m_black.Clear(0);
	}
	const int way = (int)(align & 6), left = x - (way == 6 ? sz.cx / 2 : way == 2 ? sz.cx : 0) - m, top = y - up;
	const RECT r{std::max({left, (int)paint.left, 0}), std::max({top, (int)paint.top, 0}), std::min({left + w, (int)paint.right, to.Width()}), std::min({top + h, (int)paint.bottom, to.Height()})};
	if (r.right > r.left && r.bottom > r.top)
		to.AlphaBlend(r.left, r.top, r.right - r.left, r.bottom - r.top, &m_black, &m_mask, r.left - left, r.top - top, -1, -1);
}

void EdgedText(HDC dc, int x, int y, const char *s, int n, COLORREF color)
{
	if (g_wideScreens && g_plantEdge != 1) {
		SetTextColor(dc, kTipEdge);
		for (int q = -1; q <= 1; q++)
			for (int p = -1; p <= 1; p++)
				if (p || q) TextOutA(dc, x + p, y + q, s, n);
	}
	SetTextColor(dc, color);
	TextOutA(dc, x, y, s, n);
}

void Enlarge(Surface &s, double zoom)
{
	const int w = (int)(s.Width() * zoom + .5), h = (int)(s.Height() * zoom + .5);
	if (!s.HasPixels()) return;
	if (s.Depth() == 8) { Enlarge(s, w, h); return; }
	Surface o;
	ShownPictures v;
	Piece(v, s, RECT{0, 0, s.Width(), s.Height()}, 0, 0, RECT{0, 0, w, h}, zoom);
	if (Compose(o, w, h, nullptr, v)) s = o;
}
void Enlarge(Surface &s, int w, int h)
{
	const int sw = s.Width(), sh = s.Height();
	Surface o;
	if (!s.HasPixels() || s.Depth() != 8 || !o.Create(w, h, 8)) return;
	o.SetGrayPalette();
	for (int y = 0; y < h; y++)
		for (int x = 0; x < w; x++) {
			const double u = std::min(sw - 1., std::max(0., (x + .5) * sw / w - .5)), q = std::min(sh - 1., std::max(0., (y + .5) * sh / h - .5));
			const int i = (int)u, j = (int)q, i1 = std::min(sw - 1, i + 1), j1 = std::min(sh - 1, j + 1);
			auto at = [&](int a, int b) { return (double)(s.RawPixel((uint32_t)a, b) & 255); };
			*o.PixelAddr(x, y) = (uint8_t)((at(i, j) * (i1 - u + (i1 == i)) + at(i1, j) * (u - i)) * (1 - (q - j)) + (at(i, j1) * (i1 - u + (i1 == i)) + at(i1, j1) * (u - i)) * (q - j) + .5);
		}
	s = o;
}

namespace {
constexpr RECT kCounterFrame{26, 432, 111, 524};              // on the disc's background; the leather round it: 13..122, 422..532
constexpr int kCounterX = 21, kCounterY = 426;                // where the larger one begins
double CounterX(double x) { return kCounterX + (x - kCounterFrame.left) * kCounters; }
double CounterY(double y) { return kCounterY + (y - kCounterFrame.top) * kCounters; }
}
POINT CounterAt(const CScreen &s, int k)
{
	const POINT disc{0x21, 0x1b6 + 28 * k};
	return s.m_pieces.empty() ? disc : POINT{(int)(CounterX(disc.x) + .5), (int)(CounterY(disc.y) + .5)};
}
void Reletter(CText *t, int middle, int em)
{
	if (!t) return;
	const int x = (int)(t->m_rc.left + t->m_rc.right) / 2, w = std::max(TextWidth(t->s64, em), (int)(t->m_rc.right - t->m_rc.left)), base = BaseLine(middle, em);
	t->SetFont(MakeFontFromStrings(0x1f, 0x20, 0x23, 0x24, -em));
	t->m_rc = RECT{x - w / 2, base + 5 - em * 5 / 4, x - w / 2 + w, base + 5};
}

bool LargerCounters(CScreen &s)
{
	if (!s.m_surf88.HasPixels() || s.m_surf88.Width() != 800 || s.m_surf88.Height() != 600) return false;
	s.m_disc = s.m_surf88;
	s.m_pieces.clear();
	Piece(s.m_pieces, s.m_disc, 0, 0, RECT{0, 0, 800, 600});
	Piece(s.m_pieces, s.m_disc, kCounterFrame, kCounterX, kCounterY, RECT{0, 0, 800, 600}, kCounters);
	Surface o;
	if (!Compose(o, 800, 600, nullptr, s.m_pieces)) { s.m_pieces.clear(); return false; }
	s.m_surf88 = o;
	Reletter(dynamic_cast<CText *>(FW().Obj(0x20c)), 412, 14);   // "PUZZLES": its rail is 14 high, capitals of 10 are what it holds
	const int em = 20;
	for (int k = 0; k < 3; k++) {
		if (auto *t = dynamic_cast<CText *>(FW().Obj(0x1f5u + (unsigned)k))) {
			const int base = BaseLine((int)(CounterY(0x1b6 + 28 * k + 12) + .5), em), right = (int)(CounterX(99) + .5);
			t->SetFont(MakeFontFromStrings(0x1f, 0x20, 0x23, 0x24, -em));
			t->m_rc = RECT{right - 48, base + 5 - 25, right, base + 5};
		}
		if (auto *o = FW().Obj(0x213u + (unsigned)k))
			o->m_rc = RECT{(int)CounterX(0x21), (int)CounterY(0x1b6 + 28 * k), (int)CounterX(0x21 + 71), (int)CounterY(0x1b6 + 28 * k + 24)};
	}
	return true;
}

LabelLook g_labelLook = kLabelLook;
void TypeLabel(CText *t, CText *shadow, const std::string &name, const RECT &r)
{
	if (!t || !shadow) return;
	std::string s = name;
	if (g_wideScreens && g_labelLook != kAsItWas) {
		static const uint32_t was = t->style.color;               // (both screens have the same colour)
		auto more = [&](int at) { return (uint32_t)std::min(255, (int)((was >> at & 255) * 1.3)) << at; };
		t->style.color = more(0) | more(8) | more(16);
		const int room = r.right - r.left - 4;
		int em = (int)(t->style.fontHeight * 1.1 + .5), middle = (int)(r.top + r.bottom) / 2, step = 0;
		if (g_labelLook == kTwoLines) {
			const bool leaf = room < 150;
			em = leaf ? kTextEm : 24;
			auto wide = [&](const std::string &x) { return TextWidth(x, em); };
			auto split = [&] {
				s = name;
				const size_t at = name.rfind(' ');
				if (at != std::string::npos && wide(name) > room) s[at] = '\n';
				const size_t n = s.find('\n');
				return std::max(wide(s.substr(0, n)), n == std::string::npos ? 0 : wide(s.substr(n + 1)));
			};
			while (split() > room && em > 12) em--;
			if (s.find('\n') != std::string::npos) step = (int)(em * 1.2);
		}
		for (CText *c : {t, shadow}) {
			const int d = c == shadow ? 2 : 0, base = BaseLine(middle, em) + step;
			c->m_rc = RECT{r.left + d, base + d + 5 - (step ? 2 : 1) * (em * 5 / 4), r.right + d, base + d + 5};
			c->m_lineStep = step;
			c->SetFont(MakeFontFromStrings(0x1f, 0x20, 0x23, 0x24, -em));
		}
		InvalidateRect(FW().mainWnd, nullptr, 0);
	}
	t->SetText(s);
	shadow->SetText(s);
}

int NameItem(CListBox *c, int mode, CListBox::ItemMap::iterator it, int y, Surface *dib)
{
	if (mode == 1) return c->m_wideRow;
	std::string *s = mode == 0 ? (std::string *)it->second.data : nullptr;
	if (!s || !dib) return 0;
	const bool chosen = c->m_nSel == (int)it->first, hot = c->m_nHot == (int)it->first;
	if (hot) {
		RECT r{c->m_rc.left + 1, y + 1, c->m_rc.right - c->m_barW - 1, y + c->m_wideRow - 1};
		dib->Bevel(&r, true);
		InflateRect(&r, -1, -1);
		dib->Bevel(&r, true);
	}
	HDC dc = CreateSurfaceDC(*dib);
	HGDIOBJ old = SelectObject(dc, (HGDIOBJ)c->m_font);
	uint32_t col = c->m_color;
	auto more = [&](int at) { return (uint32_t)std::min(255, (int)((col >> at & 255) * 1.4)) << at; };   // (as TextItemCallback 0x505af0)
	if (chosen) col = more(0) | more(8) | more(16);
	SetBkMode(dc, TRANSPARENT);
	SetTextColor(dc, col);
	SetTextAlign(dc, TA_BASELINE | TA_LEFT);
	std::string t = *s;
	const int room = c->m_rcInner.right - c->m_rcInner.left;
	while (t.size() > 1 && WidthOf(dc, t) > room) t = t.substr(0, t.size() - (t.back() == '\x85' ? 2 : 1)) + "\x85";
	TextOutA(dc, c->m_rcInner.left, y + BaseLine(c->m_wideRow / 2, c->m_wideEm), t.data(), (int)t.size());
	SelectObject(dc, old);
	DeleteDC(dc);
	return 0;
}

void NameLetters(CListBox &l, const std::vector<std::unique_ptr<std::string>> &names, CEditBox *field, HFONT &font, int left)
{
	static Surface one(1, 1, 16);
	if (field && !field->m_hEdit) return;
	const int room = l.m_rcInner.right - l.m_rcInner.left;
	const std::string typed = field ? field->GetText() : std::string();
	for (int em = kNameMost;; em--) {
		HFONT f = MakeFontFromStrings(0x1f, 0x22, 0x23, 0x24, -em);
		HDC dc = CreateSurfaceDC(one);
		HGDIOBJ old = SelectObject(dc, (HGDIOBJ)f);
		int most = WidthOf(dc, typed);
		for (const auto &n : names) if (n) most = std::max(most, WidthOf(dc, *n));
		TEXTMETRICA tm;
		GetTextMetricsA(dc, &tm);
		SelectObject(dc, old);
		DeleteDC(dc);
		if (most > room && em > kNameLeast) { DeleteObject(f); continue; }
		if (em == l.m_wideEm && (font || !field)) { DeleteObject(f); return; }
		if (l.m_font) DeleteObject(l.m_font);
		l.m_font = f;
		l.m_wideEm = em;
		if (field) {
			HFONT was = font;
			font = MakeFontFromStrings(0x1f, 0x22, 0x23, 0x24, -em);
			SendMessageA(field->m_hEdit, WM_SETFONT, (WPARAM)font, 0);
			if (was) DeleteObject(was);
			EditSetTextTop(field->m_hEdit, BaseLine((field->m_rc.bottom - field->m_rc.top) / 2, em) - (int)tm.tmAscent, left);
		}
		if (CScreen *s = FW().Scr(l.m_nScreenId)) InvalidateRect(s->m_hWnd, &l.m_rc, 0);
		return;
	}
}

namespace {
// the four states of the plate, the black round it clear: as housing_art.cpp has it (Art::Load) and tools/HD1/make_hdui.py ("704P")
const Surface *Plates()
{
	static Surface up[4];
	if (up[0].HasPixels()) return up;
	Surface a;
	if (!a.Load("704B.RIM", FW().ScreensDir(), 0, 0, 1) || a.Width() != 4 * 147 || a.Height() != 31) return nullptr;
	for (int k = 0; k < 4; k++) {
		const int w = 147, h = 31;
		std::vector<int> px((size_t)w * h);
		for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) px[(size_t)(y * w + x)] = Raw(a, k * w + x, y);
		std::vector<std::pair<int, int>> todo;
		auto visit = [&](int x, int y) {
			if (x < 0 || y < 0 || x >= w || y >= h) return;
			int &p = px[(size_t)(y * w + x)];
			auto at = [&](int s) { const int c = p >> s & 31; return c * 255 / 31.0; };
			if (p == kClear || at(10) * .3 + at(5) * .6 + at(0) * .1 >= 24) return;
			p = kClear;
			todo.push_back({x, y});
		};
		for (int x = 0; x < w; x++) { visit(x, 0); visit(x, h - 1); }
		for (int y = 0; y < h; y++) { visit(0, y); visit(w - 1, y); }
		while (!todo.empty()) {
			const auto c = todo.back();
			todo.pop_back();
			visit(c.first - 1, c.second); visit(c.first + 1, c.second); visit(c.first, c.second - 1); visit(c.first, c.second + 1);
		}
		if (!up[k].Create(w, h, 16)) { up[0].Destroy(); return nullptr; }
		for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) *reinterpret_cast<uint16_t *>(up[k].PixelAddr(x, y)) = (uint16_t)px[(size_t)(y * w + x)];
	}
	return up;
}
} // namespace

bool PlateFaces(CButton &b, int w, int h, double zoom)
{
	const Surface *up = Plates();
	if (!up) return false;
	const int all = (int)std::ceil(kPlateW * zoom);
	if (all < w) return false;                                  // (its middle is only ever cut, never drawn out)
	// what is too much goes in many small cuts, all over the middle: the copper is brighter at one end than at the other, and one cut would show
	const int cuts = 16, from = w / 5, to = w - w / 5;
	for (int k = 0; k < 4; k++) {
		ShownPictures v;
		const RECT src{0, 0, up[k].Width(), up[k].Height()};
		for (int i = 0; i <= cuts; i++)
			Piece(v, up[k], src, -(all - w) * i / cuts, 0, RECT{i ? from + (to - from) * i / cuts : 0, 0, i < cuts ? from + (to - from) * (i + 1) / cuts : w, h}, zoom);
		Surface s;
		if (!Compose(s, w, h, nullptr, v)) return false;
		s.BuildMask(0xff0000);
		b.m_face[k] = s;
		b.m_mask[k].Destroy();
		b.m_mask[k] = Surface();
		b.m_pieces[k] = v;
	}
	b.bmp = Surface();
	return true;
}

int ButtonWidth(const CButton &b, int least, int em)
{
	const double handle = 8.5 * kButtonH / kPlateH;              // (as far as the engraved line)
	return std::max(least, TextWidth(b.m_label, em, 0x22) + (int)(2 * (14 + handle) + .5));
}

bool LargerButton(CButton &b, const RECT &r, int em)
{
	const int w = r.right - r.left, h = r.bottom - r.top;
	if (!PlateFaces(b, w, h, (double)h / kPlateH)) return false;
	b.SetRect(r);
	b.SetLabelFont(em);
	b.txt = POINT{w / 2, BaseLine(h / 2, em)};
	b.m_pressOff = POINT{2, 2};
	if (b.f2dd) b.CreateDisabled();
	b.Invalidate();
	return true;
}

bool LargerStrip(CButton &b, int cx, int cy, double zoom)
{
	const Surface &d = b.m_face[0];
	if (!b.m_disc.HasPixels()) { b.m_disc = d; b.m_discMask = b.m_mask[0].HasPixels() ? b.m_mask[0] : d.Mask() ? *d.Mask() : Surface(); }
	const Surface &s = b.m_disc, &a = b.m_discMask;             // (an alpha map, or 1 bit: set where nothing is)
	const bool bits = a.HasPixels() && a.Depth() == 1;
	if (!s.HasPixels()) return false;
	const int one = s.Width() / 4, w = (int)std::ceil(one * zoom), h = (int)std::ceil(s.Height() * zoom);
	for (int k = 0; k < 4; k++) {
		ShownPictures v;
		Piece(v, s, RECT{k * one, 0, (k + 1) * one, s.Height()}, 0, 0, RECT{0, 0, w, h}, zoom);
		Surface t;
		if (!Compose(t, w, h, nullptr, v)) return false;
		t.BuildMask(0xff0000);
		b.m_face[k] = t;
		b.m_mask[k] = Surface();
		if (a.HasPixels() && a.Width() == s.Width() && b.m_mask[k].Create(w, h, 8)) {   // the soft edge round it, enlarged like it
			b.m_mask[k].SetGrayPalette();
			for (int y = 0; y < h; y++)
				for (int x = 0; x < w; x++) {
					const double u = std::min(one - 1., std::max(0., (x + .5) / zoom - .5)), q = std::min(s.Height() - 1., std::max(0., (y + .5) / zoom - .5));
					const int i = std::min(one - 2, (int)u), j = std::min(s.Height() - 2, (int)q);
					auto at = [&](int i, int j) { const uint32_t v = a.RawPixel((uint32_t)(k * one + i), j); return bits ? v ? 0. : 255. : (double)(v & 255); };
					const double m = (at(i, j) * (i + 1 - u) + at(i + 1, j) * (u - i)) * (j + 1 - q) + (at(i, j + 1) * (i + 1 - u) + at(i + 1, j + 1) * (u - i)) * (q - j);
					*b.m_mask[k].PixelAddr(x, y) = (uint8_t)(m + .5);
				}
			for (ShownPicture &p : v) p.mask = true;
		}
		b.m_pieces[k] = v;
	}
	b.SetRect(RECT{cx - w / 2, cy - h / 2, cx - w / 2 + w, cy - h / 2 + h});
	b.bmp = Surface();
	if (b.f2dd) b.CreateDisabled();
	b.Invalidate();
	return true;
}

} // namespace wideframes
} // namespace pb
