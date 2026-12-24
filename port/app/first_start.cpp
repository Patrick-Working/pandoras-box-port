// first_start.cpp -- ISO1 (first_start.h, docs/PORT_RELEASE.md)
#include "first_start.h"
#include "pb/iso.h"
#include "pb/sdl_backend.h"

#include <SDL3/SDL.h>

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

// AND1: the image by its path, or by the address Android's file picker gives (content://...), read through the descriptor behind it
bool OpenImage(pb::IsoImage &iso, const fs::path &image, std::string *why)
{
	const std::string name = image.u8string();
	if (name.compare(0, 10, "content://")) return iso.Open(image, why);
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

bool ImageHoldsGame(const fs::path &image, std::string *why)
{
	pb::IsoImage iso;
	std::vector<std::string> folder;
	if (!OpenImage(iso, image, why)) return false;
	if (GameDepth(iso, folder) >= 0) return true;
	if (why) *why = kNotGame;
	return false;
}

Copy CopyFromImage(const fs::path &image, const fs::path &target, const std::function<bool(uint64_t, uint64_t)> &progress, std::string *why)
{
	std::string own;
	std::string &reason = why ? *why : own;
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
	const fs::space_info room = fs::space(target, ec);
	if (!ec && room.available < total + (16u << 20)) return undo(Copy::NoRoom, "the drive needs " + std::to_string((total >> 20) + 16) + " MB of free space");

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
		const bool whole = !bad && iso.Read(*f, [&](const uint8_t *p, size_t n) {
			if (!out.write((const char *)p, (std::streamsize)n)) { bad = true; return false; }
			done += n;
			if (progress && !progress(done, total)) { stopped = true; return false; }
			return true;
		});
		out.close();
		if (stopped) return undo(Copy::Stopped, "stopped");
		if (bad || (whole && !out)) return undo(Copy::CannotWrite, "a file cannot be written: " + f->path.back());
		if (!whole) return undo(Copy::Damaged, "the image cannot be read at " + f->path.back());
		if (f == last) {
			fs::rename(as, to, ec);
			if (ec) return undo(Copy::CannotWrite, "a file cannot be written: " + f->path.back());
		}
	}
	return Copy::Done;
}

Copy CopyWithWindow(const fs::path &image, const fs::path &target, std::string *why)
{
	if (!pbsdl::CanShowWindows()) return CopyFromImage(image, target, nullptr, why);
	const int w = 520, h = 120;
	SDL_Window *window = nullptr;
	SDL_Renderer *r = nullptr;
	SDL_WindowFlags flags = SDL_WINDOW_HIGH_PIXEL_DENSITY;
#ifdef __ANDROID__   // AND1: coming back from the file picker the activity's surface may take a moment
	flags |= SDL_WINDOW_FULLSCREEN;
	for (int i = 0; i < 100 && !(window = SDL_CreateWindow("Pandora's Box", w, h, flags)); i++) {
		SDL_PumpEvents();
		SDL_Delay(50);
	}
	if (window && !(r = SDL_CreateRenderer(window, nullptr))) SDL_DestroyWindow(window);
	if (!r) return CopyFromImage(image, target, nullptr, why);
#else
	if (!SDL_CreateWindowAndRenderer("Pandora's Box", w, h, flags, &window, &r)) return CopyFromImage(image, target, nullptr, why);
#endif
	SDL_SetRenderLogicalPresentation(r, w, h, SDL_LOGICAL_PRESENTATION_LETTERBOX);
	uint64_t shown = 0;
	const Copy c = CopyFromImage(image, target, [&](uint64_t done, uint64_t total) {
		SDL_Event e;
		while (SDL_PollEvent(&e))
			if (e.type == SDL_EVENT_QUIT || e.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED || (e.type == SDL_EVENT_KEY_DOWN && e.key.scancode == SDL_SCANCODE_AC_BACK)) return false;
		const uint64_t now = SDL_GetTicks();
		if (shown && now - shown < 40 && done < total) return true;
		shown = now ? now : 1;
		const float part = total ? (float)((double)done / (double)total) : 1;
		SDL_SetRenderDrawColor(r, 40, 18, 10, 255);
		SDL_RenderClear(r);
		SDL_SetRenderDrawColor(r, 240, 190, 120, 255);
		SDL_RenderDebugText(r, 24, 28, "Copying the game's files from your disc image.");
		SDL_RenderDebugText(r, 24, 44, "This is done only once.");
		const SDL_FRect frame{24, 72, w - 48, 20}, bar{27, 75, (w - 54) * part, 14};
		SDL_RenderRect(r, &frame);
		SDL_SetRenderDrawColor(r, 214, 120, 40, 255);
		SDL_RenderFillRect(r, &bar);
		SDL_RenderPresent(r);
		return true;
	}, why);
	SDL_DestroyRenderer(r);
	SDL_DestroyWindow(window);
	SDL_PumpEvents();
	SDL_FlushEvents(SDL_EVENT_FIRST, SDL_EVENT_LAST);   // (closing the only window asks the program to quit: not the game that starts now)
	return c;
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

fs::path AskForImage(const std::string &text)
{
	if (!pbsdl::CanShowWindows()) return {};
	const SDL_MessageBoxButtonData buttons[] = {{SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 1, "Choose ISO..."}, {SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, "Quit"}};
	SDL_MessageBoxData box{};
	box.flags = SDL_MESSAGEBOX_INFORMATION;
	box.title = "Pandora's Box";
	box.message = text.c_str();
	box.numbuttons = 2;
	box.buttons = buttons;
	int pressed = 0;
	if (!SDL_ShowMessageBox(&box, &pressed) || pressed != 1) return {};
	struct Answer { SDL_Mutex *lock; bool there; std::string file; } answer{SDL_CreateMutex(), false, ""};
#ifdef __ANDROID__   // AND1: the picker knows kinds of files, not endings: a filter would grey out images it has no kind for
	const SDL_DialogFileFilter *filter = nullptr;
	const int filters = 0;
#else
	const SDL_DialogFileFilter filter[] = {{"Disc images", "iso;bin;img"}, {"All files", "*"}};
	const int filters = 2;
#endif
	SDL_ShowOpenFileDialog([](void *to, const char *const *files, int) {   // (from another thread, perhaps)
		Answer &a = *(Answer *)to;
		SDL_LockMutex(a.lock);
		if (files && files[0]) a.file = files[0];
		a.there = true;
		SDL_UnlockMutex(a.lock);
	}, &answer, nullptr, filter, filters, nullptr, false);
	for (bool there = false; !there;) {
		SDL_PumpEvents();
		SDL_Delay(15);
		SDL_LockMutex(answer.lock);
		there = answer.there;
		SDL_UnlockMutex(answer.lock);
	}
	SDL_DestroyMutex(answer.lock);
#ifdef __ANDROID__   // AND1: Back in the picker asks again; only "Quit" ends the program
	if (answer.file.empty()) return AskForImage(text);
#endif
	return fs::u8path(answer.file);
}

} // namespace pbapp
