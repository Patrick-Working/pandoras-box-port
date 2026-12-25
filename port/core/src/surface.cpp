// surface.cpp -- Surface lifetime, colour table, pixel access, fills, masks and depth conversions
// (src_tu/tu046_dibsurface.cpp TU 46 and src_tu/tu047_dibblit.cpp TU 47; SB 2-4).
#include "pb/surface.h"
#include "pb/surface_gdi.h"
#include "pb/text_notes.h"

#include <cstdlib>
#include <cstring>
#include <stack>
#include <stdexcept>
#include <utility>

namespace pb {

// ------------------------------------------------------------------ lifetime

Surface::Surface() : m_d(std::make_shared<SurfaceData>())   // 0x47db90 (Init 0x484750: every field zero)
{
}

Surface::Surface(int w, int h, int depth) : m_d(std::make_shared<SurfaceData>())   // 0x47dd20
{
	if (!Create(w, h, depth))
		throw std::runtime_error("unable to create a blank CDIBSurface");
}

bool Surface::Create(int w, int h, int bpp)   // 0x47df70
{
	SurfaceData &d = *m_d;
	if (d.store.empty() || w != d.width || h != d.height || bpp != d.depth) {
		if (!d.store.empty())
			Destroy();
		if (w != 0 && h != 0 && bpp != 0) {
			// PORT: a negative size failed in the original only through operator new; refused here
			if (w < 0 || h < 0)
				return false;
			d.width = w;
			d.height = h;
			d.depth = bpp;
			switch (bpp) {
			case 24: d.pitch = w * 3; break;
			case 16: d.pitch = w << 1; break;
			case 8: d.pitch = w; break;
			case 4: d.pitch = (int)((unsigned)(w + 1) >> 1); break;
			case 1: d.pitch = (int)((unsigned)(w + 7) >> 3); break;
			default:
				// "Unsupported Bitdepth for DibSections" (log stream 0x5d4ea0); width, height, depth stay set
				return false;
			}
			d.pitch = (-(d.pitch & 3) & 3) + d.pitch;
			d.store.assign((size_t)std::abs(d.pitch) * (size_t)h, 0);
			d.SetRow0();
			d.dib = false;
			// the DIB colour table GetHBitmap 0x481e90 creates (MakeBitmapInfo 0x482080): black / white for 1 bit, else zero
			d.colors.fill(0);
			if (bpp == 1) d.colors[1] = 0xffffff;
			if (!ProbePalette()) {
				Destroy();
				return false;
			}
		}
	} else {
		// same size and depth: cleared to black through GDI (FillRect with BLACK_BRUSH); the mask and table survive
		gdi::FillRect(*this, Rect{0, 0, d.width, d.height}, 0);
	}
	return true;
}

void Surface::Destroy()   // 0x47e1e0
{
	SurfaceData &d = *m_d;
	d.notes.reset();
	if (!d.store.empty()) {
		std::vector<uint8_t>().swap(d.store);
		d.pitch = d.depth = d.height = d.width = 0;
		d.row0 = nullptr;
		d.dib = false;
		d.hasPalette = false;
		d.colors.fill(0);
		d.hasMask = false;
		d.mask.reset();
	}
}

bool Surface::CopyMaskFrom(const Surface &from)
{
	if (!CreateMaskSurface())
		return false;
	gdi::BitBlt(*Mask(), 0, 0, from.Width(), from.Height(), from.Mask(), 0, 0, kRopSrcCopy);
	return true;
}

bool Surface::MakeUnique()   // 0x47d8d0
{
	if (m_d.use_count() >= 2) {
		std::shared_ptr<SurfaceData> old = m_d;
		m_d = std::make_shared<SurfaceData>();
		if (!Create(old->width, old->height, old->depth))
			return false;
		if ((unsigned)old->depth <= 8) {
			// ORIGINAL BUG kept (checked in tests/m2_emu.py): GetDC() here is the NEW surface's, so the colour table read
			// back and set again is the new, all-black one: the copy loses the colours of a 4 / 8-bit surface.
			// ORIGINAL QUIRK kept: a 1-bit surface has no palette object, so SetPaletteEntries fails and so does MakeUnique.
			std::array<uint32_t, 256> fresh = m_d->colors;
			if (!SetPaletteEntries(0, 1u << old->depth, fresh.data()))
				return false;
		}
		SurfaceData &nd = *m_d;
		if (nd.pitch == old->pitch) {
			std::memcpy(nd.store.data(), old->store.data(), (size_t)std::abs(nd.pitch) * nd.height);
		} else {
			uint8_t *dst = nd.row0;
			const uint8_t *src = old->row0;
			for (int row = 0; row < nd.height; row++) {
				std::memcpy(dst, src, (size_t)nd.pitch);   // the new pitch (positive after Create)
				dst += nd.pitch;
				src += old->pitch;
			}
		}
		if (old->mask) {
			if (!CreateMaskSurface())
				return false;
			gdi::BitBlt(*Mask(), 0, 0, nd.width, nd.height, old->mask.get(), 0, 0, kRopSrcCopy);
		}
		m_d->hasMask = old->hasMask;
		if (old->notes) m_d->notes = std::make_shared<TextNotes>(*old->notes);
	}
	return true;
}

bool Surface::Attach(DibImage &&dib)   // 0x484bf0
{
	Destroy();
	if (dib.width <= 0 || dib.height == 0 || dib.bpp <= 0)
		return false;
	SurfaceData &d = *m_d;
	int rowBytes = ((dib.width * dib.bpp + 31) / 32) * 4;   // bmWidthBytes of a DIB section
	if ((size_t)rowBytes * (size_t)std::abs(dib.height) > dib.bits.size())
		return false;
	d.width = dib.width;
	d.height = dib.height < 0 ? -dib.height : dib.height;
	d.depth = dib.bpp;
	// PORT: the Windows NT rule (rounded to 4); on Windows 9x (platform id 1) a 24-bit pitch stayed unrounded
	d.pitch = (-(rowBytes & 3) & 3) + rowBytes;
	if (dib.height > 0)
		d.pitch = -d.pitch;
	d.store = std::move(dib.bits);
	d.SetRow0();
	d.dib = true;
	d.colors.fill(0);
	for (size_t i = 0; i < dib.colors.size() && i < 256; i++)
		d.colors[i] = dib.colors[i] & 0xffffff;
	if ((unsigned)d.depth <= 8)
		return ProbePalette();
	return true;
}

bool Surface::AdoptBlock(int w, int h, int depth, int pitch, std::vector<uint8_t> &&block)
{
	SurfaceData &d = *m_d;
	d.width = w;
	d.height = h;
	d.depth = depth;
	d.pitch = pitch;
	d.store = std::move(block);
	d.SetRow0();
	d.dib = false;
	// the colour table GDI gives the block later (MakeBitmapInfo 0x482080): black / white for 1 bit, else zero
	d.colors.fill(0);
	if (depth == 1) d.colors[1] = 0xffffff;
	return true;
}

// ------------------------------------------------------------------ colour table

bool Surface::ProbePalette()   // 0x47e620
{
	SurfaceData &d = *m_d;
	if ((unsigned)d.depth > 8)
		return true;
	if (d.depth == 1)
		return true;
	// a new owned palette object filled from the DIB colour table (GetDIBColorTable always returned the full table)
	d.hasPalette = true;
	return true;
}

bool Surface::SetPaletteEntries(unsigned first, unsigned count, const uint32_t *rgbq)   // 0x484b80
{
	SurfaceData &d = *m_d;
	if (!rgbq) return false;
	if (!d.hasPalette) return false;
	if (count == 0) return false;   // SetColorTable 0x47e530
	// the palette object takes the entries (peFlags 4), then SetColorTable writes them into the DIB colour table.
	// PORT: SetColorTable 0x47e530 indexes its scratch copy wrongly when first != 0; every caller passes 0.
	for (unsigned i = 0; i < count && first + i < 256; i++)
		d.colors[first + i] = rgbq[i] & 0xffffff;
	return true;
}

bool Surface::SetGrayPalette()   // 0x47e480 (CGfxHPalette::ApplyGrayRamp, CGfxPalette::MakeGrayRamp)
{
	SurfaceData &d = *m_d;
	if (!d.hasPalette) return false;
	unsigned n = 1u << d.depth;
	double step = (double)(256 / n);
	double v = 0.0;
	for (unsigned i = 0; i < n; i++) {
		uint32_t c = (uint8_t)(int)v;
		d.colors[i] = c | c << 8 | c << 16;
		v += step;
	}
	return true;
}

bool Surface::SetColorRamps()   // CGfxHPalette::ApplyColorRamps (CGfxPalette::MakeColorRamps), used by SetBitDepth 0x481b30
{
	SurfaceData &d = *m_d;
	if (!d.hasPalette) return false;
	unsigned n = 1u << d.depth;
	if (n < 0x100) return false;
	unsigned q = n / 7;
	double dq = (double)q;
	double step = 256.0 / dq;
	unsigned idx = 0;
	for (unsigned k = 1; k <= 7; k++) {
		double v = 0.0, bm = 0.0, gm = 0.0, rm = 0.0;
		if (k & 1) rm = 1.0;
		if (k & 2) gm = 1.0;
		if (k & 4) bm = 1.0;
		for (unsigned j = 0; j < dq; j++) {
			uint32_t r = (uint8_t)(int)(rm * v), g = (uint8_t)(int)(gm * v), b = (uint8_t)(int)(bm * v);
			d.colors[idx++] = b | g << 8 | r << 16;
			v += step;
		}
	}
	return true;
}

// ------------------------------------------------------------------ pixel access

uint8_t *Surface::PixelAddr(int x, int y)   // 0x47dca0
{
	SurfaceData &d = *m_d;
	if (x >= 0 && (unsigned)d.width > (unsigned)x && y >= 0 && (unsigned)d.height > (unsigned)y && !d.store.empty()) {
		int64_t bytes = (unsigned)d.depth >> 3;   // ORIGINAL BUG kept: 0 bytes per pixel for 1 / 4 bit
		return d.row0 + (int64_t)d.pitch * y + bytes * x;
	}
	return nullptr;
}

uint32_t Surface::RawPixel(uint32_t x, int y) const   // the inline pixel read of the sources (CDIBG::GetPixel, BL.h)
{
	const uint8_t *p = Lock();
	uint32_t off = x;
	switch (Depth()) {
	case 1: off = x >> 3; break;
	case 4: off = x >> 1; break;
	case 16: off = x << 1; break;
	case 24: off = x * 3; break;
	}
	p += (int64_t)Pitch() * y + off;
	switch (Depth()) {
	case 1: return (*p >> (~x & 7)) & 1;
	case 4: return (x & 1) ? *p & 0xf : *p >> 4;
	case 8: return *p;
	case 16: return (p[1] << 8) + p[0];
	case 24: return (((p[0] << 8) + p[1]) << 8) + p[2];
	}
	return 0;
}

ColorRef Surface::GetPixel(uint32_t x, int y) const   // 0x47f7f0
{
	uint32_t v = RawPixel(x, y);
	switch (Depth()) {
	case 1:
	case 4:
	case 8: {
		uint32_t q = m_d->colors[v];   // GetDIBColorTable(v, 1)
		return Rgb((q >> 16) & 0xff, (q >> 8) & 0xff, q & 0xff);
	}
	case 16:
		return (((v & 0x1f) << 11) + ((v >> 2) & 0xf8)) * 256 + ((v >> 7) & 0xf8);
	case 24:
		return v;
	}
	return 0;
}

void Surface::SetPixel(uint32_t x, int y, ColorRef c)   // 0x47fa10
{
	uint8_t *p = Lock();
	uint32_t off = x;
	switch (Depth()) {
	case 1: off = x >> 3; break;
	case 4: off = x >> 1; break;
	case 16: off = x * 2; break;
	case 24: off = x * 3; break;
	}
	p += (int64_t)Pitch() * y + off;
	switch (Depth()) {
	case 1:
	case 4:
	case 8: {
		// the first colour-table entry with that colour.
		// ORIGINAL QUIRK kept (byte-matched source): the COLORREF's blue byte is compared with the entry's red and its
		// red byte with the entry's blue (no effect on grey or black / white tables).
		int dep = Depth();
		uint8_t cb = (uint8_t)(c >> 16), cg = (uint8_t)(c >> 8), cr = (uint8_t)c;
		int n = 1 << dep;
		int i = 0;
		for (; i < n; i++) {
			uint32_t q = m_d->colors[i];
			if (cb == ((q >> 16) & 0xff) && cg == ((q >> 8) & 0xff) && cr == (q & 0xff))
				break;
		}
		if (i != n) {
			switch (dep) {
			case 8: *p = (uint8_t)i; break;
			case 4:
				if (x & 1) *p = (uint8_t)(((*p ^ (uint8_t)i) & 0xf) ^ *p);
				else *p = (uint8_t)(((i & 0xf) << 4) + (*p & 0xf));
				break;
			case 1:
				if (i != 0) *p |= (uint8_t)(1 << (~x & 7));
				else *p &= (uint8_t)~(1 << (~x & 7));
				break;
			}
		}
		break;
	}
	case 16: {
		uint32_t v = ((((c >> 3) & 0x1f) * 0x20 + ((c >> 11) & 0x1f)) * 0x20 + ((c >> 19) & 0x1f));
		p[0] = (uint8_t)v;
		p[1] = (uint8_t)(v >> 8);
		break;
	}
	case 24:
		p[0] = (uint8_t)(c >> 16);
		p[1] = (uint8_t)(c >> 8);
		p[2] = (uint8_t)c;
		break;
	}
}

// ------------------------------------------------------------------ fills

void Surface::Clear(ColorRef c)   // 0x47fcb0
{
	Rect r{0, 0, m_d->width, m_d->height};
	FillRect(&r, c);
}

bool Surface::FillRect(const Rect *r, ColorRef c)   // 0x47e390
{
	if (!r) return false;
	return gdi::FillRect(*this, *r, c);
}

bool Surface::HatchFill(const Rect *r, int style, ColorRef c)   // 0x47e3f0
{
	if (!r) return false;
	// ORIGINAL BUG kept (PORT_REQUIREMENTS 7 #50): right / bottom are passed to PatBlt as width / height.
	// The brush pattern is ANDed onto the surface (rop 0xA000C9); the hatch background is the DC's white.
	return gdi::PatBltHatch(*this, r->left, r->top, r->right, r->bottom, style, c, Rgb(255, 255, 255), kRopPatAnd);
}

static inline uint8_t Lighten1(uint8_t b) { int v = b, s = v + 0x3c; if (s >= v) v = s > 0xff ? 0xff : s; return (uint8_t)v; }
static inline uint8_t Darken1(uint8_t b) { int v = b, s = v - 0x3c; if (s < 0) v = 0; else if (s <= v) v = s; return (uint8_t)v; }
static inline ColorRef Lighten(ColorRef c) { return Lighten1((uint8_t)c) | Lighten1((uint8_t)(c >> 8)) << 8 | Lighten1((uint8_t)(c >> 16)) << 16 | (c & 0xff000000u); }
static inline ColorRef Darken(ColorRef c) { return Darken1((uint8_t)c) | Darken1((uint8_t)(c >> 8)) << 8 | Darken1((uint8_t)(c >> 16)) << 16 | (c & 0xff000000u); }

bool Surface::Bevel(const Rect *rc, bool raised)   // 0x4847a0
{
	Rect r = *rc;
	r.right--;
	r.bottom--;
	for (int x = r.left + 1; x < r.right; x++) {
		ColorRef c = GetPixel((uint32_t)x, r.top);
		SetPixel((uint32_t)x, r.top, raised ? Lighten(c) : Darken(c));
		c = GetPixel((uint32_t)x, r.bottom);
		SetPixel((uint32_t)x, r.bottom, raised ? Darken(c) : Lighten(c));
	}
	for (int y = r.top; y < r.bottom; y++) {
		ColorRef c = GetPixel((uint32_t)r.left, y);
		SetPixel((uint32_t)r.left, y, raised ? Lighten(c) : Darken(c));
		c = GetPixel((uint32_t)r.right, y);
		SetPixel((uint32_t)r.right, y, raised ? Darken(c) : Lighten(c));
	}
	return true;
}

struct FillPt { int x, y; };

int Surface::FloodFill(int x0, int y0, ColorRef c)   // 0x481280
{
	if (Depth() == 24)
		return FloodFill24((uint32_t)x0, y0, c);
	ColorRef want = c;
	if (Depth() == 16) want &= 0xf8f8f8;
	ColorRef old = GetPixel((uint32_t)x0, y0);
	if (old == want) return 0;
	std::stack<FillPt> q;
	int n = 0;
	q.push({x0, y0});
	while (!q.empty()) {
		FillPt p = q.top();
		q.pop();
		if (GetPixel((uint32_t)p.x, p.y) == old) {
			SetPixel((uint32_t)p.x, p.y, c);
			// PORT: when the colour cannot be written (a palette surface without that colour) the original looped for
			// ever; stop instead
			if (GetPixel((uint32_t)p.x, p.y) == old) return n;
			n++;
			if (p.y != 0) q.push({p.x, p.y - 1});
			if (p.y != Height() - 1) q.push({p.x, p.y + 1});
			if (p.x != 0) q.push({p.x - 1, p.y});
			if (p.x != Width() - 1) q.push({p.x + 1, p.y});
		}
	}
	return n;
}

struct Fill24Cell { uint8_t *p; uint32_t x; int y; };

int Surface::FloodFill24(uint32_t x0, int y0, uint32_t colour)   // 0x485580
{
	uint32_t old = GetPixel(x0, y0);
	if (old == colour)
		return 0;
	uint8_t *bits = Lock();
	uint32_t off = x0;
	switch (Depth()) {
	case 1: off >>= 3; break;
	case 4: off >>= 1; break;
	case 16: off <<= 1; break;
	case 24: off *= 3; break;
	}
	int pitch = Pitch();
	std::stack<Fill24Cell> st;
	int n = 0;
	st.push({bits + (int64_t)pitch * y0 + off, x0, y0});
	while (!st.empty()) {
		Fill24Cell cur = st.top();
		st.pop();
		if ((uint32_t)((((cur.p[0] << 8) + cur.p[1]) << 8) + cur.p[2]) == old) {
			cur.p[0] = (uint8_t)(colour >> 16);
			cur.p[1] = (uint8_t)(colour >> 8);
			cur.p[2] = (uint8_t)colour;
			n++;
			if (cur.y != 0) st.push({cur.p - pitch, cur.x, cur.y - 1});
			if (cur.y != Height() - 1) st.push({cur.p + pitch, cur.x, cur.y + 1});
			if (cur.x != 0) st.push({cur.p - 3, cur.x - 1, cur.y});
			if (cur.x != (uint32_t)(Width() - 1)) st.push({cur.p + 3, cur.x + 1, cur.y});
		}
	}
	return n;
}

// ------------------------------------------------------------------ masks

bool Surface::CreateMaskSurface()   // 0x480850
{
	SurfaceData &d = *m_d;
	d.mask.reset(new Surface());
	if (!d.mask->Create(d.width, d.height, 1)) {
		d.mask.reset();
		return false;
	}
	d.hasMask = true;
	return true;
}

bool Surface::BuildMask(ColorRef key)   // 0x480670
{
	if (!CreateMaskSurface())
		return false;
	SurfaceData &d = *m_d;
	switch (d.depth) {
	case 1: d.hasMask = Mask1(key); break;
	case 4: d.hasMask = Mask4(key); break;
	case 8: d.hasMask = Mask8(key); break;
	case 16: d.hasMask = Mask16(key); break;
	case 24: d.hasMask = Mask24(key); break;
	// other depths: the empty mask stays (hasMask true), as in the original
	}
	if (!d.hasMask)
		d.mask.reset();
	return d.hasMask;
}

bool Surface::LoadMask(const std::string &name, Directory *dir, int a, int b)   // 0x480b50
{
	SurfaceData &d = *m_d;
	d.mask.reset(new Surface());
	if (!d.mask->Load(name, dir, a, b, 1)) {
		d.mask.reset();
		d.hasMask = false;
		return false;
	}
	d.hasMask = true;
	return true;
}

bool Surface::LoadMaskFile(const std::string &name, const std::string &dir, int a, int b)   // 0x480e50
{
	SurfaceData &d = *m_d;
	d.mask.reset(new Surface());
	if (!d.mask->LoadFile(name, dir, a, b)) {
		d.mask.reset();
		d.hasMask = false;
		return false;
	}
	d.hasMask = true;
	return true;
}

bool Surface::DropMask()   // 0x481150
{
	m_d->mask.reset();
	m_d->hasMask = false;
	return true;
}

// the index of the key colour in the colour table (exact RGB match), -1 when absent
static int FindTableColor(const SurfaceData &d, unsigned n, ColorRef color)
{
	for (unsigned i = 0; i < n; i++) {
		uint32_t q = d.colors[i];
		if (RedOf(color) == ((q >> 16) & 0xff) && GreenOf(color) == ((q >> 8) & 0xff) && BlueOf(color) == (q & 0xff))
			return (int)i;
	}
	return -1;
}

// The common walk of the mask builders: for every pixel equal to the key, set its mask bit and clear the pixel.
// `match(srow, x)` tests a pixel, `clear(srow, x)` zeroes it. The mask row's first byte and every byte entered are
// zeroed first (as the originals do).
template <class Match, class ClearPx>
static void MaskWalk(Surface &s, Match match, ClearPx clear)
{
	Surface *mask = s.Mask();
	uint8_t *mrow = mask->Lock();
	int mpitch = mask->Pitch();
	uint8_t *srow = s.Lock();
	int spitch = s.Pitch();
	for (int y = 0; y < s.Height(); y++) {
		*mrow = 0;
		uint8_t *pm = mrow;
		int bit = 7;
		for (int x = 0; x < s.Width(); x++) {
			if (bit < 0) {
				pm++;
				bit = 7;
				*pm = 0;
			}
			if (match(srow, x)) {
				*pm = (uint8_t)(*pm + (1 << bit));
				clear(srow, x);
			}
			bit--;
		}
		mrow += mpitch;
		srow += spitch;
	}
}

bool Surface::Mask1(ColorRef color)   // 0x484d40
{
	if (!Mask()) return false;
	int key = FindTableColor(*m_d, 2, color);
	if (key < 0) return false;
	MaskWalk(*this,
		[key](uint8_t *r, int x) { return ((r[x >> 3] >> (7 - (x & 7))) & 1) == key; },
		[](uint8_t *r, int x) { r[x >> 3] &= (uint8_t)~(1 << (7 - (x & 7))); });
	return true;
}

bool Surface::Mask4(ColorRef color)   // 0x484f20
{
	if (!Mask()) return false;
	int key = FindTableColor(*m_d, 16, color);
	if (key < 0) return false;
	MaskWalk(*this,
		[key](uint8_t *r, int x) { return (int)((x & 1) ? r[x >> 1] & 0xf : r[x >> 1] >> 4) == key; },
		[](uint8_t *r, int x) { r[x >> 1] = (uint8_t)((x & 1) ? r[x >> 1] & 0xf0 : r[x >> 1] & 0x0f); });
	return true;
}

bool Surface::Mask8(ColorRef color)   // 0x485120
{
	if (!Mask()) return false;
	int key = FindTableColor(*m_d, 256, color);
	if (key < 0) return false;
	MaskWalk(*this,
		[key](uint8_t *r, int x) { return r[x] == key; },
		[](uint8_t *r, int x) { r[x] = 0; });
	return true;
}

bool Surface::Mask16(ColorRef color)   // 0x4852e0
{
	if (!Mask()) return false;
	uint32_t key = ((((color >> 3) & 0x1f) * 0x20 + ((color >> 11) & 0x1f)) * 0x20 + ((color >> 19) & 0x1f));
	MaskWalk(*this,
		[key](uint8_t *r, int x) { return (uint32_t)(r[2 * x + 1] * 0x100 + r[2 * x]) == key; },
		[](uint8_t *r, int x) { r[2 * x] = 0; r[2 * x + 1] = 0; });
	return true;
}

bool Surface::Mask24(ColorRef color)   // 0x485440 (the three bytes B, G, R read as B << 16 | G << 8 | R = a COLORREF)
{
	if (!Mask()) return false;
	MaskWalk(*this,
		[color](uint8_t *r, int x) { return (uint32_t)((r[3 * x] * 0x100 + r[3 * x + 1]) * 0x100 + r[3 * x + 2]) == color; },
		[](uint8_t *r, int x) { r[3 * x] = 0; r[3 * x + 1] = 0; r[3 * x + 2] = 0; });
	return true;
}

// ------------------------------------------------------------------ depth conversions

bool Surface::SetBitDepth(int bits)   // 0x481b30
{
	Surface tmp;
	if (Depth() == bits) return true;
	if (Depth() == 24 && bits == 16) return Convert24to16();
	if (!tmp.Create(Width(), Height(), bits)) return false;
	if (bits <= 8) {
		// the palette object of the new surface gets the seven colour ramps (needs 256 entries: 1 and 4 bit fail)
		if (!tmp.Data().hasPalette || !tmp.SetColorRamps())
			return false;
	}
	// CDIBSurface::BitBlt: different depths go through GDI (a masked source through the AND / PAINT pair)
	if (!tmp.BitBlt(0, 0, Width(), Height(), this, 0, 0, kRopSrcCopy)) return false;
	if (Mask() && !tmp.CopyMaskFrom(*this)) return false;
	Destroy();
	*m_d = std::move(*tmp.m_d);
	return true;
}

bool Surface::Convert24to16()   // 0x4860c0
{
	Surface tmp;
	if (Depth() == 16) return true;
	if (Depth() != 24) return false;
	if (!tmp.Create(Width(), Height(), 16)) return false;
	uint8_t *dst = tmp.Lock();
	const uint8_t *src = Lock();
	int srcPitch = Pitch();
	int dstPitch = tmp.Pitch();
	for (int y = 0; y < Height(); y++) {
		// error carry per row and channel: the low 3 bits accumulate; past 8 the channel gets +8 (clamped)
		uint32_t er = 0, eg = 0, eb = 0;
		const uint8_t *s = src;
		uint8_t *d = dst;
		for (int x = 0; x < Width(); x++) {
			uint32_t b = s[0], g = s[1], r = s[2];
			s += 3;
			er += r & 7;
			eg += g & 7;
			eb += b & 7;
			if (er > 8) { r += 8; if (r > 0xff) r = 0xff; er -= 8; }
			if (eg > 8) { g += 8; if (g > 0xff) g = 0xff; eg -= 8; }
			if (eb > 8) { b += 8; if (b > 0xff) b = 0xff; eb -= 8; }
			uint32_t v = ((((r >> 3) << 5) | (g >> 3)) << 5) | (b >> 3);
			d[0] = (uint8_t)v;
			d[1] = (uint8_t)(v >> 8);
			d += 2;
		}
		dst += dstPitch;
		src += srcPitch;
	}
	if (Mask() && !tmp.CopyMaskFrom(*this)) return false;
	Destroy();
	*m_d = std::move(*tmp.m_d);
	return true;
}

bool Surface::ConvertToGray()   // 0x4863d0
{
	Surface tmp;
	if (Depth() == 8) return true;
	if (!tmp.Create(Width(), Height(), 8)) return false;
	if (!tmp.SetGrayPalette()) return false;
	uint8_t *dst = tmp.Lock();
	int pitch = tmp.Pitch();
	for (int y = 0; y < Height(); y++) {
		for (int x = 0; x < Width(); x++) {
			ColorRef c = GetPixel((uint32_t)x, y);
			int r = (int)RedOf(c), g = (int)GreenOf(c), b = (int)BlueOf(c);
			dst[x] = (uint8_t)((g * 587 + r * 299 + b * 114) / 1000);
		}
		dst += pitch;
	}
	if (Mask() && !tmp.CopyMaskFrom(*this)) return false;
	Destroy();
	*m_d = std::move(*tmp.m_d);
	return true;
}

} // namespace pb
