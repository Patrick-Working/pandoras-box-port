// first_start.cpp -- ISO1 (first_start.h, docs/PORT_RELEASE.md)
#include "first_start.h"
#include "android_calls.h"
#include "pb/iso.h"

#include <SDL3/SDL.h>
#include <zlib.h>

#include <algorithm>
#include <fstream>
#include <memory>

namespace pbapp {
namespace fs = std::filesystem;
namespace {

std::string Upper(std::string s)
{
	for (char &c : s) if (c >= 'a' && c <= 'z') c = (char)(c - 32);
	return s;
}

// files of the disc the port has no use for: the original's disc check, 16-bit and 32-bit
bool Useless(const std::string &name)
{
	const std::string n = Upper(name);
	return n == "DRVMGT.DLL" || n == "CLCD16.DLL" || n == "CLCD32.DLL" || n == "DPLAYERX.DLL" || n == "SECDRV.SYS";
}

// PUN1: the licence text (the French disc's has another name) lies in the disc's root
bool IsLicence(const std::string &name)
{
	const std::string n = Upper(name);
	return n == "EULA.RTF" || n == "CLUF.RTF";
}

// how many folders deep the game's files lie (DATA\PANDORA.EXE: 1; in the root: 0) or -1. The big files must be there too
int GameDepth(const pb::IsoImage &iso, std::vector<std::string> &folder)
{
	auto has = [&](const std::vector<std::string> &dir, const char *name) {
		for (const auto &f : iso.Files())
			if (f.path.size() == dir.size() + 1 && std::equal(dir.begin(), dir.end(), f.path.begin()) && Upper(f.path.back()) == name) return true;
		return false;
	};
	for (const auto &f : iso.Files()) {
		if (f.path.size() > 2 || Upper(f.path.back()) != "PANDORA.EXE") continue;
		folder.assign(f.path.begin(), f.path.end() - 1);
		if (has(folder, "PANDORA.ROF") && has(folder, "SCREENS.ROF") && has(folder, "PANDORA.EUL")) return (int)folder.size();
	}
	return -1;
}

const char *const kNotGame = "there is no Pandora's Box disc in it";

bool IsDocument(const fs::path &p) { return p.u8string().compare(0, 10, "content://") == 0; }

// ISO2: which file it is that is read now
void StampOf(const fs::path &image, Receipt &r)
{
	std::error_code ec;
	r.image = image;
	if (IsDocument(image)) {
		SDL_IOStream *s = SDL_IOFromFile(image.u8string().c_str(), "rb");
		r.bytes = s ? (uint64_t)std::max<Sint64>(0, SDL_GetIOSize(s)) : 0;
		if (s) SDL_CloseIO(s);
		return;
	}
	const fs::path whole = fs::absolute(image, ec);
	if (!ec) r.image = whole;
	r.bytes = fs::file_size(image, ec);
	if (ec) r.bytes = 0;
	const auto t = fs::last_write_time(image, ec);
	r.time = ec ? 0 : (int64_t)t.time_since_epoch().count();
}

// AND1: the image by its path, or by the address Android's file picker gives (content://...), read through the descriptor behind it
bool OpenImage(pb::IsoImage &iso, const fs::path &image, std::string *why)
{
	const std::string name = image.u8string();
	if (!IsDocument(image)) return iso.Open(image, why);
	SDL_IOStream *s = SDL_IOFromFile(name.c_str(), "rb");
	std::shared_ptr<SDL_IOStream> in(s, [](SDL_IOStream *p) { if (p) SDL_CloseIO(p); });
	const Sint64 bytes = s ? SDL_GetIOSize(s) : -1;
	// (a file that lies in a cloud may come as a stream: no size, no way back)
	if (!s || bytes < 0 || SDL_SeekIO(s, 0, SDL_IO_SEEK_SET) != 0) {
		if (why) *why = "the file cannot be read from where it lies. Copy it to this device first (for example into Downloads)";
		return false;
	}
	return iso.Open([in](uint64_t at, uint8_t *to, size_t n) {
		if (SDL_SeekIO(in.get(), (Sint64)at, SDL_IO_SEEK_SET) != (Sint64)at) return false;
		for (size_t got = 0; got < n;) {
			const size_t k = SDL_ReadIO(in.get(), to + got, n - got);
			if (!k) return false;
			got += k;
		}
		return true;
	}, (uint64_t)bytes, why);
}

} // namespace

Receipt ReceiptOf(const fs::path &file)
{
	Receipt r;
	StampOf(file, r);
	return r;
}

bool ImageHoldsGame(const fs::path &image, std::string *why)
{
	pb::IsoImage iso;
	std::vector<std::string> folder;
	if (!OpenImage(iso, image, why)) return false;
	if (GameDepth(iso, folder) >= 0) return true;
	if (why) *why = kNotGame;
	return false;
}

Copy CopyFromImage(const fs::path &image, const fs::path &target, const std::function<bool(uint64_t, uint64_t)> &progress, std::string *why, const CopyHooks *hooks)
{
	std::string own;
	std::string &reason = why ? *why : own;
	static const CopyHooks none;
	const CopyHooks &h = hooks ? *hooks : none;
	Receipt receipt;
	if (h.receipt) *h.receipt = Receipt();
	StampOf(image, receipt);
	pb::IsoImage iso;
	if (!OpenImage(iso, image, &reason)) return Copy::Damaged;
	std::vector<std::string> folder;
	const int depth = GameDepth(iso, folder);
	if (depth < 0) {
		reason = kNotGame;
		return Copy::NotTheGame;
	}
	std::vector<const pb::IsoImage::File *> list;
	const pb::IsoImage::File *last = nullptr;
	uint64_t total = 0, done = 0;
	for (const auto &f : iso.Files()) {
		if (depth && f.path.size() == 1 && IsLicence(f.path.back())) {
			total += f.size;
			list.push_back(&f);
			continue;
		}
		if ((int)f.path.size() <= depth || !std::equal(folder.begin(), folder.end(), f.path.begin())) continue;
		if ((int)f.path.size() == depth + 1 && Useless(f.path.back())) continue;
		total += f.size;
		if ((int)f.path.size() == depth + 1 && Upper(f.path.back()) == "PANDORA.EXE") last = &f;
		else list.push_back(&f);
	}
	list.push_back(last);

	std::error_code ec;
	std::vector<fs::path> made, folders;   // what this call has written, to take it away again
	auto folderFor = [&](const fs::path &p) {
		std::vector<fs::path> missing;
		for (fs::path q = p; !q.empty() && !fs::exists(q, ec); q = q.parent_path()) missing.push_back(q);
		for (auto it = missing.rbegin(); it != missing.rend(); ++it) {
			if (!fs::create_directory(*it, ec) && !fs::is_directory(*it, ec)) return false;
			folders.push_back(*it);
		}
		return fs::is_directory(p, ec);
	};
	auto undo = [&](Copy result, const std::string &t) {
		std::error_code e;
		for (const fs::path &p : made) fs::remove(p, e);
		for (auto it = folders.rbegin(); it != folders.rend(); ++it) fs::remove(*it, e);   // (only an empty folder goes)
		reason = t;
		return result;
	};
	if (!folderFor(target / "DATA")) return undo(Copy::CannotWrite, "the folder cannot be made");
	fs::space_info room = fs::space(target, ec);
	if (h.room != ~0ull) { room.available = h.room; ec.clear(); }
	if (!ec && room.available < total + (16u << 20)) return undo(Copy::NoRoom, "the drive needs " + std::to_string((total >> 20) + 16) + " MB of free space");

	std::vector<uint32_t> sums;              // (of what the image gave, in the order of `made`)
	for (const pb::IsoImage::File *f : list) {
		const bool beside = depth && f->path.size() == 1;   // (the licence text: beside DATA, as on the disc)
		fs::path to = beside ? target : target / "DATA";
		for (size_t i = beside ? 0 : (size_t)depth; i < f->path.size(); i++) to /= f->path[i];
		if (!folderFor(to.parent_path())) return undo(Copy::CannotWrite, "a folder cannot be made");
		fs::path as = to;
		if (f == last) as += ".new";
		made.push_back(as);
		std::ofstream out(as, std::ios::binary | std::ios::trunc);
		bool stopped = false, bad = !out;
		uLong sum = crc32(0, nullptr, 0);
		const bool whole = !bad && iso.Read(*f, [&](const uint8_t *p, size_t n) {
			sum = crc32(sum, p, (uInt)n);
			if (done + n > h.failAt || !out.write((const char *)p, (std::streamsize)n)) { bad = true; return false; }
			done += n;
			if (progress && !progress(done, total)) { stopped = true; return false; }
			return true;
		});
		out.close();
		if (stopped) return undo(Copy::Stopped, "stopped");
		if (bad || (whole && !out)) return undo(Copy::CannotWrite, "a file cannot be written: " + f->path.back());
		if (!whole) return undo(Copy::Damaged, "the image cannot be read at " + f->path.back());
		sums.push_back((uint32_t)sum);
	}
	if (h.written) h.written();
	// ISO2: everything once more from the drive, against what the image gave
	std::vector<char> piece(1 << 20);
	uint64_t again = 0;
	for (size_t i = 0; i < list.size(); i++) {
		std::ifstream in(made[i], std::ios::binary);
		uLong sum = crc32(0, nullptr, 0);
		uint64_t n = 0;
		while (in) {
			in.read(piece.data(), (std::streamsize)piece.size());
			const std::streamsize k = in.gcount();
			if (k <= 0) break;
			sum = crc32(sum, (const Bytef *)piece.data(), (uInt)k);
			n += (uint64_t)k;
			again += (uint64_t)k;
			if (h.compared && !h.compared(std::min(again, total), total)) {
				in.close();
				return undo(Copy::Stopped, "stopped");
			}
		}
		in.close();
		if (h.plant != 1 && (n != list[i]->size || (uint32_t)sum != sums[i])) return undo(Copy::CannotWrite, "a file was not kept as it was written: " + list[i]->path.back());
	}
	if (h.check && !h.check(target / "DATA", &reason)) return undo(Copy::NotTheGame, std::string(reason));
	const fs::path as = made.back();
	fs::path to = as;
	to.replace_extension();                                      // (PANDORA.EXE.new)
	fs::rename(as, to, ec);
	if (ec) return undo(Copy::CannotWrite, "a file cannot be written: " + last->path.back());
	receipt.whole = true;
	if (h.receipt) *h.receipt = receipt;
	return Copy::Done;
}

bool LooksLikeTheGame(const fs::path &data, std::string *why)
{
	// an archive's table (pb/rof.h): count, length of the names, entries of 20 bytes, names; everything inside the file
	auto archive = [&](const char *name) {
		std::error_code ec;
		const uint64_t bytes = fs::file_size(data / name, ec);
		std::ifstream in(data / name, std::ios::binary);
		auto number = [](const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; };
		uint8_t head[8];
		if (ec || !in.read((char *)head, 8)) return false;
		const uint32_t count = number(head), names = number(head + 4);
		if (!count || count > 4096 || !names || names > (1u << 20) || 8ull + count * 20ull + names > bytes) return false;
		std::vector<uint8_t> table(count * 20u + names);
		if (!in.read((char *)table.data(), (std::streamsize)table.size()) || table.back()) return false;
		for (uint32_t i = 0; i < count; i++) {
			const uint8_t *p = &table[i * 20u];
			if ((uint64_t)number(p) + number(p + 4) > bytes || number(p + 16) >= names) return false;
		}
		return true;
	};
	std::ifstream program(data / "PANDORA.EUL", std::ios::binary);
	char mz[2] = {0, 0};
	program.read(mz, 2);
	if (archive("PANDORA.ROF") && archive("SCREENS.ROF") && mz[0] == 'M' && mz[1] == 'Z') return true;
	if (why) *why = "the files in it have the right names, but they are not the game's";
	return false;
}

bool CanDelete(const Receipt &r)
{
	if (!r.whole || r.image.empty()) return false;
	if (IsDocument(r.image)) {
#ifdef __ANDROID__
		return android::CanDelete(r.image.u8string());
#else
		return false;
#endif
	}
	std::error_code ec;
	const fs::file_status s = fs::symlink_status(r.image, ec);
	return !ec && fs::is_regular_file(s) && (s.permissions() & fs::perms::owner_write) != fs::perms::none;
}

bool DeleteImage(const Receipt &r, std::string *why)
{
	std::string own;
	std::string &reason = why ? *why : own;
	if (!CanDelete(r)) { reason = "this program may not delete it"; return false; }
#ifdef __ANDROID__
	if (IsDocument(r.image)) {
		if (android::Delete(r.image.u8string())) return true;
		reason = "Android did not allow it";
		return false;
	}
#endif
	Receipt now;
	StampOf(r.image, now);
	if (!r.blind && (now.bytes != r.bytes || now.time != r.time)) { reason = "the file has been changed in the meantime"; return false; }
	std::error_code ec;
	if (fs::remove(r.image, ec) && !ec) return true;
	reason = "the system did not allow it";
	return false;
}

std::string ImageName(const fs::path &image)
{
#ifdef __ANDROID__
	if (IsDocument(image)) {
		const std::string n = android::Name(image.u8string());
		return n.empty() ? "The Chosen File" : n;
	}
#endif
	return image.filename().u8string();
}

std::vector<fs::path> ImagesIn(const fs::path &folder)
{
	std::vector<fs::path> v;
	std::error_code ec;
	for (fs::directory_iterator it(folder, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec)) {
		std::error_code e;
		const std::string x = Upper(it->path().extension().u8string());
		if ((x == ".ISO" || x == ".BIN" || x == ".IMG") && it->is_regular_file(e) && !e) v.push_back(it->path());
	}
	std::sort(v.begin(), v.end());
	return v;
}

} // namespace pbapp
