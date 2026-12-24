// rotascope_board.cpp -- M8: the Rotascope board (pb/rotascope.h): the record (TU 106 / 108), the edge-table rasteriser
// (TU 111), the sections (TU 110) and the ring board (TU 109). Every function names the exe address it mirrors; the
// arithmetic keeps the exe's types and order (doubles where the exe keeps a value in the FPU at 53-bit precision,
// floats where it stores one: build/PORT8 notes in docs/PORT_M8.md).
#include "pb/rotascope.h"

#include <cmath>
#include <cstdlib>
#include <cstring>

namespace pb {
namespace rota {

using namespace pbwin;

// ================================================================ CMemStream (0x4979f0 / 0x497a20)
int MemStream::Read(void *p, int n)
{
	if (n < 0) return 0;
	size_t k = (size_t)n;
	if ((size_t)(m_end - m_cur) < k) k = (size_t)(m_end - m_cur);   // PORT: bounded (the original read past the record)
	std::memcpy(p, m_cur, k);
	m_cur += k;
	return (int)k;
}

int MemStream::Write(const void *p, int n)
{
	if (n < 0) return 0;
	size_t k = (size_t)n;
	if ((size_t)(m_end - m_cur) < k) k = (size_t)(m_end - m_cur);
	std::memcpy(m_cur, p, k);
	m_cur += k;
	return (int)k;
}

// ================================================================ CGridState (TU 108)
bool GridState::Load(MemStream &s)   // 0x4f06f0
{
	for (int r_ = 0; r_ < 8; r_++)
		for (int j = 0; j < 8; j++)
			if (s.Read(&cell[r_ * 8 + j].a, 1) != 1 || s.Read(&cell[r_ * 8 + j].b, 1) != 1) return false;
	return s.Read(&r, 1) == 1 && s.Read(&c, 1) == 1 && s.Read(&a, 4) == 4 && s.Read(&b, 4) == 4;
}

bool GridState::Save(MemStream &s)   // 0x4f07c0
{
	for (int r_ = 0; r_ < 8; r_++)
		for (int j = 0; j < 8; j++)
			if (s.Write(&cell[r_ * 8 + j].a, 1) != 1 || s.Write(&cell[r_ * 8 + j].b, 1) != 1) return false;
	return s.Write(&r, 1) == 1 && s.Write(&c, 1) == 1 && s.Write(&a, 4) == 4 && s.Write(&b, 4) == 4;
}

// ================================================================ CPuzzle (TU 106)
PuzzleRecord::PuzzleRecord()   // 0x4efde0: name "New Puzzle" (g_0058b8cc); s24 from g_0058b8d0 (overwritten by every Load)
{
	std::strcpy(name, "New Puzzle");
}

namespace {
bool ReadStr(MemStream &s, char *p, size_t cap)   // 0x4f0200 (PORT: bounded by the field; the original had no limit)
{
	size_t i = 0;
	char ch = 0;
	do {
		if (s.Read(&ch, 1) != 1) return false;
		if (i + 1 < cap) p[i++] = ch;
	} while (ch);
	p[i < cap ? i : cap - 1] = 0;
	return true;
}
bool WriteStr(MemStream &s, const char *p)   // 0x4f0230
{
	do {
		if (s.Write(p, 1) != 1) return false;
	} while (*p++);
	return true;
}
} // namespace

bool PuzzleRecord::Load(MemStream &s, GridState &st0)   // 0x4efea0
{
	int32_t tag = 0, ver = 0;
	bool ok = s.Read(&tag, 4) == 4 && tag == 0x6f72655a;
	if (ok) {
		ok = s.Read(&ver, 4) == 4;
		if (ok) {
			ok = ReadStr(s, name, sizeof name);
			if (ok) ok = s.Read(&f130, 4) == 4;
		}
	}
	version = ver;
	f138 = 0;
	if (ok) {
		if (ver > 1) ok = s.Read(&f138, 4) == 4;
		if (ok) {
			ok = s.Read(&f13c, 4) == 4 && s.Read(&f140, 4) == 4;
			if (ok) ok = st0.Load(s);
		}
	}
	f134 = 0xe1;
	if (ok) {
		if (ver > 2) ok = s.Read(&f134, 4) == 4;
		if (ok) {
			ok = ReadStr(s, s24, sizeof s24);
			if (ok) {
				ok = s.Read(&f128, 4) == 4;
				if (ok) {
					f12c.clear();
					ok = f128 >= 0 && (size_t)f128 <= (size_t)(s.m_end - s.m_cur);   // PORT: new char[f128] of a damaged length
					if (ok) {
						hasBlob = true;
						f12c.resize((size_t)f128);
						ok = f128 == s.Read(f12c.data(), f128);
					}
				}
			}
		}
	}
	return ok;
}

bool PuzzleRecord::Save(MemStream &s, GridState &st0, int centreAngle)   // 0x4f0020
{
	int32_t v = 0x6f72655a;
	if (s.Write(&v, 4) != 4) return false;
	v = 3;
	if (s.Write(&v, 4) != 4) return false;
	if (!WriteStr(s, name)) return false;
	if (s.Write(&f130, 4) != 4 || s.Write(&f138, 4) != 4) return false;
	if (s.Write(&f13c, 4) != 4 || s.Write(&f140, 4) != 4) return false;
	if (!st0.Save(s)) return false;
	f134 = centreAngle;
	if (s.Write(&f134, 4) != 4) return false;
	if (!WriteStr(s, s24)) return false;
	if (s.Write(&f128, 4) != 4) return false;
	return f128 == s.Write(f12c.data(), f128);
}

unsigned PuzzleRecord::Size() const   // 0x4f01b0
{
	return (unsigned)f128 + 0x20 + GridState::Size() + (unsigned)std::strlen(name) + 1 + (unsigned)std::strlen(s24) + 1;
}

long FindZeroTag(const uint8_t *buf, size_t len)   // the scan of LoadFile 0x4ef390: `cnt = len - 4; while (cnt-- != 0)`
{
	if (len < 4) return -1;   // PORT: the original's counter started negative and walked the heap
	long cnt = (long)len - 4;
	const uint8_t *p = buf;
	while (cnt-- != 0) {
		if (p[0] == 0x5a && p[1] == 0x65 && p[2] == 0x72 && p[3] == 0x6f) break;
		p++;
	}
	return cnt >= 0 ? (long)(p - buf) : -1;
}

// ================================================================ the raster state (TU 111 globals)
Raster &R()
{
	static Raster r;
	return r;
}

static int32_t Rd32(const uint8_t *p) { int32_t v; std::memcpy(&v, p, 4); return v; }

int Raster::MaskLo(int row) const
{
	long off = 8L * (row + 250);
	return off >= 0 && off + 8 <= (long)sizeof mem ? Rd32(mem + off) : 0;
}

int Raster::MaskHi(int row) const
{
	long off = 8L * (row + 250) + 4;
	return off >= 0 && off + 4 <= (long)sizeof mem ? Rd32(mem + off) : 0;
}

void Raster::SetMask(int row, int lo, int hi)
{
	long off = 8L * (row + 250);
	if (off < 0 || off + 8 > 4000) return;   // (the mask writes stay inside: rows -250 .. 249 of a radius <= 250)
	std::memcpy(mem + off, &lo, 4);
	std::memcpy(mem + off + 4, &hi, 4);
}

Edge Raster::GetEdge(int index) const
{
	Edge e;
	long off = 4000L + 10L * index;
	if (off < 4000 || off + 10 > (long)sizeof mem) return e;
	std::memcpy(&e.n, mem + off, 2);
	std::memcpy(e.v, mem + off + 2, 8);
	return e;
}

void Raster::PutEdge(int index, const Edge &e)
{
	long off = 4000L + 10L * index;
	if (off < 4000 || off + 10 > 9000) return;
	std::memcpy(mem + off, &e.n, 2);
	std::memcpy(mem + off + 2, e.v, 8);
}

// 2 pi as TU 111's header has it (3.1415926535 * 2, not the double nearest 2 pi): g_005d1d40
static const double kTwoPi = 3.1415926535 * 2.0;

void Edge::AddX(int16_t x)   // 0x4f31c0
{
	for (int i = 0; i < n; i++) {
		int16_t c = v[i];
		int t = c;
		if (std::abs(t - x) < 2) return;
		if (c > x) {
			v[i] = x;
			x = (int16_t)t;
		}
	}
	if (n < 4) {
		v[n] = x;
		n++;
	}
}

double CosDeg(double x) { return std::cos((kTwoPi * x) * 0.002777777777777778); }   // 0x4f3240
double SinDeg(double x) { return std::sin((kTwoPi * x) * 0.002777777777777778); }   // 0x4f3260

void PolarToXY(int r, int *out, double ang)   // 0x4f3280
{
	double dr = (double)r;
	out[0] = (int)(CosDeg(ang) * dr + 0.5);
	out[1] = -(int)(SinDeg(ang) * dr + 0.5);
}

void XYToPolar(int x, int y, int *rad, int *ang)   // 0x4f32e0
{
	*rad = (int)(std::hypot((double)x, (double)y) + 0.5);
	double a = -std::atan2((double)y, (double)x);
	*ang = (int)(a * 360.0 / kTwoPi + 0.5);
	while (*ang < 0) *ang += 0x168;
	while (*ang > 0x168) *ang -= 0x168;
}

void ClearEdges()   // 0x4f3370
{
	std::memset(R().mem + 4000, 0, 5000);
	R().minRow = 500;
	R().maxRow = -500;
}

void AddPoint(int row, int v)   // 0x4f3570
{
	Raster &g = R();
	if (row < g.minRow) g.minRow = row;
	if (row > g.maxRow) g.maxRow = row;
	row += 250;
	if (row >= 0 && row < 500) {
		Edge e = g.GetEdge(row);
		e.AddX((int16_t)v);
		g.PutEdge(row, e);
	}
}

static inline bool InArc(double t, double s, double e) { return s < e ? (t >= s && t <= e) : (t >= s || t <= e); }

void ScanArc(int r, int a0, int a1)   // 0x4f33a0
{
	if (a1 >= 360) a1 -= 360;
	if (a0 < 0) a0 += 360;
	if (a0 >= 360) a0 -= 360;
	double s = a0 * kTwoPi * (1.0 / 360.0);
	double e = a1 * kTwoPi * (1.0 / 360.0);
	for (int y = -r; y <= r; y++) {
		double t = -std::asin(y / (double)r);
		if (0.0 > t) t += kTwoPi;
		if (InArc(t, s, e)) {
			int x = (int)(std::cos(t) * r + 0.5);
			if (x != 0 || a0 == 90 || a1 == 90 || a0 == 270 || a1 == 270) AddPoint(y, x);
			if (x == 0) continue;
		}
		t = 3.1415926535 - t;
		if (0.0 > t) t += kTwoPi;
		if (InArc(t, s, e)) {
			int x = (int)(std::cos(t) * r + 0.5);
			if (x != 0 || a0 == 90 || a1 == 90 || a0 == 270 || a1 == 270) AddPoint(y, x);
		}
	}
}

void ScanLine(const int *p1, const int *p2)   // 0x4f35b0 (equivalent row)
{
	int x2 = p2[0], x1 = p1[0];
	int dx = x2 - x1, adx = dx < 0 ? -dx : dx;
	int y2 = p2[1], y1 = p1[1];
	int dy = y2 - y1, ady = dy < 0 ? -dy : dy;
	if (adx == 0) {
		if (y1 < y2) {
			for (y1++; y1 < p2[1]; y1++) AddPoint(y1, p1[0]);
		} else {
			for (y2++; y2 < p1[1]; y2++) AddPoint(y2, p1[0]);
		}
		return;
	}
	int sx = dx > 0 ? 1 : (dx >= 0) - 1;
	int sy = dy > 0 ? 1 : (dy >= 0) - 1;
	if (adx >= ady) {
		int e = ady * 2 - adx, step = (ady - adx) * 2, y = y1, x = x1;
		while (x != p2[0]) {
			if (e > 0) {
				if (x != p1[0]) AddPoint(y, x);
				e += step;
				y += sy;
			} else {
				e += ady * 2;
			}
			x += sx;
		}
		AddPoint(y, x);
	} else {
		int e = adx * 2 - ady, x = x1, step = (adx - ady) * 2, y = y1;
		while (y != p2[1]) {
			if (y != p1[1]) AddPoint(y, x);
			if (e > 0) {
				e += step;
				x += sx;
			} else {
				e += adx * 2;
			}
			y += sy;
		}
		AddPoint(y, x);
	}
}

static void HLine(Surface *s, int x0, int x1, int y, uint32_t c)   // 0x4f3770
{
	for (; x0 <= x1; x0++) s->SetPixel((uint32_t)x0, y, c);
}

void DrawArc(Surface *dc, uint32_t color, int r, int a0, int a1)   // 0x4f37a0
{
	const int cx = RotascopeObject::kCX, cy = RotascopeObject::kCY;
	int p1 = -1000, p2 = -1000;
	if (a1 > 360) a1 -= 360;
	double s = a0 * kTwoPi * (1.0 / 360.0) - 0.0005;
	double e = a1 * kTwoPi * (1.0 / 360.0) + 0.0005;
	for (int y = -r; y <= r; y++) {
		double t = -std::asin(y / (double)r);
		if (0.0 > t) t += kTwoPi;
		if (InArc(t, s, e)) {
			int x = (int)(std::cos(t) * r + 0.5);
			if (p1 != -1000) {
				if (p1 < x) HLine(dc, cx + p1, cx + x, cy + y - 1, color);
				else HLine(dc, cx + x, cx + p1, cy + y - 1, color);
			}
			p1 = x;
		}
		t = 3.1415926535 - t;
		if (0.0 > t) t += kTwoPi;
		if (InArc(t, s, e)) {
			int x = (int)(std::cos(t) * r + 0.5);
			if (p2 != -1000) {
				if (p2 < x) HLine(dc, cx + p2, cx + x, cy + y - 1, color);
				else HLine(dc, cx + x, cx + p2, cy + y - 1, color);
			}
			p2 = x;
		}
	}
}

void DrawLine(Surface *dc, uint32_t color, const int *a, const int *b)   // 0x4f39b0 (equivalent row)
{
	const int cx = RotascopeObject::kCX, cy = RotascopeObject::kCY;
	int x = a[0], dx = b[0] - x, adx = dx < 0 ? -dx : dx;
	int y = a[1], dy = b[1] - y, ady = dy < 0 ? -dy : dy;
	if (adx == 0) {
		for (; y < b[1]; y++) dc->SetPixel((uint32_t)(cx + a[0]), cy + y, color);
		if (b[1] <= a[1])
			for (y = b[1]; y < a[1]; y++) dc->SetPixel((uint32_t)(cx + a[0]), cy + y, color);
		return;
	}
	int sx = dx > 0 ? 1 : (dx < 0 ? -1 : 0), sy = dy > 0 ? 1 : (dy < 0 ? -1 : 0);
	if (adx >= ady) {
		int err = 2 * ady - adx, inc = 2 * (ady - adx);
		while (x != b[0]) {
			if (err <= 0) err += 2 * ady;
			else { err += inc; y += sy; }
			x += sx;
			dc->SetPixel((uint32_t)(cx + x), cy + y, color);
		}
	} else {
		int err = 2 * adx - ady, inc = 2 * (adx - ady);
		while (y != b[1]) {
			if (err <= 0) err += 2 * adx;
			else { err += inc; x += sx; }
			y += sy;
			dc->SetPixel((uint32_t)(cx + x), cy + y, color);
		}
	}
	dc->SetPixel((uint32_t)(cx + x), cy + y, color);
}

static void MaskExtend(int idx, int v)   // 0x4f3cd0
{
	Raster &g = R();
	int lo = g.MaskLo(idx), hi = g.MaskHi(idx);
	if (v < lo) lo = v;
	if (v > hi) hi = v;
	g.SetMask(idx, lo, hi);
}

void BuildCircleMask(int r)   // 0x4f3bb0
{
	std::memset(R().mem, 0, 4000);
	int a[2], b[2];
	PolarToXY(r, a, 0.0);
	MaskExtend(a[1], a[0]);
	double step = (double)r * (1.0 / 3600.0) * kTwoPi;
	double ang = 0.0;
	do {
		PolarToXY(r, b, ang);
		if (b[0] != a[0] || b[1] != a[1]) {
			if (b[1] + 1 != 0 || b[0] != 0) MaskExtend((b[1] + a[1]) / 2, (a[0] + b[0]) / 2);
			MaskExtend(b[1], b[0]);
			a[0] = b[0];
			a[1] = b[1];
		}
		ang += step;
	} while (ang <= 360.0);
	PolarToXY(r, b, 360.0);
	if (b[0] != a[0] || b[1] != a[1]) MaskExtend(b[1], b[0]);
}

void ClipSpan(int row, int *lo, int *hi)   // 0x4f2450
{
	if (*lo < R().MaskLo(row)) *lo = R().MaskLo(row);
	if (*hi > R().MaskHi(row)) *hi = R().MaskHi(row);
}

// ================================================================ the sections (TU 110)
namespace {
inline int Sgn(int v) { return v > 0 ? 1 : (v < 0 ? -1 : 0); }

// g_005d1d20: the pixel copier for the picture's bytes per pixel (0x4f22c0 .. 0x4f22f0), or the inverting one (0x4f2300 .. 0x4f2350)
inline void CopyPixel(uint8_t *d, const uint8_t *s)
{
	const Raster &g = R();
	for (int k = 0; k < g.bpp; k++) d[k] = g.invert ? (uint8_t)~s[k] : s[k];
}

// the bytes a span may touch from p (PORT: the original copied without a per-pixel bound)
inline bool SpanFits(Surface *s, const uint8_t *p, int n)
{
	if (!p || n <= 0) return p != nullptr;
	const SurfaceData &d = s->Data();
	const uint8_t *lo = d.store.data(), *hi = d.store.data() + d.store.size();
	return p >= lo && p + (size_t)n * (size_t)R().bpp <= hi;
}
} // namespace

void CSection::SetContent(CSection *piece, bool redraw)   // 0x4f2370
{
	if (piece != m_pContent) {
		m_pContent = piece;
		if (redraw && Live()) Fill(Live()->Background());
	}
}

void CSection::CopySpanEmpty(Surface *dst, int row, int x0, int x1)   // 0x4f23b0
{
	ClipSpan(row, &x0, &x1);
	RotascopeObject *o = Live();
	uint8_t *d1 = o->GetSurface(1)->PixelAddr(x0 + 0xfa, row + 0xfa);
	uint8_t *d2 = dst->PixelAddr(RotascopeObject::kCX + x0, RotascopeObject::kCY + row);
	if (d1 && d2 && x1 >= x0 && SpanFits(o->GetSurface(1), d1, x1 - x0 + 1) && SpanFits(dst, d2, x1 - x0 + 1))
		for (; x0 <= x1; x0++, d1 += R().bpp, d2 += R().bpp) CopyPixel(d2, d1);
}

void CSection::CopySpanHome(Surface *dst, int row, int x0, int x1)   // 0x4f2480
{
	ClipSpan(row, &x0, &x1);
	RotascopeObject *o = Live();
	uint8_t *d1 = o->GetSurface(0)->PixelAddr(x0 + R().picX, row + R().picY);
	uint8_t *d2 = dst->PixelAddr(x0 + RotascopeObject::kCX, row + RotascopeObject::kCY);
	if (d1 && d2 && x0 <= x1 && SpanFits(o->GetSurface(0), d1, x1 - x0 + 1) && SpanFits(dst, d2, x1 - x0 + 1))
		for (; x0 <= x1; x0++, d1 += R().bpp, d2 += R().bpp) CopyPixel(d2, d1);
}

void CSection::CopySpanRotated(Surface *dst, int row, int x0, int x1)   // 0x4f2530
{
	ClipSpan(row, &x0, &x1);
	Raster &g = R();
	Surface *pic = Live()->GetSurface(0);
	uint8_t *d2 = dst->PixelAddr(RotascopeObject::kCX + x0, RotascopeObject::kCY + row);
	if (d2 && x1 >= x0 && !SpanFits(dst, d2, x1 - x0 + 1)) return;
	for (int i = x0; i <= x1; i++) {
		int a = (int)((double)row * g.m01 + (double)i * g.m00 + 0.5);
		int b = (int)((double)row * g.m11 + (double)i * g.m10 + 0.5);
		uint8_t *d1 = pic->PixelAddr(g.picX + a, g.picY + b);
		if (d2 && d1) CopyPixel(d2, d1);
		if (d2) d2 += g.bpp;
	}
}

CRingSection::CRingSection(int a0, int a1, int r0, int r1) : m_nA0(a0), m_nR0(r0), m_nA1(a1), m_nR1(r1)   // 0x4f2630
{
	ComputeCorners();
}

void CRingSection::SetBounds(int a0, int a1, int r0, int r1)   // 0x4f2a60
{
	m_nA0 = a0;
	m_nA1 = a1;
	m_nR0 = r0;
	m_nR1 = r1;
	ComputeCorners();
}

void CRingSection::ComputeCorners()   // 0x4f2a90
{
	PolarToXY(m_nR0, m_pts[0], (double)m_nA0);
	PolarToXY(m_nR0, m_pts[1], (double)m_nA1);
	PolarToXY(m_nR1, m_pts[2], (double)m_nA0);
	PolarToXY(m_nR1, m_pts[3], (double)m_nA1);
}

void CRingSection::Fill(Surface *surf)   // 0x4f2680
{
	Raster &g = R();
	ClearEdges();
	ScanArc(m_nR0, m_nA0, m_nA1);
	ScanArc(m_nR1, m_nA0, m_nA1);
	ScanLine(m_pts[0], m_pts[2]);
	ScanLine(m_pts[1], m_pts[3]);
	if (m_nA0 < 0x10e && m_nA1 > 0x10e) g.minRow += 2;
	else g.maxRow--;
	int idx = g.minRow + 250;
	int mode = GetContent() == nullptr ? 0 : IsHome() ? 1 : 2;
	if (mode == 2) {
		int a, b;
		static_cast<CRingSection *>(m_pContent)->GetStart(&a, &b);
		float sc = (float)((double)b / (double)m_nR0);   // fild / fidiv, then fstp dword (0x4f285a)
		a = m_nA0 - a;
		double c = CosDeg(a) * (double)sc;
		double sn = SinDeg(a) * (double)sc;
		g.m00 = c;
		g.m01 = -sn;
		g.m10 = sn;
		g.m11 = c;
	}
	for (int row = g.minRow; row <= g.maxRow; row++, idx++) {
		Edge e = g.GetEdge(idx);
		Edge q = e;
		if (e.n != 2 && e.n != 4) q = g.GetEdge(idx - Sgn(row));
		if (q.n == 0) continue;
		for (int k = 0; k < 2; k++) {
			if (q.n < 2 + 2 * k) break;
			int x0 = q.v[2 * k], x1 = q.v[2 * k + 1];
			if (mode == 0) CopySpanEmpty(surf, row, x0, x1);
			else if (mode == 1) CopySpanHome(surf, row, x0, x1);
			else CopySpanRotated(surf, row, x0, x1);
		}
	}
	DrawOutline(surf);
}

void CRingSection::DrawOutline(Surface *dc)   // 0x4f2970
{
	RotascopeObject *o = Live();
	RingBoard *s = o->brd.get();
	bool sel = s && (s->m_flags & 1) == 1;
	uint32_t color = (uint32_t)o->puz.f13c;
	if (s && s->IsPending(this)) color = color != 0xffffff ? 0xffffff : 0xff;
	else if (!sel) return;
	DrawArc(dc, color, m_nR0, m_nA0, m_nA1);
	DrawArc(dc, color, m_nR1, m_nA0, m_nA1);
	DrawLine(dc, color, m_pts[0], m_pts[2]);
	DrawLine(dc, color, m_pts[1], m_pts[3]);
}

void CCenterSection::Fill(Surface *surf)   // 0x4f2b40
{
	Raster &g = R();
	ClearEdges();
	ScanArc(m_nRadius, 0, 0x168);
	int idx = g.minRow + 250;
	if (GetContent() == nullptr) {
		for (int i = g.minRow; i <= g.maxRow; i++, idx++) {
			Edge e = g.GetEdge(idx);
			if (e.n >= 2) CopySpanEmpty(surf, i, e.v[0], e.v[1]);
		}
	} else {
		double ang = m_nAngle - 0xe1;
		double c = CosDeg(ang);
		double sn = SinDeg(ang);
		g.m00 = c;
		g.m01 = -sn;
		g.m10 = sn;
		g.m11 = c;
		for (int i = g.minRow; i <= g.maxRow; i++, idx++) {
			Edge e = g.GetEdge(idx);
			Edge p = e;
			if (e.n & 1) p = g.GetEdge(idx - Sgn(i));
			if (p.n == 2) CopySpanPolarWarp(surf, i, p.v[0], p.v[1]);
		}
	}
	DrawOutline(surf);
}

void CCenterSection::DrawDisc(Surface *dc, bool flag)   // 0x4f2ca0 (equivalent row)
{
	Raster &g = R();
	ClearEdges();
	ScanArc(m_nRadius, 0, 0x168);
	if (flag) g.invert = true;
	int idx = g.minRow + 250;
	if (m_nAngle == 0) {
		for (int i = g.minRow; i <= g.maxRow; i++, idx++) {
			Edge e = g.GetEdge(idx);
			if (e.n >= 2) CopySpanHome(dc, i, e.v[0], e.v[1]);
		}
	} else {
		double ang = m_nAngle;
		double c = CosDeg(ang), sn = SinDeg(ang);
		g.m00 = c;
		g.m01 = -sn;
		g.m10 = sn;
		g.m11 = c;
		for (int i = g.minRow; i <= g.maxRow; i++, idx++) {
			Edge e = g.GetEdge(idx);
			Edge p = e;
			if (e.n & 1) p = g.GetEdge(idx - Sgn(i));
			if (p.n == 2) CopySpanRotated(dc, i, p.v[0], p.v[1]);
		}
	}
	g.invert = false;   // the copier of the picture's depth again
}

void CCenterSection::DrawOutline(Surface *dc)   // 0x4f2e20
{
	RotascopeObject *o = Live();
	RingBoard *s = o->brd.get();
	bool sel = s && (s->m_flags & 1) == 1;
	uint32_t color = (uint32_t)o->puz.f13c;
	if (s && s->IsPending(this)) color = color != 0xffffff ? 0xffffff : 0xff;
	else if (!sel) return;
	DrawArc(dc, color, m_nRadius, 0, 0x168);
}

void CCenterSection::CopySpanPolarWarp(Surface *dst, int row, int x0, int x1)   // 0x4f2e90
{
	ClipSpan(row, &x0, &x1);
	Raster &g = R();
	Surface *pic = Live()->GetSurface(0);
	int a0, a1, r0, r1;
	static_cast<CRingSection *>(GetContent())->GetBounds(&a0, &a1, &r0, &r1);
	double step = (double)(a1 - a0) / (double)(m_nRadius * 2);
	uint8_t *d2 = dst->PixelAddr(RotascopeObject::kCX + x0, RotascopeObject::kCY + row);
	if (d2 && x1 >= x0 && !SpanFits(dst, d2, x1 - x0 + 1)) return;
	for (int i = x0; i <= x1; i++) {
		int p[2];
		p[0] = (int)((double)row * g.m01 + (double)i * g.m00 + 0.5);
		p[1] = (int)((double)row * g.m11 + (double)i * g.m10 + 0.5);
		int k = (int)((p[0] * step) + (a0 + a1) / 2 + 0.5);
		PolarToXY((r1 - r0) * p[1] / (m_nRadius * 2) + (r0 + r1) / 2, p, (double)k);
		uint8_t *d1 = pic->PixelAddr(g.picX + p[0], g.picY + p[1]);
		if (d2 && d1) CopyPixel(d2, d1);
		if (d2) d2 += g.bpp;
	}
}

// ================================================================ the ring board (TU 109)
RingConfig *Config(int i)   // g_005b2630 -> 0x5b2570 / 0x5b25b0 / 0x5b25f0 (r[1..] written by every board)
{
	static RingConfig cfg[3] = {
		{4, 45, 3, 3.0, {250, 0, 0, 0, 0, 0, 0, 0}},
		{5, 18, 4, 2.0, {250, 0, 0, 0, 0, 0, 0, 0}},
		{6, 30, 5, 1.64, {250, 0, 0, 0, 0, 0, 0, 0}},
	};
	return &cfg[i < 0 || i > 2 ? 0 : i];   // PORT: the original indexed the table with an unchecked file value
}

const RingMove *Moves(int i)   // g_005b263c: the arrow-key moves of each configuration (row -1 = the centre; key 0x100 = Ctrl)
{
	static const RingMove m0[] = {
		{-1, 0, 1, 0, 2}, {-1, 0, 2, 0, 0}, {-1, 0, 4, 0, 3}, {-1, 0, 8, 0, 1}, {0, 0, 1, -1, 0}, {0, 0, 2, 1, 0}, {0, 0, 4, 0, 3},
		{0, 0, 8, 0, 1}, {1, 0, 1, 0, 0}, {1, 0, 4, 1, 3}, {1, 0, 8, 1, 1}, {0, 1, 1, 0, 2}, {0, 1, 2, 0, 0}, {0, 1, 4, -1, 0},
		{0, 1, 8, 1, 1}, {1, 1, 1, 1, 2}, {1, 1, 2, 1, 0}, {1, 1, 4, 0, 1}, {0, 2, 1, 1, 2}, {0, 2, 2, -1, 0}, {0, 2, 4, 0, 3},
		{0, 2, 8, 0, 1}, {1, 2, 2, 0, 2}, {1, 2, 4, 1, 3}, {1, 2, 8, 1, 1}, {0, 3, 1, 0, 2}, {0, 3, 2, 0, 0}, {0, 3, 4, 1, 3},
		{0, 3, 8, -1, 0}, {1, 3, 1, 1, 2}, {1, 3, 2, 1, 0}, {1, 3, 8, 0, 3}, {-1, -1, 0, 0, 0}};
	static const RingMove m1[] = {
		{-1, 0, 1, 0, 3}, {-1, 0, 2, 0, 1}, {-1, 0, 258, 0, 0}, {-1, 0, 4, 0, 4}, {-1, 0, 8, 0, 2}, {0, 0, 1, -1, 0}, {0, 0, 2, 1, 0},
		{0, 0, 4, 0, 4}, {0, 0, 8, 0, 1}, {1, 0, 1, 0, 0}, {1, 0, 2, 2, 0}, {1, 0, 4, 1, 4}, {1, 0, 8, 1, 1}, {2, 0, 1, 1, 0},
		{2, 0, 4, 2, 4}, {2, 0, 8, 2, 1}, {0, 1, 1, -1, 0}, {0, 1, 2, 1, 1}, {0, 1, 4, 0, 0}, {0, 1, 8, 0, 2}, {1, 1, 1, 0, 1},
		{1, 1, 2, 2, 1}, {1, 1, 4, 1, 0}, {1, 1, 8, 1, 2}, {2, 1, 1, 1, 1}, {2, 1, 4, 2, 0}, {2, 1, 8, 2, 2}, {0, 2, 1, 0, 3},
		{0, 2, 2, 0, 1}, {0, 2, 4, -1, 0}, {0, 2, 8, 1, 2}, {1, 2, 1, 1, 3}, {1, 2, 2, 1, 1}, {1, 2, 4, 0, 2}, {1, 2, 8, 2, 2},
		{2, 2, 1, 2, 3}, {2, 2, 2, 2, 1}, {2, 2, 4, 1, 2}, {0, 3, 1, 1, 3}, {0, 3, 2, -1, 0}, {0, 3, 4, 0, 4}, {0, 3, 8, 0, 2},
		{1, 3, 1, 2, 3}, {1, 3, 2, 0, 3}, {1, 3, 4, 1, 4}, {1, 3, 8, 1, 2}, {2, 3, 2, 1, 3}, {2, 3, 4, 2, 4}, {2, 3, 8, 2, 2},
		{0, 4, 1, 0, 3}, {0, 4, 2, 0, 0}, {0, 4, 4, 1, 4}, {0, 4, 8, -1, 0}, {1, 4, 1, 1, 3}, {1, 4, 2, 1, 0}, {1, 4, 4, 2, 4},
		{1, 4, 8, 0, 4}, {2, 4, 1, 2, 3}, {2, 4, 2, 2, 0}, {2, 4, 8, 1, 4}, {-1, -1, 0, 0, 0}};
	static const RingMove m2[] = {
		{-1, 0, 257, 0, 4}, {-1, 0, 1, 0, 3}, {-1, 0, 2, 0, 1}, {-1, 0, 258, 0, 0}, {-1, 0, 4, 0, 5}, {-1, 0, 8, 0, 2},
		{0, 0, 1, -1, 0}, {0, 0, 2, 1, 0}, {0, 0, 4, 0, 5}, {0, 0, 8, 0, 1}, {1, 0, 1, 0, 0}, {1, 0, 2, 2, 0}, {1, 0, 4, 1, 5},
		{1, 0, 8, 1, 1}, {2, 0, 1, 1, 0}, {2, 0, 2, 3, 0}, {2, 0, 4, 2, 5}, {2, 0, 8, 2, 1}, {3, 0, 1, 2, 0}, {3, 0, 4, 3, 5},
		{3, 0, 8, 3, 1}, {0, 1, 1, -1, 0}, {0, 1, 2, 1, 1}, {0, 1, 4, 0, 0}, {0, 1, 8, 0, 2}, {1, 1, 1, 0, 1}, {1, 1, 2, 2, 1},
		{1, 1, 4, 1, 0}, {1, 1, 8, 1, 2}, {2, 1, 1, 1, 1}, {2, 1, 2, 3, 1}, {2, 1, 4, 2, 0}, {2, 1, 8, 2, 2}, {3, 1, 1, 2, 1},
		{3, 1, 4, 3, 0}, {3, 1, 8, 3, 2}, {0, 2, 1, 0, 3}, {0, 2, 2, 0, 1}, {0, 2, 4, -1, 0}, {0, 2, 8, 1, 2}, {1, 2, 1, 1, 3},
		{1, 2, 2, 1, 1}, {1, 2, 4, 0, 2}, {1, 2, 8, 2, 2}, {2, 2, 1, 2, 3}, {2, 2, 2, 2, 1}, {2, 2, 4, 1, 2}, {2, 2, 8, 3, 2},
		{3, 2, 1, 3, 3}, {3, 2, 2, 3, 1}, {3, 2, 4, 2, 2}, {0, 3, 1, 1, 3}, {0, 3, 2, -1, 0}, {0, 3, 4, 0, 4}, {0, 3, 8, 0, 2},
		{1, 3, 1, 2, 3}, {1, 3, 2, 0, 3}, {1, 3, 4, 1, 4}, {1, 3, 8, 1, 2}, {2, 3, 1, 3, 3}, {2, 3, 2, 1, 3}, {2, 3, 4, 2, 4},
		{2, 3, 8, 2, 2}, {3, 3, 2, 2, 3}, {3, 3, 4, 3, 4}, {3, 3, 8, 3, 2}, {0, 4, 1, 1, 4}, {0, 4, 2, -1, 0}, {0, 4, 4, 0, 5},
		{0, 4, 8, 0, 3}, {1, 4, 1, 2, 4}, {1, 4, 2, 0, 4}, {1, 4, 4, 1, 5}, {1, 4, 8, 1, 3}, {2, 4, 1, 3, 4}, {2, 4, 2, 1, 4},
		{2, 4, 4, 2, 5}, {2, 4, 8, 2, 3}, {3, 4, 2, 2, 4}, {3, 4, 4, 3, 5}, {3, 4, 8, 3, 3}, {0, 5, 1, 0, 4}, {0, 5, 2, 0, 0},
		{0, 5, 4, 1, 5}, {0, 5, 8, -1, 0}, {1, 5, 1, 1, 4}, {1, 5, 2, 1, 0}, {1, 5, 4, 2, 5}, {1, 5, 8, 0, 5}, {2, 5, 1, 2, 4},
		{2, 5, 2, 2, 0}, {2, 5, 4, 3, 5}, {2, 5, 8, 1, 5}, {3, 5, 1, 3, 4}, {3, 5, 2, 3, 0}, {3, 5, 8, 2, 5}, {-1, -1, 0, 0, 0}};
	static const RingMove *t[3] = {m0, m1, m2};
	return t[i < 0 || i > 2 ? 0 : i];
}

RingBoard::RingBoard()   // 0x4f0a00 (equivalent row)
{
	RotascopeObject *o = Live();
	m_cfg = Config(o->puz.f130);
	Surface *pic = o->GetSurface(0);
	unsigned w = (unsigned)pic->Width(), h = (unsigned)pic->Height();
	if (w >= h) w = h;
	double r = (double)(int)w * 0.5 - 1.0;   // kept in the FPU (53 bits), never stored as the float the source declares
	if (r < 10.0 || r > (double)m_cfg->r[0]) r = (double)m_cfg->r[0];
	for (int k = m_cfg->nRadii; k != 0; k--) {
		m_cfg->r[k] = (int)(r + 0.5);
		r /= m_cfg->ratio;
	}
	int w2 = 0x168 / m_cfg->nSectors;
	int col = 0;
	for (int a = m_cfg->nStartAngle; a < 0x168; a += w2, col++)
		for (int row = 0; row < m_cfg->nRadii - 1; row++) {
			CRingSection *s = new CRingSection(a, a + w2, m_cfg->r[row + 1], m_cfg->r[row + 2]);
			if (row * 8 + col < 64) m_cells[row * 8 + col] = s;
			else delete s;
			s->SetContent(s, false);
		}
	m_centre = new CCenterSection(m_cfg->r[1]);
	m_centre->SetContent(nullptr, false);
	BuildCircleMask(m_cfg->r[m_cfg->nRadii]);
}

RingBoard::~RingBoard()   // 0x4f0c70
{
	for (auto *c : m_cells) delete c;
	delete m_centre;
}

void RingBoard::SetPictureGeometry(Surface *pic)   // 0x4f0ce0
{
	Raster &g = R();
	g.bpp = (int)((unsigned)pic->Depth() >> 3);
	g.invert = false;
	g.picX = (int)((unsigned)pic->Width() >> 1);
	g.picY = (int)((unsigned)pic->Height() >> 1);
}

void RingBoard::HitTest(int x, int y, int *riOut, int *secOut)   // the polar hit test of 0x4f0d30 / 0x4f0ff0
{
	int rad, ang;
	XYToPolar(x, y, &rad, &ang);
	RingConfig *cfg = m_cfg;
	int sec = 0, ri;
	for (ri = 0; ri < cfg->nRadii; ri++)
		if (rad < cfg->r[1 + ri]) break;
	if (ri != 0) {
		int lo = cfg->nStartAngle, w = 0x168 / cfg->nSectors;
		if (ang < lo) ang += 0x168;
		for (sec = 0; sec < cfg->nSectors; sec++, lo += w)
			if (ang >= lo && ang <= w + lo) break;
	}
	*riOut = ri;
	*secOut = sec;
}

bool RingBoard::OnClick(int *pt)   // 0x4f0d30
{
	if ((m_flags & 4) == 4) return false;
	pt[0] -= RotascopeObject::kCX;
	pt[1] -= RotascopeObject::kCY;
	int ri, sec;
	HitTest(pt[0], pt[1], &ri, &sec);
	if (ri >= m_cfg->nRadii || sec >= m_cfg->nSectors) return false;
	if (m_swapMode) {   // the designer's swap (the properties dialog is never opened in the retail game)
		Surface *dc = Live()->Background();
		CSection *t = ri == 0 ? (CSection *)m_centre : m_cells[sec + (ri - 1) * 8];
		if (m_pending) {
			if (t != m_pending) {
				Live()->CaptureBoard(2);
				SwapPieces(m_pending, t);
				t->Fill(dc);
			}
			CSection *u = m_pending;
			m_pending = nullptr;
			u->Fill(dc);
			return true;
		}
		m_pending = t;
		m_pending->Fill(dc);
		return true;
	}
	if (ri == 0) {
		MoveCentre();
		return true;
	}
	MoveRing(ri - 1, sec);
	return true;
}

bool RingBoard::AutoStep()   // 0x4f0f00
{
	bool r = false;
	if ((m_flags & 4) == 4) return false;
	CSection *sel = nullptr;
	for (int i = 0; !r && i < 8; i++)
		for (int j = 0; !r && j < 8; j++) {
			CRingSection *p = m_cells[i * 8 + j];
			if (p && !p->IsHome()) {
				sel = p;
				if (sel->GetContent()) r = true;
			}
		}
	if (!r && !m_centre->IsHome()) {
		sel = m_centre;
		r = true;
	}
	if (r) {
		Surface *dc = Live()->Background();
		CSection *t = sel->GetContent();
		if (!t) return r;
		SwapPieces(sel, t);
		sel->Fill(dc);
		t->Fill(dc);
		m_centre->Fill(dc);
	}
	return r;
}

int RingBoard::SendHome(int *pt)   // 0x4f0ff0
{
	if ((m_flags & 4) == 4) return -1;
	pt[0] -= RotascopeObject::kCX;
	pt[1] -= RotascopeObject::kCY;
	int ri, sec;
	HitTest(pt[0], pt[1], &ri, &sec);
	if (ri >= m_cfg->nRadii || sec >= m_cfg->nSectors) return -2;
	CSection *a = ri == 0 ? (CSection *)m_centre : m_cells[sec + (ri - 1) * 8];
	CSection *b = a->GetContent();
	if (b && a != b) {
		SwapPieces(a, b);
		Surface *dc = Live()->Background();
		a->Fill(dc);
		b->Fill(dc);
		m_centre->Fill(dc);
		return 1;
	}
	return b ? -3 : -2;
}

bool RingBoard::OnKey(int vk)   // 0x4f1140
{
	if ((m_flags & 4) == 4) return false;
	const RingMove *p = Moves(Live()->puz.f130);
	short row = (short)m_selRow;
	short col = row == -1 ? 0 : (short)m_selCol;
	short key;
	switch (vk) {
	case VK_UP: key = 1; break;
	case VK_DOWN: key = 2; break;
	case VK_LEFT: key = 4; break;
	case VK_RIGHT: key = 8; break;
	default: return false;
	}
	if (GetKeyState(VK_CONTROL) < 0) key |= 0x100;
	while (p->col != -1 && (row != p->row || col != p->col || key != p->key)) p++;
	if (p->col == -1) return false;
	CSection *a = m_selRow == -1 ? (CSection *)m_centre : (m_selRow >= 0 && m_selRow < 8 && m_selCol >= 0 && m_selCol < 8 ? m_cells[m_selRow * 8 + m_selCol] : nullptr);
	CSection *b = p->row2 == -1 ? (CSection *)m_centre : m_cells[p->row2 * 8 + p->col2];
	if (!a || !b || a == b) return false;
	RotascopeObject *o = Live();
	if (p->row < p->row2) o->PlaySoundId(0x106a);
	else if (p->row > p->row2) o->PlaySoundId(0x106b);
	else o->PlaySoundId(0x106c);
	if ((m_flags & 2) == 2) {
		StartMoveAnimation(b, a);
		m_selRow = p->row2;
		m_selCol = p->col2;
		return true;
	}
	SwapPieces(a, b);
	Surface *dc = o->Background();
	a->Fill(dc);
	b->Fill(dc);
	return true;
}

void RingBoard::Tick()   // 0x4f1310
{
	RotascopeObject *g = Live();
	if ((g->m_flags & 0x1000) == 0x1000 && !(g->m_flags & 0x2000)) {
		if (--m_flashTick > 0) return;
		m_flashTick = 6;
		if (--m_flashCount <= 0) g->m_flags |= 0x2000;
		g->RedrawBoard();
		return;
	}
	if ((m_flags & 4) != 4) return;
	Surface *dc = g->Background();
	if (--m_frames == 0) {
		if (m_to) m_to->SetContent(m_moving.GetContent(), false);
		else m_centre->SetContent(m_moving.GetContent(), false);
		if (m_from) m_from->Fill(dc); else m_centre->Fill(dc);
		if (m_to) m_to->Fill(dc); else m_centre->Fill(dc);
		if (m_selRow == 0) {
			UpdateSelection();
			m_centre->Fill(dc);
		}
		g->panel->Invalidate(nullptr);
		m_from = nullptr;
		m_to = nullptr;
		m_moving.SetContent(nullptr, false);
		m_flags &= ~4u;
		g->AdvanceTutorial(0);
		if (!IsSolved()) return;
		g->m_flags |= 0x1100;
		m_flags &= ~1u;
		g->PaintPicture(true);
		return;
	}
	int a0, a1, r0, r1;
	m_moving.GetBounds(&a0, &a1, &r0, &r1);
	a0 += m_dA;
	a1 += m_dA;
	r0 += m_dR0;
	r1 += m_dR1;
	m_moving.SetBounds(a0, a1, r0, r1);
	if (m_from && m_to) {
		m_from->Fill(dc);
		if (m_selRow == 0) {
			m_centre->SetAngle(m_centre->m_nAngle - m_dA);
			m_centre->Fill(dc);
		}
		m_moving.Fill(dc);
	} else {
		int n;
		if (!m_from) {
			CCenterSection m1(m_cfg->r[1]);
			m1.SetContent(nullptr, false);
			m1.Fill(dc);
			n = m_cfg->r[1] * m_frames / 3;
		} else {
			m_from->Fill(dc);
			n = m_cfg->r[1] - m_cfg->r[1] * m_frames / 3 + 1;
		}
		bool was = (m_flags & 1) == 1;
		m_flags &= ~1u;
		CCenterSection m2(n);
		m2.SetContent(m_moving.GetContent(), false);
		m2.Fill(dc);
		m_moving.Fill(dc);
		if (was) m_flags |= 1;
		else m_flags &= ~1u;
	}
	g->panel->Invalidate(nullptr);
}

void RingBoard::DrawCentreFlash(bool invert)   // 0x4f1680
{
	CCenterSection m(m_cfg->r[m_cfg->nRadii]);
	m.SetAngle(0);
	m.DrawDisc(Live()->Background(), invert);
}

void RingBoard::DrawAll()   // 0x4f16d0
{
	RotascopeObject *g = Live();
	if (!g->puz.hasBlob) return;   // `puz.f12c != 0`: a picture blob was read
	if ((g->m_flags & 0x1000) == 0x1000) {
		DrawCentreFlash((m_flashCount & 1) != 0);
		return;
	}
	Surface *dc = g->Background();
	for (CRingSection *p : m_cells)
		if (p) p->Fill(dc);
	if ((m_flags & 4) == 4) m_moving.Fill(dc);
	m_centre->Fill(dc);
}

bool RingBoard::IsSolved()   // 0x4f1780
{
	RotascopeObject *o = Live();
	if (o->puz.f138 != 0) {
		for (CRingSection *p : m_cells)
			if (p && !p->IsHome()) return false;
		m_angle = 0;
	} else {
		int n;
		for (n = 0; n < m_cfg->nSectors; n++)
			if (m_cells[n]->GetContent() == m_cells[0]) break;
		if (n >= m_cfg->nSectors) return false;
		for (int row = 0; row < m_cfg->nRadii - 1; row++)
			for (int j = 0; j < m_cfg->nSectors; j++) {
				int k = j - n;
				if (k < 0) k += m_cfg->nSectors;
				if (m_cells[row * 8 + j]->GetContent() != m_cells[row * 8 + k]) return false;
			}
		m_angle = (0x168 / m_cfg->nSectors) * n;
	}
	o->m_host->SetMode(0);
	return true;
}

void RingBoard::FindSection(CSection *o, uint8_t *r, uint8_t *c)   // 0x4f1db0 (quirk kept: r / c untouched when not found)
{
	if (!o) {
		*c = 0xff;
		*r = 0xff;
		return;
	}
	for (int i = 0; i < 8; i++)
		for (int j = 0; j < 8; j++)
			if (m_cells[i * 8 + j] == o) {
				*r = (uint8_t)i;
				*c = (uint8_t)j;
				return;
			}
}

void RingBoard::GetState(GridState *s)   // 0x4f18d0
{
	for (int r = 0; r < 8; r++)
		for (int j = 0; j < 8; j++) {
			if (m_cells[r * 8 + j]) FindSection(m_cells[r * 8 + j]->GetContent(), &s->cell[r * 8 + j].a, &s->cell[r * 8 + j].b);
			else s->cell[r * 8 + j] = GridState::Cell();
		}
	FindSection(m_centre->GetContent(), &s->r, &s->c);
	s->a = m_selRow;
	s->b = m_selCol;
}

void RingBoard::SetState(const GridState *s)   // 0x4f1980
{
	for (int r = 0; r < 8; r++)
		for (int j = 0; j < 8; j++) {
			CRingSection *o = m_cells[r * 8 + j];
			if (!o) continue;
			const GridState::Cell &c = s->cell[r * 8 + j];
			// PORT: a cell naming a slot outside the 8 x 8 grid read past it in the original
			if (c.a == 0xff) o->SetContent(nullptr, false);
			else o->SetContent(c.a < 8 && c.b < 8 ? m_cells[c.b + c.a * 8] : nullptr, false);
		}
	if (s->r == 0xff) m_centre->SetContent(nullptr, false);
	else m_centre->SetContent(s->r < 8 && s->c < 8 ? m_cells[s->c + s->r * 8] : nullptr, false);
	m_selRow = s->a;
	m_selCol = s->b;
	UpdateSelection();
}

void RingBoard::ResetToSolved()   // 0x4f1a60
{
	for (CRingSection *p : m_cells)
		if (p) p->SetContent(p, false);
	m_centre->SetContent(nullptr, false);
	m_selRow = -1;
	m_selCol = 0;
}

void RingBoard::MoveCentre()   // 0x4f1ac0
{
	RotascopeObject *o = Live();
	if (m_selRow == 0) {
		o->PlaySoundId(0x106b);
		o->CaptureBoard(2);
		if ((m_flags & 2) == 2) {
			StartMoveAnimation(m_centre, m_cells[m_selCol + m_selRow * 8]);
		} else {
			m_cells[m_selCol + m_selRow * 8]->SetContent(m_centre->GetContent(), true);
			m_centre->SetContent(nullptr, true);
		}
		m_selRow = -1;
		m_selCol = 0;
		return;
	}
	o->PlaySoundId(0x1069);
}

void RingBoard::MoveRing(int a, int b)   // 0x4f1b80
{
	RotascopeObject *o = Live();
	if (a == 0 && m_selRow == -1) {
		o->PlaySoundId(0x106a);
		o->CaptureBoard(2);
		CRingSection *c = m_cells[b];
		if ((m_flags & 2) == 2) {
			StartMoveAnimation(c, m_centre);
		} else {
			UpdateCentreAngle(0, b);
			m_centre->SetContent(c->GetContent(), true);
			c->SetContent(nullptr, true);
		}
		m_selRow = 0;
		m_selCol = b;
		return;
	}
	int msg = 0x106c;
	if (m_selRow == a + 1 && m_selCol == b) msg = 0x106b;
	else if (m_selRow == a - 1 && m_selCol == b) msg = 0x106a;
	else if (m_selRow == a && m_selCol == (b + 1) % m_cfg->nSectors) {
	} else if (m_selRow == a && m_selCol == PrevSector(b)) {
	} else {
		o->PlaySoundId(0x1069);
		return;
	}
	o->PlaySoundId(msg);
	o->CaptureBoard(2);
	CRingSection *nw = m_cells[b + a * 8];
	CRingSection *old = m_cells[m_selCol + m_selRow * 8];
	if ((m_flags & 2) == 2) {
		StartMoveAnimation(nw, old);
	} else {
		old->SetContent(nw->GetContent(), true);
		nw->SetContent(nullptr, true);
		if (a == 0) {
			UpdateCentreAngle(0, b);
			m_centre->Fill(o->Background());
		}
	}
	m_selRow = a;
	m_selCol = b;
}

void RingBoard::UpdateCentreAngle(int a, int b)   // 0x4f1d70
{
	if (a == 0) {
		m_cells[b]->GetStart(&a, &b);
		m_centre->SetAngle(a);
	}
}

void RingBoard::SwapPieces(CSection *a, CSection *b)   // 0x4f1e10
{
	CSection *x = a->GetContent(), *y = b->GetContent();
	a->SetContent(y, false);
	b->SetContent(x, false);
	UpdateSelection();
}

void RingBoard::UpdateSelection()   // 0x4f1e50
{
	if (m_centre->GetContent() == nullptr) {
		m_selRow = -1;
		m_selCol = 0;
		return;
	}
	for (int i = 0; i < 8; i++)
		for (int j = 0; j < 8; j++)
			if (m_cells[i * 8 + j] && m_cells[i * 8 + j]->GetContent() == nullptr) {
				m_selRow = i;
				m_selCol = j;
				UpdateCentreAngle(i, j);
				return;
			}
}

void RingBoard::StartMoveAnimation(CSection *a, CSection *b)   // 0x4f1ed0
{
	int t;
	m_moving.SetContent(a->GetContent(), false);
	a->SetContent(nullptr, false);
	if (a == m_centre) {
		m_from = nullptr;
		m_to = static_cast<CRingSection *>(b);
		m_centre->SetContent(nullptr, false);
		int l, x, y, bt;
		m_to->GetBounds(&l, &x, &y, &bt);
		m_moving.SetBounds(l, x, 1, y);
		m_dA = 0;
		m_dR0 = (y - 1) / 3;
		t = (bt - y) / 3;
	} else if (b == m_centre) {
		m_from = static_cast<CRingSection *>(a);
		m_to = nullptr;
		m_centre->SetContent(nullptr, false);
		int l, bt, y, z;
		m_from->GetBounds(&l, &bt, &y, &z);
		m_moving.SetBounds(l, bt, y, z);
		m_dR0 = (1 - y) / 3;
		t = (y - z) / 3;
		m_dA = 0;
	} else {
		m_to = static_cast<CRingSection *>(b);
		m_from = static_cast<CRingSection *>(a);
		int x, bt, y, l;
		m_from->GetBounds(&x, &bt, &y, &l);
		m_moving.SetBounds(x, bt, y, l);
		CRingSection *p = m_to;
		m_dA = p->m_nA0 - x;
		if (std::abs(m_dA) > 0xb4) {
			m_dA = 0x168 - m_dA;
			while (m_dA > 0xb4) m_dA -= 0x168;
			m_dA = -m_dA;
		}
		m_dA = m_dA / 3;
		m_dR0 = (p->m_nR0 - y) / 3;
		t = (p->m_nR1 - l) / 3;
	}
	m_dR1 = t;
	m_frames = 3;
	m_flags |= 4;
}

} // namespace rota
} // namespace pb
