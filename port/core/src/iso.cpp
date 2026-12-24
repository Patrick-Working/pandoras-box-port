// iso.cpp -- ISO1 (pb/iso.h, docs/PORT_RELEASE.md)
#include "pb/iso.h"

#include <algorithm>
#include <cstring>
#include <fstream>
#include <memory>

namespace pb {
namespace {

const uint32_t kSector = 2048;
const size_t kMaxDepth = 8, kMaxFolders = 4096, kMaxFiles = 65536;

uint32_t U32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

// "PANDORA.EXE;1" -> "PANDORA.EXE". Empty: a name that no file of ours may have (a path, a device, a control character)
std::string CleanName(const uint8_t *p, size_t n)
{
	std::string s((const char *)p, n);
	s = s.substr(0, s.find(';'));
	while (!s.empty() && s.back() == '.') s.pop_back();
	for (char c : s) {
		bool ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || (c && std::strchr("_-.!~()#$&' ", c));
		if (!ok) return "";
	}
	return s.empty() || s[0] == '.' || s[0] == ' ' || s.back() == ' ' ? "" : s;
}

} // namespace

bool IsoImage::Sectors(uint32_t first, uint32_t count, uint8_t *to)
{
	if (first > m_count || count > m_count - first) return false;
	if (m_step == kSector) return m_read((uint64_t)first * kSector, to, (size_t)count * kSector);
	for (uint32_t i = 0; i < count; i++)
		if (!m_read((uint64_t)(first + i) * m_step + m_skip, to + (size_t)i * kSector, kSector)) return false;
	return true;
}

bool IsoImage::Folder(uint32_t sector, uint32_t size, std::vector<std::string> &path, std::string &why)
{
	const uint32_t n = size / kSector + (size % kSector != 0);
	if (path.size() > kMaxDepth || ++m_folders > kMaxFolders || size > 16u << 20 || sector > m_count || n > m_count - sector) {
		why = "a folder of the image is damaged";
		return false;
	}
	std::vector<uint8_t> b((size_t)n * kSector);
	if (!Sectors(sector, n, b.data())) {
		why = "the image cannot be read";
		return false;
	}
	for (size_t at = 0; at < size;) {
		const size_t room = std::min<size_t>(kSector - at % kSector, size - at), len = b[at];
		if (!len) {   // no record crosses a sector: the rest is empty
			at += kSector - at % kSector;
			continue;
		}
		if (len < 34 || len > room || 33u + b[at + 32] > len) {
			why = "a folder of the image is damaged";
			return false;
		}
		const uint8_t *r = &b[at];
		at += len;
		if (r[32] == 1 && r[33] <= 1) continue;   // the folder itself and the one above
		const std::string name = CleanName(r + 33, r[32]);
		if (name.empty() || (r[25] & 0x80) || r[26] || r[27]) continue;   // (in several parts, or interleaved: no file of this game)
		const uint32_t where = U32(r + 2) + r[1], bytes = U32(r + 10);
		path.push_back(name);
		if (r[25] & 2) {
			if (!Folder(where, bytes, path, why)) return false;
		} else {
			const uint32_t need = bytes / kSector + (bytes % kSector != 0);
			if (m_files.size() >= kMaxFiles || (bytes && (where > m_count || need > m_count - where))) {
				why = "the image is not complete (" + name + " lies behind its end)";
				return false;
			}
			m_files.push_back({path, where, bytes});
		}
		path.pop_back();
	}
	return true;
}

bool IsoImage::Open(const std::filesystem::path &image, std::string *why)
{
	auto in = std::make_shared<std::ifstream>(image, std::ios::binary);
	in->seekg(0, std::ios::end);
	if (!*in) {
		m_files.clear();
		if (why) *why = "the file cannot be opened";
		return false;
	}
	const uint64_t bytes = (uint64_t)in->tellg();
	return Open([in](uint64_t at, uint8_t *to, size_t n) {
		in->clear();
		in->seekg((std::streamoff)at);
		return (bool)in->read((char *)to, (std::streamsize)n);
	}, bytes, why);
}

bool IsoImage::Open(ReadAt read, uint64_t bytes, std::string *why)
{
	std::string reason;
	auto no = [&](const std::string &t) {
		m_files.clear();
		if (why) *why = t;
		return false;
	};
	m_files.clear();
	m_folders = 0;
	m_read = std::move(read);
	m_bytes = bytes;
	// plain sectors, or raw ones: a .bin (mode 1: 16 bytes before the data; mode 2 form 1: 24)
	const uint32_t forms[3][2] = {{2048, 0}, {2352, 16}, {2352, 24}};
	std::vector<uint8_t> d(kSector);
	bool found = false;
	for (const auto &f : forms) {
		m_step = f[0];
		m_skip = f[1];
		m_count = (uint32_t)std::min<uint64_t>(m_bytes / m_step, 0x7fffffff);
		if (Sectors(16, 1, d.data()) && d[0] == 1 && !std::memcmp(&d[1], "CD001", 5)) { found = true; break; }
	}
	if (!found) return no("this is not a disc image the program can read (ISO 9660)");
	if (d[156] < 34 || U32(&d[128]) % 65536 != kSector) return no("the image's head is damaged");
	std::vector<std::string> path;
	if (!Folder(U32(&d[156 + 2]) + d[156 + 1], U32(&d[156 + 10]), path, reason)) return no(reason);
	return true;
}

bool IsoImage::Read(const File &f, const std::function<bool(const uint8_t *, size_t)> &take)
{
	std::vector<uint8_t> b((size_t)std::min<uint32_t>(512, f.size / kSector + 1) * kSector);
	uint32_t sector = f.sector;
	for (uint32_t left = f.size; left;) {
		const uint32_t n = (uint32_t)std::min<size_t>(left, b.size()), s = n / kSector + (n % kSector != 0);
		if (!Sectors(sector, s, b.data()) || !take(b.data(), n)) return false;
		sector += s;
		left -= n;
	}
	return true;
}

} // namespace pb
