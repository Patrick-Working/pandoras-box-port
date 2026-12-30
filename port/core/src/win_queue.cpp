// win_queue.cpp -- pbwin message queue, input, timers, clock and key state (pb/win.h; milestone M4,
// docs/PORT_M4.md).
//
// Retrieval order of PeekMessage / GetMessage (Win32's): posted messages (FIFO) -> WM_QUIT (PostQuitMessage; returned
// whatever the filter, as Win32 documents) -> input messages (FIFO; the target window, the client coordinates and a
// double click are decided when the message is read, so a capture set while handling a button-down already gets the
// button-up: CScreen::Capture 0x4fae10) -> WM_PAINT (generated while a visible window has a non-empty update region)
// -> WM_TIMER (generated when a timer is due; one pending message per timer, no backlog).
// PORT: the position of WM_QUIT relative to input messages is not documented by Microsoft; after the posted
// messages is the choice made here (no game path depends on it: the game posts WM_QUIT only from DoModal 0x4f4460
// when its own loop sees WM_QUIT, and from App::Shutdown through PostQuitMessage).
#include "win_internal.h"

#include <algorithm>
#include <cstdlib>

namespace pbwin {
namespace detail {

static bool RangeMatch(UINT msg, UINT min, UINT max)
{
	return (min == 0 && max == 0) || (msg >= min && msg <= max);
}

static bool IsChildOf(Wnd *v, Wnd *root)
{
	for (; v; v = v->parent)
		if (v == root) return true;
	return false;
}

static bool HwndMatch(HWND msgWnd, HWND filter)
{
	if (!filter) return true;
	return msgWnd == filter || IsChildOf(W(msgWnd), W(filter));
}

void RemoveTimersOf(HWND h)
{
	auto &t = S().timers;
	t.erase(std::remove_if(t.begin(), t.end(), [h](const Timer &x) { return x.h == h; }), t.end());
}

void ForgetWindowInput(HWND h)
{
	State &s = S();
	if (s.lastMouseWnd == h) s.lastMouseWnd = nullptr;
	if (s.click.h == h) s.click.valid = false;
}

static WPARAM MouseKeys()
{
	State &s = S();
	WPARAM k = 0;
	if (s.asyncKeys[VK_LBUTTON] & 0x80) k |= MK_LBUTTON;
	if (s.asyncKeys[VK_RBUTTON] & 0x80) k |= MK_RBUTTON;
	if (s.asyncKeys[VK_MBUTTON] & 0x80) k |= MK_MBUTTON;
	if (s.asyncKeys[VK_SHIFT] & 0x80) k |= MK_SHIFT;
	if (s.asyncKeys[VK_CONTROL] & 0x80) k |= MK_CONTROL;
	return k;
}

static UINT SideKey(UINT vk, int side)
{
	if (side == 0) return 0;
	switch (vk) {
	case VK_SHIFT: return side == 1 ? VK_LSHIFT : VK_RSHIFT;
	case VK_CONTROL: return side == 1 ? VK_LCONTROL : VK_RCONTROL;
	case VK_MENU: return side == 1 ? VK_LMENU : VK_RMENU;
	}
	return 0;
}

// key down / up into a 256-entry state (bit 7 down, bit 0 toggle). The generic VK_SHIFT / VK_CONTROL / VK_MENU entry
// is down while either side is down.
static void ApplyKey(BYTE *keys, UINT vk, int side, bool down, bool repeat)
{
	vk &= 0xff;
	UINT sk = SideKey(vk, side);
	if (down) {
		if (!repeat && !(keys[vk] & 0x80)) keys[vk] ^= 1;   // toggle on each new press (CAPITAL, NUMLOCK, SCROLL ...)
		keys[vk] |= 0x80;
		if (sk) keys[sk] |= 0x80;
	} else {
		if (sk) {
			keys[sk] &= 0x7f;
			UINT other = sk ^ 1;   // VK_LSHIFT 0xA0 <-> VK_RSHIFT 0xA1 etc.
			if (!(keys[other] & 0x80)) keys[vk] &= 0x7f;
		} else {
			keys[vk] &= 0x7f;
		}
	}
}

static void PushInput(const Input &in)
{
	S().input.push_back(in);
}

// PORT10: the mouse move Windows sends when the windows under a RESTING pointer change. Win32 marks the input queue
// "mouse moved" when a window is shown, hidden, moved / restacked or destroyed and when the capture is released or passes
// to another window (NT: zzzSetFMouseMoved; ReactOS / Wine send a zero-distance mouse event for the release); the next
// read then delivers one WM_MOUSEMOVE at the CURRENT pointer position, routed like any move (the capture window, else the
// window under the pointer). The game sees it: a dialog opened under the pointer gets a move, and CScreen::HandleMsg
// 0x4fa190 ends the hover / focus highlight its Enter set (proved with the rebuilt exe, BLD9: the Load dialog equals retail
// at 0 px with the move replayed). A move already waiting as the last input stands for it (Win32 merges moves).
void SynthesizeMouseMove()
{
	State &s = S();
	if (!s.cfg.synthMouseMoves || !s.cursorKnown) return;
	if (!s.input.empty() && s.input.back().msg == WM_MOUSEMOVE) return;
	Input in;
	in.msg = WM_MOUSEMOVE;
	in.pt = s.cursor;
	in.wp = MouseKeys();
	in.time = timeGetTime();
	in.src = Source::Mouse;
	PushInput(in);
}

} // namespace detail

using namespace detail;

// ================================================================ clock and timers

DWORD timeGetTime()
{
	State &s = S();
	return (DWORD)(s.cfg.clockStart + (s.platform->NowMs() - s.clockBase) + s.paintAdd);
}

DWORD GetTickCount() { return timeGetTime(); }   // PORT: same 1 ms clock (Win32's ticks every 10-16 ms)

void SetClockForTest(DWORD now)
{
	State &s = S();
	s.cfg.clockStart += now - timeGetTime();   // (unsigned: wraps like the clock itself)
}

// PORT13: the timers' clock = timeGetTime's (the platform's milliseconds plus the paint steps): one clock for both, as on Windows and
// in the hook's `set timers virtual` (docs/EVENT_LOG.md 3b); before, a paint step moved timeGetTime but not the timers' due times
static uint64_t TimerNow() { return NowMs() + S().paintAdd; }
UINT timeBeginPeriod(UINT) { return 0; }
UINT timeEndPeriod(UINT) { return 0; }
void Sleep(DWORD ms) { S().platform->Sleep(ms); }

EventHooks &Hooks()
{
	static EventHooks h;
	return h;
}

UINT_PTR SetTimer(HWND h, UINT_PTR id, UINT elapse, TIMERPROC proc)
{
	State &s = S();
	if (Hooks().timerSet && !s.systemTimers) Hooks().timerSet(h, id, elapse);
	if (h && !W(h)) return 0;
	if (elapse < USER_TIMER_MINIMUM) elapse = USER_TIMER_MINIMUM;   // Win32 raises shorter periods to 10 ms
	if (elapse > 0x7fffffff) elapse = 0x7fffffff;
	if (!h) {   // thread timer: a new id unless an existing one is named
		bool exists = false;
		for (const Timer &t : s.timers)
			if (!t.h && t.id == id && id) exists = true;
		if (!exists) {
			UINT_PTR n = 1;
			for (bool used = true; used;) {
				used = false;
				for (const Timer &t : s.timers)
					if (!t.h && t.id == n) { used = true; n++; }
			}
			id = n;
		}
	}
	uint64_t now = TimerNow();
	for (Timer &t : s.timers)
		if (t.h == h && t.id == id) {   // same window and id: replaced, the period restarts
			t.elapse = elapse;
			t.due = now + elapse;
			t.proc = proc;
			return h ? (id ? id : 1) : id;
		}
	Timer t;
	t.h = h;
	t.id = id;
	t.elapse = elapse;
	t.due = now + elapse;
	t.proc = proc;
	s.timers.push_back(t);
	return h ? (id ? id : 1) : id;
}

BOOL KillTimer(HWND h, UINT_PTR id)
{
	if (Hooks().timerKill && !S().systemTimers) Hooks().timerKill(h, id);
	auto &v = S().timers;
	size_t n = v.size();
	v.erase(std::remove_if(v.begin(), v.end(), [h, id](const Timer &t) { return t.h == h && t.id == id; }), v.end());
	return v.size() != n;
}

uint32_t NextTimerDelay()
{
	State &s = S();
	if (s.timers.empty()) return INFINITE;
	uint64_t now = TimerNow(), best = UINT64_MAX;
	for (const Timer &t : s.timers) best = std::min(best, t.due);
	if (best <= now) return 0;
	uint64_t d = best - now;
	return d >= INFINITE ? INFINITE - 1 : (uint32_t)d;
}

// ================================================================ input from the front ends

void InputMouseMove(int x, int y, Source src)
{
	State &s = S();
	// Win32 generates no WM_MOUSEMOVE without a change of position (the scaled frame can map several window pixels
	// to one frame pixel)
	if (s.cursorKnown && s.cursor.x == x && s.cursor.y == y) return;
	s.cursor = POINT{x, y};
	s.cursorKnown = true;
	Input in;
	in.msg = WM_MOUSEMOVE;
	in.pt = s.cursor;
	in.wp = MouseKeys();
	in.time = timeGetTime();
	in.src = src;
	// Win32 merges a move into a move that is still the last unread input
	if (!s.input.empty() && s.input.back().msg == WM_MOUSEMOVE) {
		s.input.back() = in;
		return;
	}
	PushInput(in);
}

// PORT test hooks (EVT1, tests/evt_run.cpp): the rebuilt exe's test harness (src_test/testhook.cpp th_make) hands the game a
// WM_MOUSEMOVE for every scripted move, also at the point the pointer rests on, and never merges two; its `cursor` command and its
// GetCursorPos before the first move (the main window's centre) move the pointer without a message.
void InputMouseMoveForced(int x, int y)
{
	State &s = S();
	s.cursor = POINT{x, y};
	s.cursorKnown = true;
	Input in;
	in.msg = WM_MOUSEMOVE;
	in.pt = s.cursor;
	in.wp = MouseKeys();
	in.time = timeGetTime();
	in.src = Source::Mouse;
	PushInput(in);
}

void InputMouseDouble(int button, int x, int y)   // PORT20 (above): th_make's injected WM_xBUTTONDBLCLK
{
	State &s = S();
	if (button < 0 || button > 1) return;
	s.cursor = POINT{x, y};
	s.cursorKnown = true;
	static const UINT vk[2] = {VK_LBUTTON, VK_RBUTTON};
	ApplyKey(s.asyncKeys, vk[button], 0, true, false);
	s.asyncPressed[vk[button]] = true;
	Input in;
	in.msg = button ? WM_RBUTTONDBLCLK : WM_LBUTTONDBLCLK;
	in.pt = POINT{x, y};
	in.wp = MouseKeys();
	in.time = timeGetTime();
	in.src = Source::Mouse;
	in.vk = vk[button];
	in.down = true;
	PushInput(in);
}

void SetCursorQuiet(int x, int y)
{
	State &s = S();
	s.cursor = POINT{x, y};
	s.cursorKnown = true;
}

void InputNeutralMove(int x, int y)
{
	State &s = S();
	if (s.cursorKnown && s.cursor.x == x && s.cursor.y == y) return;
	InputMouseMove(x, y, Source::Touch);
	if (!s.input.empty() && s.input.back().msg == WM_MOUSEMOVE) s.input.back().neutral = true;
}

void InputMouseButton(int button, bool down, int x, int y, Source src)
{
	State &s = S();
	if (button < 0 || button > 2) return;
	if (!s.cursorKnown || s.cursor.x != x || s.cursor.y != y) InputMouseMove(x, y, src);   // the move comes first
	static const UINT vk[3] = {VK_LBUTTON, VK_RBUTTON, VK_MBUTTON};
	static const UINT downMsg[3] = {WM_LBUTTONDOWN, WM_RBUTTONDOWN, WM_MBUTTONDOWN};
	ApplyKey(s.asyncKeys, vk[button], 0, down, false);
	if (down) s.asyncPressed[vk[button]] = true;
	Input in;
	in.msg = down ? downMsg[button] : downMsg[button] + 1;
	in.pt = POINT{x, y};
	in.wp = MouseKeys();
	in.time = timeGetTime();
	in.src = src;
	in.vk = vk[button];
	in.down = down;
	PushInput(in);
}

void InputMouseWheel(int delta, int x, int y)
{
	Input in;
	in.msg = WM_MOUSEWHEEL;
	in.pt = POINT{x, y};
	in.wp = ((WPARAM)(WORD)(SHORT)delta << 16) | MouseKeys();
	in.lp = MAKELPARAM(x, y);   // screen (frame) coordinates
	in.time = timeGetTime();
	PushInput(in);
}

// PORT21 test hook (the harness's `wheel X Y D [child]`, src_test/testhook.cpp th_make): WM_MOUSEWHEEL of delta D (high word of wParam,
// the buttons' state in the low word; lParam the screen point) to the window TARGET (null: the focus window), as the exe's hook injects it
void InputMouseWheelTo(HWND target, int delta, int x, int y)
{
	State &s = S();
	s.cursor = POINT{x, y};
	s.cursorKnown = true;
	Input in;
	in.msg = WM_MOUSEWHEEL;
	in.pt = POINT{x, y};
	in.wp = ((WPARAM)(WORD)(SHORT)delta << 16) | (WORD)MouseKeys();
	in.lp = MAKELPARAM(x, y);
	in.time = timeGetTime();
	in.target = target;
	PushInput(in);
}

void InputKey(UINT vk, int side, bool down, bool repeat, UINT scan, bool extended)
{
	State &s = S();
	vk &= 0xff;
	ApplyKey(s.asyncKeys, vk, side, down, repeat);
	if (down) {
		s.asyncPressed[vk] = true;
		if (UINT sk = SideKey(vk, side)) s.asyncPressed[sk] = true;
	}
	bool altHeld = (s.asyncKeys[VK_MENU] & 0x80) != 0;
	bool ctrlHeld = (s.asyncKeys[VK_CONTROL] & 0x80) != 0;
	bool altCtx = vk == VK_MENU ? true : altHeld;
	// WM_SYSKEY*: with Alt held or for the Alt key itself, but not with Ctrl (Ctrl + Alt = AltGr); and F10
	bool sys = (altCtx && !ctrlHeld) || vk == VK_F10;
	Input in;
	in.msg = sys ? (down ? WM_SYSKEYDOWN : WM_SYSKEYUP) : (down ? WM_KEYDOWN : WM_KEYUP);
	in.wp = vk;
	DWORD lp = 1 | (scan & 0xff) << 16 | (extended ? 1u << 24 : 0) | (sys && altCtx ? 1u << 29 : 0);
	if (!down) lp |= 1u << 30 | 1u << 31;
	else if (repeat) lp |= 1u << 30;
	in.lp = (LPARAM)(LONG)lp;
	in.time = timeGetTime();
	in.vk = vk;
	in.side = side;
	in.down = down;
	in.pt = s.cursor;
	PushInput(in);
}

void InputChar(BYTE ch)
{
	Input in;
	in.msg = WM_CHAR;
	in.wp = ch;
	in.lp = 1;
	in.time = timeGetTime();
	in.pt = S().cursor;
	PushInput(in);
}

bool InputPending()
{
	State &s = S();
	std::lock_guard<std::mutex> g(s.lock);
	return !s.posted.empty() || !s.input.empty() || s.quit;
}

// ================================================================ posting and sending

BOOL PostMessageA(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
	State &s = S();
	bool ui = OnUiThread();
	if (ui && h && !W(h)) return 0;   // ERROR_INVALID_WINDOW_HANDLE (checked on the UI thread only)
	MSG m;
	m.hwnd = h;
	m.message = msg;
	m.wParam = wp;
	m.lParam = lp;
	m.time = timeGetTime();
	m.pt = s.cursor;
	{
		std::lock_guard<std::mutex> g(s.lock);
		s.posted.push_back(m);
	}
	if (!ui) s.platform->Wake();
	return 1;
}

LRESULT SendMessageA(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
	Wnd *w = W(h);
	if (!w || !w->proc) return 0;
	return w->proc(h, msg, wp, lp);
}

void PostQuitMessage(int code)
{
	State &s = S();
	std::lock_guard<std::mutex> g(s.lock);
	s.quit = true;
	s.quitCode = code;
}

UINT RegisterWindowMessageA(const char *name)
{
	State &s = S();
	std::string key = UpperName(name);
	auto it = s.atoms.find(key);
	if (it != s.atoms.end()) return it->second;
	return s.atoms[key] = s.nextAtom++;
}

LONG GetMessageTime() { return (LONG)S().lastMsg.time; }
DWORD GetMessagePos() { return (DWORD)MAKELPARAM(S().lastMsg.pt.x, S().lastMsg.pt.y); }

// ================================================================ reading

namespace detail {

static Wnd *FindPaintIn(Wnd *w, HWND filter)
{
	if (!w->visible) return nullptr;
	if (!w->update.Empty() && HwndMatch(w->h, filter)) return w;
	for (Wnd *c : w->children)
		if (Wnd *r = FindPaintIn(c, filter)) return r;
	return nullptr;
}

// PORT: windows are offered for painting bottom to top, a parent before its children (Win32 does not document the
// order; every paint is clipped to the window's visible part, so the composed frame does not depend on it).
static Wnd *FindPaint(HWND filter)
{
	for (Wnd *t : S().tops)
		if (Wnd *r = FindPaintIn(t, filter)) return r;
	return nullptr;
}

struct Resolved {
	bool ok = false;      // a target exists
	bool drop = false;    // no target or a disabled one: the event is discarded when read
	MSG m;
};

static Resolved Resolve(const Input &in)
{
	State &s = S();
	Resolved r;
	r.m.time = in.time;
	r.m.pt = in.pt;
	r.m.wParam = in.wp;
	r.m.lParam = in.lp;
	r.m.message = in.msg;
	Wnd *target = nullptr;
	if (in.msg >= WM_MOUSEFIRST && in.msg <= WM_MOUSELAST && in.msg != WM_MOUSEWHEEL) {
		target = W(s.capture);
		if (!target) {
			target = HitWindow(in.pt);
			// PORT: a neutral (off-frame) move without capture goes to the window of the previous mouse message
			if (!target && in.neutral) target = W(s.lastMouseWnd) ? W(s.lastMouseWnd) : W(s.mainWnd);
		}
		if (!target || !target->enabled) {
			r.drop = true;
			return r;
		}
		POINT o = ClientOrigin(target);
		r.m.lParam = MAKELPARAM(in.pt.x - o.x, in.pt.y - o.y);
		// double click: same button, same window with CS_DBLCLKS, less than the double-click time after the first
		// down and less than half the double-click box away from it (strict comparisons, as Wine's reimplementation
		// of the rule; with the default 4 x 4 box: at most 1 pixel)
		if (in.msg == WM_LBUTTONDOWN || in.msg == WM_RBUTTONDOWN || in.msg == WM_MBUTTONDOWN) {
			int box = in.src == Source::Touch ? s.cfg.doubleClickTouch : s.cfg.doubleClickMouse;
			const ClickTrack &c = s.click;
			if ((target->cls->wc.style & CS_DBLCLKS) && c.valid && c.button == in.msg && c.h == target->h &&
				(DWORD)(in.time - c.time) < s.cfg.doubleClickTime && std::abs(in.pt.x - c.pt.x) < box / 2 &&
				std::abs(in.pt.y - c.pt.y) < box / 2)
				r.m.message = in.msg + 2;
		}
	} else {
		// keyboard, characters and the wheel go to the focus window (the wheel: Win32 of the game's time); PORT21: a test hook's wheel
		// names its window (InputMouseWheelTo, the harness's `wheel`)
		target = in.target ? W(in.target) : W(s.focus);
		if (!target && !in.target) target = W(s.active);
		if (!target) {
			r.drop = true;
			return r;
		}
	}
	r.m.hwnd = target->h;
	r.ok = true;
	return r;
}

// the effects of reading an input message (PM_REMOVE): WM_MOUSEACTIVATE, WM_SETCURSOR, the double-click tracker,
// the synchronous key state. Returns false when the message is eaten.
static bool Consume(const Input &in, MSG &m)
{
	State &s = S();
	bool mouse = in.msg >= WM_MOUSEFIRST && in.msg <= WM_MOUSELAST && in.msg != WM_MOUSEWHEEL;
	if (in.vk) {
		if (in.msg >= WM_KEYFIRST && in.msg <= WM_KEYLAST) ApplyKey(s.syncKeys, in.vk, in.side, in.down, (in.lp >> 30) & 1 && in.down);
		else ApplyKey(s.syncKeys, in.vk, 0, in.down, false);
	}
	if (!mouse) return true;
	Wnd *target = W(m.hwnd);
	if (!target) return false;
	bool down = in.msg == WM_LBUTTONDOWN || in.msg == WM_RBUTTONDOWN || in.msg == WM_MBUTTONDOWN;
	if (down) {
		// a click on a window whose top-level window is not active: WM_MOUSEACTIVATE decides (MainWndProc 0x444650
		// answers MA_NOACTIVATEANDEAT while a modal dialog is open)
		Wnd *root = Root(target);
		if (s.active != root->h) {
			LRESULT ma = SendMessageA(target->h, WM_MOUSEACTIVATE, (WPARAM)root->h, MAKELPARAM(HTCLIENT, (int)m.message));
			if ((ma == MA_ACTIVATE || ma == MA_ACTIVATEANDEAT || ma == 0) && W(root->h)) ActivateWindow(root, WA_CLICKACTIVE);
			if (ma == MA_ACTIVATEANDEAT || ma == MA_NOACTIVATEANDEAT) return false;
			if (!W(m.hwnd)) return false;
		}
	}
	// WM_SETCURSOR to the window under the cursor, not while the mouse is captured (Win32)
	// PORT-OL begin (M30): `&& s.cfg.synthSetCursor` added to the existing condition (pb/win.h Config::synthSetCursor; the harness only)
	if (!s.capture && s.cfg.synthSetCursor) SendMessageA(m.hwnd, WM_SETCURSOR, (WPARAM)m.hwnd, MAKELPARAM(HTCLIENT, (int)m.message));
	// PORT-OL end
	if (!W(m.hwnd)) return false;
	if (down) {
		if (m.message == in.msg) {
			s.click.valid = true;
			s.click.time = in.time;
			s.click.pt = in.pt;
			s.click.h = m.hwnd;
			s.click.button = in.msg;
		} else {
			s.click.valid = false;   // after a double click the next click starts a new pair
		}
	}
	s.lastMouseWnd = m.hwnd;
	return true;
}

static bool ReadInput(MSG *out, HWND filter, UINT min, UINT max, bool remove)
{
	State &s = S();
	for (size_t i = 0; i < s.input.size();) {
		Input in = s.input[i];
		Resolved r = Resolve(in);
		if (r.drop) {
			if (remove) {
				s.input.erase(s.input.begin() + (long)i);
				if (in.vk) Consume(in, r.m);   // keep the key state right
				continue;
			}
			i++;
			continue;
		}
		if (!RangeMatch(r.m.message, min, max) || !HwndMatch(r.m.hwnd, filter)) {
			i++;
			continue;
		}
		if (!remove) {
			*out = r.m;
			return true;
		}
		s.input.erase(s.input.begin() + (long)i);
		if (!Consume(in, r.m)) {
			i = 0;   // eaten; the handlers may have changed the queue
			continue;
		}
		*out = r.m;
		return true;
	}
	return false;
}

} // namespace detail

namespace {
BOOL PeekMessageInner(MSG *m, HWND h, UINT min, UINT max, UINT flags);
}

// EVT2: the paint step (Config::paintStepMs; the hook's `set paintstep N`, testhook.cpp TH_PeekMessageA): only plain
// PeekMessage(PM_REMOVE) calls (no window, no filter: the main loop and the modal loops) take part
BOOL PeekMessageA(MSG *m, HWND h, UINT min, UINT max, UINT flags)
{
	BOOL r = PeekMessageInner(m, h, min, max, flags);
	State &s = S();
	if (m && h == nullptr && min == 0 && max == 0 && (flags & PM_REMOVE)) {
		if (!r || m->message != WM_PAINT) {
			if (r && s.lastPaint && Hooks().paintBreak) Hooks().paintBreak(*m, s.paintChain);   // PORT26 (docs/EVENT_LOG.md v8 `drawbreak`)
			s.lastPaint = nullptr;
		} else {
			if (s.lastPaint == m->hwnd && s.cfg.paintStepMs && !s.platform->RealClock()) s.paintAdd += s.cfg.paintStepMs;
			s.paintChain = s.lastPaint == m->hwnd ? s.paintChain + 1 : 0;   // PORT26: the chain's repaints (drawbreak)
			s.lastPaint = m->hwnd;
			// CITY1 begin: hook 9.2 `set input paintsteps N` (testhook.cpp TH_PeekMessageA after g_lastPaint: th_idle when the chain's
			// count is a positive multiple of N, with the paint step on and a stepped clock); the runner decides on N
			if (s.paintChain > 0 && s.cfg.paintStepMs && !s.platform->RealClock() && Hooks().paintStep) Hooks().paintStep(s.paintChain);
			// CITY1 end
		}
	}
	return r;
}

namespace {
BOOL PeekMessageInner(MSG *m, HWND h, UINT min, UINT max, UINT flags)
{
	State &s = S();
	if (!m) return 0;
	bool remove = (flags & PM_REMOVE) != 0;
	if (OnUiThread()) s.platform->Pump();
	{
		std::lock_guard<std::mutex> g(s.lock);
		for (auto it = s.posted.begin(); it != s.posted.end(); ++it) {
			if (!RangeMatch(it->message, min, max) || !HwndMatch(it->hwnd, h)) continue;
			*m = *it;
			if (remove) s.posted.erase(it);
			s.lastMsg = *m;
			return 1;
		}
		if (s.quit) {
			*m = MSG();
			m->message = WM_QUIT;
			m->wParam = (WPARAM)s.quitCode;
			m->time = timeGetTime();
			m->pt = s.cursor;
			if (remove) s.quit = false;
			s.lastMsg = *m;
			return 1;
		}
	}
	if (ReadInput(m, h, min, max, remove)) {
		s.lastMsg = *m;
		if (remove && Hooks().input) Hooks().input(*m);
		return 1;
	}
	if (RangeMatch(WM_PAINT, min, max)) {
		Wnd *p = FindPaint(h);
		// GLT1 (the owner, 2026-12-27: the program stood still after the timed puzzle's bonus): the glint on the puzzle's button asks for the
		// next picture in every paint, so the queue never ran empty: no timer, no idle pass, and a new screen was held back for ever. After
		// three paints of the same window in a row the timers and one idle pass come first. Only with a real clock: the comparisons with the
		// original count the paints
		if (p && remove && !h && !min && !max && s.lastPaint == p->h && s.paintChain >= 2 && s.platform->RealClock()) {
			s.paintHeld = true;
			p = nullptr;
		}
		if (p) {
			*m = MSG();
			m->hwnd = p->h;
			m->message = WM_PAINT;
			m->time = timeGetTime();
			m->pt = s.cursor;
			s.lastMsg = *m;
			return 1;
		}
	}
	if (RangeMatch(WM_TIMER, min, max) && !s.timers.empty()) {
		uint64_t now = TimerNow();
		Timer *best = nullptr;
		for (Timer &t : s.timers)
			if (t.due <= now && HwndMatch(t.h, h) && (!best || t.due < best->due)) best = &t;
		if (best) {
			*m = MSG();
			m->hwnd = best->h;
			m->message = WM_TIMER;
			m->wParam = best->id;
			m->lParam = (LPARAM)best->proc;
			m->time = timeGetTime();
			m->pt = s.cursor;
			if (remove) {
				best->due += best->elapse;
				if (best->due <= now) best->due = now + best->elapse;
			}
			s.lastMsg = *m;
			return 1;
		}
	}
	// idle: show what was drawn
	Present(false);
	return 0;
}
} // namespace

BOOL GetMessageA(MSG *m, HWND h, UINT min, UINT max)
{
	State &s = S();
	for (;;) {
		if (PeekMessageA(m, h, min, max, PM_REMOVE)) return m->message != WM_QUIT;
		uint32_t wait = std::min(NextTimerDelay(), s.platform->NextDeadline());
		if (s.paintHeld) wait = std::min<uint32_t>(wait, 1);   // GLT1
		s.paintHeld = false;
		s.platform->Wait(wait);
	}
}

BOOL WaitMessage()
{
	State &s = S();
	s.platform->Pump();
	if (InputPending()) return 1;
	s.platform->Wait(std::min(NextTimerDelay(), s.platform->NextDeadline()));
	return 1;
}

LRESULT DispatchMessageA(const MSG *m)
{
	if (!m) return 0;
	if (m->message == WM_TIMER && m->lParam) {
		((TIMERPROC)m->lParam)(m->hwnd, WM_TIMER, m->wParam, GetTickCount());
		return 0;
	}
	Wnd *w = W(m->hwnd);
	if (!w || !w->proc) return 0;
	return w->proc(m->hwnd, m->message, m->wParam, m->lParam);
}

// PORT: printable characters come from the platform's text input (InputChar: keyboard layouts, IMEs and soft
// keyboards belong to the platform), so TranslateMessage adds only what text input does not deliver: the control
// characters of WM_KEYDOWN (Backspace 8, Tab 9, Enter 13, Esc 27, Ctrl+letter 1-26) and WM_SYSCHAR for Alt+letter /
// digit / space (the Alt-typed cheat word of MainWndProc 0x444650, case 0x106, needs lower-case letters).
// Like Win32's, the character is posted.
BOOL TranslateMessage(const MSG *m)
{
	if (!m) return 0;
	State &s = S();
	UINT vk = (UINT)m->wParam & 0xff;
	bool shift = (s.syncKeys[VK_SHIFT] & 0x80) != 0, ctrl = (s.syncKeys[VK_CONTROL] & 0x80) != 0;
	if (m->message == WM_KEYDOWN) {
		int ch = 0;
		if (vk == VK_BACK) ch = ctrl ? 0x7f : 8;
		else if (vk == VK_TAB && !ctrl) ch = 9;
		else if (vk == VK_RETURN) ch = ctrl ? 10 : 13;
		else if (vk == VK_ESCAPE) ch = 27;
		else if (ctrl && vk >= 'A' && vk <= 'Z') ch = (int)(vk - 'A' + 1);
		if (!ch) return 0;
		PostMessageA(m->hwnd, WM_CHAR, (WPARAM)ch, m->lParam);
		return 1;
	}
	if (m->message == WM_SYSKEYDOWN) {
		int ch = 0;
		if (vk >= 'A' && vk <= 'Z') ch = shift ? (int)vk : (int)vk + 0x20;
		else if (vk >= '0' && vk <= '9') ch = (int)vk;
		else if (vk == VK_SPACE) ch = ' ';
		if (!ch) return 0;
		PostMessageA(m->hwnd, WM_SYSCHAR, (WPARAM)ch, m->lParam);
		return 1;
	}
	return 0;
}

// ================================================================ key state

SHORT GetKeyState(int vk)
{
	BYTE k = S().syncKeys[vk & 0xff];
	return (SHORT)(((k & 0x80) ? 0xff80 : 0) | (k & 1));
}

SHORT GetAsyncKeyState(int vk)
{
	State &s = S();
	vk &= 0xff;
	int r = ((s.asyncKeys[vk] & 0x80) ? 0x8000 : 0) | (s.asyncPressed[vk] ? 1 : 0);
	s.asyncPressed[vk] = false;
	return (SHORT)r;
}

BOOL GetKeyboardState(BYTE *state)
{
	if (!state) return 0;
	for (int i = 0; i < 256; i++) state[i] = S().syncKeys[i];
	return 1;
}

} // namespace pbwin
