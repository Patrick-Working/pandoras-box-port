// game_app.cpp -- APP1 (game_app.h, docs/PORT_APP.md)
#include "game_app.h"

#include "pb/cursors.h"
#include "pb/housing.h"
#include "first_start.h"
#include "hd_work.h"
#include "hd_pack.h"
#include "start_flow.h"
#include "pb/font.h"
#include "pb/game_files.h"
#include "pb/hdui.h"
#include "pb/os_files.h"
#include "pb/sdl_audio.h"
#include "pb/session_end.h"
#include "pb/start_picture.h"
#include "pb/story.h"
#include "pb/strings.h"
#include "pb/test_log.h"
#include "pb/ui.h"
#include "pb/video_library.h"
#include "pb/wave_pack.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <fstream>
#include <thread>
#include <vector>

namespace pbapp {

namespace fs = std::filesystem;
using namespace pbwin;

const char *const kVersion = "0.5.3";

namespace {

const char *const kTitle = "Pandora's Box";
// WinMain's idle pass is Sleep(2) + IdleTick 0x441910; Windows 98's Sleep(2) took a timer tick. Waiting for the next event at most this
// long keeps the same work without burning a core
const uint32_t kIdleWaitMs = 4;
const char *const kOwnMark = "unpacked_by_pb_game.txt";   // OGG1: in a folder whose files the port has unpacked itself

void MarkOwn(const fs::path &folder) { std::ofstream(folder / kOwnMark) << "The files here were unpacked from a disc image by pb_game. It may make its sound files smaller.\n"; }

struct Args {
	std::string data, user, iso, hdpack;
	bool fullscreen = false, help = false, version = false, test = false;
	std::string view, labels, hd;                       // WID2: "" = as kept in pb_port.ini
	std::string error;
};

Args Parse(int argc, char **argv)
{
	Args a;
	for (int i = 1; i < argc && a.error.empty(); i++) {
		std::string s = argv[i];
		if (s == "--data" || s == "--user" || s == "--iso") {
			if (i + 1 >= argc) a.error = s + (s == "--iso" ? " needs a file" : " needs a folder");
			else (s == "--data" ? a.data : s == "--user" ? a.user : a.iso) = argv[++i];
		} else if (s == "--hdpack") {                          // PACK1
			if (i + 1 >= argc) a.error = s + " needs a file";
			else a.hdpack = argv[++i];
		} else if (s == "--view" || s == "--labels" || s == "--hd") {
			const bool view = s == "--view";
			const std::string v = i + 1 < argc ? argv[++i] : "";
			if (v != (view ? "original" : "on") && v != (view ? "wide" : "off")) a.error = s + (view ? " needs original or wide" : " needs on or off");
			(view ? a.view : s == "--hd" ? a.hd : a.labels) = v;
		} else if (s == "--fullscreen") a.fullscreen = true;
		else if (s == "--test") a.test = true;
		else if (s == "--help" || s == "-h") a.help = true;
		else if (s == "--version") a.version = true;
		else a.error = "unknown option: " + s;
	}
	return a;
}

fs::path FromUtf8(const std::string &s) { return fs::u8path(s); }
std::string ToUtf8(const fs::path &p) { return p.u8string(); }

// the folder that holds PANDORA.EXE: `dir` itself or its DATA folder (the disc). Uses the root "data" (read-only).
bool HoldsGame(const fs::path &dir, fs::path &data)
{
	std::error_code ec;
	if (dir.empty() || !fs::is_directory(dir, ec)) return false;
	pb::os::SetRoot("data", dir, true);
	if (pb::os::Exists("data:\\pandora.exe")) { data = dir; return true; }
	if (!pb::os::Exists("data:\\data\\pandora.exe")) return false;
	data = pb::os::Resolve("data:\\data").path;
	return true;
}

bool Inside(const fs::path &inner, const fs::path &outer)   // is `inner` the folder `outer` or below it
{
	std::error_code ec;
	fs::path a = fs::weakly_canonical(inner, ec), b = fs::weakly_canonical(outer, ec);
	for (fs::path p = a; !p.empty(); p = p.parent_path()) {
		if (fs::equivalent(p, b, ec) && !ec) return true;
		if (p == p.parent_path()) break;
	}
	return false;
}

struct Folders { fs::path data, user, game; };   // game: the folder nothing may be written to (the disc: DATA's parent)

// ISO1 (docs/PORT_RELEASE.md): a folder found by the program itself must hold the large files too (the original's own installed folder has
// PANDORA.EXE but left them on the disc)
bool HoldsAll()
{
	return pb::os::Exists("data:\\screens.rof") && pb::os::Exists("data:\\pandora.rof") && pb::os::Exists("data:\\pandora.eul");
}

void FirstSize(bool wide, int &w, int &h);   // (below)

int FindFolders(const Args &a, Folders &out, const StartHooks *start)
{
	std::error_code ec;
	if (!a.user.empty()) out.user = FromUtf8(a.user);
	else if (char *p = SDL_GetPrefPath(nullptr, "PandorasBox")) {
		out.user = FromUtf8(p);
		SDL_free(p);
	}
	if (out.user.empty()) {
		pbsdl::ShowNotice(kTitle, "No folder for the saved games could be found. Start the program with --user FOLDER.");
		return kNoUserFolder;
	}
	std::vector<std::string> tried;
	bool found = false;
	auto attempt = [&](const fs::path &p, const char *where, bool programFolder = false, bool whole = false) {
		if (found) return;
		if (HoldsGame(p, out.data) && (pb::os::SetRoot("data", out.data, true), !whole || HoldsAll())) {
			found = true;
			out.game = programFolder ? out.data : p;   // (beside the program only DATA belongs to the game)
		}
		else tried.push_back(ToUtf8(p) + "  (" + where + ")");
	};
	if (!a.data.empty()) {
		attempt(FromUtf8(a.data), "--data");   // named: no other folder is taken instead
	} else {
		pb::os::SetRoot("user", out.user, false);
		pb::Settings ini;
		if (ini.Load("user:\\pandora.ini") && !ini.Get("DataDir").empty()) attempt(FromUtf8(ini.Get("DataDir")), "DataDir in pandora.ini");
		// ISO1: beside the program, one folder up, what an image gave earlier; then an image beside the program or one folder up; a disc
		// in a drive; then the player is asked
		std::vector<fs::path> near, targets;
		const char *b = SDL_GetBasePath();
#ifdef __ANDROID__   // AND1 (docs/PORT_ANDROID.md): nothing lies beside an app; what a killed copy left behind (no PANDORA.EXE) goes away first
		b = nullptr;
		if (fs::exists(out.user / "disc", ec) && !fs::exists(out.user / "disc" / "DATA" / "PANDORA.EXE", ec)) fs::remove_all(out.user / "disc", ec);
#endif
		if (b) {
			fs::path p = FromUtf8(b);
			if (!p.has_filename()) p = p.parent_path();   // ("C:\\x\\": its parent would be C:\\x)
			near.push_back(p);
			if (p.has_parent_path() && p.parent_path() != p) near.push_back(p.parent_path());
			targets.push_back(p / "cd");
		}
		targets.push_back(out.user / "disc");
		std::string imageNote;
		const bool windows = start || pbsdl::CanShowWindows();
		// ISO2 (docs/PORT_ISO.md): with a window everything about an image happens in it; IMAGE "": the player is asked. False: the player has quit
		auto window = [&](const fs::path &image) {
			StartOptions o;
			o.targets = targets;
			o.downloads = out.user / "download";
#ifdef __ANDROID__   // (the app's own folder that a PC sees over the cable; Android shows an app nothing of what others put into Downloads)
			if (const char *e = SDL_GetAndroidExternalStoragePath()) o.look.push_back(FromUtf8(e));
#else
			if (const char *d = SDL_GetUserFolder(SDL_FOLDER_DOWNLOADS)) o.look.push_back(FromUtf8(d));
			o.look.push_back(out.user);
#endif
			o.image = image;
			o.hooks = start;
			o.fullscreen = a.fullscreen;
			FirstSize(true, o.w, o.h);
			fs::path t;
			std::string why;
			if (RunStartWindow(o, t, &why)) MarkOwn(t), attempt(t, "copied from the disc image", false, true);
			else if (!why.empty()) pbsdl::ShowNotice(kTitle, "The window for choosing the disc image cannot be opened: " + why);
			return found;
		};
		auto copy = [&](const fs::path &image) {
			for (const fs::path &t : targets) {
				std::string why;
				const Copy c = CopyFromImage(image, t, nullptr, &why);
				if (c == Copy::Done) MarkOwn(t), attempt(t, "copied from the disc image", false, true);
				if (found) return true;
				imageNote = ToUtf8(image) + ":\n" + (why.empty() ? "the game's files are not complete in it" : why);
				if (c == Copy::Stopped || c == Copy::Damaged || c == Copy::NotTheGame) return false;   // (no room, not writable: the next folder)
			}
			return false;
		};
		if (!a.iso.empty()) {
			for (const fs::path &t : targets) attempt(t, "copied earlier", false, true);
			if (!found && windows) { if (!window(FromUtf8(a.iso))) return kNoData; }
			else if (!found && !copy(FromUtf8(a.iso))) {
				pbsdl::ShowNotice(kTitle, "The disc image cannot be used.\n\n" + imageNote);
				return kNoData;
			}
		}
		for (const fs::path &p : near) {
			attempt(p, "beside the program", true, true);
			attempt(p / "cd", "beside the program", false, true);
		}
		attempt(out.user / "disc", "copied earlier", false, true);
		for (const fs::path &p : near)
			for (const fs::path &i : found ? std::vector<fs::path>() : ImagesIn(p)) {
				std::string why;
				if (found) break;
				if (ImageHoldsGame(i, &why)) {
					if (windows) { if (!window(i)) return kNoData; }
					else if (!copy(i)) {
						pbsdl::ShowNotice(kTitle, "The disc image cannot be used.\n\n" + imageNote);
						return kNoData;
					}
				} else tried.push_back(ToUtf8(i) + "  (" + why + ")");
			}
		for (const std::string &d : found ? std::vector<std::string>() : pbsdl::DiscDrives()) attempt(FromUtf8(d), "disc drive", false, true);
		if (!found && windows && !window(fs::path())) return kNoData;   // (the player chose Quit)
	}
	if (!found) {
		std::string t = "The files of the game were not found.\n\nThe program needs the DATA folder of the Pandora's Box disc (the one with PANDORA.EXE in it). Looked in:\n";
		for (auto &s : tried) t += "  " + s + "\n";
		t += "\nPut the DATA folder or an image of the disc (ISO) beside the program, or start it with --data FOLDER or --iso FILE, or write the line DataDir=FOLDER into\n" + ToUtf8(out.user / "pandora.ini");
		pbsdl::ShowNotice(kTitle, t);
		return kNoData;
	}
	if (Inside(out.user, out.game) || Inside(out.user, out.data)) {   // (before the folder is made: nothing is ever written to the game's files)
		pbsdl::ShowNotice(kTitle, "The folder for the saved games lies inside the folder of the game's files:\n" + ToUtf8(out.user) + "\nChoose another one with --user FOLDER.");
		return kNoUserFolder;
	}
	fs::create_directories(out.user, ec);
	if (!fs::is_directory(out.user, ec)) {
		pbsdl::ShowNotice(kTitle, "The folder for the saved games cannot be made:\n" + ToUtf8(out.user));
		return kNoUserFolder;
	}
	return kOk;
}

// WID2 (docs/PORT_WIDE.md): what the port itself keeps between two starts, in a file of its own (the game's PANDORA.INI is not touched). Written
// only when an option or the menu's row changes something; without it: ORIGINAL, no names under the buttons
const char *const kPortFile = "user:\\pb_port.ini";
struct View { bool wide = false, labels = false, hd = true; };
View ReadView(const Args &a)
{
	pb::Settings ini;
	ini.Load(kPortFile);
	const std::string view = ini.Get("View"), labels = ini.Get("Labels"), hd = ini.Get("HD");
	if (!a.view.empty() && a.view != view) ini.Set("View", a.view);
	if (!a.labels.empty() && a.labels != labels) ini.Set("Labels", a.labels);
	if (!a.hd.empty() && a.hd != hd) ini.Set("HD", a.hd);
	if (ini.Get("View") != view || ini.Get("Labels") != labels || ini.Get("HD") != hd) ini.Save(kPortFile);
	View v{ini.Get("View") == "wide", ini.Get("Labels") == "on", ini.Get("HD") != "off"};
#ifdef __ANDROID__
	v.wide = true;                                             // (a phone or tablet has no other view)
#endif
	return v;
}
void Keep(const char *key, bool on)
{
	pb::Settings ini;
	ini.Load(kPortFile);
	ini.Set(key, on ? "on" : "off");
	ini.Save(kPortFile);
}
void KeepLabels(bool on) { Keep("Labels", on); }
void KeepHd(bool on) { Keep("HD", on); }

// HDU1 (docs/PORT_HDUI.md): the optional file "hdui" with the sharper pictures: in the user folder, else beside the program. A file that is not in
// order is as good as none; a line in the log says so
std::shared_ptr<const pb::housing::HdUi> FindSharp(const fs::path &user)
{
	std::vector<fs::path> where{user / "hdui"};
#ifndef __ANDROID__
	if (const char *b = SDL_GetBasePath()) where.push_back(FromUtf8(b) / "hdui");
#endif
	for (const fs::path &p : where) {
		std::error_code ec;
		if (!fs::is_regular_file(p, ec)) continue;
		std::string why = "too large";
		std::shared_ptr<pb::housing::HdUi> o;
		try {
			const uintmax_t n = fs::file_size(p, ec);
			if (!ec && n <= pb::housing::HdUi::kMost) {
				std::vector<uint8_t> v((size_t)n);
				std::ifstream f(p, std::ios::binary);
				if (f.read((char *)v.data(), (std::streamsize)n)) o = pb::housing::HdUi::Open(std::move(v), why);
				else why = "cannot be read";
			}
		} catch (const std::exception &x) { why = x.what(); }
		if (o) o->SetFolder(ToUtf8(p.parent_path() / "hdpics"));   // (HDG1: the large pictures, one file each; it need not be there)
		if (o) return o;
		SDL_Log("pb: hdui is not used: %s", why.c_str());
	}
	if (HdFileWork::AnyPicture(user)) {                        // HDP1: single pictures are there, the file not yet
		auto o = pb::housing::HdUi::Nothing();
		o->SetFolder(ToUtf8(user / "hdpics"));
		return o;
	}
	return nullptr;
}

// OGG1 (docs/PORT_AUDIO_SPACE.md): packs the sound files of the port's own unpacked copy while the game runs, slowly, one after the other. The copy
// lies in the players' folder ("disc": only the port writes there) or beside the program ("cd": only with the mark the port left when it unpacked it)
bool OwnCopy(const Folders &dir)
{
	std::error_code ec;
	const fs::path root = dir.data.parent_path();
	return fs::equivalent(root, dir.user / "disc", ec) || fs::is_regular_file(root / kOwnMark, ec);
}
struct SoundPacker {
	std::atomic<bool> stop{false};
	std::thread worker;
	explicit SoundPacker(const Folders &dir)
	{
		if (!OwnCopy(dir)) return;
		worker = std::thread([this, data = dir.data] {
			SDL_SetCurrentThreadPriority(SDL_THREAD_PRIORITY_LOW);
			for (int i = 0; i < 100 && !stop; i++) SDL_Delay(100);   // (the game starts first)
			if (stop) return;
			const Uint64 t = SDL_GetTicks();
			const pb::audio::PackCount c = pb::audio::PackFolder(data, stop);
			if (c.done || c.failed) SDL_Log("pb: %d sound files packed, %d left for later, %d MB -> %d MB, %d s", c.done, c.failed, (int)(c.before >> 20), (int)(c.after >> 20), (int)((SDL_GetTicks() - t) / 1000));
		});
	}
	~SoundPacker() { stop = true; if (worker.joinable()) worker.join(); }
};

// the window's first size: 800 x 600 (WIDE: 1280 x 720) at the desktop's scale, as large as the desktop leaves room for
void FirstSize(bool wide, int &w, int &h)
{
	const int W = wide ? 1280 : 800, H = wide ? 720 : 600;
	SDL_DisplayID d = SDL_GetPrimaryDisplay();
	double k = d ? SDL_GetDisplayContentScale(d) : 1;
	SDL_Rect r;
	if (k > 1 && d && SDL_GetDisplayUsableBounds(d, &r)) k = std::max(1.0, std::min({k, r.w * 0.95 / W, r.h * 0.9 / H}));
	else k = 1;
	w = (int)(W * k);
	h = (int)(H * k);
}

// Music_Init 0x43bb70: the folder that holds music\\Pandora.htm, as the mount table finds it ("" = not there)
std::string MusicFolder(pb::MultiDirectory &root)
{
	std::vector<std::unique_ptr<pb::MultiDirectory>> chain;
	if (!pb::OpenNested(root, "music", chain) || chain.empty()) return "";
	std::string s = chain.back()->FirstDiskDirName("Pandora.htm");
	return s.substr(0, s.rfind('\\') + 1);
}

#ifdef __ANDROID__
// AND1: the system's keyboard while a name is typed: it covers half of the game, so it comes only when the player taps the field, and goes when the field
// loses the focus. The field's place goes along, so that it is not covered.
bool g_tapped = false;   // a finger or a mouse button was lifted since the last look (one thread: the game's), and where, in window units: the
float g_tapX, g_tapY;    // game's own pointer is parked elsewhere after a tap (pb/touch.h)

void AndroidKeyboard(pbsdl::Backend &b)
{
	static unsigned screen = 0, boxes = 0;
	if (screen != (unsigned)pb::FW().current || boxes != pb::FW().modal.size()) {   // (for port/android/emu_test.py)
		screen = (unsigned)pb::FW().current;
		boxes = (unsigned)pb::FW().modal.size();
		SDL_Log("pb: screen %u boxes %u", screen, boxes);
	}
	if (const pb::housing::Housing *h = b.TheHousing()) {        // (the same: where the picture and the large buttons are, in pixels of the screen)
		static std::string last;
		const auto f = h->Frame();
		std::string now = "pb: view " + std::to_string(f.x) + " " + std::to_string(f.y) + " " + std::to_string(f.w) + " " + std::to_string(f.h);
		for (const auto *side : {&h->Places().left, &h->Places().right})
			for (const auto &p : *side) {
				double x = 0, y = 0;
				if (!p.item.grey && h->Centre(p.item.cmd, x, y)) now += std::string(" ") + pb::housing::NameOf(p.item.cmd) + "=" + std::to_string((int)x) + "," + std::to_string((int)y);
			}
		if (now != last) SDL_Log("%s", (last = now).c_str());
	}
	static bool shown = false;
	const bool tapped = g_tapped;
	g_tapped = false;
	HWND h = GetFocus();
	if (h && (WNDPROC)GetWindowLongA(h, GWL_WNDPROC) != &pb::CEditBox::SubclassProc) h = nullptr;
	if (!h || !b.Window()) {
		if (shown) b.TextInputWanted(false);
		shown = false;
		return;
	}
	if (!tapped) return;
	RECT r;
	GetWindowRect(h, &r);
	const double k = b.CursorScale();   // (frame to window units; the picture's corner is given in pixels of the window)
	const float density = SDL_GetWindowPixelDensity(b.Window());
	const SDL_Rect area{(int)(b.CurrentViewport().x / density + r.left * k), (int)(b.CurrentViewport().y / density + r.top * k), (int)((r.right - r.left) * k), (int)((r.bottom - r.top) * k)};
	if (g_tapX < area.x || g_tapX >= area.x + area.w || g_tapY < area.y || g_tapY >= area.y + area.h) return;
	SDL_SetTextInputArea(b.Window(), &area, 0);
	if (shown) b.TextInputWanted(false);   // (the player may have put it away with Back: asked for anew)
	b.TextInputWanted(shown = true);
	SDL_Log("pb: keyboard on");
}
#endif

// why no pack can be loaded now ("": it can): the phone's own work writes the same files
std::string Busy(pb::housing::HdWork *work)
{
	const auto kind = work ? work->Now().kind : pb::housing::HdWork::Idle;
	return kind == pb::housing::HdWork::Works || kind == pb::housing::HdWork::Waits ? "This device is making HD pictures at the moment. Stop that first, then load the HD pack." : "";
}

int Play(const Args &a, const Folders &dir, const AppHooks *hooks)
{
	pb::App &app = pb::TheApp();
	pb::ScreenFramework &f = pb::FW();
	pb::StringTables strings;
	pb::GameFiles files;
	pb::CursorSet cursors;

	pb::os::SetRoot("user", dir.user, false);
	pb::os::SetRoot("data", dir.data, true);
	pb::os::SetCurrentRoot("user");
	auto damaged = [&](const std::string &what) {
		pbsdl::ShowNotice(kTitle, "The game's files are not complete in\n" + ToUtf8(dir.data) + "\n\n" + what);
		return kNoData;
	};
	if (!strings.Load({"user:", "data:"}, "PANDORA.EUL")) return damaged("Missing or damaged: PANDORA.EUL or one of the four *ENU.DLL files.");
	cursors.LoadFile("data:\\PANDORA.EUL");   // (none: the system's arrow)

	pbsdl::Options opt;
	opt.cursors = &cursors;
	opt.onTerminating = [&] { app.SaveForTermination(); };
	{
		pb::Settings ini;
		if (ini.Load() && ini.GetInt("PauseInBackground", 0)) opt.pauseInBackground = true;
	}
	SoundPacker packer(dir);
	View view = ReadView(a);
	opt.wide = view.wide;
	opt.viewer = hooks ? hooks->viewer : true;
	if (!hooks || hooks->wholeScenes) {
		opt.sharpMemory = ToUtf8(dir.user / "hdahead.txt");
		opt.woodDir = ToUtf8(dir.user / "wood");
		opt.woodStamp = std::string(kVersion) + " " __DATE__ " " __TIME__;
	}
	opt.wholeScenes = hooks ? hooks->wholeScenes : 700;
#ifdef __ANDROID__   // AND1: the keyboard comes only for a name (AndroidKeyboard); the system may end an app in the background without a word: saved when it goes there
	opt.textInputAlways = false;
	struct SaveInBackground {
		static bool SDLCALL Watch(void *, SDL_Event *e)   // (sent from the game's own thread, while it asks for events)
		{
			if (e->type == SDL_EVENT_FINGER_UP) {
				int w = 0, h = 0;
				SDL_GetWindowSize(SDL_GetWindowFromID(e->tfinger.windowID), &w, &h);
				g_tapped = true;
				g_tapX = e->tfinger.x * (float)w;
				g_tapY = e->tfinger.y * (float)h;
			}
			if (e->type == SDL_EVENT_MOUSE_BUTTON_UP) g_tapped = true, g_tapX = e->button.x, g_tapY = e->button.y;
			if (e->type == SDL_EVENT_WILL_ENTER_BACKGROUND) {
				try { pb::TheApp().SaveForTermination(); SDL_Log("pb: saved for the background"); } catch (const std::exception &x) { SDL_Log("pb: not saved: %s", x.what()); }
			}
			return true;
		}
		SaveInBackground() { SDL_AddEventWatch(Watch, nullptr); }
		~SaveInBackground() { SDL_RemoveEventWatch(Watch, nullptr); }
	} saveInBackground;
#endif
	std::unique_ptr<pbsdl::Backend> backend = hooks && hooks->makeBackend ? hooks->makeBackend(opt) : std::make_unique<pbsdl::Backend>(opt);
	Init(backend.get(), Config());   // pbwin; before the window: the back end asks for the frame's size
	struct Close {   // on every way out
		pb::ScreenFramework &f;
		~Close()
		{
			pbsdl::StopWatchingSessionEnd();
			f.modalIdle = nullptr;
			pb::ReleaseShutdownLeftovers();
			pbwin::Shutdown();
		}
	} close{f};
	int w, h;
	FirstSize(view.wide, w, h);
	if (!backend->OpenWindow(kTitle, w, h, a.fullscreen)) {
		pbsdl::ShowNotice(kTitle, std::string("The window cannot be opened: ") + SDL_GetError());
		return kNoVideo;
	}
	pbsdl::WatchSessionEnd(SDL_GetPointerProperty(SDL_GetWindowProperties(backend->Window()), SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr),
		[&] { app.SaveForTermination(); });
	if (pb::font::LoadGameFonts() < 1) return damaged("Missing: the fonts (*.TTF).");
	if (files.Init(pb::RootConfig{dir.user, dir.data}) != pb::GameFiles::Status::Ok) return damaged("Missing: PANDORA.EXE.");
	// PUN1: the disc's own folder, for EULA.RTF beside DATA. Not marked read-only: the players' folder may lie in it (DATA beside the program),
	// and a read-only root would lock that too; nothing in the game writes to "disc:". After Init, which clears all roots (0.5.1 and before: "not found")
	pb::os::SetRoot("disc", dir.data.parent_path(), false);
	FinishPack(dir.user);                                       // PACK1: (the program was killed while a pack was being loaded)
	const std::shared_ptr<pb::housing::HdWork> making = MakeHdWork(dir.user, dir.data, [&files, user = dir.user, b = backend.get()] {   // HDP1
		std::vector<std::unique_ptr<pb::MultiDirectory>> s;
		if (pb::OpenNested(files.Root(), "screens", s) && !s.empty()) b->NewSharp(FindSharp(user), s.back().get());
	});
	if (!a.hdpack.empty()) {
		if (RunPackWindow(backend->Window(), dir.user, Busy(making.get()), hooks ? hooks->pack : nullptr, FromUtf8(a.hdpack))) {
			if (making) making->Look();                            // (what the pack has need not be made any more)
			if (!view.hd) KeepHd(view.hd = true);
		}
		SDL_Event e;                                               // (the window may have another size now)
		SDL_zero(e);
		e.type = SDL_EVENT_WINDOW_RESIZED;
		e.window.windowID = SDL_GetWindowID(backend->Window());
		SDL_PushEvent(&e);
	}
	if (view.wide) {                                            // the panels stand from the start picture on
		std::vector<std::unique_ptr<pb::MultiDirectory>> screens;
		const bool there = pb::OpenNested(files.Root(), "screens", screens) && !screens.empty();
		backend->OpenWide(there ? screens.back().get() : nullptr, view.labels, KeepLabels, FindSharp(dir.user), view.hd, KeepHd);
		backend->TheHousing()->UseWork(making);
		pb::g_portFacts = [b = backend.get()] {                     // UIX1: OPTIONS, Port Info (a test opens no browser)
			const pb::housing::Housing *h = b->TheHousing();
			return pb::PortFacts{kVersion, h->HasSharp() ? h->HdOn() ? "on" : "off" : ""};
		};
		if (!hooks) pb::g_openAddress = [](const std::string &at) { if (!SDL_OpenURL(at.c_str())) SDL_Log("pb: no browser for %s: %s", at.c_str(), SDL_GetError()); };
		backend->OfferPack([&files, user = dir.user, b = backend.get(), hooks] {   // PACK1 (docs/PORT_HDPACK.md)
			pb::housing::HdWork *work = b->TheHousing()->Work();
			const bool loaded = RunPackWindow(b->Window(), user, Busy(work), hooks ? hooks->pack : nullptr);
#ifdef __ANDROID__
			g_tapped = false;                                      // (the last tap was for the pages, not for a name to be typed)
#endif
			if (!loaded) return;
			std::vector<std::unique_ptr<pb::MultiDirectory>> s;
			if (pb::OpenNested(files.Root(), "screens", s) && !s.empty()) b->NewSharp(FindSharp(user), s.back().get());
			if (work) work->Look();                                // (what the pack has need not be made any more)
			b->TheHousing()->SetHd(true);                          // (whoever loads a pack wants to see it; the switch is kept as after a press on it)
		});
	}

	// SND1: the sound. Whatever is missing of it (the device, the music's files), the game runs
	pb::SoundModule sound(SDL_GetTicks() ^ (uint32_t)SDL_GetPerformanceCounter());
	pbsdl::AudioDevice device(sound);
	struct Silence { ~Silence() { pb::SetSoundSink(nullptr); } } silence;   // (before the module goes)
	{
		pb::Settings ini;   // (App::Init reads them again)
		ini.Load();
		sound.StartMusic(MusicFolder(files.Root()));
		sound.SetEffectsOn(ini.GetInt("Sound", 1) != 0);
		if (!ini.GetInt("Music", 1)) sound.SetMusicOn(false);
	}
	sound.SetWait([&](uint32_t ms) {
		if (!device.IsOpen()) return false;
		backend->Sleep(ms);
		return true;
	});
	pb::SetSoundSink(&sound);
	bool ownSound = hooks && hooks->takeSound && hooks->takeSound(sound);
	if (!ownSound) device.Open();

	// VID1: the movies (docs/PORT_VIDEO.md). Without the decoder library no player is set: the game skips them
	pbsdl::VideoLibrary video;
	pb::MoviePlayer movies(pb::MoviePlayer::Env{
		nullptr, backend.get(), &sound.Mix(), [&] { return ownSound || device.IsOpen(); }, [&] { return backend->NowMs(); },
		[&] { PostMessageA(app.mainWnd, pb::PB_WM_VIDEO_EVENT, 0, 0); }});
	struct NoMovies { ~NoMovies() { pb::SetVideoSink(nullptr); } } noMovies;   // (before the player goes)
	backend->SetMovieCovers([] {
		std::vector<pb::Rect> v;
		for (const RECT &r : pb::OpenDialogRects()) v.push_back(pb::Rect{(int)r.left, (int)r.top, (int)r.right, (int)r.bottom});
		return v;
	});
	const std::string library = hooks ? hooks->videoLibrary : pbsdl::VideoLibraryPath();
	if (!library.empty() && video.Load(library)) {
		movies.SetDecoder(video.Factory());
		pb::SetVideoSink(&movies);
		if (hooks && hooks->takeMovies) hooks->takeMovies(movies);
	}

	if (a.test && !pb::MakeTestPlayers()) pbsdl::ShowNotice(kTitle, "The test players could not all be made in\n" + ToUtf8(dir.user));

	bool quit = false;
	try {
		pb::g_showStartPicture = true;
		if (!app.Init(&strings, &files.Root())) return damaged("The first screen cannot be built (SCREENS.ROF, PANDORA.ROF).");
		// a dialog's own loop: the original spun there; the same short wait as below, and a full stop while another program is in front
		f.modalIdle = [&](pb::CScrDialog *) {
			if (!ownSound) device.Check();
			movies.Tick();   // (a movie goes on behind the quit question)
			backend->WideTick();
#ifdef __ANDROID__
			AndroidKeyboard(*backend);
#endif
			if (AppActive()) backend->Wait(kIdleWaitMs);
			else WaitMessage();
		};
		while (!quit) {   // WinMain 0x4199f0
			if (!ownSound) device.Check();
			backend->WideTick();
			if (AppActive()) {
				bool idle = false;
				if (!app.PumpOnce(&idle)) quit = true;
				else if (idle) {
					movies.Tick();
#ifdef __ANDROID__
					AndroidKeyboard(*backend);
#endif
					backend->Wait(kIdleWaitMs);
				}
			} else {   // in the background: GetMessage, no idle work
				pbwin::MSG m;   // (SDL declares a MSG too)
				// VID1: not GetMessageA itself: the focus coming back is a SENT message, it would wait on for a posted one (a mouse move), and a
				// movie stood still that long
				if (!PeekMessageA(&m, nullptr, 0, 0, PM_REMOVE)) {
					if (!AppActive()) WaitMessage();
				} else if (m.message == WM_QUIT) {
					quit = true;
				} else {
					TranslateMessage(&m);
					DispatchMessageA(&m);
				}
			}
		}
		if (app.mainWnd) app.Shutdown();   // WM_QUIT without the quit path
	} catch (const std::exception &e) {
		std::string what = e.what();
		try { app.SaveForTermination(); } catch (...) { what += " (and the game could not be saved)"; }
		pbsdl::ShowNotice(kTitle, "The game has stopped: " + what);
		return kCrashed;
	}
	return kOk;
}

} // namespace

int RunGame(int argc, char **argv, const AppHooks *hooks)
{
	Args a = Parse(argc, argv);
	pbsdl::SetHints();
#ifdef __ANDROID__
	SDL_SetHint(SDL_HINT_ANDROID_TRAP_BACK_BUTTON, "1");   // AND1: Back is a key (the back end makes it Esc)
#endif
	SDL_SetAppMetadata(kTitle, kVersion, nullptr);
	if (a.help || a.version || !a.error.empty()) {
		std::string t = std::string("pb_game ") + kVersion + "\n";
		if (a.version) {
			pbsdl::VideoLibrary video;
			video.Load(pbsdl::VideoLibraryPath());
			t += "movies: " + video.Info() + "\n";
		}
		if (!a.version) {
			if (!a.error.empty()) t = a.error + "\n\n" + t;
			t += "\n--data FOLDER   the game's files (the DATA folder of the disc)\n--iso FILE      an image of the disc: its files are copied once\n--user FOLDER   where the players are saved\n"
				"--fullscreen    start in full screen (Alt+Enter switches)\n"
				"--view NAME     original: the game's own 4:3 picture; wide: large buttons beside it. Kept for the next start\n"
				"--labels NAME   on or off: the names under the large buttons of the wide view. Kept too\n"
				"--hd NAME       on or off: the sharper pictures, when the file hdui is there. Kept too\n"
				"--hdpack FILE   loads an HD pack (sharper pictures, a .zip), then starts\n"
				"--test          add the test players \"Test Level 1\" to \"Test Level 7\"\n";
		}
		if (!a.error.empty()) {
			pbsdl::ShowNotice(kTitle, t);
			return kBadArguments;
		}
		std::printf("%s", t.c_str());
		if (pbsdl::CanShowWindows()) SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_INFORMATION, kTitle, t.c_str(), nullptr);
		return kOk;
	}
	if (!SDL_Init(SDL_INIT_VIDEO)) {
		pbsdl::ShowNotice(kTitle, std::string("SDL cannot start: ") + SDL_GetError());
		return kNoVideo;
	}
	bool logs = pb::TestLogsOn();
	pb::SetTestLogs(false);   // the test programs' logs grow without end (docs/REVIEW_2026-12-23.md 2.3)
	Folders dir;
	pb::os::ClearRoots();
	int rc = FindFolders(a, dir, hooks ? hooks->start : nullptr);
	if (rc == kOk) rc = Play(a, dir, hooks);
	pb::SetTestLogs(logs);
	SDL_Quit();
	return rc;
}

} // namespace pbapp
