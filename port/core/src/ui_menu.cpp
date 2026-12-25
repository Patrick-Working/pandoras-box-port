// ui_menu.cpp -- milestone M9: the drop-down menu of the frame screens (command 0x36, ShowDropMenu 0x414290, src_tu/tu006_app.cpp):
// LANGENU's menu 0x69 (its first popup: Main Screen 40001, Save 40004, Minimize 40002, Options 40007, Exit 40008), owner-drawn
// items (MakeMenuOwnerDraw 0x413ff0, MeasureItem 0x414100, DrawItem 0x414170) over "drop.bmp", tracked by TrackPopupMenuEx
// (0x188: right-aligned at the pointer + (5, -5), the command returned).
// PORT: pbwin has no system menu: the popup is a small modal window of its own with Windows 98's menu frame (three lines,
// measured on the retail picture A14: 0xdfdfdf / black, white / 0x7f7f7f, 0xbfbfbf), items 3 pixels inside it. Tracking
// as Windows does it for these menus: the item under the pointer is selected, a click on an enabled item returns its id, Esc
// or a click outside returns 0. PUN1, the keyboard (docs/PORT_PUNCH.md 2): Up / Down go round over all items, the grey ones too,
// Home / End to the ends, Enter takes the selected item (a grey one or none: the menu closes, 0), Alt and F10 close it. Letters do
// nothing: MakeMenuOwnerDraw replaced the items' texts by its own drawing, so Windows asks the window (WM_MENUCHAR), and MainWndProc
// 0x444650 has no answer.
#include "pb/story.h"
#include "pb/evlog.h"
#include "pb/game_state.h"
#include "pb/puzzle.h"
#include "pb/strings.h"
#include "pb/surface_gdi.h"
#include "pb/text_notes.h"

#include <algorithm>

namespace pb {

using namespace pbwin;

TestLog<std::string> g_menuLog;
int g_menuSelected = -1;
MenuUnder g_menuUnder;
std::function<void(int)> g_menuHook;   // PORT test hook: called with the selected command after the menu closed
std::function<int(const std::vector<std::pair<int, std::string>> &)> g_menuAnswer;   // PORT test hook (EVT1): answers the popup unshown

namespace {

struct MenuEntry { uint16_t id; std::string text; bool disabled; int width, height; };

class CDropMenu : public CScrDialog {
public:
	CDropMenu() : CScrDialog(-1) {}
	HWND Create(RECT) override
	{
		ScreenFramework &f = FW();
		int w = 0, h = 0;
		for (auto &e : m_items) { w = std::max(w, e.width); h += e.height; }
		// Windows' popup menu adds the check-mark width - 1 to an owner-drawn item's measured width (retail A14: 158 = 13 + 133 + 12)
		w += GetSystemMetrics(SM_CXMENUCHECK) - 1;
		m_w = w + 6;
		m_h = h + 6;
		RECT r{m_x - m_w, m_y, m_x, m_y + m_h};   // TPM_RIGHTALIGN: the right edge at x
		if (r.left < 0) OffsetRect(&r, -r.left, 0);
		{
			Surface &scr = Screen();
			MenuUnder &u = g_menuUnder;
			u = MenuUnder();
			const int x0 = std::max(0, (int)r.left), y0 = std::max(0, (int)r.top), x1 = std::min(scr.Width(), (int)r.right), y1 = std::min(scr.Height(), (int)r.bottom);
			if (scr.HasPixels() && x1 > x0 && y1 > y0) {
				u.left = x0; u.top = y0; u.w = x1 - x0; u.h = y1 - y0;
				u.notes = textnotes::Cut(scr, Rect{x0, y0, x1, y1});
				for (int y = y0; y < y1; y++)
					for (int x = x0; x < x1; x++) u.px.push_back((uint16_t)(scr.RawPixel((uint32_t)x, y) & 0x7fff));
			}
		}
		HWND hw = CreateWindowExA(0, "ScrDialogWindowClass", "", WS_POPUP, r.left, r.top, m_w, m_h, f.mainWnd, nullptr, nullptr, nullptr);
		if (!hw) return nullptr;
		m_hWnd = hw;
		m14.Create(m_w, m_h, 16);
		ShowWindow(hw, SW_SHOW);
		SetWindowPos(hw, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOSIZE | SWP_NOMOVE);
		f10 = true;
		InvalidateRect(hw, nullptr, 0);
		return hw;
	}
	bool Destroy() override
	{
		g_menuUnder = MenuUnder();
		if (m_hWnd) DestroyWindow(m_hWnd);
		m_hWnd = nullptr;
		return true;
	}
	bool PaintDlg(const PAINTSTRUCT &) override
	{
		Surface &s = m14;
		HDC dc = CreateSurfaceDC(s);
		auto line = [&](int x0, int y0, int x1, int y1, COLORREF c) {   // a 1-pixel bar, right / bottom excluded (the system's
			for (int y = y0; y < y1; y++)                                 // menu colours on the display: not dithered, retail A14)
				for (int x = x0; x < x1; x++) s.SetPixel((uint32_t)x, y, c);
		};
		int W = m_w, H = m_h;
		line(0, 0, W - 1, 1, 0xdfdfdf); line(0, 0, 1, H - 1, 0xdfdfdf);          // outer: light top / left
		line(W - 1, 0, W, H, 0); line(0, H - 1, W, H, 0);                        //        black right / bottom
		line(1, 1, W - 2, 2, 0xffffff); line(1, 1, 2, H - 2, 0xffffff);           // second: white top / left
		line(W - 2, 1, W - 1, H - 1, 0x7f7f7f); line(1, H - 2, W - 1, H - 1, 0x7f7f7f);   // dark grey right / bottom
		line(2, 2, W - 2, 3, 0xbfbfbf); line(2, 2, 3, H - 2, 0xbfbfbf);           // third: the menu colour all round
		line(W - 3, 2, W - 2, H - 2, 0xbfbfbf); line(2, H - 3, W - 2, H - 2, 0xbfbfbf);
		int y = 3;
		for (size_t i = 0; i < m_items.size(); i++) {   // DrawItem 0x414170
			const MenuEntry &e = m_items[i];
			RECT rc{3, y, W - 3, y + e.height};
			HDC src = CreateSurfaceDC(m_drop);
			// (the item's DC has its origin inside the frame: rcItem and so the picture's source start at (0, 0))
			BitBlt(dc, rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top, src, rc.left - 3, rc.top - 3, kRopSrcCopy);
			DeleteDC(src);
			COLORREF old;
			if (e.disabled) {
				old = SetTextColor(dc, 0x478e);
			} else if ((int)i == m_sel) {
				// FillRect with the brush 0x3183e on the menu's DC: Windows 98's brush dither (M5's rule), the pattern's phase
				// fitted on the retail picture A14_menu_hover2 (screen x, screen y + 1; PORT: the blue channel's order inside
				// the matrix is not determined by it: 541 of 2,088 bar pixels still differ there)
				RECT wr;
				GetWindowRect(m_hWnd, &wr);
				for (int yy = rc.top; yy < rc.bottom; yy++)
					for (int xx = rc.left; xx < rc.right; xx++)
						gdi::WritePixel(s, xx, yy, gdi::BrushPixel(s, xx + wr.left, yy + wr.top + 1, 0x3183e, false));
				old = SetTextColor(dc, 0x53a6fa);
			} else {
				old = SetTextColor(dc, 0x3183e);
			}
			SetBkMode(dc, TRANSPARENT);
			HGDIOBJ of = SelectObject(dc, (HGDIOBJ)m_font);
			TextOutA(dc, rc.left + GetSystemMetrics(SM_CXMENUCHECK), rc.top, e.text.c_str(), (int)e.text.size());
			SelectObject(dc, of);
			SetTextColor(dc, old);
			y += e.height;
		}
		DeleteDC(dc);
		return true;
	}
	int HitItem(POINT pt)
	{
		if (pt.x < 3 || pt.x >= m_w - 3) return -1;
		int y = 3;
		for (size_t i = 0; i < m_items.size(); i++) {
			if (pt.y >= y && pt.y < y + m_items[i].height) return (int)i;
			y += m_items[i].height;
		}
		return -1;
	}
	LRESULT WindowProc(HWND h, UINT msg, WPARAM wp, LPARAM lp, bool def) override
	{
		POINT pt{(short)LOWORD(lp), (short)HIWORD(lp)};
		if (msg == WM_MOUSEMOVE || msg == WM_LBUTTONUP) {   // (a captured pointer: its position in this window's client)
			GetCursorPos(&pt);
			ScreenToClient(h, &pt);
		}
		switch (msg) {
		case WM_PAINT: {
			PAINTSTRUCT ps;
			BeginPaint(h, &ps);
			PaintDlg(ps);
			HDC src = CreateSurfaceDC(m14);
			RECT rc = ps.rcPaint;
			BitBlt(ps.hdc, rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top, src, rc.left, rc.top, kRopSrcCopy);
			DeleteDC(src);
			EndPaint(h, &ps);
			return 0;
		}
		case WM_MOUSEMOVE: {
			Select(HitItem(pt));   // (a grey item looks the same selected: DrawItem asks for ODS_DISABLED first)
			return 0;
		}
		case WM_LBUTTONUP: {
			int i = HitItem(pt);
			if (i >= 0 && !m_items[(size_t)i].disabled) PostMessageA(h, PB_WM_ENDMODAL, m_items[(size_t)i].id, 0);
			return 0;
		}
		}
		return def ? DefWindowProcA(h, msg, wp, lp) : 0;
	}
	void Select(int i)
	{
		if (i == m_sel) return;
		m_sel = g_menuSelected = i;
		InvalidateRect(m_hWnd, nullptr, 0);
	}
	// a key of the menu's loop; true: the menu ends with fc
	bool Key(WPARAM vk)
	{
		const int n = (int)m_items.size();
		switch (vk) {
		case VK_DOWN: if (n) Select((m_sel + 1) % n); break;
		case VK_UP: if (n) Select(m_sel <= 0 ? n - 1 : m_sel - 1); break;
		case VK_HOME: if (n) Select(0); break;
		case VK_END: Select(n - 1); break;
		case VK_RETURN:
			fc = m_sel >= 0 && !m_items[(size_t)m_sel].disabled ? m_items[(size_t)m_sel].id : 0;
			return true;
		case VK_ESCAPE: case VK_MENU: case VK_F10:
			fc = 0;
			return true;
		}
		return false;
	}
	int DoModal() override   // TrackPopupMenuEx's loop
	{
		ScreenFramework &f = FW();
		SetCapture(m_hWnd);
		MSG msg;
		for (;;) {
			if (PeekMessageA(&msg, nullptr, 0, 0, PM_REMOVE)) {
				if (msg.message == WM_QUIT) break;
				if (msg.message == PB_WM_ENDMODAL) {
					fc = (int)msg.wParam;
					break;
				}
				if (msg.message == WM_KEYDOWN || msg.message == WM_SYSKEYDOWN) {
					if (Key(msg.wParam)) break;
					continue;
				}
				if (msg.message == WM_LBUTTONDOWN || msg.message == WM_RBUTTONDOWN) {
					// APP1: the menu holds the capture, so every click arrives here; one outside its rectangle closes it
					RECT wr;
					GetWindowRect(m_hWnd, &wr);
					if (msg.hwnd != m_hWnd || !PtInRect(&wr, msg.pt)) { fc = 0; break; }
				}
				if (msg.message == WM_SYSCOMMAND && (msg.wParam & 0xfff0) == SC_CLOSE) {   // APP1: the window's close button: the menu
					PostMessageA(msg.hwnd, msg.message, msg.wParam, msg.lParam);                // ends, then the quit question comes
					fc = 0;
					break;
				}
				if (msg.hwnd == m_hWnd || msg.message == WM_PAINT || msg.message == WM_TIMER) DispatchMessageA(&msg);
			} else {
				// PORT10: no status-line tick here. TrackPopupMenuEx's loop (0x188 = TPM_NONOTIFY: no WM_ENTERIDLE) never runs
				// the game's IdleTick 0x441910; a pending status text is written only by the main window's WM_PAINT (0x444cb5
				// -> 0x4fc240), i.e. when something under the menu repaints (BLD10: StatusBar::SetText 0x4fee60's 250 ms delay)
				if (!AppActive()) { fc = 0; break; }   // APP1: another program came to the front (Windows closes a menu then)
				if (f.modalIdle) f.modalIdle(this);
				else WaitMessage();
			}
		}
		ReleaseCapture();
		return fc;
	}
	std::vector<MenuEntry> m_items;
	int m_x = 0, m_y = 0, m_w = 0, m_h = 0, m_sel = -1;
	Surface m_drop;
	HFONT m_font = nullptr;
};

} // namespace

// ShowDropMenu 0x414290 (command 0x36)
void ShowDropMenu()
{
	ScreenFramework &f = FW();
	App &a = TheApp();
	Music_PlaySound(0x36);
	std::vector<PeStringTable::MenuItem> items;
	if (f.strings) f.strings->Table(StringModule::Lang).GetMenuItems(0x69, 0, items);
	std::unique_ptr<CDropMenu> m(new CDropMenu);
	m->m_drop.Load("drop.bmp", f.ScreensDir(), 0, 0, 1);
	m->m_font = MakeFontFromStrings(0x1f, 0x20, 0x23, 0x24, -16);   // MakeMenuOwnerDraw: one font per item (the same font)
	bool gray41 = false, gray44 = false;
	switch (f.current) {
	case 100:
		gray41 = true;
		// fall through
	case 150: case 501: case 600: case 1100: case 1101: case 1103:
		gray44 = true;
	}
	HDC dc = GetDC(a.mainWnd);
	HGDIOBJ old = SelectObject(dc, (HGDIOBJ)m->m_font);
	for (auto &it : items) {
		if (it.flags & 0x800) continue;   // (a separator: none in this menu)
		MenuEntry e;
		e.id = it.id;
		e.text = it.text;
		// EnableMenuItem(0x9c41 / 0x9c47 / 0x9c44, MF_ENABLED) first (the template greys them), then the screen's greys
		bool grayed = (it.flags & 1) != 0;
		if (it.id == 0x9c41 || it.id == 0x9c47 || it.id == 0x9c44) grayed = false;
		e.disabled = grayed || (it.id == 0x9c41 && gray41) || (it.id == 0x9c44 && gray44);
		SIZE sz{0, 0};
		GetTextExtentPoint32A(dc, e.text.c_str(), (int)e.text.size(), &sz);   // MeasureItem 0x414100
		e.width = GetSystemMetrics(SM_CXMENUCHECK) + sz.cx;
		e.height = sz.cy;
		m->m_items.push_back(e);
	}
	SelectObject(dc, old);
	ReleaseDC(a.mainWnd, dc);
	{
		std::string st = "items";
		for (auto &e : m->m_items) st += " " + std::to_string(e.id) + ":" + (e.disabled ? "1" : "0");
		g_menuLog.push_back(st);   // PORT test hook: the items and their grey state
	}
	g_menuSelected = -1;
	PG().menuOpen = true;   // g_005ba426
	POINT pt{0, 0};
	GetCursorPos(&pt);
	m->m_x = pt.x + 5;
	m->m_y = pt.y - 5;
	int r = 0;
	if (g_menuAnswer) {
		// PORT test hook (EVT1): the popup is answered without being shown, as the rebuilt exe's test hook answers
		// TrackPopupMenuEx (src_test/testhook.cpp th_menu: `menu ID` / `open menu NAME`, else 0)
		std::vector<std::pair<int, std::string>> its;
		for (auto &e : m->m_items) its.push_back({e.id, e.text});
		r = g_menuAnswer(its);
	} else if (m->Create(RECT{})) {
		f.dialogs[m->m_hWnd] = m.get();
		f.modal.push_back(m.get());
		r = m->DoModal();
		f.modal.pop_back();
		f.dialogs.erase(m->m_hWnd);
		m->Destroy();
	}
	PG().menuOpen = false;
	if (evlog::On()) {
		std::string st = "items";
		for (auto &e : m->m_items) st += " " + std::to_string(e.id) + ":" + (e.disabled ? "1" : "0");
		evlog::Emit("menu.track", 0x414290, st + " -> " + std::to_string(r));
	}
	DeleteObject(m->m_font);
	RECT rc{0x294, 7, 800, 0xfa};
	InvalidateRect(a.mainWnd, &rc, 0);
	UpdateWindow(a.mainWnd);
	g_menuLog.push_back("menu " + std::to_string(r));
	if (g_menuHook) g_menuHook(r);
	switch (r) {
	case 0x9c41:   // Main Screen
		GotoScreen(100, true, -1);
		break;
	case 0x9c42:   // Minimize
		ShowWindow(a.mainWnd, SW_MINIMIZE);   // APP1: the window itself, not only the flag
		break;
	case 0x9c44:   // Save: the running puzzle's attempt time and state record, then the Save dialog
		Host().Pause();
		if (PG().puzzle && a.game) {
			int key = RandomG().reqKey;
			double t = (double)PG().watch.Running() * 0.001;
			if (PG().mode == 1) a.game->m_mapDA8[(uint32_t)key] = t;
			else if (PG().mode > 1 && PG().mode <= 5) a.game->m_mapD98[(uint32_t)key] = t;
			a.game->m_bDirty = 1;
			SavePuzzleRecord(*a.game, key);
		}
		ShowSaveDialog();
		Host().Resume();
		break;
	case 0x9c47:   // Options
		Host().Pause();
		ShowOptionsDialog();
		Host().Resume();
		break;
	case 0x9c48:   // Exit Pandora's Box
		PostMessageA(a.mainWnd, WM_SYSCOMMAND, SC_CLOSE, 0);
		break;
	}
}

} // namespace pb
