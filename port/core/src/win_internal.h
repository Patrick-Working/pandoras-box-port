// win_internal.h -- shared state of pbwin (pb/win.h): windows, queues, timers, key state. Private to win_*.cpp.
#ifndef PB_WIN_INTERNAL_H
#define PB_WIN_INTERNAL_H
#include "pb/win.h"

#include <deque>
#include <map>
#include <memory>
#include <thread>
#include <vector>

namespace pbwin {
namespace detail {

struct Class {
	WNDCLASSA wc;
	std::string name;           // as registered (lookup is case-insensitive, as Win32 atoms)
};

struct Wnd {
	HWND h = nullptr;
	Class *cls = nullptr;
	WNDPROC proc = nullptr;
	std::string title;
	DWORD style = 0, exStyle = 0;
	HINSTANCE inst = nullptr;
	Wnd *parent = nullptr;      // WS_CHILD windows
	Wnd *owner = nullptr;       // top-level popups
	std::vector<Wnd *> children;   // z-order: back() is the top-most child
	RECT rect;                  // parent client coordinates (children) or frame coordinates (top-level)
	std::vector<LONG_PTR> extra;
	LONG_PTR userData = 0;
	bool visible = false, enabled = true, iconic = false, topmost = false, destroying = false;
	pb::Region update;          // client coordinates
	bool erase = false;         // the next BeginPaint sends WM_ERASEBKGND
	// PORT23: a CS_OWNDC window's paint regions between BeginPaint and EndPaint (innermost last): Windows' own DC keeps the paint's
	// clipping, so a GetDC of that window inside its paint draws only inside the update region (see GetDC in win_window.cpp)
	std::vector<pb::Region> ownPaint;
};

// a raw input event; the target window and the final message are decided when it is read (Win32 rule)
struct Input {
	UINT msg = 0;               // WM_MOUSEMOVE, WM_xBUTTONDOWN/UP, WM_MOUSEWHEEL, WM_KEYDOWN/UP, WM_SYSKEY*, WM_CHAR
	POINT pt;                   // frame coordinates (mouse)
	WPARAM wp = 0;
	LPARAM lp = 0;
	DWORD time = 0;
	Source src = Source::Mouse;
	bool neutral = false;       // InputNeutralMove
	UINT vk = 0;                // keys: generic virtual key
	int side = 0;
	bool down = false;          // keys
	HWND target = nullptr;      // PORT21 test hook (InputMouseWheelTo): the wheel's window as the harness names it (else the focus rule)
};

struct Timer {
	HWND h = nullptr;
	UINT_PTR id = 0;
	UINT elapse = 0;
	uint64_t due = 0;           // platform ms
	TIMERPROC proc = nullptr;
};

struct ClickTrack {
	DWORD time = 0;
	POINT pt;
	HWND h = nullptr;
	UINT button = 0;            // the down message
	bool valid = false;
};

struct State {
	Platform *platform = nullptr;
	Config cfg;
	std::thread::id uiThread;
	uint64_t clockBase = 0;     // platform ms at Init
	DWORD paintAdd = 0;         // EVT2: the paint steps added to timeGetTime (Config::paintStepMs)
	HWND lastPaint = nullptr;   // EVT2: the window of the WM_PAINT the last plain PeekMessage(PM_REMOVE) returned (null: other / idle)
	long paintChain = 0;        // PORT26: repaints of lastPaint after the chain's first (EventHooks::paintBreak, docs/EVENT_LOG.md v8)
	bool paintHeld = false;   // GLT1 (win_queue.cpp): a window that asks for its next picture while it paints had to wait once

	std::map<std::string, std::unique_ptr<Class>> classes;   // key: upper-case name
	std::map<uintptr_t, std::unique_ptr<Wnd>> windows;
	std::vector<Wnd *> tops;    // top-level windows, z-order: back() is the top-most
	uintptr_t nextHandle = 0x10000;
	HWND mainWnd = nullptr;

	// queues (guarded by `lock`: PostMessage may come from another thread)
	std::mutex lock;
	std::deque<MSG> posted;
	std::deque<Input> input;
	bool quit = false;
	int quitCode = 0;

	std::vector<Timer> timers;
	int systemTimers = 0;       // EVT1: > 0 while a system control of pbwin (EDIT's caret) sets / kills its own timer (not the game's)
	UINT nextAtom = 0xC000;
	std::map<std::string, UINT> atoms;

	// input state
	HWND capture = nullptr, focus = nullptr, active = nullptr, lastActive = nullptr, lastMouseWnd = nullptr;
	bool appActive = true;
	POINT cursor{-1, -1};       // GetCursorPos (frame); (-1, -1) until the first input
	bool cursorKnown = false;
	BYTE syncKeys[256] = {};    // GetKeyState: bit 7 down, bit 0 toggle
	BYTE asyncKeys[256] = {};   // GetAsyncKeyState: bit 7 down, bit 0 toggle
	bool asyncPressed[256] = {};
	ClickTrack click;
	MSG lastMsg;                // GetMessageTime / GetMessagePos

	// cursor
	std::vector<std::unique_ptr<Cursor>> cursors;
	HCURSOR cursorShape = nullptr;
	int cursorCount = 0;        // ShowCursor display counter (shown while >= 0)

	// frame
	pb::Surface screen;
	pb::Region screenDirty;
	uint64_t lastPresent = 0;
	std::vector<std::unique_ptr<DC>> dcs;
};

State &S();
Wnd *W(HWND h);                 // nullptr when not a live window
Wnd *Root(Wnd *w);              // the top-level ancestor
POINT ClientOrigin(Wnd *w);     // frame coordinates of the client (0, 0)
RECT FrameRect(Wnd *w);         // window rectangle in frame coordinates
bool Visible(Wnd *w);           // the window and all its ancestors are visible
pb::Region VisibleRegion(Wnd *w);   // frame coordinates
Wnd *HitWindow(POINT pt);       // deepest visible window under a frame point
bool OnUiThread();
uint64_t NowMs();
void MarkScreenDirty(const pb::Region &r);
void ActivateWindow(Wnd *w, int how);   // SetActiveWindow inside the application (WA_ACTIVE / WA_CLICKACTIVE)
void RemoveTimersOf(HWND h);
void ForgetWindowInput(HWND h);
void SynthesizeMouseMove();     // PORT10: Win32's move after a window change under the pointer (win_queue.cpp)
std::string UpperName(const char *s);

} // namespace detail
} // namespace pbwin
#endif
