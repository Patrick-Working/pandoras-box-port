// surface_blit.cpp -- the blits of CDIBSurface (src_tu/tu046_dibsurface.cpp TU 46; SB 4.3): BitBlt and its same-depth
// copy / masked-copy templates, the GDI masked composition, RotBlt, TransBlt, BltToDC, BltMaskedXor, ClipSpan.
#include "pb/surface.h"
#include "pb/surface_gdi.h"
#include "pb/text_notes.h"

#include <cstring>

namespace pb {

bool ClipSpan(int len, int spos, int slen, int dpos, int dlen, int *sout, int *dout, int *nout)   // 0x482290
{
	if (0 < len + dpos && dpos < dlen && 0 < len + spos && spos < slen) {
		if (dpos < 0) {
			*dout = 0;
			*sout = spos - dpos;
			*nout = len + dpos;
		} else {
			*dout = dpos;
			*sout = spos;
			*nout = len;
		}
		// ORIGINAL QUIRK kept: a negative source start also moves the destination start (SB 4.3)
		if (spos < 0) {
			*dout = *dout - spos;
			*sout = *sout - spos;
			*nout = *nout + spos;
		}
		if (*sout + *nout > slen) *nout = slen - *sout;
		if (*dout + *nout > dlen) *nout = dlen - *dout;
		return true;
	}
	return false;
}

// ------------------------------------------------------------------ same-depth copies (BL: 0x4823a0, 0x483900..0x484470)

// one pixel of a byte format of n bytes (Pix8 / Pix16 / Pix24 / Pix32 move whole pixels)
template <int N>
static inline void CopyPx(uint8_t *d, const uint8_t *s) { std::memcpy(d, s, N); }

struct Spans { int sx, dx, w, sy, dy, h; };

static bool ClipBoth(Surface &dst, Surface *src, int x, int y, int cx, int cy, int xs, int ys, Spans &c)
{
	if (!ClipSpan(cx, xs, src->Width(), x, dst.Width(), &c.sx, &c.dx, &c.w)) return false;
	if (!ClipSpan(cy, ys, src->Height(), y, dst.Height(), &c.sy, &c.dy, &c.h)) return false;
	return true;
}

static inline int Bit1(const uint8_t *row, int x) { return (row[x >> 3] >> (7 - (x & 7))) & 1; }
static inline void SetBit1(uint8_t *row, int x, int v)
{
	uint8_t m = (uint8_t)(0x80 >> (x & 7));
	if (v) row[x >> 3] |= m; else row[x >> 3] &= (uint8_t)~m;
}

template <int N>
static bool CopyBytes(Surface &dst, int x, int y, int cx, int cy, Surface *src, int xs, int ys)   // Copy<Pix8/24/32>, Copy16 0x4823a0
{
	Spans c;
	if (!ClipBoth(dst, src, x, y, cx, cy, xs, ys, c)) return true;
	// PORT (memory error fixed): with negative source AND destination offsets ClipSpan can return a negative width;
	// the original then copied (unsigned) 4 GB per row
	if (c.w <= 0) return true;
	const uint8_t *s = src->Lock() + (int64_t)src->Pitch() * c.sy;
	uint8_t *d = dst.Lock() + (int64_t)dst.Pitch() * c.dy;
	for (int i = 0; i < c.h; i++) {
		std::memmove(d + (int64_t)c.dx * N, s + (int64_t)c.sx * N, (size_t)c.w * N);
		s += src->Pitch();
		d += dst.Pitch();
	}
	textnotes::Copied(dst, c.dx, c.dy, c.w, c.h, *src, c.sx, c.sy, false);
	return true;
}

static bool Copy1(Surface &dst, int x, int y, int cx, int cy, Surface *src, int xs, int ys)   // expanded into 0x4824e0
{
	Spans c;
	if (!ClipBoth(dst, src, x, y, cx, cy, xs, ys, c)) return true;
	const uint8_t *s = src->Lock() + (int64_t)src->Pitch() * c.sy;
	uint8_t *d = dst.Lock() + (int64_t)dst.Pitch() * c.dy;
	for (int i = 0; i < c.h; i++) {
		for (int j = 0; j < c.w; j++)
			SetBit1(d, c.dx + j, Bit1(s, c.sx + j));
		s += src->Pitch();
		d += dst.Pitch();
	}
	return true;
}

bool Surface::CopySameDepth(int x, int y, int cx, int cy, Surface *src, int xs, int ys)   // 0x4824e0
{
	switch (Depth()) {
	case 1: return Copy1(*this, x, y, cx, cy, src, xs, ys);
	case 8: return CopyBytes<1>(*this, x, y, cx, cy, src, xs, ys);     // Copy<Pix8> 0x483900
	case 16: return CopyBytes<2>(*this, x, y, cx, cy, src, xs, ys);    // Copy16 0x4823a0
	case 24: return CopyBytes<3>(*this, x, y, cx, cy, src, xs, ys);    // Copy<Pix24> 0x483a40
	case 32: return CopyBytes<4>(*this, x, y, cx, cy, src, xs, ys);    // Copy<Pix32> 0x483b90
	}
	return false;   // 4 bit: no software path
}

// pixels whose bit in the source's mask is 0 are copied (the mask is read at the source's coordinates)
template <int N>
static bool MaskCopyBytes(Surface &dst, int x, int y, int cx, int cy, Surface *src, int xs, int ys)   // MaskCopy<Pix8/16/24/32>
{
	if (!src->HasMask()) return false;
	Spans c;
	if (cx > 0 && ClipSpan(cx, xs, src->Width(), x, dst.Width(), &c.sx, &c.dx, &c.w)
		&& cy > 0 && ClipSpan(cy, ys, src->Height(), y, dst.Height(), &c.sy, &c.dy, &c.h)) {
		Surface *mk = src->Mask();
		const uint8_t *s = src->Lock() + (int64_t)src->Pitch() * c.sy;
		const uint8_t *m = mk->Lock() + (int64_t)mk->Pitch() * c.sy;
		uint8_t *d = dst.Lock() + (int64_t)dst.Pitch() * c.dy;
		for (int i = 0; i < c.h; i++) {
			for (int j = 0; j < c.w; j++) {
				if (!Bit1(m, c.sx + j)) {
					if (N == 0) SetBit1(d, c.dx + j, Bit1(s, c.sx + j));
					else CopyPx<N == 0 ? 1 : N>(d + (int64_t)(c.dx + j) * N, s + (int64_t)(c.sx + j) * N);
				}
			}
			m += mk->Pitch();
			s += src->Pitch();
			d += dst.Pitch();
		}
		textnotes::Copied(dst, c.dx, c.dy, c.w, c.h, *src, c.sx, c.sy, true);
	}
	return true;
}

bool Surface::MaskCopySameDepth(int x, int y, int cx, int cy, Surface *src, int xs, int ys)   // 0x482830
{
	switch (Depth()) {
	case 1: return MaskCopyBytes<0>(*this, x, y, cx, cy, src, xs, ys);   // MaskCopy1 (expanded)
	case 8: return MaskCopyBytes<1>(*this, x, y, cx, cy, src, xs, ys);   // 0x483cc0
	case 16: return MaskCopyBytes<2>(*this, x, y, cx, cy, src, xs, ys);  // 0x483f30
	case 24: return MaskCopyBytes<3>(*this, x, y, cx, cy, src, xs, ys);  // 0x4841b0
	case 32: return MaskCopyBytes<4>(*this, x, y, cx, cy, src, xs, ys);  // 0x484470
	}
	return false;
}

// ------------------------------------------------------------------ BitBlt and the GDI paths

bool Surface::BitBlt(int x, int y, int cx, int cy, Surface *src, int xs, int ys, uint32_t rop)   // 0x47cfc0
{
	if (src == nullptr)
		return false;
	if (rop == kRopSrcCopy && src->Depth() == Depth()) {
		if (src->HasMask() && src->Mask() != nullptr)
			return MaskCopySameDepth(x, y, cx, cy, src, xs, ys);
		return CopySameDepth(x, y, cx, cy, src, xs, ys);
	}
	// ORIGINAL QUIRK kept (SB 4.3, 5.5): a masked source ignores the caller's raster operation
	if (src->HasMask())
		return MaskBltGdi(x, y, cx, cy, src, xs, ys);
	// PORT: a surface without pixels had a DC with the stock 1x1 bitmap; GDI drew nothing visible and reported success
	if (!HasPixels() || !src->HasPixels())
		return true;
	return gdi::BitBlt(*this, x, y, cx, cy, src, xs, ys, rop);
}

bool Surface::MaskBltGdi(int x, int y, int w, int h, Surface *src, int sx, int sy)   // 0x47fd20
{
	if (src == nullptr || !src->HasMask())
		return false;
	// SetBkColor(white) / SetTextColor(black) have no effect with DIB sources (their colour tables decide)
	if (HasPixels()) {
		gdi::BitBlt(*this, x, y, w, h, src->Mask(), sx, sy, kRopSrcAnd);
		gdi::BitBlt(*this, x, y, w, h, src, sx, sy, kRopSrcPaint);
	}
	return true;
}

bool BltToSurface(Surface &dst, int x, int y, int w, int h, Surface *src, int sx, int sy, const Rect *clip)   // 0x481a50 BltToDC
{
	if (src == nullptr) return false;
	if (!dst.HasPixels() || !src->HasPixels()) return true;
	if (src->HasMask()) {
		gdi::BitBlt(dst, x, y, w, h, src->Mask(), sx, sy, kRopSrcAnd, 0, clip);
		gdi::BitBlt(dst, x, y, w, h, src, sx, sy, kRopSrcPaint, 0, clip);
	} else {
		gdi::BitBlt(dst, x, y, w, h, src, sx, sy, kRopSrcCopy, 0, clip);
	}
	return true;
}

bool BltMaskedXor(Surface &dst, int x, int y, int w, int h, Surface *s1, Surface *s2, int sx1, int sy1, int sx2, int sy2)   // 0x481990
{
	if (s1 && s2) {
		gdi::BitBlt(dst, x, y, w, h, s1, sx1, sy1, kRopSrcInvert);
		gdi::BitBlt(dst, x, y, w, h, s2, sx2, sy2, kRopSrcAnd);
		gdi::BitBlt(dst, x, y, w, h, s1, sx1, sy1, kRopSrcInvert);
		return true;
	}
	return false;
}

// ------------------------------------------------------------------ RotBlt, TransBlt

bool Surface::RotBlt(int l, int t, int r, int b, Surface *src, int xs, int ys, int angle)   // 0x47fe00
{
	if (Depth() != src->Depth())
		return BitBlt(l, t, r - l, b - t, src, xs, ys, kRopSrcCopy);
	if (angle == 0)
		return BitBlt(l, t, r - l, b - t, src, xs, ys, kRopSrcCopy);
	int w = Width(), h = Height();
	if (w > l && h >= t && r >= 0 && b >= 0) {
		int sw = src->Width(), sh = src->Height(), sp = src->Pitch(), dp = Pitch();
		if (l < 0) { xs -= l; l = 0; }
		if (t < 0) { ys -= t; t = 0; }
		if (w < r) r = w;
		if (h < b) b = h;
		int cx = r - l, cy = b - t;
		if (xs + cx > sw) cx = sw - xs;
		if (cy + ys > sh) cy = sh - ys;
		if (cx != cy) return false;
		// PORT: for a bottom-up surface (negative pitch) the original moved its top-row pointer once more and read and
		// wrote outside the pixel block; refused here
		if (sp < 0 || dp < 0) return false;
		const uint8_t *sb = src->Lock();
		uint8_t *db = Lock();
		int bpp = Depth() >> 3;
		int rowadd = dp - bpp * cx;
		int step, rowstep, start;
		switch (angle) {
		case 90: step = -sp; rowstep = sp * cy + bpp; start = (cy - 1) * sp; break;
		case 180: step = -bpp; rowstep = bpp * cx - sp; start = (cx - 1) * bpp + (cy - 1) * sp; break;
		case 270: step = sp; rowstep = -(sp * cy + bpp); start = (cx - 1) * bpp; break;
		default: return false;
		}
		uint8_t *d = db + (int64_t)dp * t + (int64_t)bpp * l;
		const uint8_t *s = sb + (int64_t)sp * ys + start + (int64_t)bpp * xs;
		while (cy-- > 0) {
			for (int x = 0; x < cx; x++) {
				for (int i = 0; i < bpp; i++) *d++ = s[i];
				s += step;
			}
			s += rowstep;
			d += rowadd;
		}
	}
	return true;
}

bool Surface::TransBlt(int l, int t, int r, int b, Surface *src, int xs, int ys, ColorRef key)   // 0x480110
{
	if (Depth() != src->Depth())
		return BitBlt(l, t, r - l, b - t, src, xs, ys, kRopSrcCopy);
	int cx = Width(), cy = Height();
	if (cx > l && cy >= t && r >= 0 && b >= 0) {
		int sw = src->Width(), sh = src->Height(), sp = src->Pitch(), dp = Pitch();
		if (l < 0) { xs -= l; l = 0; }
		if (t < 0) { ys -= t; t = 0; }
		if (cx < r) r = cx;
		if (cy < b) b = cy;
		cx = r - l;
		cy = b - t;
		if (xs + cx > sw) cx = sw - xs;
		if (cy + ys > sh) cy = sh - ys;
		// PORT: as RotBlt, bottom-up surfaces were addressed outside their block; refused
		if (sp < 0 || dp < 0) return true;
		const uint8_t *sb = src->Lock();
		uint8_t *db = Lock();
		switch (Depth()) {
		case 8: {
			// the key's index in the palette object (256 when absent: every pixel is copied)
			int i = 0;
			for (; i < 256; i++) {
				uint32_t q = m_d->colors[i];
				if (m_d->hasPalette && Rgb((q >> 16) & 0xff, (q >> 8) & 0xff, q & 0xff) == key) break;
			}
			uint8_t *d = db + (int64_t)dp * t + l;
			const uint8_t *s = sb + (int64_t)sp * ys + xs;
			for (; cy > 0; cy--) {
				for (int x = 0; x < cx; x++)
					if (s[x] != i) d[x] = s[x];
				d += dp;
				s += sp;
			}
			break;
		}
		case 16: {
			uint32_t k = ((key >> 6) & 0x3e0) | ((key >> 19) & 0x1f) | ((key & 0xf8) << 7);
			uint8_t *d = db + (int64_t)dp * t + l * 2;
			const uint8_t *s = sb + (int64_t)sp * ys + xs * 2;
			for (; cy > 0; cy--) {
				for (int x = 0; x < cx; x++) {
					uint32_t v = s[2 * x] | s[2 * x + 1] << 8;
					if (v != k) { d[2 * x] = s[2 * x]; d[2 * x + 1] = s[2 * x + 1]; }
				}
				d += dp;
				s += sp;
			}
			break;
		}
		case 24: {
			// ORIGINAL BUG (matched source TU 46): the source pixel is compared with the DESTINATION pixel, the key is
			// not used; the result is a plain copy
			// ORIGINAL QUIRK kept (checked in the exe, 0x4804e7..0x480570): the step to the next row is counted in whole
			// pixels, (pitch - 3 * cx) / 3, so the rest of the division is lost and later rows start early
			uint8_t *d = db + (int64_t)dp * t + l * 3;
			const uint8_t *s = sb + (int64_t)sp * ys + xs * 3;
			uint32_t dstep = 3 * ((uint32_t)(dp - cx * 3) / 3), sstep = 3 * ((uint32_t)(sp - cx * 3) / 3);
			for (; cy > 0; cy--) {
				for (int x = 0; x < cx; x++) {
					if (std::memcmp(s, d, 3) != 0) std::memcpy(d, s, 3);
					d += 3;
					s += 3;
				}
				d += dstep;
				s += sstep;
			}
			break;
		}
		case 32: {
			uint32_t k = key & 0xffffff;
			uint8_t *d = db + (int64_t)dp * t + l * 4;
			const uint8_t *s = sb + (int64_t)sp * ys + xs * 4;
			for (; cy > 0; cy--) {
				for (int x = 0; x < cx; x++) {
					uint32_t v = s[4 * x] | s[4 * x + 1] << 8 | s[4 * x + 2] << 16;
					if (v != k) std::memcpy(d + 4 * x, s + 4 * x, 4);
				}
				d += dp;
				s += sp;
			}
			break;
		}
		}
	}
	return true;
}

} // namespace pb
