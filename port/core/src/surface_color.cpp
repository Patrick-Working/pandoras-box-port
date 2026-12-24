// surface_color.cpp -- the colour operations of CDIBSurface (src_tu/tu047_dibblit.cpp TU 47, dispatchers in TU 46;
// SB 4.4): alpha blend, add / subtract a colour, grey, tint, for 16-bit (X1R5G5B5) and 24-bit (B, G, R) surfaces.
//
// Floating point: the exe computes on the x87 unit at 53-bit precision; a value kept in a register is a `double` here,
// a value the exe stores to a float slot is rounded with `(float)`, and _ftol truncates toward zero. The places where
// the exe rounds were read from its instructions (addresses in the comments) and are checked by tests/m2_emu.py.
#include "pb/surface.h"

#include <cstring>
#include <vector>

namespace pb {

// the byte offset of pixel x in a row, by depth (the switch every routine of TU 47 repeats)
static inline uint32_t RowOffset(int depth, uint32_t x)
{
	switch (depth) {
	case 1: return x >> 3;
	case 4: return x >> 1;
	case 16: return x * 2;
	case 24: return x * 3;
	}
	return x;
}

// the original's pointer arithmetic is 32-bit: an x that is "negative" (the routines take it unsigned) wraps to a
// negative byte offset, which lands in the previous rows of the same block
static inline uint8_t *At(Surface *s, uint32_t x, int y)
{
	return s->Lock() + (int64_t)s->Pitch() * y + (int64_t)(int32_t)RowOffset(s->Depth(), x);
}

// PORT (memory errors fixed): none of these routines clip. Accesses that stay inside a surface's pixel block behave as
// in the original (including the wrap into a neighbouring row); an access outside the block, which corrupted or read
// foreign memory in the original, is skipped.
static inline bool In(const Surface *s, const uint8_t *p, int n)
{
	uintptr_t lo = (uintptr_t)s->Data().store.data(), hi = lo + s->Data().store.size(), a = (uintptr_t)p;
	return a >= lo && a + (uintptr_t)n <= hi;
}

static inline int Clamp31(int v) { return v < 0 ? 0 : (v > 31 ? 31 : v); }
static inline int Clamp255(int v) { return v < 0 ? 0 : (v > 255 ? 255 : v); }
static inline uint32_t Word(const uint8_t *p) { return p[0] | p[1] << 8; }
static inline void PutWord(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }

static const double kInv255 = 1.0 / 255.0;   // exe 0x5897a8

// ------------------------------------------------------------------ dispatchers (TU 46)

bool Surface::AlphaBlend(int x, int y, int w, int h, Surface *src, Surface *alpha, int sx, int sy, int ax, int ay)   // 0x4816e0
{
	int ii = ax < 0 ? sx : ax;
	int jj = ay < 0 ? sy : ay;
	switch (Depth()) {
	case 16: return Blend16((uint32_t)x, y, w, h, src, alpha, (uint32_t)sx, sy, (uint32_t)ii, jj);
	case 24: return Blend24((uint32_t)x, (uint32_t)y, w, h, src, alpha, (uint32_t)sx, (uint32_t)sy, (uint32_t)ii, (uint32_t)jj);
	}
	return false;
}

bool Surface::AddColor(int x, int y, int w, int h, Surface *src, int sx, int sy, ColorRef v, uint8_t r, uint8_t g, uint8_t b,
	Surface *mask)   // 0x481780
{
	switch (Depth()) {
	case 16: return Add16((uint32_t)x, y, w, h, src, (uint32_t)sx, sy, v, r, g, b, mask);
	case 24: return Shift24((uint32_t)x, (uint32_t)y, w, h, src, (uint32_t)sx, (uint32_t)sy, v, r, g, b, mask);
	}
	return false;
}

bool Surface::Grey(int x, int y, int w, int h, Surface *src, int sx, int sy, Surface *mask)   // 0x481820
{
	switch (Depth()) {
	case 16: return Grey16((uint32_t)x, y, w, h, src, (uint32_t)sx, sy, mask);
	case 24: return Tone24((uint32_t)x, y, w, h, src, (uint32_t)sx, sy, mask);
	}
	return false;
}

bool Surface::Tint(int x, int y, int w, int h, Surface *src, int xs, int ys, float r, float g, float b, Surface *mask)   // 0x4818a0
{
	// the rectangle is clipped to this surface; the source origin is NOT moved with it
	int sw = Width(), sh = Height();
	int cx = x, cy = y, cw = w, ch = h;
	if (x < 0) { cw += x; cx = 0; }
	if (y < 0) { ch += y; cy = 0; }
	if (sw < cw + cx) cw = sw - cx;
	if (sh < ch + cy) ch = sh - cy;
	switch (Depth()) {
	case 16: return Tint16((uint32_t)cx, cy, cw, ch, src, (uint32_t)xs, ys, r, g, b, mask);
	case 24: return Tint24((uint32_t)cx, cy, cw, ch, src, (uint32_t)xs, ys, r, g, b, mask);
	}
	return false;
}

// ------------------------------------------------------------------ alpha blends

bool Surface::Blend16(uint32_t x, int y, int w, int h, Surface *src, Surface *alpha, uint32_t sx, int sy, uint32_t ax, int ay)   // 0x485a20
{
	// PORT: a surface without pixels was dereferenced as address 0 + offset (a crash); refused here
	if (!HasPixels() || !src->HasPixels() || !alpha->HasPixels()) return false;
	uint8_t *d = At(this, x, y);
	const uint8_t *s = At(src, sx, sy);
	const uint8_t *m = At(alpha, ax, ay);
	int apitch = alpha->Pitch();
	int dpitch = Pitch() >> 1, spitch = src->Pitch() >> 1;   // in words (arithmetic shift, as the exe's sar)
	for (int j = 0; j < h; j++) {
		uint8_t *dd = d;
		const uint8_t *ss = s;
		const uint8_t *mm = m;
		for (int i = 0; i < w; i++) {
			int v = In(alpha, mm, 1) && In(this, dd, 2) && In(src, ss, 2) ? *mm : 0;
			if (v != 0) {
				if (v == 0xff) {
					dd[0] = ss[0];
					dd[1] = ss[1];
				} else {
					// a and 1 - a stay in x87 registers (0x485bf2..0x485c11): double; each channel sum truncated by _ftol
					double a = v * kInv255;
					double ia = 1.0 - a;
					uint32_t dp = Word(dd), sp = Word(ss);
					int r = (int)((double)((sp >> 10) & 0x1f) * a + (double)((dp >> 10) & 0x1f) * ia);
					int g = (int)((double)((sp >> 5) & 0x1f) * a + (double)((dp >> 5) & 0x1f) * ia);
					int b = (int)((double)(sp & 0x1f) * a + (double)(dp & 0x1f) * ia);
					PutWord(dd, (uint16_t)((((r << 5) + g) << 5) + b));
				}
			}
			dd += 2;
			ss += 2;
			mm++;
		}
		m += apitch;
		d += (int64_t)dpitch * 2;
		s += (int64_t)spitch * 2;
	}
	return true;
}

bool Surface::Blend24(uint32_t x, uint32_t y, int w, int h, Surface *src, Surface *al, uint32_t sx, uint32_t sy, uint32_t ax, uint32_t ay)   // 0x485d90
{
	if (!HasPixels() || !src->HasPixels() || !al->HasPixels()) return false;   // PORT: as Blend16
	uint8_t *d = At(this, x, (int)y);
	const uint8_t *s = At(src, sx, (int)sy);
	const uint8_t *m = At(al, ax, (int)ay);
	int apitch = al->Pitch(), dpitch = Pitch(), spitch = src->Pitch();
	for (int j = 0; j < h; j++) {
		uint8_t *dd = d;
		const uint8_t *ss = s;
		const uint8_t *mm = m;
		for (int i = 0; i < w; i++) {
			int v = In(al, mm, 1) && In(this, dd, 3) && In(src, ss, 3) ? *mm : 0;
			if (v != 0) {
				if (v == 0xff) {
					dd[0] = ss[0];
					dd[1] = ss[1];
					dd[2] = ss[2];
				} else {
					// 0x485f45..0x485fdd: the byte-2 and byte-1 sums are stored as floats, the byte-0 sum is truncated
					// straight from the register
					double a = v * kInv255;
					double ia = 1.0 - a;
					float b2 = (float)((double)ss[2] * a + (double)dd[2] * ia);
					float b1 = (float)((double)ss[1] * a + (double)dd[1] * ia);
					double b0 = (double)ss[0] * a + (double)dd[0] * ia;
					dd[0] = (uint8_t)(int)b0;
					dd[1] = (uint8_t)(int)b1;
					dd[2] = (uint8_t)(int)b2;
				}
			}
			dd += 3;
			ss += 3;
			mm++;
		}
		d += dpitch;
		s += spitch;
		m += apitch;
	}
	return true;
}

// ------------------------------------------------------------------ add / subtract a colour

// the mask of the colour operations: the argument, else the source's own mask; addressed at the SOURCE coordinates
static Surface *OpMask(Surface *src, Surface *mask)
{
	if (mask) return mask;
	if (src->HasMask()) return src->Mask();
	return nullptr;
}

bool Surface::Add16(uint32_t x, int y, int w, int h, Surface *src, uint32_t sx, int sy, ColorRef rgb, uint8_t pr, uint8_t pg,
	uint8_t pb, Surface *mask)   // 0x486640
{
	if (!HasPixels() || !src->HasPixels()) return false;   // PORT: as Blend16
	int dr = (int)(rgb & 0xff), dg = (int)((rgb >> 8) & 0xff), db = (int)((rgb >> 16) & 0xff);
	if (!pr) dr = -dr;
	if (!pg) dg = -dg;
	if (!pb) db = -db;
	Surface *m = OpMask(src, mask);
	uint8_t *d = At(this, x, y);
	const uint8_t *s = At(src, sx, sy);
	int dpitch = Pitch(), spitch = src->Pitch();
	if (m) {
		if (!m->HasPixels()) return false;
		const uint8_t *mp = At(m, sx, sy);
		int mpitch = m->Pitch();
		int rt[32], gt[32], bt[32];
		for (int k = 0; k < 32; k++) {
			rt[k] = Clamp31(k + dr);
			gt[k] = Clamp31(k + dg);
			bt[k] = Clamp31(k + db);
		}
		for (int j = 0; j < h; j++) {
			int bit = 7 - (int)(sx & 7);
			const uint8_t *ss = s;
			uint8_t *dd = d;
			const uint8_t *mm = mp;
			for (int i = 0; i < w; i++) {
				if (bit < 0) { bit = 7; mm++; }
				if (In(m, mm, 1) && In(src, ss, 2) && In(this, dd, 2) && !(*mm & (1 << bit))) {
					uint32_t v = Word(ss);
					PutWord(dd, (uint32_t)((rt[(v >> 10) & 0x1f] << 5 | gt[(v >> 5) & 0x1f]) << 5 | bt[v & 0x1f]));
				}
				bit--;
				ss += 2;
				dd += 2;
			}
			d += dpitch;
			s += spitch;
			mp += mpitch;
		}
	} else {
		for (int j = 0; j < h; j++) {
			const uint8_t *ss = s;
			uint8_t *dd = d;
			for (int i = 0; i < w; i++) {
				if (!In(src, ss, 2) || !In(this, dd, 2)) { ss += 2; dd += 2; continue; }
				uint32_t v = Word(ss);
				int b = Clamp31((int)(v & 0x1f) + db);
				int g = Clamp31((int)((v >> 5) & 0x1f) + dg);
				int r = Clamp31((int)((v >> 10) & 0x1f) + dr);
				PutWord(dd, (uint32_t)((r << 5 | g) << 5 | b));
				ss += 2;
				dd += 2;
			}
			d += dpitch;
			s += spitch;
		}
	}
	return true;
}

bool Surface::Shift24(uint32_t x, uint32_t y, int w, int h, Surface *src, uint32_t sx, uint32_t sy, ColorRef col, uint8_t rp,
	uint8_t gp, uint8_t bp, Surface *mask)   // 0x486b40
{
	if (!HasPixels() || !src->HasPixels()) return false;   // PORT: as Blend16
	int r = (int)(col & 0xff), g = (int)((col >> 8) & 0xff), b = (int)((col >> 16) & 0xff);
	if (!rp) r = -r;
	if (!gp) g = -g;
	if (!bp) b = -b;
	Surface *m = OpMask(src, mask);
	uint8_t *d = At(this, x, (int)y);
	const uint8_t *s = At(src, sx, (int)sy);
	int dpitch = Pitch(), spitch = src->Pitch();
	const uint8_t *mp = nullptr;
	int mpitch = 0;
	if (m) {
		if (!m->HasPixels()) return false;
		mp = At(m, sx, (int)sy);
		mpitch = m->Pitch();
	}
	for (int j = 0; j < h; j++) {
		uint8_t *pd = d;
		const uint8_t *ps = s;
		const uint8_t *mm = mp;
		int bit = 7 - (int)(sx & 7);
		for (int i = 0; i < w; i++) {
			bool draw = true;
			if (m) {
				if (bit < 0) { bit = 7; mm++; }
				draw = In(m, mm, 1) && !(*mm & (1 << bit));
				bit--;
			}
			if (draw && In(src, ps, 3) && In(this, pd, 3)) {
				// ORIGINAL BUG (as in the byte-matched Tint24): the second and third bytes are computed from the FIRST
				// source byte plus 1 and plus 2
				pd[0] = (uint8_t)Clamp255(ps[0] + b);
				pd[1] = (uint8_t)Clamp255(ps[0] + 1 + g);
				pd[2] = (uint8_t)Clamp255(ps[0] + 2 + r);
			}
			pd += 3;
			ps += 3;
		}
		d += dpitch;
		s += spitch;
		if (m) mp += mpitch;
	}
	return true;
}

// ------------------------------------------------------------------ grey

static inline int16_t S16(int v) { return (int16_t)v; }

bool Surface::Grey16(uint32_t x, int y, int w, int h, Surface *src, uint32_t sx, int sy, Surface *mask)   // 0x486f90
{
	if (!HasPixels() || !src->HasPixels()) return false;   // PORT: as Blend16
	Surface *m = OpMask(src, mask);
	uint8_t *d = At(this, x, y);
	const uint8_t *s = At(src, sx, sy);
	int dpitch = Pitch(), spitch = src->Pitch();
	if (m) {
		if (!m->HasPixels()) return false;
		const uint8_t *mp = At(m, sx, sy);
		int mpitch = m->Pitch();
		for (int j = 0; j < h; j++) {
			uint8_t *pd = d;
			const uint8_t *ps = s;
			const uint8_t *mm = mp;
			int bit = 7 - (int)(sx & 7);
			for (int i = 0; i < w; i++) {
				if (bit < 0) { bit = 7; mm++; }
				if (In(m, mm, 1) && In(src, ps, 2) && In(this, pd, 2) && !(*mm & (1 << bit))) {
					uint32_t v = Word(ps);
					int b = Clamp31((int)((v & 0x1f) * 0x56) >> 10);
					int g = Clamp31((int)(((v >> 5) & 0x1f) * 0x111) >> 10);
					int r = Clamp31((int)(((v >> 10) & 0x1f) * 0x9c) >> 10);
					int t = r + g + b;
					PutWord(pd, (uint32_t)((t << 10) | (t << 5) | t));
				}
				bit--;
				ps += 2;
				pd += 2;
			}
			d += dpitch;
			s += spitch;
			mp += mpitch;
		}
		return true;
	}
	// unmasked: luma, then error diffusion to 5 bits over two rows of 16-bit errors (the GreyDither of the source)
	if (w < 0) return false;   // PORT: operator new[] of w + 2 entries failed for a negative width
	std::vector<int16_t> a((size_t)w + 2, 0), bb((size_t)w + 2, 0);
	int16_t *ra = a.data() + 1, *rb = bb.data() + 1;
	for (int j = 0; j < h; j++) {
		std::swap(ra, rb);
		std::memset(rb, 0, (size_t)w * 2);   // only w entries: the two guard cells keep what was added to them
		int16_t *cur = ra, *next = rb;
		const uint8_t *ps = s;
		for (int i = 0; i < w; i++) {
			// the error terms still run for a pixel outside the blocks (its value reads as 0); nothing is written there
			uint32_t v = In(src, ps, 2) ? Word(ps) : 0;
			int16_t val = S16((int)(((v >> 5) & 0x1f) * 0x3f0 + ((v >> 10) & 0x1f) * 0x1ac + (v & 0x1f) * 0x264) >> 8);
			val = S16(val + (S16(cur[0] + 8) >> 4));
			int16_t c = val < 0 ? 0 : (val > 255 ? 255 : val);   // Clamp16 0x488c00
			val = S16(c & 0xf8);
			int16_t err = S16(c - val);
			next[-1] = S16(next[-1] + S16(err * 3));
			next[0] = S16(next[0] + S16(err * 5));
			next[1] = S16(next[1] + err);
			cur[1] = S16(cur[1] + S16(err * 7));
			next++;
			cur++;
			int q = val >> 3;
			if (In(this, d + (ps - s), 2)) PutWord(d + (ps - s), (uint32_t)((q << 5 | q) << 5 | q));
			ps += 2;
		}
		d += dpitch;
		s += spitch;
	}
	return true;
}

bool Surface::Tone24(uint32_t x, int y, int w, int h, Surface *src, uint32_t sx, int sy, Surface *mask)   // 0x487620
{
	if (!HasPixels() || !src->HasPixels()) return false;   // PORT: as Blend16
	Surface *m = OpMask(src, mask);
	uint8_t *d = At(this, x, y);
	const uint8_t *s = At(src, sx, sy);
	int dpitch = Pitch(), spitch = src->Pitch();
	const uint8_t *mp = nullptr;
	int mpitch = 0;
	if (m) {
		if (!m->HasPixels()) return false;
		mp = At(m, sx, sy);
		mpitch = m->Pitch();
	}
	for (int j = 0; j < h; j++) {
		uint8_t *pd = d;
		const uint8_t *ps = s;
		const uint8_t *mm = mp;
		int bit = 7 - (int)(sx & 7);
		for (int i = 0; i < w; i++) {
			bool draw = true;
			if (m) {
				if (bit < 0) { bit = 7; mm++; }
				draw = In(m, mm, 1) && !(*mm & (1 << bit));
				bit--;
			}
			if (draw && In(src, ps, 3) && In(this, pd, 3)) {
				// ORIGINAL BUG (as Tint24): the green and red terms use the first byte plus 1 and plus 2
				int b = Clamp255((int)(ps[0] * (64.0 / 255)));
				int g = Clamp255((int)((ps[0] + 1) * 0.8));
				int r = Clamp255((int)((ps[0] + 2) * (117.0 / 255)));
				int v = (r + g + b) / 3;
				pd[0] = (uint8_t)v;
				pd[1] = (uint8_t)v;
				pd[2] = (uint8_t)v;
			}
			pd += 3;
			ps += 3;
		}
		d += dpitch;
		s += spitch;
		if (m) mp += mpitch;
	}
	return true;
}

// ------------------------------------------------------------------ tint

bool Surface::Tint16(uint32_t x, int y, int w, int h, Surface *src, uint32_t sx, int sy, float fr, float fg, float fb, Surface *mask)   // 0x487b00
{
	if (!HasPixels() || !src->HasPixels()) return false;   // PORT: as Blend16
	Surface *m = OpMask(src, mask);
	uint8_t *d = At(this, x, y);
	const uint8_t *s = At(src, sx, sy);
	int dpitch = Pitch(), spitch = src->Pitch();
	// fild (int) * fmul dword (float) in a register, truncated by _ftol (0x487cbb.., 0x487e69..)
	if (m) {
		if (!m->HasPixels()) return false;
		const uint8_t *mp = At(m, sx, sy);
		int mpitch = m->Pitch();
		int tr[32], tg[32], tb[32];
		for (int i = 0; i < 32; i++) {
			tr[i] = Clamp31((int)((double)i * fr));
			tg[i] = Clamp31((int)((double)i * fg));
			tb[i] = Clamp31((int)((double)i * fb));
		}
		for (int j = 0; j < h; j++) {
			const uint8_t *mm = mp;
			int bit = 7 - (int)(sx & 7);
			for (int i = 0; i < w; i++) {
				if (bit < 0) { bit = 7; mm++; }
				if (In(m, mm, 1) && In(src, s + 2 * i, 2) && In(this, d + 2 * i, 2) && !(*mm & (1 << bit))) {
					uint32_t v = Word(s + 2 * i);
					PutWord(d + 2 * i, (uint32_t)(((tr[(v >> 10) & 0x1f] << 5 | tg[(v >> 5) & 0x1f]) << 5) | tb[v & 0x1f]));
				}
				bit--;
			}
			d += dpitch;
			s += spitch;
			mp += mpitch;
		}
		return true;
	}
	for (int j = 0; j < h; j++) {
		for (int i = 0; i < w; i++) {
			if (!In(src, s + 2 * i, 2) || !In(this, d + 2 * i, 2)) continue;
			uint32_t v = Word(s + 2 * i);
			int b = Clamp31((int)((double)(v & 0x1f) * fb));
			int g = Clamp31((int)((double)((v >> 5) & 0x1f) * fg));
			int r = Clamp31((int)((double)((v >> 10) & 0x1f) * fr));
			PutWord(d + 2 * i, (uint32_t)(((r << 5 | g) << 5) | b));
		}
		d += dpitch;
		s += spitch;
	}
	return true;
}

bool Surface::Tint24(uint32_t x, int y, int w, int h, Surface *src, uint32_t sx, int sy, float fr, float fg, float fb, Surface *mask)   // 0x487fe0
{
	if (!HasPixels() || !src->HasPixels()) return false;   // PORT: as Blend16
	Surface *m = OpMask(src, mask);
	uint8_t *d = At(this, x, y);
	const uint8_t *s = At(src, sx, sy);
	int dpitch = Pitch(), spitch = src->Pitch();
	const uint8_t *mp = nullptr;
	int mpitch = 0;
	if (m) {
		if (!m->HasPixels()) return false;
		mp = At(m, sx, sy);
		mpitch = m->Pitch();
	}
	for (int j = 0; j < h; j++) {
		uint8_t *pd = d;
		const uint8_t *ps = s;
		const uint8_t *mm = mp;
		int bit = 7 - (int)(sx & 7);
		for (int i = 0; i < w; i++) {
			bool draw = true;
			if (m) {
				if (bit < 0) { bit = 7; mm++; }
				draw = In(m, mm, 1) && !(*mm & (1 << bit));
				bit--;
			}
			if (draw && In(src, ps, 3) && In(this, pd, 3)) {
				// ORIGINAL BUG (byte-matched source): green and red use the first byte plus 1 and plus 2
				pd[0] = (uint8_t)Clamp255((int)((double)ps[0] * fb));
				pd[1] = (uint8_t)Clamp255((int)((double)(ps[0] + 1) * fg));
				pd[2] = (uint8_t)Clamp255((int)((double)(ps[0] + 2) * fr));
			}
			pd += 3;
			ps += 3;
		}
		d += dpitch;
		s += spitch;
		if (m) mp += mpitch;
	}
	return true;
}

} // namespace pb
