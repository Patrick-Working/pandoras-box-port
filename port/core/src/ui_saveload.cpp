// ui_saveload.cpp -- milestone M9: the Load and Save dialogs (TU 25 src_tu/tu025_saveloaddlg.cpp; CLoadDlg vtable 0x586954 on
// screen 0x65, CSaveDlg 0x586974 on screen 0x66) and their commands (AppInit: 0x2c0 Delete, 0x2c2 Load, 0x2c3 Save).
#include "pb/story.h"
#include "pb/game_state.h"
#include "pb/media.h"
#include "pb/puzzle.h"
#include "pb/wide_frames.h"

#include <algorithm>
#include <cstring>

namespace pb {

using namespace pbwin;

namespace {
GameState *Game() { return TheApp().game.get(); }
CButton *Btn(unsigned id)
{
	CScreenObject *o = FW().Obj(id);
	return o && o->Type() == 1 ? static_cast<CButton *>(o) : nullptr;
}
void MoveText(CButton *b, int dx, int dy)
{
	if (!b) return;
	b->txt.x += dx;
	b->txt.y += dy;
	if (b->m_bShown) b->Invalidate();
}
void SetDisabled(CButton *b, bool d)
{
	if (!b) return;
	b->f2dd = d;
	if (b->m_bShown) {
		if (d && !b->bmp.HasPixels()) b->CreateDisabled();
		b->Invalidate();
	}
}
void ListSelect(CListBox *l, int k)   // CListBox::SetSelection 0x43f7f0
{
	l->m_nSel = k;
	l->ScrollToSelection();
	if (CScreen *s = FW().Scr(l->m_nScreenId)) InvalidateRect(s->m_hWnd, &l->m_rc, 0);
}
std::string *ItemName(CListBox *l, int k)
{
	auto it = l->m_items.find((unsigned)k);
	return it == l->m_items.end() ? nullptr : (std::string *)it->second.data;
}
std::string TrimLeft(const std::string &s)
{
	size_t i = 0;
	while (i < s.size() && std::isspace((unsigned char)s[i])) i++;
	return s.substr(i);
}
std::string Upper(std::string s)
{
	for (char &c : s) {
		unsigned char u = (unsigned char)c;
		if ((u >= 'a' && u <= 'z') || (u >= 0xe0 && u <= 0xfe && u != 0xf7)) c = (char)(u - 0x20);
	}
	return s;
}
// GameState::FillList 0x429c10: the saves (the root's directories except Autosave, the part before the last '.'), sorted,
// into the list from key 0, row 0 selected
void FillList(GameState &g, CListBox *list, std::vector<std::unique_ptr<std::string>> &names)
{
	std::vector<std::string> v;
	g.ListSaves(v);
	for (auto &s : v) names.emplace_back(new std::string(s));
	int n = 0;
	for (auto &p : names) list->SetItem((unsigned)n++, p.get(), true);
	// (the root always holds Autosave, so the original's FindFirst never failed: row 0 is selected even with no save)
	list->m_nSel = 0;
	list->ScrollToSelection();
	if (CScreen *s = FW().Scr(list->m_nScreenId)) InvalidateRect(s->m_hWnd, &list->m_rc, 0);
}

// ---- PORT (UIX1, docs/PORT_SIZES.md): the wide view's larger OPTIONS, SAVE and LOAD. The box is the disc's 700.bmp, 34 rows longer: the leather under its
// field, which is plain there, goes on, so that buttons of 48 have room
constexpr int kBoxButtons = 468;                // (the upper edge of the row of buttons)
// its row of buttons: three places of one width; LEFT, MIDDLE, RIGHT an id or 0
void BoxButtons(unsigned left, unsigned middle, unsigned right, int top = kBoxButtons)
{
	const unsigned id[3] = {left, middle, right};
	for (int k = 0; k < 3; k++)
		if (CButton *b = id[k] ? Btn(id[k]) : nullptr) wideframes::LargerButton(*b, RECT{12 + 156 * k, top, 158 + 156 * k, top + wideframes::kButtonH});
}
// the lists: rows of 50 and more, the arrows as in the main menu (46). SAVE's field is 28 rows longer still, so that the name's field is as high as a row (52)
constexpr int kBoxBar = 38, kBoxArrow = 46, kSaveMore = 28, kSaveName = 52, kSaveRail = 15, kField = 57;
void BoxList(CListBox &l, const RECT &r, int row, int rows)
{
	const int h = r.bottom - r.top;
	const bool larger = wideframes::LargerList(l, h, kBoxBar, kBoxArrow);
	l.m_wideRow = row;
	l.m_wideEm = 0;
	l.SetItemCallback(wideframes::NameItem, wideframes::kNameMost, 0x6aabec);
	l.m_rowHeight = row;
	l.m_rc = r;
	const int top = r.top + (h - row * rows) / 2;
	l.m_rcInner = RECT{59, top, r.right - (larger ? kBoxBar : 0x17) - 4, top + row * rows};
}
} // namespace

// ================================================================ CLoadDlg
class CLoadDlg : public CScrDialog {
public:
	explicit CLoadDlg(int id) : CScrDialog(id) {}   // 0x43d3e0
	HWND Create(RECT rc) override   // 0x43d530
	{
		HWND h = CScrDialog::Create(rc);
		m_pList = dynamic_cast<CListBox *>(FW().Obj(0x2be));
		if (!m_pList) return h;
		m_pList->SetItemCallback(TextItemCallback, 0x10, 0x6aabec);
		if (g_wideScreens) BoxList(*m_pList, RECT{43, kField, 438, kField + 390}, 55, 7);
		m_pList->Clear();
		m_names.clear();
		MoveText(Btn(0x2c1), 0, 2);
		if (Game()) FillList(*Game(), m_pList, m_names);
		if (m_pList->m_items.empty()) {
			if (CButton *b = Btn(0x2c2)) { b->Disable(); MoveText(b, 0, 2); }
			if (CButton *b = Btn(0x2c0)) { b->Disable(); MoveText(b, 0, 2); }
		} else {
			if (CButton *b = Btn(0x2c2)) { b->Enable(); MoveText(b, 0, 2); }
			if (CButton *b = Btn(0x2c0)) { b->f2dd = false; if (b->m_bShown) b->Invalidate(); MoveText(b, 0, 2); }
			ListSelect(m_pList, 0);
		}
		if (g_wideScreens) {
			HFONT none = nullptr;
			wideframes::NameLetters(*m_pList, m_names, nullptr, none, 0);
			BoxButtons(0x2c2, 0x2c0, 0x2c1);
		}
		return h;
	}
	void Wider(CScreen &content) override { wideframes::LongerScreen(content, 475, wideframes::kBoxMore); }
	bool Destroy() override   // 0x43e500 (one body for both dialogs)
	{
		CScrDialog::Destroy();
		if (m_pList) m_pList->Clear();
		m_pList = nullptr;
		m_names.clear();
		return true;
	}
	void OnOk()   // 0x43d890 (command 0x2c2)
	{
		if (!m_pList || m_pList->m_nSel < 0) return;
		std::string *n = ItemName(m_pList, m_pList->m_nSel);
		if (!n) return;
		std::string name = *n, reserved = LangString(0x17);
		if (name == "Autosave" || name == reserved) PostMessageA(m_hWnd, PB_WM_ENDMODAL, 2, 0);
		else if (!Game() || !Game()->CopySave("", name)) ShowMessageId(0x3f9, 0, -1);
		else PostMessageA(m_hWnd, PB_WM_ENDMODAL, 1, 0);
	}
	void DeleteSelected()   // 0x43da40 (command 0x2c0)
	{
		if (!m_pList) return;
		int sel = m_pList->m_nSel;
		if (sel < 0 || !ItemName(m_pList, sel)) return;
		std::string name = *ItemName(m_pList, sel);
		if (ShowMessageId(0x3fc, 4, -1) == 7) return;
		if (Game() && Game()->DeleteSave(name)) {
			int n = (int)m_names.size();
			for (int i = 0; i < n; i++) {
				if (m_names[(size_t)i] && name == *m_names[(size_t)i]) {
					m_pList->RemoveItem((unsigned)i);
					m_names[(size_t)i].reset();
					if (!m_pList->m_items.empty()) {
						bool found = false;
						int j = i;
						do { j--; if (ItemName(m_pList, j)) { found = true; break; } } while (j >= 0);
						if (!found) {
							unsigned last = std::prev(m_pList->m_items.end())->first;
							j = i;
							do { j++; if (ItemName(m_pList, j)) { found = true; break; } } while ((unsigned)j < last);
						}
						ListSelect(m_pList, found ? j : -1);
					} else {
						ListSelect(m_pList, -1);
					}
					PostMessageA(m_hWnd, PB_WM_EDIT_CHANGED, 0, 2);
					break;
				}
			}
		} else {
			ShowMessageId(0x3f8, 0, -1);
		}
		if (m_pList->m_items.empty()) {
			if (CButton *b = Btn(0x2c2)) b->Disable();
			if (CButton *b = Btn(0x2c0)) b->Disable();
		} else {
			if (CButton *b = Btn(0x2c2)) b->Enable();
			SetDisabled(Btn(0x2c0), false);
		}
	}
	LRESULT WindowProc(HWND h, UINT msg, WPARAM wp, LPARAM lp, bool def) override   // 0x43de20
	{
		switch (msg) {
		case PB_WM_LIST_DELETE:
			if (CButton *b = Btn(0x2c0)) if (!b->f2dd) DeleteSelected();
			break;
		case PB_WM_LIST_ACTIVATE:
			OnOk();
			break;
		}
		return CScrDialog::WindowProc(h, msg, wp, lp, def);
	}
	CListBox *m_pList = nullptr;
	std::vector<std::unique_ptr<std::string>> m_names;
};

// ================================================================ CSaveDlg
class CSaveDlg : public CScrDialog {
public:
	explicit CSaveDlg(int id) : CScrDialog(id) {}   // 0x43deb0
	HWND Create(RECT rc) override   // 0x43e000
	{
		HWND h = CScrDialog::Create(rc);
		ScreenFramework &f = FW();
		CScreen *scr = f.Scr(m_screenId);
		if (scr) scr->m_busy = true;
		m_pList = dynamic_cast<CListBox *>(f.Obj(0x2bd));
		m_pEdit = dynamic_cast<CEditBox *>(f.Obj(0x2e5));
		if (!m_pList || !m_pEdit) { if (scr) scr->m_busy = false; return h; }   // PORT: the original crashed on a missing object
		m_pEdit->Limit(0x1e);
		m_pList->SetItemCallback(TextItemCallback, 0x10, 0x6aabec);
		if (g_wideScreens) WidePlaces();
		m_pList->Clear();
		m_names.clear();
		MoveText(Btn(0x2c1), 0, 2);
		MoveText(Btn(0x2c3), 0, 2);
		if (Game()) FillList(*Game(), m_pList, m_names);
		if (CButton *b = Btn(0x2c0)) {
			if (m_pList->m_items.empty()) {
				b->Disable();
				MoveText(b, 0, 2);
			} else {
				b->Enable();
				ListSelect(m_pList, 0);
				MoveText(b, 0, 2);
			}
		}
		int sel = m_pList->m_nSel;
		std::string t = (sel < 0 || m_pList->m_items.empty() || !ItemName(m_pList, sel)) ? LangString(0x14) : *ItemName(m_pList, sel);
		if (g_wideScreens) BoxButtons(0x2c3, 0x2c0, 0x2c1, kBoxButtons + kSaveMore);
		if (scr) scr->m_busy = false;
		InvalidateRect(m_hWnd, nullptr, 0);
		UpdateWindow(m_hWnd);
		m_pEdit->SetText(t);
		m_pEdit->SetSel(0, -1);
		OnNameChanged();
		if (scr) scr->SetFocusObject(0x2e5);
		return h;
	}
	// PORT (UIX1): the box longer by KSAVEMORE rows in its field and by the leather under it; the rail under the name's field, a part of a picture of its own
	// (0x2f6: field, rail and list together), goes into the background at its new place
	void Wider(CScreen &content) override
	{
		wideframes::LongerScreen(content, {{250, kSaveMore}, {475, wideframes::kBoxMore}});
		auto *b = dynamic_cast<CBitmap *>(FW().Obj(0x2f6));
		if (!b || !b->m_image.HasPixels() || content.m_pieces.empty()) return;
		const int top = kField + kSaveName;
		wideframes::Piece(content.m_pieces, b->m_image, 43, top - 24, RECT{43, top, 439, top + kSaveRail});
		Surface t;
		if (wideframes::Compose(t, content.m_surf88.Width(), content.m_surf88.Height(), nullptr, content.m_pieces)) content.m_surf88 = t;
		b->m_bShown = false;
	}
	void WidePlaces()
	{
		const int top = kField + kSaveName + kSaveRail;
		BoxList(*m_pList, RECT{43, top, 438, top + 351}, 50, 7);
		m_pEdit->m_rc = RECT{43, kField, 438, kField + kSaveName};
		MoveWindow(m_pEdit->m_hEdit, 43, kField, 438 - 43, kSaveName, 0);
	}
	void WideLetters() { if (g_wideScreens && m_pList && m_pEdit) wideframes::NameLetters(*m_pList, m_names, m_pEdit, m_nameFont, 59 - 43); }
	bool Destroy() override   // 0x43e500
	{
		if (m_nameFont) SendMessageA(m_pEdit->m_hEdit, WM_SETFONT, 0, 0);
		CScrDialog::Destroy();
		if (m_nameFont) DeleteObject(m_nameFont);
		m_nameFont = nullptr;
		if (m_pList) m_pList->Clear();
		m_pList = nullptr;
		m_names.clear();
		return true;
	}
	int DoModal() override   // 0x43e580: the dialog's OWN loop (it does not call CScrDialog::DoModal 0x4f4460)
	{
		// EVT1: found by the event log (st_story: the exe sets the focus -1 / 0x2e5 once, the port's earlier version then ran the base
		// loop, which set it again with its sound). Read in src_tu/tu025_saveloaddlg.cpp 0x43e580: App::PauseStopwatches 0x444610,
		// SetFocus, SetFocusObject(-1), SetFocusObject(0x2e5), InvalidateRect, ReleaseCapture, then its Peek loop (no ShowCursor).
		ScreenFramework &f = FW();
		PauseStopwatches();   // App::PauseStopwatches 0x444610 (PORT25: the call was missing)
		SetFocus(m_hWnd);
		if (CScreen *s = f.Scr(m_screenId)) {
			s->SetFocusObject(-1);
			s->SetFocusObject(0x2e5);
		}
		InvalidateRect(m_hWnd, nullptr, 0);
		ReleaseCapture();
		MSG msg;
		for (;;) {
			if (PeekMessageA(&msg, nullptr, 0, 0, PM_REMOVE)) {
				if (msg.message == WM_QUIT) {
					PostQuitMessage(0);
					ReleaseCapture();
					ResumeStopwatches();   // App::ResumeStopwatches 0x444630
					return 0;
				}
				TranslateMessage(&msg);
				switch (msg.message) {
				case WM_ACTIVATEAPP:
					msg.hwnd = f.mainWnd;
					DispatchMessageA(&msg);
					break;
				case WM_KEYDOWN:
					if (msg.wParam != VK_ESCAPE) DispatchMessageA(&msg);
					else PostMessageA(f.mainWnd, WM_SYSCOMMAND, SC_CLOSE, 0);
					break;
				case PB_WM_BACK:                                       // PORT (LST2)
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
				// PORT: as CScrDialog::DoModal, a wait instead of the original's busy loop; the headless tests act from the hook
				if (f.modalIdle) f.modalIdle(this);
				else WaitMessage();
			}
		}
	}
	void OnNameChanged()   // 0x43e710
	{
		WideLetters();
		std::string name = TrimLeft(m_pEdit->GetText());
		if (name.empty()) {
			SetDisabled(Btn(0x2c3), true);
			SetDisabled(Btn(0x2c0), true);
			ListSelect(m_pList, -1);
		} else {
			SetDisabled(Btn(0x2c3), false);
			SetDisabled(Btn(0x2c0), m_pList->m_items.empty());
		}
	}
	void OnOk()   // 0x43e9c0 (command 0x2c3)
	{
		std::string name = m_pEdit->GetText();
		GameState *g = Game();
		if (!g) return;
		g->Commit();
		if (name == "Autosave" || name == LangString(0x17)) {
			PostMessageA(m_hWnd, PB_WM_ENDMODAL, 2, 0);
			return;
		}
		if (g->SaveExists(name) && ShowMessageId(0x3fa, 4, -1) == 7) return;
		g->DeleteSave(name);
		if (!g->CopySave(name, "")) {
			ShowMessageId(0x3fb, 0, -1);
			return;
		}
		PostMessageA(m_hWnd, PB_WM_ENDMODAL, 1, 0);
	}
	void DeleteNamed()   // 0x43eba0 (command 0x2c0)
	{
		std::string name = m_pEdit->GetText();
		if (ShowMessageId(0x3fc, 4, -1) == 7) return;
		GameState *g = Game();
		if (g && g->DeleteSave(name)) {
			int n = (int)m_names.size();
			for (int i = 0; i < n; i++) {
				if (m_names[(size_t)i] && name == *m_names[(size_t)i]) {
					m_pList->RemoveItem((unsigned)i);
					m_names[(size_t)i].reset();
					std::string *t = nullptr;
					if (!m_pList->m_items.empty()) {
						bool found = false;
						int j = i;
						do { j--; if ((t = ItemName(m_pList, j))) { found = true; break; } } while (j >= 0);
						if (!found) {
							unsigned last = std::prev(m_pList->m_items.end())->first;
							j = i;
							do { j++; if ((t = ItemName(m_pList, j))) { found = true; break; } } while ((unsigned)j < last);
						}
						m_pEdit->SetText(found ? *t : std::string());
					} else {
						m_pEdit->SetText("");
					}
					OnNameChanged();
					PostMessageA(m_hWnd, PB_WM_EDIT_CHANGED, 0, 2);
					break;
				}
			}
		} else {
			ShowMessageId(0x3f8, 0, -1);
		}
		if (CButton *b = Btn(0x2c0)) {
			if (m_pList->m_items.empty()) b->Disable();
			else { b->f2dd = false; if (b->m_bShown) b->Invalidate(); }
		}
	}
	LRESULT WindowProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, bool x) override   // 0x43eff0
	{
		switch (msg) {
		case WM_CTLCOLOREDIT:
			SetTextColor((HDC)wp, 0x64b0f8);
			SetBkColor((HDC)wp, 0x8081e);
			return (LRESULT)TheApp().editBrush;
		case PB_WM_LIST_SELECT: {
			std::string *n = m_pList ? ItemName(m_pList, m_pList->m_nSel) : nullptr;
			if (n) {
				m_pEdit->SetText(*n);
				m_pEdit->SetSel(0, -1);
			}
			OnNameChanged();
			break;
		}
		case PB_WM_LIST_DELETE:
			if (CButton *b = Btn(0x2c0)) if (!b->f2dd) DeleteNamed();
			break;
		case PB_WM_EDIT_CHANGED: {   // the typed name auto-completed from the saves (lParam 1: exact)
			std::string name = m_pEdit->GetText();
			int d = (int)name.size();
			name = TrimLeft(name);
			d -= (int)name.size();
			std::string up = Upper(name);
			ListSelect(m_pList, -1);
			bool done = false;
			for (unsigned i = 0; i < m_names.size() && !done; i++) {
				if (!m_names[i]) continue;
				std::string c = Upper(*m_names[i]);
				if (lp != 1) {
					if (c.find(up) == 0) {
						ListSelect(m_pList, (int)i);
						int start = 0, end = 0;
						m_pEdit->GetSel(start, end);
						std::string t;
						if (start == 0 && end == (int)name.size()) t = name;
						else {
							t = name.substr(0, (size_t)std::max(0, start));
							int rest = (int)m_names[i]->size() - end;
							if (rest > 0) t += m_names[i]->substr(m_names[i]->size() - (size_t)rest);
						}
						m_pEdit->SetText(t);
						m_pEdit->SetSel((int)t.size(), (int)t.size());
						m_pEdit->SetSel(start, (int)t.size());
						done = true;
					}
				} else if (c == up) {
					ListSelect(m_pList, (int)i);
					done = true;
				}
			}
			if (!done && d != 0) {
				int s = 0, e = 0;
				m_pEdit->SetText(name);
				m_pEdit->GetSel(s, e);
				m_pEdit->SetSel(s - d, e - d);
			}
			OnNameChanged();
			break;
		}
		}
		return CScrDialog::WindowProc(hwnd, msg, wp, lp, x);
	}
	CListBox *m_pList = nullptr;
	CEditBox *m_pEdit = nullptr;
	HFONT m_nameFont = nullptr;                                // PORT (UIX1)
	std::vector<std::unique_ptr<std::string>> m_names;
};

namespace {
CLoadDlg *g_load = nullptr;   // g_005ba670
CSaveDlg *g_save = nullptr;   // g_005ba4d0
}

void ShowSaveDialog()   // the 0x9c44 case of ShowDropMenu
{
	std::unique_ptr<CSaveDlg> d(new CSaveDlg(0x66));
	g_save = d.get();
	try {
		OpenDialog(d.get());
		RunModal(d.get());
	} catch (const std::exception &e) {
		FW().log.push_back(std::string("save dialog: ") + e.what());
	}
	if (d->m_hWnd) DropDialogWindow(d.get());   // PORT: WM_QUIT ended the loop (TU 6 / TU 17 delete the box: no CloseDialog)
	g_save = nullptr;
}

int RunLoadDialog()   // CMainScreen::Cmd106_Load's dialog part: the result (1 loaded, 2 / 0 not)
{
	std::unique_ptr<CLoadDlg> d(new CLoadDlg(0x65));
	g_load = d.get();
	int code = 0;
	try {
		OpenDialog(d.get());
		RunModal(d.get());
		code = d->fc;
	} catch (const std::exception &e) {
		FW().log.push_back(std::string("load dialog: ") + e.what());
	}
	if (d->m_hWnd) DropDialogWindow(d.get());   // PORT: WM_QUIT ended the loop (TU 6 / TU 17 delete the box: no CloseDialog)
	g_load = nullptr;
	return code;
}

// ================================================================ COptionsDlg (TU 17, vtable 0x5868a4, screen 0x67)
// The three settings (registry values Sound / Music / Timer = g_005ba65d / g_005ba5b8 / g_005ba674) as the port keeps them:
// the settings file (written at the end of the game, as the original's registry write in AppShutdown).
class COptionsDlg : public CScrDialog {
public:
	explicit COptionsDlg(int id) : CScrDialog(id) {}   // 0x427480
	HWND Create(RECT rc) override   // 0x4274d0
	{
		HWND h = CScrDialog::Create(rc);
		PlayGlobals &g = PG();
		Settings &s = GameSettings();
		if (CButton *w = Btn(0x2d1)) {
			if (!g.sound) w->Disable();   // g_005ba57c: sound available
			w->SetHover(s.GetInt("Sound", 1) != 0);
		}
		if (CButton *w = Btn(0x2d2)) {
			if (!g.music) w->Disable();   // g_005ba4f4: music available
			w->SetHover(s.GetInt("Music", 1) != 0);
		}
		if (CButton *w = Btn(0x2d3)) w->SetHover(g.timerOption);
		for (unsigned id : {0x2cbu, 0x2ccu, 0x2cdu, 0x2bfu, 0x2c1u}) MoveText(Btn(id), 0, 2);
		if (CScreen *scr = FW().Scr(m_screenId)) scr->AddObject(0x2cb);
		if (g_wideScreens) WidePlaces();
		return h;
	}
	void Wider(CScreen &content) override { wideframes::LongerScreen(content, 475, wideframes::kBoxMore); }
	void WidePlaces()   // PORT (UIX1): the three switches 67 apart (a finger's place), under them the three buttons
	{
		constexpr int em = 30;
		for (int k = 0; k < 3; k++) {
			const int y = 96 + 67 * k;
			if (CButton *w = Btn(0x2d1 + (unsigned)k)) wideframes::LargerStrip(*w, 368, y, 1.45);
			if (auto *t = dynamic_cast<CText *>(FW().Obj(0x2c6 + (unsigned)k))) {
				t->SetFont(MakeFontFromStrings(0x1f, 0x20, 0x23, 0x24, -em));
				t->SetRect(RECT{76, y - 24, 320, wideframes::BaseLine(y, em) + 5});   // (the baseline is five above the lower edge)
			}
			if (CButton *b = Btn(0x2cb + (unsigned)k)) wideframes::LargerButton(*b, RECT{124, 275 + 57 * k, 358, 275 + 57 * k + wideframes::kButtonH});
		}
		if (CButton *b = Btn(0x2cb)) {                               // (the disc's license is in there, too)
			b->m_label = "Port Info";
			b->m_status = "Click to read about this port.";
		}
		BoxButtons(0x2bf, 0, 0x2c1);
	}
	void OnOk()   // 0x427820 (command 0x2bf, Apply)
	{
		Settings &s = GameSettings();
		bool snd = Btn(0x2d1) && Btn(0x2d1)->f2da, mus = Btn(0x2d2) && Btn(0x2d2)->f2da, tim = Btn(0x2d3) && Btn(0x2d3)->f2da;
		s.SetInt("Sound", snd ? 1 : 0);
		s.SetInt("Music", mus ? 1 : 0);
		FW().log.push_back(std::string("music ") + (mus ? "on" : "off"));   // fn_0043bfe0
		if (SoundSink *k = GetSoundSink()) k->SetMusicOn(mus);
		s.SetInt("Timer", tim ? 1 : 0);
		PG().timerOption = tim;
		FW().log.push_back("sound volumes 0x" + std::to_string(snd));   // g_005ba5c4->SetVolume x3
		if (SoundSink *k = GetSoundSink()) k->SetEffectsOn(snd);
		PostMessageA(m_hWnd, PB_WM_ENDMODAL, 0, 0);
	}
};

namespace { COptionsDlg *g_options = nullptr; }   // g_005ba4e0

void ShowOptionsDialog()   // CmdOptions 0x414cf0 / the menu's 0x9c47 (the caller pauses the puzzle)
{
	std::unique_ptr<COptionsDlg> d(new COptionsDlg(0x67));
	g_options = d.get();
	try {
		OpenDialog(d.get());
		RunModal(d.get());
	} catch (const std::exception &e) {
		FW().log.push_back(std::string("options dialog: ") + e.what());
	}
	if (d->m_hWnd) DropDialogWindow(d.get());   // PORT: WM_QUIT ended the loop (TU 6 / TU 17 delete the box: no CloseDialog)
	g_options = nullptr;
}

void RegisterSaveLoadCommands()   // AppInit: 0x2c0 CmdDelete 0x415220, 0x2c2 CmdLoadOk 0x415240, 0x2c3 CmdSaveOk 0x415250
{
	ScreenFramework &f = FW();
	f.commands[0x2bf] = [](int) { if (g_options) g_options->OnOk(); };                       // 0x415260
	f.commands[0x2cb] = [](int) { if (g_wideScreens) ShowPortInfo(); else ShowEulaDialog(); };      // 0x415270 (PUN1, UIX1: ui_eula.cpp)
	f.commands[0x2cc] = [](int) { ShowCreditsDialog(); };   // 0x415280 (APP1, ui_about.cpp)
	f.commands[0x2cd] = [](int) { ShowAboutDialog(); };     // 0x415290
	f.commands[0x2c0] = [](int) { if (g_load) g_load->DeleteSelected(); else if (g_save) g_save->DeleteNamed(); };
	f.commands[0x2c2] = [](int) { if (g_load) g_load->OnOk(); };
	f.commands[0x2c3] = [](int) { if (g_save) g_save->OnOk(); };
}

} // namespace pb
