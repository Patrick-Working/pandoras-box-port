// ui_gallery.cpp -- milestone M9: the gallery (TU 7 src_tu/tu007_gallery.cpp, CGalleryScreen vtable 0x58647c, screen 600): two players'
// (or the best times') first solve times per puzzle of a type. Enter 0x416f90, Leave 0x416e80, RefillList 0x417910 (equivalent
// row), CyclePlayer 0x417b70 (command 0x25d), SelectType 0x417e20 (command 0x28a), ListItemCallback 0x417e40; slot 6 is the
// folded FirstVisitHelp 0x405340.
// EVT2: the type buttons' strips ("%d.bmp" / "%dr.bmp" of 0x1fe + n, SetupInAnim / SetupOutAnim) are loaded and played as the exe.
#include "pb/story.h"
#include "pb/game_state.h"
#include "pb/os_files.h"
#include "pb/puzzle.h"
#include "pb/wide_frames.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace pb {

using namespace pbwin;

std::function<void(uint32_t, const std::string &, int)> g_galleryRowHook;

namespace {
GameState *Game() { return TheApp().game.get(); }
CText *Txt(unsigned id)
{
	CScreenObject *o = FW().Obj(id);
	return o && o->Type() == 3 ? static_cast<CText *>(o) : nullptr;
}
CButton *Btn(unsigned id)
{
	CScreenObject *o = FW().Obj(id);
	return o && o->Type() == 1 ? static_cast<CButton *>(o) : nullptr;
}
bool MapHas(const GameState::ByteMap &m, uint32_t k) { auto it = m.find(k); return it != m.end() && it->second; }
// PORT (owner, 2026-12-24): a caption is "%nTitle: .. %aArtist: .. %tTime: %c %r..", one string for the box after a solved puzzle, which takes it
// apart (0x435220). The original's gallery draws it as it stands, codes and all, across both times. Here: the title alone
std::string TitleOf(const std::string &caption)
{
	size_t a = caption.find("%n");
	if (a == std::string::npos) return caption;
	std::string s = caption.substr(a + 2, caption.find('%', a + 2) - (a + 2));
	if (s.compare(0, 6, "Title:") == 0) s.erase(0, 6);
	size_t b = s.find_first_not_of(" \r\n"), e = s.find_last_not_of(" \r\n");
	return b == std::string::npos ? caption : s.substr(b, e - b + 1);
}
std::string Fit(HDC dc, const std::string &s, int width)   // as much as fits, with three dots
{
	SIZE z{0, 0};
	auto wide = [&](const std::string &t) { GetTextExtentPoint32A(dc, t.c_str(), (int)t.size(), &z); return z.cx > width; };
	if (!wide(s)) return s;
	std::string t = s;
	while (!t.empty() && wide(t + "...")) t.pop_back();
	while (!t.empty() && t.back() == ' ') t.pop_back();
	return t + "...";
}
double FirstSolve(GameState *g, uint32_t k) { auto it = g->m_mapDB8.find(k); return it == g->m_mapDB8.end() ? 0.0 : it->second; }

struct GalleryGlobals {
	std::string rowFormat;        // g_005ba46c (string 0x15)
	Surface pictures, faster, freeMark, hintMark;   // 617.bmp, 610.bmp, 612.bmp, 611.bmp
	HFONT font = nullptr;         // g_005ba468
};
GalleryGlobals &GG() { static GalleryGlobals g; return g; }
} // namespace

class CGalleryScreen : public CScreen {
public:
	void OnEntered() override   // slot 6 0x405340 (FirstVisitHelp)
	{
		GameState *g = Game();
		if (!g) return;
		if (!MapHas(g->m_mapD78, (uint32_t)m_nId)) {
			SetCursor(FW().wait);
			PostMessageA(m_hWnd, PB_WM_QUICKHELP, 0, 0);
		}
		g->m_mapD78[(uint32_t)m_nId] = 1;
		g->m_bDirty = 1;
	}
	bool Enter(HWND h, Surface *back) override   // 0x416f90
	{
		ScreenFramework &f = FW();
		GalleryGlobals &gg = GG();
		s_cur = this;
		m_title = Txt(0x26f);
		m_titleShadow = Txt(0x26e);
		RECT rc{0x11, 0x32, 0xd9, 0x4b};
		if (m_title) m_title->SetRect(rc);
		rc = RECT{rc.left + 2, rc.top + 2, rc.right + 2, rc.bottom + 2};
		if (m_titleShadow) m_titleShadow->SetRect(rc);
		gg.font = MakeFontFromStrings(0x1f, 0x20, 0x23, 0x24, -14);
		gg.rowFormat = LangString(0x15);
		m_gsB = m_gsA = nullptr;
		m_selB = 1;
		CScreen::Enter(h, back);
		Directory *dir = f.ScreensDir();
		for (auto &p : {std::make_pair(&gg.pictures, "617.bmp"), std::make_pair(&gg.faster, "610.bmp"), std::make_pair(&gg.freeMark, "612.bmp"),
			std::make_pair(&gg.hintMark, "611.bmp")}) {
			p.first->Load(p.second, dir, 0, 0, 1);
			p.first->BuildMask(0xff0000);
		}
		m_list = dynamic_cast<CListBox *>(f.Obj(0x259));
		if (!m_list || !m_title || !m_titleShadow) return false;   // PORT: the original crashed on a missing object
		if (g_wideScreens) WideEnter();
		m_list->SetItemCallback(ListItemCallback, 0x32, 0x64b0f8);
		m_list->m_sound = false;
		if (CButton *w = Btn((unsigned)(m_type + 0x28a))) {
			w->SetColor(0x64b0f8);
			w->SetHover(true);
			// EVT2: the strips (0x416f90). ORIGINAL: the shown type's button always gets the strips of 0x1fe (the first type),
			// loaded after its SetHover (so no strip plays at the entry)
			w->SetupInAnim("510.bmp", 0x10, 0x3c, 12.0, false);
			w->SetupOutAnim("510r.bmp", 0x10, 0x3c, 12.0, false);
		}
		for (int n = 0; n < 12; n++) {
			if (n == m_type) continue;
			if (CButton *w = Btn((unsigned)(n + 0x28a))) {
				w->SetColor(0x64b0f8);
				char s[16];
				std::snprintf(s, sizeof s, "%d.bmp", n + 0x1fe);
				w->SetupInAnim(s, 0x10, 0x3c, 12.0, false);
				std::snprintf(s, sizeof s, "%dr.bmp", n + 0x1fe);
				w->SetupOutAnim(s, 0x10, 0x3c, 12.0, false);
				w->Move(0, 5);
				w->SetText(w->GetCaption());
			}
		}
		m_nameA = Txt(0x25f);
		m_nameB = Txt(0x260);
		if (g_wideScreens)                                       // (the names in the two fields: their capitals in the middle)
			for (CText *t : {m_nameA, m_nameB}) if (t) {
				t->SetFont(MakeFontFromStrings(0x1f, 0x20, 0x23, 0x24, -wideframes::kTextEm - 1));
				t->m_rc.bottom = wideframes::BaseLine(kNameMiddle, wideframes::kTextEm + 1) + 5;
				t->m_rc.top = t->m_rc.bottom - 28;
			}
		m_names.clear();
		m_names.push_back(LangString(0x262));
		m_names.push_back(LangString(0x263));
		std::vector<os::DirEntry> found;   // FindFirstFileA("*.ply") in the current directory (the user root)
		if (os::List("user:", "*.ply", found)) {
			for (auto &e : found) {
				if (e.isDir) continue;
				std::string s = e.name;
				size_t dot = s.rfind('.');
				s = s.substr(0, dot == std::string::npos ? 0 : dot);
				s = s.empty() ? s : s.substr(1);
				m_names.push_back(s);
			}
			for (size_t i = 2; i + 1 < m_names.size(); i++)
				for (size_t j = i; j < m_names.size(); j++)
					if (m_names[j] < m_names[i]) std::swap(m_names[i], m_names[j]);
		}
		m_selA = 0;
		GameState *g = Game();
		for (size_t i = 0; i < m_names.size(); i++)
			if (g && m_names[i] == g->m_name) { m_selA = i; m_current = i; break; }
		m_gsA = g;
		if (m_nameA) m_nameA->SetText(m_names[m_selA]);
		if (m_nameB) m_nameB->SetText(m_names[m_selB % m_names.size()]);
		RefillList();
		return true;
	}
	// PORT (UIX4, docs/PORT_SIZES.md): the wide view's larger letters, scroll bar and round button. A name too long for its column goes on in a second line;
	// the times stand further right, where the wood of the larger bar ends
	static constexpr int kNameMiddle = 68, kTimeA = 590, kTimeB = 730;
	void WideEnter()
	{
		GalleryGlobals &gg = GG();
		DeleteObject(gg.font);
		gg.font = MakeFontFromStrings(0x1f, 0x20, 0x23, 0x24, -wideframes::kTextEm);
		CListBox &l = *m_list;
		wideframes::LargerList(l, l.m_rc.bottom - l.m_rc.top, wideframes::kListBar, wideframes::kListArrow);
		if (CButton *b = Btn(0x25e))
			wideframes::LargerStrip(*b, (int)(b->m_rc.left + b->m_rc.right) / 2, (int)(b->m_rc.top + b->m_rc.bottom) / 2, 48. / 37);
	}
	bool Leave(int next) override   // 0x416e80
	{
		CScreen::Leave(next);
		DropOwned();
		GalleryGlobals &gg = GG();
		gg.pictures.Destroy(); gg.faster.Destroy(); gg.freeMark.Destroy(); gg.hintMark.Destroy();
		DeleteObject(gg.font);
		gg.font = nullptr;
		App &a = TheApp();
		if (a.game && a.game->m_bDirty && next == 100) {
			a.game->Commit();
			if (a.root) a.root->RemoveDir(1);
			a.game.reset();
		}
		s_cur = nullptr;
		return true;
	}
	void RefillList()   // 0x417910 (equivalent row)
	{
		std::string s = LangString((uint32_t)(m_type + 0x28a));
		wideframes::TypeLabel(m_title, m_titleShadow, s, RECT{0x11, 0x32, 0xd9, 0x4b});
		m_list->Clear();
		unsigned n = 0;
		for (auto &kv : Levels().puzzles) {
			if (kv.second.c != m_type) continue;
			uint32_t k = kv.first;
			if (k / 10000 == 0) continue;
			if ((k - k / 10000 * 10000) / 100 * 100 == 0) continue;
			if ((m_gsA && MapHas(m_gsA->m_mapE08, k)) || (m_gsB && MapHas(m_gsB->m_mapE08, k)) ||
				((m_selA == 1 || m_selB == 1) && TheBestTimes().Get(k) < 1e17))
				m_list->SetItem(n++, (void *)(uintptr_t)k, true);
		}
	}
	void CyclePlayer(int id)   // 0x417b70 (command 0x25d: the left name, else the right one)
	{
		GameState *g = Game();
		auto open = [&](size_t sel) -> GameState * {
			if (sel <= 1) return nullptr;
			if (sel == m_current) return g;
			GameState *s = new GameState;
			s->OpenPlayer(m_names[sel]);
			return s;
		};
		if (id == 0x25d) {
			if (m_gsA && m_gsA != g) delete m_gsA;
			m_gsA = nullptr;
			m_selA = (m_selA + 1) % m_names.size();
			if (m_nameA) m_nameA->SetText(m_names[m_selA]);
			m_gsA = open(m_selA);
		} else {
			if (m_gsB && m_gsB != g) delete m_gsB;
			m_gsB = nullptr;
			m_selB = (m_selB + 1) % m_names.size();
			if (m_selB == m_current) m_selB = (m_selB + 1) % m_names.size();
			if (m_nameB) m_nameB->SetText(m_names[m_selB]);
			m_gsB = open(m_selB);
		}
		RefillList();
	}
	void SelectType(int id) { m_type = id - 0x28a; RefillList(); }   // 0x417e20
	void DropOwned()
	{
		GameState *g = Game();
		if (m_gsA && m_gsA != g) delete m_gsA;
		if (m_gsB && m_gsB != g) delete m_gsB;
		m_gsA = m_gsB = nullptr;
	}
	static std::string TimeText(double t)   // the h / m / s split and GetTimeFormatA(0, 0xc) of the US locale
	{
		unsigned h = (unsigned)std::floor(t * (1.0 / 3600));
		t = t - h * 3600.0;
		unsigned m = (unsigned)std::floor(t * (1.0 / 60));
		unsigned sec = (unsigned)std::floor(t - m * 60.0);
		char b[32];
		std::snprintf(b, sizeof b, "%u:%02u:%02u", h & 0xffff, m & 0xffff, sec & 0xffff);
		return b;
	}
	static int ListItemCallback(CListBox *list, int mode, CListBox::ItemMap::iterator item, int y, Surface *dst)   // 0x417e40
	{
		CGalleryScreen *me = s_cur;
		GalleryGlobals &gg = GG();
		if (mode == 1) return 0x32;
		if (mode != 0 || !dst || !me) return 0;
		StatusBarSetText("");
		RECT rc = list->m_rcInner;
		int key = (int)(uintptr_t)item->second.data;
		dst->BitBlt(rc.left, y + 5, 0x2e, 0x28, &gg.pictures, (key % 100) * 0x2e - 0x2e, (key % 10000 / 100) * 0x28 - 0x28, kRopSrcCopy);
		int lvl = key / 10000, gi = (key - lvl * 10000) / 100;
		std::string grpName = LangString((uint32_t)(gi + 0x1cc)), pzName;
		if (const StringTables *t = FW().strings) t->Get(StringModule::Puz, (uint32_t)(key % 100 + (lvl * 50 + gi) * 20), pzName);
		if (pzName.empty()) {   // CStr::Format(string 0x15 "Level %d - %s %d", level, group name, puzzle): %d / %s in order
			const std::string &f = gg.rowFormat;
			int argi = 0;
			for (size_t i = 0; i < f.size(); i++) {
				if (f[i] == '%' && i + 1 < f.size() && (f[i + 1] == 'd' || f[i + 1] == 's')) {
					if (f[i + 1] == 's') pzName += grpName;
					else pzName += std::to_string(argi == 0 ? lvl : key % 100);
					argi++;
					i++;
				} else {
					pzName += f[i];
				}
			}
		}
		auto side = [&](GameState *gs, size_t sel, std::string &text) -> double {
			double t = 0.0;
			if (gs || sel == 1) {
				t = sel == 1 ? TheBestTimes().Get((uint32_t)key) : FirstSolve(gs, (uint32_t)key);
				if (t != 0.0) {
					text = TimeText(t);
					if (sel == 1) t = TheBestTimes().Get((uint32_t)key);
					else if (MapHas(gs->m_mapE48, (uint32_t)key) || MapHas(gs->m_mapE58, (uint32_t)key)) t = 0.0;
					else t = FirstSolve(gs, (uint32_t)key);
				}
			}
			return t;
		};
		std::string timeA, timeB;
		double tA = side(me->m_gsA, me->m_selA, timeA), tB = side(me->m_gsB, me->m_selB, timeB);
		HDC dc = CreateSurfaceDC(*dst);
		HGDIOBJ old = SelectObject(dc, (HGDIOBJ)gg.font);
		SetTextAlign(dc, 0);
		SetTextColor(dc, 0x64b0f8);
		SetBkMode(dc, TRANSPARENT);
		// PORT: it ends before the marks and the arrow left of the first time
		const int atA = g_wideScreens ? kTimeA : 0x24e, atB = g_wideScreens ? kTimeB : 0x2be;
		const int room = atA - 5 - std::max({gg.faster.Width(), gg.freeMark.Width(), gg.hintMark.Width()}) - 6 - (rc.left + 0x38);
		if (g_wideScreens) {
			const int to = wideframes::RowText(dc, TitleOf(pzName), rc.left + 0x38, y + 25, room, wideframes::kTextEm, 21);
			if (g_galleryRowHook) g_galleryRowHook((uint32_t)key, TitleOf(pzName), to);
		} else {
		pzName = Fit(dc, TitleOf(pzName), room);
		if (g_galleryRowHook) {
			SIZE z{0, 0};
			GetTextExtentPoint32A(dc, pzName.c_str(), (int)pzName.size(), &z);
			g_galleryRowHook((uint32_t)key, pzName, rc.left + 0x38 + z.cx);
		}
		TextOutA(dc, rc.left + 0x38, y + 0xf, pzName.c_str(), (int)pzName.size());
		}
		const int line = y + (g_wideScreens ? 25 - 11 : 0xf);
		SetTextColor(dc, 0x3f9fff);
		TextOutA(dc, atA, line, timeA.c_str(), (int)timeA.size());
		SetTextAlign(dc, TA_RIGHT);
		SetTextColor(dc, 0x3cff);
		TextOutA(dc, atB, line, timeB.c_str(), (int)timeB.size());
		SelectObject(dc, old);
		DeleteDC(dc);
		if (tA != tB && tA != 0.0 && tB != 0.0) {
			int hh = gg.faster.Height(), yy = y + ((item->second.h - hh) >> 1);
			int x = tA > tB ? atB + 5 : atA - 5 - gg.faster.Width();
			dst->BitBlt(x, yy, gg.faster.Width(), hh, &gg.faster, 0, 0, kRopSrcCopy);
		}
		auto marker = [&](GameState *gs, int x0, bool left) {
			if (!gs) return;
			Surface *m = MapHas(gs->m_mapE48, (uint32_t)key) ? &gg.freeMark : MapHas(gs->m_mapE58, (uint32_t)key) ? &gg.hintMark : nullptr;
			if (!m) return;
			int x = left ? x0 - m->Width() : x0, yy = y + ((item->second.h - m->Height()) >> 1);
			dst->BitBlt(x, yy, m->Width(), m->Height(), m, 0, 0, kRopSrcCopy);
		};
		marker(me->m_gsA, atA - 5, true);
		marker(me->m_gsB, atB + 5, false);
		return 0;
	}
	int m_type = 0;
	CText *m_title = nullptr, *m_titleShadow = nullptr, *m_nameA = nullptr, *m_nameB = nullptr;
	CListBox *m_list = nullptr;
	std::vector<std::string> m_names;
	size_t m_selA = 0, m_selB = 1, m_current = (size_t)-1;
	GameState *m_gsA = nullptr, *m_gsB = nullptr;
	static CGalleryScreen *s_cur;   // g_005ba440
};
CGalleryScreen *CGalleryScreen::s_cur = nullptr;

std::unique_ptr<CScreen> NewGalleryScreen() { return std::unique_ptr<CScreen>(new CGalleryScreen); }
CListBox::ItemProc GalleryItemCallback() { return &CGalleryScreen::ListItemCallback; }   // PORT13: the event log tells the lists apart

// ================================================================ CPracticeCityScreen (TU 20, vtable 0x5868dc, screen 501: the tutorial)
class CPracticeCityScreen : public CScreen {
public:
	void OnEntered() override   // slot 6 0x405340 (FirstVisitHelp)
	{
		GameState *g = Game();
		if (!g) return;
		if (!MapHas(g->m_mapD78, (uint32_t)m_nId)) {
			SetCursor(FW().wait);
			PostMessageA(m_hWnd, PB_WM_QUICKHELP, 0, 0);
		}
		g->m_mapD78[(uint32_t)m_nId] = 1;
		g->m_bDirty = 1;
	}
	bool Enter(HWND h, Surface *back) override   // 0x42eb50
	{
		if (!CScreen::Enter(h, back)) return false;
		GameState *g = Game();
		if (!g) return true;   // PORT: the original dereferenced the missing state
		g->m_eec = 0;          // SetEEC(0)
		g->m_bDirty = 1;
		m_busy = true;
		Directory *dir = FW().ScreensDir();
		m_title.Load("1600.bmp", dir, 0, 0, 1);
		m_title.SetBitDepth(16);
		m_side.Load("1500.bmp", dir, 0, 0, 1);
		m_side.SetBitDepth(16);
		m_pic.Load("530.bmp", dir, 0, 0, 1);
		m_pic.SetBitDepth(16);
		if (CText *t = Txt(0x1f5)) t->SetText(std::to_string(g->m_ee4));
		if (CText *t = Txt(0x1f6)) t->SetText(std::to_string(g->m_nHints));
		if (CText *t = Txt(0x1f7)) t->SetText(std::to_string(g->m_ee8));
		AddObject(0x20d);
		AddObject(0x20a);
		int size = LangInt(0x25);
		for (unsigned id : {0x20au, 0x20du})
			if (CText *t = Txt(id)) {
				t->SetText(LangString(0x1f1));
				t->SetFont(MakeFontFromStrings(0x1f, 0x20, 0x23, 0x24, -size));
			}
		if (g_wideScreens) WideEnter();
		RefreshButtons();
		m_busy = false;
		InvalidateRect(m_hWnd, nullptr, 0);
		return true;
	}
	bool Paint(const PAINTSTRUCT &ps) override   // 0x42f040
	{
		if (!m_f99 || m_busy) return false;
		RECT rc = ps.rcPaint;
		m_surf90.BitBlt(rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top, &m_surf88, rc.left, rc.top, kRopSrcCopy);
		m_surf90.BitBlt(0x8e, 0x19, m_title.Width(), m_title.Height(), &m_title, 0, 0, kRopSrcCopy);
		m_surf90.BitBlt(10, 0x41, m_side.Width(), m_side.Height(), &m_side, 0, 0, kRopSrcCopy);
		m_surf90.BitBlt(0x292, 0x2b, m_pic.Width(), m_pic.Height(), &m_pic, 0, 0, kRopSrcCopy);
		for (unsigned id : m_vec0c) {
			CScreenObject *o = FW().Obj(id);
			if (o && !o->Draw(ps)) return false;
		}
		return StatusBarDraw();
	}
	void Shown(ShownPictures &o) const override   // PORT (HDG1)
	{
		if (!m_f99) return;
		if (m_pieces.empty()) AddShown(o, m_surf88, 0, 0);
		else wideframes::AddPieces(o, m_pieces, m_surf88, 0, 0, false);
		AddShown(o, m_title, 0x8e, 0x19);
		AddShown(o, m_side, 10, 0x41);
		AddShown(o, m_pic, 0x292, 0x2b);
		for (unsigned id : m_vec0c)
			if (const CScreenObject *p = FW().Obj(id)) p->Shown(o);
	}
	void WideEnter() { wideframes::LargerCounters(*this); }      // PORT (UIX4)
	void RefreshButtons()   // 0x42f210: the twelve lesson buttons (keys 1 .. 12 of the puzzle table)
	{
		LevelTables &t = Levels();
		char names[5][0x1c];
		for (int j = 0; j < 12; j++) {
			uint32_t k = (uint32_t)(j + 1);
			CButton *btn = Btn(k + 0x1f7);
			if (!btn) continue;
			btn->SetColor(0x64b0f8);
			if (t.puzzles.count(k) && t.puzzles[k].c != -1) {
				AddObject(btn->m_nId);
				int c = t.puzzles[k].c;
				std::memset(names, 0, sizeof names);
				std::snprintf(names[0], sizeof names[0], "%du.bmp", c + 0x96);
				std::snprintf(names[1], sizeof names[1], "%dd.bmp", c + 0x96);
				std::snprintf(names[2], sizeof names[2], "%duh.bmp", c + 0x96);
				std::snprintf(names[3], sizeof names[3], "%ddh.bmp", c + 0x96);
				btn->LoadFaces(names);
				btn->Enable();
				btn->m_pos.y += 2;
				if (btn->m_bShown) btn->Invalidate();
				btn->SetText(LangString((uint32_t)(c + 0x96)));
			} else {
				btn->f2dd = true;
				if (btn->m_bShown) { if (!btn->bmp.HasPixels()) btn->CreateDisabled(); btn->Invalidate(); }
				RemoveObject(btn->m_nId);
			}
		}
	}
	void Select(int cmd)   // 0x42f6f0 (command 0x1f8 on this screen): the lesson of the type
	{
		LevelTables &t = Levels();
		uint32_t id = (uint32_t)(cmd - 0x1f7);
		std::string path = t.levels[0].b + "\\";
		if (!t.groups[0].b.empty()) path += t.groups[0].b + "\\";
		path += t.puzzles[id].b;
		RandomG().reqPath = path;
		RandomG().reqGroup = (int)id - 1;
		RandomG().reqKey = (int)id;
		GotoScreen(0x44f, true, 0);
	}
	bool Leave(int next) override   // 0x42f9a0
	{
		m_title.Destroy();
		m_side.Destroy();
		m_pic.Destroy();
		App &a = TheApp();
		if (a.game && a.game->m_bDirty && next == 100) {
			a.game->Commit();
			if (a.root) a.root->RemoveDir(1);
			a.game.reset();
		}
		return CScreen::Leave(next);
	}
	Surface m_title, m_side, m_pic;
};

std::unique_ptr<CScreen> NewPracticeCityScreen() { return std::unique_ptr<CScreen>(new CPracticeCityScreen); }
bool PracticeCitySelect(int id)
{
	auto *p = dynamic_cast<CPracticeCityScreen *>(FW().Current());
	if (p) p->Select(id);
	return p != nullptr;
}

void RegisterGalleryCommands()   // AppInit: 0x25d CmdCyclePlayer 0x4152a0, 0x28a CmdGalleryType 0x4152f0
{
	ScreenFramework &f = FW();
	f.commands[0x25d] = [](int id) { if (auto *g = dynamic_cast<CGalleryScreen *>(FW().Current())) g->CyclePlayer(id); };
	f.commands[0x28a] = [](int id) { if (auto *g = dynamic_cast<CGalleryScreen *>(FW().Current())) g->SelectType(id); };
}

} // namespace pb
