// hdui.cpp -- HDU1, HDG1 (pb/hdui.h), version 2.
// The file: "PBHDUI\r\n", version, number of pictures, length of the rest, CRC-32 of the rest (little-endian, 4 bytes each); then for each picture seven
// numbers: width, height, scale, 1 = cut out, and the lengths of its three parts; then the parts one after the other: the old pixels (zlib, X1R5G5B5),
// the large picture (JPEG), its outline (zlib, a byte a pixel; none: all of it is solid).
// A file of the folder: "PBHDPIC\n", then nine numbers: version, width, height, scale, CRC-32 and Adler-32 of the old pixels (as above, not packed), the
// lengths of the two parts, the CRC-32 of the parts; then the parts: the large picture, its outline. The old pixels are not in it: the game has them.
#include "pb/hdui.h"
#include "pb/image_codecs.h"

#include <zlib.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>

namespace pb {
namespace housing {

namespace {
uint32_t U32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

bool Unpack(const uint8_t *p, size_t n, std::vector<uint8_t> &out, size_t want)
{
	out.assign(want, 0);
	uLongf got = (uLongf)want;
	return uncompress(out.data(), &got, p, (uLong)n) == Z_OK && got == want;
}
} // namespace

std::shared_ptr<HdUi> HdUi::Open(std::vector<uint8_t> file, std::string &why)
{
	constexpr size_t kHead = 24, kRow = 28;
	const uint8_t *p = file.data();
	why.clear();
	if (file.size() < kHead || std::memcmp(p, "PBHDUI\r\n", 8) != 0) why = "not a file of this kind";
	else if (U32(p + 8) != kVersion) why = "version " + std::to_string(U32(p + 8)) + ", wanted " + std::to_string(kVersion);
	else if (U32(p + 16) != file.size() - kHead) why = "cut short";
	else if (crc32(crc32(0, nullptr, 0), p + kHead, (uInt)(file.size() - kHead)) != U32(p + 20)) why = "damaged";
	if (!why.empty()) return nullptr;
	auto o = std::make_shared<HdUi>();
	const size_t count = U32(p + 12);
	why = "damaged";
	if (count > 4096 || count * kRow > file.size() - kHead) return nullptr;
	size_t at = kHead + count * kRow;
	std::vector<uint8_t> b;
	for (size_t i = 0; i < count; i++) {
		const uint8_t *r = p + kHead + i * kRow;
		Entry e;
		const uint32_t w = U32(r), h = U32(r + 4), z = U32(r + 8), n0 = U32(r + 16);
		e.jpegSize = U32(r + 20);
		e.maskSize = U32(r + 24);
		if (w < 1 || h < 1 || w > 2048 || h > 2048 || z < 1 || z > 8) return nullptr;
		const size_t left = file.size() - at;
		if (n0 > left || e.jpegSize > left - n0 || e.maskSize > left - n0 - e.jpegSize) return nullptr;
		e.w = (int)w;
		e.h = (int)h;
		e.scale = (int)z;
		e.cut = U32(r + 12) != 0;
		if (!Unpack(p + at, n0, b, (size_t)w * h * 2)) return nullptr;
		e.old.resize((size_t)w * h);
		for (size_t k = 0; k < e.old.size(); k++) e.old[k] = (uint16_t)(b[k * 2] | b[k * 2 + 1] << 8);
		e.jpeg = at + n0;
		e.mask = e.jpeg + e.jpegSize;
		at = e.mask + e.maskSize;
		o->m_all.push_back(std::move(e));
	}
	if (at != file.size()) return nullptr;
	o->m_file = std::move(file);
	why.clear();
	return o;
}

int HdUi::Find(int w, int h, const uint16_t *px, bool cut, bool exact) const
{
	int best = -1;
	double least = exact ? 1e-9 : .8;                          // (in steps of 5 bits, the mean over the solid pixels; another state is 3 and more away)
	const size_t n = (size_t)w * (size_t)h;
	for (size_t i = 0; i < m_all.size(); i++) {
		const Entry &e = m_all[i];
		if (e.w != w || e.h != h || e.cut != cut) continue;
		if (exact) {
			if (std::equal(e.old.begin(), e.old.end(), px)) return (int)i;
			continue;
		}
		size_t both = 0, one = 0;
		long sum = 0;
		for (size_t k = 0; k < n; k++) {
			const int a = e.old[k], b = px[k] & 0x7fff;
			if ((a == 0x1f) != (b == 0x1f)) { one++; continue; }
			if (a == 0x1f) continue;
			both++;
			sum += std::abs((a >> 10) - (b >> 10)) + std::abs((a >> 5 & 31) - (b >> 5 & 31)) + std::abs((a & 31) - (b & 31));
		}
		if (!both || one * 12 > n) continue;
		const double q = (double)sum / (double)both / 3 + (double)one * .01;   // (of two that are the same but for the outline the right one)
		if (q < least) { least = q; best = (int)i; }
	}
	return best;
}

namespace {
bool Unjpeg(const uint8_t *jpeg, size_t n, const uint8_t *mask, size_t maskSize, int W, int H, HdUi::Big &out)
{
	DibImage d;
	JpegInfo info;
	out = HdUi::Big();
	if (!JpegLoad(jpeg, n, d, info) || d.width != W || std::abs(d.height) != H || d.bpp != 24) return false;
	const size_t row = ((size_t)W * 3 + 3) & ~(size_t)3;
	if (d.bits.size() < row * (size_t)H) return false;
	if (maskSize && !Unpack(mask, maskSize, out.mask, (size_t)W * (size_t)H)) return false;
	out.w = W;
	out.h = H;
	out.row = row;
	out.bottomUp = d.height > 0;
	out.bits = std::move(d.bits);
	return true;
}
} // namespace

bool HdUi::Get(int i, Big &out) const
{
	out = Big();
	if (i < 0 || (size_t)i >= m_all.size()) return false;
	const Entry &e = m_all[(size_t)i];
	return Unjpeg(m_file.data() + e.jpeg, e.jpegSize, m_file.data() + e.mask, e.maskSize, e.w * e.scale, e.h * e.scale, out);
}

bool HdUi::Get(int i, Picture &out) const
{
	Big b;
	out = Picture();
	if (!Get(i, b)) return false;
	out.Create(b.w, b.h, 255);
	if (out.Empty()) return false;
	for (int y = 0; y < b.h; y++) {
		const uint8_t *s = b.bits.data() + b.row * (size_t)(b.bottomUp ? b.h - 1 - y : y);
		uint8_t *q = out.At(0, y);
		for (int x = 0; x < b.w; x++, s += 3, q += 4) { q[0] = s[2]; q[1] = s[1]; q[2] = s[0]; }
	}
	for (size_t k = 0; k < b.mask.size(); k++) out.px[k * 4 + 3] = b.mask[k];
	return true;
}

// ---------------------------------------------------------------- HDG1: the folder
std::string HdUi::NameOf(int w, int h, const uint16_t *px)
{
	std::vector<uint8_t> b((size_t)w * (size_t)h * 2);
	for (size_t i = 0; i < b.size() / 2; i++) {
		const uint16_t v = (uint16_t)(px[i] & 0x7fff);
		b[i * 2] = (uint8_t)v;
		b[i * 2 + 1] = (uint8_t)(v >> 8);
	}
	char s[64];
	std::snprintf(s, sizeof s, "%dx%d_%08lx%08lx.hdp", w, h, (unsigned long)crc32(crc32(0, nullptr, 0), b.data(), (uInt)b.size()), (unsigned long)adler32(adler32(0, nullptr, 0), b.data(), (uInt)b.size()));
	return s;
}

bool HdUi::Load(const std::string &path, const std::string &name, int w, int h, Big &out, int &scale)
{
	constexpr size_t kHead = 44;
	out = Big();
	std::ifstream f(std::filesystem::u8path(path), std::ios::binary | std::ios::ate);
	const std::streamoff n = f ? (std::streamoff)f.tellg() : -1;
	if (n < (std::streamoff)kHead || n > (std::streamoff)(32u << 20)) return false;
	std::vector<uint8_t> v((size_t)n);
	f.seekg(0);
	if (!f.read((char *)v.data(), n)) return false;
	const uint8_t *p = v.data();
	const uint32_t z = U32(p + 20), jpeg = U32(p + 32), mask = U32(p + 36);
	if (std::memcmp(p, "PBHDPIC\n", 8) != 0 || U32(p + 8) != kPicVersion || U32(p + 12) != (uint32_t)w || U32(p + 16) != (uint32_t)h || z < 1 || z > 8) return false;
	char sums[24];
	std::snprintf(sums, sizeof sums, "_%08lx%08lx.", (unsigned long)U32(p + 24), (unsigned long)U32(p + 28));
	if (name.find(sums) == std::string::npos) return false;     // (renamed by hand: it is for another picture)
	if (jpeg > v.size() - kHead || mask != v.size() - kHead - jpeg) return false;
	if (crc32(crc32(0, nullptr, 0), p + kHead, (uInt)(v.size() - kHead)) != U32(p + 40)) return false;
	scale = (int)z;
	return Unjpeg(p + kHead, jpeg, p + kHead + jpeg, mask, w * (int)z, h * (int)z, out);
}

} // namespace housing
} // namespace pb
