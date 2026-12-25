// start_flow.cpp -- ISO2 (start_flow.h, docs/PORT_ISO.md)
#include "start_flow.h"
#include "start_pages.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <memory>
#include <mutex>
#include <thread>

namespace pbapp {
namespace fs = std::filesystem;
namespace {

// one piece of work on its own thread; the window reads how far it is
struct Work {
	enum Kind { Look, Unpack, Fetch } kind;
	explicit Work(Kind k) : kind(k) {}
	~Work() { End(); }
	void End() { stop = true; if (thread.joinable()) thread.join(); }
	std::thread thread;
	std::atomic<bool> stop{false}, done{false};
	std::mutex lock;                         // for the three below
	pages::Work stage = pages::Work::Checking;
	FetchNews news;
	// written by the thread, read after `done`
	fs::path image, target;
	Copy copy = Copy::Stopped;
	Pack pack = Pack::Stopped;
	Fetched fetched = Fetched::Stopped;
	Receipt receipt;
	std::string why;
};

FetchKind PackKind()
{
	FetchKind k;
	k.part = "pack.part";
	k.thing = "an HD pack";
	k.largest = "any HD pack";
	k.name = "HD pack";
	k.most = 1000000000;
	k.zip = true;
	k.holds = PackLooksRight;
	return k;
}

class Window {
public:
	Window(const StartOptions &o, fs::path &target) : m_o(o), m_target(target) { if (o.hooks) m_h = *o.hooks; }
	// PACK1: in the game's own window
	Window(const StartOptions &o, fs::path &target, SDL_Window *game, const std::string &busy) : Window(o, target)
	{
		m_pack = true;
		m_kind = PackKind();
		m_window = game;
		m_renderer = game ? SDL_GetRenderer(game) : nullptr;
		m_busy = busy;
	}
	bool Good() const { return m_renderer != nullptr; }
	~Window();
	bool Open(std::string *why);
	bool Run();
private:
	enum class At { Welcome, Picking, Address, Work, Trouble, Question, NotDeleted, Loaded, End };
	struct Pick { std::mutex lock; bool there = false, failed = false; std::string file; };
	uint64_t Now() const { return SDL_GetTicks(); }
	void Measure();
	void Event(const SDL_Event &e);
	void Key(const SDL_KeyboardEvent &k);
	void Press(double x, double y);
	void Release(double x, double y);
	void Do(int id);
	void Tell();                              // what the page of m_at says now
	void Draw();
	void Log();
	void Begin(std::unique_ptr<Work> w) { m_work = std::move(w); m_at = At::Work; m_speedAt = 0; }
	void Look();
	void Unpack(const fs::path &image, bool ours);
	void Fetch(const std::string &url);
	void Finished();
	void Trouble(const std::string &t, bool again) { m_trouble = t; m_again = again; m_at = At::Trouble; }
	void AskFile();
	void Typing(bool on);
	void Insert(const std::string &utf8);
	void Paste(bool whole);

	bool m_pack = false;                      // PACK1: an HD pack and not the disc's image; the window belongs to the game
	FetchKind m_kind;
	std::string m_busy;
	StartOptions m_o;
	fs::path &m_target;
	StartHooks m_h;
	StartScreen m_screen;
	SDL_Window *m_window = nullptr;
	SDL_Renderer *m_renderer = nullptr;
	SDL_Texture *m_texture = nullptr;
	int m_w = 0, m_hgt = 0, m_tw = 0, m_th = 0;
	double m_kx = 1, m_ky = 1;                // pixels of the output a unit of SDL's coordinates
	bool m_redraw = true, m_done = false;
	uint64_t m_againUntil = 0;                                // back in front: drawn again and again for a while (as Backend::ShowAgain)
	At m_at = At::Welcome;
	std::unique_ptr<Work> m_work;
	std::shared_ptr<Pick> m_pick;
	fs::path m_found;
	std::vector<fs::path> m_bad;
	std::string m_trouble, m_url, m_address;
	size_t m_caret = 0;
	bool m_again = false, m_all = false, m_typing = false, m_ours = false;
	Receipt m_receipt;
	SDL_FingerID m_finger = 0;
	bool m_fingerOn = false;
	double m_speed = 0;
	uint64_t m_speedAt = 0, m_speedHave = 0;
	std::string m_logged;
	bool m_later = false;                     // PACK1: an event the game has to hear itself
	SDL_Event m_event{};
};

Window::~Window()
{
	m_work.reset();
	if (m_window && m_typing) SDL_StopTextInput(m_window);
	if (m_texture) SDL_DestroyTexture(m_texture);
	if (m_pack) {
		if (m_later) SDL_PushEvent(&m_event);
		return;
	}
	if (m_renderer) SDL_DestroyRenderer(m_renderer);
	if (m_window) SDL_DestroyWindow(m_window);
	SDL_PumpEvents();
	SDL_FlushEvents(SDL_EVENT_FIRST, SDL_EVENT_LAST);   // (closing the only window asks the program to quit: not the game that starts now)
}

bool Window::Open(std::string *why)
{
	SDL_WindowFlags flags = SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_RESIZABLE;
	int tries = 1;
#ifdef __ANDROID__   // AND1: the activity's surface may take a moment
	flags |= SDL_WINDOW_FULLSCREEN;
	tries = 100;
#endif
	if (m_o.fullscreen) flags |= SDL_WINDOW_FULLSCREEN;
	for (int i = 0; i < tries && !(m_window = SDL_CreateWindow("Pandora's Box", m_o.w, m_o.h, flags)); i++) {
		if (tries == 1) break;
		SDL_PumpEvents();
		SDL_Delay(50);
	}
	if (m_window) m_renderer = SDL_CreateRenderer(m_window, nullptr);
	if (!m_renderer) {
		if (why) *why = SDL_GetError();
		return false;
	}
	SDL_SetWindowMinimumSize(m_window, 640, 400);
	return true;
}

void Window::Measure()
{
	int w = 0, h = 0, pw = 0, ph = 0;
	SDL_GetWindowSize(m_window, &w, &h);
	if (!SDL_GetRenderOutputSize(m_renderer, &pw, &ph) || pw < 1 || ph < 1 || w < 1 || h < 1) return;
	m_w = pw;
	m_hgt = ph;
	m_kx = (double)pw / w;
	m_ky = (double)ph / h;
	SDL_Rect s{0, 0, w, h};
	if (!SDL_GetWindowSafeArea(m_window, &s)) s = SDL_Rect{0, 0, w, h};
	int x0 = (int)std::ceil(s.x * m_kx - 1e-6), y0 = (int)std::ceil(s.y * m_ky - 1e-6), x1 = (int)std::floor((s.x + s.w) * m_kx + 1e-6), y1 = (int)std::floor((s.y + s.h) * m_ky + 1e-6);
	if (m_h.safeW) { x0 = m_h.safeX; x1 = x0 + m_h.safeW; }
	m_screen.Resize(pw, ph, x0, y0, x1 - x0, y1 - y0);
}

// ---- the work
void Window::Look()
{
	auto w = std::make_unique<Work>(Work::Look);
	Work *p = w.get();
	p->stage = pages::Work::Looking;
	p->thread = std::thread([p, look = m_o.look, downloads = m_o.downloads, bad = m_bad, pack = m_pack] {
		std::vector<fs::path> all = look;
		all.push_back(downloads);
		fs::file_time_type best{};
		for (const auto &folder : all)
			for (const auto &i : pack ? PacksIn(folder) : ImagesIn(folder)) {
				if (p->stop) break;
				if (std::find(bad.begin(), bad.end(), i) != bad.end()) continue;
				std::error_code ec;
				const auto t = fs::last_write_time(i, ec);
				if (!ec && (p->image.empty() || t > best) && (pack ? PackLooksRight(i) : ImageHoldsGame(i))) { p->image = i; best = t; }   // (the newest)
			}
		p->done = true;
	});
	Begin(std::move(w));
}

void Window::Unpack(const fs::path &image, bool ours)
{
	m_ours = ours || image.parent_path() == m_o.downloads;
	auto w = std::make_unique<Work>(Work::Unpack);
	Work *p = w.get();
	p->image = image;
	if (m_pack) {
		p->thread = std::thread([p, folder = m_o.targets.front(), h = m_h.pack] {
			p->pack = LoadPack(p->image, folder, [p](PackStage s, uint64_t have, uint64_t total) {
				std::lock_guard<std::mutex> g(p->lock);
				p->stage = s == PackStage::Unpacking ? pages::Work::PackUnpacking : pages::Work::PackOpening;
				p->news = FetchNews{have, total, false};
				return !p->stop;
			}, &p->why, &p->receipt, &h);
			p->done = true;
		});
		return Begin(std::move(w));
	}
	p->thread = std::thread([p, targets = m_o.targets, h = m_h.copy, plant = m_h.plant]() mutable {
		auto tell = [p](pages::Work s, uint64_t have, uint64_t total) {
			std::lock_guard<std::mutex> g(p->lock);
			p->stage = s;
			p->news = FetchNews{have, total, false};
			return !p->stop;
		};
		h.receipt = &p->receipt;
		h.compared = [&](uint64_t a, uint64_t b) { return tell(pages::Work::Comparing, a, b); };
		if (plant != 1) h.check = LooksLikeTheGame;
		for (const auto &t : targets) {
			tell(pages::Work::Checking, 0, 0);
			p->copy = CopyFromImage(p->image, t, [&](uint64_t a, uint64_t b) { return tell(pages::Work::Unpacking, a, b); }, &p->why, &h);
			p->target = t;
			if (p->copy != Copy::NoRoom && p->copy != Copy::CannotWrite) break;   // (those two: the next folder)
		}
		p->done = true;
	});
	Begin(std::move(w));
}

void Window::Fetch(const std::string &url)
{
	Typing(false);
	m_url = url;
	auto w = std::make_unique<Work>(Work::Fetch);
	Work *p = w.get();
	p->thread = std::thread([p, url, folder = m_o.downloads, h = m_h.fetch, kind = m_kind] {
		p->fetched = FetchImage(url, folder, [p](const FetchNews &n) {
			std::lock_guard<std::mutex> g(p->lock);
			p->news = n;
			return !p->stop;
		}, p->image, &p->why, h, kind);
		p->done = true;
	});
	Begin(std::move(w));
}

void Window::Finished()
{
	std::unique_ptr<Work> w = std::move(m_work);
	w->thread.join();
	const bool stopped = w->stop;
	if (w->kind == Work::Look) {
		m_found = w->image;
		m_at = At::Welcome;
		return;
	}
	if (w->kind == Work::Fetch) {
		if (w->fetched == Fetched::Done && !stopped) return Unpack(w->image, true);
		if (w->fetched == Fetched::Stopped || w->fetched == Fetched::Done) return Look();   // (Done: Cancel came too late, the file is found)
		Unfinished u;
		const bool kept = w->fetched == Fetched::Broken && FindUnfinished(m_o.downloads, u, m_kind);
		return Trouble("The download did not work: " + w->why + "." + (kept ? " What has come so far is kept." : ""), w->fetched == Fetched::Broken);
	}
	if (m_pack) {
		if (w->pack == Pack::Done) {
			m_receipt = w->receipt;
			m_done = true;
			DropUnfinished(m_o.downloads, m_kind);
			m_at = CanDelete(m_receipt) ? At::Question : At::Loaded;
			return;
		}
		if (w->pack == Pack::Stopped && !m_o.image.empty()) { m_at = At::End; return; }   // (--hdpack: on to the game)
		if (w->pack == Pack::Stopped) return Look();
		if (w->pack == Pack::NoRoom || w->pack == Pack::CannotWrite) return Trouble("The pictures cannot be unpacked: " + w->why + ". Nothing was changed.", false);
	} else switch (w->copy) {
	case Copy::Done:
		m_target = w->target;
		m_receipt = w->receipt;
		m_done = true;
		DropUnfinished(m_o.downloads, m_kind);                          // (half a download is of no use any more)
		m_at = CanDelete(m_receipt) ? At::Question : At::End;
		return;
	case Copy::Stopped: return Look();
	case Copy::NoRoom:
	case Copy::CannotWrite: return Trouble("The files cannot be unpacked: " + w->why + ". The disc image was not changed.", false);
	default: break;
	}
	// not the game, or damaged. What this program has downloaded itself goes away, a file of the player's never
	if (m_ours) {
		std::error_code ec;
		fs::remove(w->image, ec);
		return Trouble("What was downloaded cannot be used: " + w->why + ". It was removed.", false);
	}
	m_bad.push_back(w->image);                                  // (not offered again)
	Trouble("This file cannot be used: " + w->why + ". The file was not changed.", false);
}

// ---- the system's file window
void Window::AskFile()
{
	m_at = At::Picking;
	m_pick = std::make_shared<Pick>();
	if (m_h.pick) return;
#ifdef __ANDROID__   // AND1: the picker knows kinds of files, not endings: a filter would grey out images it has no kind for
	const SDL_DialogFileFilter *filter = nullptr;
	const int filters = 0;
#else
	static const SDL_DialogFileFilter images[] = {{"Disc images", "iso;bin;img"}, {"All files", "*"}}, packs[] = {{"HD packs", "zip"}, {"All files", "*"}};
	const SDL_DialogFileFilter *const filter = m_pack ? packs : images;
	const int filters = 2;
#endif
	SDL_ShowOpenFileDialog([](void *to, const char *const *files, int) {   // (from another thread, perhaps)
		std::unique_ptr<std::shared_ptr<Pick>> p((std::shared_ptr<Pick> *)to);
		std::lock_guard<std::mutex> g((*p)->lock);
		if (files && files[0]) (*p)->file = files[0];
		(*p)->failed = !files;
		(*p)->there = true;
	}, new std::shared_ptr<Pick>(m_pick), m_window, filter, filters, nullptr, false);
}

// ---- the address
void Window::Typing(bool on)
{
	if (on == m_typing) return;
	m_typing = on;
	if (!on) { SDL_StopTextInput(m_window); return; }
	if (const auto *f = m_screen.PlaceOf(StartScreen::kField)) {
		const SDL_Rect r{(int)(f->x / m_kx), (int)(f->y / m_ky), (int)(f->w / m_kx), (int)(f->h / m_ky)};
		SDL_SetTextInputArea(m_window, &r, 0);
	}
	const SDL_PropertiesID p = SDL_CreateProperties();
	SDL_SetNumberProperty(p, SDL_PROP_TEXTINPUT_TYPE_NUMBER, SDL_TEXTINPUT_TYPE_TEXT);
	SDL_SetNumberProperty(p, SDL_PROP_TEXTINPUT_CAPITALIZATION_NUMBER, SDL_CAPITALIZE_NONE);
	SDL_SetBooleanProperty(p, SDL_PROP_TEXTINPUT_AUTOCORRECT_BOOLEAN, false);
	SDL_SetBooleanProperty(p, SDL_PROP_TEXTINPUT_MULTILINE_BOOLEAN, false);
	SDL_SetNumberProperty(p, SDL_PROP_TEXTINPUT_ANDROID_INPUTTYPE_NUMBER, 0x1 | 0x10 | 0x80000);   // (text, a URI, no suggestions)
	SDL_StartTextInputWithProperties(m_window, p);
	SDL_DestroyProperties(p);
}

void Window::Insert(const std::string &utf8)
{
	std::string s;
	for (char c : utf8) {
		const unsigned char u = (unsigned char)c;
		if (u > 126) { static const char h[] = "0123456789ABCDEF"; s += '%'; s += h[u >> 4]; s += h[u & 15]; }
		else if (u >= ' ') s += c;                              // (the ends of lines go: an address that was broken in two is whole again)
	}
	if (m_all) { m_address.clear(); m_caret = 0; m_all = false; }
	if (m_address.size() + s.size() > 4000) return;
	m_address.insert(m_caret, s);
	m_caret += s.size();
}

void Window::Paste(bool whole)
{
	char *c = SDL_GetClipboardText();
	std::string t = c ? c : "";
	SDL_free(c);
	while (!t.empty() && (unsigned char)t.back() <= ' ') t.pop_back();
	size_t i = 0;
	while (i < t.size() && (unsigned char)t[i] <= ' ') i++;
	t = t.substr(i);
	if (t.empty()) return;
	if (whole) m_all = true;
	Insert(t);
}

void Window::Key(const SDL_KeyboardEvent &k)
{
	const bool ctrl = (k.mod & (SDL_KMOD_CTRL | SDL_KMOD_GUI)) != 0;
	const uint64_t now = Now();
	if (k.scancode == SDL_SCANCODE_AC_BACK || k.scancode == SDL_SCANCODE_ESCAPE) {
		if (!k.repeat) Do(m_screen.Pressed(StartScreen::Key::Back, now));
		return;
	}
	if ((k.mod & SDL_KMOD_ALT) && k.scancode == SDL_SCANCODE_RETURN) {
		if (!k.repeat) SDL_SetWindowFullscreen(m_window, !(SDL_GetWindowFlags(m_window) & SDL_WINDOW_FULLSCREEN));
		return;
	}
	if (m_at == At::Address) {
		auto to = [&](size_t c) { m_caret = std::min(c, m_address.size()); m_all = false; };
		if (ctrl && k.key == SDLK_V) return Paste(false);
		if (k.scancode == SDL_SCANCODE_INSERT && (k.mod & SDL_KMOD_SHIFT)) return Paste(false);
		if (ctrl && k.key == SDLK_A) { m_all = !m_address.empty(); return; }
		if (ctrl && (k.key == SDLK_C || k.key == SDLK_X)) {
			if (m_all) SDL_SetClipboardText(m_address.c_str());
			if (m_all && k.key == SDLK_X) { m_address.clear(); to(0); }
			return;
		}
		switch (k.scancode) {
		case SDL_SCANCODE_BACKSPACE:
			if (m_all) { m_address.clear(); return to(0); }
			if (m_caret) { m_address.erase(m_caret - 1, 1); to(m_caret - 1); }
			return;
		case SDL_SCANCODE_DELETE:
			if (m_all) { m_address.clear(); return to(0); }
			if (m_caret < m_address.size()) m_address.erase(m_caret, 1);
			return;
		case SDL_SCANCODE_LEFT: return to(m_all ? 0 : m_caret ? m_caret - 1 : 0);
		case SDL_SCANCODE_RIGHT: return to(m_all ? m_address.size() : m_caret + 1);
		case SDL_SCANCODE_HOME: return to(0);
		case SDL_SCANCODE_END: return to(m_address.size());
		case SDL_SCANCODE_SPACE: return;                          // (no button is pressed with it while something is typed)
		default: break;
		}
	}
	int id = 0;
	switch (k.scancode) {
	case SDL_SCANCODE_TAB: id = m_screen.Pressed(k.mod & SDL_KMOD_SHIFT ? StartScreen::Key::Before : StartScreen::Key::Next, now); break;
	case SDL_SCANCODE_DOWN: case SDL_SCANCODE_RIGHT: id = m_screen.Pressed(StartScreen::Key::Next, now); break;
	case SDL_SCANCODE_UP: case SDL_SCANCODE_LEFT: id = m_screen.Pressed(StartScreen::Key::Before, now); break;
	case SDL_SCANCODE_RETURN: case SDL_SCANCODE_KP_ENTER: case SDL_SCANCODE_SELECT: if (!k.repeat) id = m_screen.Pressed(StartScreen::Key::Enter, now); break;
	case SDL_SCANCODE_SPACE: if (!k.repeat) id = m_screen.Pressed(StartScreen::Key::Space, now); break;
	default: break;
	}
	Do(id);
}

void Window::Press(double x, double y)
{
	m_screen.Press(x, y, Now());
}

void Window::Release(double x, double y)
{
	const int id = m_screen.Release(x, y);
	if (id == StartScreen::kField) { m_caret = m_screen.CaretAt(x); m_all = false; Typing(false); Typing(true); }   // (Android: Back may have put the keyboard away; asked for anew)
	Do(id);
}

void Window::Do(int id)
{
	switch (id) {
	case StartScreen::kFound: Unpack(m_found, false); break;
	case StartScreen::kPick: AskFile(); break;
	case StartScreen::kAddress:
		m_at = At::Address;
		m_address.clear();
		m_caret = 0;
		m_all = false;
		break;
	case StartScreen::kPaste: Paste(true); break;
	case StartScreen::kFetch: { const std::string a = CleanAddress(m_address); if (!a.empty()) Fetch(a); break; }
	case StartScreen::kContinue: { Unfinished u; if (FindUnfinished(m_o.downloads, u, m_kind)) Fetch(u.url); break; }
	case StartScreen::kAgain: Fetch(m_url); break;
	case StartScreen::kBack: Typing(false); m_at = m_pack && m_at == At::Welcome ? At::End : At::Welcome; break;
	case StartScreen::kCancel: if (m_work) m_work->stop = true; break;
	case StartScreen::kDelete: {
		std::string why;
		if (DeleteImage(m_receipt, &why)) {
			std::error_code ec;
			fs::remove(m_o.downloads, ec);                      // (only when it is empty now)
			m_at = At::End;
		}
		else { m_trouble = why; m_at = At::NotDeleted; }
		break;
	}
	case StartScreen::kKeep: if (m_h.plant == 2) DeleteImage(m_receipt, nullptr); m_at = At::End; break;
	case StartScreen::kOk: if (m_at == At::NotDeleted || m_at == At::Loaded || !m_busy.empty() || (m_pack && !m_o.image.empty())) m_at = At::End; else Look(); break;
	case StartScreen::kQuit: m_done = false; m_at = At::End; break;
	default: break;
	}
}

void Window::Event(const SDL_Event &e)
{
	switch (e.type) {
	case SDL_EVENT_QUIT:
	case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
	case SDL_EVENT_TERMINATING:
		if (m_pack) {                                           // (the game is asked, as always: it hears it after this)
			m_later = true;
			m_event = e;
			m_at = At::End;
			break;
		}
		m_done = false;                                         // (the program ends; what is unpacked stays, and nothing is deleted)
		m_at = At::End;
		break;
	case SDL_EVENT_KEY_DOWN: Key(e.key); break;
	case SDL_EVENT_TEXT_INPUT: if (m_at == At::Address) Insert(e.text.text); break;
	case SDL_EVENT_MOUSE_MOTION: if (e.motion.which != SDL_TOUCH_MOUSEID) m_screen.Point(e.motion.x * m_kx, e.motion.y * m_ky); break;
	case SDL_EVENT_MOUSE_BUTTON_DOWN: if (e.button.which != SDL_TOUCH_MOUSEID && e.button.button == SDL_BUTTON_LEFT) Press(e.button.x * m_kx, e.button.y * m_ky); break;
	case SDL_EVENT_MOUSE_BUTTON_UP: if (e.button.which != SDL_TOUCH_MOUSEID && e.button.button == SDL_BUTTON_LEFT) Release(e.button.x * m_kx, e.button.y * m_ky); break;
	case SDL_EVENT_WINDOW_MOUSE_LEAVE: m_screen.Leave(); break;
	case SDL_EVENT_WINDOW_FOCUS_LOST: m_screen.Drop(); break;
	case SDL_EVENT_FINGER_DOWN:                                 // (0 .. 1 of the window)
		if (m_fingerOn) break;
		m_fingerOn = true;
		m_finger = e.tfinger.fingerID;
		Press(e.tfinger.x * m_w, e.tfinger.y * m_hgt);
		break;
	case SDL_EVENT_FINGER_MOTION: if (m_fingerOn && e.tfinger.fingerID == m_finger) m_screen.Point(e.tfinger.x * m_w, e.tfinger.y * m_hgt); break;
	case SDL_EVENT_FINGER_UP:
		if (!m_fingerOn || e.tfinger.fingerID != m_finger) break;
		m_fingerOn = false;
		Release(e.tfinger.x * m_w, e.tfinger.y * m_hgt);
		m_screen.Leave();
		break;
	case SDL_EVENT_FINGER_CANCELED:
		m_fingerOn = false;
		m_screen.Drop();
		m_screen.Leave();
		break;
	case SDL_EVENT_RENDER_DEVICE_LOST:
		if (!m_pack) break;
		m_later = true;                                         // (the renderer is the game's: it makes a new one)
		m_event = e;
		m_at = At::End;
		break;
	case SDL_EVENT_RENDER_DEVICE_RESET:
		if (m_texture) SDL_DestroyTexture(m_texture);
		m_texture = nullptr;
		m_redraw = true;
		break;
	case SDL_EVENT_RENDER_TARGETS_RESET:
	case SDL_EVENT_WINDOW_EXPOSED:
	case SDL_EVENT_WINDOW_FOCUS_GAINED:
	case SDL_EVENT_DID_ENTER_FOREGROUND: m_redraw = true; m_againUntil = SDL_GetTicks() + 1600; break;
	default: break;
	}
}

void Window::Tell()
{
	StartScreen::View v;
	switch (m_at) {
	case At::Welcome: v = m_pack ? pages::Pack(m_found.empty() ? "" : ImageName(m_found)) : pages::Welcome(m_found.empty() ? "" : ImageName(m_found)); break;
	case At::Picking: v = pages::Picking(); break;
	case At::Address: {
		Unfinished u;
		FindUnfinished(m_o.downloads, u, m_kind);
		v = pages::Address(m_address, m_caret, m_all, m_typing, !CleanAddress(m_address).empty(), u.have, u.total);
		break;
	}
	case At::Work: {
		std::lock_guard<std::mutex> g(m_work->lock);
		const FetchNews &n = m_work->news;
		if (m_work->kind == Work::Fetch) {
			const uint64_t now = Now();
			if (!m_speedAt || n.have < m_speedHave) { m_speedAt = now; m_speedHave = n.have; m_speed = 0; }
			else if (now - m_speedAt > 1500) {
				const double s = (double)(n.have - m_speedHave) * 1000 / (double)(now - m_speedAt);
				m_speed = m_speed > 0 ? m_speed * .7 + s * .3 : s;
				m_speedAt = now;
				m_speedHave = n.have;
			}
			v = pages::Downloading(n.have, n.total, m_speed, n.again);
		} else v = pages::Working(m_work->stage, n.have, n.total);
		break;
	}
	case At::Trouble: v = pages::Trouble(m_trouble, m_again); break;
	case At::Question: v = pages::Question(ImageName(m_receipt.image), m_receipt.bytes); break;
	case At::NotDeleted: v = pages::NotDeleted(m_trouble); break;
	case At::Loaded: v = pages::PackLoaded(); break;
	case At::End: return;
	}
	if (m_pack) v = pages::ForPack(std::move(v));
	if (!CanFetch()) v.buttons.erase(std::remove_if(v.buttons.begin(), v.buttons.end(), [](const StartScreen::Button &b) { return b.id == StartScreen::kAddress; }), v.buttons.end());
	const StartScreen::View &o = m_screen.Shown();
	auto same = [&] {
		if (v.title != o.title || v.text != o.text || v.under != o.under || v.part != o.part || v.bar != o.bar || v.address != o.address || v.caret != o.caret || v.all != o.all ||
			v.typing != o.typing || v.buttons.size() != o.buttons.size()) return false;
		for (size_t i = 0; i < v.buttons.size(); i++) if (v.buttons[i].id != o.buttons[i].id || v.buttons[i].grey != o.buttons[i].grey || v.buttons[i].text != o.buttons[i].text) return false;
		return true;
	};
	if (!same()) m_screen.Show(v, Now());
}

void Window::Draw()
{
	bool changed = false;
	const auto &p = m_screen.Paint(Now(), changed);
	if (p.Empty() || (!changed && !m_redraw && m_texture && SDL_GetTicks() >= m_againUntil)) return;
	if (!m_texture || m_tw != p.w || m_th != p.h) {
		if (m_texture) SDL_DestroyTexture(m_texture);
		m_texture = SDL_CreateTexture(m_renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING, p.w, p.h);
		m_tw = p.w;
		m_th = p.h;
		if (!m_texture) return;
		SDL_SetTextureBlendMode(m_texture, SDL_BLENDMODE_NONE);
	}
	m_redraw = false;
	SDL_UpdateTexture(m_texture, nullptr, p.px.data(), p.w * 4);
	SDL_SetRenderDrawColor(m_renderer, 0, 0, 0, 255);
	SDL_RenderClear(m_renderer);
	SDL_RenderTexture(m_renderer, m_texture, nullptr, nullptr);
	SDL_RenderPresent(m_renderer);
}

void Window::Log()   // (for port/android/emu_test.py: where the buttons are, in pixels)
{
#ifdef __ANDROID__
	std::string s = "pb: start page \"" + m_screen.Shown().title + "\"";
	for (const auto &p : m_screen.Places()) s += std::string(" ") + StartScreen::NameOf(p.id) + "=" + std::to_string((int)(p.x + p.w / 2)) + "," + std::to_string((int)(p.y + p.h / 2));
	if (s != m_logged) SDL_Log("%s", (m_logged = s).c_str());
#endif
}

bool Window::Run()
{
	if (!m_busy.empty()) Trouble(m_busy, false);
	else if (!m_o.image.empty()) Unpack(m_o.image, false);
	else Look();
	while (m_at != At::End) {
		Measure();
		Tell();
#ifndef __ANDROID__   // (there the keyboard would cover half of the page: it comes when the field is touched)
		if (m_at == At::Address) Typing(true);
#endif
		Draw();
		Log();
		if (m_h.frame) m_h.frame(m_screen, m_window, Now());
		SDL_Event e;
#ifdef __ANDROID__   // (SDL's timed wait keeps a whole core busy there, as in Backend::Wait: a look, else a plain sleep)
		bool some = SDL_PollEvent(&e);
		if (!some) {
			SDL_Delay(15);
			some = SDL_PollEvent(&e);
		}
#else
		const bool some = SDL_WaitEventTimeout(&e, m_work || m_screen.Moving() ? 25 : 100);
#endif
		if (some) {
			do Event(e); while (m_at != At::End && SDL_PollEvent(&e));
		}
		if (m_at == At::End) break;
		if (m_work && m_work->done) Finished();
		if (m_at == At::Picking && m_pick) {
			fs::path chosen;
			if (m_h.pick && m_h.pick(chosen)) { m_pick->file = chosen.u8string(); m_pick->there = true; }
			std::unique_lock<std::mutex> g(m_pick->lock);
			if (m_pick->there) {
				const std::string file = m_pick->file;
				const bool failed = m_pick->failed;
				g.unlock();
				m_pick.reset();
				if (failed) Trouble("The file window of the system could not be opened.", false);
				else if (file.empty()) m_at = At::Welcome;
				else Unpack(fs::u8path(file), false);
			}
		}
	}
	if (m_work) m_work->End();
	return m_done;
}

} // namespace

bool RunStartWindow(const StartOptions &o, fs::path &target, std::string *why)
{
	Window w(o, target);
	if (!w.Open(why)) return false;
	return w.Run();
}

bool RunPackWindow(SDL_Window *window, const fs::path &folder, const std::string &busy, const StartHooks *hooks, const fs::path &file)
{
	StartOptions o;
	o.targets = {folder};
	o.downloads = folder / "download";
	o.hooks = hooks;
	o.image = file;
	fs::path none;
	Window w(o, none, window, busy);
	return w.Good() && w.Run();
}

} // namespace pbapp
