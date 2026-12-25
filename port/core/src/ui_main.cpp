// ui_main.cpp -- pb/ui.h: CMainScreen (TU 11 src_tu/tu011_mainscreen.cpp, screen 100), the screen factory
// CreateScreen 0x413890 (TU 6), the command handlers of the main menu (TU 6) and the application shell's screen part:
// AppInit 0x441df0, MainWndProc 0x444650 (TU 31), the WinMain loop 0x4199f0 / IdleTick 0x441910.
#include "pb/start_picture.h"
#include "pb/ui.h"
#include "pb/font.h"
#include "pb/media.h"
#include "pb/puzzle.h"
#include "pb/os_files.h"
#include "pb/story.h"
#include "pb/wide_frames.h"

#include <algorithm>
#include <cctype>
#include <cstring>

namespace pb {

using namespace pbwin;

std::string CMainScreen::s_name;   // s_005ba698

namespace {

std::string TrimLeft(const std::string &s)   // CStr::TrimLeft (white space of the C locale)
{
	size_t i = 0;
	while (i < s.size() && std::isspace((unsigned char)s[i])) i++;
	return s.substr(i);
}

std::string Upper(std::string s)   // CStr::MakeUpper (_mbsupr in the single-byte code page: ASCII and 1252 letters)
{
	for (char &c : s) {
		unsigned char u = (unsigned char)c;
		if ((u >= 'a' && u <= 'z') || (u >= 0xe0 && u <= 0xfe && u != 0xf7)) c = (char)(u - 0x20);
		else if (u == 0x9a || u == 0x9c || u == 0x9e) c = (char)(u - 0x10);
		else if (u == 0xff) c = (char)0x9f;
	}
	return s;
}

CMainScreen *Main()
{
	return dynamic_cast<CMainScreen *>(FW().Current());
}

CButton *Btn(unsigned id)
{
	CScreenObject *o = FW().Obj(id);
	return o && o->Type() == 1 ? static_cast<CButton *>(o) : nullptr;
}

// ---- the command handlers registered by AppInit (TU 6)
void Cmd101_Play(int) { if (CMainScreen *m = Main()) m->Play(); }                     // 0x414c30 (command 0x65)
void Cmd102_Tutorial(int) { if (CMainScreen *m = Main()) m->Cmd102_Tutorial(); }      // 0x414c70 (0x66)
void CmdGallery(int) { if (CMainScreen *m = Main()) m->Cmd103_Gallery(); }            // 0x414dd0 (0x67)
void Cmd104_PuzzlesOnly(int) { if (CMainScreen *m = Main()) m->Cmd104_PuzzlesOnly(); }   // 0x414cb0 (0x68)
void CmdLoad(int) { if (CMainScreen *m = Main()) m->Cmd106_Load(); }                  // 0x414d90 (0x6a)
void CmdOptions(int)   // 0x414cf0 (0x69): the options dialog (COptionsDlg, screen 0x67), the puzzle paused around it
{
	Host().Pause();
	ShowOptionsDialog();
	Host().Resume();
}
void CmdBack(int)   // 0x413fd0 (0x34)
{
	Music_PlaySound(0x34);
	GoBack(1);
}
void CmdDropMenu(int)   // 0x414290 (0x36): the drop-down menu (ui_menu.cpp, M9)
{
	ShowDropMenu();
}

} // namespace

// ================================================================ CreateScreen 0x413890
std::unique_ptr<CScreen> CreateScreen(int id)
{
	switch (id) {
	case 100: return std::unique_ptr<CScreen>(new CMainScreen);
	case 150: return std::unique_ptr<CScreen>(new CRandomScreen);   // M7
	case 0x44c: return std::unique_ptr<CScreen>(new CRandomPuzzleScreen);   // M8 (1100, mode 1)
	case 0x28: return std::unique_ptr<CScreen>(new CLevelAnimScreen);       // M9 (40, the level movie)
	case 0xfa: return std::unique_ptr<CScreen>(new CMissionScreen);         // M9 (250)
	case 400: return std::unique_ptr<CScreen>(new CMapScreen);              // M9 (the world map)
	case 500: return std::unique_ptr<CScreen>(new CCityScreen);             // M9 (the city)
	case 600: return NewGalleryScreen();                                    // M9 (the gallery)
	case 501: return NewPracticeCityScreen();                               // M9 (the tutorial)
	case 0x44f: return std::unique_ptr<CScreen>(new CPracticeCityPuzzleScreen);   // M11 (1103, mode 5: the tutorial's lessons)
	case 0x44d: return std::unique_ptr<CScreen>(new CPracticePuzzleScreen);       // PORT13 (1101, mode 3: a type's practice)
	// CITY1 begin (docs/PORT_M40.md): App::CreateScreen 0x413890's case 1102
	case 0x44e: return std::unique_ptr<CScreen>(new CWorkShopPuzzleScreen);       // 1102, mode 4: the level's own puzzles
	// CITY1 end
	}
	if (id >= 2000) return std::unique_ptr<CScreen>(new CPuzzleScreen);   // M8: the frames 2000 .. 13000
	// (1102, the workshop frame: CITY1's case above)
	// PORT: the other screen classes (movie 10, level animation 40, random list 150, mission 250, map 400, city 500 /
	// 501, gallery 600, the puzzle frames 1100-1103 and >= 2000) come with M7 / M8; until then the base class
	return std::unique_ptr<CScreen>(new CScreen);
}

// ================================================================ CMainScreen
CMainScreen::CMainScreen()   // 0x41a8f0: the registry value "PlayerName" (0x19 bytes); empty = LANGENU 0x19
{
	std::string v = GameSettings().Get("PlayerName", "");
	if (v.size() > 0x18) v.resize(0x18);   // the 25-byte registry buffer
	if (v.empty()) s_name = LangString(0x19);
	else s_name = v;
	m_bFirst = true;
	Music_LoadSound(100, "startup.wav");
}

CMainScreen::~CMainScreen()   // 0x41ab10
{
	Music_FreeSound(100);
}

bool CMainScreen::Enter(HWND h, Surface *back)   // 0x41ac20
{
	ScreenFramework &f = FW();
	TheApp().DropGame();   // an open player is committed, its Autosave directory unmounted, the state deleted
	if (m_bFirst) Music_PlaySound(100);
	m_bFirst = false;
	Music_SetLocation(100);
	CScreen::Enter(h, back);
	m_busy = true;
	m_pList = dynamic_cast<CListBox *>(f.Obj(0x6c));
	m_pEdit = dynamic_cast<CEditBox *>(f.Obj(0x6b));
	m_pCaption = dynamic_cast<CText *>(f.Obj(0x6d));
	m_noSave = LangString(0x6e);
	m_hasSave = LangString(0x6d);
	for (unsigned id = 0x32; id <= 0x37; id++)
		if (CButton *w = Btn(id)) {
			w->SetColor(0x64b0f8);
			w->SetFrame(true);
			w->SetOffset(POINT{0x2b2, 0x18});
		}
	if (CButton *m = Btn(0x65)) {
		m->txt.y += 2;
		if (m->m_bShown) m->Invalidate();
	}
	for (unsigned id = 0x66; id <= 0x6a; id++)
		if (CButton *b = Btn(id)) b->SetLabelFont(0xc);
	for (unsigned id : {0x36u, 0x12fu, 0x130u, 0x132u, 0x133u})
		if (CButton *b = Btn(id)) b->m_bSound = false;
	if (!m_pList || !m_pEdit || !m_pCaption) return false;   // PORT: the original crashed on a missing object
	m_pEdit->Limit(0xf);
	m_pList->SetItemCallback(TextItemCallback, 0x10, 0x64b0f8);
	if (g_wideScreens) WideEnter();
	m_pList->Clear();
	m_names.clear();
	// FindFirstFileA("*.ply") in the current directory = the user root (PORT: pb::os)
	std::vector<os::DirEntry> found;
	if (os::List("user:", "*.ply", found)) {
		for (auto &e : found) {
			if (e.isDir) continue;
			std::string s = e.name;
			size_t dot = s.rfind('.');
			s = s.substr(0, dot == std::string::npos ? 0 : dot);   // Left(ReverseFind('.')) (-1 = "")
			s = s.empty() ? s : s.substr(1);                      // Right(len - 1): drop the 'r'
			m_names.emplace_back(new std::string(s));
		}
		if (!m_names.empty()) {   // the original's exchange sort (strcmp order)
			for (size_t i = 0; i < m_names.size() - 1; i++)
				for (size_t j = i; j < m_names.size(); j++)
					if (std::strcmp(m_names[j]->c_str(), m_names[i]->c_str()) < 0) std::swap(m_names[i], m_names[j]);
		}
		int n = 0;
		for (auto &p : m_names) m_pList->SetItem((unsigned)n++, p.get(), true);
		m_pList->m_nSel = 0;
		m_pList->ScrollToSelection();
		InvalidateRect(m_hWnd, &m_pList->m_rc, 0);
	}
	m_pEdit->SetText(s_name);
	m_pEdit->SetSel(0, -1);
	AutoCompleteName(false);
	WideFonts();
	m_busy = false;
	InvalidateRect(f.mainWnd, nullptr, 0);
	UpdateWindow(f.mainWnd);
	SetFocusObject(0x6b);
	return true;
}

bool CMainScreen::Leave(int next)   // 0x41b650
{
	CScreen::Leave(next);
	if (m_pList) m_pList->Clear();
	m_pList = nullptr;
	m_names.clear();
	if (m_nameFont) DeleteObject(m_nameFont);                  // (its window is gone)
	m_nameFont = nullptr;
	GameSettings().Set("PlayerName", s_name.substr(0, 0x18));   // strncpy(g_005ba6a0, s_005ba698, 0x18) + registry write
	GameSettings().Save();
	return true;
}

// ---- PORT (UIX1): the wide view's larger places (docs/PORT_SIZES.md)
namespace {
constexpr int kWideRow = 44, kWideRows = 6, kWideMost = wideframes::kNameMost;
constexpr double kCap = wideframes::kCapital;
constexpr RECT kWideList{523, 134, 724, 403};
constexpr int kWideBar = 38, kWideArrow = 46;                 // the scroll bar's width; its arrows, so that a finger has 48
constexpr RECT kWidePlay{529, 417, 719, 470};                 // (its plate; the picture is as high)
} // namespace

void CMainScreen::WideEnter()
{
	// the box in the background: the same frame and marble further down; the wood's lower scroll stays, the upper one lies under the box now
	if (m_surf88.HasPixels() && m_surf88.Width() == 800 && m_surf88.Height() == 600) {
		m_disc = m_surf88;                                       // (shares the pixels; M_SURF88 gets its own below)
		m_pieces.clear();
		auto part = [&](int down, int l, int t, int r, int b, bool flip = false) { wideframes::Piece(m_pieces, m_disc, 0, down, RECT{l, t, r, b}, flip); };
		wideframes::Piece(m_pieces, m_disc, 0, 0, RECT{0, 0, 800, 600});
		for (int k = 0; k < 2; k++) part(-30, k ? 730 : 508, 325, k ? 738 : 517, 357);   // (what looked out of the upper scroll beside the box)
		part(20, 517, 106, 730, 265);                            // the name's field, the rail under it, the list's sides
		part(151, 517, 265, 730, 396);
		part(158, 517, 396, 730, 451);                           // the rail under the list, the field of PLAY down to its middle
		part(144, 517, 451, 730, 468, true);                     // and back, and on again
		part(192, 517, 468, 730, 516);
		Surface s;
		if (wideframes::Compose(s, 800, 600, nullptr, m_pieces)) m_surf88 = s;
		else m_pieces.clear();
	}
	// the list: its marble longer, six rows
	CListBox &l = *m_pList;
	const bool larger = wideframes::LargerList(l, kWideList.bottom - kWideList.top, kWideBar, kWideArrow);
	l.m_wideRow = kWideRow;
	l.SetItemCallback(wideframes::NameItem, kWideMost, 0x64b0f8);
	l.m_rowHeight = kWideRow;
	l.m_rc = kWideList;
	l.m_rcInner = RECT{531, kWideList.top + 2, kWideList.right - (larger ? kWideBar : 0x17) - 3, kWideList.top + 2 + kWideRow * kWideRows};
	// the name: the whole field, its letters where the rows' are
	m_pEdit->m_rc = RECT{l.m_rcInner.left - 1, 84, 722, 128};
	MoveWindow(m_pEdit->m_hEdit, m_pEdit->m_rc.left, m_pEdit->m_rc.top, m_pEdit->m_rc.right - m_pEdit->m_rc.left, m_pEdit->m_rc.bottom - m_pEdit->m_rc.top, 0);
	// PLAY and the line under it
	if (CButton *b = Btn(0x65)) {
		if (wideframes::PlateFaces(*b, kWidePlay.right - kWidePlay.left, kWidePlay.bottom - kWidePlay.top, 2.12)) {
			b->SetRect(kWidePlay);
			b->SetLabelFont(kWideMost);
			b->txt = POINT{(kWidePlay.right - kWidePlay.left) / 2, (int)((kWidePlay.bottom - kWidePlay.top) / 2.0 + kWideMost * kCap / 2 + .5)};
			b->m_pressOff = POINT{2, 2};
			b->bmp = Surface();
		}
	}
	m_pCaption->SetFont(MakeFontFromStrings(0x1f, 0x20, 0x23, 0x24, -22));
	m_pCaption->m_rc = RECT{530, 474, 718, 503};               // (the baseline is five above the lower edge)
	// the five on the wood: the housing draws them (pb/housing.h) and presses these, which stand under its covers on plain wood
	for (unsigned id = 0x66; id <= 0x6a; id++)
		if (CButton *b = Btn(id)) {
			const int x = 518 + 42 * (int)(id - 0x66);
			b->SetRect(RECT{x, 551, x + 40, 579});
			b->m_label.clear();
		}
	WideFonts();
}

void CMainScreen::WideFonts()
{
	if (!g_wideScreens || !m_pList || !m_pEdit || !m_pList->m_disc.HasPixels()) return;
	wideframes::NameLetters(*m_pList, m_names, m_pEdit, m_nameFont, 1);
}

// RefreshSlots 0x41b710 (partial row, class-size tier: match/cs_rows.txt)
void CMainScreen::RefreshSlots()
{
	WideFonts();
	const unsigned ids[5] = {0x65, 0x66, 0x67, 0x68, 0x6a};
	std::string name = TrimLeft(m_pEdit->GetText());
	if (name.empty()) {
		for (unsigned id : ids) {
			if (CButton *b = Btn(id)) b->Disable();
			m_bNameOk = false;
		}
		m_pList->m_nSel = -1;
		m_pList->ScrollToSelection();
		InvalidateRect(m_hWnd, &m_pList->m_rc, 0);
		m_pCaption->SetText("");
	} else {
		for (unsigned id : ids) {
			if (CButton *b = Btn(id)) b->Enable();
			m_bNameOk = true;
		}
	}
	if (!name.empty()) {
		// the player archive "r<name>.ply" opened as a WAD (CWadTab::Open, no cache, q 0): an archive that opens gives
		// the caption "Resume game"; any directory in its root other than Autosave (a named save; the "*.save" pattern
		// is not applied by the WAD search) enables LOAD
		WadArchive arc;
		WadDirectory *a = arc.Open(GameState::PlyName(name), 0, false);
		bool other = false;
		if (a) {
			std::unique_ptr<FindFile> e = a->FindFirst("*.save");
			if (e) {
				do {
					if (e->IsDirectory() && e->Name() != "Autosave") other = true;
				} while (a->FindNext(*e));
			}
		}
		m_pCaption->SetText(a ? m_hasSave : m_noSave);
		if (CButton *b = Btn(0x6a)) {
			if (!other) b->Disable();
			else b->Enable();
		}
	}
}

void CMainScreen::AutoCompleteName(bool exact)   // 0x41cd70
{
	std::string text = m_pEdit->GetText();
	int off = (int)text.size();
	text = TrimLeft(text);
	off -= (int)text.size();
	auto select = [&](int k) {
		m_pList->m_nSel = k;
		m_pList->ScrollToSelection();
		InvalidateRect(m_hWnd, &m_pList->m_rc, 0);
	};
	select(-1);
	std::string upper = Upper(text);
	if (!text.empty()) {
		for (size_t i = 0; i < m_names.size(); i++) {
			if (!m_names[i]) continue;
			std::string cand = Upper(*m_names[i]);
			if (!exact) {
				if (cand.find(upper) == 0) {
					select((int)i);
					int s = 0, e = 0;
					m_pEdit->GetSel(s, e);
					std::string res;
					if (s == 0 && e == (int)text.size()) {
						res = text;
					} else {
						res = text.substr(0, (size_t)std::max(0, s));
						int rest = (int)m_names[i]->size() - e;
						if (rest > 0) res += m_names[i]->substr(m_names[i]->size() - (size_t)rest);
					}
					m_pEdit->SetText(res);
					// SetSelEnd(len) then SetSelStart(s): EM_SETSEL(len, len), then EM_SETSEL(s, len)
					m_pEdit->SetSel((int)res.size(), (int)res.size());
					m_pEdit->SetSel(s, (int)res.size());
					RefreshSlots();
					return;
				}
			} else if (cand == upper) {
				select((int)i);
				RefreshSlots();
				return;
			}
		}
	}
	if (off != 0) {
		int s = 0, e = 0;
		m_pEdit->SetText(text);
		m_pEdit->GetSel(s, e);
		m_pEdit->SetSel(s - off, e - off);
	}
	RefreshSlots();
}

// OpenSelectedPlayer 0x41c520: the name box's text (not trimmed) is the player; GameState::OpenPlayer opens or creates
// r<name>.ply (restoring from r<name>.bly when it is damaged). On failure: message 0x42e, the name box emptied.
bool CMainScreen::OpenSelectedPlayer()
{
	App &a = TheApp();
	std::string name = m_pEdit->GetText();
	s_name = name;
	requests.push_back("open player " + name);
	a.game.reset();
	a.game.reset(new GameState);
	a.game->onMessage = [](uint32_t id) { ShowMessageId(id, 0, -1); };
	bool ok = a.game->OpenPlayer(name) && a.game->m_gameFile.IsOpen();
	if (!ok) {
		a.game.reset();
		ShowMessageId(0x42e, 0, -1);
		SetWindowTextA(m_pEdit->m_hEdit, "");
		SetFocusObject(0x6b);
		return false;
	}
	return true;
}

static void MountAutosave()   // g_005ba564->AddDir(&g_005ba56c->m_autosaveDir, 1)
{
	App &a = TheApp();
	if (a.root && a.game) a.root->AddDir(&a.game->m_autosaveDir, 1);
}

void CMainScreen::Play()   // 0x41bc90
{
	requests.push_back("play");
	pbwin::Sleep(500);
	if (!OpenSelectedPlayer()) return;
	GameState &g = *TheApp().game;
	MountAutosave();
	InsertBelowTop(m_nId);
	if (g.m_nLevel == 8) {   // the game is finished: the end animation (screen 40)
		GotoScreen(0x28, true, 0);
		return;
	}
	// m_anMissionBox[level] (+0xeb8 + 4 * level) = m_ebc[level - 1]: the level's briefing was seen
	auto briefed = [&]() { return g.m_nLevel >= 1 && g.m_nLevel <= 7 && g.m_ebc[g.m_nLevel - 1] != 0; };
	switch (g.m_eec) {
	case 0:
	case 400:
		InsertBelowTop(400);
		if (!briefed()) {
			requests.push_back("level movie level1.avi");   // FirstDiskDirName("level1.avi") + "\level1.avi" (M11)
			GotoScreen(0x28, true, 1);
		} else {
			GoBack(1);
		}
		break;
	case 0x1e:
		InsertBelowTop(0x1e);
		GoBack(1);
		break;
	case 500:
		InsertBelowTop(400);
		InsertBelowTop(500);
		Music_SetLocation(g.m_ed8 + 500);
		GoBack(1);
		break;
	case 0x44e: case 2000: case 3000: case 4000: case 5000: case 6000: case 7000: case 8000: case 9000:
	case 10000: case 11000: case 12000: case 13000: {
		// the puzzle to resume (m_ef0) is looked up in the level tables (puzzle.dat) and handed to the city screen; the screen stack is
		// built as the original builds it. PORT23 (docs/PORT_M23.md, read at 0x41bc90's resume branch, src_tu/tu011_mainscreen.cpp): the
		// request's key g_005baea0 = m_ef0, its path g_005baed4 = level \ [group \] puzzle (the group's name only when not empty; the
		// tables' operator[] inserts an empty record for a missing key, kept), its type g_005baec0 = the puzzle record's type, and the
		// city screen's last puzzle (+0x7e8) = the id. Before PORT23 the port set none of them: the puzzle screen then started key 0 /
		// path "" and showed the "cannot start" box (found by evt_sl_load: the exe resumes the Slices puzzle with its saved state).
		requests.push_back("resume puzzle " + std::to_string(g.m_ef0));
		int id = (int)g.m_ef0;
		LevelTables &t = Levels();
		uint32_t lk = (uint32_t)(id / 10000 * 10000), gk = (uint32_t)(id / 100 * 100);
		std::string s = t.levels[lk].b + "\\";
		if (!t.groups[gk].b.empty()) s += t.groups[gk].b + "\\";
		s += t.puzzles[(uint32_t)id].b;
		RandomGlobals &rg = RandomG();
		rg.reqKey = id;
		if (CCityScreen *c = dynamic_cast<CCityScreen *>(FW().Scr(500))) c->m_lastPuzzleId = id;
		rg.reqPath = s;
		rg.reqGroup = t.puzzles[(uint32_t)id].c;
		InsertBelowTop(400);
		InsertBelowTop(500);
		Music_SetLocation(g.m_ed8 + 500);
		InsertBelowTop((int)g.m_eec);
		GoBack(1);
		break;
	}
	default:
		break;   // the original does nothing for any other screen id (the main menu stays)
	}
}

void CMainScreen::Cmd103_Gallery()   // 0x41c3b0
{
	requests.push_back("gallery");
	if (OpenSelectedPlayer()) {
		MountAutosave();
		GotoScreen(0x258, true, 0);
	}
}

void CMainScreen::Cmd106_Load()   // 0x41c3e0: the Load dialog (CLoadDlg, screen 0x65); a loaded save is played (Play)
{
	requests.push_back("load");
	if (OpenSelectedPlayer()) {
		int code = RunLoadDialog();
		requests.push_back("load dialog " + std::to_string(code));
		if (code == 1) {
			Play();
			return;
		}
		TheApp().game.reset();
		RefreshSlots();
	}
}

void CMainScreen::Cmd102_Tutorial()   // 0x41c4d0
{
	requests.push_back("tutorial");
	if (OpenSelectedPlayer()) {
		MountAutosave();
		GotoScreen(0x1f5, true, 0);
	}
}

void CMainScreen::Cmd104_PuzzlesOnly()   // 0x41c500 (no Autosave mount: Puzzles Only keeps no puzzle records)
{
	requests.push_back("puzzles only");
	if (OpenSelectedPlayer()) GotoScreen(0x96, true, 0);
}

// the 0x806a case of HandleMsg 0x41c700: Delete on the list asks 0x3f5 (Yes / No); Yes deletes r<name>.bly and
// r<name>.ply, removes the row and puts the nearest remaining name (above, else below) into the name box
void CMainScreen::DeletePlayer()
{
	auto get = [&](unsigned k) -> std::string * {
		auto it = m_pList->m_items.find(k);
		return it == m_pList->m_items.end() ? nullptr : (std::string *)it->second.data;
	};
	int sel = m_pList->m_nSel;
	if (sel < 0 || !get((unsigned)sel) || ShowMessageId(0x3f5, 4, -1) != 6) return;
	std::string nm = *get((unsigned)sel);
	if (!os::DeleteFile(GameState::BlyName(nm))) FW().log.push_back("delete file " + GameState::BlyName(nm) + " :error");
	if (!os::DeleteFile(GameState::PlyName(nm))) FW().log.push_back("delete file " + GameState::PlyName(nm) + " :error");
	m_pList->RemoveItem((unsigned)sel);
	// quirk kept: the name pointers are compared with the row AFTER it was removed (none matches): the deleted name
	// stays in m_names until the screen is left (the auto-completion still finds it)
	std::string *p = nullptr;
	if (!m_pList->m_items.empty()) {
		unsigned j = (unsigned)sel;
		do {
			j--;
			p = get(j);
			if (p) break;
		} while ((int)j >= 0);
		if (!p) {
			unsigned last = std::prev(m_pList->m_items.end())->first;
			j = (unsigned)sel;
			do {
				j++;
				p = get(j);
				if (p) break;
			} while (j < last);
		}
	}
	SetWindowTextA(m_pEdit->m_hEdit, p ? p->c_str() : "");
	RefreshSlots();
	PostMessageA(m_hWnd, PB_WM_EDIT_CHANGED, 0, 2);
}

LRESULT CMainScreen::HandleMsg(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, bool def)   // 0x41c700 (equivalent row)
{
	switch (msg) {
	case WM_KEYDOWN:
		switch (wp) {
		case VK_RETURN:
			if (((m_nFocus == 0x6c || m_nFocus == -1) && m_bNameOk) || (m_nFocus == 0x6b && m_bNameOk)) {
				Play();
				return 0;
			}
			return CScreen::HandleMsg(hwnd, msg, wp, lp, def);
		case VK_ESCAPE:
			PostMessageA(FW().mainWnd, WM_SYSCOMMAND, SC_CLOSE, 0);
			return 0;
		case VK_DELETE:
			if (m_nFocus != 0x6b) return m_pList->HandleMsg(hwnd, WM_KEYDOWN, VK_DELETE, lp, false);
			break;
		}
		break;
	case WM_CHAR:
		if (!IsDBCSLeadByte((BYTE)wp)) {
			char ch = (char)wp;
			WORD type = 0;
			GetStringTypeExA(0x800, CT_CTYPE1, &ch, 1, &type);
			if ((type & 0x104) == 0) return 0;   // C1_ALPHA | C1_DIGIT
		}
		if (m_nFocus != 0x6b) {
			SetFocusObject(0x6b);
			PostMessageA(m_pEdit->m_hEdit, WM_CHAR, wp, lp);
		}
		return 0;
	case PB_WM_LIST_SELECT: {
		auto it = m_pList->m_items.find((unsigned)m_pList->m_nSel);
		if (it != m_pList->m_items.end() && it->second.data) {   // PORT: the original dereferenced a missing item
			m_pEdit->SetText(*(std::string *)it->second.data);
			m_pEdit->SetSel(0, -1);
		}
		RefreshSlots();
		break;
	}
	case PB_WM_LIST_DELETE: {
		requests.push_back("delete player");
		DeletePlayer();
		break;
	}
	case PB_WM_EDIT_CHANGED:
		AutoCompleteName(lp == 1);
		break;
	case PB_WM_LIST_ACTIVATE:
		Play();
		return 0;
	}
	return CScreen::HandleMsg(hwnd, msg, wp, lp, def);
}

// ================================================================ the application shell
App &TheApp()
{
	static App a;
	return a;
}

static void LoadSharedSounds(bool load);   // SND1
bool App::Init(const StringTables *strings, MultiDirectory *root)   // AppInit 0x441df0 (the screen part)
{
	ScreenFramework &f = FW();
	f.strings = strings;
	this->root = root;
	GameState::s_mounts = root;
	active = true;
	TheBestTimes().Load();   // LoadBestTimes 0x415530
	WNDCLASSA wc;   // CreateMainWindow 0x4440e0: CS_DBLCLKS | CS_OWNDC, arrow cursor
	wc.style = CS_DBLCLKS | CS_OWNDC;
	wc.lpfnWndProc = &App::MainWndProc;
	wc.hCursor = LoadCursorA(nullptr, MAKEINTRESOURCEA(0x6d));
	wc.lpszClassName = "PandoraWindowClass";
	RegisterClassA(&wc);
	std::string title = LangString(0x38);
	mainWnd = CreateWindowExA(0, "PandoraWindowClass", title.c_str(), 0x82c80000u, 0, 0, 800, 600, nullptr, nullptr,
		nullptr, nullptr);
	if (!mainWnd) return false;
	ShowWindow(mainWnd, SW_SHOW);
	editBrush = CreateSolidBrush(0x8081e);   // g_005ba588
	// the registry values of AppInit (Sound, Music, Timer: 1 byte, default 1) from the settings file
	GameSettings().Load();
	// PORT (owner's choice, a setting): the text look. "98" = Windows 98 as the retail pictures show it (no font smoothing,
	// Windows 98's colour conversion and centring); "10" = Windows 10's GDI as measured in M3 (grey smoothing at 8 px and
	// below and 18 px and above). Default "98" until the owner decides.
	if (GameSettings().Get("TextLook", "98") == "10") {
		font::SetSmoothing(font::Smoothing::Grey);
		SetWin98TextRules(false);
	} else {
		font::SetSmoothing(font::Smoothing::None);
		SetWin98TextRules(true);
	}
	StartPicture start;   // InitDisplay 0x412640
	if (g_showStartPicture) start.Show(mainWnd);
	back.Create(800, 600, 16);   // g_005ba668
	Music_LoadSound(0x36, "dropmenu.wav");
	Music_LoadSound(0x34, "back.wav");
	Music_LoadSound(0x3c, "exit.wav");
	f.commands[0x36] = CmdDropMenu;
	f.commands[0x34] = CmdBack;
	f.commands[0x65] = Cmd101_Play;
	f.commands[0x66] = Cmd102_Tutorial;
	f.commands[0x68] = Cmd104_PuzzlesOnly;
	f.commands[0x6a] = CmdLoad;
	f.commands[0x67] = CmdGallery;
	f.commands[0x69] = CmdOptions;
	f.commands[0x96] = CmdSelectType;     // 0x414ef0
	f.commands[0xa9] = CmdPlaySelected;   // 0x414f40
	RegisterPuzzleCommands();             // M8: 0x12f pause, 0x130 restart, 0x131 help, 0x132 free puzzle, 0x133 hint, 0x135 continue
	RegisterStoryCommands();              // M9: 0x190 (the map's city buttons) ...
	RegisterSaveLoadCommands();           // M9: the Save / Load / Options dialogs
	RegisterGalleryCommands();            // M9: 0x25d, 0x28a
	PG().timerOption = GameSettings().GetInt("Timer", 1) != 0;   // g_005ba674 (the registry value Timer)
	PG().audio = true;                    // g_005ba4c8: PORT, the silent facade counts as a device (the puzzles register their sounds)
	// ScanPuzzleTree 0x431700 (called by AppInit at 0x442ceb) -> LoadPuzzleInfo 0x430280. PORT: the scan of a missing
	// puzzle.dat (ScanLevelDir ...) comes with M8
	if (!Levels().Load()) f.log.push_back("puzzle.dat not read");
	start.Tick();
	if (!ScreenFrameworkInit(mainWnd, root, back, strings, &CreateScreen)) return false;
	start.Tick();
	if (!LoadScreenDefinitions("screen.dat")) return false;
	for (auto &kv : f.screens) {
		if (kv.second) kv.second->LoadObjectResources();
		start.Tick();
	}
	LoadSharedSounds(true);
	start.End();   // 0x43fce0
	// FlushInput 0x413f50
	MSG m;
	while (PeekMessageA(&m, nullptr, WM_MOUSEFIRST, 0x209, PM_REMOVE)) {}
	while (PeekMessageA(&m, nullptr, WM_KEYFIRST, 0x108, PM_REMOVE)) {}
	GotoScreen(100, true, 0);
	f.log.push_back("Version:1.00.02.0100");
	return true;
}

void App::DropGame()
{
	if (!game) return;
	game->Commit();
	if (root) root->RemoveDir(1);
	game.reset();
}

// SND1: the 21 shared effects of AppInit 0x441df0. PORT: they go to the sound module directly, after the "screens" folder is open: the record of
// the calls (SoundLog, which the tests of the milestones compare) keeps the three it always had
static void LoadSharedSounds(bool load)
{
	static const struct { int id; const char *name; } kShared[] = {{0x36, "dropmenu.wav"}, {0x34, "back.wav"}, {0x12f, "pause.wav"}, {0x130, "restart.wav"},
		{0x132, "useWC.wav"}, {0x133, "useHint.wav"}, {0x82, "success.wav"}, {0x3c, "exit.wav"}, {0xc8, "door.wav"}, {0xc9, "incpzl1.wav"},
		{0xca, "incwc1.wav"}, {0xcb, "inchint1.wav"}, {0xcc, "incstory.wav"}, {0xcd, "incpzl2.wav"}, {0xce, "incwc2.wav"}, {0xcf, "inchint2.wav"},
		{0xd0, "doorbox.wav"}, {0xd1, "doorcity.wav"}, {0xd3, "chwindl.wav"}, {0xd4, "piecemat.wav"}, {0xd5, "scramble.wav"}};
	SoundSink *k = GetSoundSink();
	if (!k) return;
	auto *screens = dynamic_cast<MultiDirectory *>(FW().ScreensDir());
	for (auto &s : kShared) {
		if (!load) {
			k->Free(s.id);
			continue;
		}
		std::string folder = screens ? screens->FirstDiskDirName(s.name) : std::string();
		if (!folder.empty()) k->Load(s.id, folder + "\\" + s.name);
	}
}

bool App::OnBackground()
{
	if (!game) return true;
	return game->Commit();
}

void App::RecordRunningPuzzle(double notCounted)   // the quit path of WM_SYSCOMMAND (modes 2, 4: a city's or the workshop's puzzle)
{
	PlayGlobals &pg = PG();
	if (pg.puzzle && game && pg.mode != 5 && pg.mode != 3 && pg.mode != 1) {
		int key = RandomG().reqKey;
		game->m_mapD98[(uint32_t)key] = (double)pg.watch.Running() * 0.001 - notCounted;
		game->m_bDirty = 1;
		SavePuzzleRecord(*game, key);
	}
}

void App::SaveForTermination()   // APP1 (ui.h)
{
	if (!mainWnd) return;   // before Init or after Shutdown: everything is written
	auto *ps = dynamic_cast<CPuzzleScreen *>(FW().Current());
	if (!(ps && ps->m_finished)) {   // (a finished puzzle has written its result)
		// a session often ends with the game in the background, paused: Stopwatch::Running() counts an open pause until its end, which
		// never comes here (the original has no such path)
		const Stopwatch &w = PG().watch;
		RecordRunningPuzzle(w.f8 > 0 ? (double)(timeGetTime() - (uint32_t)w.f14) * 0.001 : 0);
	}
	if (game) game->Commit();
	TheBestTimes().Save();
	GameSettings().Save();
}

void App::Shutdown()   // 0x443460 (the screen part, the best times, the player)
{
	TheBestTimes().Save();
	LoadSharedSounds(false);
	// PORT16: WM_CLOSE dispatched from inside a box's DoModal 0x4f4460: the frames below the box keep their blocks (ui.h)
	if (!FW().modal.empty()) KeepShutdownLeftovers(true);
	ScreenFrameworkShutdown();
	if (game) {   // deleted without a Commit (as the original: the quit path committed before)
		if (root) root->RemoveDir(1);
		if (KeepingShutdownLeftovers()) DeferShutdownDelete(std::shared_ptr<void>(std::move(game)));   // PORT16 (ui.h)
		game.reset();
	}
	GameState::s_mounts = nullptr;   // (a kept player block is freed after this, when the table may be gone)
	GameSettings().Save();
	if (editBrush) DeleteObject(editBrush);
	editBrush = nullptr;
	back.Destroy();
	if (mainWnd) DestroyWindow(mainWnd);
	mainWnd = nullptr;
	UnregisterClassA("PandoraWindowClass", nullptr);
}

bool App::PumpOnce(bool *idle)   // one pass of WinMain 0x4199f0 (active): PeekMessage, else Sleep(2) + IdleTick 0x441910
{
	MSG m;
	if (idle) *idle = false;
	if (PeekMessageA(&m, nullptr, 0, 0, PM_REMOVE)) {
		if (m.message == WM_QUIT) return false;
		TranslateMessage(&m);
		DispatchMessageA(&m);
		return true;
	}
	if (idle) *idle = true;
	VideoIdle();
	StatusBarTick(timeGetTime());   // IdleTick 0x441910: the status line, then the puzzle tick and the timer display (M8)
	PuzzleIdleTick();
	return true;
}

void App::RunUntilIdle(int maxMessages)
{
	MSG m;
	for (int i = 0; i < maxMessages && PeekMessageA(&m, nullptr, 0, 0, PM_REMOVE); i++) {
		if (m.message == WM_QUIT) {
			quitPosted = true;
			break;
		}
		TranslateMessage(&m);
		DispatchMessageA(&m);
	}
	StatusBarTick(timeGetTime());
	PuzzleIdleTick();
}

LRESULT App::MainWndProc(HWND h, UINT m, WPARAM wp, LPARAM lp)   // 0x444650 (subset: what the screens need)
{
	ScreenFramework &f = FW();
	App &a = TheApp();
	bool modal = !f.modal.empty() && f.modal.back();
	switch (m) {
	case WM_SETFOCUS:
		if (modal) {
			LRESULT r = DefWindowProcA(h, m, wp, lp);
			SetFocus(f.modal.back()->m_hWnd);
			return r;
		}
		break;
	case WM_CLOSE:
		a.Shutdown();
		PostQuitMessage(0);
		return 0;
	case WM_ACTIVATEAPP:   // APP1: another program comes to the front (wp 0) or this one comes back
		// PORT: the original also hid its dialogs meanwhile and switched the display mode back; the port's dialogs live inside
		// the one window, which stays on the desktop, so they stay
		if ((wp != 0) == a.active) break;
		a.active = wp != 0;
		if (a.active) Host().Resume(); else Host().Pause();   // 0x4249b0 / 0x4248a0: the puzzle is covered and its clock stands
		// PORT (VID1): while a movie runs the game's own sound stays off; the original switched it on again here, and the music came in under
		// the movie three seconds after the focus was back
		if (SoundSink *k = GetSoundSink()) k->Pause(!a.active || VideoPlaying());   // 0x43c210
		if (VideoPlaying()) {
			for (int i = 0; i < 2; i++) ShowCursor(!a.active);   // the pointer is hidden twice while a movie runs
			GetVideoSink()->Pause(!a.active);   // 0x42e440 / 0x42e450
		}
		if (a.active && !f.modal.empty() && f.modal.back()) SetFocus(f.modal.back()->m_hWnd);
		return DefWindowProcA(h, m, wp, lp);
	case PB_WM_SHOW_WINDOW:
		if (!IsIconic(a.mainWnd)) ShowWindow((HWND)wp, SW_SHOW);
		break;
	case WM_PAINT:
		if (a.back.HasPixels()) {
			StatusBarTick(timeGetTime());   // 0x4fc240
			PAINTSTRUCT ps;
			BeginPaint(h, &ps);
			bool blit = false;
			if (f.current != -1) {
				auto it = f.dialogs.find(h);
				if (it != f.dialogs.end()) blit = it->second->PaintDlg(ps);
				else if (CScreen *s = f.Current()) blit = s->Paint(ps);
			}
			if (blit && h == a.mainWnd) {
				HDC src = CreateSurfaceDC(a.back);
				RECT r = ps.rcPaint;
				BitBlt(ps.hdc, r.left, r.top, r.right - r.left, r.bottom - r.top, src, r.left, r.top, kRopSrcCopy);
				DeleteDC(src);
			}
			EndPaint(h, &ps);
			return 0;
		}
		break;
	case WM_KEYDOWN:
		// PORT: with a dialog open the keys and clicks are the dialog's (the original ended the movie then, too)
		if (!modal && VideoPlaying() && (wp == VK_RETURN || wp == VK_ESCAPE || wp == VK_SPACE)) {
			StopVideo();
			return 0;
		}
		switch (wp) {
		case VK_ESCAPE:
			PostMessageA(a.mainWnd, WM_SYSCOMMAND, SC_CLOSE, 0);
			return 0;
		case VK_PAUSE:
		case VK_F3:
			if (f.modal.empty() && PG().puzzle && !PG().helpersLocked) CmdTogglePause(1);   // 0x414e10
			return 0;
		case VK_F1: {
			CButton *b = Btn(0x32);
			if (b && !b->f2dd) PostMessageA(h, PB_WM_QUICKHELP, 0, 0);
			break;
		}
		default:
			if (PG().puzzle) return PG().puzzle->HandleMsg(h, m, wp, lp);   // M8: the keys go to the puzzle
			return Dispatch(h, m, wp, lp, true);
		}
		break;
	case WM_CHAR:
		if (PG().puzzle) return PG().puzzle->HandleMsg(h, m, wp, lp);
		return Dispatch(h, m, wp, lp, true);
	case WM_MOUSEWHEEL:
		if (PG().puzzle) return PG().puzzle->HandleMsg(h, m, wp, lp);
		return Dispatch(h, m, wp, lp, true);
	case PB_WM_VIDEO_EVENT:   // 0x40d: the video graph's event (0x42e460)
		VideoEvent();
		break;
	case PB_WM_CONTINUE:   // 0x800b
		if (auto *ps = dynamic_cast<CPuzzleScreen *>(f.Current())) ps->Continue();
		break;
	case PB_WM_PUZZLE_BUTTON:   // 0x8067 -> puzzle slot 20
		if (PG().puzzle) PG().puzzle->OnButton((int)wp);
		break;
	case PB_WM_PUZZLE_TOGGLE:   // 0x8068 -> puzzle slot 21
		if (PG().puzzle) PG().puzzle->OnToggle((int)wp, lp != 0);
		break;
	case WM_MOUSEACTIVATE:
		if (modal) return MA_NOACTIVATEANDEAT;
		break;
	case WM_SETCURSOR:
		SetCursor(f.arrow);
		return 1;
	case WM_ERASEBKGND:
		return 1;
	case WM_CTLCOLOREDIT:
		SetTextColor((HDC)wp, 0x64b0f8);
		SetBkColor((HDC)wp, 0x8081e);
		return (LRESULT)a.editBrush;
	case WM_SYSCOMMAND:
		if ((wp & 0xfff0) != SC_CLOSE) break;
		{   // a finished puzzle (Continue pending): message 0x40e instead of the quit question (M9; g_005bb13c guards re-entry)
			static bool inFinished = false;
			auto *ps = dynamic_cast<CPuzzleScreen *>(f.Current());
			if (ps && ps->m_finished) {
				if (!inFinished) {
					inFinished = true;
					if (IsIconic(a.mainWnd)) MessageBoxA(a.mainWnd, LangString(0x40e).c_str(), LangString(0x38).c_str(), 0);
					else ShowMessageId(0x40e, 0, -1);
					inFinished = false;
				}
				return 0;
			}
		}
		// a minimized window cannot show the game's own box: the system's (0x444650)
		{
		const bool movie = VideoPlaying();   // it goes on behind the question; the pointer is needed meanwhile
		if (movie) ShowCursor(1);
		const bool quit = IsIconic(a.mainWnd) ? MessageBoxA(a.mainWnd, LangString(1000).c_str(), LangString(0x38).c_str(), MB_OKCANCEL) == IDOK : ConfirmQuit();
		if (movie) ShowCursor(0);
		if (quit) {
			AbandonVideo();
			for (auto &kv : f.dialogs) PostMessageA(kv.first, PB_WM_ENDMODAL, 0, 0);
			a.RecordRunningPuzzle();
			f.log.push_back("music on");   // fn_0043bfe0(1): the property is Mute, so the music goes OFF (SND1; the log keeps its old words)
			if (SoundSink *k = GetSoundSink()) k->SetMusicOn(false);
			Music_PlaySound(0x3c);
			if (a.game) a.game->Commit();
			if (SoundSink *k = GetSoundSink()) k->Finish(0x3c, 2000);   // Sleep(2000); PORT: only while exit.wav plays
			PostMessageA(a.mainWnd, WM_CLOSE, 0, 0);
		}
		}
		return 0;
	case WM_LBUTTONDOWN:
	case WM_RBUTTONDOWN:
	case WM_MBUTTONDOWN:
	case WM_COMMAND:
	case WM_MOUSEMOVE:
	case WM_LBUTTONUP:
	case WM_RBUTTONUP:
	case WM_MBUTTONUP:
		if (h == a.mainWnd && modal) return 0;
		return Dispatch(h, m, wp, lp, true);
	case PB_WM_TOPMOST:
		SetWindowPos((HWND)wp, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOSIZE | SWP_NOMOVE);
		break;
	default:
		return Dispatch(h, m, wp, lp, true);
	}
	return DefWindowProcA(h, m, wp, lp);
}

} // namespace pb
