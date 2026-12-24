// file.cpp -- File (CBaseFile, vtable 0x589af4) and Directory (CBaseDirectory, vtable 0x589b68) base behaviour.
// Derived from src_tu/tu057_basefile.cpp (TU 57) and the S_00494f40 helpers in src_tu/tu058_findnfill.cpp.
#include "pb/file.h"
#include "pb/le.h"
#include <cstring>
#include "zlib.h"

namespace pb {

// ---- the creation slots of the base: remember name and parent, reset position and packing

bool File::Create(const std::string &name, Directory *parent)   // 0x493d20
{
	m_name = name;
	m_parent = parent;
	m_pos = 0;
	m_rawAccess = false;
	m_packing = kPackNone;
	return true;
}

bool File::Open(const std::string &name, Directory *parent, bool)   // 0x493d60
{
	return File::Create(name, parent);
}

// ---- dispatch

bool File::Read(void *buf, uint32_t n)
{
	if (m_packing != kPackNone && !m_rawAccess)
		return ReadPacked(buf, (int)n) > 0;
	return ReadRaw(buf, n);
}

bool File::Write(const void *buf, uint32_t n)
{
	if (m_packing != kPackNone)
		return WritePacked(buf, (int)n);
	return WriteRaw(buf, n);
}

int File::ReadPacked(void *dst, int n)   // 0x494800
{
	if (m_packing >= 1 && m_packing <= 4) return ReadRle((uint8_t *)dst, n);
	if (m_packing == kPackZlib) return ReadZlib(dst, n);
	return -1;
}

// ---- slot 16 Size: the unpacked size of a packed file, else seek to the end and back
uint32_t File::Size()   // 0x493da0
{
	if (m_packing != kPackNone && !m_rawAccess)
		return m_unpackedSize;
	uint32_t cur = Tell();
	if (!Seek(0, kSeekEnd))
		return 0;
	uint32_t r = Tell();
	Seek((int32_t)cur, kSeekBegin);
	return r;
}

// ---- slot 23: one byte at a raw position. Quirk kept: when the read fails the low byte of `pos` is returned
// (the original reads into the argument's own stack slot).
uint8_t File::ReadByteAt(int32_t pos)   // 0x493df0
{
	Seek(pos, kSeekBegin);
	uint8_t b = (uint8_t)pos;
	if (m_packing != kPackNone && !m_rawAccess)
		ReadPacked(&b, 1);
	else
		ReadRaw(&b, 1);
	return b;
}

// ---- slot 25: one text line. CR LF ends the line and is returned as "\n" (the string at 0x5ad98c); a CR not
// followed by LF is dropped; at most maxLen bytes are read; false at the end of the file or on a read error.
// The available count is Size() - raw position (for a packed file: unpacked size minus packed position, as in the
// original).
bool File::ReadLine(std::string &out, int maxLen)   // 0x493e40
{
	bool cr = false;
	out.clear();
	int avail = (int)(Size() - m_pos);
	if (avail <= 0)
		return false;
	if (avail < maxLen)
		maxLen = avail;
	for (int i = 0; i < maxLen; i++) {
		uint8_t c;
		bool got;
		if (m_packing == kPackNone || m_rawAccess)
			got = ReadRaw(&c, 1);
		else
			got = ReadPacked(&c, 1) > 0;
		if (!got)
			return false;
		if (c == 13) {
			cr = true;
		} else {
			if (c == 10 && cr) {
				out += "\n";
				return true;
			}
			cr = false;
			out += (char)c;
		}
	}
	return true;
}

// ---- slot 26: LF becomes CR LF
bool File::WriteString(const std::string &s)   // 0x493f00
{
	for (char ch : s) {
		uint8_t c = (uint8_t)ch;
		if (c == 10) {
			uint8_t r = 13;
			if (!Write(&r, 1)) return false;
		}
		if (!Write(&c, 1)) return false;
	}
	return true;
}

// ---- slot 0: packing detection
bool File::DetectPacking()   // 0x494c80
{
	m_packing = kPackNone;
	Seek(0, kSeekBegin);
	// PORT: zero-filled. The original reads into a fresh 12-byte heap block and does not check the read, so a file
	// shorter than 12 bytes (143 zero-length members ship) was tested against uninitialised bytes.
	uint8_t hdr[12] = {0};
	Read(hdr, 12);
	// the original tests 'defT' first, then 'cMpT' (a two-pass loop)
	if (std::memcmp(hdr, "defT", 4) == 0) {      // f_00495100 against the string at 0x589b98
		m_unpackedSize = LeU32(hdr + 8);          // 0x4d2060 reads the third field
		m_packing = kPackZlib;
		Seek(0, kSeekBegin);
		return true;
	}
	if (LeU32(hdr) == 0x54704d63u) {             // "cMpT"
		m_unpackedSize = LeU32(hdr + 8);
		m_packing = (int)LeU32(hdr + 4);          // quirk kept: any method value is taken; the position stays at 12
		m_rleRun = 0;
		m_rleVal = 0;
		m_rleHdr = 0;
		return true;
	}
	Seek(0, kSeekBegin);
	return false;
}

// ---- slot 5: zlib reader. Reads the defT chunks one by one from the raw stream; bytes of an unpacked chunk that
// the caller did not ask for wait in a ring buffer of chunkSize bytes. Sequential from the start only: a read at
// raw position 0 (re)initialises; other seeks move the raw position, as in the original.
int File::ReadZlib(void *dst, int n)   // 0x494850
{
	ZlibState &z = m_z;
	uint8_t *p = (uint8_t *)dst;
	int left = n;
	if (m_pos > (uint32_t)z.leftover && m_pos - (uint32_t)z.leftover >= z.rawFileSize)
		return 0;
	if (m_pos == 0) {
		uint32_t save = Tell();
		if (!Seek(0, kSeekEnd))
			return -1;
		z.rawFileSize = Tell();
		Seek((int32_t)save, kSeekBegin);
		z.out.clear();                             // 0x495160 reset
		z.chunkSize = z.total = z.produced = z.outLen = 0;
		z.ring.clear();
		z.ringPos = 0;
		z.leftover = 0;                            // PORT: the original keeps +0x20, so a restart after a partial read
		                                           // copied stale counts out of a fresh, uninitialised ring
		uint8_t hdr[12] = {0};
		ReadRaw(hdr, 12);
		z.chunkSize = (int)LeU32(hdr + 4);         // 0x4950c0
		z.total = (int)LeU32(hdr + 8);
		z.produced = 0;
		if (z.chunkSize < 0 || z.chunkSize > (64 << 20))
			return -1;                             // PORT: the original would fail its allocation
		z.out.assign((size_t)z.chunkSize, 0);
		z.in.assign((size_t)z.chunkSize, 0);
		z.ring.assign((size_t)z.chunkSize, 0);
	}
	if (z.leftover != 0) {
		int i = 0;
		do {
			int k;
			if (i == 0) {
				k = z.chunkSize - z.ringPos;
				if (k >= z.leftover) k = z.leftover;
				if (k >= left) k = left;
			} else {
				k = z.leftover;
				if (k >= left) k = left;
			}
			std::memcpy(p, z.ring.data() + z.ringPos, (size_t)k);
			p += k;
			left -= k;
			z.ringPos += k;
			if (z.ringPos >= z.chunkSize) z.ringPos -= z.chunkSize;
			z.leftover -= k;
			if (left == 0)
				return n;
		} while (z.leftover != 0 && ++i < 2);
	}
	while (left > 0) {
		if (m_pos >= z.rawFileSize)
			break;
		uint8_t lb[4] = {0};
		ReadRaw(lb, 4);
		int clen = (int)LeU32(lb);
		bool finished = z.produced >= z.total;     // 0x495130 / 0x495190: no more chunks once rawSize is reached
		if (finished) clen = 0;
		if (clen < 0) return -1;
		if ((size_t)clen > z.in.size()) {          // PORT: the original's input buffer has chunkSize bytes
			z.in.resize((size_t)clen);
			z.oversized = true;
		}
		ReadRaw(z.in.data(), (uint32_t)clen);
		if (!finished) {
			uLongf outLen = (uLongf)z.chunkSize;
			if (uncompress(z.out.data(), &outLen, z.in.data(), (uLong)clen) != Z_OK)
				return -1;
			z.produced += (int)outLen;
			z.outLen = (int)outLen;
		}
		// Quirk kept: when rawSize was already reached but raw bytes remain, the previous chunk is delivered again.
		int olen = z.outLen;
		const uint8_t *out = z.out.data();
		int k = olen < left ? olen : left;
		std::memcpy(p, out, (size_t)k);
		p += k;
		left -= k;
		if (left <= 0 && olen > k) {
			int rest = olen - k;
			int room = z.chunkSize - z.ringPos;
			int c = rest < room ? rest : room;
			std::memcpy(z.ring.data() + z.ringPos, out + k, (size_t)c);
			if (c != rest)
				std::memcpy(z.ring.data(), out + k + c, (size_t)(rest - c));
			z.leftover += rest;
		}
	}
	return n - left;
}

// ---- slot 6: RLE reader. Only method 1 (byte runs) is readable; 2-4 return 0 (no cMpT file ships).
// Quirks kept: the size check mixes unpacked size and raw position; a literal byte advances the raw position twice
// (once by the raw read, once here); the function returns 1, not a count.
int File::ReadRle(uint8_t *buf, int n)   // 0x494b40
{
	if ((uint32_t)n > m_unpackedSize - m_pos + 12)
		return 0;
	int run = (m_rleHdr & 0x8000) ? (m_rleHdr & 0x7fff) : m_rleHdr;
	if (m_packing != kPackRle1)
		return 0;
	const int step = 1;
	int done = 0;
	while (done != n) {
		if (m_rleRun < run) {
			if (m_rleHdr & 0x8000) {
				if (!ReadRaw(buf, step)) return 0;
			} else {
				*buf = m_rleVal;
			}
			done += step;
			buf += step;
			m_pos += step;
			m_rleRun++;
		} else {
			uint8_t h[2];
			if (!ReadRaw(h, 2)) return 0;
			m_rleHdr = LeU16(h);
			if (!(m_rleHdr & 0x8000)) {
				if (!ReadRaw(&m_rleVal, step)) return 0;
				run = m_rleHdr;
			} else {
				run = m_rleHdr & 0x7fff;
			}
			m_rleRun = 0;
		}
	}
	return 1;
}

// ---- Directory base

bool Directory::Create(const std::string &name, Directory *parent)   // 0x494e20
{
	m_parent = parent;
	m_name.clear();
	if (parent) {
		m_name = parent->m_name;
		m_name += "\\";
	}
	m_name += name;
	return true;
}

bool Directory::Open(const std::string &name, Directory *parent)   // 0x494e20 (same body)
{
	return Directory::Create(name, parent);
}

bool Directory::Close()   // 0x494e70
{
	m_parent = nullptr;
	m_name.clear();
	return true;
}

} // namespace pb
