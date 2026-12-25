// win_edit.cpp -- M5 part of pbwin (pb/win.h): SetWindowTextA / GetWindowTextA and the system "EDIT" class that CEditBox
// (CEditBox::Init 0x5094e0: CreateWindowExA("EDIT", "", 0x44000000 = WS_CHILD | WS_CLIPSIBLINGS, ...), WM_SETFONT with
// the 16-pixel weight-500 font, subclassed by 0x509930) uses for the player name and the save name.
//
// PORT: the original drew this control with Windows' own EDIT window procedure (not part of the game). The rules here
// are the documented Win32 ones for a single-line edit without ES_AUTOHSCROLL / ES_NOHIDESEL, plus what the retail
// pictures of the main menu show (build/BASE1/run/a2_mainmenu_rest.png, Windows 98):
//  * background: the brush the parent returns for WM_CTLCOLOREDIT (MainWndProc 0x444650: brush 0x8081e, text colour
//    0x64b0f8, background colour 0x8081e); the text is drawn opaque with those colours;
//  * the selection, while the control has the focus, in COLOR_HIGHLIGHT / COLOR_HIGHLIGHTTEXT (navy / white);
//  * text at the top of the client area, one pixel from the left edge (measured: the selection of "Player 1" starts at
//    client x 1, rows 0 .. font height - 1);
//  * a two-pixel caret (measured on the retail picture) at the caret position, inverted, blinking every 500 ms.
// Not reproduced: horizontal scrolling of text wider than the control (the game limits the names to 15 / 30
// characters, which fit), IME, undo, the context menu, clipboard keys.
#include "pb/surface_gdi.h"
#include "win_internal.h"

#include <algorithm>
#include <cstring>

namespace pbwin {

using namespace detail;

namespace {

constexpr UINT_PTR kCaretTimer = 0xCA7E;
constexpr int kLeftMargin = 1;
bool g_blink = true;

struct Edit {
	std::string text;
	int selStart = 0, selEnd = 0;   // selEnd = caret
	int limit = 0x7FFE;             // Win32 single-line default (Windows 9x: 32766)
	HFONT font = nullptr;
	bool focused = false;
	bool caretOn = true;
	int top = -1;                   // PORT (UIX1): EditSetTextTop
	int left = kLeftMargin;
	int shift = 0;                  // how far the text is moved to the left for the caret (only with TOP)
	int Top() const { return std::max(0, top); }
};

Edit *E(HWND h)
{
	return reinterpret_cast<Edit *>(GetWindowLongA(h, GWL_USERDATA));
}

void Notify(HWND h, WORD code)
{
	HWND parent = GetParent(h);
	if (parent) SendMessageA(parent, WM_COMMAND, MAKEWPARAM(0, code), (LPARAM)h);
}

int TextX(HDC dc, Edit *e, int upto)
{
	SIZE sz;
	GetTextExtentPoint32A(dc, e->text.data(), upto, &sz);
	return e->left + sz.cx - e->shift;
}

void Paint(HWND h, Edit *e)
{
	PAINTSTRUCT ps;
	HDC dc = BeginPaint(h, &ps);
	if (!dc) return;
	RECT rc;
	GetClientRect(h, &rc);
	HWND parent = GetParent(h);
	HBRUSH br = parent ? (HBRUSH)SendMessageA(parent, WM_CTLCOLOREDIT, (WPARAM)dc, (LPARAM)h) : nullptr;
	if (!br) {   // Win32: no answer = the window colours
		SetTextColor(dc, GetSysColor(COLOR_WINDOWTEXT));
		SetBkColor(dc, GetSysColor(COLOR_WINDOW));
		br = (HBRUSH)GetStockGdiObject(WHITE_BRUSH);
	}
	FillRect(dc, &rc, br);
	HGDIOBJ old = e->font ? SelectObject(dc, (HGDIOBJ)e->font) : nullptr;
	SetTextAlign(dc, TA_TOP | TA_LEFT);
	SetBkMode(dc, e->top >= 0 ? TRANSPARENT : OPAQUE);          // (the brush's and the text's ground are not quite the same colour in 16 bits)
	int n = (int)e->text.size();
	int a = std::min(e->selStart, e->selEnd), b = std::max(e->selStart, e->selEnd);
	if (!e->focused) a = b = 0;   // Win32: the selection is hidden while the control has no focus (no ES_NOHIDESEL)
	e->shift = 0;
	if (e->top >= 0) e->shift = std::max(0, TextX(dc, e, e->selEnd) + 3 - (int)rc.right);
	const int top = e->Top(), left = e->left - e->shift;
	COLORREF fg = GetTextColor(dc), bg = GetBkColor(dc);
	if (a > 0) TextOutA(dc, left, top, e->text.data(), a);
	if (b > a) {
		SetTextColor(dc, GetSysColor(COLOR_HIGHLIGHTTEXT));
		SetBkColor(dc, GetSysColor(COLOR_HIGHLIGHT));
		SetBkMode(dc, OPAQUE);
		TextOutA(dc, TextX(dc, e, a), top, e->text.data() + a, b - a);
		SetTextColor(dc, fg);
		SetBkColor(dc, bg);
		if (e->top >= 0) SetBkMode(dc, TRANSPARENT);
	}
	if (n > b) TextOutA(dc, TextX(dc, e, b), top, e->text.data() + b, n - b);
	if (e->focused && e->caretOn) {
		TEXTMETRICA tm;
		GetTextMetricsA(dc, &tm);
		int x = TextX(dc, e, e->selEnd);
		// the caret inverts the pixels under it (system caret: XOR); two pixels wide, the font's height (measured:
		// the retail main menu, x 589-590, rows 84-103)
		pb::Surface &s = dc->surface;
		for (int i = 0; i < 2 * tm.tmHeight; i++) {
			int sx = x + i / tm.tmHeight + dc->origin.x, sy = i % tm.tmHeight + top + dc->origin.y;
			bool inside = sx >= 0 && sy >= 0 && sx < s.Width() && sy < s.Height();
			if (inside && dc->clipped) inside = dc->clip.Contains(sx, sy);
			if (!inside) continue;
			uint32_t v = pb::gdi::ReadPixel(s, sx, sy);
			pb::gdi::WritePixel(s, sx, sy, (~v) & 0x7FFF);
		}
		if (dc->screen) MarkScreenDirty(pb::Region(RECT{x + dc->origin.x, dc->origin.y + top, x + dc->origin.x + 2, dc->origin.y + top + tm.tmHeight}));
	}
	if (old) SelectObject(dc, old);
	EndPaint(h, &ps);
}

void Redraw(HWND h) { InvalidateRect(h, nullptr, 0); }

void Replace(HWND h, Edit *e, const std::string &ins)
{
	int a = std::min(e->selStart, e->selEnd), b = std::max(e->selStart, e->selEnd);
	std::string t = e->text.substr(0, (size_t)a) + ins + e->text.substr((size_t)b);
	if ((int)t.size() > e->limit) return;   // Win32: the character is refused (a beep) when over the limit
	e->text = t;
	e->selStart = e->selEnd = a + (int)ins.size();
	Notify(h, EN_UPDATE);
	Redraw(h);
	Notify(h, EN_CHANGE);
}

int HitChar(HWND h, Edit *e, int x)
{
	HDC dc = GetDC(h);
	HGDIOBJ old = e->font ? SelectObject(dc, (HGDIOBJ)e->font) : nullptr;
	int best = 0;
	for (int i = 0; i <= (int)e->text.size(); i++) {
		int cx = TextX(dc, e, i);
		if (i == 0 || std::abs(cx - x) < std::abs(TextX(dc, e, best) - x)) best = i;
	}
	if (old) SelectObject(dc, old);
	ReleaseDC(h, dc);
	return best;
}

LRESULT EditProc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
	Edit *e = E(h);
	switch (msg) {
	case WM_CREATE:
		e = new Edit();
		SetWindowLongA(h, GWL_USERDATA, (LONG_PTR)e);
		return 0;
	case WM_DESTROY:
		detail::S().systemTimers++;   // (the system control's own timer: not an event of the game, docs/EVENT_LOG.md)
		KillTimer(h, kCaretTimer);
		detail::S().systemTimers--;
		delete e;
		SetWindowLongA(h, GWL_USERDATA, 0);
		return 0;
	}
	if (!e) return DefWindowProcA(h, msg, wp, lp);
	switch (msg) {
	case WM_PAINT:
		Paint(h, e);
		return 0;
	case WM_ERASEBKGND:
		return 1;   // the paint fills the background with the WM_CTLCOLOREDIT brush
	case WM_SETFONT:
		e->font = (HFONT)wp;
		if (lp) Redraw(h);
		return 0;
	case WM_GETFONT:
		return (LRESULT)e->font;
	case WM_SETTEXT:
		e->text = lp ? (const char *)lp : "";
		e->selStart = e->selEnd = 0;   // Win32: setting the text puts the caret at the start, no selection
		Notify(h, EN_UPDATE);
		Redraw(h);
		Notify(h, EN_CHANGE);
		return 1;
	case WM_GETTEXT: {
		if (!lp || wp == 0) return 0;
		size_t n = std::min((size_t)wp - 1, e->text.size());
		std::memcpy((char *)lp, e->text.data(), n);
		((char *)lp)[n] = 0;
		return (LRESULT)n;
	}
	case WM_GETTEXTLENGTH:
		return (LRESULT)e->text.size();
	case EM_SETSEL: {
		int n = (int)e->text.size();
		int a = (int)(intptr_t)wp, b = (int)(intptr_t)lp;
		if (a < 0) {   // Win32: start -1 removes the selection (the caret stays)
			e->selStart = e->selEnd;
		} else {
			if (b < 0 || b > n) b = n;
			if (a > n) a = n;
			e->selStart = std::min(a, b);   // Win32: the caret goes to the larger of the two
			e->selEnd = std::max(a, b);
		}
		Redraw(h);
		return 1;
	}
	case EM_GETSEL: {
		int a = std::min(e->selStart, e->selEnd), b = std::max(e->selStart, e->selEnd);
		if (wp) *(int *)wp = a;
		if (lp) *(int *)lp = b;
		return MAKELPARAM(a, b);
	}
	case EM_LIMITTEXT:
		e->limit = wp ? (int)wp : 0x7FFE;
		return 0;
	case EM_REPLACESEL:
		Replace(h, e, lp ? (const char *)lp : "");
		return 0;
	case WM_SETFOCUS:
		e->focused = true;
		e->caretOn = true;
		detail::S().systemTimers++;
		if (g_blink) SetTimer(h, kCaretTimer, 500, nullptr);
		detail::S().systemTimers--;
		Redraw(h);
		return 0;
	case WM_KILLFOCUS:
		e->focused = false;
		detail::S().systemTimers++;
		KillTimer(h, kCaretTimer);
		detail::S().systemTimers--;
		Redraw(h);
		return 0;
	case WM_TIMER:
		if (wp == kCaretTimer) {
			e->caretOn = !e->caretOn;
			Redraw(h);
			return 0;
		}
		break;
	case WM_CHAR: {
		BYTE c = (BYTE)wp;
		if (c == VK_BACK) {
			int a = std::min(e->selStart, e->selEnd), b = std::max(e->selStart, e->selEnd);
			if (a == b && a > 0) e->selStart = a - 1;
			if (a != b || a > 0) Replace(h, e, "");
			return 0;
		}
		if (c < 0x20) return 0;   // Enter, Esc, Tab and control characters insert nothing (single line)
		Replace(h, e, std::string(1, (char)c));
		return 0;
	}
	case WM_KEYDOWN: {
		bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
		int n = (int)e->text.size(), caret = e->selEnd, anchor = e->selStart;
		switch (wp) {
		case VK_LEFT: caret = std::max(0, caret - 1); break;
		case VK_RIGHT: caret = std::min(n, caret + 1); break;
		case VK_HOME: caret = 0; break;
		case VK_END: caret = n; break;
		case VK_DELETE: {
			int a = std::min(e->selStart, e->selEnd), b = std::max(e->selStart, e->selEnd);
			if (a == b && b < n) { e->selStart = a; e->selEnd = a + 1; }
			if (a != b || b < n) Replace(h, e, "");
			return 0;
		}
		default:
			return 0;
		}
		e->selEnd = caret;
		e->selStart = shift ? anchor : caret;
		Redraw(h);
		return 0;
	}
	case WM_LBUTTONDOWN: {
		SetFocus(h);
		int i = HitChar(h, e, GET_X_LPARAM(lp));
		e->selStart = e->selEnd = i;
		Redraw(h);
		return 0;
	}
	}
	return DefWindowProcA(h, msg, wp, lp);
}

} // namespace

void RegisterEditClass()
{
	WNDCLASSA wc;
	wc.style = 0;
	wc.lpfnWndProc = EditProc;
	wc.lpszClassName = "EDIT";
	RegisterClassA(&wc);
}

void EditSetCaretBlink(bool blinking) { g_blink = blinking; }

BOOL SetWindowTextA(HWND h, const char *s) { return (BOOL)SendMessageA(h, WM_SETTEXT, 0, (LPARAM)(s ? s : "")); }

int GetWindowTextA(HWND h, char *buf, int max)
{
	if (!buf || max <= 0) return 0;
	buf[0] = 0;
	return (int)SendMessageA(h, WM_GETTEXT, (WPARAM)max, (LPARAM)buf);
}

void EditSetTextTop(HWND h, int top, int left)
{
	if (Edit *e = E(h)) { e->top = top; e->left = left; Redraw(h); }
}

int GetWindowTextLengthA(HWND h) { return (int)SendMessageA(h, WM_GETTEXTLENGTH, 0, 0); }

} // namespace pbwin
