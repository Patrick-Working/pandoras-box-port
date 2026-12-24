// cursors.cpp -- pb/cursors.h
#include "pb/cursors.h"
#include "pb/disk.h"
#include "pb/le.h"

#include <algorithm>
#include <cmath>

namespace pb {

namespace {

struct Section { uint32_t va, vsize, rawSize, rawPtr; };
struct Entry { uint32_t id, off; };

// one RT_CURSOR: u16 hot x, u16 hot y, a DIB (BITMAPINFOHEADER, colour table, the picture, then the 1-bit AND mask), rows bottom-up
bool DecodeCursor(const uint8_t *d, size_t n, CursorImage &out)
{
	ByteReader r(d, n);
	uint16_t hx, hy, bpp;
	uint32_t hdr, w, h2, comp, used;
	if (!r.U16(0, hx) || !r.U16(2, hy) || !r.U32(4, hdr) || !r.U32(8, w) || !r.U32(12, h2) || !r.U16(18, bpp) || !r.U32(20, comp) || !r.U32(36, used)) return false;
	uint32_t h = h2 / 2;
	if (hdr < 40 || hdr > 256 || comp || !w || !h || w > 256 || h > 256 || (bpp != 1 && bpp != 4 && bpp != 8 && bpp != 24 && bpp != 32)) return false;
	uint32_t colours = bpp > 8 ? 0 : used && used <= (1u << bpp) ? used : 1u << bpp;
	size_t pal = 4 + (size_t)hdr, xorOff = pal + colours * 4u;
	size_t xorPitch = ((size_t)w * bpp + 31) / 32 * 4, andPitch = ((size_t)w + 31) / 32 * 4;
	size_t andOff = xorOff + xorPitch * h;
	if (andOff + andPitch * h > n) return false;
	out.w = (int)w;
	out.h = (int)h;
	out.hotX = std::min<int>(hx, (int)w - 1);
	out.hotY = std::min<int>(hy, (int)h - 1);
	out.argb.assign((size_t)w * h, 0);
	bool alpha = false;   // a 32-bit cursor's own alpha (none in the shipped file)
	for (uint32_t y = 0; y < h; y++) {
		const uint8_t *x0 = d + xorOff + xorPitch * (h - 1 - y), *a0 = d + andOff + andPitch * (h - 1 - y);
		for (uint32_t x = 0; x < w; x++) {
			uint32_t c = 0;
			if (bpp <= 8) {
				uint32_t i = bpp == 1 ? (x0[x / 8] >> (7 - x % 8)) & 1u : bpp == 4 ? (x0[x / 2] >> (x % 2 ? 0 : 4)) & 15u : x0[x];
				if (i < colours) c = LeU32(d + pal + i * 4u) & 0xffffffu;
			} else {
				const uint8_t *p = x0 + (size_t)x * (bpp / 8);
				c = p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16;
				if (bpp == 32 && p[3]) alpha = true;
			}
			bool keep = (a0[x / 8] >> (7 - x % 8)) & 1;   // AND 1: the screen stays, inverted where the picture is not black
			uint32_t &o = out.argb[(size_t)y * w + x];
			if (!keep) o = 0xff000000u | c;
			else if (c) o = 0xff000000u;   // PORT: an inverting pixel is drawn black (the shipped cursors have none)
			else o = 0;
			if (alpha && bpp == 32) o = LeU32(x0 + (size_t)x * 4);
		}
	}
	return true;
}

} // namespace

bool CursorSet::LoadImage(const std::vector<uint8_t> &image, std::string *error)
{
	m_cursors.clear();
	auto fail = [&](const char *why) { if (error) *error = why; m_cursors.clear(); return false; };
	ByteReader r(image.data(), image.size());
	uint16_t mz = 0, nsec = 0, optSize = 0, magic = 0;
	uint32_t pe = 0, sig = 0, resRva = 0;
	if (!r.U16(0, mz) || mz != 0x5A4D || !r.U32(0x3C, pe) || !r.U32(pe, sig) || sig != 0x00004550) return fail("not a PE file");
	if (!r.U16((size_t)pe + 6, nsec) || !r.U16((size_t)pe + 20, optSize)) return fail("truncated file header");
	size_t opt = (size_t)pe + 24;
	if (!r.U16(opt, magic) || (magic != 0x10B && magic != 0x20B)) return fail("unknown optional header");
	if (!r.U32(opt + (magic == 0x10B ? 96 : 112) + 16, resRva) || !resRva) return fail("no resources");
	std::vector<Section> secs;
	for (uint32_t i = 0; i < nsec; i++) {
		Section s;
		size_t o = opt + optSize + (size_t)i * 40;
		if (!r.U32(o + 8, s.vsize) || !r.U32(o + 12, s.va) || !r.U32(o + 16, s.rawSize) || !r.U32(o + 20, s.rawPtr)) return fail("truncated section table");
		secs.push_back(s);
	}
	auto offsetOf = [&](uint32_t rva, uint32_t &off) {
		for (const Section &s : secs)
			if (rva >= s.va && rva - s.va < s.rawSize) { off = s.rawPtr + (rva - s.va); return true; }
		return false;
	};
	uint32_t base = 0;
	if (!offsetOf(resRva, base)) return fail("resource directory outside the sections");
	auto entries = [&](uint32_t dir, std::vector<Entry> &out) {
		out.clear();
		uint16_t a = 0, b = 0;
		size_t o = (size_t)base + (dir & 0x7fffffffu);
		if (!r.U16(o + 12, a) || !r.U16(o + 14, b)) return false;
		for (uint32_t i = 0; i < (uint32_t)a + b; i++) {
			Entry e;
			if (!r.U32(o + 16 + (size_t)i * 8, e.id) || !r.U32(o + 20 + (size_t)i * 8, e.off)) return false;
			out.push_back(e);
		}
		return true;
	};
	std::map<uint32_t, std::pair<uint32_t, uint32_t>> blocks[2];   // [0] RT_CURSOR, [1] RT_GROUP_CURSOR: id -> file offset, size
	std::vector<Entry> types, ids, langs;
	if (!entries(0, types)) return fail("bad resource root");
	for (const Entry &t : types) {
		if ((t.id != 1 && t.id != 12) || !(t.off >> 31)) continue;
		if (!entries(t.off, ids)) return fail("bad cursor directory");
		for (const Entry &i : ids) {
			if ((i.id >> 31) || !(i.off >> 31) || !entries(i.off, langs) || langs.empty() || (langs[0].off >> 31)) continue;
			uint32_t rva = 0, size = 0, off = 0;
			if (!r.U32((size_t)base + langs[0].off, rva) || !r.U32((size_t)base + langs[0].off + 4, size)) continue;
			if (!offsetOf(rva, off) || !r.Has(off, size)) continue;
			blocks[t.id == 12][i.id] = {off, size};
		}
	}
	for (auto &g : blocks[1]) {   // GRPCURSORDIR: u16 0, u16 2, u16 count; {u16 w, u16 h * 2, u16 planes, u16 bits, u32 size, u16 id}
		uint16_t count = 0;
		size_t o = g.second.first;
		if (!r.U16(o + 4, count) || 6u + 14u * count > g.second.second) continue;
		CursorImage best;
		for (uint32_t k = 0; k < count; k++) {
			uint16_t id = 0;
			r.U16(o + 6 + 14 * k + 12, id);
			auto it = blocks[0].find(id);
			CursorImage c;
			if (it == blocks[0].end() || !DecodeCursor(image.data() + it->second.first, it->second.second, c)) continue;
			// LoadCursorA takes the picture of SM_CXCURSOR (32); the 16 x 16 ones of four groups are never used
			if (!best.Valid() || std::abs(c.w - 32) < std::abs(best.w - 32)) best = std::move(c);
		}
		if (best.Valid()) m_cursors[(int)g.first] = std::move(best);
	}
	return m_cursors.empty() ? fail("no cursors") : true;
}

bool CursorSet::LoadFile(const std::string &gamePath, std::string *error)
{
	DiskFile f;
	std::vector<uint8_t> image;
	if (f.Open(gamePath, nullptr, true)) {
		image.resize(f.Size());
		f.Seek(0, kSeekBegin);
		if (!image.empty() && !f.Read(image.data(), (uint32_t)image.size())) image.clear();
	}
	if (image.empty()) {
		if (error) *error = "cannot read " + gamePath;
		return false;
	}
	return LoadImage(image, error);
}

const CursorImage *CursorSet::Get(int id) const
{
	auto it = m_cursors.find(id);
	return it == m_cursors.end() ? nullptr : &it->second;
}

CursorImage ScaleCursor(const CursorImage &c, double scale)
{
	if (!c.Valid()) return c;
	scale = std::max(0.5, std::min(8.0, scale));
	if (std::fabs(scale - 1.0) < 0.01) return c;
	CursorImage o;
	o.w = std::max(1, (int)std::lround(c.w * scale));
	o.h = std::max(1, (int)std::lround(c.h * scale));
	// the middle of the hot pixel's place: a click lands on the same frame pixel at every size
	o.hotX = std::min(o.w - 1, (int)std::floor((c.hotX + 0.5) * o.w / c.w));
	o.hotY = std::min(o.h - 1, (int)std::floor((c.hotY + 0.5) * o.h / c.h));
	o.argb.resize((size_t)o.w * o.h);
	bool whole = std::fabs(scale - std::floor(scale + 0.5)) < 0.01;
	for (int y = 0; y < o.h; y++)
		for (int x = 0; x < o.w; x++) {
			if (whole) {
				o.argb[(size_t)y * o.w + x] = c.argb[(size_t)(y * c.h / o.h) * c.w + x * c.w / o.w];
				continue;
			}
			double sx = (x + 0.5) * c.w / o.w - 0.5, sy = (y + 0.5) * c.h / o.h - 0.5;
			int x0 = (int)std::floor(sx), y0 = (int)std::floor(sy);
			double a = 0, rgb[3] = {0, 0, 0};
			for (int j = 0; j < 2; j++)
				for (int i = 0; i < 2; i++) {
					int px = x0 + i, py = y0 + j;
					if (px < 0 || py < 0 || px >= c.w || py >= c.h) continue;   // outside = transparent
					uint32_t v = c.argb[(size_t)py * c.w + px];
					double k = (i ? sx - x0 : 1 - (sx - x0)) * (j ? sy - y0 : 1 - (sy - y0)) * (v >> 24);
					a += k;
					for (int q = 0; q < 3; q++) rgb[q] += k * ((v >> (16 - 8 * q)) & 255);
				}
			uint32_t v = 0;
			if (a >= 0.5) {
				v = (uint32_t)std::min(255.0, a + 0.5) << 24;
				for (int q = 0; q < 3; q++) v |= (uint32_t)std::min(255.0, rgb[q] / a + 0.5) << (16 - 8 * q);
			}
			o.argb[(size_t)y * o.w + x] = v;
		}
	return o;
}

} // namespace pb
