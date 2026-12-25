// findfill.cpp -- M29 (PORT-FF): CFindNFillObject, the Find and Fill puzzle (pb/findfill.h; src_tu/tu058 .. tu066). Every function names
// the exe's address; "PORT:" marks a deviation; "FLOAT:" says how the exe computes (docs/X87.md: the x87 at 53 bits = double here).
#include "pb/findfill.h"
#include "pb/focuspoint.h"   // M34: focus::gdi98::StretchBlt (Windows 98's COLORONCOLOR stretch, measured in M11 / M15)
#include "pb/disk.h"
#include "pb/evlog.h"
#include "pb/multi.h"
// GDI1 begin
#include "pb/surface_gdi.h"   // the shared raster rules
// GDI1 end

#include <algorithm>
#include <climits>
#include <cmath>
#include <cstdlib>
#include <cstdio>
#include <cstring>

namespace pb {
namespace ff {

using namespace pbwin;

// __ftol 0x535f0c: a 64-bit fistp with truncation, the int its low dword. NaN (the cylinder's sqrt of a negative) or out of the 64-bit
// range = the indefinite 0x8000000000000000: low dword 0; beyond the int range the low dword wraps. MEASURED in the emulator (the exe's
// ScreenToGrid gives y = -32 where sqrt(1 - x^2 / r^2) is NaN: h = 0); the first port (INT_MIN) differed there.
int FtoL(double v)
{
	if (!(v > -9223372036854775808.0 && v < 9223372036854775808.0)) return 0;
	return (int)(uint32_t)(uint64_t)(int64_t)v;
}

namespace {
const double kPi = 3.141592653589793;     // g_00589bb0 (this object's copy of PI)
const double kTwoPi = kPi * 2.0;          // s_pbTwoPi (the header static PI * 2.0 of TU 58 / 60: 0x5bb640 / 0x5bb6c8)
const double kTilt = 0.05555555555555556; // 0x589d48 (10 / 180, the exe's value 0x3fac71c71c71c71d)
const int kTools = 5;                     // g_00589dd4
const int kTrayW = 0x8c, kTrayH = 0x79;   // g_00589e30 / g_00589e34 (the tray cell 140 x 121)
const int kTrayX = 10, kTrayY = 11, kTrayStep = 131;   // g_005bb698 / g_005bb6b0.y
const double kSolStart = 0.25, kSolFly = 0.75, kSolHold = 2.0, kSolShow = 0.75, kSolShrink = 0.75;   // 0x589d88 .. 0x589db8
const char *const kFile = "Puzzle.fnf";   // g_005a9b58
const char *const kToolArt[6] = {"blue", "yllw", "red", "grn", "fill", "erase"};   // g_00589bb8 (file-name stems)
const POINT kHintPos{0xd2, 0x28};          // v25's PbPoint(0xd2, 0x28)
const POINT kLessonPos{0xc6, 0xf};         // AdvanceLesson's PbPoint(0xc6, 0xf)

ExeData g_data;
double g_viewClock = 0.0;   // g_005bb650
int g_hintColour = 0;       // g_005bb658

unsigned BitCount(unsigned x)   // f_004a0b40
{
	unsigned n = 0;
	for (; x; x &= x - 1) n++;
	return n;
}
int HighestBit(unsigned v)   // f_004a0bb0 (bsr; callers never pass 0)
{
	int i = 31;
	while (i > 0 && !(v >> i)) i--;
	return i;
}
unsigned HighestBitMask(unsigned v) { return v ? 1u << HighestBit(v) : 0; }   // f_004a0ba0 (bsr / rol; never 0 here)

std::string ExeString(uint32_t id)   // LoadString(id, m_hInstance) / LoadString(id, 0): the exe's own table
{
	std::string s;
	if (const StringTables *t = FW().strings) t->Get(StringModule::Exe, id, s);
	return s;
}
bool LangText(uint32_t id, std::string &out)   // CStr::LoadString(id, m_hStrings): the language module; false when absent / empty
{
	out.clear();
	const StringTables *t = FW().strings;
	return t && t->Get(StringModule::Lang, id, out);
}

CButton *FindButton(unsigned key)   // FnButton: the registry lookup + dynamic_cast<CButton *>
{
	CScreenObject *o = FW().Obj(key);
	return o && o->Type() == 1 ? static_cast<CButton *>(o) : nullptr;
}
// FnBtn::Enable / EnableD / EnableE: f2dd (the DISABLED flag) = e; when shown: the disabled face made on demand, invalidated
void SetDisabled(CButton *b, bool d)
{
	if (!b) return;   // PORT: v13 / OnSolved dereference a missing button in the exe (never missing while the puzzle runs)
	b->f2dd = d;
	if (b->m_bShown) {
		if (d && !b->bmp.HasPixels()) b->CreateDisabled();
		b->Invalidate();
	}
}

// the little-endian reader of CMemStream::r1 0x4979f0 (PORT: bounded; the exe's memcpy read past a short buffer)
struct Rd {
	const std::vector<uint8_t> &b;
	size_t &at;
	bool Get(void *p, size_t n)
	{
		if (at + n > b.size()) { at = b.size(); return false; }
		if (n) std::memcpy(p, b.data() + at, n);
		at += n;
		return true;
	}
	bool I32(int32_t &v) { uint8_t q[4]; if (!Get(q, 4)) return false; v = (int32_t)((uint32_t)q[0] | (uint32_t)q[1] << 8 | (uint32_t)q[2] << 16 | (uint32_t)q[3] << 24); return true; }
	bool U32(uint32_t &v) { int32_t t; if (!I32(t)) return false; v = (uint32_t)t; return true; }
	bool F64(double &v) { uint8_t q[8]; if (!Get(q, 8)) return false; uint64_t u = 0; for (int i = 7; i >= 0; i--) u = u << 8 | q[i]; std::memcpy(&v, &u, 8); return true; }
	bool Str(std::string &s)   // CStream::ReadStr 0x4dbc20: a length, then that many bytes (PORT: a negative length fails)
	{
		int32_t n;
		if (!I32(n) || n < 0 || (size_t)n > b.size() - at) { at = b.size(); return false; }
		s.assign((const char *)b.data() + at, (size_t)n);
		at += (size_t)n;
		return true;
	}
};
struct Wr {
	std::vector<uint8_t> b;
	void Put(const void *p, size_t n) { const uint8_t *q = (const uint8_t *)p; b.insert(b.end(), q, q + n); }
	void I32(int32_t v) { for (int i = 0; i < 4; i++) b.push_back((uint8_t)((uint32_t)v >> (8 * i))); }
	void F64(double v) { uint64_t u; std::memcpy(&u, &v, 8); for (int i = 0; i < 8; i++) b.push_back((uint8_t)(u >> (8 * i))); }
	void Str(const std::string &s) { I32((int32_t)s.size()); Put(s.data(), s.size()); }   // WriteStr 0x4dbc80
};

// CStreamableDIB::Load 0x4a05c0: width, height, depth (Create 0x47df70), then pitch x height bytes
bool LoadDib(Rd &r, Surface &s)
{
	int32_t w, h, bpp;
	if (!r.I32(w) || !r.I32(h) || !r.I32(bpp)) return false;
	if (!s.Create(w, h, bpp)) return false;
	int64_t n = (int64_t)s.Pitch() * h;
	if (!s.HasPixels()) n = 0;   // (Create with a zero size keeps no pixels: the exe's pitch stays 0)
	if (n < 0) return false;
	if (n == 0) return true;
	std::vector<uint8_t> tmp((size_t)n);
	if (!r.Get(tmp.data(), (size_t)n)) return false;
	std::memcpy(s.Data().store.data(), tmp.data(), (size_t)n);
	return true;
}
// CStreamableDIB::Save 0x4a0680 (ORIGINAL DEFECT kept: a 24-bit picture writes width x height x 3 bytes, Load reads pitch x height)
void SaveDib(Wr &w, const Surface &s)
{
	w.I32(s.Width());
	w.I32(s.Height());
	w.I32(s.Depth());
	int64_t n = (int64_t)s.Pitch() * s.Height();
	if (s.Depth() == 24) n = (int64_t)s.Width() * s.Height() * 3;
	if (!s.HasPixels()) n = 0;
	if (n > 0) w.Put(s.Data().store.data(), (size_t)std::min<int64_t>(n, (int64_t)s.Data().store.size()));
}

// CContour::Load 0x49d200 (LoadChain 0x49d700, LoadOutlineSet 0x49d9c0, LoadOutlineEntry 0x49da30)
bool LoadContour(Rd &r, Contour &c)
{
	int32_t n;
	bool ok = r.I32(n);
	if (ok) {
		c.b.clear();
		for (int i = 0; ok && i < n; i++) {
			uint32_t key;
			ok = r.U32(key);
			if (!ok) break;
			Chain &x = c.b[key];
			x.n = (int)key;
			int32_t cnt = 0;
			int32_t bb[4];
			ok = r.F64(x.px) && r.F64(x.py);
			if (ok) {
				ok = r.I32(bb[0]) && r.I32(bb[1]) && r.I32(bb[2]) && r.I32(bb[3]);
				if (ok) { x.bb = Rect{bb[0], bb[1], bb[2], bb[3]}; ok = r.I32(cnt); }
			}
			for (int k = 0; ok && k < cnt; k++) {
				int32_t len = 0, dir = 0;
				ok = r.I32(len) && r.I32(dir);
				if (ok) x.steps.push_back({len, dir});
			}
		}
	}
	if (ok) ok = r.I32(n);
	if (ok) {
		c.a.clear();
		for (int i = 0; ok && i < n; i++) {
			uint32_t key;
			ok = r.U32(key);
			if (!ok) break;
			auto &va = c.a[key];
			int32_t cnt;
			ok = r.I32(cnt);
			for (int k = 0; ok && k < cnt; k++) {
				int32_t rk;
				ok = r.I32(rk);
				if (!ok) break;
				auto &vr = va[rk];
				int32_t m;
				ok = r.I32(m);
				for (int j = 0; ok && j < m; j++) {
					Span sp;
					ok = r.F64(sp.lo) && r.F64(sp.hi);
					if (ok) vr.push_back(sp);
				}
			}
		}
	}
	if (ok) ok = r.I32(c.originX) && r.I32(c.originY);
	if (ok) ok = r.F64(c.scale) && r.F64(c.angle);
	return ok;
}
void SaveContour(Wr &w, const Contour &c)   // CContour::Save 0x49d310 (SaveChain 0x49dcd0, SaveOutlineSet 0x49ddf0, SaveOutlineEntry 0x49de80)
{
	w.I32((int32_t)c.b.size());
	for (auto &e : c.b) {
		w.I32((int32_t)e.first);
		w.F64(e.second.px);
		w.F64(e.second.py);
		w.I32(e.second.bb.left); w.I32(e.second.bb.top); w.I32(e.second.bb.right); w.I32(e.second.bb.bottom);
		w.I32((int32_t)e.second.steps.size());
		for (auto &s : e.second.steps) { w.I32(s.first); w.I32(s.second); }
	}
	w.I32((int32_t)c.a.size());
	for (auto &e : c.a) {
		w.I32((int32_t)e.first);
		w.I32((int32_t)e.second.size());
		for (auto &r : e.second) {
			w.I32(r.first);
			w.I32((int32_t)r.second.size());
			for (auto &s : r.second) { w.F64(s.lo); w.F64(s.hi); }
		}
	}
	w.I32(c.originX);
	w.I32(c.originY);
	w.F64(c.scale);
	w.F64(c.angle);
}
} // namespace

bool MakeScrollArrows(Collage &c, FindFillObject *o);   // M34 (below, with the drawing)

const ExeData &Data() { return g_data; }
double &ViewClock() { return g_viewClock; }
int &HintColour() { return g_hintColour; }

bool LoadExeData(const std::string &path)   // the .data of bin/PANDORA.EUL (PE sections; the addresses of the exe's image)
{
	DiskFile f;
	if (path.empty() || !f.Open(path, nullptr, true)) return false;
	std::vector<uint8_t> d(f.Size());
	f.Seek(0, kSeekBegin);
	bool ok = d.empty() || f.Read(d.data(), (uint32_t)d.size());
	f.Close();
	if (!ok || d.size() < 0x400) return false;
	auto u16 = [&](size_t o) { return o + 2 <= d.size() ? (uint32_t)d[o] | (uint32_t)d[o + 1] << 8 : 0u; };
	auto u32 = [&](size_t o) { return o + 4 <= d.size() ? u16(o) | u16(o + 2) << 16 : 0u; };
	size_t pe = u32(0x3c);
	uint32_t nsec = u16(pe + 6), opt = u16(pe + 20), base = u32(pe + 24 + 28);
	auto at = [&](uint32_t va, size_t n, uint8_t *out) {
		for (uint32_t i = 0; i < nsec; i++) {
			size_t o = pe + 24 + opt + 40 * i;
			uint32_t vs = u32(o + 8), sva = base + u32(o + 12), rs = u32(o + 16), rp = u32(o + 20);
			uint32_t span = vs > rs ? vs : rs;
			if (va >= sva && va + n <= sva + span) {
				for (size_t k = 0; k < n; k++) {
					size_t fo = rp + (va - sva) + k;
					out[k] = (va - sva + k < rs && fo < d.size()) ? d[fo] : 0;
				}
				return true;
			}
		}
		return false;
	};
	uint8_t col[48], sp[4];
	if (!at(0x589d18, 48, col) || !at(0x5adb20, 4, sp)) return false;
	for (int i = 0; i < 12; i++) g_data.hintColours[i] = (uint32_t)col[4 * i] | (uint32_t)col[4 * i + 1] << 8 | (uint32_t)col[4 * i + 2] << 16 | (uint32_t)col[4 * i + 3] << 24;
	g_data.specialOn = sp[0];
	g_data.special = (uint16_t)(sp[2] | sp[3] << 8);
	uint8_t dro[1], fly[4], pen[4];   // M34 (the drawing): g_005adadc, g_00589e48, g_00589e18
	if (!at(0x5adadc, 1, dro) || !at(0x589e48, 4, fly) || !at(0x589e18, 4, pen)) return false;
	g_data.drawOutlines = dro[0];
	g_data.flyColour = (uint32_t)fly[0] | (uint32_t)fly[1] << 8 | (uint32_t)fly[2] << 16 | (uint32_t)fly[3] << 24;
	g_data.flyPen = (int32_t)((uint32_t)pen[0] | (uint32_t)pen[1] << 8 | (uint32_t)pen[2] << 16 | (uint32_t)pen[3] << 24);
	g_data.ok = true;
	return true;
}

// ================================================================ CVennMap
bool VennMap::Resize(int nw, int nh)   // 0x49cf10
{
	w = nw;
	h = nh;
	if (nw < 0 || nh < 0 || (int64_t)nw * nh > (1 << 26)) { cells.clear(); return false; }   // PORT: operator new of a negative / absurd size
	cells.assign((size_t)nw * (size_t)nh, 0);
	return true;
}

int VennMap::ClearFills()   // 0x49c680
{
	for (uint16_t &c : cells) c &= 0xfff8;
	return 1;
}

unsigned VennMap::GetRegionMask(int x, int y) const   // 0x497ba0
{
	if (y < h && x < w) {
		if (x < 0 || y < 0) return 0;   // PORT: the exe reads before the grid (no caller passes a negative cell: ScreenToGrid's three views)
		return cells[(size_t)(w * y + x)] & kRegion;
	}
	return 0;
}

int VennMap::FloodFill(int x0, int y0, unsigned val)   // 0x49c6b0
{
	const int limX = w - 1, limY = h - 1, pitch = w;
	const size_t base = stack.size();
	int count = 0;
	const ptrdiff_t p0 = (ptrdiff_t)y0 * pitch + x0;
	Push((size_t)p0, x0, y0);
	const uint16_t region = (uint16_t)(cells[(size_t)p0] & kRegion);
	const uint16_t tile = (uint16_t)(val & 7), flag = (uint16_t)(val & 8);
	auto same = [&](ptrdiff_t i) { return region == (cells[(size_t)i] & kRegion) && tile != (cells[(size_t)i] & kFill); };
	while (stack.size() != base) {
		Seg e = stack.back();
		stack.pop_back();
		int x = (uint16_t)e.x, y = (uint16_t)e.y;   // (VennSeg holds the point as unsigned shorts)
		ptrdiff_t p = (ptrdiff_t)e.p;
		int xl = x;
		ptrdiff_t pl = p;
		while (xl >= 0 && same(pl)) { xl--; pl--; }
		xl++;
		pl++;
		int xr = x;
		ptrdiff_t pr = p;
		while (xr <= limX && same(pr)) { xr++; pr++; }
		xr--;
		pr--;
		if (y > 0) {
			if (limY > y) {
				ptrdiff_t up = pl - pitch, dn = pl + pitch;
				bool fu = true, fd = true;
				for (; xl <= xr; xl++, pl++, up++, dn++) {
					count++;
					cells[(size_t)pl] = (uint16_t)((cells[(size_t)pl] & kRegion) | flag | tile);
					if (same(up)) {
						if (fu) { Push((size_t)up, xl, y - 1); fu = false; }
					} else fu = true;
					if (same(dn)) {
						if (fd) { fd = false; Push((size_t)dn, xl, y + 1); }
					} else fd = true;
				}
			} else {
				ptrdiff_t up = pl - pitch;
				bool fu = true;
				for (; xl <= xr; xl++, pl++, up++) {
					count++;
					cells[(size_t)pl] = (uint16_t)((cells[(size_t)pl] & kRegion) | flag | tile);
					if (same(up)) {
						if (fu) { fu = false; Push((size_t)up, xl, y - 1); }
					} else fu = true;
				}
			}
		} else {
			ptrdiff_t dn = pl + pitch;
			bool fd = true;
			for (; xl <= xr; xl++, pl++, dn++) {
				count++;
				cells[(size_t)pl] = (uint16_t)((cells[(size_t)pl] & kRegion) | flag | tile);
				// ORIGINAL DEFECT (tu062): the edge test reads the last cell of the right scan (*pr), not the cell below
				if (region == (cells[(size_t)dn] & kRegion) && tile != (cells[(size_t)pr] & kFill)) {
					if (fd) { fd = false; Push((size_t)dn, xl, y + 1); }
				} else fd = true;
			}
		}
	}
	return count;
}

bool VennMap::RemoveTarget(unsigned n)   // 0x49cb40
{
	const int limX = w - 1, limY = h - 1;
	const unsigned bit = 1u << (n + 4);
	const size_t base = stack.size();
	auto same = [](unsigned v, unsigned m) { return m == (v & kRegion) && (v & kFill); };
	size_t cell = 0;
	for (int y = 0; y <= limY; y++) {
		for (int x = 0; x <= limX; x++, cell++) {
			uint16_t c = cells[cell];
			if (bit & c & kRegion) {
				cells[cell] = (uint16_t)(~(bit | 7) & c);
				if (g_data.specialOn && (cells[cell] & kTiny)) cells[cell] &= 0xfff7;
				n = cells[cell] & kRegion;
				if (x > 0 && same(cells[cell - 1], n)) {
					Push(cell - 1, x - 1, y, (uint16_t)(cells[cell - 1] & kFill));
					FloodFill(x - 1, y, 0);
				}
				if (limX > x && same(cells[cell + 1], n)) {
					Push(cell + 1, x + 1, y, (uint16_t)(cells[cell + 1] & kFill));
					FloodFill(x + 1, y, 0);
				}
				// ORIGINAL QUIRK (tu062): the vertical neighbours are TESTED w - 1 cells away (the diagonal cell); the point pushed and
				// flooded is the cell above / below, its fill the diagonal cell's
				size_t q = cell - (size_t)limX;
				if (y > 0 && same(cells[q], n)) {
					Push(q, x, y - 1, (uint16_t)(cells[q] & kFill));
					FloodFill(x, y - 1, 0);
				}
				q = cell + (size_t)limX;
				if (limY > y && same(cells[q], n)) {
					Push(q, x, y + 1, (uint16_t)(cells[q] & kFill));
					FloodFill(x, y + 1, 0);
				}
			}
		}
	}
	bool r = base != stack.size();
	while (stack.size() != base) {
		Seg s = stack.back();
		stack.pop_back();
		int px = (uint16_t)s.x, py = (uint16_t)s.y;
		if (RegionAt(px, py) && !(kTiny & cells[(size_t)(w * py + px)])) FloodFill(px, py, s.z);
	}
	FlagSmallRegions();
	return r;
}

void VennMap::CollectFillMasks(unsigned *andA, unsigned *orA)   // 0x49cf50
{
	for (int i = 5; i-- > 0;) {
		andA[i] = 0xffffffffu;
		orA[i] = 0;
	}
	for (int k = 0; k < Count(); k++) {
		unsigned c = cells[(size_t)k];
		unsigned t = c & kFill, m = c & kRegion;
		if (m != 0 && (kTiny & c) == 0)
			for (unsigned j = 0; j < 5; j++) {
				if (j == t) andA[j] &= m;
				else orA[j] |= m;
			}
	}
}

int VennMap::GetSolvedMask()   // 0x49cec0
{
	unsigned andA[5], orA[5], acc = 0;
	CollectFillMasks(andA, orA);
	for (int i = 1; i < 5; i++) {
		unsigned v = (orA[i] ^ andA[i]) & andA[i];
		if (BitCount(v) == 1) acc |= v;
	}
	return (int)acc >> 4;
}

void VennMap::FlagSmallRegions()   // 0x49cff0
{
	size_t i = 0;
	for (int y = 0; y < h; y++)
		for (int x = 0; x < w; x++, i++)
			if ((cells[i] & kRegion) && !(kFill & cells[i])) {
				if (FloodFill(x, y, 6) < 0x55) FloodFill(x, y, 0xf);
				else FloodFill(x, y, 7);
			}
	for (uint16_t &c : cells)
		if ((c & 7) == 7) c &= 0xfff8;
}

// ================================================================ CContour (CChains part)
int Contour::GetKeyAt(int idx) const   // 0x570cb0 over tree B
{
	int i = 0;
	for (auto &e : b) {
		if (i == idx) return (int)e.first;
		i++;
	}
	return -1;
}

int Contour::ChainsHitTest(const double *pos)   // 0x572720 (row lookup 0x572790: k = (int)(y + 0.5) through operator[] of tree A)
{
	if (pos[0] >= 0.0 && pos[1] >= 0.0) {
		for (auto &e : a) {
			int k = FtoL(pos[1] + 0.5);
			auto f = e.second.find(k);
			if (f != e.second.end())
				for (const Span &s : f->second)
					if (pos[0] >= s.lo && pos[0] <= s.hi) return (int)e.first;
		}
	}
	return -1;
}

bool Contour::HitTest(int px, int py)   // 0x49d5c0. FLOAT: cos / sin of -angle (fcos / fsin: the C library's here), the products and the
{                                       // difference in registers, truncated (__ftol); the quotient by the scale truncated again
	Rect bb;
	unsigned idx = (unsigned)GetKeyAt(0);
	if (idx == 0xffffffffu) bb = Rect{-1, -1, -1, -1};
	else bb = b[idx].bb;
	double c = std::cos(-angle);
	int dx = px - originX, dy = py - originY;
	double s = std::sin(-angle);
	int rx = FtoL(dx * c - dy * s);
	int ry = FtoL(dy * c + dx * s);
	rx = FtoL(rx / scale);
	ry = FtoL(ry / scale);
	rx += (bb.right + bb.left) / 2;
	ry += (bb.bottom + bb.top) / 2;
	double pos[2] = {(double)rx, (double)ry};
	return ChainsHitTest(pos) != -1;
}

bool Tray::HasUnfoundTarget() const   // 0x49faa0
{
	int i = (int)targets.size();
	while (i-- != 0)
		if ((targets[(size_t)i]->found & 1) != 1) break;
	return i >= 0;
}

// ================================================================ CCollage
namespace {
// CTray::Load 0x49f500 (the target limit: the collage's CountTargets < 12, counted over the trays ALREADY in the collage: this tray is
// pushed after its Load, so its own targets do not count)
bool LoadTray(Rd &r, Tray &t, const Collage &c)
{
	if (!LoadDib(r, t.strip)) return false;
	int32_t n;
	if (!r.I32(n)) return false;
	t.targets.clear();
	while (n-- != 0) {
		std::unique_ptr<Target> g(new Target);
		g->owner = &t;
		// CTarget::Load 0x49ffa0: picture, contour, name, flags (each only when the one before succeeded)
		bool ok = LoadDib(r, g->pic) && LoadContour(r, g->contour) && r.Str(g->name) && r.Get(&g->found, 1);
		if (!ok) return false;
		if (c.CountTargets() >= 12) return false;
		t.targets.push_back(std::move(g));
	}
	return r.Str(t.photo) && r.Str(t.mask);
}
} // namespace

int Collage::CountTargets() const   // 0x49ad00
{
	int n = 0;
	for (size_t i = trays.size(); i-- > 0;) n += (int)trays[i]->targets.size();
	return n;
}

Target *Collage::TargetAt(int k, Tray **tray)
{
	int n = 0;
	for (auto &t : trays) {
		int m = (int)t->targets.size();
		if (k >= n && k < n + m) {
			if (tray) *tray = t.get();
			return t->targets[(size_t)(k - n)].get();
		}
		n += m;
	}
	return nullptr;
}

bool Collage::Load(const std::vector<uint8_t> &b, size_t &at, FindFillObject *owner)   // 0x499ff0
{
	Rd r{b, at};
	int32_t magic, ver, count = 0;
	if (!r.I32(magic) || magic != 0x5f666e66) return false;
	dirty = true;
	bool ok = r.I32(ver) && ver == 1 && r.I32(count);
	if (owner) owner->SetProgress(60);
	if (ok) {
		trays.clear();   // ClearTrays 0x49aca0
		for (int i = 0; ok && i < count; i++) {
			std::unique_ptr<Tray> t(new Tray);
			if (LoadTray(r, *t, *this)) {
				t->posX = kTrayX;
				t->posY = kTrayY + kTrayStep * i;
				trays.push_back(std::move(t));
			} else {
				ok = false;
			}
		}
	}
	if (owner) owner->SetProgress(70);
	if (ok) {
		ok = r.F64(viewSpeed);
		if (ok) {
			int32_t gw, gh;
			if (!r.I32(mode) || !r.I32(size)) ok = false;
			else {
				// CVennMap::Load 0x49c410: w, h, Resize, w x h u16 cells
				ok = r.I32(gw) && r.I32(gh) && grid.Resize(gw, gh);
				if (ok) {
					size_t n = (size_t)gw * (size_t)gh;
					std::vector<uint8_t> raw(n * 2);
					ok = r.Get(raw.data(), raw.size());
					if (ok)
						for (size_t i = 0; i < n; i++) grid.cells[i] = (uint16_t)(raw[2 * i] | raw[2 * i + 1] << 8);
				}
			}
		}
	}
	if (owner) owner->SetProgress(80);
	if (ok) {   // m_work.Create_0047df70(w, h, 16) (Create of 16 bit fails only for a negative size, which Resize has refused already)
		workW = grid.w;
		workH = grid.h;
		ok = work.Create(grid.w, grid.h, 16) || (grid.w == 0 || grid.h == 0);   // M34: the canvas itself (PORT: an empty grid keeps
	}                                                                             // the predecessor's answer: the size only)
	if (owner) owner->SetProgress(90);
	// M34: more than four trays: the scroll arrows 'uparrow' / 'dnarrow' (CScrButton), then ShowScrollButtons(0); else ShowScrollButtons(1)
	// (which does nothing)
	if (trays.size() > 4) {
		if (!MakeScrollArrows(*this, owner)) return false;
		ShowScrollButtons(false);
	}
	grid.FlagSmallRegions();
	firstTray = 0;
	return ok;
}

std::vector<uint8_t> Collage::SaveBytes() const   // CCollage::Save 0x49a760 (CTray::Save 0x49f650, CTarget::Save 0x49fff0)
{
	Wr w;
	w.I32(0x5f666e66);
	w.I32(1);
	w.I32((int32_t)trays.size());
	for (auto &t : trays) {
		SaveDib(w, t->strip);
		w.I32((int32_t)t->targets.size());
		for (auto &g : t->targets) {
			SaveDib(w, g->pic);
			SaveContour(w, g->contour);
			w.Str(g->name);
			w.Put(&g->found, 1);
		}
		w.Str(t->photo);
		w.Str(t->mask);
	}
	w.F64(viewSpeed);
	w.I32(mode);
	w.I32(size);
	w.I32(grid.w);
	w.I32(grid.h);
	for (uint16_t c : grid.cells) { w.b.push_back((uint8_t)c); w.b.push_back((uint8_t)(c >> 8)); }
	return w.b;
}

void Collage::GetViewRect(RECT *r) const   // 0x49ad50
{
	r->left = 0;
	r->top = 0;
	switch (mode) {
	case 0: r->right = 500; r->bottom = 500; break;
	case 1: r->right = size; r->bottom = size; break;
	case 2: r->right = size; r->bottom = 500; break;
	}
	OffsetRect(r, 0x1c7 - r->right / 2, 0x10e - r->bottom / 2);
}

// 0x49adc0. FLOAT: ball: cos / sin of -angle (fcos / fsin), dx * c - dy * s and dy * c + dx * s in registers, truncated. Cylinder: t =
// angle / 2pi + 0.25, off = (int)(t * w); h = (int)(sqrt(1 - x^2 / r^2) * r sin 10deg) (fsqrt; sqrt of a negative gives NaN: (int) =
// 0x80000000), y = (int)(y - (h + hr + 20.0)), x = ((int)(acos(-x / r) * r) + off) % w (the CRT's acos)
bool Collage::ScreenToGrid(int &x, int &y) const
{
	switch (mode) {
	case 0:
		x -= 0xcd;
		y -= 0x14;
		return !(x < 0 || x >= 500 || y < 0 || y >= 500);
	case 1: {
		int r = (size - 1) >> 1;
		int dx = x - 0x1c7, dy = y - 0x10e;
		bool in = dx * dx + dy * dy <= r * r;
		if (in) {
			double c = std::cos(-viewAngle);
			double s = std::sin(-viewAngle);
			x = FtoL(dx * c - dy * s) + r;
			y = FtoL(dy * c + dx * s) + r;
		}
		return in;
	}
	case 2: {
		double t = viewAngle / kTwoPi + 0.25;
		int ww = workW;
		int r = (size - 1) >> 1;
		int off = FtoL(t * ww);
		double dr = r;
		double hr = r * std::sin(kTilt * kPi);   // g_005bb6c0 (its static initialiser 0x499e10)
		x -= 0x1c7;
		int hh = FtoL(std::sqrt(1.0 - (double)(x * x) / (double)(r * r)) * hr);
		y = FtoL(y - (hh + hr + 20.0));
		if ((x < 0 ? -x : x) >= r || y <= 0 || workH == 0) return false;
		x = (FtoL(std::acos(-x / dr) * dr) + off) % ww;
		return true;
	}
	}
	return false;
}

void Collage::ScrollTrays(int d)   // 0x49b2a0
{
	int n = (int)trays.size();
	int idx = firstTray + d;
	if (idx >= 0 && idx <= n - 4) {
		firstTray = idx;
		for (auto &t : trays) t->posY -= kTrayStep * d;
	}
}

void Collage::FillRegion(int x, int y, int tool)   // 0x49b6e0
{
	unsigned cell = grid.cells[(size_t)(grid.w * y + x)];
	grid.FloodFill(x, y, ((cell & kTiny) ? kTiny : 0) | (unsigned)(tool + 1));
	dirty = true;
}

// ================================================================ CSolution
Solution::Solution(Collage *c, VennMap *g, unsigned m, FindFillObject *o) : collage(c), grid(g), mask(m), owner(o)   // 0x49b8b0
{
	unsigned need = (1u << c->CountTargets()) - 1;
	unsigned bit = 1;
	for (auto &t : c->trays)
		for (auto &x : t->targets) {
			if ((x->found & 1) == 1) need &= ~bit;
			bit <<= 1;
		}
	if ((need & ~mask) == 0 && owner) owner->OnSolved();
}

bool Solution::NextTarget()   // 0x49c010
{
	target = nullptr;
	while (target == nullptr) {
		if (mask == 0) break;
		int idx = HighestBit(mask);
		index = idx;
		mask &= ~(1u << idx);
		int cnt = 0;
		for (size_t i = 0; target == nullptr && i < collage->trays.size(); i++) {
			Tray *e = collage->trays[i].get();
			for (size_t j = 0; target == nullptr && j < e->targets.size(); j++, cnt++)
				if (idx == cnt) {
					tray = e;
					target = e->targets[j].get();
				}
		}
	}
	if (target) {
		flyContour = &target->contour;   // CITY1: m_fly.m_contour (+0x20), the store at 0x49c0eb
		curX = 0x1c7;
		curY = 0x10e;
		toX = target->owner->posX + kTrayW / 2;
		toY = target->owner->posY + kTrayH / 2;
		angle = target->contour.angle;
		scale = target->contour.scale;
	}
	return target != nullptr;
}

// 0x49bc00: the timed states (0 start, 1 wait 0.25 s, 2 the next target removed from the grid, 3 the outline 0.75 s, 5 (4 is never
// entered: 3 goes to 5 with the timer at or below 0, so 5 ends at its first tick), 6 the fly 0.75 s, 7 the found flag, 8 the photo, 9 / 10
// done). FLOAT: dt and the timer in double; state 3's angle = dt x angle / 0.75, scale = (scale - 1) x dt / 0.75 + 1; state 6's
// cur = (int)((to - from) x (0.75 - dt) / 0.75 + from), scale = dt x 0.75 / 0.75 + 0.25. Returns whether the puzzle redraws.
bool Solution::Tick(double dt)
{
	bool sound = owner && (owner->m_flags & 0x20) == 0x20;
	switch (state) {
	case 0:
		timer = kSolStart;
		state = 1;
		return true;
	case 1:
		dt = timer - dt;
		timer = dt;
		if (0.0 < dt) return false;
		state = 2;
		return false;
	case 2:
		if (NextTarget()) {
			grid->RemoveTarget((unsigned)index);
			if (sound) Music_PlaySound(0x3339);
			timer = kSolShow;
			state = 3;
			return true;
		}
		state = 9;
		return true;
	case 3:
		dt = timer - dt;
		timer = dt;
		if (0.0 < dt) {
			angle = dt * target->contour.angle / kSolShow;
			scale = (target->contour.scale - 1.0) * dt / kSolShow + 1.0;
			return true;
		}
		state = 5;
		return true;
	case 4:
		angle = 0.0;
		scale = 1.0;
		timer = kSolHold;
		state = 5;
		collage->dirty = true;
		return true;
	case 5:
		dt = timer - dt;
		timer = dt;
		if (0.0 < dt) return false;
		if (sound) Music_PlaySound(0x333c);
		timer = kSolFly;
		fromX = 0x1c7;
		fromY = 0x10e;
		state = 6;
		return false;
	case 6:
		if (dt > 0.25) dt = 0.25;
		dt = timer - dt;
		timer = dt;
		if (0.0 < dt) {
			curX = fromX;
			curY = fromY;
			curX = FtoL((toX - fromX) * (kSolFly - dt) / kSolFly + curX);
			curY = FtoL((toY - fromY) * (kSolFly - dt) / kSolFly + curY);
			scale = dt * kSolShrink / kSolFly + 0.25;
			return true;
		}
		state = 7;
		return true;
	case 7: {
		target->found |= 1;
		if (tray->HasUnfoundTarget()) {
			state = 0;
			collage->dirty = true;
			return true;
		}
		size_t n = collage->trays.size();
		int st = 10;
		while (n-- != 0 && st == 10)
			if (collage->trays[n]->HasUnfoundTarget()) {
				st = 0;
				timer = 0.0;
			}
		state = st;
		collage->dirty = true;
		return true;
	}
	case 8:
		dt = timer - dt;
		timer = dt;
		if (!(0.0 < dt)) {
			size_t n = collage->trays.size();
			int st = 10;
			while (n-- != 0 && st == 10)
				if (collage->trays[n]->HasUnfoundTarget()) {
					st = 0;
					timer = 0.0;
				}
			state = st;
		}
		return false;
	default:
		return true;
	}
}

// ================================================================ CFindNFillObject
FindFillObject *Live() { return dynamic_cast<FindFillObject *>(PG().puzzle.get()); }

FindFillObject::FindFillObject(CRubikNotify *host, Directory *dirPuzzle, Directory *dirType)   // 0x495200
	: CBasePuzzle(host, dirPuzzle, dirType)
{
	if (!g_data.ok && FW().strings) LoadExeData(FW().strings->FoundPath(StringModule::Exe));
}

FindFillObject::~FindFillObject()   // 0x4952f0
{
	Teardown();
}

void FindFillObject::Teardown()   // the destructor's own work (pb/puzzle.h CBasePuzzle::EndNow)
{
	if (m_tornDown) return;
	m_solution.reset();
	m_collage.reset();
	UnloadSounds();
	DestroyToolButtons();
}

HWND FindFillObject::Start(HINSTANCE inst, HWND parent)   // 0x4953f0
{
	CBasePuzzle::Start(inst, parent);
	if (!CreateBackBuffer(0x2d5, 0, 0)) return nullptr;
	if (!CreatePuzzleWindow(0x2d5, 0)) return nullptr;
	if (!m_host->Init("")) return nullptr;   // Init_00424ad0(0)
	if (!CreateToolButtons()) return nullptr;
	if (!LoadSounds()) return nullptr;
	if (!LoadArt()) return nullptr;
	m_collage.reset(new Collage);   // CCollage 0x499eb0: the grid 500 x 500 (Resize), m_work 500 x 500 x 16
	if (m_collage->grid.Resize(500, 500)) m_collage->work.Create(500, 500, 16);   // M34: the canvas
	m_host->Init(ExeString(0x333d));   // LoadString(0x333d, 0): the exe's own table
	bool prog = OpenProgress();
	LoadPuzzleFile(kFile);
	if (prog) CloseProgress();
	OnToggle(0x332f, true);
	if (m_host->GetFlag4B1()) m_flags |= 2;
	else m_flags &= ~2u;
	m_flags |= 0x21;
	if (m_lessonMode) m_flags |= 0x40;
	else m_flags &= ~0x40u;
	Redraw(1);
	return m_hwndPuzzle;
}

// v09 0x495620. FLOAT: the view clock g_005bb650 += dt (double); v = speed x clock; |v| >= PI x (1 / 180) (the exe's product at run
// time, the same double); v += angle, wrapped by adding / subtracting 2 PI (double)
bool FindFillObject::Tick(double dt)
{
	Collage *a = m_collage.get();
	Solution *o = m_solution.get();
	if (!a) return false;
	if ((m_flags & 0x10) == 0x10) {
		if (m_finished) return false;
		m_finished = true;
		m_host->NotifyFinish();
		if (m_tornDown) return false;   // PORT: ended inside the call (no workshop of the disc starts with this type)
		Redraw(1);
		return false;
	}
	if (o) {
		if (!o->Tick(dt)) return false;
		int k = o->state;
		if (k == 9 || k == 10) {
			if (!(m_flags & 0x10)) {
				int mask = a->grid.GetSolvedMask();   // CreateSolutionFromGrid 0x49ac20
				a->dirty = true;
				Solution *n = mask ? new Solution(a, &a->grid, (unsigned)mask, this) : nullptr;
				if (AllTargetsFound()) {
					m_flags |= 0x10;
					if (n && n != m_solution.get()) ReplaceSolution(n);
					else delete n;
				} else {
					ReplaceSolution(n);
				}
			}
			AdvanceLesson(3);
		}
		Redraw(1);
		return false;
	}
	if (a->mode && a->viewSpeed != 0.0) {
		g_viewClock += dt;
		double v = a->viewSpeed;
		v *= g_viewClock;
		if (kPi * (1.0 / 180.0) <= std::fabs(v)) {
			v += a->viewAngle;
			g_viewClock = 0.0;
			while (0.0 > v) v += kTwoPi;
			while (kTwoPi <= v) v -= kTwoPi;
			a->viewAngle = v;
			UpdateCursor(0, 0);
			Redraw(0);
		}
	}
	return false;
}

void FindFillObject::ReplaceSolution(Solution *n)
{
	if (n && g_undoPlant != 1) m_before.clear();   // (PAN1: what is found stays found)
	if (n != m_solution.get()) {
		m_solution.reset(n);
		UpdateCursor(0, 0);
	}
}

// ---- PAN1: Undo (pb/findfill.h)
bool g_keepUndo = false;
int g_undoPlant = 0;

std::vector<uint16_t> FindFillObject::BeforeFill() const { return g_keepUndo && m_collage ? m_collage->grid.cells : std::vector<uint16_t>(); }

void FindFillObject::Remember(const std::vector<uint16_t> &was)
{
	if (was.empty() || !m_collage || was.size() != m_collage->grid.cells.size()) return;
	const std::vector<uint16_t> &now = m_collage->grid.cells;
	Before b;
	for (size_t i = 0; i < was.size(); i++) {
		if (was[i] == now[i]) continue;
		const size_t from = i;
		while (i < was.size() && was[i] != now[i]) b.was.push_back(was[i++]);
		b.runs.push_back({(uint32_t)from, (uint32_t)(i - from)});
	}
	if (!b.runs.empty()) m_before.push_back(std::move(b));      // (the same colour once more changes nothing: no step)
}

bool FindFillObject::TakeBack()
{
	if (!CanTakeBack()) return false;
	const Before b = std::move(m_before.back());
	m_before.pop_back();
	size_t k = 0;
	for (const auto &r : b.runs)
		for (uint32_t i = 0; i < r.second; i++) m_collage->grid.cells[r.first + i] = b.was[k++];
	if (g_undoPlant == 4) m_tool = (m_tool + 1) % kTools;
	m_collage->dirty = true;
	if ((m_flags & 0x20) == 0x20) Music_PlaySound(0x3338);     // (the sound of an erased area)
	Redraw(0);
	return true;
}

LRESULT FindFillObject::HandleMsg(HWND h, UINT msg, WPARAM wp, LPARAM lp)   // 0x495820 (QUIRK: returns wParam for a handled message)
{
	bool r = (m_flags & 1) == 1;
	if (!r) return CBasePuzzle::HandleMsg(h, msg, wp, lp);
	if (!m_lessonStep) AdvanceLesson(0);
	switch (msg) {
	case WM_PAINT:
		r = OnPaint(h);
		break;
	case WM_SETCURSOR:
		r = UpdateCursor((int)(lp & 0xffff), (int)((uint32_t)lp >> 16));
		break;
	case WM_KEYDOWN:
		if (!m_solution) r = OnKeyDown((int)wp, (int)lp);
		break;
	case WM_MOUSEMOVE:
	case WM_LBUTTONDOWN:
	case WM_LBUTTONUP:
	case WM_RBUTTONDOWN:
	case WM_MOUSEWHEEL:
		if (!m_solution) r = OnMouse(msg, (int16_t)(lp & 0xffff), (int16_t)((lp >> 16) & 0xffff), (int)(uint32_t)wp);
		if (!(m_flags & 8) && msg != WM_MOUSEWHEEL && m_collage) CollageOnMouse(msg, wp, lp);
		break;
	default:
		return CBasePuzzle::HandleMsg(h, msg, wp, lp);
	}
	if (!r) return CBasePuzzle::HandleMsg(h, msg, wp, lp);
	return (LRESULT)wp;
}

void FindFillObject::OnPause()   // v12 0x495960 (ShowScrollButtons(1) does nothing: only the argument 0 acts)
{
	for (unsigned id = 0x332f; id <= 0x3334; id++)
		if (CButton *b = FindButton(id)) SetDisabled(b, true);
	m_flags |= 8;
	Redraw(1);
}

void FindFillObject::OnResume()   // v13 0x495a60
{
	m_flags &= ~8u;
	Redraw(1);
	if (!(m_flags & 0x10))
		for (unsigned id = 0x332f; id <= 0x3334; id++) SetDisabled(FindButton(id), false);
	if (m_collage) m_collage->ShowScrollButtons(false);   // M34: the arrows loaded again (their looks reset)
}

void FindFillObject::OnToggle(int id, bool)   // v21 0x495c10
{
	CButton *b = FindButton((unsigned)id);
	if (b && !b->f2da) b->SetHover(true);
	switch ((unsigned)id) {
	case 0x3334:   // clear all (the art "erase")
		if (CButton *c = FindButton((unsigned)id)) c->SetHover(false);
		if ((m_flags & 0x20) == 0x20) Music_PlaySound(0x3337);
		if (Collage *c = m_collage.get()) {
			const std::vector<uint16_t> was = g_undoPlant == 3 ? std::vector<uint16_t>() : BeforeFill();
			c->grid.ClearFills();
			Remember(was);
			c->dirty = true;
		}
		Redraw(0);
		return;
	case 0x332f: case 0x3330: case 0x3331: case 0x3332: case 0x3333:
		m_tool = (int)(((unsigned)id - 0x332e) % (unsigned)kTools);
		for (unsigned i = 0x332f; i <= 0x3334; i++)
			if (i != (unsigned)id)
				if (CButton *o = FindButton(i)) o->SetHover(false);
		if ((m_flags & 0x20) == 0x20) Music_PlaySound(0x3337);
		break;
	}
}

void FindFillObject::AutoSolve()   // v22 0x495e40 (CreateSolutionOfRemaining 0x49ab30)
{
	if (!m_solution && m_collage) {
		unsigned mask = 0, bit = 1;
		for (auto &t : m_collage->trays)
			for (auto &g : t->targets) {
				if ((g->found & 1) != 1) mask |= bit;
				bit <<= 1;
			}
		ReplaceSolution(new Solution(m_collage.get(), &m_collage->grid, mask, this));
	}
}

void FindFillObject::ShowHint(bool on)   // v25 0x495e90
{
	if (on) {
		std::string a, b;
		if (LangText(0x334b, a) && LangText(0x334c, b)) {
			ShowPrompt(b, kHintPos, 500);
			m_flags |= 0x80;
		}
	} else {
		ShowPrompt("", kHintPos, 500);   // g_005ba3c8 (an empty text)
		m_flags &= ~0x80u;
	}
}

bool FindFillObject::SaveState(Directory *dir)   // v26 0x495fd0 -> SavePuzzleFile 0x496390 (the WHOLE collage, fills and found flags)
{
	if (!m_collage) return false;
	std::vector<uint8_t> buf = m_collage->SaveBytes();
	MultiFile mf;
	bool t = mf.Create(kFile, dir);
	if (t) {
		t = mf.Write(buf.data(), (uint32_t)buf.size());
		mf.Close();
	}
	return t;
}

bool FindFillObject::Restart()   // v27 0x496040 (only when no reveal runs; the file read again THROUGH THE PUZZLE DIRECTORY)
{
	if (!m_solution) {
		OnToggle(0x332f, true);
		LoadPuzzleFile(kFile);
		Redraw(1);
		m_lessonStep = 0;
	}
	return true;
}

// 0x4960d0 (M34: the drawing, which M29's stand-in left out: it cleared the rectangle only). Mode 0: the view rectangle cleared and the
// view drawn; 1: the whole back buffer cleared, the trays and the view; 2: the trays only. A running reveal draws instead of the view.
void FindFillObject::Redraw(int mode)
{
	RECT rc{0, 0, m_work.Width(), m_work.Height()};
	Solution *saved = m_solution.get();
	Collage *puz = m_collage.get();
	if (mode == 0 && puz) puz->GetViewRect(&rc);
	if (mode < 2) {
		Rect fr{rc.left, rc.top, rc.right, rc.bottom};
		if (m_work.HasPixels()) m_work.FillRect(&fr, 0);
	}
	if (mode != 0) DrawTrays(m_work);
	if (mode < 2) {
		if (!saved) {
			if (puz) puz->Render(m_work, this);
		} else {
			saved->Draw(m_work);
		}
	}
	InvalidateRect(m_hwndPuzzle, &rc, 0);
}

bool FindFillObject::LoadPuzzleFile(const std::string &name)   // 0x496230
{
	MultiFile mf;
	if (g_undoPlant != 2) m_before.clear();                     // (PAN1)
	SetProgress(10);
	bool r = mf.Open(name, m_dirPuzzle, true) || mf.Open(name, nullptr, true);
	SetProgress(0x19);
	if (r) {
		uint32_t n = mf.Size();
		std::vector<uint8_t> buf(n);
		r = n == 0 || mf.Read(buf.data(), n);
		SetProgress(0x32);
		if (r) {
			size_t at = 0;
			r = m_collage->Load(buf, at, this);
			m_flags &= 0xffffff7fu;
		}
		SetProgress(100);
		mf.Close();
	}
	return r;
}

bool FindFillObject::CreateToolButtons()   // 0x496490
{
	bool ok = true;
	for (int i = 0; ok && i < 6; i++) {
		std::string base = kToolArt[i];
		std::vector<std::string> v{base + "_u.bmp", base + "_d.bmp", base + "_uh.bmp", base + "_dh.bmp"};   // g_005ad540 .. g_005ad528
		ok = m_host->AddToggleButton(i + 0x332f, v, RECT{0x2e6, 0x14d + i * 0x28, 0, 0}, m_dirType);
	}
	return ok;
}

void FindFillObject::DestroyToolButtons()   // 0x4966e0
{
	for (int i = 0; i < 6; i++) m_host->RemoveObject(i + 0x332f);
}

bool FindFillObject::LoadSounds()   // 0x496710 (0x3336 badclick .. 0x333c ff_fly; the names from the exe's own table)
{
	bool c = m_host->IsAudioAvailable();
	for (int i = 0x3336; c && i <= 0x333c; i++) {
		std::string s = ExeString((uint32_t)i);
		c = !s.empty();
		if (c) c = Music_LoadSound(i, s, m_dirType);
	}
	return true;
}

void FindFillObject::UnloadSounds()   // 0x4967b0
{
	for (int i = 0x3336; i <= 0x333c; i++) Music_FreeSound(i);
}

bool FindFillObject::LoadArt()   // 0x4967d0 (only the drawing reads the three pictures; their loading decides whether Start succeeds)
{
	if (!m_art[1].Load(m_noProgress ? "301f.bmp" : "301.bmp", m_dirType, 0, 0, 1)) return false;
	if (!m_art[2].Load("tray2.bmp", m_dirType, 0, 0, 1)) return false;
	if (!m_art[0].Load("patterns.jpg", m_dirType, 0, 0, 1)) return false;
	return m_art[0].SetBitDepth(16);
}

bool FindFillObject::UpdateCursor(int, int)   // 0x4969a0 (QUIRK: the same cursor id again resets m_cursorId to 0 instead of keeping it)
{
	unsigned fl = m_flags;
	bool r = !(fl & 0x10) && !(fl & 8);
	int id = 0x33fb;
	if (!r) {
		m_cursorId = 0;
		return r;
	}
	if (!m_solution) {
		Collage *p = m_collage.get();
		POINT pt{0, 0};
		GetCursorPos(&pt);
		ScreenToClient(m_hwndPuzzle, &pt);
		if (pt.x < kTraysWidth || pt.x >= 0x2d5 || pt.y < 0 || pt.y >= 0x21c) {
			m_cursorId = 0;
			return false;
		}
		r = true;
		if (p) {
			int x = (int)pt.x, y = (int)pt.y;
			bool in = p->ScreenToGrid(x, y);
			bool has = in && !(y >= p->grid.h || x >= p->grid.w) && (p->grid.cells[(size_t)(y * p->grid.w + x)] & kRegion) != 0;   // MD's Has
			if (!has) id = 0x33fa;
			else if (m_flags & 0x80) id = 0x3335;
			else id = m_tool + 0x33f5;
		}
	}
	if (id == m_cursorId) {
		m_cursorId = 0;
		return r;
	}
	SetCursor(LoadCursorA(m_hInstance, MAKEINTRESOURCEA((unsigned)id)));
	m_cursorId = id;
	return r;
}

bool FindFillObject::OnKeyDown(int key, int)   // 0x496b10
{
	bool r = true;
	switch (key) {
	case '1': case '2': case '3': case '4': OnToggle(key + 0x32fe, true); break;
	case 'E': case 'e': OnToggle(0x3333, true); break;
	default: r = false; break;
	}
	if (r) UpdateCursor(0, 0);
	return r;
}

bool FindFillObject::OnMouse(UINT msg, int x, int y, int flags)   // 0x496bc0 (the authoring view's branch: never in the shipped game)
{
	bool r = true;
	Collage *a = m_collage.get();
	if ((m_flags & 8) == 8) return true;
	bool hit = a && a->ScreenToGrid(x, y) && a->grid.GetRegionMask(x, y);
	switch (msg) {
	case WM_LBUTTONDOWN:
		if ((m_flags & 2) == 2 && (flags & 4)) {   // Shift + click with the debug option (never: g_005ba4b1 is 0)
			AutoSolve();
		} else if (hit) {
			if ((m_flags & 2) == 2 && (flags & 8)) {   // Ctrl + click with the debug option: CreateHintSolution 0x49aa90
				unsigned v = a->grid.RegionAt(x, y);
				ReplaceSolution(new Solution(a, &a->grid, HighestBitMask(v >> 4), this));
			} else if ((m_flags & 0x80) == 0x80) {   // hint armed: the outline colour of the first white target under the point
				bool found = false;
				for (size_t j = 0; !found && j < a->trays.size(); j++) {
					Tray *row = a->trays[j].get();
					for (size_t k = 0; !found && k < row->targets.size(); k++) {
						Target *c = row->targets[k].get();
						if (c->contour.HitTest(x, y) && c->colour == 0xffffff) {
							c->colour = g_data.hintColours[g_hintColour];
							int g = g_hintColour;
							if (g == 5) g = 6;
							g_hintColour = (g + 1) % 12;
							found = true;
						}
					}
				}
				if (found) {
					a->dirty = true;
					m_flags &= ~0x80u;
					m_host->AfterHintUsed(found);
					ShowHint(!found);
				}
			} else {
				const std::vector<uint16_t> was = BeforeFill();
				a->FillRegion(x, y, m_tool - 1);
				Remember(was);
				int mask = a->grid.GetSolvedMask();   // CreateSolutionFromGrid 0x49ac20
				a->dirty = true;
				ReplaceSolution(mask ? new Solution(a, &a->grid, (unsigned)mask, this) : nullptr);
			}
			if ((m_flags & 0x20) == 0x20) Music_PlaySound(m_tool ? 0x333a : 0x3338);
			Redraw(0);
			AdvanceLesson(m_tool ? 1 : 2);
		} else if (x > 0 && (m_flags & 0x20) == 0x20) {   // QUIRK: badclick needs x > 0 after ScreenToGrid
			Music_PlaySound(0x3336);
		}
		break;
	case WM_RBUTTONDOWN:
		if (hit && !(m_flags & 0x80)) {
			const std::vector<uint16_t> was = BeforeFill();
			a->FillRegion(x, y, -1);
			Remember(was);
			int mask = a->grid.GetSolvedMask();
			a->dirty = true;
			ReplaceSolution(mask ? new Solution(a, &a->grid, (unsigned)mask, this) : nullptr);
			if ((m_flags & 0x20) == 0x20) Music_PlaySound(0x3338);
			Redraw(0);
			AdvanceLesson(2);
		} else if ((m_flags & 0x20) == 0x20) {
			Music_PlaySound(0x3336);
		}
		break;
	case WM_MOUSEWHEEL: {   // QUIRK: the BUTTON index walks (button 0x332f + k holds tool (k + 1) % 5)
		int d = flags;
		if (std::abs(d) >= 0x78) {
			m_tool--;
			m_tool = (m_tool + kTools) % kTools;
			m_tool -= d > 0 ? 1 : (d < 0 ? -1 : 0);
			m_tool = std::max(std::min(m_tool, kTools - 1), 0);
			OnToggle(m_tool + 0x332f, true);
		}
		break;
	}
	default:
		r = false;
		break;
	}
	return r;
}

// CCollage::OnMouse 0x49b330. M34: the scroll arrows (CScrButton 'uparrow' / 'dnarrow', made by CCollage::Load only with more than four
// trays): every message to each arrow's WndProc, a button-down inside one first plays 0x333a (ff_fill). After the end: a tray click
// shows its photo (the reveal's m_tray), the hover marks a tray (m_hot), sound 0x14.
int FindFillObject::CollageOnMouse(UINT msg, WPARAM wp, LPARAM lp)
{
	Collage *c = m_collage.get();
	POINT pt{(LONG)(lp & 0xffff), (LONG)((uint32_t)lp >> 16)};
	for (ScrButton *b : {c->scrollUp.get(), c->scrollDown.get()}) {
		if (!b) continue;
		if (msg == WM_LBUTTONDOWN && PtInRect(&b->rc, pt) && (m_flags & 0x20) == 0x20) Music_PlaySound(0x333a);
		b->WndProc(m_hwndPuzzle, msg, wp, lp);
	}
	if (msg != WM_MOUSEMOVE) {
		if (msg != WM_LBUTTONDOWN) return 0;
		Solution *sel = m_solution.get();
		if (sel && m_finished)
			for (auto &t : c->trays) {
				RECT r{t->posX, t->posY, t->posX + kTrayW, t->posY + kTrayH};
				if (PtInRect(&r, pt)) {
					sel->tray = t.get();
					if ((m_flags & 0x20) == 0x20) Music_PlaySound(0x333a);
					Redraw(1);
				}
			}
	}
	if (!m_finished) return 0;
	bool changed = false;
	for (auto &t : c->trays) {
		RECT r{t->posX, t->posY, t->posX + kTrayW, t->posY + kTrayH};
		if (PtInRect(&r, pt)) {
			if (t->hot == 0) {
				t->hot = 1;
				changed = true;
			}
		} else if (t->hot != 0) {
			changed = true;
			t->hot = 0;
		}
	}
	if (!changed) return 0;
	if ((m_flags & 0x20) == 0x20) Music_PlaySound(0x14);
	Redraw(2);
	return 0;
}

bool FindFillObject::OnPaint(HWND h)   // 0x497140 (M34: CCollage::DrawScrollButtons 0x49b300 into the back buffer first)
{
	PAINTSTRUCT ps;
	BeginPaint(h, &ps);
	if (m_collage) m_collage->DrawScrollButtons();
	if (m_work.HasPixels()) {
		RECT r = ps.rcPaint;
		if ((m_flags & 8) == 8) PaintBackdrop(&m_work);
		HDC src = CreateSurfaceDC(m_work);
		BitBlt(ps.hdc, r.left, r.top, r.right - r.left, r.bottom - r.top, src, r.left, r.top, kRopSrcCopy);
		DeleteDC(src);
	}
	if (!m_solution || (m_flags & 0x10) == 0x10) PaintOverlays(ps.hdc);
	EndPaint(h, &ps);
	return true;
}

void FindFillObject::AdvanceLesson(int a)   // 0x497290 (the tips 0x3346 + step of the language module at 198,15 width 0x202)
{
	if ((m_flags & 0x40) != 0x40) return;
	int st = m_lessonStep;
	switch (st) {
	case 0: st = 0; m_lessonStep = 1; break;
	case 1: st = 1; if (a != 1) return; m_lessonStep = 2; break;
	case 2: if (a != 1 && a != 2) return; st = 2; m_lessonStep = 3; break;
	case 3: case 4: if (a != 3) return; m_lessonStep = st + 1; break;
	default: return;
	}
	std::string s;
	LangText((uint32_t)(st + 0x3346), s);   // ShowTipById 0x46fe90
	ShowTip(s, kLessonPos, 0x202, 0);
	InvalidateRect(m_hwndPuzzle, nullptr, 0);
}

bool FindFillObject::AllTargetsFound()   // 0x497370
{
	Collage *o = m_collage.get();
	bool ok = true;
	if (o)
		for (size_t i = 0; ok && i < o->trays.size(); i++)
			for (size_t j = 0; ok && j < o->trays[i]->targets.size(); j++) ok = (o->trays[i]->targets[j]->found & 1) == 1;
	return ok;
}

void FindFillObject::OnSolved()   // 0x497710 (the CSolution constructor calls it when its mask covers every unfound target)
{
	m_host->SetMode(0);
	for (unsigned id = 0x332f; id <= 0x3334; id++) SetDisabled(FindButton(id), true);
	PostMessageA(m_hwndPuzzle, WM_SETCURSOR, 0, 0);
}

// ================================================================ M34 (PORT-FF2): THE DRAWING, from the exe's code
// FLOAT (docs/X87.md; the main thread's x87 at 53 bits = IEEE double; pb_core is built -ffp-contract=off: no fused multiply-add): every
// expression below is written in the exe's order of operations as its instructions do it (each named); every (int) is __ftol (FtoL).
namespace {
uint8_t g_scrollHidden = 0;   // g_005bb6d0 (0 in the exe's image; only ever cleared: the arrows are drawn whenever they exist)

// GDI Polyline with a PS_SOLID pen of width 1 into a 16-bit DIB (the exe: CreatePen / SelectObject / Polyline on the surface's DC), every
// segment from point i to point i + 1 with its end pixel excluded. PORT (MEASURED, Windows 98's GDI is not the exe's code and is not
// read): the segment is walked along its major axis in the INCREASING direction (x-major when |dx| >= |dy|), the minor coordinate the
// nearest one, and an exact half is rounded toward -y for x-major segments and toward the walk's start x for y-major ones; the segment's
// own end point (as given) is left out. Fitted on the turning outline of pic_ff_ball's station b11 (606 px, 230 points: 0 px off; the
// pbwin LineTo rule (Bresenham) 32 px off, the plain nearest-pixel rules with fixed ties 12 - 24 px off) and confirmed on every station
// of pic_ff_ball and pic_ff_cyl (build/LANEFF2/tools/linefit.py, linevar.sh). The colour as pens write it (pbwin SolidPixel).
// GDI1 begin: the line rule is the shared one now (pb::gdi::ThinSegment, surface_gdi.cpp: docs/GDI_M1.md rule 2); the local copy deleted
void PolylineInto(Surface &dst, const std::vector<std::pair<int, int>> &pts, uint32_t colour, int width)
{
	(void)width;   // (the game draws these with width 1)
	if (pts.empty() || !dst.HasPixels()) return;
	const uint16_t px = (uint16_t)SolidPixel(dst, colour);
	for (size_t k = 1; k < pts.size(); k++)
		pb::gdi::ThinSegment(pts[k - 1].first, pts[k - 1].second, pts[k].first, pts[k].second, [&](int x, int y) {
			if (x >= 0 && y >= 0 && x < dst.Width() && y < dst.Height()) *(uint16_t *)(dst.Lock() + (ptrdiff_t)y * dst.Pitch() + 2 * x) = px;
		});
}
// GDI1 end
} // namespace

// 0x49c500 (with the constructor 0x49c2f0's rows: m_rows[i] = the patterns' row 128 i, m_pitch2 = pitch / 2). Per cell: a fill 1..7 ->
// pattern row (fill - 1) at (x & 127, y & 127); unfilled with a region: tiny -> (g_005adb20 ? g_005adb22 : 0), else 0 (black);
// background: flag (a turning view) -> pattern row 5, else 0. The 32-bit image's pointer arithmetic wraps to the picture's rows for
// either sign of the pitch.
void VennMap::Render(Surface &dst, bool flag, const Surface &patterns) const
{
	if (!dst.HasPixels() || !patterns.HasPixels()) return;
	const uint8_t *pat = patterns.Lock();
	int pp = patterns.Pitch();
	for (int row = 0; row < h; row++) {
		uint16_t *out = (uint16_t *)(dst.Lock() + (ptrdiff_t)row * dst.Pitch());
		int yy = row & 0x7f;
		for (int x = 0; x < w; x++) {
			int tx = x & 0x7f;
			uint16_t cell = cells[(size_t)(w * row + x)];
			unsigned c = cell & kFill;
			auto P = [&](int r) { return *(const uint16_t *)(pat + (ptrdiff_t)(128 * r + yy) * pp + 2 * tx); };
			if (c >= 1) out[x] = P((int)c - 1);
			else if (RegionAt(x, row)) out[x] = !(kTiny & cell) ? 0 : (uint16_t)((g_data.specialOn ? 0xffffu : 0u) & g_data.special);
			else if (flag) out[x] = P(5);
			else out[x] = 0;
		}
	}
}

// COutline::DrawOutline 0x570d00 (the rotated walk; the instructions read: cos / sin of the angle (fcos / fsin), the chain's position
// turned as (px cos - py sin) x scale and (px sin + py cos) x scale and added; each step's length l = (double)(unsigned)len and lc =
// l x -1.0, the running x / y doubles; per direction the exe's own sums (directions 3 and 7 factor the y term as (sin + cos) x l, the
// rest as written); each vertex (int) of the running double) and 0x5710a0 (scale 1.0 and angle 0.0: the chain's position added, the
// vertices in integers). Points: the start, one per step, the start again; Polyline over all of them.
void ChainOutline(const Contour &c, double posx, double posy, uint32_t key, uint32_t colour, Surface &dst, int pen, double scale,
	double angle, std::vector<std::pair<int, int>> *points)
{
	if (key == 0xffffffffu) return;
	auto it = c.b.find(key);
	if (it == c.b.end()) return;   // PORT: the exe's operator[] would insert an empty chain (GetKeyAt(0) always names one)
	const Chain &ch = it->second;
	std::vector<std::pair<int, int>> apt;
	apt.reserve(ch.steps.size() + 2);
	if (scale == 1.0 && angle == 0.0) {   // 0x5710a0
		posx += ch.px;
		posy += ch.py;
		int cx = FtoL(posx), cy = FtoL(posy);
		apt.push_back({cx, cy});
		for (auto &s : ch.steps) {
			int l = s.first;
			switch (s.second) {
			case 0: cy -= l; break;
			case 1: cy -= l; cx += l; break;
			case 2: cx += l; break;
			case 3: cy += l; cx += l; break;
			case 4: cy += l; break;
			case 5: cy += l; cx -= l; break;
			case 6: cx -= l; break;
			case 7: cy -= l; cx -= l; break;
			}
			apt.push_back({cx, cy});
		}
		apt.push_back({FtoL(posx), FtoL(posy)});
	} else {   // 0x570d00
		double cs = std::cos(angle), sn = std::sin(angle);
		double px = ch.px, py = ch.py;
		double ty = px * sn + py * cs;
		double tx = (px * cs - py * sn) * scale;
		ty = ty * scale;
		posx = posx + tx;
		posy = posy + ty;
		double x = posx, y = posy;
		apt.push_back({FtoL(posx), FtoL(posy)});
		for (auto &s : ch.steps) {
			double l = (double)(uint32_t)s.first;
			double lc = l * -1.0;
			switch (s.second) {
			case 0: x += -(lc * sn) * scale; y += lc * cs * scale; break;                          // 0x570ef2
			case 1: x += (l * cs - lc * sn) * scale; y += (l * sn + lc * cs) * scale; break;       // 0x570f0c
			case 2: x += l * cs * scale; y += l * sn * scale; break;                               // 0x570f2c
			case 3: x += (l * cs - l * sn) * scale; y += (sn + cs) * l * scale; break;             // 0x570f3c
			case 4: x += -(l * sn) * scale; y += l * cs * scale; break;                            // 0x570ff7
			case 5: x += (lc * cs - l * sn) * scale; y += (lc * sn + l * cs) * scale; break;       // 0x57100c
			case 6: x += lc * cs * scale; y += lc * sn * scale; break;                             // 0x571031
			case 7: x += (lc * cs - lc * sn) * scale; y += (sn + cs) * lc * scale; break;          // 0x57104c
			default: break;
			}
			apt.push_back({FtoL(x), FtoL(y)});
		}
		apt.push_back({FtoL(posx), FtoL(posy)});
	}
	if (points) *points = apt;
	PolylineInto(dst, apt, colour, pen);
}

// 0x49d540 (FLOAT, read: pos = (double)origin x sc + pt (fild, fmul, fiadd), the scale argument = scale x sc, the angle as stored)
void Contour::DrawOutline(Surface &dst, int ptx, int pty, double sc, uint32_t colour, std::vector<std::pair<int, int>> *points) const
{
	double posx = (double)originX * sc + ptx;
	double posy = (double)originY * sc + pty;
	double s = scale * sc;
	ChainOutline(*this, posx, posy, (uint32_t)GetKeyAt(0), colour, dst, 1, s, angle, points);
}

void Target::DrawOutline(Surface &dst, int ptx, int pty, double sc, uint32_t c, std::vector<std::pair<int, int>> *points) const   // 0x4a0080
{
	if ((found & 1) == 1) return;   // (the authoring view, which draws found targets too, never exists)
	contour.DrawOutline(dst, ptx, pty, sc, c, points);
}

void Tray::Draw(Surface &dst, Surface &frame)   // 0x49f740
{
	int w = frame.Width(), h = frame.Height();
	Rect rc{posX, posY, posX + w, posY + h};
	dst.BitBlt(rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top, &frame, 0, 0, kRopSrcCopy);
	if (rc.bottom < 0x21c && 0 < rc.top) dst.Bevel(&rc, hot == 0);
	rc.left += 2;
	rc.top += 2;
	rc.right = rc.left + kTrayW;
	rc.bottom = rc.top + kTrayH;
	dst.TransBlt(rc.left, rc.top, rc.right, rc.bottom, &strip, 0, 0, 0xff00ff);
	int offx = 0;
	for (auto &t : targets) {
		offx += kTrayW;
		if ((t->found & 1) != 1) dst.BitBlt(rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top, &strip, offx, 0, kRopSrcAnd);
	}
}

// 0x49faf0: the photo (the base name of m_photo, from the puzzle directory), fitted into 500 px (500.0 / the larger side, both sides
// (int) of side x scale), centred at 455,260 by a COLORONCOLOR StretchBlt. (ORIGINAL DEFECT 0x49faf0: the DC released on the strip
// first: no effect on the pixels.)
bool Tray::DrawOriginalPhoto(Surface &dst, Directory *dir)
{
	std::string p = photo;
	size_t sl = p.find_last_of("\\/:");
	std::string name = sl == std::string::npos ? p : p.substr(sl + 1);
	Surface pic;
	if (name.empty() || !pic.Load(name, dir, 0, 0, 1)) return false;
	int sx = pic.Width(), sy = pic.Height();
	double sc = 1.0;
	if (sx > 500 || sy > 500) sc = 500.0 / (sx > sy ? sx : sy);   // g_00589cc8
	int sw = FtoL(sx * sc), sh = FtoL(sy * sc);
	int x = 0x1c7 - sw / 2, y = 0x104 - sh / 2, x2 = sw / 2 + 0x1c7, y2 = sh / 2 + 0x104;
	focus::gdi98::StretchBlt(dst, x, y, x2 - x, y2 - y, &pic, 0, 0, pic.Width(), pic.Height());
	return true;
}

void Collage::RenderFlat(Surface &dst, int x, int y, int w, int h)   // 0x49b120
{
	dst.BitBlt(x, y, w, h, &work, 0, 0, kRopSrcCopy);
}

// 0x49b150 (FLOAT, read: c = cos(-angle), s = sin(-angle) (fchs, fcos / fsin); per pixel inside the circle sy = (int)(y c + x s), sx =
// (int)(x c - y s); the source pixel (sy + r) x (pitch / 2) + sx + r of the canvas)
void Collage::RenderBall(Surface &dst, int px, int py)
{
	if (!dst.HasPixels() || !work.HasPixels()) return;
	double c = std::cos(-viewAngle);
	int r = (size - 1) >> 1;
	double s = std::sin(-viewAngle);
	int r2 = r * r;
	const uint8_t *bits = work.Lock();
	ptrdiff_t sp = work.Pitch();
	for (int y = -r; y < r; y++) {
		int dy = py + y + r;
		for (int x = -r; x < r; x++) {
			if (x * x + y * y <= r2) {
				int sy = FtoL(y * c + x * s);
				int sx = FtoL(x * c - y * s);
				int dx = px + x + r;
				if (dx < 0 || dy < 0 || dx >= dst.Width() || dy >= dst.Height()) continue;   // PORT: the exe writes unclipped (the ball fits)
				*(uint16_t *)(dst.Lock() + (ptrdiff_t)dy * dst.Pitch() + 2 * dx) = *(const uint16_t *)(bits + (ptrdiff_t)(sy + r) * sp + 2 * (sx + r));
			}
		}
	}
}

// 0x49afb0 (FLOAT, read: t = angle / 2pi + 0.25 (0x589d70), off = (int)(t x w) (fimul); rr = (double)(r x r); hr = r x sin 10 degrees;
// per column y: h = (int)(sqrt(1 - (y y) / rr) x hr) (fsqrt), sx = ((int)(acos((-y) / r) x r) + off) % w (the CRT's acos 0x537b00);
// 2h pixels of the background g_005bb6a8 (0x2040) from (x + y + r, py - h) down, then the canvas's column sx)
void Collage::RenderCylinder(Surface &dst, int px, int py)
{
	if (!dst.HasPixels() || !work.HasPixels()) return;
	double t = viewAngle / kTwoPi + 0.25;
	int w = work.Width();
	int r = (size - 1) >> 1;
	int off = FtoL(t * w);
	double rr = (double)(r * r);
	double dr = r;
	double hr = dr * std::sin(kTilt * kPi);   // g_005bb6c0
	const uint16_t bg = (uint16_t)(((32 >> 3) << 11) | ((8 >> 2) << 5) | (0 >> 3));   // g_005bb6a8 = TU 60's Rgb565(32, 8, 0) = 0x2040
	for (int y = -r; y < r; y++) {
		int hh = FtoL(std::sqrt(1.0 - (y * y) / rr) * hr);
		int sx = (FtoL(std::acos((double)-y / dr) * dr) + off) % w;
		int dx = px + y + r, dy = py - hh;
		auto put = [&](int yy, uint16_t v) {
			if (dx < 0 || yy < 0 || dx >= dst.Width() || yy >= dst.Height()) return;   // PORT: unclipped in the exe (the view fits)
			*(uint16_t *)(dst.Lock() + (ptrdiff_t)yy * dst.Pitch() + 2 * dx) = v;
		};
		for (int n = 0; n < hh * 2; n++) put(dy++, bg);
		for (int n = 0; n < work.Height(); n++) {
			if (sx >= 0 && sx < w) put(dy, *(const uint16_t *)(work.Lock() + (ptrdiff_t)n * work.Pitch() + 2 * sx));
			dy++;
		}
	}
}

// 0x49a8e0: when dirty the grid into the canvas (CVennMap::Render, flag = a turning view) and, with g_005adadc, every target's outline
// (the debug option: the palette colour g_00589d18[k]; else the target's colour) at the canvas origin with scale 1.0; then the view
void Collage::Render(Surface &dst, FindFillObject *o)
{
	bool pal = o && (o->m_flags & 2) == 2;
	if (dirty) {
		if (o) grid.Render(work, mode != 0, o->m_art[0]);
		if (g_data.drawOutlines) {
			int k = 0;
			for (auto &t : trays)
				for (auto &g : t->targets) {
					uint32_t c = pal ? g_data.hintColours[k] : g->colour;
					g->DrawOutline(work, 0, 0, 1.0, c);
					k++;
				}
		}
		dirty = false;
	}
	int w = work.Width(), h = work.Height();
	int x = (0x38e - w) / 2, y = (0x21c - h) / 2;
	switch (mode) {
	case 0: RenderFlat(dst, x, y, w, h); break;
	case 1: RenderBall(dst, x, y); break;
	case 2: RenderCylinder(dst, (0x38e - size) / 2, y); break;
	}
}

void Collage::DrawScrollButtons()   // 0x49b300
{
	if (g_scrollHidden == 0) {
		if (scrollUp) scrollUp->Draw();
		if (scrollDown) scrollDown->Draw();
	}
}

void Collage::ShowScrollButtons(bool hide)   // 0x49b690
{
	if (!hide && trays.size() > 4) {
		g_scrollHidden = 0;
		if (scrollUp) scrollUp->Load();
		if (scrollDown) scrollDown->Load();
	}
}

// 0x49b9b0
void Solution::Draw(Surface &dst)
{
	switch (state) {
	case 0:
	case 1:
		collage->Render(dst, owner);
		break;
	case 3:
	case 4:
		if (target)
			ChainOutline(target->contour, (double)curX, (double)curY, (uint32_t)target->contour.GetKeyAt(0), g_data.flyColour, dst,
				g_data.flyPen, scale, angle);
		break;
	case 5:
	case 6: {
		if (!target) break;
		Surface &pic = target->pic;
		int szx = pic.Width(), szy = pic.Height();
		Surface tmp;
		if (!tmp.Create(szx, szy, 16)) break;
		szx = FtoL(szx * scale);
		szy = FtoL(szy * scale);
		int sw = szx, sh = szy;
		int th = tmp.Height(), tw = tmp.Width();
		if (pic.HasPixels() && tmp.HasPixels() && sw > 0 && sh > 0) {   // PORT: GDI's StretchBlt of an empty size draws nothing
			focus::gdi98::StretchBlt(tmp, 0, 0, sw, sh, &pic, 0, 0, tw, th);
			int px = curX - sw / 2, py = curY - sh / 2;
			sw += px;
			sh += py;
			dst.TransBlt(px, py, sw, sh, &tmp, 0, 0, 0xff00ff);
		}
		break;
	}
	case 8:
	case 10:
		if (owner && owner->m_finished && tray) tray->DrawOriginalPhoto(dst, owner->m_dirPuzzle);
		break;
	}
}

// ---- CScrButton (TU 38)
bool ScrButton::Load()   // 0x4710a0
{
	hover = checked = pressed = lit = down = 0;
	for (int i = 0; i < 5; i++) {
		std::string s = names[i];
		if (!s.empty()) {
			img[i].Load(s, dir, 0, 0, 1);
			size_t dot = s.find('.');
			if (dot == std::string::npos) s += 'a';
			else s = s.substr(0, dot) + "a" + s.substr(dot);
			mask[i].Load(s, dir, 0, 0, 1);
		}
		if (img[i].HasPixels() && !mask[i].HasPixels()) img[i].BuildMask(0xff0000);
	}
	if (!rc.right) rc.right = rc.left + img[0].Width();
	if (!rc.bottom) rc.bottom = rc.top + img[0].Height();
	return true;
}

void ScrButton::Draw()   // 0x470e70 (no caption: the arrows' BtnText has none)
{
	bool alt = false;
	int i = (down || checked || lit) ? 1 : 0;
	if (hover && img[i + 2].HasPixels()) {
		i += 2;
		alt = true;
	}
	if (mask[i].HasPixels())
		surf.AlphaBlend(rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top, &img[i], &mask[i], 0, 0, -1, -1);
	else
		surf.BitBlt(rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top, &img[i], 0, 0, kRopSrcCopy);
	if (hover && !alt) {
		Rect r{rc.left, rc.top, rc.right, rc.bottom};
		for (int k = 0; k < 4; k++) {
			if (k) { r.left++; r.top++; r.right--; r.bottom--; }
			surf.Bevel(&r, true);
		}
	}
}

void ScrButton::OnEnter() { hover = 1; InvalidateRect(hwnd, &rc, 0); }    // 0x470e30
void ScrButton::OnLeave() { hover = 0; InvalidateRect(hwnd, &rc, 0); }    // 0x470e50

LRESULT ScrButton::WndProc(HWND h, UINT msg, WPARAM wp, LPARAM lp)   // 0x470bb0
{
	POINT pt{0, 0};
	switch (msg) {
	case WM_MOUSEMOVE:
		pt.x = (LONG)(lp & 0xffff);
		pt.y = (LONG)(((uint32_t)lp >> 16) & 0xffff);
		if (pressed) {
			if (PtInRect(&rc, pt)) {
				if (!lit) {
					lit = 1;
					InvalidateRect(hwnd, &rc, 0);
				}
			} else if (lit) {
				lit = 0;
				InvalidateRect(hwnd, &rc, 0);
			}
		} else {
			if (PtInRect(&rc, pt)) {
				if (!hover && ((GetCapture() == hwnd) ^ !pressed)) OnEnter();
			} else if (hover) {
				OnLeave();
			}
		}
		break;
	case WM_LBUTTONDOWN:
		pt.x = (LONG)(lp & 0xffff);
		pt.y = (LONG)(((uint32_t)lp >> 16) & 0xffff);
		if (PtInRect(&rc, pt)) {
			SetCapture(hwnd);
			lit = 1;
			pressed = 1;
			InvalidateRect(hwnd, &rc, 0);
		}
		break;
	case WM_LBUTTONUP:
		if (!pressed) return DefWindowProcA(h, msg, wp, lp);
		pt.x = (LONG)(lp & 0xffff);
		pt.y = (LONG)(((uint32_t)lp >> 16) & 0xffff);
		lit = 0;
		pressed = 0;
		ReleaseCapture();
		InvalidateRect(hwnd, &rc, 0);
		if (PtInRect(&rc, pt)) {
			if (type == 1) OnClick();
			else if (type == 2) { checked = !checked; OnClick(); }
			else if (type == 3) { checked = !checked; OnClick(); }   // (no radio group: the arrows are type 1)
		}
		break;
	}
	return DefWindowProcA(h, msg, wp, lp);
}

// the arrows' callbacks (TU 60: ScrollTraysUp / ScrollTraysDown): ScrollTrays(-1 / +1), then the puzzle's Redraw(1)
namespace {
void ScrollUpCb(void *c) { static_cast<Collage *>(c)->ScrollTrays(-1); if (FindFillObject *o = Live()) o->Redraw(1); }
void ScrollDownCb(void *c) { static_cast<Collage *>(c)->ScrollTrays(1); if (FindFillObject *o = Live()) o->Redraw(1); }
} // namespace

// the arrows of CCollage::Load 0x499ff0 (more than four trays): 'uparrow' at (0x9b, 3), 'dnarrow' at (0x9b, 0x21), the names + "_u.bmp",
// "_d.bmp", "_uh.bmp", "_dh.bmp" (g_005ad540 .. g_005ad528), the puzzle's window and back buffer, the type directory; the status texts
// 0x334d / 0x334e (BtnText's f4) are not read by CScrButton
bool MakeScrollArrows(Collage &c, FindFillObject *o)
{
	if (!o) return true;   // (the emulator cases' collage has no puzzle)
	const char *stems[2] = {"uparrow", "dnarrow"};
	const int tops[2] = {3, 0x21};
	std::unique_ptr<ScrButton> *slot[2] = {&c.scrollUp, &c.scrollDown};
	for (int k = 0; k < 2; k++) {
		if (*slot[k]) continue;
		std::unique_ptr<ScrButton> b(new ScrButton);
		b->hwnd = o->Wnd();
		b->surf = o->m_work;
		b->type = 1;
		b->rc = RECT{0x9b, tops[k], 0, 0};
		b->dir = o->m_dirType;
		std::string st = stems[k];
		b->names[0] = st + "_u.bmp";
		b->names[1] = st + "_d.bmp";
		b->names[2] = st + "_uh.bmp";
		b->names[3] = st + "_dh.bmp";
		b->cb = k == 0 ? ScrollUpCb : ScrollDownCb;
		b->cbArg = &c;
		if (!b->Load()) return false;
		*slot[k] = std::move(b);
	}
	return true;
}

void FindFillObject::DrawTrays(Surface &dst)   // 0x497220
{
	Collage *puz = m_collage.get();
	if (!puz) return;
	Surface &src = m_art[1];
	dst.BitBlt(0, 0, src.Width(), src.Height(), &src, 0, 0, kRopSrcCopy);
	for (auto &t : puz->trays) t->Draw(dst, m_art[2]);
}

// ================================================================ the hook's mapping, depth and pick (build/REF27/hook/testhook.cpp)
bool HookUnproj(const Collage &c, int px, int py, int &gx, int &gy)   // th_ffunproj
{
	double ang = c.viewAngle;
	const VennMap &g = c.grid;
	if (c.mode == 0) {
		px -= 0xcd;
		py -= 0x14;
		if (px < 0 || px >= 500 || py < 0 || py >= 500) return false;
		gx = px;
		gy = py;
	} else if (c.mode == 1) {
		int r = (c.size - 1) >> 1, dx = px - 0x1c7, dy = py - 0x10e;
		if (dx * dx + dy * dy > r * r) return false;
		double co = std::cos(-ang), s = std::sin(-ang);
		gx = FtoL(dx * co - dy * s) + r;
		gy = FtoL((dy * co) + (dx * s)) + r;
	} else if (c.mode == 2) {
		double t = ang / 6.283185307179586 + 0.25, sn = std::sin(0.05555555555555556 * 3.141592653589793);
		int w = c.workW, hh = c.workH, r = (c.size - 1) >> 1, off = FtoL(t * w);
		double dr = r, hr = r * sn;
		px -= 0x1c7;
		int h = FtoL(std::sqrt(1.0 - (double)(px * px) / (double)(r * r)) * hr);
		py = FtoL(py - (h + hr + 20.0));
		if ((px < 0 ? -px : px) >= r || py <= 0 || hh == 0 || w <= 0) return false;
		gx = (FtoL(std::acos(-px / dr) * dr) + off) % w;
		gy = py;
	} else {
		return false;
	}
	return gx >= 0 && gy >= 0 && gx < g.w && gy < g.h;
}

bool HookProj(const Collage &c, int gx, int gy, int &px, int &py)   // th_ffproj
{
	double ang = c.viewAngle, x0, y0;
	const VennMap &g = c.grid;
	if (c.mode == 0) {
		px = gx + 0xcd;
		py = gy + 0x14;
		return true;
	}
	if (c.mode == 1) {
		int r = (c.size - 1) >> 1;
		double u = gx - r, v = gy - r, co = std::cos(-ang), s = std::sin(-ang);
		x0 = u * co + v * s + 0x1c7;
		y0 = -u * s + v * co + 0x10e;
	} else if (c.mode == 2) {
		double t = ang / 6.283185307179586 + 0.25, sn = std::sin(0.05555555555555556 * 3.141592653589793);
		int w = c.workW, r = (c.size - 1) >> 1, off = FtoL(t * w);
		if (w <= 0 || r <= 0) return false;
		int a = ((gx - off) % w + w) % w;
		if (a >= FtoL(3.141592653589793 * r)) return false;
		double dx = -r * std::cos((a + 0.5) / (double)r), hr = r * sn;
		x0 = 0x1c7 + dx;
		y0 = gy + std::sqrt(1.0 - dx * dx / ((double)r * r)) * hr + hr + 20.0;
	} else {
		return false;
	}
	unsigned want = g.cells[(size_t)(gy * g.w + gx)] & 0xfff0u;
	int bx = 0, by = 0;
	long best = -1;
	const int rx = FtoL(x0 + 0.5), ry = FtoL(y0 + 0.5);
	for (int ey = -3; ey <= 3; ey++)
		for (int ex = -3; ex <= 3; ex++) {
			int qx = (int)((unsigned)rx + (unsigned)ex), qy = (int)((unsigned)ry + (unsigned)ey), cx, cy;   // (the hook's int sum, wrapping)
			if (!HookUnproj(c, qx, qy, cx, cy) || (g.cells[(size_t)(cy * g.w + cx)] & 0xfff0u) != want) continue;
			long d = (long)(cx - gx) * (cx - gx) + (long)(cy - gy) * (cy - gy);
			if (best < 0 || d < best) {
				best = d;
				bx = qx;
				by = qy;
			}
		}
	if (best < 0) return false;
	px = bx;
	py = by;
	return true;
}

std::vector<uint16_t> HookDepth(const VennMap &g)   // th_ffdepth (chamfer 3-4; 0 at a region's edge or the grid's)
{
	int w = g.w, h = g.h;
	std::vector<uint16_t> d((size_t)w * (size_t)h);
	const std::vector<uint16_t> &c = g.cells;
	for (int y = 0; y < h; y++)
		for (int x = 0; x < w; x++) {
			size_t i = (size_t)(y * w + x);
			unsigned m = c[i] & 0xfff0;
			d[i] = (!m || x == 0 || y == 0 || x == w - 1 || y == h - 1 || (c[i - 1] & 0xfff0u) != m || (c[i + 1] & 0xfff0u) != m ||
			        (c[i - (size_t)w] & 0xfff0u) != m || (c[i + (size_t)w] & 0xfff0u) != m) ? 0 : 60000;
		}
	for (int y = 1; y < h - 1; y++)
		for (int x = 1; x < w - 1; x++) {
			size_t i = (size_t)(y * w + x);
			unsigned v = d[i];
			if (!v) continue;
			if (d[i - 1] + 3u < v) v = d[i - 1] + 3;
			if (d[i - w] + 3u < v) v = d[i - w] + 3;
			if (d[i - w - 1] + 4u < v) v = d[i - w - 1] + 4;
			if (d[i - w + 1] + 4u < v) v = d[i - w + 1] + 4;
			d[i] = (uint16_t)v;
		}
	for (int y = h - 2; y >= 1; y--)
		for (int x = w - 2; x >= 1; x--) {
			size_t i = (size_t)(y * w + x);
			unsigned v = d[i];
			if (!v) continue;
			if (d[i + 1] + 3u < v) v = d[i + 1] + 3;
			if (d[i + w] + 3u < v) v = d[i + w] + 3;
			if (d[i + w + 1] + 4u < v) v = d[i + w + 1] + 4;
			if (d[i + w - 1] + 4u < v) v = d[i + w - 1] + 4;
			d[i] = (uint16_t)v;
		}
	return d;
}

bool HookPick(const VennMap &g, int t, int avoid, int &gx, int &gy, int &depth)   // th_ffpick
{
	std::vector<uint16_t> d = HookDepth(g);
	int n = g.w * g.h, best = -1;
	unsigned bit = 1u << (t + 4);
	for (int i = 0; i < n; i++) {
		unsigned c = g.cells[(size_t)i];
		if (!(c & bit) || (c & 8) || (avoid >= 0 && (int)(c & 7) == avoid)) continue;
		if (best < 0 || d[(size_t)i] > d[(size_t)best]) best = i;
	}
	if (best >= 0) {
		gx = best % g.w;
		gy = best / g.w;
		depth = d[(size_t)best];
	}
	return best >= 0;
}

// ================================================================ the hook's texts
namespace {
int D2i(double d) { return (int)(d < 0 ? d - 0.5 : d + 0.5); }   // th_d2i
uint32_t Crc32(const std::vector<uint16_t> &cells)                 // th_ffcrc over the cells as little-endian bytes
{
	static uint32_t t[256];
	if (!t[1])
		for (uint32_t i = 0; i < 256; i++) {
			uint32_t v = i;
			for (int k = 0; k < 8; k++) v = (v >> 1) ^ (0xedb88320u & (0u - (v & 1)));
			t[i] = v;
		}
	uint32_t c = 0xffffffffu;
	for (uint16_t v : cells) {
		c = t[(c ^ (v & 0xff)) & 0xff] ^ (c >> 8);
		c = t[(c ^ (v >> 8)) & 0xff] ^ (c >> 8);
	}
	return ~c;
}
bool HookGet(FindFillObject &o, int &ntray)   // th_ffget's conditions
{
	Collage *c = o.m_collage.get();
	if (!c) return false;
	ntray = c->trays.size() <= 16 ? (int)c->trays.size() : 0;
	// v9.1 of the hook took its 1024 limit away (level 4's workshop has a grid of 1256 x 430): only the byte count may not overflow
	return !c->grid.cells.empty() && c->grid.w > 0 && c->grid.h > 0 && c->grid.w <= 0x3fffffff / c->grid.h;
}
} // namespace

std::string HookStateText(FindFillObject &o, bool withOrigin)   // th_ffstate
{
	int ntray = 0;
	if (!HookGet(o, ntray)) return "findfill: no collage\n";
	Collage &c = *o.m_collage;
	int ntarget = 0;
	for (int i = 0; i < ntray; i++) ntarget += (int)c.trays[(size_t)i]->targets.size();
	char line[400];
	std::string t;
	std::snprintf(line, sizeof line, "findfill: trays %d targets %d tool %d flags %lu lesson %d finished %d mode %d size %d viewangle %d viewclock %d "
	              "firsttray %d hintcolour %d", ntray, ntarget, o.m_tool, (unsigned long)o.m_flags, o.m_lessonStep, o.m_finished ? 1 : 0, c.mode, c.size,
	              D2i(c.viewAngle * 1000.0), D2i(g_viewClock * 1000.0), c.firstTray, g_hintColour);
	t += line;
	if (withOrigin) {
		POINT q{0, 0};
		if (o.Wnd()) ClientToScreen(o.Wnd(), &q);   // th_puzorigin (the port's screen = the main window's client)
		std::snprintf(line, sizeof line, " window origin %ld,%ld", (long)q.x, (long)q.y);
		t += line;
	}
	t += "\n";
	// HOOK91 begin (docs/EVENT_LOG.md v9.1, docs/HOOK_M91.md): timer / angle / scale print `-` while the exe has not written them, as
	// th_ffstate. The exe's test is its m_fly.m_contour (+0x20, zeroed by the constructor 0x49b8b0, set only by a NextTarget 0x49c010 that
	// found a target); the port's Solution has no such field: its `to` (+0x3c / +0x40, also zeroed by the constructor and set in the same
	// block of NextTarget: tray position + half the tray cell, never 0,0 for a tray at x, y >= 0) stands for it. state = +0x28.
	if (Solution *s = o.m_solution.get()) {
		const bool drawn = s->flyContour != nullptr;   // CITY1: the exe's own test (+0x20 m_fly.m_contour), was `to` != 0,0

		char tm[16], an[16], sc[16];
		if (s->state == 0 && !drawn) std::snprintf(tm, sizeof tm, "-"); else std::snprintf(tm, sizeof tm, "%d", D2i(s->timer * 1000.0));
		if (!drawn) { std::snprintf(an, sizeof an, "-"); std::snprintf(sc, sizeof sc, "-"); }
		else { std::snprintf(an, sizeof an, "%d", D2i(s->angle * 1000.0)); std::snprintf(sc, sizeof sc, "%d", D2i(s->scale * 1000.0)); }
		std::snprintf(line, sizeof line, " solution state %d index %d mask %lu cur %d,%d to %d,%d timer %s angle %s scale %s\n", s->state, s->index,
		              (unsigned long)s->mask, s->curX, s->curY, s->toX, s->toY, tm, an, sc);
	}
	// HOOK91 end
	else
		std::snprintf(line, sizeof line, " solution none\n");
	t += line;
	for (int j = 0; j < ntray; j++) {
		Tray &tr = *c.trays[(size_t)j];
		std::snprintf(line, sizeof line, " tray %d pos %d,%d hot %d\n", j, tr.posX, tr.posY, (int)tr.hot);
		t += line;
	}
	static unsigned long cnt[12][9];
	unsigned long filled = 0, tiny = 0;
	for (auto &r : cnt)
		for (auto &v : r) v = 0;
	for (uint16_t v : c.grid.cells) {
		unsigned m = v >> 4;
		if (v & 7) filled++;
		if (v & 8) tiny++;
		for (int b = 0; m && b < 12; b++, m >>= 1)
			if (m & 1) {
				cnt[b][v & 7]++;
				if (v & 8) cnt[b][8]++;
			}
	}
	uint32_t crc = Crc32(c.grid.cells);
	int idx = 0;
	for (int j = 0; j < ntray && idx < ntarget && idx < 12; j++)
		for (size_t k = 0; k < c.trays[(size_t)j]->targets.size() && idx < ntarget && idx < 12; k++, idx++) {
			Target &g = *c.trays[(size_t)j]->targets[k];
			unsigned long *q = cnt[idx];
			std::snprintf(line, sizeof line, " target %d tray %d found %d colour %lu cells %lu fill %lu,%lu,%lu,%lu,%lu tinycells %lu\n", idx, j, g.found & 1,
			              (unsigned long)g.colour, q[0] + q[1] + q[2] + q[3] + q[4] + q[5] + q[6] + q[7], q[0], q[1], q[2], q[3], q[4], q[8]);
			t += line;
		}
	std::snprintf(line, sizeof line, " grid %dx%d crc %lu filled %lu tiny %lu\nfindfill: %d targets\n", c.grid.w, c.grid.h, (unsigned long)crc, filled, tiny,
	              ntarget);
	t += line;
	return t;
}

std::string HookDumpText(FindFillObject &o)   // th_dumpfindfill (every region; the hook drops region lines past its 16 KB text: see m29_compare)
{
	std::string t = HookStateText(o, true);
	int ntray = 0;
	if (!HookGet(o, ntray)) return t;
	Collage &c = *o.m_collage;
	const VennMap &g = c.grid;
	int w = g.w, h = g.h, n = w * h, k = 0;
	std::vector<uint16_t> d = HookDepth(g);
	std::vector<uint8_t> seen((size_t)n);
	std::vector<int> st((size_t)n);
	POINT org{0, 0};
	if (o.Wnd()) ClientToScreen(o.Wnd(), &org);
	char line[300];
	for (int i = 0; i < n; i++) {
		unsigned m = g.cells[(size_t)i] & 0xfff0;
		if (!m || seen[(size_t)i]) continue;
		int sp = 0, cells = 0, best = i;
		st[(size_t)sp++] = i;
		seen[(size_t)i] = 1;
		while (sp) {
			int j = st[(size_t)--sp], x = j % w, y = j / w;
			cells++;
			if (d[(size_t)j] > d[(size_t)best] || (d[(size_t)j] == d[(size_t)best] && j < best)) best = j;
			if (x > 0 && !seen[(size_t)(j - 1)] && (g.cells[(size_t)(j - 1)] & 0xfff0u) == m) { seen[(size_t)(j - 1)] = 1; st[(size_t)sp++] = j - 1; }
			if (x < w - 1 && !seen[(size_t)(j + 1)] && (g.cells[(size_t)(j + 1)] & 0xfff0u) == m) { seen[(size_t)(j + 1)] = 1; st[(size_t)sp++] = j + 1; }
			if (y > 0 && !seen[(size_t)(j - w)] && (g.cells[(size_t)(j - w)] & 0xfff0u) == m) { seen[(size_t)(j - w)] = 1; st[(size_t)sp++] = j - w; }
			if (y < h - 1 && !seen[(size_t)(j + w)] && (g.cells[(size_t)(j + w)] & 0xfff0u) == m) { seen[(size_t)(j + w)] = 1; st[(size_t)sp++] = j + w; }
		}
		int px = -1, py = -1;
		long sx = -1, sy = -1;
		if (HookProj(c, best % w, best / w, px, py)) {
			sx = org.x + px;
			sy = org.y + py;
		}
		std::snprintf(line, sizeof line, " region %d mask %u fill %u tiny %u first %d,%d cells %d deep %d,%d depth %u click %ld,%ld\n", k++, m >> 4,
		              (unsigned)(g.cells[(size_t)i] & 7), (unsigned)((g.cells[(size_t)i] >> 3) & 1), i % w, i / w, cells, best % w, best / w,
		              (unsigned)d[(size_t)best], sx, sy);
		t += line;
	}
	std::snprintf(line, sizeof line, "findfill: %d regions\n", k);
	t += line;
	return t;
}

} // namespace ff
} // namespace pb
