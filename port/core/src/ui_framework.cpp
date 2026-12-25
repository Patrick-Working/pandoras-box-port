// ui_framework.cpp -- pb/ui.h: the screen framework (TU 114 src_tu/tu114_screen.cpp), the status line (TU 116), the
// string / font helpers (MakeFontFromStrings 0x415ef0, TU 6), the silent sound facade and the settings file.
#include "pb/ui.h"
#include "pb/wide_frames.h"
#include "pb/evlog.h"
#include "pb/media.h"
#include "pb/os_files.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>

namespace pb {

using namespace pbwin;

// ================================================================ strings, fonts
static std::string Str(StringModule m, uint32_t id)
{
	std::string s;
	if (FW().strings && FW().strings->Get(m, id, s)) return s;
	return std::string();
}
std::string LangString(uint32_t id) { return Str(StringModule::Lang, id); }
std::string StatusString(uint32_t id) { return Str(StringModule::State, id); }
int LangInt(uint32_t id)
{
	std::string s;
	if (!FW().strings || !FW().strings->Get(StringModule::Lang, id, s) || s.empty()) return 0;   // LoadStringA = 0
	return std::atoi(s.c_str());
}

HFONT MakeFontFromStrings(int face, int weight, int charset, int pitch, int height)   // 0x415ef0
{
	std::string name = LangString((uint32_t)face);
	int dwPitch = LangInt((uint32_t)pitch);
	int cs = LangInt((uint32_t)charset);
	int w = LangInt((uint32_t)weight);
	return CreateFontA(height, 0, 0, 0, w, 0, 0, 0, (DWORD)cs, 0, 0, ANTIALIASED_QUALITY, (DWORD)dwPitch, name.c_str());
}

// ================================================================ sound facade (silent)
TestLog<SoundCall> &SoundLog()
{
	static TestLog<SoundCall> log;
	return log;
}
// APP1 (pb/media.h): the program's sound module and movie player (null: silent, no movies)
namespace {
SoundSink *g_soundSink = nullptr;
VideoSink *g_videoSink = nullptr;
} // namespace
SoundSink *GetSoundSink() { return g_soundSink; }
void SetSoundSink(SoundSink *s) { g_soundSink = s; }
VideoSink *GetVideoSink() { return g_videoSink; }
void SetVideoSink(VideoSink *v) { g_videoSink = v; }

bool Music_LoadSound(int id, const std::string &name, Directory *dir)
{
	SoundLog().push_back({"load", id, name});
	if (g_soundSink) {   // (the callers do not hear of a sound that is not there: that one is silent)
		auto *m = dynamic_cast<MultiDirectory *>(dir ? dir : FW().ScreensDir());
		std::string folder = m ? m->FirstDiskDirName(name) : std::string();
		if (!folder.empty()) g_soundSink->Load(id, folder + "\\" + name);
	}
	return true;
}
bool Music_FreeSound(int id)
{
	SoundLog().push_back({"free", id, ""});
	if (g_soundSink) g_soundSink->Free(id);
	return true;
}
bool Music_PlaySound(int id)   // 0x43c6b0
{
	if (evlog::On()) evlog::Emit("sound", 0x43c6b0, std::to_string(id));
	SoundLog().push_back({"play", id, ""});
	if (g_soundSink) g_soundSink->Play(id);
	return true;
}
void Music_Prop(uint32_t addr, int value, int record)
{
	if (evlog::On()) evlog::Emit("music.prop", addr, addr == 0x43c070 ? std::string() : std::to_string(value));
	SoundLog().push_back({"location", record, ""});
	if (g_soundSink) g_soundSink->SetProperty(addr, value);
}
bool Music_SetLocation(int id)   // 0x43be10
{
	if (evlog::On()) evlog::Emit("music", 0x43be10, std::to_string(id));
	SoundLog().push_back({"location", id, ""});
	if (g_soundSink) g_soundSink->SetLocation(id);
	return true;
}

// ================================================================ settings file (PORT: the registry values)
Settings &GameSettings()
{
	static Settings s;
	return s;
}

bool Settings::Load(const std::string &path)
{
	m_values.clear();
	os::OsFile f;
	if (!f.Open(path, os::OpenMode::ReadOnly)) return false;
	std::string all;
	char buf[4096];
	size_t n;
	while ((n = f.Read(buf, sizeof buf)) > 0) all.append(buf, n);
	size_t p = 0;
	while (p < all.size()) {
		size_t e = all.find('\n', p);
		if (e == std::string::npos) e = all.size();
		std::string line = all.substr(p, e - p);
		if (!line.empty() && line.back() == '\r') line.pop_back();
		size_t eq = line.find('=');
		if (eq != std::string::npos) m_values.emplace_back(line.substr(0, eq), line.substr(eq + 1));
		else if (!line.empty()) m_values.emplace_back(line, std::string("\x01"));   // a non-value line kept as is
		p = e + 1;
	}
	return true;
}

bool Settings::Save(const std::string &path) const   // APP1 (review 2.5): a temporary file, then a rename: never half a file
{
	std::string out;
	for (auto &kv : m_values) out += kv.second == "\x01" ? kv.first + "\n" : kv.first + "=" + kv.second + "\n";
	return os::ReplaceFile(path, out.data(), out.size());
}

std::string Settings::Get(const std::string &name, const std::string &def) const
{
	for (auto &kv : m_values)
		if (kv.first == name && kv.second != "\x01") return kv.second;
	return def;
}

int Settings::GetInt(const std::string &name, int def) const
{
	std::string v = Get(name, "");
	if (v.empty()) return def;
	return std::atoi(v.c_str());
}

void Settings::Set(const std::string &name, const std::string &value)
{
	for (auto &kv : m_values)
		if (kv.first == name) { kv.second = value; return; }
	m_values.emplace_back(name, value);
}

void Settings::SetInt(const std::string &name, int value) { Set(name, std::to_string(value)); }

// ================================================================ record reader
bool RecordReader::Bytes(void *out, size_t n)
{
	if (m_n - m_pos < n) return false;
	std::memcpy(out, m_p + m_pos, n);
	m_pos += n;
	return true;
}
bool RecordReader::U32(uint32_t &v)
{
	uint8_t b[4];
	if (!Bytes(b, 4)) return false;
	v = (uint32_t)b[0] | (uint32_t)b[1] << 8 | (uint32_t)b[2] << 16 | (uint32_t)b[3] << 24;
	return true;
}
bool RecordReader::I32(int32_t &v)
{
	uint32_t u;
	if (!U32(u)) return false;
	v = (int32_t)u;
	return true;
}
bool RecordReader::Seek(long d)
{
	long p = (long)m_pos + d;
	if (p < 0 || (size_t)p > m_n) return false;
	m_pos = (size_t)p;
	return true;
}

// ================================================================ the framework globals
ScreenFramework &FW()
{
	static ScreenFramework f;
	return f;
}

// PORT16 (ui.h; docs/PORT_M16.md job 0): the blocks App::Shutdown deleted under a running modal loop. Heap-held on purpose (never a
// static destructor at process exit: the blocks' destructors use other statics); released by the host after its loop.
namespace {
bool g_keepLeftovers = false;
std::vector<std::shared_ptr<void>> *g_leftovers = nullptr;
} // namespace

void KeepShutdownLeftovers(bool on) { g_keepLeftovers = on; }
bool KeepingShutdownLeftovers() { return g_keepLeftovers; }

void DeferShutdownDelete(std::shared_ptr<void> p)
{
	if (!g_leftovers) g_leftovers = new std::vector<std::shared_ptr<void>>;
	g_leftovers->push_back(std::move(p));
}

void ReleaseShutdownLeftovers()
{
	g_keepLeftovers = false;
	if (!g_leftovers) return;
	std::vector<std::shared_ptr<void>> *v = g_leftovers;
	g_leftovers = nullptr;
	for (auto &p : *v) p.reset();   // in the order the shutdown deleted them (the puzzle, the objects, the screens)
	delete v;
}

CScreenObject *ScreenFramework::Obj(unsigned id)
{
	auto it = objects.find(id);
	return it == objects.end() ? nullptr : it->second.get();
}

CScreen *ScreenFramework::Scr(int id)
{
	auto it = screens.find(id);
	return it == screens.end() ? nullptr : it->second.get();
}

static LRESULT ScrDialogWndProc(HWND h, UINT msg, WPARAM wp, LPARAM lp);

bool ScreenFrameworkInit(HWND mainWnd, MultiDirectory *root, const Surface &back, const StringTables *strings,
	ScreenFactory factory)   // 0x4f88d0 (the second call; the first "clear" call is the struct's initial state)
{
	ScreenFramework &f = FW();
	ReleaseShutdownLeftovers();   // PORT16: a former session's blocks kept by a shutdown inside a modal loop
	// PORT: the wheel message: WM_MOUSEWHEEL always (the old MSWHEEL_ROLLMSG of Windows 95 is not produced by pbwin)
	f.root = root;
	f.strings = strings;
	f.screensChain.clear();
	if (!root || !OpenNested(*root, "screens", f.screensChain)) return false;
	Music_LoadSound(0x14, "mo.wav");
	Music_LoadSound(0x15, "click.wav");
	Music_LoadSound(0x16, "alert.wav");
	Music_LoadSound(0x17, "noclick.wav");
	Music_LoadSound(0x18, "help.wav");
	f.arrow = LoadCursorA(nullptr, MAKEINTRESOURCEA(0x6d));
	f.wait = LoadCursorA(nullptr, MAKEINTRESOURCEA(0x73));
	WNDCLASSA wc;
	wc.style = CS_OWNDC | CS_DBLCLKS;
	wc.lpfnWndProc = ScrDialogWndProc;
	wc.cbWndExtra = 4;
	wc.hCursor = f.arrow;
	wc.lpszClassName = "ScrDialogWindowClass";
	if (!RegisterClassA(&wc)) return false;   // the original threw LANGENU 0x429
	// PORT: MyMediaClass (the help engine's window) is not registered: MediaView help is not ported (D-help)
	f.factory = factory;
	f.mainWnd = mainWnd;
	f.back = back;
	return StatusBarInit();
}

void ScreenFrameworkShutdown()   // 0x4f8df0
{
	ScreenFramework &f = FW();
	if (CScreen *s = f.Scr(f.current)) s->Leave(0);
	f.current = -1;
	f.commands.clear();
	if (KeepingShutdownLeftovers()) {   // PORT16: a modal loop is on the stack (ui.h): the blocks are kept until it has ended
		for (auto &o : f.objects) DeferShutdownDelete(std::shared_ptr<void>(std::move(o.second)));
		for (auto &s : f.screens) DeferShutdownDelete(std::shared_ptr<void>(std::move(s.second)));
	}
	f.objects.clear();
	f.screens.clear();
	StatusBarShutdown();
	UnregisterClassA("ScrDialogWindowClass", nullptr);
	for (int id = 0x14; id <= 0x18; id++) Music_FreeSound(id);
	f.history.clear();
	f.modal.clear();
	f.dialogs.clear();
	f.screensChain.clear();
	f.lastMove = -1;
}

// ---- LoadScreenDefinitions 0x4fb7f0: screen.dat through the mount table ("screens" directory, archive member first)
bool LoadScreenDefinitions(const std::string &name)
{
	ScreenFramework &f = FW();
	MultiFile file;
	if (!f.ScreensDir() || !file.Open(name, f.ScreensDir(), true)) return false;   // f.v09 / v18
	std::vector<uint8_t> data(file.Size());
	if (!data.empty() && !file.Read(data.data(), (uint32_t)data.size())) return false;
	return ParseScreenDat(data.data(), data.size(), f.screens, f.objects, f.factory, nullptr);
}

bool ParseScreenDat(const uint8_t *bytes, size_t size, std::map<int, std::unique_ptr<CScreen>> &screens,
	std::map<unsigned, std::unique_ptr<CScreenObject>> &objects, ScreenFactory factory, size_t *consumed)
{
	RecordReader r(bytes, size);
	uint32_t n = 0;
	if (!r.U32(n)) return false;
	for (uint32_t i = 0; i < n; i++) {
		uint32_t id = 0;
		r.U32(id);
		r.Seek(-4);   // peeked for the factory (read, seek -4)
		std::unique_ptr<CScreen> s = factory ? factory((int)id) : std::unique_ptr<CScreen>(new CScreen);
		if (!s->Load(r)) return false;
		int key = s->m_nId;
		screens[key] = std::move(s);   // a later duplicate replaces the earlier screen (map operator[])
	}
	if (!r.U32(n)) return false;
	for (uint32_t i = 0; i < n; i++) {
		uint32_t type = 0;
		if (!r.U32(type)) return false;
		std::unique_ptr<CScreenObject> o;
		switch (type) {
		case 1: o.reset(new CButton); break;
		case 2: o.reset(new CBitmap); break;
		case 3: o.reset(new CText); break;
		case 4: o.reset(new CHotSpot); break;
		case 5: o.reset(new CListBox); break;
		case 6: o.reset(new CEditBox); break;
		default:
			// PORT: the original used the previous object (or an uninitialised pointer); no shipped file has another type
			return false;
		}
		if (!o->Load(r)) return false;
		unsigned key = (unsigned)o->Id();
		objects[key] = std::move(o);
	}
	if (consumed) *consumed = r.Pos();
	return true;   // !f.v10(): Close succeeds (the original does not check that the file was consumed)
}

// ---- screen transitions
void GotoScreen(int id, bool push, int npop)   // 0x4f8f80
{
	ScreenFramework &f = FW();
	if (evlog::On()) evlog::Emit("screen.goto", 0x4f8f80, std::to_string(id) + " " + (push ? "1" : "0") + " " + std::to_string(npop));
	if (f.current != -1) {
		CScreen *cur = f.Scr(f.current);
		if (cur && !cur->Leave(id)) return;
	}
	if (npop < 0) f.history.clear();
	else
		for (; npop > 0 && !f.history.empty(); npop--) f.history.pop_back();   // PORT: popping an empty stack is skipped
	if (push) f.history.push_back(id);
	f.current = id;
	CScreen *s = f.Scr(id);
	if (!s) {   // PORT: the original created a null registry entry and crashed in Enter
		f.current = -1;
		return;
	}
	s->Enter(f.mainWnd, &f.back);
	InvalidateRect(f.mainWnd, nullptr, 0);
}

void InsertBelowTop(int id)   // 0x4f9180
{
	ScreenFramework &f = FW();
	if (evlog::On()) evlog::Emit("screen.below", 0x4f9180, std::to_string(id));
	if (f.history.empty()) { f.history.push_back(id); return; }   // PORT: top() of an empty stack
	int top = f.history.back();
	f.history.pop_back();
	f.history.push_back(id);
	f.history.push_back(top);
}

void GoBack(unsigned n)   // 0x4f93e0 (quirk kept: the history is popped before the current screen may veto)
{
	ScreenFramework &f = FW();
	if (evlog::On()) evlog::Emit("screen.back", 0x4f93e0, std::to_string(n));
	for (; n > 0 && !f.history.empty(); n--) f.history.pop_back();
	if (f.history.empty()) return;   // PORT: top() of an empty stack
	if (f.current != -1) {
		CScreen *cur = f.Scr(f.current);
		if (cur && !cur->Leave(f.history.back())) return;
	}
	f.current = f.history.back();
	if (CScreen *s = f.Scr(f.current)) s->Enter(f.mainWnd, &f.back);
	InvalidateRect(f.mainWnd, nullptr, 0);
}

void RunCommand(unsigned cmd, int objectId)
{
	auto it = FW().commands.find(cmd);
	if (it == FW().commands.end() || !it->second) {   // PORT: the original called the null entry (crash)
		FW().log.push_back("missing command handler " + std::to_string(cmd));
		return;
	}
	it->second(objectId);
}

// ---- Dispatch 0x50a1b0 (inlined in MainWndProc and the edit subclass)
LRESULT Dispatch(HWND h, UINT msg, WPARAM wp, LPARAM lp, bool def)
{
	ScreenFramework &f = FW();
	if (f.current == -1) return DefWindowProcA(h, msg, wp, lp);
	if (!f.modal.empty() && f.modal.back()) {
		CScrDialog *top = f.modal.back();
		if (h == top->m_hWnd || GetParent(h) == top->m_hWnd) return top->WindowProc(h, msg, wp, lp, def);
	}
	auto it = f.dialogs.find(h);
	if (it != f.dialogs.end()) return it->second->WindowProc(h, msg, wp, lp, def);
	CScreen *s = f.Current();
	if (!s) return DefWindowProcA(h, msg, wp, lp);
	return s->HandleMsg(h, msg, wp, lp, def);
}

// ================================================================ CScreen
bool CScreen::Load(RecordReader &r)   // 0x4fb590
{
	uint32_t id = 0, n = 0;
	r.U32(id);
	m_nId = (int)id;
	r.Bytes(m_background, sizeof m_background);
	r.Bytes(m_helpFile, sizeof m_helpFile);
	r.U32(n);
	for (uint32_t i = 0; i < n; i++) {
		uint32_t o = 0;
		if (!r.U32(o)) return false;   // PORT: the original pushed whatever the failed read left
		m_vec0c.push_back(o);
	}
	return true;
}

bool CScreen::RemoveAllObjectsBut(int id)   // 0x4f9ab0
{
	if (m_f99) {
		for (unsigned o : m_vec0c) {
			CScreenObject *p = FW().Obj(o);
			if ((int)o != id && p && !p->Exit()) return false;
		}
	}
	m_vec0c.erase(std::remove_if(m_vec0c.begin(), m_vec0c.end(), [&](unsigned o) { return (int)o != id; }), m_vec0c.end());
	return true;
}

bool CScreen::ReinsertObject(int id)   // 0x4f9b80
{
	auto p = std::find(m_vec0c.begin(), m_vec0c.end(), (unsigned)id);
	if (p == m_vec0c.end()) return false;
	m_vec0c.erase(p);
	m_vec0c.push_back((unsigned)id);
	return true;
}

bool CScreen::AddObject(int id)   // 0x4f9d50
{
	CScreenObject *o = FW().Obj((unsigned)id);
	if (m_f99 && (!o || !o->Init(m_nId, m_surf90))) return false;
	if (std::find(m_vec0c.begin(), m_vec0c.end(), (unsigned)id) == m_vec0c.end()) m_vec0c.push_back((unsigned)id);
	return true;
}

bool CScreen::RemoveObject(int id)   // 0x4f9f50
{
	auto p = std::find(m_vec0c.begin(), m_vec0c.end(), (unsigned)id);
	if (p == m_vec0c.end()) return true;
	CScreenObject *o = FW().Obj((unsigned)id);
	if (m_f99 && o && !o->Exit()) return false;
	m_vec0c.erase(p);
	return true;
}

bool CScreen::SetFocusObject(int id)   // 0x4f9ff0
{
	ScreenFramework &f = FW();
	if (evlog::On()) evlog::Emit("focus", 0x4f9ff0, std::to_string(m_nId) + " " + std::to_string(id));
	if (id == m_nFocus) return true;
	if (m_nFocus != -1) {
		CScreenObject *o = f.Obj((unsigned)m_nFocus);
		if (o && !o->KillFocus()) return false;
		m_nFocus = -1;
	}
	if (id != -1) {
		CScreenObject *o = f.Obj((unsigned)id);
		if (o && o->SetFocus()) {
			m_nFocus = id;
			m_fa4 = true;
		} else {
			return false;
		}
	}
	POINT none{-1, -1};
	if (m_f9c != m_nFocus && m_f9c != 0)
		if (CScreenObject *o = f.Obj((unsigned)m_f9c)) o->MouseLeave(none);
	if (m_nFocus != -1) {
		if (CScreenObject *o = f.Obj((unsigned)m_nFocus)) o->MouseEnter(none);
		m_f9c = m_nFocus;
	}
	return true;
}

// HandleMsg 0x4fa190 (equivalent row; the rules of PORT_M4.md "Q22")
LRESULT CScreen::HandleMsg(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, bool def)
{
	ScreenFramework &f = FW();
	POINT pt;
	auto obj = [&](unsigned id) { return f.Obj(id); };
	switch (msg) {
	case WM_KEYDOWN:
		if (wp == VK_TAB && m_capture.empty()) {
			auto i = std::find(m_vec0c.begin(), m_vec0c.end(), (unsigned)m_nFocus);
			if (i != m_vec0c.end()) {
				for (auto j = i + 1; j != m_vec0c.end(); ++j) {
					CScreenObject *o = obj(*j);
					if (o && o->CanTabTo()) { SetFocusObject((int)*j); return 0; }
				}
			}
			for (auto j = m_vec0c.begin(); j != i; ++j) {
				CScreenObject *o = obj(*j);
				if (o && o->CanTabTo()) { SetFocusObject((int)*j); return 0; }
			}
		}
		if (m_nFocus != -1 && m_fa4)
			if (CScreenObject *o = obj((unsigned)m_nFocus)) return o->HandleMsg(hwnd, msg, wp, lp, def);
		break;
	case WM_ERASEBKGND:
		return 1;
	case WM_COMMAND:
		for (size_t i = 0; i < m_vec0c.size(); i++)
			if (CScreenObject *o = obj(m_vec0c[i])) o->HandleMsg(hwnd, WM_COMMAND, wp, lp, def);
		return 0;
	case WM_CTLCOLOREDIT:   // children of the screen's window: magenta on black (MainWndProc answers first on the main window)
		SetTextColor((HDC)wp, 0xff00ff);
		SetBkColor((HDC)wp, 0);
		return (LRESULT)GetStockObject(BLACK_BRUSH);
	case WM_TIMER: {
		CScreenObject *o = obj((unsigned)wp);
		if (o) return o->HandleMsg(hwnd, WM_TIMER, wp, lp, def);
		break;
	}
	case PB_WM_QUICKHELP:
		// CHelpTopic(m_helpFile).Show() 0x5075d0 (M7: the owner's help title read by pb::help, D-help)
		f.log.push_back(std::string("quick help ") + m_helpFile);
		ShowHelpTopic(std::string(m_helpFile, strnlen(m_helpFile, sizeof m_helpFile)));
		return 0;
	case WM_LBUTTONDBLCLK:
	case WM_RBUTTONDBLCLK:
	case WM_LBUTTONDOWN:
	case WM_LBUTTONUP:
		pt.x = (int)(lp & 0xffff);
		pt.y = (int)((uint32_t)lp >> 16);
		if (!m_capture.empty()) {
			if (CScreenObject *o = obj(m_capture.back())) return o->HandleMsg(hwnd, msg, wp, lp, def);
			break;
		}
		for (size_t i = m_vec0c.size(); i-- > 0;) {
			CScreenObject *o = obj(m_vec0c[i]);
			if (o && o->HitTest(pt)) return o->HandleMsg(hwnd, msg, wp, lp, def);
		}
		break;
	case WM_KEYUP:
	case WM_CHAR:
	case WM_MOUSEWHEEL:
		if (m_nFocus != -1 && m_fa4)
			if (CScreenObject *o = obj((unsigned)m_nFocus)) return o->HandleMsg(hwnd, msg, wp, lp, def);
		break;
	case WM_MOUSEMOVE: {
		if (f.lastMove == lp) return 0;
		f.lastMove = lp;
		pt.x = (int)(lp & 0xffff);
		pt.y = (int)((uint32_t)lp >> 16);
		if (!m_capture.empty()) {
			if (m_f9c != 0) {
				if ((unsigned)m_f9c != m_capture.back()) {
					ReleaseCapture();
					if (CScreenObject *o = obj((unsigned)m_f9c)) o->MouseLeave(pt);
					m_f9c = 0;
				}
				if (m_f9c != 0) {
					SetCapture(m_hWnd);
					if (CScreenObject *o = obj((unsigned)m_f9c)) o->MouseEnter(pt);
					SetFocusObject(m_f9c);
				}
			}
			if (CScreenObject *o = obj(m_capture.back())) return o->HandleMsg(hwnd, WM_MOUSEMOVE, wp, lp, def);
			break;
		}
		for (size_t i = m_vec0c.size(); i-- > 0;) {
			CScreenObject *x = obj(m_vec0c[i]);
			if (!x || !x->HitTest(pt)) continue;
			if (m_f9c != (int)m_vec0c[i] && m_f9c != 0) {
				ReleaseCapture();
				if (CScreenObject *o = obj((unsigned)m_f9c)) o->MouseLeave(pt);
				m_f9c = 0;
			}
			m_f9c = (int)m_vec0c[i];
			if (!(!f.modal.empty() && f.modal.back()->m_hWnd != hwnd)) {
				x->MouseEnter(pt);
				if (x->Type() != 6) SetCapture(m_hWnd);
				if (m_f9c != m_nFocus) SetFocusObject(m_f9c);
				if (m_f9c == m_nFocus) m_fa4 = true;
			}
			m_fa6 = true;
			return x->HandleMsg(hwnd, WM_MOUSEMOVE, wp, lp, def);
		}
		if (m_f9c != 0 && m_fa6) SetCursor(f.arrow);
		if (m_f9c != 0 && m_fa6) {
			CScreenObject *o = obj((unsigned)m_f9c);
			if (!o || o->Type() != 6) {
				ReleaseCapture();
				if (o) o->MouseLeave(pt);
				StatusBarSetText("");
				SetFocusObject(-1);
				m_f9c = 0;
				m_fa4 = false;
				m_fa6 = false;
			}
		}
		break;
	}
	}
	if (def) return DefWindowProcA(hwnd, msg, wp, lp);
	return 0;
}

void CScreen::Capture(int id)   // 0x4fae10
{
	if (id == 0) {
		if (!m_capture.empty()) m_capture.pop_back();
		if (m_capture.empty()) ReleaseCapture();
		return;
	}
	if (m_capture.empty()) SetCapture(m_hWnd);
	m_capture.push_back((unsigned)id);
}

void CScreen::LoadObjectResources()   // 0x4fb020
{
	for (unsigned id : m_vec0c)
		if (CScreenObject *o = FW().Obj(id)) o->LoadResources();
	m_fa7 = true;
}

void CScreen::FreeObjectResources()   // 0x4fb080
{
	for (unsigned id : m_vec0c)
		if (CScreenObject *o = FW().Obj(id)) o->FreeResources();
	m_fa7 = false;
}

bool CScreen::Enter(HWND h, Surface *back)   // 0x4fb0f0
{
	ScreenFramework &f = FW();
	if (evlog::On()) evlog::Emit("screen.enter", 0x4fb0f0, std::to_string(m_nId));
	m_busy = true;
	m_hWnd = h;
	m_surf90 = *back;
	if (!m_surf88.HasPixels()) {
		uint32_t bg = (uint32_t)(uint8_t)m_background[0] | (uint32_t)(uint8_t)m_background[1] << 8 |
			(uint32_t)(uint8_t)m_background[2] << 16 | (uint32_t)(uint8_t)m_background[3] << 24;
		bool load = true;
		if (bg & 0x80000000u) {
			CScreenObject *o = f.Obj(bg & 0x7fffffffu);
			if (o && o->Type() == 2) m_surf88.Load(static_cast<CBitmap *>(o)->m_nameStr, f.ScreensDir(), 0, 0, 1);
		} else if (m_background[0] == 0) {
			load = false;
		} else {
			m_surf88.Load(std::string(m_background, strnlen(m_background, sizeof m_background)), f.ScreensDir(), 0, 0, 1);
			if (!m_surf88.HasPixels()) load = false;
		}
		if (load) m_surf88.SetBitDepth(16);
	}
	if (m_surf88.HasPixels()) m_surf90.BitBlt(0, 0, m_surf90.Width(), m_surf90.Height(), &m_surf88, 0, 0, kRopSrcCopy);
	m_nFocus = -1;
	m_f9c = 0;
	for (unsigned id : m_vec0c) {
		CScreenObject *o = f.Obj(id);
		if (o && !o->Init(m_nId, m_surf90)) return false;
	}
	f.opening = true;
	for (unsigned id : m_vec0c) {
		CScreenObject *o = f.Obj(id);
		if (o && o->CanTabTo() && SetFocusObject((int)id)) break;
	}
	f.opening = false;
	OnEntered();
	m_f98 = false;
	m_f99 = true;
	m_busy = false;
	return true;
}

void CScreen::OnEntered()   // 0x4fb350
{
	if (m_nId != 100 && m_nId != 125 && m_f98) PostMessageA(m_hWnd, PB_WM_QUICKHELP, 0, 0);
}

bool CScreen::Leave(int next)   // 0x4fb380
{
	if (evlog::On()) evlog::Emit("screen.leave", 0x4fb380, std::to_string(m_nId) + " " + std::to_string(next));
	m_busy = true;
	ReleaseCapture();
	m_f99 = false;
	m_surf88.Destroy();
	m_pieces.clear();
	m_disc = Surface();
	for (unsigned id : m_vec0c) {
		CScreenObject *o = FW().Obj(id);
		if (o && !o->Exit()) return false;
	}
	m_busy = false;
	return true;
}

bool CScreen::Paint(const PAINTSTRUCT &ps)   // 0x4fb410
{
	if (m_busy) return false;
	RECT r = ps.rcPaint;
	if (m_surf88.HasPixels())
		m_surf90.BitBlt(r.left, r.top, r.right - r.left, r.bottom - r.top, &m_surf88, r.left, r.top, kRopSrcCopy);
	for (unsigned id : m_vec0c) {
		CScreenObject *o = FW().Obj(id);
		if (o && !o->Draw(ps)) return false;
	}
	return StatusBarDraw();
}

// ================================================================ the status line (TU 116)
bool StatusBarInit()   // 0x4fedc0
{
	ScreenFramework &f = FW();
	f.statusFont = MakeFontFromStrings(0x1f, 0x20, 0x23, 0x24, g_wideScreens ? -16 : -14);   // (PORT, UIX4: the rail is 18 high, letters of 18 would touch its edges)
	f.statusRect = RECT{10, 0x246, 800, 600};
	return true;
}

void StatusBarShutdown()   // 0x4fee10
{
	DeleteObject(FW().statusFont);
	FW().statusFont = nullptr;
}

void StatusBarTick(uint32_t now)   // 0x4fee20
{
	ScreenFramework &f = FW();
	if (f.statusDue != 0 && now > f.statusDue) {
		if (evlog::On()) evlog::Emit("status.show", 0x4fee20, evlog::Q(f.statusPending));
		f.statusShown = f.statusPending;
		f.statusDue = 0;
		InvalidateRect(f.mainWnd, &f.statusRect, 0);
	}
}

bool StatusBarSetText(const std::string &s)   // 0x4fee60
{
	ScreenFramework &f = FW();
	if (evlog::On()) evlog::Emit("status.set", 0x4fee60, evlog::Q(s));
	f.statusPending = s;
	if (!f.modal.empty() && f.modal.back()) {   // a modal dialog: at once
		f.statusDue = timeGetTime();
		StatusBarTick(timeGetTime());
		return true;
	}
	f.statusDue = timeGetTime() + 0xfa;   // 250 ms later (IdleTick / WM_PAINT tick it)
	return true;
}

bool StatusBarSetTextId(unsigned id) { return StatusBarSetText(StatusString(id)); }   // 0x4fef00

bool StatusBarDraw()   // 0x4fef70: into the back surface and straight onto the window
{
	ScreenFramework &f = FW();
	RECT &r = f.statusRect;
	int x = (r.right - r.left) / 2 + r.left, y = r.bottom - 5;
	auto draw = [&](HDC dc) {
		SetTextAlign(dc, 0x1e);
		SetTextColor(dc, 0x64b0f8);
		SetBkColor(dc, 0);
		SetBkMode(dc, TRANSPARENT);
		HGDIOBJ old = SelectObject(dc, (HGDIOBJ)f.statusFont);
		TextOutA(dc, x, y, f.statusShown.data(), (int)f.statusShown.size());
		SelectObject(dc, old);
	};
	if (f.back.HasPixels()) {
		HDC dc = CreateSurfaceDC(f.back);
		draw(dc);
		DeleteDC(dc);
	}
	if (f.mainWnd) {
		HDC dc2 = GetDC(f.mainWnd);
		if (dc2) {
			draw(dc2);
			ReleaseDC(f.mainWnd, dc2);
		}
	}
	return true;
}

// ================================================================ dialogs (subset)
static LRESULT ScrDialogWndProc(HWND h, UINT msg, WPARAM wp, LPARAM lp)   // 0x4f4890 (subset)
{
	switch (msg) {
	case WM_SYSKEYDOWN:
	case WM_SYSKEYUP:
	case WM_SYSCHAR:
	case WM_SYSCOMMAND:
		if (msg != WM_SYSCOMMAND || (wp & 0xfff0) != SC_CLOSE) {
			PostMessageA(FW().mainWnd, msg, wp, lp);
			return 0;
		}
		break;
	}
	return Dispatch(h, msg, wp, lp, true);
}

void CScreen::Shown(ShownPictures &o) const   // PORT (HDG1)
{
	if (!m_f99) return;
	if (m_pieces.empty()) AddShown(o, m_surf88, 0, 0);
	else wideframes::AddPieces(o, m_pieces, m_surf88, 0, 0, false);
	for (unsigned id : m_vec0c)
		if (const CScreenObject *p = FW().Obj(id)) p->Shown(o);
}

void CScrDialog::Shown(ShownPictures &o) const   // PORT (HDG1)
{
	if (const CScreen *content = FW().Scr(m_screenId)) content->Shown(o);
}

void CMessageDialog::Shown(ShownPictures &o) const   // PORT (HDG1): as PaintDlg 0x4f4e30
{
	if (!m_widePieces.empty()) {
		wideframes::AddPieces(o, m_widePieces, m_wide, 0, 0, false);
		CScrDialog::Shown(o);
		return;
	}
	AddShown(o, m_top, 0, 0);
	for (int i = 0, y = m_top.Height(); i < (int)m_rows; i++, y += m_left.Height()) {
		AddShown(o, m_left, 0, y);
		AddShown(o, m_right, m14.Width() - m_right.Width(), y);
	}
	AddShown(o, m_bottom, 0, m14.Height() - m_bottom.Height());
	CScrDialog::Shown(o);
}

HWND CScrDialog::Create(RECT rc)   // 0x4f3eb0
{
	ScreenFramework &f = FW();
	CScreen *content = f.Scr(m_screenId);
	if (!content) return nullptr;   // PORT: the original's registry lookup created a null entry
	if (rc.right - rc.left == 0 || rc.bottom - rc.top == 0)
		rc = RECT{0, 0, content->m_surf88.Width(), content->m_surf88.Height()};
	AdjustWindowRectEx(&rc, 0xc6000000u, 0, 0);
	HWND h = CreateWindowExA(0, "ScrDialogWindowClass", "Pandora's Box", 0xc6000000u, rc.left, rc.top, rc.right - rc.left,
		rc.bottom - rc.top, f.mainWnd, nullptr, nullptr, nullptr);
	if (!h) return nullptr;
	// (ImmAssociateContext(h, 0): PORT, no IME)
	if (!OnCreate(h, rc)) {
		PostMessageA(h, WM_CLOSE, 0, 0);
		return nullptr;
	}
	PostMessageA(f.mainWnd, PB_WM_SHOW_WINDOW, (WPARAM)h, 0);
	PostMessageA(f.mainWnd, PB_WM_TOPMOST, (WPARAM)h, 0);
	f10 = true;
	if (CScreen *cur = f.Current()) cur->SetFocusObject(-1);
	return h;
}

bool CScrDialog::OnCreate(HWND h, RECT rc)   // 0x4f4070
{
	ScreenFramework &f = FW();
	CScreen *content = f.Scr(m_screenId);
	m14.Create(20, 20, 16);
	content->m_f98 = false;
	if (!content->Enter(h, &m14)) return false;
	if (g_wideScreens) Wider(*content);
	m_hWnd = h;
	if (rc.right - rc.left == 0 || rc.bottom - rc.top == 0)
		rc = RECT{0, 0, content->m_surf88.Width(), content->m_surf88.Height()};
	Resize(rc);
	m14.Create(rc.right - rc.left, rc.bottom - rc.top, 16);   // the screen's surface copy shares the block: it follows
	CenterOnMain();
	InvalidateRect(h, nullptr, 0);
	f10 = true;
	return true;
}

void CScrDialog::Resize(RECT rc)   // 0x4f42f0
{
	CScreen *content = FW().Scr(m_screenId);
	if ((rc.right - rc.left == 0 || rc.bottom - rc.top == 0) && content)
		rc = RECT{0, 0, content->m_surf88.Width(), content->m_surf88.Height()};
	AdjustWindowRectEx(&rc, 0xc6000000u, 0, 0);
	SetWindowPos(m_hWnd, nullptr, 0, 0, rc.right - rc.left, rc.bottom - rc.top, SWP_NOMOVE | SWP_NOZORDER);
}

void CScrDialog::CenterOnMain()   // 0x4f43b0
{
	RECT rc, rp;
	GetWindowRect(m_hWnd, &rc);
	GetWindowRect(FW().mainWnd, &rp);
	// PORT: the original's main window (0x82c80000: caption + fixed frame) was sized by AdjustWindowRect around the 800 x 600
	// client (ResizeToScreen 0x446cb0), so its window rectangle on Windows 98 was (-3, -22)-(803, 603) and dialogs were
	// centred on THAT (measured: the retail quit question lies at y 237, not 246). pbwin windows have no frame; the
	// rectangle of the original is used here.
	if (rp.left == 0 && rp.top == 0 && rp.right == 800 && rp.bottom == 600) rp = RECT{-3, -22, 803, 603};
	int w = rc.right - rc.left, h = rc.bottom - rc.top;
	int l = ((rp.right - w - rp.left) >> 1) + rp.left;
	int t = ((rp.bottom - h - rp.top) >> 1) + rp.top;
	SetWindowPos(m_hWnd, nullptr, l, t, 0, 0, SWP_NOSIZE | SWP_NOZORDER);
}

bool CScrDialog::Destroy()   // 0x4f4200
{
	ScreenFramework &f = FW();
	m14.Destroy();
	f10 = false;
	if (!f.modal.empty() && f.modal.back() == this) RunModal(nullptr);
	CScreen *content = f.Scr(m_screenId);
	if (content && !content->Leave(0)) return false;
	SendMessageA(m_hWnd, WM_CLOSE, 0, 0);   // DefWindowProc: DestroyWindow
	if (f11) UpdateWindow(f.mainWnd);
	m_hWnd = nullptr;
	return true;
}

LRESULT CScrDialog::WindowProc(HWND h, UINT msg, WPARAM wp, LPARAM lp, bool def)   // 0x4f4640
{
	ScreenFramework &f = FW();
	switch (msg) {
	case WM_PAINT: {
		if (!m14.HasPixels()) break;
		PAINTSTRUCT ps;
		BeginPaint(h, &ps);
		if (f.current != -1) {
			auto it = f.dialogs.find(h);
			if (it != f.dialogs.end()) it->second->PaintDlg(ps);
			else if (CScreen *s = f.Current()) s->Paint(ps);
		}
		HDC src = CreateSurfaceDC(m14);
		RECT rc = ps.rcPaint;
		BitBlt(ps.hdc, rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top, src, rc.left, rc.top, kRopSrcCopy);
		DeleteDC(src);
		EndPaint(h, &ps);
		return 0;
	}
	case WM_SYSCOMMAND:
		if (wp == SC_CLOSE) {
			PostMessageA(h, PB_WM_ENDMODAL, 0, 0);
			return 0;
		}
		break;
	}
	CScreen *content = f.Scr(m_screenId);
	if (!content) return def ? DefWindowProcA(h, msg, wp, lp) : 0;
	return content->HandleMsg(h, msg, wp, lp, def);
}

bool CScrDialog::PaintDlg(const PAINTSTRUCT &ps)   // 0x4f4800
{
	CScreen *content = FW().Scr(m_screenId);
	if (!content || content->m_busy) return false;
	content->Paint(ps);
	return true;
}

int g_backPlant = 0;

CButton *BackButton(const CScrDialog &d)
{
	CScreen *s = FW().Scr(d.m_screenId);
	if (!s) return nullptr;
	if (g_backPlant == 1)
		for (int i : s->m_vec0c)
			if (auto *b = dynamic_cast<CButton *>(FW().Obj(i)); b && b->m_bShown) return b;
	auto lower = [](std::string t) { for (char &c : t) c = (char)std::tolower((unsigned char)c); return t; };
	for (const char *word : {"cancel", "no", "stay", "ok", "continue"})
		for (size_t i = s->m_vec0c.size(); i-- > 0;) {
			auto *b = dynamic_cast<CButton *>(FW().Obj(s->m_vec0c[i]));
			if (b && b->m_bShown && !b->f2dd && (lower(b->m_label) == word || lower(b->m_caption) == word || lower(b->m_status) == word)) return b;
		}
	for (unsigned id : {0x83u, 0x4b9u, 0x4bau})                  // (a solved puzzle, Credits, About: whatever their words are)
		for (int i : s->m_vec0c)
			if (auto *b = dynamic_cast<CButton *>(FW().Obj(i)); b && (unsigned)i == id && b->m_bShown && !b->f2dd) return b;
	return nullptr;
}

bool BackKey()
{
	if (FW().modal.empty() || FW().modal.back()->m_screenId == -1) return false;
	PostMessageA(FW().modal.back()->m_hWnd, PB_WM_BACK, 0, 0);
	return true;
}

void PressBack(const CScrDialog &d)                             // (a box without such a button: it is not to be left)
{
	if (CButton *b = BackButton(d)) b->Fire();
}

int CScrDialog::DoModal()   // 0x4f4460: its own Peek loop until 0x8066; Esc is re-posted to the main window as SC_CLOSE
{
	ScreenFramework &f = FW();
	CScreen *content = f.Scr(m_screenId);
	int prev = content ? content->m_nFocus : -1;
	PauseStopwatches();   // App::PauseStopwatches 0x444610 (PORT25: the call was missing, src_tu/tu112_scrdialog.cpp 0x4f4460)
	SetFocus(m_hWnd);
	InvalidateRect(m_hWnd, nullptr, 0);
	ReleaseCapture();
	if (content) {
		f.opening = true;
		content->SetFocusObject(-1);
		content->SetFocusObject(prev);
		f.opening = false;
	}
	ShowCursor(1);
	MSG msg;
	for (;;) {
		if (PeekMessageA(&msg, nullptr, 0, 0, PM_REMOVE)) {
			if (msg.message == WM_QUIT) break;
			TranslateMessage(&msg);
			switch (msg.message) {
			case WM_ACTIVATEAPP:
				msg.hwnd = f.mainWnd;
				DispatchMessageA(&msg);
				break;
			case WM_KEYDOWN:
				if (msg.wParam != VK_ESCAPE) DispatchMessageA(&msg);
				else if (!OnEscape()) PostMessageA(f.mainWnd, WM_SYSCOMMAND, SC_CLOSE, 0);
				break;
			case PB_WM_BACK:                                         // PORT (LST2)
				PressBack(*this);
				break;
			case PB_WM_ENDMODAL:
				fc = (int)msg.wParam;
				CloseDialog(this);
				ReleaseCapture();
				ResumeStopwatches();   // App::ResumeStopwatches 0x444630
				return (int)msg.wParam;
			default:
				DispatchMessageA(&msg);
				break;
			}
		} else {
			StatusBarTick(timeGetTime());
			// PORT: the original spun here (a busy loop); the port waits for the next message or timer, and a test
			// hook may act (the headless tests drive the dialog from here)
			if (f.modalIdle) f.modalIdle(this);
			else WaitMessage();
		}
	}
	PostQuitMessage(0);
	ReleaseCapture();
	ResumeStopwatches();   // App::ResumeStopwatches 0x444630
	ShowCursor(0);
	return 0;
}

void OpenDialog(CScrDialog *d)   // 0x4f9560
{
	if (evlog::On()) evlog::Emit("dialog.open", 0x4f9560, std::to_string(d->m_screenId));
	HWND h = d->Create(RECT{});
	if (!h) throw std::runtime_error(LangString(0x42c));
	FW().dialogs[h] = d;
}

void CloseDialog(CScrDialog *d)   // 0x4f9690
{
	if (evlog::On()) evlog::Emit("dialog.close", 0x4f9690, std::to_string(d->m_screenId));
	HWND h = d->m_hWnd;
	if (h) {
		d->Destroy();
		FW().dialogs.erase(h);
	}
}

void DropDialogWindow(CScrDialog *d)   // PORT (ui.h)
{
	HWND h = d->m_hWnd;
	if (h) {
		d->Destroy();
		FW().dialogs.erase(h);
	}
}

void RunModal(CScrDialog *d)   // 0x4f9700
{
	ScreenFramework &f = FW();
	if (evlog::On()) evlog::Emit("dialog.modal", 0x4f9700, std::to_string(d ? d->m_screenId : 0));
	if (evlog::On()) {   // PORT14 (docs/EVENT_LOG.md v5): a media box's layout as numbers (the hook's th_evmediabox)
		if (CMediaDialog *m = dynamic_cast<CMediaDialog *>(d)) {
			RECT r{0, 0, 0, 0};
			GetWindowRect(m->m_hWnd, &r);
			int topic = m->m_view ? m->m_view->m_rcTopic.bottom - m->m_view->m_rcTopic.top : -1;
			evlog::Emit("mediabox", 0x4f6510, std::to_string((int)m->m_rows) + " " + std::to_string(topic) + " " + std::to_string(r.right - r.left) + "," +
				std::to_string(r.bottom - r.top));
		}
	}
	if (!d) {
		if (!f.modal.empty()) f.modal.pop_back();
		if (!f.modal.empty()) SetFocus(f.modal.back()->m_hWnd);
		return;
	}
	f.modal.push_back(d);
	d->DoModal();
}

// ConfirmQuit 0x4ff560: CMessageDialog(0x387, string 1000, 0x80000000) modal; Yes (IDYES 6) quits.
bool ConfirmQuit()
{
	ScreenFramework &f = FW();
	if (f.quitDialog) return false;   // re-entry guard (g_005d4218)
	std::unique_ptr<CMessageDialog> d(new CMessageDialog(0x387, 1000, (int)0x80000000));
	f.quitDialog = d.get();
	bool yes = false;
	try {
		OpenDialog(d.get());
		RunModal(d.get());
		yes = d->fc == 6;
	} catch (const std::exception &e) {
		f.log.push_back(std::string("quit question: ") + e.what());
	}
	if (d->m_hWnd) DropDialogWindow(d.get());   // PORT: a loop ended by WM_QUIT left the window (0x4ff560: no CloseDialog)
	f.quitDialog = nullptr;
	return yes;
}

std::function<int(unsigned id, int type)> g_messageHook;

int ShowMessageId(unsigned id, int type, int def)   // 0x4f6d80 -> ShowText 0x4f6e00
{
	ScreenFramework &f = FW();
	if (evlog::On()) evlog::Emit("msgbox", 0x4f6d80, std::to_string(id) + " " + std::to_string(type) + " " + std::to_string(def));
	if (!(def == -1 || f.modal.empty())) return def;
	f.log.push_back("message " + std::to_string(id));
	if (g_messageHook) return g_messageHook(id, type);
	std::unique_ptr<CMessageDialog> d(new CMessageDialog(0x4b0, id, type));
	int r = 0;
	try {
		OpenDialog(d.get());
		Music_PlaySound(0x16);
		RunModal(d.get());
		r = d->fc;
	} catch (const std::exception &e) {
		f.log.push_back(std::string("message box: ") + e.what());
	}
	if (d->m_hWnd) DropDialogWindow(d.get());   // PORT: WM_QUIT ended the loop (0x4f6e00 deletes the box: no CloseDialog)
	return r;
}

// M8: MessageBox::ShowText 0x4f6e00 (the puzzles' tips and prompts): the same box with a text instead of a string id. The
// test hook sees id 0 (and the text in the log).
int ShowMessageText(const std::string &text, int type, int def)
{
	ScreenFramework &f = FW();
	if (!(def == -1 || f.modal.empty())) return def;
	f.log.push_back("message text " + text);
	if (g_messageHook) return g_messageHook(0, type);
	std::unique_ptr<CMessageDialog> d(new CMessageDialog(0x4b0, text, type, true));
	int r = 0;
	try {
		OpenDialog(d.get());
		Music_PlaySound(0x16);
		RunModal(d.get());
		r = d->fc;
	} catch (const std::exception &e) {
		f.log.push_back(std::string("message box: ") + e.what());
	}
	if (d->m_hWnd) DropDialogWindow(d.get());   // PORT: WM_QUIT ended the loop (0x4f6e00 deletes the box: no CloseDialog)
	return r;
}

// PORT13: MessageBox::ShowMedia 0x4f6ec0 (the city's reward boxes "free", "hint", "free10" of help\message.m20): while no modal
// dialog is open (or def == -1) a CMediaDialog(0x4b0, file, topic, type) opened (OpenDialog 0x4f9560), sound 0x16, RunModal 0x4f9700,
// its answer, the box deleted; else def.
int ShowMessageMedia(const std::string &file, const std::string &topic, int type, int def)
{
	ScreenFramework &f = FW();
	if (!(def == -1 || f.modal.empty())) return def;
	f.log.push_back("message media " + file + " " + topic);
	if (g_messageHook) return g_messageHook(0, type);
	std::unique_ptr<CMediaDialog> d(new CMediaDialog(0x4b0, file, topic, type));
	int r = 0;
	try {
		OpenDialog(d.get());
		Music_PlaySound(0x16);
		RunModal(d.get());
		r = d->fc;
	} catch (const std::exception &e) {
		f.log.push_back(std::string("message box: ") + e.what());
	}
	if (d->m_hWnd) DropDialogWindow(d.get());   // PORT: WM_QUIT ended the loop (0x4f6ec0 deletes the box: no CloseDialog)
	return r;
}

// ================================================================ CMessageDialog (TU 112)
CMessageDialog::CMessageDialog(int screen, unsigned textId, int type)   // 0x4f4be0
	: CScrDialog(screen), m_text(LangString(textId)), m_type(type)
{
}

HWND CMessageDialog::Create(RECT rc)   // 0x4f6060
{
	ScreenFramework &f = FW();
	int n = LangInt(0x29);   // "0" (or absent) = centred lines
	m_leftAlign = n != 0;
	Directory *dir = f.ScreensDir();
	m_left.Load("dia_lft.bmp", dir, 0, 0, 1);
	m_right.Load("dia_rt.bmp", dir, 0, 0, 1);
	m_top.Load("dia_top.bmp", dir, 0, 0, 1);
	m_bottom.Load("dia_btm.bmp", dir, 0, 0, 1);
	m_rows = 1;
	if (g_wideScreens) {                                        // PORT (UIX1): letters of 22, the box as high as they need
		constexpr int pad = 24;
		int inner = 48;
		if (!m_text.empty()) {
			HDC dc = CreateSurfaceDC(f.back);
			m_font = MakeFontFromStrings(0x1f, 0x20, 0x23, 0x24, -kWideEm);
			m_layout.SetFonts(m_font, nullptr);
			m_layout.SetText(m_text);
			const int room = kWideW - 2 * kWideSide - 40;
			m_layout.Wrap(dc, room);
			// lines of about one length, no single word on the last one: as narrow as the same number of lines allows
			const size_t lines = m_layout.Lines().size();
			int narrow = room;
			while (lines > 1 && narrow > room / 2 && (m_layout.Wrap(dc, narrow - 12), m_layout.Lines().size() == lines)) narrow -= 12;
			m_layout.Wrap(dc, narrow);
			DeleteDC(dc);
			const int caps = (int)(kWideEm * wideframes::kCapital + .5);
			int n = (int)m_layout.Lines().size();
			while (n > 1 && m_layout.Lines()[(size_t)n - 1].Len() <= 1) n--;   // (empty lines at the end)
			m_lineStep = m_layout.LineHeight() + 5;
			inner = std::max(inner, m_lineStep * (n - 1) + caps + 2 * pad);
			m_firstLine = kWideTop + (inner - m_lineStep * (n - 1) - caps) / 2 + caps;
		}
		if (WideFrame(inner)) {
			CScrDialog::Create(RECT{0, 0, m_wide.Width(), m_wide.Height()});
			LayoutButtons();
			return m_hWnd;
		}
		if (m_font) DeleteObject(m_font);
		m_font = nullptr;
	}
	unsigned lh = (unsigned)std::max(1, m_left.Height());   // PORT: a missing frame bitmap divided by zero
	if (!m_text.empty()) {
		HDC dc = CreateSurfaceDC(f.back);
		m_font = MakeFontFromStrings(0x1f, 0x20, 0x23, 0x24, -14);
		m_layout.SetFonts(m_font, nullptr);
		m_layout.SetText(m_text);
		m_layout.Wrap(dc, m_top.Width() - m_right.Width() - m_left.Width() - 20);
		DeleteDC(dc);
		m_rows = (unsigned)(int)((float)(int)((m_layout.LineHeight() + 4) * (int)m_layout.Lines().size()) / (float)lh + 0.99);
	}
	if (rc.right - rc.left == 0 || rc.bottom - rc.top == 0) {
		rc = RECT{0, 0, m_top.Width(), (int)(lh * m_rows) + m_bottom.Height() + m_top.Height()};
	} else {
		m_rows = (unsigned)(rc.bottom - m_bottom.Height() - m_top.Height() - rc.top);
		unsigned q = m_rows / lh;
		if (lh * q != m_rows) q++;
		m_rows = q;
		if (rc.right - rc.left != m_top.Width()) rc.right = m_top.Width() + rc.left;
		rc.bottom = (int)(lh * q) + m_bottom.Height() + m_top.Height();
	}
	CScrDialog::Create(rc);
	LayoutButtons();
	return m_hWnd;
}

bool CMessageDialog::Destroy()   // 0x4f63c0
{
	if (m_font) DeleteObject(m_font);
	m_font = nullptr;
	return CScrDialog::Destroy();
}

bool CMessageDialog::PaintDlg(const PAINTSTRUCT &ps)   // 0x4f4e30 (equivalent row)
{
	CScreen *content = FW().Scr(m_screenId);
	if (!content || content->m_busy) return false;
	if (m_wide.HasPixels()) {                                   // PORT (UIX1)
		m14.BitBlt(0, 0, m_wide.Width(), m_wide.Height(), &m_wide, 0, 0, kRopSrcCopy);
		if (!m_text.empty()) {
			HDC dc = CreateSurfaceDC(m14);
			SetTextAlign(dc, m_leftAlign ? 0x18 : 0x1e);
			SetTextColor(dc, 0xf3f);
			SetBkColor(dc, 0);
			SetBkMode(dc, TRANSPARENT);
			HGDIOBJ old = SelectObject(dc, (HGDIOBJ)m_font);
			int y = m_firstLine;
			for (const TlLine &l : m_layout.Lines()) {
				if (l.Len() != 1) TextOutA(dc, m_leftAlign ? kWideSide + 20 : kWideW / 2, y, m_text.data() + l.first, l.Len());
				y += m_lineStep;
			}
			SelectObject(dc, old);
			DeleteDC(dc);
		}
		return CScrDialog::PaintDlg(ps);
	}
	m14.Clear(0x2d85dd);
	m14.BitBlt(0, 0, m_top.Width(), m_top.Height(), &m_top, 0, 0, kRopSrcCopy);
	int y = m_top.Height();
	for (unsigned i = 0; i < m_rows; i++) {
		m14.BitBlt(0, y, m_left.Width(), m_left.Height(), &m_left, 0, 0, kRopSrcCopy);
		m14.BitBlt(m14.Width() - m_right.Width(), y, m_right.Width(), m_right.Height(), &m_right, 0, 0, kRopSrcCopy);
		y += m_left.Height();
	}
	m14.BitBlt(0, m14.Height() - m_bottom.Height(), m_bottom.Width(), m_bottom.Height(), &m_bottom, 0, 0, kRopSrcCopy);
	if (!m_text.empty()) {
		HDC dc = CreateSurfaceDC(m14);
		SetTextAlign(dc, m_leftAlign ? 0x18 : 0x1e);
		SetTextColor(dc, 0xf3f);
		SetBkColor(dc, 0);
		SetBkMode(dc, TRANSPARENT);
		HGDIOBJ old = SelectObject(dc, (HGDIOBJ)m_font);
		int ty = m_top.Height() + 0x12;
		int tx = m_leftAlign ? m_left.Width() + 10 : (int)((unsigned)m_top.Width() >> 1);
		for (const TlLine &l : m_layout.Lines()) {
			if (l.Len() != 1) TextOutA(dc, tx, ty, m_text.data() + l.first, l.Len());   // a one-byte line (a CR) is not drawn
			ty += m_layout.LineHeight() + 4;
		}
		SelectObject(dc, old);
		DeleteDC(dc);
	}
	return CScrDialog::PaintDlg(ps);
}

bool CMessageDialog::WideFrame(int inner)   // PORT (UIX1)
{
	const double z = kWideZoom;
	const int h = kWideTop + inner + kWideFoot, foot = kWideTop + inner;
	if (!m_tileDisc.HasPixels()) m_tileDisc.Load("gldt458.bmp", FW().ScreensDir(), 0, 0, 1);   // (the leather of the help box; the disc's own box is one flat colour here)
	if (m_tileDisc.HasPixels()) m_tileDisc.SetBitDepth(16);
	for (Surface *s : {&m_tileDisc, &m_left, &m_right, &m_top, &m_bottom}) if (!s->HasPixels()) return false;
	const RECT all{0, 0, kWideW, h}, field{0, kWideTop, kWideW, foot};
	auto part = [&](const Surface &s, int x, int y, const RECT &c) { wideframes::Piece(m_widePieces, s, RECT{0, 0, s.Width(), s.Height()}, x, y, c, z); };
	m_widePieces.clear();
	for (int y = kWideTop; y < foot; y += (int)(m_tileDisc.Height() * z)) part(m_tileDisc, kWideSide, y, RECT{kWideSide, kWideTop, kWideW - kWideSide, foot});
	for (int y = kWideTop; y < foot; y += (int)(m_left.Height() * z)) {
		part(m_left, 0, y, field);
		part(m_right, kWideW - kWideSide, y, field);
	}
	part(m_top, 0, 0, RECT{0, 0, kWideW, kWideTop});
	wideframes::Folded(m_widePieces, m_bottom, 0, foot, z, 43, (kWideFoot - (int)(m_bottom.Height() * z)) / 2, all);   // (its wood higher, for buttons of 48)
	if (wideframes::Compose(m_wide, kWideW, h, nullptr, m_widePieces)) return true;
	m_widePieces.clear();
	m_wide = Surface();
	return false;
}

void CMessageDialog::WideButtons(const std::vector<unsigned> &ids, unsigned focus)   // PORT (UIX1): in the middle of the wood, even gaps
{
	ScreenFramework &f = FW();
	CScreen *s = f.Scr(m_screenId);
	int w = 200, all = 0, n = (int)ids.size();
	std::vector<int> each;
	for (unsigned id : ids) {
		auto *b = dynamic_cast<CButton *>(f.Obj(id));
		each.push_back(b ? wideframes::ButtonWidth(*b, w) : 0);
		all += each.back();
	}
	const int gap = (kWideW - all) / (n + 1), top = m_wide.Height() - kWideFoot + 13;
	int x = gap;
	for (int k = 0; k < n; k++) {
		if (auto *b = dynamic_cast<CButton *>(f.Obj(ids[(size_t)k]))) wideframes::LargerButton(*b, RECT{x, top, x + each[(size_t)k], top + wideframes::kButtonH});
		x += each[(size_t)k] + gap;
	}
	s->SetFocusObject((int)focus);
}

void CMessageDialog::LayoutButtons()   // 0x4f50a0
{
	ScreenFramework &f = FW();
	CScreen *s = f.Scr(m_screenId);
	if (!s) return;
	RECT cl;
	GetClientRect(m_hWnd, &cl);
	auto btn = [&](unsigned id) { return dynamic_cast<CButton *>(f.Obj(id)); };
	auto place = [&](CButton *b, int x) {   // on the bottom edge, 15 pixels above it; the label 2 pixels down
		if (!b) return;
		RECT r = *b->GetRect();
		RECT rc{x, 0, r.right - r.left + x, 0};
		rc.top = cl.bottom - (r.bottom - r.top) - 15;
		rc.bottom = r.bottom - r.top + rc.top;
		b->SetRect(rc);
		b->txt.y += 2;
		if (b->m_bShown) b->Invalidate();
	};
	auto W = [](CButton *b) { return b ? b->GetRect()->right - b->GetRect()->left : 0; };
	int t = m_type;
	if (m_wide.HasPixels()) {                                   // PORT (UIX1): the same buttons for each type
		const std::vector<unsigned> ids = t == (int)0x80000000 ? std::vector<unsigned>{0x4bb, 0x4bc} : t == 4 ? std::vector<unsigned>{0x4b1, 0x4b2} : t == 0x10000000 ? std::vector<unsigned>{0x4b4, 0x4b5} :
			t == 0x20000000 ? std::vector<unsigned>{0x4b6, 0x4b5} : t == 0 ? std::vector<unsigned>{0x4b0} : t == 6 ? std::vector<unsigned>{0x4b3} : t == 0x40000000 ? std::vector<unsigned>{0x4b8} :
			t == 3 ? std::vector<unsigned>{0x4b1, 0x4b2, 0x4b3} : std::vector<unsigned>{};
		if (ids.empty()) return;
		s->RemoveAllObjectsBut(0x4e2);
		for (unsigned id : ids) s->AddObject((int)id);
		WideButtons(ids, t == 3 ? 0x4b3 : ids[0]);
		return;
	}
	unsigned topW = (unsigned)m_top.Width();
	unsigned a = 0, b2 = 0;
	if (t == 4 || t == (int)0x80000000 || t == 0x10000000 || t == 0x20000000) {
		if (t == (int)0x80000000) { a = 0x4bb; b2 = 0x4bc; }
		else if (t == 4) { a = 0x4b1; b2 = 0x4b2; }
		else if (t == 0x10000000) { a = 0x4b4; b2 = 0x4b5; }
		else { a = 0x4b6; b2 = 0x4b5; }
		s->RemoveAllObjectsBut(0x4e2);
		s->AddObject((int)a);
		s->AddObject((int)b2);
		s->SetFocusObject((int)a);
		CButton *p = btn(a);
		float gap = ((float)topW - (float)(W(p) * 2)) * (float)(1.0 / 3.0);
		place(p, (int)gap);
		CButton *q = btn(b2);
		place(q, (int)(gap + gap + (float)W(q)));
	} else if (t == 0 || t == 6 || t == 0x40000000) {
		unsigned id = t == 0 ? 0x4b0 : t == 6 ? 0x4b3 : 0x4b8;
		s->RemoveAllObjectsBut(0x4e2);
		s->AddObject((int)id);
		s->SetFocusObject((int)id);
		CButton *p = btn(id);
		place(p, (int)(topW >> 1) - W(p) / 2);
	} else if (t == 3) {
		s->RemoveAllObjectsBut(0x4e2);
		s->AddObject(0x4b1);
		s->AddObject(0x4b2);
		s->AddObject(0x4b3);
		s->SetFocusObject(0x4b3);
		CButton *p = btn(0x4b1);
		float gap = (float)(((double)topW - (double)(W(p) * 3)) * 0.25);
		place(p, (int)gap);
		CButton *q = btn(0x4b2);
		place(q, (int)(gap + gap + (float)W(q)));
		CButton *r3 = btn(0x4b3);
		double g3 = gap * 3.0;
		place(r3, (int)(g3 + W(r3) * 2));
	}
}

} // namespace pb
