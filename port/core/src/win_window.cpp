// win_window.cpp -- pbwin windows, activation, focus, capture, cursors, invalidation, painting and window DCs
// (pb/win.h; milestone M4, docs/PORT_M4.md). The behaviour the game relies on is quoted with the addresses of the
// matched sources that rely on it.
#include "win_internal.h"

#include <algorithm>
#include <chrono>
#include <cstring>

namespace pbwin {
namespace detail {

namespace {
std::unique_ptr<State> g_state;

class NullPlatform : public Platform {
public:
	uint64_t NowMs() override
	{
		return (uint64_t)std::chrono::duration_cast<std::chrono::milliseconds>(
			std::chrono::steady_clock::now().time_since_epoch()).count();
	}
	void Sleep(uint32_t ms) override { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }
	void Pump() override {}
	void Wait(uint32_t timeoutMs) override { Sleep(timeoutMs < 20 ? timeoutMs : 20); }
	void Present(const pb::Surface &, const pb::Rect &) override {}
	bool RealClock() override { return true; }
};
NullPlatform g_null;
} // namespace

State &S()
{
	if (!g_state) g_state.reset(new State);
	return *g_state;
}

Wnd *W(HWND h)
{
	if (!h) return nullptr;
	State &s = S();
	auto it = s.windows.find((uintptr_t)h);
	return it == s.windows.end() ? nullptr : it->second.get();
}

Wnd *Root(Wnd *w)
{
	while (w && w->parent) w = w->parent;
	return w;
}

POINT ClientOrigin(Wnd *w)
{
	POINT p{w->rect.left, w->rect.top};
	for (Wnd *a = w->parent; a; a = a->parent) {
		p.x += a->rect.left;
		p.y += a->rect.top;
	}
	return p;
}

RECT FrameRect(Wnd *w)
{
	POINT o = ClientOrigin(w);
	return RECT{o.x, o.y, o.x + (w->rect.right - w->rect.left), o.y + (w->rect.bottom - w->rect.top)};
}

bool Visible(Wnd *w)
{
	for (; w; w = w->parent)
		if (!w->visible) return false;
	return true;
}

static bool InSubtree(Wnd *v, Wnd *root)
{
	for (; v; v = v->parent)
		if (v == root) return true;
	return false;
}

static RECT FrameBounds()
{
	State &s = S();
	return RECT{0, 0, s.cfg.frameWidth, s.cfg.frameHeight};
}

pb::Region VisibleRegion(Wnd *w)
{
	pb::Region reg;
	if (!Visible(w)) return reg;
	reg.Add(pb::RectIntersect(FrameRect(w), FrameBounds()));
	State &s = S();
	for (Wnd *a = w; a && !reg.Empty(); a = a->parent) {
		reg.Intersect(FrameRect(a));   // a child is clipped to its ancestors
		// windows above `a` among its siblings: top-level windows always clip each other; children only with
		// WS_CLIPSIBLINGS (Win32 rule)
		const std::vector<Wnd *> &sibs = a->parent ? a->parent->children : s.tops;
		if (a->parent && !(a->style & WS_CLIPSIBLINGS)) continue;
		auto it = std::find(sibs.begin(), sibs.end(), a);
		if (it == sibs.end()) continue;
		for (++it; it != sibs.end(); ++it)
			if ((*it)->visible) reg.Subtract(FrameRect(*it));
	}
	if (w->style & WS_CLIPCHILDREN)
		for (Wnd *c : w->children)
			if (c->visible) reg.Subtract(FrameRect(c));
	return reg;
}

static Wnd *HitIn(Wnd *w, POINT pt)
{
	for (auto it = w->children.rbegin(); it != w->children.rend(); ++it)
		if ((*it)->visible && pb::PtInRect(FrameRect(*it), pt.x, pt.y)) return HitIn(*it, pt);
	return w;
}

Wnd *HitWindow(POINT pt)
{
	State &s = S();
	if (!pb::PtInRect(FrameBounds(), pt.x, pt.y)) return nullptr;
	for (auto it = s.tops.rbegin(); it != s.tops.rend(); ++it)
		if ((*it)->visible && !(*it)->iconic && pb::PtInRect(FrameRect(*it), pt.x, pt.y)) return HitIn(*it, pt);
	return nullptr;
}

bool OnUiThread() { return std::this_thread::get_id() == S().uiThread; }

uint64_t NowMs() { return S().platform->NowMs(); }

void MarkScreenDirty(const pb::Region &r)
{
	for (const pb::Rect &x : r.Rects()) S().screenDirty.Add(x);
}

std::string UpperName(const char *p)
{
	std::string n = p ? p : "";
	for (char &c : n)
		if (c >= 'a' && c <= 'z') c = (char)(c - 32);
	return n;
}

// invalidate everything under `frameRect` in every visible window outside `except`'s subtree (what Win32 does when
// a window is hidden, moved or destroyed: the uncovered parts of the windows below get WM_PAINT)
static void Expose(const RECT &frameRect, Wnd *except)
{
	State &s = S();
	for (auto &kv : s.windows) {
		Wnd *v = kv.second.get();
		if (v->destroying || !Visible(v) || (except && InSubtree(v, except))) continue;
		RECT i = pb::RectIntersect(frameRect, FrameRect(v));
		if (pb::RectEmpty(i)) continue;
		POINT o = ClientOrigin(v);
		v->update.Add(pb::RectOffset(i, -o.x, -o.y));
		v->erase = true;
	}
}

static void InvalidateSubtree(Wnd *w)
{
	w->update.Clear();
	w->update.Add(RECT{0, 0, w->rect.right - w->rect.left, w->rect.bottom - w->rect.top});
	w->erase = true;
	for (Wnd *c : w->children)
		if (c->visible) InvalidateSubtree(c);
}

} // namespace detail

using namespace detail;

// ================================================================ lifetime

void Init(Platform *platform, const Config &config)
{
	Shutdown();
	State &s = S();
	s.platform = platform ? platform : &g_null;
	s.cfg = config;
	s.uiThread = std::this_thread::get_id();
	s.clockBase = s.platform->NowMs();
	s.paintAdd = 0;
	s.lastPaint = nullptr;
	s.screen.Create(config.frameWidth, config.frameHeight, 16);
	s.lastPresent = 0;
	RegisterEditClass();   // M5: the system "EDIT" class (win_edit.cpp)
}

void Shutdown()
{
	if (!g_state) return;
	State &s = S();
	if (s.platform) {
		std::vector<HWND> tops;
		for (Wnd *w : s.tops) tops.push_back(w->h);
		for (auto it = tops.rbegin(); it != tops.rend(); ++it) DestroyWindow(*it);
	}
	g_state.reset();
}

Platform *GetPlatform() { return S().platform; }
const Config &GetConfig() { return S().cfg; }
pb::Surface &Screen() { return S().screen; }
HWND MainWindow() { return S().mainWnd; }
bool AppActive() { return S().appActive; }

void Present(bool force)
{
	State &s = S();
	if (!s.platform) return;
	if (s.screenDirty.Empty() && !force) return;
	RECT d = s.screenDirty.Empty() ? RECT{0, 0, s.cfg.frameWidth, s.cfg.frameHeight} : s.screenDirty.Bounds();
	s.screenDirty.Clear();
	s.lastPresent = s.platform->NowMs();
	s.platform->Present(s.screen, d);
}

static void PresentIfDue()
{
	State &s = S();
	if (s.screenDirty.Empty()) return;
	if (s.platform->NowMs() - s.lastPresent >= s.cfg.presentIntervalMs) Present(false);
}

// ================================================================ classes and windows

ATOM RegisterClassA(const WNDCLASSA *wc)
{
	if (!wc || !wc->lpszClassName || IS_INTRESOURCE(wc->lpszClassName)) return 0;
	State &s = S();
	std::string key = UpperName(wc->lpszClassName);
	if (s.classes.count(key)) return 0;   // ERROR_CLASS_ALREADY_EXISTS (CreateMainWindow 0x4440e0 throws 0x429)
	std::unique_ptr<Class> c(new Class);
	c->wc = *wc;
	c->name = wc->lpszClassName;
	c->wc.lpszClassName = c->name.c_str();
	s.classes[key] = std::move(c);
	return (ATOM)(0xC000 + s.classes.size());
}

BOOL UnregisterClassA(const char *name, HINSTANCE)
{
	if (!name || IS_INTRESOURCE(name)) return 0;
	State &s = S();
	std::string key = UpperName(name);
	auto it = s.classes.find(key);
	if (it == s.classes.end()) return 0;
	for (auto &kv : s.windows)
		if (kv.second->cls == it->second.get()) return 0;   // ERROR_CLASS_HAS_WINDOWS
	s.classes.erase(it);
	return 1;
}

static void InsertTop(Wnd *w, bool topmost)
{
	State &s = S();
	s.tops.erase(std::remove(s.tops.begin(), s.tops.end(), w), s.tops.end());
	w->topmost = topmost;
	if (topmost) {
		s.tops.push_back(w);
		return;
	}
	auto it = std::find_if(s.tops.begin(), s.tops.end(), [](Wnd *x) { return x->topmost; });
	s.tops.insert(it, w);
}

static void ActivateInternal(Wnd *w, int how);

HWND CreateWindowExA(DWORD exStyle, const char *className, const char *title, DWORD style, int x, int y, int w, int h,
	HWND parentOrOwner, HMENU, HINSTANCE inst, void *param)
{
	State &s = S();
	auto ci = s.classes.find(UpperName(className));
	if (ci == s.classes.end()) return nullptr;
	Wnd *pw = W(parentOrOwner);
	// Win32 rule: a child window only when WS_CHILD is set WITHOUT WS_POPUP. The game's dialog windows use
	// 0xc6000000 (WS_POPUP | WS_CHILD | clip bits, CScrDialog::Create 0x4f3eb0): top-level popups owned by the main
	// window. The puzzle window 0x46000000 and the EDIT box 0x44000000 are children.
	bool child = (style & (WS_CHILD | WS_POPUP)) == WS_CHILD;
	if (child && !pw) return nullptr;
	std::unique_ptr<Wnd> nw(new Wnd);
	Wnd *wnd = nw.get();
	wnd->h = (HWND)s.nextHandle;
	s.nextHandle += 4;
	wnd->cls = ci->second.get();
	wnd->proc = ci->second->wc.lpfnWndProc;
	wnd->title = title ? title : "";
	wnd->style = style & ~(WS_VISIBLE | WS_DISABLED);
	wnd->exStyle = exStyle;
	wnd->inst = inst;
	wnd->enabled = !(style & WS_DISABLED);
	// PORT: CW_USEDEFAULT places a top-level window at (0, 0) of the frame; a default size is the frame
	if (x == CW_USEDEFAULT) x = y = 0;
	if (w == CW_USEDEFAULT) {
		w = s.cfg.frameWidth;
		h = s.cfg.frameHeight;
	}
	wnd->rect = RECT{x, y, x + w, y + h};
	wnd->extra.assign((size_t)(ci->second->wc.cbWndExtra + 3) / 4 + 1, 0);
	if (child) {
		wnd->parent = pw;
		pw->children.push_back(wnd);
	} else {
		wnd->owner = Root(pw);
		InsertTop(wnd, false);
	}
	s.windows[(uintptr_t)wnd->h] = std::move(nw);
	if (!s.mainWnd && !wnd->parent && !wnd->owner) s.mainWnd = wnd->h;

	HWND hw = wnd->h;
	CREATESTRUCTA cs;
	cs.lpCreateParams = param;
	cs.hInstance = inst;
	cs.hwndParent = parentOrOwner;
	cs.cx = w;
	cs.cy = h;
	cs.x = x;
	cs.y = y;
	cs.style = (LONG)style;
	cs.lpszName = title;
	cs.lpszClass = className;
	cs.dwExStyle = exStyle;
	// WM_NCCREATE (FALSE fails), then WM_CREATE (-1 fails): the puzzle child window 0x470230 stores lpCreateParams
	if (!SendMessageA(hw, WM_NCCREATE, 0, (LPARAM)&cs) || SendMessageA(hw, WM_CREATE, 0, (LPARAM)&cs) == -1) {
		DestroyWindow(hw);
		return nullptr;
	}
	if (W(hw) && (style & WS_VISIBLE)) ShowWindow(hw, child ? SW_SHOWNA : SW_SHOW);
	return W(hw) ? hw : nullptr;
}

static Wnd *NextActiveAfter(Wnd *gone)
{
	State &s = S();
	if (gone->owner && gone->owner->visible && !gone->owner->destroying) return gone->owner;
	for (auto it = s.tops.rbegin(); it != s.tops.rend(); ++it)
		if (*it != gone && (*it)->visible && !(*it)->destroying) return *it;
	return nullptr;
}

static void HideInternal(Wnd *w)
{
	State &s = S();
	if (!w->visible) return;
	RECT fr = FrameRect(w);
	bool wasShown = Visible(w);
	w->visible = false;
	if (wasShown) {
		Expose(fr, w);
		SynthesizeMouseMove();
	}
	// hiding the active window activates another one (its owner first), as Win32 does
	if (!w->parent && s.active == w->h) {
		Wnd *next = NextActiveAfter(w);
		if (s.appActive) ActivateInternal(next, WA_ACTIVE);
		else s.lastActive = next ? next->h : nullptr;
	}
}

static void ShowInternal(Wnd *w)
{
	if (w->visible) return;
	w->visible = true;
	if (Visible(w)) {
		InvalidateSubtree(w);
		SynthesizeMouseMove();
	}
}

BOOL DestroyWindow(HWND h)
{
	State &s = S();
	Wnd *w = W(h);
	if (!w || w->destroying) return 0;
	w->destroying = true;
	// windows owned by `w` go first (Win32)
	std::vector<HWND> owned;
	for (Wnd *t : s.tops)
		if (t->owner == w) owned.push_back(t->h);
	for (HWND o : owned) DestroyWindow(o);
	// hide: uncovered windows are invalidated, the active window moves on
	if (w->visible) {
		RECT fr = FrameRect(w);
		bool shown = Visible(w);
		w->visible = false;
		if (shown) {
			Expose(fr, w);
			SynthesizeMouseMove();
		}
	}
	if (!w->parent && (s.active == h || s.lastActive == h)) {
		Wnd *next = NextActiveAfter(w);
		if (s.active == h) {
			if (s.appActive) ActivateInternal(next, WA_ACTIVE);
			else s.active = nullptr;
		}
		if (s.lastActive == h) s.lastActive = next ? next->h : nullptr;
	}
	if (s.capture && InSubtree(W(s.capture), w)) ReleaseCapture();
	if (s.focus && InSubtree(W(s.focus), w)) {
		HWND f = s.focus;
		s.focus = nullptr;
		SendMessageA(f, WM_KILLFOCUS, 0, 0);
	}
	// WM_DESTROY to the window, then to its children (parent first, Win32 order)
	std::vector<Wnd *> order;
	std::vector<Wnd *> stack{w};
	while (!stack.empty()) {
		Wnd *v = stack.back();
		stack.pop_back();
		order.push_back(v);
		v->destroying = true;
		for (auto it = v->children.rbegin(); it != v->children.rend(); ++it) stack.push_back(*it);
	}
	for (Wnd *v : order) SendMessageA(v->h, WM_DESTROY, 0, 0);
	for (auto it = order.rbegin(); it != order.rend(); ++it) SendMessageA((*it)->h, WM_NCDESTROY, 0, 0);
	// unlink and free
	if (w->parent) {
		auto &c = w->parent->children;
		c.erase(std::remove(c.begin(), c.end(), w), c.end());
	} else {
		s.tops.erase(std::remove(s.tops.begin(), s.tops.end(), w), s.tops.end());
	}
	for (Wnd *v : order) {
		HWND vh = v->h;
		RemoveTimersOf(vh);
		ForgetWindowInput(vh);
		if (s.mainWnd == vh) s.mainWnd = nullptr;
		if (s.active == vh) s.active = nullptr;
		if (s.lastActive == vh) s.lastActive = nullptr;
		if (s.focus == vh) s.focus = nullptr;
		if (s.capture == vh) s.capture = nullptr;
		for (auto &dc : s.dcs)
			if (dc->window == vh) dc->window = nullptr;
		s.windows.erase((uintptr_t)vh);
	}
	return 1;
}

BOOL IsWindow(HWND h) { return W(h) != nullptr; }
BOOL IsWindowVisible(HWND h)
{
	Wnd *w = W(h);
	return w && Visible(w);
}
BOOL IsWindowEnabled(HWND h)
{
	Wnd *w = W(h);
	return w && w->enabled;
}
BOOL EnableWindow(HWND h, BOOL enable)
{
	Wnd *w = W(h);
	if (!w) return 0;
	BOOL wasDisabled = !w->enabled;
	w->enabled = enable != 0;
	if (!w->enabled) {
		State &s = S();
		if (s.capture && InSubtree(W(s.capture), w)) ReleaseCapture();
		if (s.focus && InSubtree(W(s.focus), w)) SetFocus(nullptr);
	}
	return wasDisabled;
}
BOOL IsIconic(HWND h)
{
	Wnd *w = W(h);
	return w && w->iconic;
}

BOOL ShowWindow(HWND h, int cmd)
{
	State &s = S();
	Wnd *w = W(h);
	if (!w) return 0;
	BOOL was = w->visible;
	switch (cmd) {
	case SW_HIDE:
		HideInternal(w);
		break;
	case SW_MINIMIZE:
	case SW_SHOWMINIMIZED:
	case SW_SHOWMINNOACTIVE:
		w->iconic = true;
		ShowInternal(w);
		if (h == s.mainWnd) s.platform->Minimize();
		break;
	default:
		if (cmd == SW_RESTORE || cmd == SW_SHOWNORMAL) w->iconic = false;
		ShowInternal(w);
		// SW_SHOW, SW_SHOWNORMAL, SW_SHOWMAXIMIZED, SW_RESTORE activate a top-level window
		if (!w->parent && (cmd == SW_SHOW || cmd == SW_SHOWNORMAL || cmd == SW_SHOWMAXIMIZED || cmd == SW_RESTORE)) {
			if (s.appActive) ActivateInternal(w, WA_ACTIVE);
			else s.lastActive = h;
		}
		break;
	}
	return was;
}

BOOL SetWindowPos(HWND h, HWND after, int x, int y, int cx, int cy, UINT flags)
{
	State &s = S();
	Wnd *w = W(h);
	if (!w) return 0;
	RECT nr = w->rect;
	if (!(flags & SWP_NOMOVE)) nr = RECT{x, y, x + (nr.right - nr.left), y + (nr.bottom - nr.top)};
	if (!(flags & SWP_NOSIZE)) nr = RECT{nr.left, nr.top, nr.left + cx, nr.top + cy};
	bool moved = nr.left != w->rect.left || nr.top != w->rect.top || nr.right != w->rect.right || nr.bottom != w->rect.bottom;
	bool restacked = false;
	if (!(flags & SWP_NOZORDER)) {
		std::vector<Wnd *> &list = w->parent ? w->parent->children : s.tops;
		size_t before = std::find(list.begin(), list.end(), w) - list.begin();
		if (!w->parent && (after == HWND_TOPMOST || after == HWND_NOTOPMOST || after == HWND_TOP)) {
			InsertTop(w, after == HWND_TOPMOST ? true : after == HWND_NOTOPMOST ? false : w->topmost);
		} else {
			list.erase(std::remove(list.begin(), list.end(), w), list.end());
			if (after == HWND_BOTTOM) list.insert(list.begin(), w);
			else if (after == HWND_TOP || after == HWND_TOPMOST || after == HWND_NOTOPMOST) list.push_back(w);
			else {
				auto it = std::find(list.begin(), list.end(), W(after));
				list.insert(it == list.end() ? list.end() : it, w);   // just below `after`
			}
		}
		restacked = before != (size_t)(std::find(list.begin(), list.end(), w) - list.begin());
	}
	if (Visible(w) && (moved || restacked)) {
		if (moved) Expose(FrameRect(w), w);
		w->rect = nr;
		InvalidateSubtree(w);
		SynthesizeMouseMove();
	} else {
		w->rect = nr;
	}
	if (flags & SWP_SHOWWINDOW) ShowInternal(w);
	if (flags & SWP_HIDEWINDOW) HideInternal(w);
	// Win32: SetWindowPos activates a (visible) top-level window unless SWP_NOACTIVATE
	if (!(flags & SWP_NOACTIVATE) && !w->parent && w->visible && s.appActive) ActivateInternal(w, WA_ACTIVE);
	return 1;
}

BOOL MoveWindow(HWND h, int x, int y, int w, int h2, BOOL)
{
	return SetWindowPos(h, nullptr, x, y, w, h2, SWP_NOZORDER | SWP_NOACTIVATE);
}

BOOL GetWindowRect(HWND h, RECT *r)
{
	Wnd *w = W(h);
	if (!w || !r) return 0;
	*r = FrameRect(w);
	return 1;
}

BOOL GetClientRect(HWND h, RECT *r)
{
	Wnd *w = W(h);
	if (!w || !r) return 0;
	*r = RECT{0, 0, w->rect.right - w->rect.left, w->rect.bottom - w->rect.top};
	return 1;
}

HWND GetParent(HWND h)
{
	Wnd *w = W(h);
	if (!w) return nullptr;
	if (w->parent) return w->parent->h;
	if ((w->style & WS_POPUP) && w->owner) return w->owner->h;
	return nullptr;
}

LONG_PTR GetWindowLongA(HWND h, int index)
{
	Wnd *w = W(h);
	if (!w) return 0;
	switch (index) {
	case GWL_WNDPROC: return (LONG_PTR)w->proc;
	case GWL_HINSTANCE: return (LONG_PTR)w->inst;
	case GWL_STYLE: return (LONG_PTR)(LONG)(w->style | (w->visible ? (DWORD)WS_VISIBLE : 0u) | (w->enabled ? 0u : (DWORD)WS_DISABLED));
	case GWL_EXSTYLE: return (LONG_PTR)w->exStyle;
	case GWL_USERDATA: return w->userData;
	}
	if (index < 0 || (size_t)(index / 4) >= w->extra.size()) return 0;
	return w->extra[(size_t)index / 4];
}

LONG_PTR SetWindowLongA(HWND h, int index, LONG_PTR value)
{
	Wnd *w = W(h);
	if (!w) return 0;
	LONG_PTR old = GetWindowLongA(h, index);
	switch (index) {
	case GWL_WNDPROC: w->proc = (WNDPROC)value; return old;
	case GWL_HINSTANCE: w->inst = (HINSTANCE)value; return old;
	case GWL_STYLE:
		// PORT: WS_VISIBLE / WS_DISABLED written this way do not change visibility or enabling (MainWndProc 0x444650
		// only toggles WS_POPUP on activation)
		w->style = (DWORD)value & ~(WS_VISIBLE | WS_DISABLED);
		return old;
	case GWL_EXSTYLE: w->exStyle = (DWORD)value; return old;
	case GWL_USERDATA: w->userData = value; return old;
	}
	if (index < 0 || (size_t)(index / 4) >= w->extra.size()) return 0;
	w->extra[(size_t)index / 4] = value;
	return old;
}

LRESULT CallWindowProcA(WNDPROC proc, HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
	return proc ? proc(h, msg, wp, lp) : 0;
}

HWND WindowFromPoint(POINT pt)
{
	Wnd *w = HitWindow(pt);
	return w ? w->h : nullptr;
}

BOOL ScreenToClient(HWND h, POINT *p)
{
	Wnd *w = W(h);
	if (!w || !p) return 0;
	POINT o = ClientOrigin(w);
	p->x -= o.x;
	p->y -= o.y;
	return 1;
}

BOOL ClientToScreen(HWND h, POINT *p)
{
	Wnd *w = W(h);
	if (!w || !p) return 0;
	POINT o = ClientOrigin(w);
	p->x += o.x;
	p->y += o.y;
	return 1;
}

BOOL AdjustWindowRect(RECT *r, DWORD, BOOL) { return r != nullptr; }
BOOL AdjustWindowRectEx(RECT *r, DWORD, BOOL, DWORD) { return r != nullptr; }

int GetSystemMetrics(int index)
{
	const Config &c = S().cfg;
	switch (index) {
	case SM_CXSCREEN: return c.frameWidth;
	case SM_CYSCREEN: return c.frameHeight;
	case SM_CXDOUBLECLK:
	case SM_CYDOUBLECLK: return c.doubleClickMouse;
	case SM_CXMENUCHECK: return 13;   // Windows 98 at the normal font size (the retail menu picture A14: text 13 px into the item)
	}
	return 0;
}

HWND FindWindowA(const char *className, const char *title)
{
	State &s = S();
	std::string cn = className ? UpperName(className) : "";
	for (auto it = s.tops.rbegin(); it != s.tops.rend(); ++it) {
		Wnd *w = *it;
		if (className && UpperName(w->cls->name.c_str()) != cn) continue;
		if (title && w->title != title) continue;
		return w->h;
	}
	return nullptr;
}

// ================================================================ DefWindowProc

LRESULT DefWindowProcA(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
	Wnd *w = W(h);
	if (!w) return 0;
	switch (msg) {
	case WM_NCCREATE:
		return 1;
	case WM_CLOSE:
		DestroyWindow(h);
		return 0;
	case WM_PAINT: {   // validate (MainWndProc 0x444650 falls back here before the back surface exists)
		PAINTSTRUCT ps;
		BeginPaint(h, &ps);
		EndPaint(h, &ps);
		return 0;
	}
	case WM_ERASEBKGND:
		return 0;      // PORT: the class brush is not drawn; every game window answers 1 itself
	case WM_SETTEXT:   // M5: the window title (SetWindowTextA)
		w->title = lp ? (const char *)lp : "";
		return 1;
	case WM_GETTEXT: {
		if (!lp || wp == 0) return 0;
		size_t n = std::min((size_t)wp - 1, w->title.size());
		std::memcpy((char *)lp, w->title.data(), n);
		((char *)lp)[n] = 0;
		return (LRESULT)n;
	}
	case WM_GETTEXTLENGTH:
		return (LRESULT)w->title.size();
	case WM_ACTIVATE:
		if (LOWORD(wp) != WA_INACTIVE && !w->iconic) SetFocus(h);
		return 0;
	case WM_SETCURSOR:
		if (w->parent && SendMessageA(w->parent->h, WM_SETCURSOR, wp, lp)) return 1;
		if (LOWORD((uintptr_t)lp) == HTCLIENT && w->cls->wc.hCursor) SetCursor(w->cls->wc.hCursor);
		return 0;
	case WM_MOUSEACTIVATE:
		if (w->parent) {
			LRESULT r = SendMessageA(w->parent->h, WM_MOUSEACTIVATE, wp, lp);
			if (r) return r;
		}
		return MA_ACTIVATE;
	case WM_MOUSEWHEEL:
		if (w->parent) return SendMessageA(w->parent->h, msg, wp, lp);
		return 0;
	case WM_SYSKEYDOWN:
		if (wp == VK_F4 && (lp & (1 << 29))) PostMessageA(Root(w)->h, WM_SYSCOMMAND, SC_CLOSE, 0);
		return 0;
	case WM_SYSCOMMAND:
		if ((wp & 0xFFF0) == SC_CLOSE) SendMessageA(h, WM_CLOSE, 0, 0);
		else if ((wp & 0xFFF0) == SC_MINIMIZE) ShowWindow(h, SW_MINIMIZE);
		else if ((wp & 0xFFF0) == SC_RESTORE) ShowWindow(h, SW_RESTORE);
		return 0;
	}
	return 0;
}

// ================================================================ activation, focus, capture

// SetActiveWindow inside the application: WM_ACTIVATE(WA_INACTIVE, new) to the old window, then
// WM_ACTIVATE(how, old) to the new one; DefWindowProc gives the new one the focus.
static void ActivateInternal(Wnd *w, int how)
{
	State &s = S();
	HWND nh = w ? w->h : nullptr;
	if (s.active == nh) return;
	HWND old = s.active;
	s.active = nh;
	if (nh) s.lastActive = nh;
	if (old && W(old)) SendMessageA(old, WM_ACTIVATE, MAKEWPARAM(WA_INACTIVE, W(old)->iconic), (LPARAM)nh);
	if (nh && W(nh) && s.active == nh) SendMessageA(nh, WM_ACTIVATE, MAKEWPARAM(how, w->iconic), (LPARAM)old);
}

void detail::ActivateWindow(Wnd *w, int how) { ActivateInternal(w, how); }

HWND GetActiveWindow() { return S().active; }

HWND SetActiveWindow(HWND h)
{
	State &s = S();
	HWND old = s.active;
	Wnd *w = W(h);
	if (h && !w) return nullptr;
	ActivateInternal(w ? Root(w) : nullptr, WA_ACTIVE);
	return old;
}

BOOL SetForegroundWindow(HWND h)
{
	Wnd *w = W(h);
	if (!w) return 0;
	SetActiveWindow(Root(w)->h);
	return 1;
}

HWND SetFocus(HWND h)
{
	State &s = S();
	HWND old = s.focus;
	Wnd *w = nullptr;
	if (h) {
		w = W(h);
		if (!w) return nullptr;
		if (h == s.focus) return old;
		// focusing a window of an inactive top-level window activates it first (Win32)
		Wnd *root = Root(w);
		if (s.active != root->h && s.appActive) {
			ActivateInternal(root, WA_ACTIVE);
			if (s.focus == h) return old;
		}
	}
	HWND prev = s.focus;
	if (prev == h) return old;
	s.focus = h;
	if (prev && W(prev)) SendMessageA(prev, WM_KILLFOCUS, (WPARAM)h, 0);
	if (h && s.focus == h && W(h)) SendMessageA(h, WM_SETFOCUS, (WPARAM)prev, 0);
	return old;
}

HWND GetFocus() { return S().focus; }

HWND SetCapture(HWND h)
{
	State &s = S();
	HWND old = s.capture;
	if (!W(h)) return old;
	s.capture = h;
	if (old && old != h && W(old)) SendMessageA(old, WM_CAPTURECHANGED, 0, (LPARAM)h);
	if (!old) s.platform->MouseCaptureChanged(true);
	if (old && old != h) SynthesizeMouseMove();   // the capture passed to another window
	return old;
}

BOOL ReleaseCapture()
{
	State &s = S();
	HWND old = s.capture;
	if (!old) return 1;
	s.capture = nullptr;
	if (W(old)) SendMessageA(old, WM_CAPTURECHANGED, 0, 0);
	s.platform->MouseCaptureChanged(false);
	SynthesizeMouseMove();   // the released pointer: the window under it hears where it is
	return 1;
}

HWND GetCapture() { return S().capture; }

void SetAppActive(bool active)
{
	State &s = S();
	if (s.appActive == active) return;
	s.appActive = active;
	std::vector<HWND> tops;
	for (auto it = s.tops.rbegin(); it != s.tops.rend(); ++it) tops.push_back((*it)->h);
	if (!active) {
		// Win32 order on deactivation: WM_ACTIVATE(WA_INACTIVE), WM_ACTIVATEAPP(FALSE) to every top-level window,
		// WM_KILLFOCUS. lParam is 0: the other window belongs to another application (so MainWndProc's
		// WM_ACTIVATE case, which acts only when lParam is the main window, does nothing; WM_ACTIVATEAPP pauses).
		HWND act = s.active;
		if (act) s.lastActive = act;
		s.active = nullptr;
		if (act && W(act)) SendMessageA(act, WM_ACTIVATE, MAKEWPARAM(WA_INACTIVE, W(act)->iconic), 0);
		for (HWND t : tops)
			if (W(t)) SendMessageA(t, WM_ACTIVATEAPP, 0, 0);
		HWND f = s.focus;
		s.focus = nullptr;
		if (f && W(f)) SendMessageA(f, WM_KILLFOCUS, 0, 0);
		// keys held while the application loses the keyboard are released (no key-up will arrive)
		for (int i = 0; i < 256; i++) {
			s.asyncKeys[i] &= 0x7f;
			s.syncKeys[i] &= 0x7f;
		}
	} else {
		// activation: WM_ACTIVATEAPP(TRUE) to every top-level window, then WM_ACTIVATE to the window that was active
		for (HWND t : tops)
			if (W(t)) SendMessageA(t, WM_ACTIVATEAPP, 1, 0);
		Wnd *target = W(s.lastActive);
		if (!target || !target->visible) target = W(s.mainWnd);
		if (target) ActivateInternal(target, WA_ACTIVE);
	}
}

void SetMinimized(bool minimized)
{
	Wnd *w = W(S().mainWnd);
	if (w) w->iconic = minimized;
}

void RequestClose()
{
	State &s = S();
	if (s.mainWnd) PostMessageA(s.mainWnd, WM_SYSCOMMAND, SC_CLOSE, 0);
}

// ================================================================ cursors

HCURSOR LoadCursorA(HINSTANCE inst, const char *name)
{
	State &s = S();
	unsigned id = IS_INTRESOURCE(name) ? (unsigned)(uintptr_t)name : 0;
	std::string nm = IS_INTRESOURCE(name) ? "" : UpperName(name);
	for (auto &c : s.cursors)
		if (c->inst == inst && c->resourceId == id && c->name == nm) return c.get();
	std::unique_ptr<Cursor> c(new Cursor);
	c->inst = inst;
	c->resourceId = id;
	c->name = nm;
	s.cursors.push_back(std::move(c));
	return s.cursors.back().get();
}

HCURSOR SetCursor(HCURSOR c)
{
	State &s = S();
	HCURSOR old = s.cursorShape;
	s.cursorShape = c;
	if (old != c) s.platform->CursorChanged(c ? (int)c->resourceId : 0, s.cursorCount >= 0 && c);
	return old;
}

HCURSOR GetCursor() { return S().cursorShape; }

int ShowCursor(BOOL show)
{
	State &s = S();
	s.cursorCount += show ? 1 : -1;
	s.platform->CursorChanged(s.cursorShape ? (int)s.cursorShape->resourceId : 0, s.cursorCount >= 0 && s.cursorShape);
	return s.cursorCount;
}

BOOL DestroyCursor(HCURSOR) { return 1; }   // PORT: cursors are shared port objects (UI_TOOLKIT 7 item 1)

BOOL GetCursorPos(POINT *p)
{
	if (!p) return 0;
	*p = S().cursor;
	return 1;
}

BOOL SetCursorPos(int x, int y)
{
	State &s = S();
	x = std::max(0, std::min(x, s.cfg.frameWidth - 1));
	y = std::max(0, std::min(y, s.cfg.frameHeight - 1));
	s.platform->WarpMouse(x, y);
	InputMouseMove(x, y);   // Win32 generates the move (Overlap's CFishPanel::HandleMsg 0x4e2c90 moves the cursor)
	return 1;
}

// ================================================================ invalidation and painting

BOOL InvalidateRect(HWND h, const RECT *r, BOOL erase)
{
	State &s = S();
	if (!h) {   // all windows
		std::vector<HWND> all;
		for (auto &kv : s.windows) all.push_back((HWND)kv.first);
		for (HWND x : all) InvalidateRect(x, r, erase);
		return 1;
	}
	Wnd *w = W(h);
	if (!w) return 0;
	RECT client{0, 0, w->rect.right - w->rect.left, w->rect.bottom - w->rect.top};
	RECT x = r ? pb::RectIntersect(*r, client) : client;
	if (pb::RectEmpty(x)) return 1;
	w->update.SetCollapseLimit(32);
	w->update.Add(x);
	if (erase) w->erase = true;
	return 1;
}

BOOL InvalidateRegion(HWND h, const pb::Region &rgn, BOOL erase)
{
	for (const RECT &r : rgn.Rects()) InvalidateRect(h, &r, erase);
	return 1;
}

BOOL ValidateRect(HWND h, const RECT *r)
{
	Wnd *w = W(h);
	if (!w) return 0;
	if (r) w->update.Subtract(*r);
	else w->update.Clear();
	return 1;
}

BOOL GetUpdateRect(HWND h, RECT *r, BOOL)
{
	Wnd *w = W(h);
	if (!w) return 0;
	if (r) *r = w->update.Bounds();
	return !w->update.Empty();
}

BOOL UpdateWindow(HWND h)
{
	Wnd *w = W(h);
	if (!w) return 0;
	if (Visible(w) && !w->update.Empty()) SendMessageA(h, WM_PAINT, 0, 0);
	return 1;
}

static HDC NewWindowDC(Wnd *w, const pb::Region *paint)
{
	State &s = S();
	std::unique_ptr<DC> dc(new DC);
	dc->surface = s.screen;
	dc->screen = true;
	dc->clipped = true;
	if (w) {
		dc->window = w->h;
		dc->origin = ClientOrigin(w);
		dc->clip = VisibleRegion(w);
		if (paint) {
			pb::Region p = *paint;
			p.Offset(dc->origin.x, dc->origin.y);
			dc->clip.Intersect(p);
		}
	} else {
		dc->clip.Add(FrameBounds());
	}
	s.dcs.push_back(std::move(dc));
	return s.dcs.back().get();
}

static void FreeDC(HDC dc)
{
	State &s = S();
	s.dcs.erase(std::remove_if(s.dcs.begin(), s.dcs.end(), [dc](const std::unique_ptr<DC> &p) { return p.get() == dc; }),
		s.dcs.end());
}

HDC BeginPaint(HWND h, PAINTSTRUCT *ps)
{
	Wnd *w = W(h);
	if (!w || !ps) return nullptr;
	pb::Region upd = w->update;
	ps->rcPaint = upd.Bounds();
	w->update.Clear();   // BeginPaint validates
	HDC dc = NewWindowDC(w, &upd);
	if (w->cls && (w->cls->wc.style & CS_OWNDC)) w->ownPaint.push_back(upd);   // PORT23 (GetDC below)
	ps->hdc = dc;
	ps->fErase = 0;
	if (w->erase) {
		w->erase = false;
		ps->fErase = SendMessageA(h, WM_ERASEBKGND, (WPARAM)dc, 0) == 0;
	}
	return dc;
}

BOOL EndPaint(HWND h, const PAINTSTRUCT *ps)
{
	if (!ps || !ps->hdc) return 1;
	Wnd *w = W(h);
	if (w && w->cls && (w->cls->wc.style & CS_OWNDC) && !w->ownPaint.empty()) w->ownPaint.pop_back();   // PORT23
	FreeDC(ps->hdc);
	PresentIfDue();
	return 1;
}

// PORT23 (docs/PORT_M23.md): a window whose class has CS_OWNDC owns ONE device context; BeginPaint hands out that DC with its clipping set
// to the update region, and a GetDC of the same window before EndPaint returns the same DC, still clipped there. MEASURED (not read:
// Windows, not the exe): the Slices play window (BasePuzzleWindowClass, CS_DBLCLKS | CS_OWNDC) blits its whole board with GetDC inside
// its WM_PAINT (QzDevice::Present 0x4c13f0); in the exe's pictures (pic_slices23 l03_select, two VM runs) the lesson's tip text, drawn
// by an earlier paint, survives a later paint whose update region is only the board's dirty part; with an unclipped GetDC the port erased
// it (945 px). Outside a paint (and for other classes) GetDC stays unclipped by the update region.
HDC GetDC(HWND h)
{
	Wnd *w = W(h);
	if (h && !w) return nullptr;
	if (w && !w->ownPaint.empty()) return NewWindowDC(w, &w->ownPaint.back());
	return NewWindowDC(w, nullptr);
}

int ReleaseDC(HWND, HDC dc)
{
	if (!dc) return 0;
	bool screen = dc->screen;
	FreeDC(dc);
	if (screen) PresentIfDue();
	return 1;
}

HDC CreateSurfaceDC(const pb::Surface &surf)
{
	State &s = S();
	std::unique_ptr<DC> dc(new DC);
	dc->surface = surf;
	s.dcs.push_back(std::move(dc));
	return s.dcs.back().get();
}

BOOL DeleteDC(HDC dc)
{
	FreeDC(dc);
	return 1;
}

BOOL BitBlt(HDC dst, int x, int y, int w, int h, HDC src, int sx, int sy, DWORD rop)
{
	if (Hooks().blit) Hooks().blit(dst, x, y, w, h, src, sx, sy, rop);   // EVT1 level 3 (the call as the game makes it)
	if (!dst || !src || w <= 0 || h <= 0) return 0;
	RECT target{x + dst->origin.x, y + dst->origin.y, x + dst->origin.x + w, y + dst->origin.y + h};
	int ssx = sx + src->origin.x, ssy = sy + src->origin.y;
	pb::Surface from = src->surface;
	pb::Region drawn;
	auto one = [&](const RECT &r) {
		RECT i = pb::RectIntersect(target, r);
		if (pb::RectEmpty(i)) return;
		dst->surface.BitBlt(i.left, i.top, i.right - i.left, i.bottom - i.top, &from, ssx + (i.left - target.left),
			ssy + (i.top - target.top), rop);
		drawn.Add(i);
	};
	if (dst->clipped)
		for (const RECT &r : dst->clip.Rects()) one(r);
	else
		one(RECT{0, 0, dst->surface.Width(), dst->surface.Height()});
	if (dst->screen) MarkScreenDirty(drawn);
	return 1;
}

// ================================================================ dialogs, locks

int MessageBoxA(HWND, const char *text, const char *caption, UINT type)
{
	return S().platform->MessageBox(text ? text : "", caption ? caption : "", type);
}

void InitializeCriticalSection(CRITICAL_SECTION *) {}
void DeleteCriticalSection(CRITICAL_SECTION *) {}
void EnterCriticalSection(CRITICAL_SECTION *cs) { cs->m.lock(); }
void LeaveCriticalSection(CRITICAL_SECTION *cs) { cs->m.unlock(); }
LONG InterlockedIncrement(std::atomic<LONG> *v) { return ++*v; }
LONG InterlockedDecrement(std::atomic<LONG> *v) { return --*v; }
LONG InterlockedExchange(std::atomic<LONG> *v, LONG value) { return v->exchange(value); }

} // namespace pbwin
