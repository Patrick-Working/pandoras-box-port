// hd_pack.cpp -- PACK1 (hd_pack.h, docs/PORT_HDPACK.md)
#include "hd_pack.h"
#include "pb/hdui.h"

#include <SDL3/SDL.h>
#include <zlib.h>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <fstream>
#include <memory>
#include <set>
#include <thread>

namespace pbapp {
namespace fs = std::filesystem;
namespace {

const uint64_t kLargest = 1000000000, kSpare = 16u << 20;     // of the whole pack; what stays free on the drive
const uint32_t kMostFiles = 4096, kMostPicture = 32u << 20;
const uint64_t kMostPixels = 32u << 20;                       // of one large picture (the game's largest is 7.7 million)

// planted errors (PackHooks::plant)
enum { kPlantNone, kPlantCrc, kPlantNames, kPlantOverlap, kPlantRoom, kPlantOpen, kPlantStraight, kPlantTwice, kPlantMethod };

uint32_t U16(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8; }
uint32_t U32(const uint8_t *p) { return U16(p) | U16(p + 2) << 16; }

struct Entry {
	std::string name;
	uint32_t size = 0, crc = 0;
	uint64_t from = 0, at = 0;                                // its header, its bytes
	bool Picture() const { return name != "hdui"; }
	int w = 0, h = 0;
};

// the pack itself, by its path or through Android's file picker
class Source {
public:
	explicit Source(const fs::path &p) : m_s(SDL_IOFromFile(p.u8string().c_str(), "rb")) { m_size = m_s ? SDL_GetIOSize(m_s) : -1; }
	~Source() { if (m_s) SDL_CloseIO(m_s); }
	Source(const Source &) = delete;
	Source &operator=(const Source &) = delete;
	bool Good() const { return m_s && m_size >= 0; }
	uint64_t Size() const { return (uint64_t)m_size; }
	bool Read(uint64_t at, uint8_t *to, size_t n)
	{
		if (at > Size() || n > Size() - at || SDL_SeekIO(m_s, (Sint64)at, SDL_IO_SEEK_SET) != (Sint64)at) return false;
		for (size_t got = 0; got < n;) {
			const size_t k = SDL_ReadIO(m_s, to + got, n - got);
			if (!k) return false;
			got += k;
		}
		return true;
	}
private:
	SDL_IOStream *m_s;
	Sint64 m_size = -1;
};

// "hdui", or "hdpics/<W>x<H>_<16 hex>.hdp" as the port itself writes the numbers. Everything else is no name for a file here
bool GoodName(const std::string &s, int &w, int &h)
{
	w = h = 0;
	if (s == "hdui") return true;
	if (s.compare(0, 7, "hdpics/") != 0) return false;
	size_t i = 7;
	auto number = [&](int &v) {
		const size_t a = i;
		for (; i < s.size() && i - a < 5 && s[i] >= '0' && s[i] <= '9'; i++) v = v * 10 + (s[i] - '0');
		return i > a && s[a] != '0' && v <= 2048;
	};
	if (!number(w) || i >= s.size() || s[i++] != 'x' || !number(h) || i >= s.size() || s[i++] != '_') return false;
	for (int k = 0; k < 16; k++, i++)
		if (i >= s.size() || !((s[i] >= '0' && s[i] <= '9') || (s[i] >= 'a' && s[i] <= 'f'))) return false;
	return s.compare(i, std::string::npos, ".hdp") == 0;
}
std::string Shown(const std::string &name)   // a name out of the file, for a person
{
	std::string o;
	for (char c : name.substr(0, 40)) o += c >= ' ' && c < 127 ? c : '?';
	return o;
}

const char *const kNotAPack = "it is not an HD pack";

// the list of contents, compared with the header in front of each file
Pack ReadList(Source &in, std::vector<Entry> &list, std::string &why, int plant = 0)
{
	auto bad = [&](const std::string &t, Pack p = Pack::Damaged) { why = t; return p; };
	list.clear();
	if (!in.Good()) return bad("the file cannot be read from where it lies. Copy it to this device first (for example into Downloads)", Pack::NotAPack);
	const uint64_t size = in.Size();
	uint8_t first[4];
	if (size < 22 || !in.Read(0, first, 4) || std::memcmp(first, "PK", 2) != 0) return bad(kNotAPack, Pack::NotAPack);
	if (size > kLargest) return bad("it is larger than any HD pack", Pack::NotAPack);
	// the end's record: the last thing in the file, but for a comment of the length it says
	std::vector<uint8_t> tail((size_t)std::min<uint64_t>(size, 22 + 65535 + 20));
	if (!in.Read(size - tail.size(), tail.data(), tail.size())) return bad("the file cannot be read");
	size_t e = tail.size() - 22;
	while (std::memcmp(&tail[e], "PK\5\6", 4) != 0 || U16(&tail[e + 20]) != tail.size() - e - 22)
		if (e-- == 0) return bad("the file is cut short or damaged");
	const uint8_t *r = &tail[e];
	const uint64_t end = size - tail.size() + e;
	const uint32_t count = U16(r + 10), bytes = U32(r + 12), at = U32(r + 16);
	if ((e >= 20 && std::memcmp(r - 20, "PK\6\7", 4) == 0) || count == 0xffff || bytes == 0xffffffffu || at == 0xffffffffu) return bad("it is a kind of ZIP this program does not read (Zip64)", Pack::NotAPack);
	if (U16(r + 4) || U16(r + 6) || U16(r + 8) != count) return bad("it is one part of a ZIP in several files", Pack::NotAPack);
	if (!count || count > kMostFiles || bytes > (4u << 20) || (uint64_t)at + bytes != end) return bad("its list of contents is damaged");
	std::vector<uint8_t> dir(bytes);
	if (!in.Read(at, dir.data(), dir.size())) return bad("the file cannot be read");
	std::set<std::string> names;
	size_t p = 0;
	for (uint32_t i = 0; i < count; i++) {
		if (dir.size() - p < 46 || std::memcmp(&dir[p], "PK\1\2", 4) != 0) return bad("its list of contents is damaged");
		const uint8_t *c = &dir[p];
		const uint32_t flags = U16(c + 8), method = U16(c + 10), packed = U32(c + 20), nl = U16(c + 28), xl = U16(c + 30), cl = U16(c + 32);
		Entry n;
		n.crc = U32(c + 16);
		n.size = U32(c + 24);
		n.from = U32(c + 42);
		if (dir.size() - p - 46 < (size_t)nl + xl + cl) return bad("its list of contents is damaged");
		n.name.assign((const char *)c + 46, nl);
		p += 46 + (size_t)nl + xl + cl;
		if (!GoodName(n.name, n.w, n.h) && plant != kPlantNames) return bad("it holds something that does not belong into an HD pack (" + Shown(n.name) + ")", Pack::NotAPack);
		if (flags & 1) return bad("it is locked with a password", Pack::NotAPack);
		if ((method || packed != n.size) && plant != kPlantMethod) return bad("its files are compressed. An HD pack is a ZIP without compression", Pack::NotAPack);
		if (n.size == 0xffffffffu || n.from == 0xffffffffu || U16(c + 34)) return bad("it is a kind of ZIP this program does not read (Zip64)", Pack::NotAPack);
		if (flags & ~0x0806u) return bad("it is a kind of ZIP this program does not read", Pack::NotAPack);
		if (!names.insert(n.name).second && plant != kPlantTwice) return bad("it holds one name twice (" + Shown(n.name) + ")");
		if (!n.size || n.size > (n.Picture() ? kMostPicture : (uint32_t)pb::housing::HdUi::kMost)) return bad("a file in it has an impossible size (" + Shown(n.name) + ")");
		uint8_t l[30];
		if (n.from > at || at - n.from < 30 || !in.Read(n.from, l, 30) || std::memcmp(l, "PK\3\4", 4) != 0) return bad("a file in it is not where its list says");
		std::vector<char> own(U16(l + 26));
		n.at = n.from + 30 + U16(l + 26) + U16(l + 28);
		if (n.at > at || n.size > at - n.at) return bad("a file in it is not where its list says");
		if (own.size() != nl || !in.Read(n.from + 30, (uint8_t *)own.data(), own.size()) || std::memcmp(own.data(), n.name.data(), nl) != 0 || U16(l + 6) != flags || U16(l + 8) != method ||
			U32(l + 14) != n.crc || U32(l + 18) != packed || U32(l + 22) != n.size) return bad("a file in it is not what its list says");
		list.push_back(std::move(n));
	}
	if (p != dir.size()) return bad("its list of contents is damaged");
	std::sort(list.begin(), list.end(), [](const Entry &a, const Entry &b) { return a.from < b.from; });
	for (size_t i = 1; i < list.size(); i++)
		if (list[i].from < list[i - 1].at + list[i - 1].size && plant != kPlantOverlap) return bad("two files in it lie over each other");
	// (the small pictures and what the large ones need to be used at all: last of all it gets its name)
	auto ui = std::find_if(list.begin(), list.end(), [](const Entry &n) { return !n.Picture(); });
	if (ui == list.end()) return bad("the file hdui is not in it", Pack::NotAPack);
	std::rotate(ui, ui + 1, list.end());
	return Pack::Done;
}

// the size a JPEG says it has, before anybody makes room for it
bool JpegIs(const uint8_t *p, size_t n, uint64_t w, uint64_t h)
{
	if (n < 4 || p[0] != 0xff || p[1] != 0xd8) return false;
	for (size_t i = 2; i + 4 <= n;) {
		if (p[i] != 0xff) return false;
		const int m = p[i + 1];
		if (m == 0xff) { i++; continue; }
		const size_t len = (size_t)p[i + 2] << 8 | p[i + 3];
		if (len < 2 || len > n - i - 2 || m == 0xda || m == 0xd9) return false;
		if (m >= 0xc0 && m <= 0xcf && m != 0xc4 && m != 0xc8 && m != 0xcc)
			return len >= 8 && ((uint64_t)p[i + 5] << 8 | p[i + 6]) == h && ((uint64_t)p[i + 7] << 8 | p[i + 8]) == w;
		i += 2 + len;
	}
	return false;
}

bool ReadAll(const fs::path &p, std::vector<uint8_t> &v)
{
	std::ifstream f(p, std::ios::binary | std::ios::ate);
	const std::streamoff n = f ? (std::streamoff)f.tellg() : -1;
	if (n < 0 || n > (std::streamoff)pb::housing::HdUi::kMost) return false;
	v.resize((size_t)n);
	f.seekg(0);
	return !!f.read((char *)v.data(), n);
}

// every picture of the unpacked file is opened as the game would
bool PictureOpens(const fs::path &file, const Entry &n)
{
	std::vector<uint8_t> v;
	if (!ReadAll(file, v) || v.size() < 44) return false;
	const uint64_t w = U32(&v[12]), h = U32(&v[16]), z = U32(&v[20]), jpeg = U32(&v[32]);
	if (w != (uint64_t)n.w || h != (uint64_t)n.h || z < 1 || z > 8 || w * h * z * z > kMostPixels || jpeg > v.size() - 44 || !JpegIs(&v[44], (size_t)jpeg, w * z, h * z)) return false;
	pb::housing::HdUi::Big b;
	int scale = 0;
	return pb::housing::HdUi::Load(file.u8string(), n.name.substr(7), n.w, n.h, b, scale);
}
bool UiOpens(const fs::path &file, const std::function<bool()> &on)
{
	std::vector<uint8_t> v;
	if (!ReadAll(file, v) || v.size() < 24) return false;
	const uint64_t count = U32(&v[12]);
	uint64_t all = 0;
	if (count < 1 || count > 4096 || 24 + count * 28 > v.size()) return false;
	for (uint64_t i = 0; i < count; i++) {                      // (what the reader will make room for, before it does)
		const uint8_t *r = &v[(size_t)(24 + i * 28)];
		const uint64_t w = U32(r), h = U32(r + 4), z = U32(r + 8);
		if (w < 1 || h < 1 || w > 2048 || h > 2048 || z < 1 || z > 8 || w * h * z * z > kMostPixels || (all += w * h) > kMostPixels) return false;
	}
	const std::vector<uint8_t> copy = v;
	std::string why;
	const auto ui = pb::housing::HdUi::Open(std::move(v), why);
	if (!ui) return false;
	for (size_t i = 0; i < ui->Count(); i++) {
		const auto &e = ui->At((int)i);
		pb::housing::HdUi::Big b;
		if (!on()) return true;                                 // (stopped: the caller sees that itself)
		if (!JpegIs(&copy[e.jpeg], e.jpegSize, (uint64_t)e.w * (uint64_t)e.scale, (uint64_t)e.h * (uint64_t)e.scale) || !ui->Get((int)i, b)) return false;
	}
	return true;
}

fs::path NewOf(const fs::path &f) { return f / "hdpack.new"; }
fs::path OldOf(const fs::path &f) { return f / "hdpack.old"; }
fs::path MarkOf(const fs::path &f) { return NewOf(f) / "whole"; }   // everything in hdpack.new is whole and is on its way to its names

// (a picture that is just being read, or a virus scanner, holds a file for a moment on Windows)
bool There(const fs::path &p) { std::error_code ec; return fs::exists(fs::symlink_status(p, ec)); }
bool Move(const fs::path &from, const fs::path &to)
{
	std::error_code ec;
	for (int i = 0; i < 40; i++) {
		fs::rename(from, to, ec);
		if (!ec) return true;
		if (!There(from)) return false;
		std::this_thread::sleep_for(std::chrono::milliseconds(50));
	}
	return false;
}

std::vector<std::string> NamesIn(const fs::path &folder)   // only those that can come from a pack, "hdui" last
{
	std::vector<std::string> v;
	std::error_code ec;
	for (fs::directory_iterator it(folder / "hdpics", ec), end; !ec && it != end; it.increment(ec)) {
		const std::string n = "hdpics/" + it->path().filename().u8string();
		int w, h;
		if (GoodName(n, w, h)) v.push_back(n);
	}
	std::sort(v.begin(), v.end());
	if (There(folder / "hdui")) v.push_back("hdui");
	return v;
}

void PutBack(const fs::path &folder)
{
	std::error_code ec;
	fs::remove(MarkOf(folder), ec);
	for (const std::string &n : NamesIn(OldOf(folder))) {
		fs::remove(folder / n, ec);
		Move(OldOf(folder) / n, folder / n);
	}
}

// the unpacked files get their names, one after the other
bool Name(const fs::path &folder, const PackHooks &h)
{
	std::error_code ec;
	fs::create_directories(folder / "hdpics", ec);
	fs::create_directories(OldOf(folder) / "hdpics", ec);
	int i = 0;
	std::vector<std::string> fresh;                             // names nothing was at before
	for (const std::string &n : NamesIn(NewOf(folder))) {
		if (i == h.dieMove) std::_Exit(77);
		const fs::path to = folder / n, old = OldOf(folder) / n;
		const bool was = There(to);
		if (!was && !There(old)) fresh.push_back(n);
		if (i++ == h.failMove || (was && !Move(to, old)) || !Move(NewOf(folder) / n, to)) {
			fs::remove(MarkOf(folder), ec);
			for (const std::string &f : fresh) fs::remove(folder / f, ec);
			PutBack(folder);
			return false;
		}
	}
	fs::remove_all(OldOf(folder), ec);                          // (this one first: a kill between the two is then a finished pack all the same)
	fs::remove_all(NewOf(folder), ec);
	return true;
}

void Clean(const fs::path &folder)
{
	std::error_code ec;
	fs::remove_all(NewOf(folder), ec);
	fs::remove(OldOf(folder) / "hdpics", ec);                   // (only when it is empty: what could not be put back is not thrown away)
	fs::remove(OldOf(folder), ec);
	fs::remove(folder / "hdpics", ec);                          // (the same)
}

} // namespace

bool PackLooksRight(const fs::path &file, std::string *why)
{
	std::string own;
	Source in(file);
	std::vector<Entry> list;
	return ReadList(in, list, why ? *why : own) == Pack::Done;
}

void FinishPack(const fs::path &folder)
{
	if (!There(NewOf(folder)) && !There(OldOf(folder))) return;
	if (There(MarkOf(folder))) {
		if (Name(folder, PackHooks())) return;
	} else PutBack(folder);
	Clean(folder);
}

Pack LoadPack(const fs::path &file, const fs::path &folder, const std::function<bool(PackStage, uint64_t, uint64_t)> &progress, std::string *whyOut, Receipt *receipt, const PackHooks *hooks)
{
	static const PackHooks none;
	const PackHooks &h = hooks ? *hooks : none;
	std::string own;
	std::string &why = whyOut ? *whyOut : own;
	std::error_code ec;
	if (receipt) *receipt = Receipt();
	try {
		const Receipt stamp = ReceiptOf(file);
		Source in(file);
		std::vector<Entry> list;
		const Pack read = ReadList(in, list, why, h.plant);
		if (read != Pack::Done) return read;
		uint64_t total = 0, done = 0;
		for (const Entry &n : list) total += n.size;
		FinishPack(folder);
		auto end = [&](Pack p, const std::string &t) { Clean(folder); why = t; return p; };
		fs::create_directories(folder, ec);
		uint64_t room = h.room;
		if (room == ~0ull) {
			const fs::space_info s = fs::space(folder, ec);
			room = ec ? ~0ull : (uint64_t)s.available;
		}
		if (room < total + kSpare && h.plant != kPlantRoom)
			return end(Pack::NoRoom, "there is not enough free space: they need " + std::to_string((total + kSpare + 999999) / 1000000) + " MB, " + std::to_string(room / 1000000) + " MB are free");
		if (There(OldOf(folder))) return end(Pack::CannotWrite, "a file of an earlier pack is in use. Start the game again first");
		const fs::path to = h.plant == kPlantStraight ? folder : NewOf(folder);   // (planted: without the temporary names)
		fs::create_directories(to / "hdpics", ec);
		if (ec) return end(Pack::CannotWrite, "nothing can be written into the game's own folder");
		std::vector<uint8_t> b(256 << 10);
		for (const Entry &n : list) {
			std::ofstream out(to / n.name, std::ios::binary | std::ios::trunc);
			uint32_t crc = (uint32_t)crc32(0, nullptr, 0);
			for (uint32_t got = 0; got < n.size;) {
				const uint32_t k = std::min<uint32_t>((uint32_t)b.size(), n.size - got);
				if (!progress(PackStage::Unpacking, done, total)) { out.close(); return end(Pack::Stopped, "stopped"); }
				if (!in.Read(n.at + got, b.data(), k)) { out.close(); return end(Pack::Damaged, "the file cannot be read to its end"); }
				crc = (uint32_t)crc32(crc, b.data(), k);
				if (done + k > h.failAt || !out.write((const char *)b.data(), k)) { out.close(); return end(Pack::CannotWrite, "the drive is full, or it does not allow writing"); }
				got += k;
				done += k;
			}
			out.close();
			if (!out) return end(Pack::CannotWrite, "the drive is full, or it does not allow writing");
			if (crc != n.crc && h.plant != kPlantCrc) return end(Pack::Damaged, "a file in it is damaged (" + Shown(n.name) + ")");
		}
		done = 0;
		bool go = true;
		for (const Entry &n : list) {
			auto on = [&] { return go = go && progress(PackStage::Checking, done, total); };
			if (!on()) return end(Pack::Stopped, "stopped");
			const bool opens = n.Picture() ? PictureOpens(to / n.name, n) : UiOpens(to / n.name, on);
			if (!go) return end(Pack::Stopped, "stopped");
			if (!opens && h.plant != kPlantOpen) return end(Pack::Damaged, "a picture in it cannot be used (" + Shown(n.name) + ")");
			done += n.size;
		}
		if (h.plant != kPlantStraight) {
			std::ofstream mark(MarkOf(folder));
			mark << "The files here are whole and get their names now.\n";
			mark.close();
			if (!mark) return end(Pack::CannotWrite, "the drive is full, or it does not allow writing");
			if (!Name(folder, h)) return end(Pack::CannotWrite, "a file that is to be replaced is in use");
		}
		progress(PackStage::Checking, total, total);
		if (receipt) {
			*receipt = stamp;
			receipt->whole = true;
		}
		why.clear();
		return Pack::Done;
	} catch (const std::exception &) {                          // (no memory, a drive that went away)
		if (!There(MarkOf(folder))) Clean(folder);
		why = "there was not enough memory, or the drive could not be reached";
		return Pack::CannotWrite;
	}
}

std::vector<fs::path> PacksIn(const fs::path &folder)
{
	std::vector<fs::path> v;
	std::error_code ec;
	for (fs::directory_iterator it(folder, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec)) {
		std::string x = it->path().extension().u8string();
		for (char &c : x) c = (char)SDL_tolower(c);
		std::error_code e;
		if (x == ".zip" && it->is_regular_file(e) && !e) v.push_back(it->path());
	}
	std::sort(v.begin(), v.end());
	return v;
}

} // namespace pbapp
