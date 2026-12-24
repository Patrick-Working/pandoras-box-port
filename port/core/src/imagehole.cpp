// imagehole.cpp -- M27 (PORT27): CImageHoleObject, the Image Hole puzzle (pb/imagehole.h; src_tu/tu076_imagehole.cpp, tu077_imagehole.cpp)
// and the part of CChains the rules read. M28 (PORT28): the drawing and the region outlines (docs/PORT_M28.md). Every function names the exe's address; "PORT:" marks a deviation; "FLOAT:" says which values
// the exe keeps in an x87 register (53 bits: double here) and which it stores (float here).
#include "pb/imagehole.h"
#include "pb/media.h"
#include "pb/evlog.h"
#include "pb/multi.h"
#include "pb/surface_gdi.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace pb {
namespace ih {

using namespace pbwin;

namespace {
inline int FtoL(double v) { return (int)(int64_t)v; }   // __ftol 0x535f0c: truncation toward zero

const float kOne = 1.0f;          // 0x586028
const float kMargin = 0.1f;       // IH_MARGIN 0x58a060
const float kSelectBoost = 0.2f;  // IH_SELECT_BOOST 0x58a064
const float kSpeedStep = 3.0f;    // IH_SPEED_STEP 0x58a068
const float kRate = 12.0f;        // IH_PING_RATE / IH_STRIKE_RATE 0x58a074 / 0x58a078
const float kPad = 2.0f;          // IH_REGION_PAD 0x58a07c
const float kLockStep = 0.25f;    // IH_LOCK_STEP 0x58a080
const float kFieldW = 648.0f;     // IH_FIELD_W 0x58a084
const POINT kTipPos{13, 15};      // g_005bd8d0 / g_005bd868
const char *const kFile = "puzzle.imh";   // g_005bd8c8
// the rectangles of TU 77's statics (PbRect l, t, r, b)
const RECT kStrikeIcon{0x2e1, 0x15c, 0x320, 0x18d};    // g_005bd8e0 (0x802)
const RECT kStrikeHoles{0x2e4, 0x194, 0x31c, 0x1a2};   // g_005bd8f8 (0x803)
const RECT kPeg1{0x2e3, 0x194, 0x2f3, 0x1a6};          // g_005bd8b0 (0x804)
const RECT kPeg2{0x2f8, 0x194, 0x308, 0x1a6};          // g_005bd8a0 (0x805)
const RECT kPeg3{0x30d, 0x194, 0x31f, 0x1a6};          // g_005bd890 (0x806)
const RECT kSlow{0x2ec, 0x1ad, 0x314, 0x1cc};          // g_005bd880 (0xa28)
const RECT kNormal{0x2ec, 0x1dc, 0x314, 0x1fb};        // g_005bd908 (0xa29)
const RECT kFast{0x2ec, 0x20b, 0x314, 0x22a};          // g_005bd918 (0xa2a)
// the lesson's transitions g_005addf0[state * 4 + event] (.data of the exe, read with build/PORT27/tools/peek.py)
const int kLesson[20] = {1, 0, 0, 0, 1, 2, 1, 1, 5, 5, 4, 3, 5, 5, 4, 5, 5, 5, 5, 3};

bool LangText(uint32_t id, std::string &out)   // CStr::LoadString(id, m_hStrings): the language module; false when absent
{
	out.clear();
	const StringTables *t = FW().strings;
	return t && t->Get(StringModule::Lang, id, out);
}

CButton *FindButton(unsigned key)   // the registry lookup + dynamic_cast<CButton *> (FindButton / FindButtonF of TU 77)
{
	CScreenObject *o = FW().Obj(key);
	return o && o->Type() == 1 ? static_cast<CButton *>(o) : nullptr;
}

void SetDisabled(unsigned key, bool d)   // CButton::SetDisabled 0x42faf0 (PORT: a missing button is skipped; the exe dereferenced it)
{
	if (CButton *b = FindButton(key)) {
		if (d) b->Disable();
		else b->Enable();
	}
}

void InvalidateRects(HWND h, const std::vector<Rect> &rgn)   // InvalidateRgn(h, rgn, 0): the union of the rectangles
{
	for (const Rect &r : rgn) {
		if (r.right <= r.left || r.bottom <= r.top) continue;
		RECT x{r.left, r.top, r.right, r.bottom};
		InvalidateRect(h, &x, 0);
	}
}

Rect Inflate(Rect r, int d) { r.left -= d; r.top -= d; r.right += d; r.bottom += d; return r; }

uint32_t U32At(const std::vector<uint8_t> &b, size_t o) { return (uint32_t)b[o] | (uint32_t)b[o + 1] << 8 | (uint32_t)b[o + 2] << 16 | (uint32_t)b[o + 3] << 24; }
float F32At(const std::vector<uint8_t> &b, size_t o) { uint32_t v = U32At(b, o); float f; std::memcpy(&f, &v, 4); return f; }
void PutU32(std::vector<uint8_t> &b, uint32_t v) { for (int i = 0; i < 4; i++) b.push_back((uint8_t)(v >> (8 * i))); }
void PutF32(std::vector<uint8_t> &b, float f) { uint32_t v; std::memcpy(&v, &f, 4); PutU32(b, v); }

bool InClip(const std::vector<Rect> *clip, int x, int y)
{
	if (!clip) return true;
	for (const Rect &r : *clip)
		if (x >= r.left && x < r.right && y >= r.top && y < r.bottom) return true;
	return false;
}
} // namespace

// M28: BltMaskedXor 0x481990 (src_tu/tu046_dibsurface.cpp: SetBkColor white, SetTextColor black; BitBlt SRCINVERT the picture, SRCAND
// the hole's 1-bit mask, SRCINVERT the picture again) as PaintHoles 0x4aeae0 / LockHole 0x4aa690 / PaintFieldDev 0x4abae0 call it: the
// picture at (x, y) through the mask at (0, 0), size w x h. The mono mask's 0 becomes the text colour black (AND 0), its 1 the background
// white (AND all ones): (d ^ s) & 0 ^ s = s where the mask is 0, (d ^ s) ^ s = d where it is 1: the picture's own pixels through the hole,
// bit for bit. CLIP: the region selected into the back buffer's DC by the caller (PaintHoles: SelectObject(dc, rg); LockHole: rgn); null
// = none. PORT: a source pixel outside the picture is not drawn (never met: the bounce keeps every hole inside the 648 x 540 field)
void ImageHoleObject::BlitHole(int x, int y, int w, int h, const Surface *mask, const std::vector<Rect> *clip)
{
	Surface &dst = m_work, &src = m_picture;
	if (!dst.HasPixels() || !src.HasPixels() || !mask || !mask->HasPixels()) return;
	if (dst.Depth() != 16 || src.Depth() != 16 || mask->Depth() != 1) return;
	for (int j = 0; j < h && j < mask->Height(); j++) {
		int yy = y + j;
		if (yy < 0 || yy >= dst.Height() || yy >= src.Height()) continue;
		const uint8_t *mr = mask->Lock() + (int64_t)mask->Pitch() * j;
		uint16_t *dr = (uint16_t *)(dst.Lock() + (int64_t)dst.Pitch() * yy);
		const uint16_t *sr = (const uint16_t *)(src.Lock() + (int64_t)src.Pitch() * yy);
		for (int i = 0; i < w && i < mask->Width(); i++) {
			int xx = x + i;
			if (xx < 0 || xx >= dst.Width() || xx >= src.Width()) continue;
			if ((mr[i >> 3] >> (~i & 7)) & 1) continue;
			if (!InClip(clip, xx, yy)) continue;
			dr[xx] = sr[xx];
		}
	}
}

// M28: the field's brush (InitPuzzle's CreateSolidBrush(colour), selected into the back buffer's DC) as CDIBSurface::FillRect and
// GDI1 begin
// PaintRgn put it on the 16-bit DIB: Windows 98's dithered brush.
// PORT28's local level table and low end (MEASURED level by level on row 1 0x5454a9, row 13 0x454545, Madrid 3 0x0392de: the
// levels 7 (0,0) (2,2) and 6 (0,2) (2,0) [row 1 red r 1, Madrid green r 2], 5 (1,1) (3,3) [Madrid blue r 3], 4 (1,3) (3,1) [row 1 green /
// blue r 4], 3 (1,0) (3,2) [row 13 r 5], 2 (1,2) (3,0) [Madrid red r 6]; 1 / 0 chosen) are the port's shared brush now (pb::gdi::BrushPixel,
// surface_gdi.cpp: docs/GDI_M1.md rule 4, the same table; its low end h = 1 -> 1 at every cell, which this field never showed with r > 0);
// the local copy is deleted.
void ImageHoleObject::FieldFill(const Rect &r)
{
	Surface &s = m_work;
	if (!s.HasPixels()) return;
	int x0 = std::max(r.left, 0), y0 = std::max(r.top, 0), x1 = std::min(r.right, s.Width()), y1 = std::min(r.bottom, s.Height());
	for (int y = y0; y < y1; y++)
		for (int x = x0; x < x1; x++) gdi::WritePixel(s, x, y, gdi::BrushPixel(s, x, y, m_header.colour, false));
}
// GDI1 end

// ================================================================ CChains
void Chains::Clear()   // 0x570c80
{
	rows.clear();
	bb.clear();
	outline.clear();
}

int Chains::GetKeyAt(int idx) const   // 0x570cb0
{
	int i = 0;
	for (auto &e : bb) {
		if (i == idx) return (int)e.first;
		i++;
	}
	return -1;
}

namespace {
// NextColor 0x572a50: the first x >= X of row Y whose colour differs from *color (the colour set), else the width. 8 bit: the palette
// entry as (B << 16 | G << 8 | R) = a COLORREF; 24 bit: (p0 * 256 + p1) * 256 + p2 (B, G, R); other depths: the width at once
unsigned NextColor(const Surface &s, unsigned x, int y, int *color)
{
	const uint8_t *row = s.Lock() + (int64_t)s.Pitch() * y;
	unsigned w = (unsigned)s.Width();
	switch (s.Depth()) {
	case 8:
		for (unsigned i = x; i < w; i++) {
			uint32_t q = s.Data().colors[row[i]];   // RGBQUAD as B | G << 8 | R << 16
			int c = (int)(((q & 0xff) << 16) | (q & 0xff00) | ((q >> 16) & 0xff));
			if (c != *color) { *color = c; return i; }
		}
		break;
	case 24:
		for (; x < w; x++) {
			const uint8_t *p = row + x * 3;
			int c = (p[0] * 256 + p[1]) * 256 + p[2];
			if (c != *color) { *color = c; return x; }
		}
		break;
	}
	return w;
}
} // namespace

bool Chains::Build(const Surface &src, ColorRef background)   // 0x5712a0
{
	// ScanRegions 0x571300: per row, every run of a colour other than the background becomes a span of rows[colour][y]
	if (!src.HasPixels()) return false;
	int bg = (int)background;
	for (int y = 0; y < src.Height(); y++) {
		unsigned x = 0;
		Span span;
		span.lo = 0.0;
		int cur = bg;
		bool in = false;
		while (x != (unsigned)src.Width()) {
			int prev = cur;
			x = NextColor(src, x, y, &cur);
			if (prev == bg) {
				span.lo = x;
				in = true;
			} else if (in) {
				span.hi = (double)x - 1;
				rows[prev][y].push_back(span);
				if (cur != bg) span.lo = x;
				else in = false;
			} else {
				in = true;
				span.lo = x;
			}
		}
	}
	// FBWalk::Trace 0x571a10 per colour (M28; it returns 1 on every path, so Build never fails there)
	for (auto &e : rows)
		if (!Trace(e.first)) return false;
	// ComputeBounds 0x571830: the box of every colour's runs (the row numbers, the runs' ends as ints)
	for (auto &e : rows) {
		int minX = 0x7fffffff, maxX = (int)0x80000000, minRow = 0x7fffffff, maxRow = (int)0x80000000;
		for (auto &r : e.second) {
			if (r.second.empty()) continue;
			int row = r.first;
			if (row < minRow) minRow = row;
			if (row > maxRow) maxRow = row;
			for (const Span &p : r.second) {
				if ((double)minX > p.lo) minX = FtoL(p.lo);
				if ((double)maxX < p.hi) maxX = FtoL(p.hi);
			}
		}
		Rect &b = bb[(uint32_t)e.first];
		b.left = minX;
		b.top = minRow;
		b.right = maxX;
		b.bottom = maxRow;
		// the outline's start relative to the box's centre: pos - (w >> 1, h >> 1), then - the box's top-left (doubles, exact)
		Outline &o = outline[(uint32_t)e.first];
		int w = b.right - b.left, h = b.bottom - b.top;
		o.px = o.px - (double)(w >> 1);
		o.py = o.py - (double)(h >> 1);
		o.px -= (double)b.left;
		o.py -= (double)b.top;
	}
	RunLengthEncode();
	return !rows.empty();   // rows.size() (0 = failure for the caller)
}

namespace {
using Row = std::vector<Span>;
using Rows = std::map<int, std::vector<Span>>;
const Row *FindRow(const Rows &r, int y) { auto it = r.find(y); return it == r.end() ? nullptr : &it->second; }

const Span *SpanAt(int a, int b, int row, const Rows &r)   // 0x572670: the first run of ROW holding a or b
{
	const Row *sp = FindRow(r, row);
	if (!sp) return nullptr;
	for (const Span &s : *sp) {
		if ((double)a >= s.lo && (double)a <= s.hi) return &s;
		if ((double)b >= s.lo && (double)b <= s.hi) return &s;
	}
	return nullptr;
}

// 0x572490: S found on the next row; the run of ROW (PT's row) left of PT (up) / right of PT (down) when S reaches it
const Span *Bridge(const Span *s, const Span *pt, int row, const Rows &r, bool up)
{
	if (!s) return nullptr;
	const Row *sp = FindRow(r, row);
	if (!sp) return nullptr;
	size_t idx = 0;
	while (idx < sp->size() && (*sp)[idx].lo != pt->lo) idx++;
	if (up) {
		if (idx == 0) return nullptr;
		const Span &prev = (*sp)[idx - 1];
		return s->lo <= prev.hi ? &prev : nullptr;
	}
	if (idx + 1 >= sp->size()) return nullptr;   // (idx == size - 1; PORT: idx == size, never met (pt is on its row), read past the end in the exe)
	const Span &next = (*sp)[idx + 1];
	return s->hi < next.lo ? nullptr : &next;
}

const Span *RunEndingIn(int a, int b, int row, const Rows &r)   // 0x5725a0: for x = b down to a + 1, the last run of ROW whose hi == x
{
	const Row *sp = FindRow(r, row);
	if (!sp) return nullptr;
	for (int x = b; x != a; x--)
		for (size_t i = sp->size(); i-- > 0;)
			if ((double)x == (*sp)[i].hi) return &(*sp)[i];
	return nullptr;
}
} // namespace

bool Chains::Trace(int colour)   // FBWalk::Trace 0x571a10
{
	// The walk around the colour's region from the first run of its first row, clockwise (up: the left side, rows going up; down: the
	// right side), one step (1, dir) per pixel move; read in the exe's instructions (build/PORT28/STATE.md). The runs' ends are whole
	// numbers held as doubles: the compares are exact. VB's +0 gets the key (a dword in its first double: not read again), +8 the start.
	const Rows &r = rows[colour];
	Outline &o = outline[(uint32_t)colour];
	o.steps.clear();
	if (r.empty() || r.begin()->second.empty()) return true;   // (not met: every row ScanRegions makes has a run)
	const Span *pt = &r.begin()->second[0];
	int x0 = FtoL(pt->lo), y0 = r.begin()->first;
	o.px = (double)x0;
	o.py = (double)y0;
	int curx = x0, cury = y0;
	bool up = true;
	auto emit = [&](int d) { o.steps.push_back({1, d}); };
	for (long guard = 0;; guard++) {
		if (guard > 50000000L) return false;   // PORT: the exe has no limit (it never loops for ever on the disc's 250 regions)
		if (up) {
			int ny = cury - 1;
			const Span *A = SpanAt(curx - 1, curx, ny, r);
			const Span *B = Bridge(A, pt, cury, r, true);
			if (B) {
				up = false;
				emit(7);
				for (int n = curx - 1; (double)n != B->hi + 1.0; n--) emit(6);
				emit(5);
				pt = B;
				curx = FtoL(B->hi);
			} else if (A) {
				if ((double)curx == A->lo) emit(0);
				else {
					emit(7);
					for (int n = curx - 1; (double)n != A->lo; n--) emit(6);
				}
				pt = A;
				curx = FtoL(A->lo);
				cury = ny;
			} else {
				int e = FtoL(pt->hi + 1.0);
				const Span *C = nullptr;
				if (const Row *sp = FindRow(r, ny))
					for (int x = curx; x != e && !C; x++)
						for (const Span &s : *sp)
							if ((double)x == s.lo) { C = &s; break; }
				const Span *R = Bridge(C, pt, cury, r, true);
				if (!R && C) {
					int n = FtoL(pt->lo);
					if (C->lo <= pt->hi) { for (; (double)n != C->lo - 1.0; n++) emit(2); }
					else { for (; (double)n != pt->hi; n++) emit(2); }
					emit(1);
					pt = C;
					curx = FtoL(C->lo);
					cury = ny;
				} else {
					for (int n = FtoL(pt->lo); (double)n != pt->hi; n++) emit(2);
					curx = FtoL(pt->hi);
					up = false;
				}
			}
		} else {
			int ny = cury + 1;
			const Span *A = SpanAt(curx, curx + 1, ny, r);
			const Span *B = Bridge(A, pt, cury, r, false);
			if (B) {
				up = true;
				emit(3);
				for (int n = curx + 1; (double)n != B->lo - 1.0; n++) emit(2);
				emit(1);
				pt = B;
				curx = FtoL(B->lo);
			} else if (A) {
				if ((double)curx == A->hi) emit(4);
				else {
					emit(3);
					for (int n = curx + 1; (double)n != A->hi; n++) emit(2);
				}
				pt = A;
				curx = FtoL(A->hi);
				cury = ny;
			} else {
				const Span *C = RunEndingIn(FtoL(pt->lo - 1.0), curx, ny, r);
				const Span *R = Bridge(C, pt, cury, r, false);
				if (R) {
					// (nothing changes: the exe goes round again; not met on the disc)
				} else if (C) {
					int n = FtoL(pt->hi);
					if (pt->lo <= C->hi) { for (; (double)n != C->hi + 1.0; n--) emit(6); }
					else { for (; (double)n != pt->lo; n--) emit(6); }
					emit(5);
					pt = C;
					curx = FtoL(C->hi);
					cury = ny;
				} else {
					for (int n = FtoL(pt->hi); (double)n != pt->lo; n--) emit(6);
					curx = FtoL(pt->lo);
					up = true;
				}
			}
		}
		if (curx == x0 && cury == y0 && up) return true;
	}
}

void Chains::RunLengthEncode()   // 0x572bd0: every chain's steps merged into (count, dir) runs of equal (len, dir)
{
	for (auto &e : outline) {
		std::vector<std::pair<int, int>> tmp = e.second.steps, &dst = e.second.steps;
		dst.clear();
		if (tmp.empty()) continue;   // PORT: the exe read the first step of an empty vector (never: every chain has steps)
		std::pair<int, int> prev = tmp[0];
		int cnt = 0;
		for (const auto &p : tmp) {
			if (prev == p) cnt++;
			else {
				dst.push_back({cnt, prev.second});
				prev = p;
				cnt = 1;
			}
		}
		dst.push_back({cnt, prev.second});
	}
}

void Chains::DrawOutline(double px, double py, uint32_t key, ColorRef colour, Surface *s, int width, double scale, const std::vector<Rect> *clip)
{
	if (key == 0xffffffffu || !s || !s->HasPixels()) return;
	std::vector<POINT> apt;
	if (!OutlinePoints(px, py, key, scale, apt)) return;
	HDC dc = CreateSurfaceDC(*s);
	if (clip) {
		dc->clipped = true;
		for (const Rect &c : *clip)
			if (c.right > c.left && c.bottom > c.top) dc->clip.Add(c);
	}
	HPEN pen = CreatePen(PS_SOLID, width, colour);
	HGDIOBJ old = SelectObject(dc, pen);
	Polyline(dc, apt.data(), (int)apt.size());
	SelectObject(dc, old);
	DeleteObject(pen);
	DeleteDC(dc);
}

bool Chains::OutlinePoints(double px, double py, uint32_t key, double scale, std::vector<POINT> &apt) const
{
	auto it = outline.find(key);
	if (key == 0xffffffffu || it == outline.end()) return false;   // PORT: the exe read the map's end node (never: every key is a region)
	const Outline &o = it->second;
	apt.clear();
	apt.reserve(o.steps.size() + 2);
	if (scale == 1.0) {   // DrawOutline1 0x5710a0: pos += the start; whole steps
		px += o.px;
		py += o.py;
		int x = FtoL(px), y = FtoL(py);
		apt.push_back(POINT{x, y});
		static const int kDx[8] = {0, 1, 1, 1, 0, -1, -1, -1}, kDy[8] = {-1, -1, 0, 1, 1, 1, 0, -1};
		for (const auto &st : o.steps) {
			x += kDx[st.second & 7] * st.first;
			y += kDy[st.second & 7] * st.first;
			apt.push_back(POINT{x, y});
		}
		apt.push_back(POINT{FtoL(px), FtoL(py)});
	} else {
		// 0x570d00 with angle 0 (cos 1, sin 0): FLOAT: everything in doubles (the x87 at 53 bits; the rotation's products by 1 and 0 are
		// exact), the start (v rotated, times the scale) added to the centre, then each step's (dx * cos - dy * sin) * scale added to the
		// running x / y; every point truncated (__ftol)
		const double cs = 1.0, sn = 0.0;
		double vx = o.px, vy = o.py;
		double ty = vx * sn + vy * cs;
		double tx = (vx * cs - vy * sn) * scale;
		px += tx;
		py += ty * scale;
		double x = px, y = py;
		apt.push_back(POINT{FtoL(px), FtoL(y)});
		for (const auto &st : o.steps) {
			double l = (double)(unsigned)st.first, lc = l * -1.0, dx = 0, dy = 0;
			switch (st.second) {
			case 0: dx = 0.0; dy = lc; break;
			case 1: dx = l; dy = lc; break;
			case 2: dx = l; dy = 0.0; break;
			case 3: dx = l; dy = l; break;
			case 4: dx = 0.0; dy = l; break;
			case 5: dx = lc; dy = l; break;
			case 6: dx = lc; dy = 0.0; break;
			case 7: dx = lc; dy = lc; break;
			}
			x += (dx * cs - dy * sn) * scale;
			y += (dx * sn + dy * cs) * scale;
			apt.push_back(POINT{FtoL(x), FtoL(y)});
		}
		apt.push_back(POINT{FtoL(px), FtoL(py)});
	}
	return true;
}

void Chains::DrawFilled0(double px, double py, uint32_t key, Surface *mask)   // 0x572860 (colour 0)
{
	if (key == 0xffffffffu || !mask) return;
	Rect &b = bb[key];
	double cx = 0.0 - (double)b.left + px, cy = 0.0 - (double)b.top + py;
	int w = b.right - b.left, h = b.bottom - b.top;
	cx = cx - (double)(w / 2);
	cy = cy - (double)(h / 2);
	auto &va = rows[(int)key];
	if (!mask->HasPixels()) return;
	for (auto &r : va) {
		int yy = FtoL((double)r.first + cy);
		if (yy < 0 || yy >= mask->Height()) continue;
		uint8_t *row = mask->Lock() + (int64_t)mask->Pitch() * yy;
		for (const Span &s : r.second) {
			int x0 = FtoL(cx + s.lo), x1 = FtoL(cx + s.hi + 1.0);   // MoveToEx / LineTo: the end pixel is not drawn
			for (int x = x0; x < x1; x++) {
				if (x < 0 || x >= mask->Width()) continue;
				if (mask->Depth() == 1) row[x >> 3] &= (uint8_t)~(0x80 >> (x & 7));
				else mask->SetPixel((uint32_t)x, yy, 0);
			}
		}
	}
}

// ================================================================ puzzle.imh
bool ParsePuzzleFile(const std::vector<uint8_t> &b, Header &h)   // LoadPuzzleFile 0x4ace50's reads
{
	if (b.size() < 0x14) return false;
	h.size = (uint32_t)b.size();             // the first dword is read, then replaced by the file's length (v16)
	h.version = U32At(b, 4);
	h.count = U32At(b, 8);
	h.colour = U32At(b, 12);
	h.outline = U32At(b, 16);
	// the rest of the file as one buffer: three zero-ended names
	size_t o = 0x14;
	std::string *names[3] = {&h.name1, &h.name2, &h.name3};
	for (std::string *s : names) {
		size_t e = o;
		while (e < b.size() && b[e]) e++;
		*s = std::string((const char *)b.data() + o, e - o);
		o = e + 1;
	}
	size_t k = h.name1.size() + h.name2.size() + h.name3.size() + 0x17;   // len1 + len2 + 2 + len3 + 0x15: the records' offset
	if (h.count > 0x10000 || k + (size_t)h.count * 0x3a > b.size()) return false;
	h.holes.clear();
	h.holes.resize(h.count);
	for (uint32_t i = 0; i < h.count; i++, k += 0x3a) {
		Hole &x = h.holes[i];
		x.locked = b[k];
		x.lockedAtLoad = x.locked;
		x.f2 = 1;
		x.scale = F32At(b, k + 1);
		x.ghostScale = F32At(b, k + 5);
		x.speed = F32At(b, k + 9);
		x.hasRect = b[k + 13];
		x.rect.left = (int32_t)U32At(b, k + 14);
		x.rect.top = (int32_t)U32At(b, k + 18);
		x.rect.right = (int32_t)U32At(b, k + 22);
		x.rect.bottom = (int32_t)U32At(b, k + 26);
		x.target = POINT{(int32_t)U32At(b, k + 30), (int32_t)U32At(b, k + 34)};
		x.start = POINT{(int32_t)U32At(b, k + 38), (int32_t)U32At(b, k + 42)};
		x.velocity = POINT{(int32_t)U32At(b, k + 46), (int32_t)U32At(b, k + 50)};
		x.key = U32At(b, k + 54);
		if (x.lockedAtLoad == 1) x.start = x.target;
	}
	h.strikes = 0;
	if (h.version >= 2) {
		if (k + 4 > b.size()) return false;
		h.strikes = U32At(b, k);
	}
	return true;
}

std::vector<uint8_t> PuzzleFileBytes(Header &r)   // SavePuzzleFile 0x4ad460
{
	r.version = 2;
	r.size = (uint32_t)(r.name1.size() + r.name2.size() + r.name3.size() + r.count * 0x3a + 0x1b);
	std::vector<uint8_t> b;
	PutU32(b, r.size);
	PutU32(b, r.version);
	PutU32(b, r.count);
	PutU32(b, r.colour);
	PutU32(b, r.outline);
	for (const std::string *s : {&r.name1, &r.name2, &r.name3}) {
		std::string t = s->substr(0, 255);   // strcpy into a 256-byte buffer (PORT: cut instead of an overflow)
		b.insert(b.end(), t.begin(), t.end());
		b.push_back(0);
	}
	for (uint32_t i = 0; i < r.count && i < r.holes.size(); i++) {
		const Hole &x = r.holes[i];
		b.push_back(x.locked);
		PutF32(b, x.scale);
		PutF32(b, x.ghostScale);
		PutF32(b, x.speed);
		b.push_back(x.hasRect);
		PutU32(b, (uint32_t)x.rect.left);
		PutU32(b, (uint32_t)x.rect.top);
		PutU32(b, (uint32_t)x.rect.right);
		PutU32(b, (uint32_t)x.rect.bottom);
		PutU32(b, (uint32_t)x.target.x);
		PutU32(b, (uint32_t)x.target.y);
		PutU32(b, (uint32_t)x.start.x);
		PutU32(b, (uint32_t)x.start.y);
		PutU32(b, (uint32_t)x.velocity.x);
		PutU32(b, (uint32_t)x.velocity.y);
		PutU32(b, x.key);
	}
	PutU32(b, r.strikes);
	return b;
}

// ================================================================ the float steps
void SpeedModeVelocity(float &vx, float &vy, int ix, int iy, float speed, int mode)   // SetSpeedMode 0x4af2f0's loop body
{
	// FLOAT: k is a float local (1/3 = 1.0f / 3.0f rounded at its store); the length of the velocity, its inverse and the normalised
	// components' products stay in registers until the two components are STORED (floats); the file's speed (vx * speed, vy * speed) and
	// its length times k stay in registers; the new components are rounded once, at the call's float arguments
	float k = 1.0f;
	switch (mode) {
	case 0: k = (float)((double)kOne / (double)kSpeedStep); break;
	case 1: k = 1.0f; break;
	case 2: k = kSpeedStep; break;
	}
	double len = std::sqrt((double)vy * (double)vy + (double)vx * (double)vx);
	if (len != 0.0) {
		double il = (double)kOne / len;
		vx = (float)((double)vx * il);
		vy = (float)((double)vy * il);
	}
	double a = (double)ix * (double)speed, b = (double)iy * (double)speed;
	double d = std::sqrt(a * a + b * b) * (double)k;
	float nx = (float)(d * (double)vx), ny = (float)(d * (double)vy);
	vx = nx;
	vy = ny;
}

bool SteerVelocity(float x, float y, int w, int h, float vx, float vy, int px, int py, float &nvx, float &nvy)   // 0x4aae60's math
{
	// FLOAT: the hole's middle is STORED (cx += w / 2 as a float local); the click's offset from it, its length and the normalised
	// offset stay in registers; the velocity's length is STORED (a float local); the new components rounded at the call
	float cx = (float)((double)(unsigned)((unsigned)w >> 1) + (double)x);
	float cy = (float)((double)(unsigned)((unsigned)h >> 1) + (double)y);
	if (vx == 0.0f && vy == 0.0f) return false;
	double dx = (double)cx - (double)px, dy = (double)cy - (double)py;
	double l = std::sqrt(dx * dx + dy * dy);
	if (l != 0.0) {
		double il = (double)kOne / l;
		dx *= il;
		dy *= il;
	}
	float m = (float)std::sqrt((double)vy * (double)vy + (double)vx * (double)vx);
	nvx = (float)-((double)m * dx);
	nvy = (float)-((double)m * dy);
	return true;
}

bool HitTest(const Sprite &s, int x, int y)   // HitTestHole 0x4ac100
{
	// FLOAT: (float)x is stored; the sums w + p.x / h + p.y and the differences x - p.x, y - p.y are x87 values (exact at 53 bits)
	float fx = (float)x, fy = (float)y;
	if (!(fx >= s.x)) return false;
	if (!(fy >= s.y)) return false;
	if (!((double)(unsigned)s.width + (double)s.x > (double)fx)) return false;
	if (!((double)(unsigned)s.height + (double)s.y > (double)fy)) return false;
	const Surface *d = s.img.Mask();
	if (!d) return false;
	int iy = FtoL((double)fy - (double)s.y);
	unsigned ix = (unsigned)FtoL((double)fx - (double)s.x);
	const uint8_t *pp = d->Lock();
	if (!pp) return false;   // PORT: the exe read through a null row (a mask without pixels: never made)
	unsigned depth = (unsigned)d->Depth(), off = ix;
	switch (depth) {
	case 1: off = ix >> 3; break;
	case 4: off = ix >> 1; break;
	case 0x10: off = ix * 2; break;
	case 0x18: off = ix * 3; break;
	}
	pp += (int64_t)d->Pitch() * iy + off;
	unsigned v;
	switch (depth) {
	case 1: v = (*pp >> (~ix & 7)) & 1; break;
	case 4: v = (ix & 1) ? (*pp & 0xf) : (*pp >> 4); break;
	case 8: v = *pp; break;
	case 0x10: v = pp[1] * 0x100u + pp[0]; break;
	case 0x18: v = (pp[0] * 0x100u + pp[1]) * 0x100u + pp[2]; break;
	default: return true;
	}
	return v == 0;
}

void Bounce(Sprite &s, unsigned w, unsigned h)   // Tick 0x4ab520's edges
{
	// FLOAT: the place and velocity are the sprite's floats; x + w and y + h compared in registers; the new place (648 - w) - 0.1 and
	// (540 - h) - 0.1 rounded once at the float store
	float x, y, vx, vy;
	s.GetPosition(&x, &y);
	s.GetVelocity(&vx, &vy);
	if (x < 0.0f) {
		vx = -vx;
		s.SetVelocity(vx, vy);
		x = kMargin;
		s.SetPosition(x, y);
	} else if ((double)x + (double)w > (double)kFieldW) {
		vx = -vx;
		s.SetVelocity(vx, vy);
		x = (float)((double)(unsigned)(0x288u - w) - (double)kMargin);
		s.SetPosition(x, y);
	}
	if (y < 0.0f) {
		s.SetVelocity(vx, -vy);
		y = kMargin;
		s.SetPosition(x, y);
	} else if ((double)y + (double)h > 540.0) {
		s.SetVelocity(vx, -vy);
		y = (float)((double)(unsigned)(0x21cu - h) - (double)kMargin);
		s.SetPosition(x, y);
	}
}

// ================================================================ CImageHoleObject
ImageHoleObject *Live() { return dynamic_cast<ImageHoleObject *>(PG().puzzle.get()); }

ImageHoleObject::ImageHoleObject(CRubikNotify *host, Directory *dirPuzzle, Directory *dirType)   // 0x4a8390
	: CBasePuzzle(host, dirPuzzle, dirType), m_dirPuzzle2(dirPuzzle), m_dirMedia(dirType)
{
}

ImageHoleObject::~ImageHoleObject()   // 0x4a8670
{
	Teardown();
}

void ImageHoleObject::Teardown()   // the destructor's own work (pb/puzzle.h CBasePuzzle::EndNow)
{
	if (m_tornDown) return;
	Cleanup();
}

HWND ImageHoleObject::Start(HINSTANCE inst, HWND parent)   // 0x4a8980
{
	if (!LangText(0x7e5, m_title)) return nullptr;
	CBasePuzzle::Start(inst, parent);
	if (!CreateBackBuffer(0x288, 0x21c, 0x10)) return nullptr;
	if (!CreatePuzzleWindow(0, 0)) return nullptr;
	if (!m_host->Init("")) return nullptr;   // Init_00424ad0(0)
	m_host->Init(m_title);
	if (!InitPuzzle()) return nullptr;
	return m_hwndPuzzle;
}

bool ImageHoleObject::InitPuzzle()   // 0x4a91a0
{
	m_lessonState = 0;
	static const uint32_t ids[8] = {0x7d2, 0x7d5, 0x804, 0x805, 0x806, 0x807, 0x808, 0x809};
	for (int i = 0; i < 8; i++)
		if (!LangText(ids[i], m_text[i])) return false;
	if (m_host->IsAudioAvailable()) {
		m_soundOk = true;
		for (uint32_t id = 0x7df; id <= 0x7e3; id++) {
			std::string s;
			if (!LangText(id, s)) return false;
			if (!Music_LoadSound((int)id, s, m_dirMedia)) m_soundOk = false;   // f_0043c500(id, s, m_dirMedia)
		}
	} else {
		m_soundOk = false;
	}
	const std::vector<int> group = {0xa28, 0xa29, 0xa2a};
	if (!m_host->AddRadioGroup(0xa28, {"slow_u.bmp", "slow_d.bmp", "slow_uh.bmp", "slow_dh.bmp"}, group, kSlow, m_dirType)) return false;
	if (!(m_btnSlow = FindButton(0xa28))) return false;
	if (!m_host->AddRadioGroup(0xa29, {"norm_u.bmp", "norm_d.bmp", "norm_uh.bmp", "norm_dh.bmp"}, group, kNormal, m_dirType)) return false;
	if (!(m_btnNormal = FindButton(0xa29))) return false;
	if (!m_host->AddRadioGroup(0xa2a, {"fast_u.bmp", "fast_d.bmp", "fast_uh.bmp", "fast_dh.bmp"}, group, kFast, m_dirType)) return false;
	if (!(m_btnFast = FindButton(0xa2a))) return false;
	m_btnNormal->SetHover(true);   // m_004ff660(1)
	if (!m_host->AddBitmapObject(0x802, "strike_icon.bmp", kStrikeIcon, m_dirMedia)) return false;
	if (!m_host->AddBitmapObject(0x803, "strike_holes.bmp", kStrikeHoles, m_dirMedia)) return false;
	m_header.strikes = 0;
	SetStrikes(0);
	m_clock = 0;
	m_speedMode = 1;
	m_finished = false;
	m_ended = false;
	m_boostActive = false;
	m_pingOn = false;
	m_strikeMarkOn = false;
	m_paused = false;
	m_hintMode = false;
	m_pingTime = 0;
	m_strikeTime = 0;
	m_devFlag = m_host->GetFlag4B1();
	m_selected = -1;
	if (!LoadPuzzleFile(m_dirPuzzle2, kFile)) return false;
	// CreateSolidBrush(colour) selected into the back buffer's DC (the port: FieldFill draws with that brush), then FillRect of the field
	{
		Rect r{0, 0, 0x288, 0x21c};
		if (!m_work.HasPixels()) return false;
		FieldFill(r);
	}
	if (!m_pingSprite.LoadStrip("move.bmp", 8, 0x2d, m_dirMedia, 0xff0000)) return false;
	if (!m_strikeSprite.LoadStrip("strike.bmp", 9, 0x20, m_dirMedia, 0xff0000)) return false;
	if (m_lessonMode) LessonStep(4);
	InvalidateRect(m_hwndPuzzle, nullptr, 0);
	return true;
}

void ImageHoleObject::Cleanup()   // 0x4a9fe0
{
	MarkEnded();
	ClearSelection();
	FreeRecords();
	m_finished = true;
	for (int id = 0x7df; id <= 0x7e3; id++) Music_FreeSound(id);   // f_0043c5c0
	m_host->RemoveObject(0x802);
	m_host->RemoveObject(0x803);
	m_host->RemoveObject(0xa28);
	m_host->RemoveObject(0xa29);
	m_host->RemoveObject(0xa2a);
	switch (m_header.strikes) {
	case 3: m_host->RemoveObject(0x806); // fall through
	case 2: m_host->RemoveObject(0x805); // fall through
	case 1: m_host->RemoveObject(0x804);
	}
	// DeleteObject(m_brush)
}

bool ImageHoleObject::SaveState(Directory *dir)   // v26 0x4aa0f0 -> SavePuzzleFile 0x4ad460
{
	MultiFile f;
	m_header.version = 2;
	if (!f.Create(kFile, dir)) return false;   // f.v08(name, dir); !f.v18()
	std::vector<uint8_t> b = PuzzleFileBytes(m_header);
	f.Write(b.data(), (uint32_t)b.size());
	f.Close();
	return true;
}

bool ImageHoleObject::RestartPuzzle(int)   // 0x4aa110
{
	if (m_boostActive) {
		KillTimer(m_hwndPuzzle, 0xbb7);
		if (SoundSink *k = GetSoundSink())   // (m_soundOk; no event either side)
			if (k->IsPlaying(0x7e1)) k->Stop(0x7e1);
	}
	if (m_lessonMode) {
		KillTimer(m_hwndPuzzle, 0xbb5);
		KillTimer(m_hwndPuzzle, 0xbb6);
	}
	m_clock = 0;
	m_boostActive = false;
	m_pingOn = false;
	m_strikeMarkOn = false;
	m_hintMode = false;
	m_pingTime = 0;
	SetStrikes(0);
	m_ended = false;
	m_finished = false;
	if (m_btnSlow) m_btnSlow->SetHover(false);
	if (m_btnFast) m_btnFast->SetHover(false);
	if (m_btnNormal) m_btnNormal->SetHover(true);
	ResetSpeedToNormal();
	for (uint32_t i = 0; i < m_header.count; i++) {
		Hole &h = m_header.holes[i];
		h.locked = 0;
		h.sprite->SetVelocity(0, 0);
		h.sprite->SetPosition((float)h.start.x, (float)h.start.y);
		h.sprite->SetVelocity((float)((double)h.velocity.x * (double)h.speed), (float)((double)h.velocity.y * (double)h.speed));
	}
	ClearSelection();
	Rect rc{0, 0, 0x288, 0x21c};
	FieldFill(rc);   // SelectClipRgn(dc, 0), FillRect(field, Colour())
	if (m_lessonMode) LessonStep(4);
	InvalidateRect(Wnd(), nullptr, 0);
	UpdateWindow(Wnd());
	return true;
}

int ImageHoleObject::ClickKind(int x, int y)   // OnLButtonDown 0x4aa340's test: 0 not on the selected hole, 1 lock, 2 strike
{
	if (m_selected < 0) return 0;
	Hole &h = m_header.holes[(size_t)m_selected];
	Sprite *o = h.sprite.get();
	float px = o->x, py = o->y;
	if (h.scale != kOne) {
		o = h.scaled.get();
		o->SetPosition(px, py);
	}
	bool on;
	if (h.hasRect) {   // FLOAT: the hole's rect moved with it: (int)(p.x - (float)(target.x - rect.left)) at 53 bits
		RECT rc;
		rc.left = FtoL((double)px - (double)(float)(h.target.x - h.rect.left));
		rc.top = FtoL((double)py - (double)(float)(h.target.y - h.rect.top));
		rc.right = (h.rect.right - h.rect.left) + rc.left;
		rc.bottom = (h.rect.bottom - h.rect.top) + rc.top;
		on = PtInRect(&rc, POINT{x, y}) != 0;
	} else {
		on = HitTest(*o, x, y);
	}
	if (!on) return 0;
	if (h.key == m_mask.GetPixel((uint32_t)x, y)) return 1;   // GetPixel 0x47f7f0
	RECT r{h.rect.left, h.rect.top, h.rect.right, h.rect.bottom};
	if (h.hasRect && PtInRect(&r, POINT{x, y})) return 1;
	return 2;
}

bool ImageHoleObject::OnLButtonDown(LPARAM lp)   // 0x4aa340
{
	int x = (int)(short)(lp & 0xffff), y = (int)(short)((lp >> 16) & 0xffff);   // MAKEPOINTS
	if (m_finished) return false;
	if (m_selected >= 0) {
		int k = ClickKind(x, y);
		if (k == 1) return LockHole();
		if (k == 2) {
			ShowStrikeMark(x, y);
			SetStrikes(m_header.strikes + 1);
			if (m_header.strikes >= 3 && !m_lessonMode) {
				OnThreeStrikes();
				return false;
			}
			if (m_soundOk) Music_PlaySound(0x7e1);
			StartSpeedBoost();
			if (m_lessonMode) LessonStep(3);
			return false;
		}
	}
	if (SelectHoleAt(x, y)) return true;
	return SteerHoleToward(x, y);
}

void ImageHoleObject::ShowStrikeMark(int x, int y)   // 0x4aa560
{
	if (m_selected < 0) return;
	if (m_strikeMarkOn) {   // the old mark's place repainted without it
		std::vector<Rect> rg{m_strikeSprite.GetRect()};
		m_strikeMarkOn = false;
		PaintHoles(rg);
		m_strikeMarkOn = true;
	}
	m_strikeMarkOn = true;
	m_strikeTime = 0;
	m_strikeSprite.SetFrame(0);       // 0x50c040
	m_strikeSprite.SetLastFrame(8);   // 0x50c090
	m_strikeSprite.SetFrameRate(kRate);
	m_strikeSprite.SetPosition((float)(x - (int)((unsigned)m_strikeSprite.width >> 1)), (float)(y - (int)((unsigned)m_strikeSprite.height >> 1)));
	m_strikeSprite.ResetClock();
	m_strikeSprite.DrawTo(&m_work);   // Slot3(&m_work)
}

bool ImageHoleObject::LockHole()   // 0x4aa690
{
	Hole &h = m_header.holes[(size_t)m_selected];
	float x0, y0;
	h.sprite->GetPosition(&x0, &y0);
	// FLOAT: the quarter steps dx, dy and the scale's step da are float locals ((target - p) * 0.25 and (scale - 1) * 0.25 at 53 bits,
	// stored); the animation's scale a is a float in memory (a -= da stored each step); each step's place is p + d at 53 bits, stored by
	// SetPosition; the region's corners (int)(p - 2.0) / (int)(size + p + 2.0) at 53 bits, truncated
	float dx = (float)(((double)h.target.x - (double)x0) * (double)kLockStep);
	float dy = (float)(((double)h.target.y - (double)y0) * (double)kLockStep);
	float da = (float)(((double)h.scale - (double)kOne) * (double)kLockStep);
	// the drawn size and its quarter steps: (unsigned)(scaled - sprite) >> 2 (shr: a scaled hole SMALLER than its region gets a huge
	// step, as in the exe; the width / height below then wrap: BlitHole draws nothing for a size <= 0, PORT: GDI's BitBlt with a
	// negative size is not measured)
	uint32_t uw, uh, dw, dh;   // (the exe's ints: 32-bit wrap-around arithmetic)
	if (da == 0.0f) {
		dw = dh = 0;
		uw = (uint32_t)h.sprite->width;
		uh = (uint32_t)h.sprite->height;
	} else {
		dw = ((uint32_t)h.scaled->width - (uint32_t)h.sprite->width) >> 2;
		dh = ((uint32_t)h.scaled->height - (uint32_t)h.sprite->height) >> 2;
		uw = (uint32_t)h.scaled->width;
		uh = (uint32_t)h.scaled->height;
	}
	if (m_soundOk) Music_PlaySound(0x7e0);
	std::vector<Rect> rgn;
	float a = h.scale;
	for (int n = 5; n != 0; n--) {
		int w = (int32_t)uw, hh = (int32_t)uh;
		float px = h.sprite->x, py = h.sprite->y;
		Rect r;
		int cx, cy;
		if (a == kOne) {
			unsigned rw = (unsigned)h.sprite->width, rh = (unsigned)h.sprite->height;
			r = Rect{FtoL((double)px - (double)kPad), FtoL((double)py - (double)kPad), FtoL((double)rw + (double)px + (double)kPad),
			         FtoL((double)rh + (double)py + (double)kPad)};
			cx = (int)(rw >> 1) + FtoL(px);
			cy = (int)(rh >> 1) + FtoL(py);
		} else {
			unsigned rw = (unsigned)h.scaled->width, rh = (unsigned)h.scaled->height;
			r = Rect{FtoL((double)px - (double)kPad), FtoL((double)py - (double)kPad), FtoL((double)rw + (double)px + (double)kPad),
			         FtoL((double)rh + (double)py + (double)kPad)};
			cx = w / 2 + FtoL(px);
			cy = hh / 2 + FtoL(py);
		}
		rgn.push_back(r);   // CombineRgn(rgn, rgn, r2, RGN_OR); SelectObject(dc, rgn): the clip
		for (Rect &q : rgn) FieldFill(q);   // PaintRgn(dc, rgn) with the field's brush (selected in the DC since InitPuzzle / PaintHoles)
		for (uint32_t i = 0; i < m_header.count; i++) {
			Hole &k = m_header.holes[i];
			if (!k.locked) {
				float x, y;
				k.sprite->GetPosition(&x, &y);
				if (k.scale != kOne) {
					if (!k.scaled) continue;
					if (&k != &h) BlitHole(FtoL(x), FtoL(y), k.scaled->width, k.scaled->height, k.scaled->img.Mask(), &rgn);
					else BlitHole(FtoL(x), FtoL(y), w, hh, k.scaled->img.Mask(), &rgn);
				} else {
					BlitHole(FtoL(x), FtoL(y), k.sprite->width, k.sprite->height, k.sprite->img.Mask(), &rgn);
				}
			} else {
				BlitHole(k.target.x, k.target.y, k.sprite->width, k.sprite->height, k.sprite->img.Mask(), &rgn);
			}
		}
		m_shapes.DrawOutline((double)cx, (double)cy, h.key, m_header.outline, &m_work, 2, (double)a, &rgn);
		h.sprite->SetPosition((float)((double)px + (double)dx), (float)((double)py + (double)dy));
		uh -= dh;
		a = (float)((double)a - (double)da);
		uw -= dw;
		InvalidateRects(m_hwndPuzzle, rgn);
		UpdateWindow(m_hwndPuzzle);
	}
	h.sprite->SetPosition((float)h.target.x, (float)h.target.y);
	h.locked = 1;
	m_selected = -1;
	int cnt = 0;
	for (uint32_t j = 0; j < m_header.count; j++)
		if (!m_header.holes[j].locked) cnt++;
	if (cnt > 0 && m_lessonMode) LessonStep(2);
	if (cnt == 0) {
		if (m_hintMode) {
			m_hintMode = false;
			ShowPrompt("", kTipPos, 0x270);
		}
		FinishSolved();
	}
	return true;
}

bool ImageHoleObject::SelectHoleAt(int x, int y)   // 0x4aad10
{
	if (m_finished) return false;
	for (uint32_t i = 0; i < m_header.count; i++) {
		Hole &h = m_header.holes[i];
		if (h.locked == 1) continue;
		Sprite *o;
		if (h.scale == kOne) {
			o = h.sprite.get();
		} else {
			o = h.scaled.get();
			if (!o) continue;   // PORT27: the scaled sprite is not made (see BuildHoles)
			o->SetPosition(h.sprite->x, h.sprite->y);
		}
		if (HitTest(*o, x, y)) {
			SelectHole((int)i);
			return true;
		}
	}
	return false;
}

bool ImageHoleObject::SelectNextHole()   // 0x4aadd0 (Tab)
{
	if (m_finished || m_header.count == 0) return false;
	uint32_t n = m_header.count;
	uint32_t p = m_selected < 0 ? 0 : ((uint32_t)m_selected == n - 1 ? 0 : (uint32_t)m_selected + 1);   // NextHole: cyclic
	for (uint32_t guard = 0; m_header.holes[p].locked == 1; guard++) {
		if (guard > n) return false;   // PORT: every hole locked and the puzzle not finished (the exe looped for ever; not reached)
		p = p == n - 1 ? 0 : p + 1;
	}
	SelectHole((int)p);
	return true;
}

bool ImageHoleObject::SteerHoleToward(int x, int y)   // 0x4aae60
{
	if (m_selected < 0) return false;
	Hole &h = m_header.holes[(size_t)m_selected];
	float cx, cy;
	h.sprite->GetPosition(&cx, &cy);
	if (m_lessonMode) LessonStep(1);
	if (m_soundOk) Music_PlaySound(0x7e3);
	if (m_pingOn) {   // the old ping's place repainted without it
		std::vector<Rect> rg{m_pingSprite.GetRect()};
		m_pingOn = false;
		PaintHoles(rg);
		m_pingOn = true;
	}
	float vx, vy, nvx = 0, nvy = 0;
	h.sprite->GetVelocity(&vx, &vy);
	if (!SteerVelocity(cx, cy, h.sprite->width, h.sprite->height, vx, vy, x, y, nvx, nvy)) return false;
	h.sprite->SetVelocity(nvx, nvy);
	m_pingTime = 0;
	m_pingOn = true;
	m_pingSprite.SetFrame(0);
	m_pingSprite.SetLastFrame(7);
	m_pingSprite.SetFrameRate(kRate);
	m_pingSprite.SetPosition((float)(x - (int)((unsigned)m_pingSprite.width >> 1)), (float)(y - (int)((unsigned)m_pingSprite.height >> 1)));
	m_pingSprite.ResetClock();
	m_pingSprite.DrawTo(&m_work);
	return true;
}

bool ImageHoleObject::CheatLockSelected()   // 0x4ab0e0
{
	if (m_selected >= 0) return LockHole();
	return false;
}

void ImageHoleObject::FinishSolved()   // 0x4ab100
{
	if (m_lessonMode) LessonStep(5);
	m_host->SetMode(0);
	SetDisabled(0xa28, true);
	SetDisabled(0xa29, true);
	SetDisabled(0xa2a, true);
	m_work.BitBlt(0, 0, 0x288, 0x21c, &m_picture, 0, 0, kRopSrcCopy);
	InvalidateRect(m_hwndPuzzle, nullptr, 0);
	m_finished = true;
	m_host->NotifyFinish();   // (the success box runs modally inside; its Continue posts: this object lives on, as the exe's)
}

void ImageHoleObject::OnThreeStrikes()   // 0x4ab310
{
	if (m_soundOk) Music_PlaySound(0x7e2);
	Rect rc{0, 0, 0x288, 0x21c};
	FieldFill(rc);
	InvalidateRect(Wnd(), nullptr, 0);
	UpdateWindow(Wnd());
	m_ended = true;
	int sel = -1;
	for (uint32_t i = 0; i < m_header.count; i++)
		if (m_header.holes[i].locked == 0) { sel = (int)i; break; }
	RestartPuzzle(sel);
	m_host->AddBitmapObject(0x806, "strike_peg.bmp", kPeg3, m_dirMedia);
	m_host->AddBitmapObject(0x805, "strike_peg.bmp", kPeg2, m_dirMedia);
	m_host->AddBitmapObject(0x804, "strike_peg.bmp", kPeg1, m_dirMedia);
	ShowMessage(m_text[0], m_title);
	// A QUIT INSIDE THIS BOX (WM_CLOSE in its loop): the exe's App::Shutdown deleted the puzzle screen under it and the three calls below
	// fault (CRubikNotify::RemoveObject+0x3c reads the missing screen: docs/PORT_M26.md, build/PORT26/ref_imagehole/README.txt). PORT
	// (docs/PORT_M16.md KeepShutdownLeftovers): this object is kept until the outer loop ends and RemoveObject finds no screen without
	// faulting: the port goes on and ends normally where the original crashed (docs/PORT_M27.md says it)
	m_host->RemoveObject(0x806);
	m_host->RemoveObject(0x805);
	m_host->RemoveObject(0x804);
}

bool ImageHoleObject::Tick(double dt)   // v09 0x4ab520
{
	if (m_ended || m_finished) return false;
	std::vector<Rect> rg;
	if (!m_devFlag) {   // the holes' places before the step
		for (uint32_t i = 0; i < m_header.count; i++) {
			Hole &h = m_header.holes[i];
			if (!h.locked && h.scale != kOne && h.scaled) {
				float x1, y1;
				h.sprite->GetPosition(&x1, &y1);
				rg.push_back(Rect{FtoL((double)x1 - (double)kPad), FtoL((double)y1 - (double)kPad),
				                  FtoL(((double)x1 + (double)(unsigned)h.scaled->width) + (double)kPad),
				                  FtoL(((double)y1 + (double)(unsigned)h.scaled->height) + (double)kPad)});
			} else {
				rg.push_back(Inflate(h.sprite->GetRect(), 2));
			}
		}
	}
	m_clock = dt + m_clock;
	for (uint32_t i = 0; i < m_header.count; i++) {
		Hole &h = m_header.holes[i];
		if (h.locked) continue;
		h.sprite->Update((float)m_clock);
		Sprite *spr = h.scale == kOne ? h.sprite.get() : h.scaled.get();
		unsigned w = spr ? (unsigned)spr->width : 0, hh = spr ? (unsigned)spr->height : 0;
		Bounce(*h.sprite, w, hh);
	}
	if (m_pingOn) {
		m_pingSprite.Update((float)m_clock);
		if (m_pingTime > (unsigned)m_pingSprite.frame) {
			if (!m_devFlag) rg.push_back(m_pingSprite.GetRect());
			m_pingOn = false;
		} else {
			m_pingTime = (unsigned)m_pingSprite.frame;
		}
	}
	if (m_strikeMarkOn) {
		m_strikeSprite.Update((float)m_clock);
		if (m_strikeTime > (unsigned)m_strikeSprite.frame) {
			if (!m_devFlag) rg.push_back(m_strikeSprite.GetRect());
			m_strikeMarkOn = false;
		} else {
			m_strikeTime = (unsigned)m_strikeSprite.frame;
		}
	}
	if (m_devFlag) {
		PaintFieldDev();
		return true;
	}
	return PaintHoles(rg);
}

bool ImageHoleObject::PaintHoles(std::vector<Rect> &rg)   // 0x4aeae0
{
	if (m_pingOn) rg.push_back(m_pingSprite.GetRect());
	if (m_strikeMarkOn) rg.push_back(m_strikeSprite.GetRect());
	for (Rect &q : rg) FieldFill(q);   // SelectObject(dc, rg), SelectObject(dc, m_brush), PaintRgn(dc, rg)
	for (uint32_t i = 0; i < m_header.count; i++) {
		Hole &h = m_header.holes[i];
		if (h.locked) continue;
		if (h.scale == kOne) {
			rg.push_back(Inflate(h.sprite->GetRect(), 2));
		} else if (h.scaled) {
			float x = h.sprite->x, y = h.sprite->y;
			rg.push_back(Rect{FtoL((double)x - (double)kPad), FtoL((double)y - (double)kPad),
			                  FtoL(((double)x + (double)(unsigned)h.scaled->width) + (double)kPad),
			                  FtoL(((double)y + (double)(unsigned)h.scaled->height) + (double)kPad)});
		}
	}
	// SelectObject(dc, rg): the clip is the whole region now; the picture through every hole in the table's order (a free hole at its
	// sprite's place (int)x, (int)y with the drawn sprite's mask and size; a locked hole at its home with its own sprite's mask), the
	// ghosts (none on the disc: no ghost scale; PORT: not drawn, MakeGhostSprite is not ported), the selected hole's outline, the ping and
	// the strike strips (CCompositeSprite::Slot3), SelectClipRgn(dc, 0), InvalidateRgn(rg)
	for (uint32_t i = 0; i < m_header.count; i++) {
		Hole &h = m_header.holes[i];
		if (!h.locked) {
			Sprite *s = DrawnSprite(h);
			if (!s) continue;
			float x, y;
			h.sprite->GetPosition(&x, &y);
			BlitHole(FtoL(x), FtoL(y), (int)(unsigned)s->width, (int)(unsigned)s->height, s->img.Mask(), &rg);
		} else {
			BlitHole(h.target.x, h.target.y, h.sprite->width, h.sprite->height, h.sprite->img.Mask(), &rg);
		}
	}
	DrawSelectedOutline(&rg);
	if (m_pingOn) m_pingSprite.DrawTo(&m_work);
	if (m_strikeMarkOn) m_strikeSprite.DrawTo(&m_work);
	InvalidateRects(m_hwndPuzzle, rg);
	return true;
}

void ImageHoleObject::DrawSelectedOutline(const std::vector<Rect> *clip)   // PaintHoles 0x4aeae0 / PaintFieldDev 0x4abae0, the selection
{
	// the drawn sprite's middle: ((unsigned)w >> 1) + (int)p.x with p the hole's sprite's place (the scaled sprite's size for a scaled
	// hole); DrawOutline(q, key, the file's outline colour, &dst, 2, the hole's scale, 0)
	if (m_selected < 0) return;
	Hole &s = m_header.holes[(size_t)m_selected];
	float px = s.sprite->x, py = s.sprite->y;
	Sprite *o = s.scale != kOne && s.scaled ? s.scaled.get() : s.sprite.get();
	int qx = (int)((unsigned)o->width >> 1) + FtoL(px), qy = (int)((unsigned)o->height >> 1) + FtoL(py);
	m_shapes.DrawOutline((double)qx, (double)qy, s.key, m_header.outline, &m_work, 2, (double)s.scale, clip);
}

void ImageHoleObject::PaintFieldDev()   // 0x4abae0 (m_devFlag is 0: the field filled, the holes drawn, the whole window invalidated)
{
	// SelectClipRgn(dc, 0) (no clip); FillRect of the field with Colour(); the LOCKED holes at their homes first, then the free ones at
	// their places; the ghosts (none on the disc); the selected hole's outline; the ping strip; InvalidateRect(whole). (m_finished: the
	// function returns at once, holding its DCs: nothing drawn.) The dev branch (hatched picture, the home outline in red) needs
	// m_devFlag, never set in the retail game
	if (m_finished) return;
	Rect r{0, 0, 0x288, 0x21c};
	FieldFill(r);
	for (uint32_t i = 0; i < m_header.count; i++) {
		Hole &h = m_header.holes[i];
		if (h.locked) BlitHole(h.target.x, h.target.y, h.sprite->width, h.sprite->height, h.sprite->img.Mask(), nullptr);
	}
	for (uint32_t i = 0; i < m_header.count; i++) {
		Hole &h = m_header.holes[i];
		Sprite *s = DrawnSprite(h);
		if (h.locked || !s) continue;
		float x, y;
		h.sprite->GetPosition(&x, &y);
		BlitHole(FtoL(x), FtoL(y), (int)(unsigned)s->width, (int)(unsigned)s->height, s->img.Mask(), nullptr);
	}
	DrawSelectedOutline(nullptr);
	if (m_pingOn) m_pingSprite.DrawTo(&m_work);
	InvalidateRect(m_hwndPuzzle, nullptr, 0);
}

void ImageHoleObject::SelectHole(int idx)   // 0x4ac300
{
	if (m_soundOk) Music_PlaySound(0x7df);
	// FLOAT: 1.0f + 0.2f is added in a register (1.2000000029802322), the quotients / products rounded at the call's float arguments
	double k = (double)kOne + (double)kSelectBoost;
	float a, b;
	if (m_selected >= 0) {
		Sprite *s = m_header.holes[(size_t)m_selected].sprite.get();
		s->GetVelocity(&a, &b);
		s->SetVelocity((float)((double)a / k), (float)((double)b / k));
	}
	m_selected = idx;
	Sprite *s = m_header.holes[(size_t)idx].sprite.get();
	s->GetVelocity(&a, &b);
	s->SetVelocity((float)((double)a * k), (float)((double)b * k));
	if (m_lessonMode) {
		PaintFieldDev();
		UpdateWindow(Wnd());
		LessonStep(0);
	}
	if (m_hintMode) {
		m_host->AfterHintUsed(true);
		CheatLockSelected();
		if (!m_finished) {
			ClearSelection();
			m_hintMode = false;
			ShowPrompt("", kTipPos, 0x270);
			PaintFieldDev();
			UpdateWindow(m_hwndPuzzle);
		}
	}
}

void ImageHoleObject::DeselectHole()   // 0x4ac4f0
{
	if (m_selected >= 0) {
		Sprite *s = m_header.holes[(size_t)m_selected].sprite.get();
		float a, b;
		s->GetVelocity(&a, &b);
		double k = (double)kOne + (double)kSelectBoost;
		s->SetVelocity((float)((double)a / k), (float)((double)b / k));
	}
	m_selected = -1;
}

void ImageHoleObject::FreeRecords()   // 0x4ac560
{
	m_header.holes.clear();
	m_picture.Destroy();
	m_mask.Destroy();
	m_shapes.Clear();
	ClearSelection();
}

void ImageHoleObject::StartSpeedBoost()   // 0x4ac600
{
	int saved = m_speedMode;
	SetSpeedMode(2);
	SetDisabled(0x130, true);   // the Restart button (DisableC)
	if (!m_boostActive) {
		for (uint32_t i = 0; i < m_header.count; i++) {
			Hole &h = m_header.holes[i];
			if (h.locked) continue;
			float x, y;
			h.sprite->GetVelocity(&x, &y);
			h.sprite->SetVelocity(x * 8.0f, y * 8.0f);   // (exact)
		}
		SetTimer(m_hwndPuzzle, 0xbb7, 2000, nullptr);
		m_boostActive = true;
		m_speedMode = saved;
	}
}

void ImageHoleObject::EndSpeedBoost()   // 0x4ac840 (WM_TIMER 2999)
{
	m_boostActive = false;
	KillTimer(m_hwndPuzzle, 0xbb7);
	if (!m_paused) SetDisabled(0x130, false);
	SetSpeedMode(m_speedMode);
	if (SoundSink *k = GetSoundSink())   // (m_soundOk; no event either side)
		if (k->IsPlaying(0x7e1)) k->Stop(0x7e1);
}

void ImageHoleObject::OnPause()   // v12 0x4aca30
{
	SetDisabled(0xa28, true);
	SetDisabled(0xa29, true);
	SetDisabled(0xa2a, true);
	m_paused = true;
}

void ImageHoleObject::OnResume()   // v13 0x4acca0
{
	m_paused = false;
	if (!m_finished) {
		SetDisabled(0xa28, false);
		SetDisabled(0xa29, false);
		SetDisabled(0xa2a, false);
	}
	Rect rc{0, 0, 0x288, 0x21c};
	FieldFill(rc);
	InvalidateRect(m_hwndPuzzle, nullptr, 0);
	UpdateWindow(m_hwndPuzzle);
}

bool ImageHoleObject::LoadPuzzleFile(Directory *dir, const std::string &name)   // 0x4ace50
{
	m_dirPuzzle2 = dir;
	MultiFile f;
	std::vector<uint8_t> b;
	bool open = dir && f.Open(name, dir, true);
	if (open) {
		uint32_t n = f.Size();
		b.resize(n);
		if (n && !f.Read(b.data(), n)) b.clear();
		f.Close();
	}
	if (!open) {
		std::string msg, cap;
		if (LangText(0x7d9, msg)) {
			msg += name;
			if (LangText(0x7da, cap)) ShowMessage(msg, cap);
		}
		return false;
	}
	Header h;
	if (!ParsePuzzleFile(b, h)) return false;   // PORT: a short file (the exe read past its end)
	m_header.size = h.size;
	m_header.version = h.version;
	m_header.count = h.count;
	m_header.colour = h.colour;
	m_header.outline = h.outline;
	m_header.name1 = h.name1;
	m_header.name2 = h.name2;
	m_header.name3 = h.name3;
	m_header.holes = std::move(h.holes);
	if (h.version >= 2) {
		m_header.strikes = h.strikes;
		if (m_header.strikes == 2) {
			SetStrikes(1);
			m_header.strikes = 2;
		}
		SetStrikes(m_header.strikes);
	} else {
		m_header.strikes = 0;
	}
	BuildHoles(true);
	return true;
}

bool ImageHoleObject::BuildHoles(bool keep)   // 0x4ad8c0 (load 1; keep = the records exist: LoadPuzzleFile's call)
{
	std::string s;
	if (!LangText(0x7dd, s)) return false;
	OpenProgress();   // OpenProgress(s, m_title, 0, 100): the "Loading..." box (the text arguments are not read)
	if (!keep) FreeRecords();
	else {
		m_picture.Destroy();
		m_mask.Destroy();
		m_shapes.Clear();
	}
	if (!m_picture.Load(m_header.name2, m_dirPuzzle2)) return false;   // (the box stays open: as the exe)
	if (!m_mask.Load(m_header.name3, m_dirPuzzle2)) return false;
	if (!m_shapes.Build(m_mask, 0xff0000)) return false;
	m_picture.SetBitDepth(0x10);
	int pos = 10;
	SetProgress(pos);
	int step = m_header.count ? 0x5a / (int)m_header.count : 0;   // PORT: the exe divided by zero for a file of no holes
	for (uint32_t i = 0; i < m_header.count; i++) {
		Hole &h = m_header.holes[i];
		Rect rc;
		if (!keep) {   // a new puzzle (no records): every region of the mask a hole at its home
			h.locked = 0;
			h.lockedAtLoad = 0;
			h.f2 = 1;
			h.scale = kOne;
			h.ghostScale = 0;
			h.speed = 1.0f;
			h.hasRect = 0;
			h.key = (uint32_t)m_shapes.GetKeyAt((int)i);
			if (h.key == 0xffffffffu) rc = Rect{-1, -1, -1, -1};
			else rc = m_shapes.At(h.key);
			h.rect = rc;
			h.target = POINT{rc.left, rc.top};
			h.start = POINT{rc.left, rc.top};
			h.velocity = POINT{1, 1};
		} else {
			if (h.key == 0xffffffffu) rc = Rect{-1, -1, -1, -1};
			else rc = m_shapes.At(h.key);
		}
		h.sprite.reset(new Sprite);
		h.scaled.reset(h.scale == kOne ? nullptr : new Sprite);
		h.ghost.reset(h.ghostScale == 0.0f ? nullptr : new Sprite);
		MakeHoleSprite(h.sprite.get(), rc, h.key);
		h.sprite->SetPosition((float)h.start.x, (float)h.start.y);
		// FLOAT: velocity x speed at 53 bits, rounded at the call's float arguments
		h.sprite->SetVelocity((float)((double)h.velocity.x * (double)h.speed), (float)((double)h.velocity.y * (double)h.speed));
		if (h.scale != kOne) MakeScaledHoleSprite(h.scaled.get(), rc, h.key, h.scale);
		// PORT27: MakeGhostSprite 0x4ae4d0 (a ghost scale: no puzzle of the disc has one) is not ported
		pos += step;
		SetProgress(pos);
	}
	SetProgress(100);
	CloseProgress();
	return true;
}

bool ImageHoleObject::MakeHoleSprite(Sprite *spr, Rect rc, uint32_t key)   // 0x4ae120
{
	Surface s;
	int h = rc.bottom - rc.top, w = rc.right - rc.left;
	if (!s.Create(w, h, 16)) return false;
	if (!s.BuildMask(0xff0000)) return false;
	Rect r{0, 0, w, h};
	s.Mask()->FillRect(&r, 0xffffff);   // the mask all transparent
	m_shapes.DrawFilled0((double)(w / 2), (double)(h / 2), key, s.Mask());   // DrawFilled(IhPt(w / 2, h / 2), key, 0, mask): the region opaque
	spr->SetSurface(&s);
	spr->SetPosition((float)rc.left, (float)rc.top);
	spr->SetVelocity(0, 0);
	return true;
}

bool ImageHoleObject::MakeScaledHoleSprite(Sprite *spr, Rect rc, uint32_t key, float scale)   // 0x4ae270
{
	// FLOAT: w, h are float locals; (w * scale - w) * 0.5 at 53 bits, truncated (__ftol) for InflateRect. The surface is the inflated
	// rect + 5 each way; the sprite placed at the inflated rect's corner.
	// M28 THE MASK: FillRect(mask, 0) (all opaque), the region's outline (CChains::DrawOutline 0x570d00 at the scale, the centre
	// ((W / 2) + 2, (H / 2) + 2) of the inflated size W x H, colour 0xffffff = transparent, a pen of width 2: Windows 98's wide Polyline,
	// pbwin::Polyline), then FloodFill 0x481280 with 0xffffff from (0, 0) and from (W + 4, H + 4): the outside transparent; what is left
	// opaque is the inside of the outline (the outline's own pixels transparent)
	float h = (float)(rc.bottom - rc.top), w = (float)(rc.right - rc.left);
	int dx = FtoL(((double)w * (double)scale - (double)w) * 0.5), dy = FtoL(((double)h * (double)scale - (double)h) * 0.5);
	rc.left -= dx; rc.right += dx; rc.top -= dy; rc.bottom += dy;
	Surface s;
	int W = rc.right - rc.left, H = rc.bottom - rc.top;
	if (!s.Create(W + 5, H + 5, 16)) return false;
	if (!s.BuildMask(0xff0000)) return false;
	Rect r{0, 0, W + 5, H + 5};
	s.Mask()->FillRect(&r, 0);
	m_shapes.DrawOutline((double)(W / 2 + 2), (double)(H / 2 + 2), key, 0xffffff, s.Mask(), 2, (double)scale, nullptr);
	s.Mask()->FloodFill(0, 0, 0xffffff);
	s.Mask()->FloodFill(W + 4, H + 4, 0xffffff);
	spr->SetSurface(&s);
	spr->SetPosition((float)rc.left, (float)rc.top);
	return true;
}

bool ImageHoleObject::SetStrikes(unsigned mode)   // 0x4ae7b0
{
	switch (mode) {
	case 3: m_host->AddBitmapObject(0x806, "strike_peg.bmp", kPeg3, m_dirMedia); break;
	case 2: m_host->AddBitmapObject(0x805, "strike_peg.bmp", kPeg2, m_dirMedia); break;
	case 1: m_host->AddBitmapObject(0x804, "strike_peg.bmp", kPeg1, m_dirMedia); break;
	case 0:
		switch (m_header.strikes) {
		case 3: m_host->RemoveObject(0x806); // fall through
		case 2: m_host->RemoveObject(0x805); // fall through
		case 1: m_host->RemoveObject(0x804);
		}
		break;
	default:
		if (m_lessonMode && 3 < mode) mode = 3;
	}
	m_header.strikes = mode;
	return true;
}

void ImageHoleObject::ShowHint(bool on)   // v25 0x4ae970
{
	if (on) {
		m_hintMode = true;
		HCURSOR h = LoadCursorA(nullptr, MAKEINTRESOURCEA(0x6f));
		DeselectHole();
		ShowPrompt(m_text[2], kTipPos, 0x270);
		SetCursor(h);
		return;
	}
	m_hintMode = false;
	ShowPrompt("", kTipPos, 0x270);
	PaintFieldDev();
	UpdateWindow(m_hwndPuzzle);
}

void ImageHoleObject::AutoSolve() { FinishSolved(); }   // v22 0x4aea70

bool ImageHoleObject::Restart()   // v27 0x4aea80
{
	int idx = -1;
	for (uint32_t i = 0; i < m_header.count; i++)
		if (m_header.holes[i].locked == 0) { idx = (int)i; break; }
	return RestartPuzzle(idx);
}

void ImageHoleObject::LessonStep(int k)   // 0x4af140
{
	if (m_lessonState == 6) return;
	if (k == 4) m_lessonState = 0;
	else if (k == 5) m_lessonState = 5;
	else {
		int i = k + m_lessonState * 4;
		int v = i >= 0 && i < 20 ? kLesson[i] : 5;   // PORT: the table's 20 entries (state <= 4 here)
		if (v == 5) return;
		m_lessonState = v;
	}
	switch (m_lessonState) {
	case 0: ShowTip(m_text[3], kTipPos, 0x270, 1); return;
	case 1: ShowTip(m_text[4], kTipPos, 0x270, 1); return;
	case 2:
		SetTimer(m_hwndPuzzle, 0xbb6, 1000, nullptr);
		m_lessonState = 6;
		return;
	case 3:
		SetTimer(m_hwndPuzzle, 0xbb5, 0x8ca, nullptr);
		m_lessonState = 6;
		return;
	case 4: ShowTip(m_text[6], kTipPos, 0x270, 1); return;
	default: ShowTip("", kTipPos, 0x270, 1); return;   // g_005bd8f0 (an empty text)
	}
}

void ImageHoleObject::SetSpeedMode(int mode)   // 0x4af2f0
{
	m_speedMode = mode;
	if (m_boostActive) return;
	for (uint32_t i = 0; i < m_header.count; i++) {
		Hole &h = m_header.holes[i];
		float vx, vy;
		h.sprite->GetVelocity(&vx, &vy);
		SpeedModeVelocity(vx, vy, h.velocity.x, h.velocity.y, h.speed, mode);
		h.sprite->SetVelocity(vx, vy);
	}
}

void ImageHoleObject::ResetSpeedToNormal()   // 0x4af420
{
	if (m_speedMode == 1) return;
	for (uint32_t i = 0; i < m_header.count; i++) {
		float a, b;
		Sprite *s = m_header.holes[i].sprite.get();
		s->GetVelocity(&a, &b);
		if (m_speedMode == 0) s->SetVelocity((float)((double)kSpeedStep * a), (float)((double)kSpeedStep * b));
		else s->SetVelocity((float)((double)a / (double)kSpeedStep), (float)((double)b / (double)kSpeedStep));
	}
	m_speedMode = 1;
}

void ImageHoleObject::OnToggle(int id, bool)   // v21 0x4a8a40
{
	switch (id) {
	case 0xa28: SetSpeedMode(0); break;
	case 0xa29: SetSpeedMode(1); break;
	case 0xa2a: SetSpeedMode(2); break;
	}
}

LRESULT ImageHoleObject::HandleMsg(HWND h, UINT msg, WPARAM wp, LPARAM lp)   // 0x4a8a70
{
	switch (msg) {
	case WM_SETCURSOR:
		if (m_hintMode) {
			if (HCURSOR c = LoadCursorA(nullptr, MAKEINTRESOURCEA(0x6f))) {
				SetCursor(c);
				return 1;
			}
		}
		return CBasePuzzle::HandleMsg(h, msg, wp, lp);
	case WM_ERASEBKGND:
		return 1;
	case WM_PAINT: {
		PAINTSTRUCT ps;
		BeginPaint(h, &ps);
		RECT rc = ps.rcPaint;
		if (m_paused) {
			PaintBackdrop(&m_work);   // (into the back buffer, as the exe's DC of m_work)
			HDC src = CreateSurfaceDC(m_work);
			BitBlt(ps.hdc, rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top, src, rc.left, rc.top, kRopSrcCopy);
			DeleteDC(src);
		} else if (m_finished) {
			HDC src = CreateSurfaceDC(m_picture);
			BitBlt(ps.hdc, rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top, src, rc.left, rc.top, kRopSrcCopy);
			DeleteDC(src);
		} else if (m_work.HasPixels()) {
			HDC src = CreateSurfaceDC(m_work);
			BitBlt(ps.hdc, rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top, src, rc.left, rc.top, kRopSrcCopy);
			DeleteDC(src);
		}
		PaintOverlays(ps.hdc);
		EndPaint(h, &ps);
		return 0;
	}
	case WM_KEYDOWN:
		if (!m_paused) {
			if (wp == 9) SelectNextHole();
			return 0;
		}
		return CBasePuzzle::HandleMsg(h, msg, wp, lp);
	case WM_TIMER:
		switch (wp) {
		case 0xbb5:
			KillTimer(m_hwndPuzzle, 0xbb5);
			m_lessonState = 3;
			ShowTip(m_text[7], kTipPos, 0x270, 1);
			break;
		case 0xbb6:
			KillTimer(m_hwndPuzzle, 0xbb6);
			m_lessonState = 2;
			ShowTip(m_text[5], kTipPos, 0x270, 1);
			break;
		case 2999:
			EndSpeedBoost();
			break;
		}
		break;
	case WM_LBUTTONDOWN:
		if (!m_paused && !m_boostActive) {
			// (with m_devFlag a Ctrl+click is CheatLockSelected: never in the retail game, g_005ba4b1 is only written 0)
			if (m_devFlag && (wp & 8)) CheatLockSelected();
			else OnLButtonDown(lp);
		}
		return CBasePuzzle::HandleMsg(h, msg, wp, lp);
	}
	return CBasePuzzle::HandleMsg(h, msg, wp, lp);
}

// ================================================================ the hook's texts and points (src_test/testhook.cpp)
namespace {
int F2i(float f) { return (int)(f < 0 ? (double)f - 0.5f : (double)f + 0.5f); }   // th_f2i (its float argument)
int D2i(double d) { return (int)(d < 0 ? d - 0.5 : d + 0.5); }                      // th_d2i
}

std::string HookStateText(ImageHoleObject &o)   // th_ihstate (docs/EVENT_LOG.md v8)
{
	char line[400];
	std::string t;
	Header &h = o.m_header;
	std::snprintf(line, sizeof line, "imagehole: holes %lu selected %d strikes %lu ended %d finished %d speedmode %d boost %d ping %d strikemark %d paused %d hint %d "
	              "lesson %d clock %d\n", (unsigned long)h.count, o.m_selected, (unsigned long)h.strikes, (int)o.m_ended, (int)o.m_finished, o.m_speedMode,
	              (int)o.m_boostActive, (int)o.m_pingOn, (int)o.m_strikeMarkOn, (int)o.m_paused, (int)o.m_hintMode, o.m_lessonState, D2i(o.m_clock * 1000.0));
	t += line;
	for (uint32_t i = 0; i < h.count && i < 32 && i < h.holes.size(); i++) {
		Hole &x = h.holes[i];
		const Sprite *s = x.sprite.get();
		std::snprintf(line, sizeof line, " hole %lu locked %d pos %d,%d vel %d,%d sclock %d scale %d ghost %d speed %d home %ld,%ld\n", (unsigned long)i, (int)x.locked,
		              s ? F2i(s->x * 1000) : 0, s ? F2i(s->y * 1000) : 0, s ? F2i(s->vx * 1000) : 0, s ? F2i(s->vy * 1000) : 0, s ? F2i(s->clock * 1000) : 0,
		              F2i(x.scale * 1000), F2i(x.ghostScale * 1000), F2i(x.speed * 1000), (long)x.target.x, (long)x.target.y);
		t += line;
	}
	std::snprintf(line, sizeof line, "imagehole: %lu holes\n", (unsigned long)h.count);
	t += line;
	return t;
}

namespace {
// th_surf's text with the port's values: a pointer is written 00000001 when the exe's would be non-zero (tests/m27_compare.py reads
// only zero / non-zero of the pointers), refs = the holders of the pixels, hbm 1 = a DIB section (the loaders' Attach), 0 = a heap block
std::string SurfText(const char *tag, const Surface *s)
{
	char one[200];
	if (!s || !s->HasPixels()) {
		std::snprintf(one, sizeof one, " %s{refs 00000001=1 data 00000000 mask 00000000 hbm 00000000 bits 00000000 0x0x0}", tag);
		return one;
	}
	std::snprintf(one, sizeof one, " %s{refs 00000001=1 data 00000001 mask %08x hbm %08x bits 00000001 %dx%dx%d}", tag, s->Mask() ? 1u : 0u,
	              s->Data().dib ? 1u : 0u, s->Width(), s->Height(), s->Depth());
	return one;
}
} // namespace

std::string HookDumpText(ImageHoleObject &o)   // th_dumpimagehole
{
	char line[700];
	Header &h = o.m_header;
	std::string t;
	std::snprintf(line, sizeof line, "imagehole: count %lu holes %08x colour %06lx outline %06lx ended %d finished %d devflag %d\n ", (unsigned long)h.count,
	              h.holes.empty() ? 0u : 1u, (unsigned long)h.colour, (unsigned long)h.outline, (int)o.m_ended, (int)o.m_finished, (int)o.m_devFlag);
	t += line;
	t += SurfText("picture", &o.m_picture) + SurfText("mask", &o.m_mask) + "\n";
	for (uint32_t i = 0; i < h.count && i < 12 && i < h.holes.size(); i++) {
		Hole &x = h.holes[i];
		std::snprintf(line, sizeof line, " hole %lu: locked %d rect %ld,%ld,%ld,%ld key %06lx sprite %08x scaled %08x ghost %08x", (unsigned long)i, (int)x.locked,
		              (long)x.rect.left, (long)x.rect.top, (long)x.rect.right, (long)x.rect.bottom, (unsigned long)x.key, x.sprite ? 1u : 0u, x.scaled ? 1u : 0u,
		              x.ghost ? 1u : 0u);
		t += line;
		if (x.sprite) {
			std::snprintf(line, sizeof line, " size %ldx%ld", (long)x.sprite->width, (long)x.sprite->height);
			t += line;
			t += SurfText("img", &x.sprite->img);
		}
		t += "\n";
	}
	return t;
}

namespace {
// th_ihop: 1 = the mask is opaque (0) at sprite pixel (x, y)
bool Opaque(const Surface *m, int w, int h, int x, int y)
{
	if (!m || x < 0 || y < 0 || x >= w || y >= h) return false;
	const uint8_t *pp = m->Lock() + (int64_t)m->Pitch() * y;
	unsigned v;
	switch (m->Depth()) {
	case 1: v = (pp[x >> 3] >> (~x & 7)) & 1; break;
	case 4: v = (x & 1) ? (pp[x >> 1] & 0xf) : (pp[x >> 1] >> 4); break;
	case 8: v = pp[x]; break;
	case 16: v = pp[x * 2 + 1] * 0x100u + pp[x * 2]; break;
	default: return false;
	}
	return v == 0;
}
} // namespace

bool HookPoint(const Sprite &s, int wx, int wy, int &ox, int &oy)   // th_ihpoint (v3)
{
	const Surface *m = s.img.Mask();
	if (!m || !m->HasPixels()) return false;
	int px = (int)s.x, py = (int)s.y, w = s.width, h = s.height;
	long best = -1;
	int bx = 0, by = 0;
	for (int y = 1; y < h - 1; y += 2)
		for (int x = 1; x < w - 1; x += 2) {
			const uint8_t *pp = m->Lock() + (int64_t)m->Pitch() * y;
			unsigned v;
			switch (m->Depth()) {
			case 1: v = (pp[x >> 3] >> (~x & 7)) & 1; break;
			case 4: v = (x & 1) ? (pp[x >> 1] & 0xf) : (pp[x >> 1] >> 4); break;
			case 8: v = pp[x]; break;
			case 16: v = pp[x * 2 + 1] * 0x100u + pp[x * 2]; break;
			default: return false;
			}
			if (v) continue;
			long dx = (long)(px + x - wx), dy = (long)(py + y - wy), d = dx * dx + dy * dy;
			if (best < 0 || d < best) { best = d; bx = px + x; by = py + y; }
		}
	if (best < 0) return false;
	ox = bx;
	oy = by;
	return true;
}

bool HookLockPoint(const Sprite &s, int hx, int hy, int &ox, int &oy, int *count)   // th_ihlockpoint (PORT26 v4)
{
	const Surface *m = s.img.Mask();
	if (!m || !m->HasPixels()) return false;
	int w = s.width, h = s.height, ix = (int)s.x, iy = (int)s.y;
	long best = -1, sx = 0, sy = 0;
	int bx = 0, by = 0, n = 0;
	for (int pass = 0; pass < 2; pass++) {
		int cx = n ? (int)(sx / n) : 0, cy = n ? (int)(sy / n) : 0;
		for (int fy = iy; fy < iy + h; fy++)
			for (int fx = ix; fx < ix + w; fx++) {
				bool ok = true;
				for (int ey = -1; ey <= 1 && ok; ey++)
					for (int ex = -1; ex <= 1 && ok; ex++)
						ok = Opaque(m, w, h, fx + ex - ix, fy + ey - iy) && Opaque(m, w, h, fx + ex - hx, fy + ey - hy);
				if (!ok) continue;
				if (pass == 0) { sx += fx; sy += fy; n++; continue; }
				long d = (long)(fx - cx) * (fx - cx) + (long)(fy - cy) * (fy - cy);
				if (best < 0 || d < best) { best = d; bx = fx; by = fy; }
			}
		if (!n) return false;
	}
	if (count) *count = n;
	ox = bx;
	oy = by;
	return true;
}

// CITY1 begin (hook 9.2 `set ihaim drawn`: build/HOOK92/hook/testhook.cpp th_ihdrawn / th_ihpoint / th_ihlockpoint with DRW)
const Sprite &HookDrawn(const Hole &h, bool aimDrawn)
{
	return (aimDrawn && h.scale != 1.0f && h.scaled) ? *h.scaled : *h.sprite;
}

bool HookPoint(const Sprite &s, const Sprite &drw, int wx, int wy, int &ox, int &oy)
{
	const Surface *m = drw.img.Mask();
	if (!m || !m->HasPixels()) return false;
	int px = (int)s.x, py = (int)s.y, w = drw.width, h = drw.height;   // S's place, DRW's size and mask
	long best = -1;
	int bx = 0, by = 0;
	for (int y = 1; y < h - 1; y += 2)
		for (int x = 1; x < w - 1; x += 2) {
			if (!Opaque(m, w, h, x, y)) continue;
			long dx = (long)(px + x - wx), dy = (long)(py + y - wy), d = dx * dx + dy * dy;
			if (best < 0 || d < best) { best = d; bx = px + x; by = py + y; }
		}
	if (best < 0) return false;
	ox = bx;
	oy = by;
	return true;
}

bool HookLockPoint(const Sprite &s, const Sprite &drw, int hx, int hy, int &ox, int &oy, int *count)
{
	const Surface *m = s.img.Mask(), *dm = drw.img.Mask();
	if (!m || !m->HasPixels() || !dm || !dm->HasPixels()) return false;
	int w = s.width, h = s.height, ix = (int)s.x, iy = (int)s.y, dw = drw.width, dh = drw.height;
	long best = -1, sx = 0, sy = 0;
	int bx = 0, by = 0, n = 0;
	for (int pass = 0; pass < 2; pass++) {
		int cx = n ? (int)(sx / n) : 0, cy = n ? (int)(sy / n) : 0;
		for (int fy = iy; fy < iy + dh; fy++)   // the field points under the DRAWN sprite now
			for (int fx = ix; fx < ix + dw; fx++) {
				bool ok = true;
				for (int ey = -1; ey <= 1 && ok; ey++)
					for (int ex = -1; ex <= 1 && ok; ex++)
						ok = Opaque(dm, dw, dh, fx + ex - ix, fy + ey - iy) && Opaque(m, w, h, fx + ex - hx, fy + ey - hy);
				if (!ok) continue;
				if (pass == 0) { sx += fx; sy += fy; n++; continue; }
				long d = (long)(fx - cx) * (fx - cx) + (long)(fy - cy) * (fy - cy);
				if (best < 0 || d < best) { best = d; bx = fx; by = fy; }
			}
		if (!n) return false;
	}
	if (count) *count = n;
	ox = bx;
	oy = by;
	return true;
}
// CITY1 end

} // namespace ih
} // namespace pb
