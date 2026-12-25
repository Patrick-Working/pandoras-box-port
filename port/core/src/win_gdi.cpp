// win_gdi.cpp -- M5 part of pbwin (pb/win.h): pens, brushes, LineTo, FillRect and the USER32 rectangle helpers that the
// screen toolkit uses (CListBox::DrawScrollBar 0x504e70, CListBox::Draw 0x504ab0, CButton::Draw 0x501310, the edit
// control's background). Win32 rules (documented behaviour; the game's code does not show them) are marked "Win32".
#include <functional>
#include "pb/surface_gdi.h"
#include "pb/text_notes.h"
#include "win_internal.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <set>

namespace pbwin {

using namespace detail;

namespace {

struct GdiTable {
	std::set<GdiObject *> live;
	std::set<GdiObject *> pendingDelete;   // deleted while selected (Win32: freed when no DC holds it any more)
	HBRUSH__ stockBrush[6];
	HPEN__ stockPen[3];
	GdiTable()
	{
		const COLORREF bc[6] = {0xFFFFFF, 0xC0C0C0, 0x808080, 0x404040, 0x000000, 0};
		for (int i = 0; i < 6; i++) {
			stockBrush[i].kind = OBJ_BRUSH;
			stockBrush[i].stock = true;
			stockBrush[i].color = bc[i];
			stockBrush[i].null = i == NULL_BRUSH;
		}
		const COLORREF pc[3] = {0xFFFFFF, 0x000000, 0};
		for (int i = 0; i < 3; i++) {
			stockPen[i].kind = OBJ_PEN;
			stockPen[i].stock = true;
			stockPen[i].color = pc[i];
			stockPen[i].style = i == 2 ? PS_NULL : PS_SOLID;
		}
	}
};

GdiTable &G()
{
	static GdiTable t;
	return t;
}

HPEN PenOf(HDC dc) { return dc->pen ? static_cast<HPEN>(dc->pen) : &G().stockPen[BLACK_PEN - WHITE_PEN]; }
HBRUSH BrushOf(HDC dc) { return dc->brush ? static_cast<HBRUSH>(dc->brush) : &G().stockBrush[WHITE_BRUSH]; }

bool Selected(GdiObject *o)
{
	for (auto &dc : S().dcs)
		if (dc->pen == o || dc->brush == o) return true;
	return false;
}

void Free(GdiObject *o)
{
	G().live.erase(o);
	G().pendingDelete.erase(o);
	delete o;
}

// set one pixel (surface coordinates) when inside the DC's clip
struct Plotter {
	HDC dc;
	std::vector<RECT> clips;
	uint32_t value;
	pb::Region drawn;
	Plotter(HDC d, uint32_t pixel) : dc(d), value(pixel)
	{
		RECT whole{0, 0, d->surface.Width(), d->surface.Height()};
		if (d->clipped) {
			for (const RECT &r : d->clip.Rects()) {
				RECT i = pb::RectIntersect(r, whole);
				if (!pb::RectEmpty(i)) clips.push_back(i);
			}
		} else {
			clips.push_back(whole);
		}
	}
	void Plot(int x, int y)
	{
		for (const RECT &r : clips)
			if (x >= r.left && x < r.right && y >= r.top && y < r.bottom) {
				pb::gdi::WritePixel(dc->surface, x, y, value);
				drawn.Add(RECT{x, y, x + 1, y + 1});
				return;
			}
	}
	void Fill(RECT r)
	{
		for (const RECT &c : clips) {
			RECT i = pb::RectIntersect(r, c);
			if (pb::RectEmpty(i)) continue;
			for (int y = i.top; y < i.bottom; y++)
				for (int x = i.left; x < i.right; x++) pb::gdi::WritePixel(dc->surface, x, y, value);
			pb::textnotes::Wiped(dc->surface, i);
			drawn.Add(i);
		}
	}
	~Plotter()
	{
		if (dc->screen && !drawn.Empty()) MarkScreenDirty(drawn);
	}
};

} // namespace

static bool g_win98 = false;
void SetWin98TextRules(bool on)
{
	g_win98 = on;
	pb::gdi::SetWin98Brushes(on);
}
bool Win98TextRules() { return g_win98; }

uint32_t SolidPixel(const pb::Surface &s, COLORREF c)
{
	// Windows 98 (measured on the retail main menu: 11 text and pen colours, every channel): (c - 4) >> 3, 0 below 4
	auto ch = [](uint32_t v) { return v < 4 ? 0u : (v - 4) >> 3; };
	if (g_win98 && s.Depth() == 16)
		return ch(pb::RedOf(c)) << 10 | ch(pb::GreenOf(c)) << 5 | ch(pb::BlueOf(c));
	return pb::gdi::ColorToPixel(s, c);
}

HGDIOBJ SelectObjectPenBrush(HDC dc, HGDIOBJ obj)   // called by SelectObject (win_text.cpp)
{
	if (!obj->stock && !G().live.count(obj)) return nullptr;
	GdiObject *old;
	if (obj->kind == OBJ_PEN) {
		old = PenOf(dc);
		dc->pen = obj;
	} else {
		old = BrushOf(dc);
		dc->brush = obj;
	}
	if (G().pendingDelete.count(old) && !Selected(old)) {
		Free(old);
		return nullptr;   // PORT: the caller's previous object was already deleted
	}
	return old;
}

BOOL DeletePenBrush(HGDIOBJ obj)   // called by DeleteObject (win_text.cpp)
{
	if (!G().live.count(obj)) return 0;
	if (Selected(obj)) {
		G().pendingDelete.insert(obj);
		return 1;
	}
	Free(obj);
	return 1;
}

HPEN CreatePen(int style, int width, COLORREF color)
{
	HPEN p = new HPEN__();
	p->kind = OBJ_PEN;
	p->style = style;
	p->width = width;
	p->color = color & 0xFFFFFF;
	G().live.insert(p);
	return p;
}

HBRUSH CreateSolidBrush(COLORREF color)
{
	HBRUSH b = new HBRUSH__();
	b->kind = OBJ_BRUSH;
	b->color = color & 0xFFFFFF;
	G().live.insert(b);
	return b;
}

HGDIOBJ GetStockGdiObject(int index)
{
	if (index >= WHITE_BRUSH && index <= NULL_BRUSH) return &G().stockBrush[index];
	if (index >= WHITE_PEN && index <= NULL_PEN) return &G().stockPen[index - WHITE_PEN];
	return nullptr;
}

// GDI1 (docs/GDI_M1.md): one segment of the DC's pen into the Plotter: width 1 by rule 2 (pb::gdi::ThinSegment: the end point left out),
// width >= 2 by rule 1 (pb::gdi::WideSegment: the square's sweep, both ends covered). Logical coordinates + the DC's origin.
static void PenSegment(HDC dc, Plotter &pl, int width, int x0, int y0, int x1, int y1)
{
	int ox = dc->origin.x, oy = dc->origin.y;
	if (width <= 1)
		pb::gdi::ThinSegment(x0, y0, x1, y1, [&](int x, int y) { pl.Plot(x + ox, y + oy); });
	else
		pb::gdi::WideSegment(x0, y0, x1, y1, width, [&](int a, int b, int y) { pl.Fill(RECT{a + ox, y + oy, b + ox, y + oy + 1}); });
}

// Win32: LineTo draws from the current position to (x, y), then moves there. GDI1: the pixels are Windows 98's (rule 2 for width 1: the
// end point left out; rule 1 for a wider pen, MEASURED for width 2: docs/GDI_M1.md; was a Bresenham in the call's direction, every pen
// one pixel wide).
BOOL LineTo(HDC dc, int x, int y)
{
	if (!dc) return 0;
	HPEN pen = PenOf(dc);
	int x0 = dc->cp.x, y0 = dc->cp.y;
	dc->cp.x = x;
	dc->cp.y = y;
	if (pen->style == PS_NULL || !dc->surface.HasPixels()) return 1;
	Plotter pl(dc, SolidPixel(dc->surface, pen->color));
	PenSegment(dc, pl, pen->width, x0, y0, x, y);
	return 1;
}

// M28 (PORT28) / GDI1: Polyline, every segment from point i to point i + 1 by the pen's rule (width 1: rule 2, each segment's end point left
// out; width >= 2: rule 1, the square's sweep: docs/GDI_M1.md; PORT28's quad rule with the 2 x 2 vertex pixels, equal to it on 0 / 45 / 90
// degree segments and 1 - 8 px off per scaled hole elsewhere, is replaced). Width 2 is the game's only wide pen here (CChains::DrawOutline
// 0x570d00 / 0x5710a0: Image Hole's outlines and its scaled holes' masks); other widths sweep half side width / 2 (PORT: not measured).
BOOL Polyline(HDC dc, const POINT *pts, int n)
{
	if (!dc || !pts || n < 2) return 0;
	HPEN pen = PenOf(dc);
	if (pen->style == PS_NULL || !dc->surface.HasPixels()) return 1;
	Plotter pl(dc, SolidPixel(dc->surface, pen->color));
	for (int i = 0; i + 1 < n; i++) PenSegment(dc, pl, pen->width, pts[i].x, pts[i].y, pts[i + 1].x, pts[i + 1].y);
	return 1;
}

int FillRect(HDC dc, const RECT *r, HBRUSH b)
{
	if (!dc || !r || !b) return 0;
	if (b->null || !dc->surface.HasPixels()) return 1;
	// Windows 98 dithered solid brushes on 16-bit surfaces (pb::gdi::BrushPixel, measured); Windows 10 rules: channel >> 3.
	// A DC on the frame surface stands for the display (the edit control): exact colours are not dithered there.
	Plotter pl(dc, pb::gdi::ColorToPixel(dc->surface, b->color));
	RECT fr{r->left + dc->origin.x, r->top + dc->origin.y, r->right + dc->origin.x, r->bottom + dc->origin.y};
	if (pb::gdi::Win98Brushes() && dc->surface.Depth() == 16) {
		for (const RECT &c : pl.clips) {
			RECT i = pb::RectIntersect(fr, c);
			if (pb::RectEmpty(i)) continue;
			for (int y = i.top; y < i.bottom; y++)
				for (int x = i.left; x < i.right; x++)
					// (M9: the dither pattern starts at the DC's window origin, Windows' default brush origin: the retail Save
					// dialog's name box, E02)
					pb::gdi::WritePixel(dc->surface, x, y, pb::gdi::BrushPixel(dc->surface, x - dc->origin.x, y - dc->origin.y, b->color, dc->screen));
			pb::textnotes::Wiped(dc->surface, i);
			pl.drawn.Add(i);
		}
		return 1;
	}
	pl.Fill(fr);
	return 1;
}

// USER32 FrameRect (Win32: a one-unit border inside the rectangle, drawn with the brush; an empty rectangle draws nothing): the four strips
// through FillRect (its brush rules). GDI1: moved here from jessestrips.cpp (M35's FrameRectB, DrawRubberBandFrame 0x4b6bd0).
int FrameRect(HDC dc, const RECT *rc, HBRUSH br)
{
	if (!dc || !rc || !br) return 0;
	if (rc->right <= rc->left || rc->bottom <= rc->top) return 1;
	RECT s[4] = {{rc->left, rc->top, rc->right, rc->top + 1}, {rc->left, rc->bottom - 1, rc->right, rc->bottom},
	             {rc->left, rc->top, rc->left + 1, rc->bottom}, {rc->right - 1, rc->top, rc->right, rc->bottom}};
	for (const RECT &r : s) FillRect(dc, &r, br);
	return 1;
}

// Win32: the outline with the pen (width 1: the rectangle's outer pixels, right / bottom excluded) and the inside with
// the brush. GDI1: a pen of width 2 draws the same four lines through (l, t) .. (r - 1, b - 1) by rule 1 (MEASURED by PORT-JS2,
// docs/PORT_M35.md, with the NULL brush: Jesse's Strips' DrawPieceFrame); the brush's inside with a wide pen is not measured (PORT: as
// for width 1)
BOOL Rectangle(HDC dc, int l, int t, int r, int b)
{
	if (!dc) return 0;
	if (r - l < 2 || b - t < 2) return 1;
	HBRUSH br = BrushOf(dc);
	if (!br->null) {
		RECT in{l + 1, t + 1, r - 1, b - 1};
		FillRect(dc, &in, br);
	}
	POINT keep = dc->cp;
	MoveToEx(dc, l, t, nullptr);
	LineTo(dc, r - 1, t);
	LineTo(dc, r - 1, b - 1);
	LineTo(dc, l, b - 1);
	LineTo(dc, l, t);
	dc->cp = keep;
	return 1;
}

// M8 (Rotascope's black disc 0x4ef120, the only Ellipse of the game): a circle of an odd square box (l, t) - (r, b) is the
// midpoint circle of radius (r - l - 1) / 2 around the middle pixel (decision 1 - r, 8-way symmetric), every row filled
// between its extreme points: the retail Rotascope pictures fit this exactly (radius 199: 0 extra and 0 missing pixels
// among 13,741 uncovered pixels around the disc; a true circle of radius 199.5 had 91 extra). Other boxes: the pixels whose
// centres lie in the inscribed ellipse (PORT: not measured; the game never draws one). The outline (inside pixels with a
// 4-neighbour outside) gets the pen, the rest the brush.
BOOL Ellipse(HDC dc, int l, int t, int r, int b)
{
	if (!dc) return 0;
	if (r - l < 1 || b - t < 1 || !dc->surface.HasPixels()) return 1;
	HBRUSH br = BrushOf(dc);
	HPEN pen = PenOf(dc);
	std::function<bool(int, int)> inside;
	std::vector<int> ext;
	int cxi = l + (r - l - 1) / 2, cyi = t + (b - t - 1) / 2;
	if (r - l == b - t && ((r - l) & 1)) {
		int rad = (r - l - 1) / 2;
		ext.assign((size_t)(2 * rad + 1), -1);
		auto put = [&](int x, int y) {
			for (int k = 0; k < 2; k++) {
				int a = k ? y : x, c = k ? x : y;
				for (int sgn = -1; sgn <= 1; sgn += 2) {
					int row = sgn * c + rad;
					if (row >= 0 && row < (int)ext.size() && ext[(size_t)row] < a) ext[(size_t)row] = a;
				}
			}
		};
		int x = 0, y = rad, d = 1 - rad;
		while (x <= y) {
			put(x, y);
			if (d < 0) d += 2 * x + 3;
			else { d += 2 * (x - y) + 5; y--; }
			x++;
		}
		const std::vector<int> *e = &ext;
		inside = [e, rad, cxi, cyi](int px, int py) {
			int row = py - cyi + rad;
			return row >= 0 && row < (int)e->size() && std::abs(px - cxi) <= (*e)[(size_t)row];
		};
	} else {
		double cx = (l + r - 1) / 2.0, cy = (t + b - 1) / 2.0, ax = (r - l - 1) / 2.0, ay = (b - t - 1) / 2.0;
		inside = [=](int x, int y) {
			if (x < l || x >= r || y < t || y >= b) return false;
			double u = ax > 0 ? (x - cx) / ax : 0.0, v = ay > 0 ? (y - cy) / ay : 0.0;
			return u * u + v * v <= 1.0 + 1e-9;
		};
	}
	Plotter pp(dc, SolidPixel(dc->surface, pen->color));
	Plotter pbr(dc, SolidPixel(dc->surface, br->color));
	int ox = dc->origin.x, oy = dc->origin.y;
	if (pen->style != PS_NULL && !br->null && SolidPixel(dc->surface, pen->color) == SolidPixel(dc->surface, br->color)) {
		// one colour (Rotascope's black disc): each row's run of inside pixels in one fill (the per-pixel path below
		// tracks every pixel in the drawn region: slow for a disc of 200 000 pixels)
		for (int y = t; y < b; y++) {
			int x = l;
			while (x < r) {
				while (x < r && !inside(x, y)) x++;
				int x0 = x;
				while (x < r && inside(x, y)) x++;
				if (x > x0) pbr.Fill(RECT{x0 + ox, y + oy, x + ox, y + oy + 1});
			}
		}
		return 1;
	}
	for (int y = t; y < b; y++)
		for (int x = l; x < r; x++) {
			if (!inside(x, y)) continue;
			bool edge = !inside(x - 1, y) || !inside(x + 1, y) || !inside(x, y - 1) || !inside(x, y + 1);
			if (edge && pen->style != PS_NULL) pp.Plot(x + ox, y + oy);
			else if (!br->null) pbr.Plot(x + ox, y + oy);
		}
	return 1;
}

// ---------------------------------------------------------------- rectangles (USER32)
BOOL IntersectRect(RECT *dst, const RECT *a, const RECT *b)
{
	RECT r{std::max(a->left, b->left), std::max(a->top, b->top), std::min(a->right, b->right), std::min(a->bottom, b->bottom)};
	if (r.left >= r.right || r.top >= r.bottom) {   // Win32: an empty result is set to all zeros
		*dst = RECT{};
		return 0;
	}
	*dst = r;
	return 1;
}

BOOL UnionRect(RECT *dst, const RECT *a, const RECT *b)
{
	bool ea = IsRectEmpty(a), eb = IsRectEmpty(b);
	if (ea && eb) { *dst = RECT{}; return 0; }
	if (ea) { *dst = *b; return 1; }
	if (eb) { *dst = *a; return 1; }
	*dst = RECT{std::min(a->left, b->left), std::min(a->top, b->top), std::max(a->right, b->right), std::max(a->bottom, b->bottom)};
	return 1;
}

BOOL InflateRect(RECT *r, int dx, int dy)
{
	r->left -= dx; r->right += dx; r->top -= dy; r->bottom += dy;
	return 1;
}

BOOL OffsetRect(RECT *r, int dx, int dy)
{
	r->left += dx; r->right += dx; r->top += dy; r->bottom += dy;
	return 1;
}

BOOL PtInRect(const RECT *r, POINT p)   // Win32: left / top inside, right / bottom outside
{
	return p.x >= r->left && p.x < r->right && p.y >= r->top && p.y < r->bottom;
}

BOOL CopyRect(RECT *dst, const RECT *src) { *dst = *src; return 1; }
BOOL SetRect(RECT *r, int l, int t, int rr, int b) { *r = RECT{l, t, rr, b}; return 1; }
BOOL SetRectEmpty(RECT *r) { *r = RECT{}; return 1; }
BOOL IsRectEmpty(const RECT *r) { return r->left >= r->right || r->top >= r->bottom; }
BOOL EqualRect(const RECT *a, const RECT *b)
{
	return a->left == b->left && a->top == b->top && a->right == b->right && a->bottom == b->bottom;
}

DWORD GetSysColor(int index)
{
	switch (index) {   // Windows 98 "Windows Standard" colour scheme
	case COLOR_WINDOW: return 0xFFFFFF;
	case COLOR_WINDOWTEXT: return 0x000000;
	case COLOR_HIGHLIGHT: return 0x800000;        // RGB(0, 0, 128)
	case COLOR_HIGHLIGHTTEXT: return 0xFFFFFF;
	case COLOR_GRAYTEXT: return 0x808080;
	default: return 0xC0C0C0;
	}
}

} // namespace pbwin
