// ui_random.cpp -- pb/ui.h, milestone M7: the level tables of puzzle.dat (TU 21 LoadPuzzleInfo 0x430280, matched) and the
// PUZZLES ONLY screen CRandomScreen (TU 23 src_tu/tu023_randomscreen.cpp, screen 150): Enter 0x43a260, Leave 0x43a850,
// SelectType 0x43a980 (EQUIVALENT row), HandleMsg 0x43b000, PlaySelected 0x43b040, the list item callback 0x43b550 (all
// others matched), the first-visit help of slot 6 (0x405340, matched; src_tu/include/CRandomScreen.h wrongly lists the
// CScreen default there: the exe's vtable 0x5863f8 slot 6 is 0x405340) and the commands 0x96 / 0xa9 (0x414ef0, 0x414f40).
#include "pb/ui.h"
#include "pb/os_files.h"
#include "pb/wide_frames.h"

#include <cstdio>
#include <cstring>

namespace pb {

using namespace pbwin;

namespace {

HWND ScreenWnd(int screenId)
{
	CScreen *s = FW().Scr(screenId);
	return s ? s->Hwnd() : nullptr;
}

uint32_t Le(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

std::string NameString(uint32_t id)   // LoadString of nameenu.dll (g_005ba534)
{
	std::string s;
	if (const StringTables *t = FW().strings) t->Get(StringModule::Name, id, s);
	return s;
}

// CStr::Format with the arguments of SelectType (wvsprintfA: %d / %u / %s / %%)
std::string FormatLevel(const std::string &fmt, int lv, const std::string &t, unsigned p)
{
	std::string out;
	int arg = 0;
	for (size_t i = 0; i < fmt.size(); i++) {
		if (fmt[i] != '%' || i + 1 >= fmt.size()) { out += fmt[i]; continue; }
		char c = fmt[++i];
		if (c == '%') { out += '%'; continue; }
		char b[32];
		if (c == 's') out += arg == 1 ? t : std::string();
		else if (c == 'd' || c == 'i' || c == 'u') {
			std::snprintf(b, sizeof b, c == 'u' ? "%u" : "%d", arg == 0 ? lv : (int)p);
			out += b;
		}
		arg++;
	}
	return out;
}

CRandomScreen *Random()
{
	return dynamic_cast<CRandomScreen *>(FW().Current());
}

} // namespace

// ================================================================ the level tables (TU 21)
LevelTables &Levels()
{
	static LevelTables t;
	return t;
}

bool LevelTables::Parse(const std::vector<uint8_t> &d)   // 0x430280 on bytes
{
	levels.clear();
	groups.clear();
	puzzles.clear();
	loaded = false;
	size_t p = 0;
	auto rd = [&](void *out, size_t n) {   // CBaseFile::Read01: nothing read and false when fewer bytes remain
		if (p + n > d.size()) return false;
		std::memcpy(out, d.data() + p, n);
		p += n;
		return true;
	};
	auto u32 = [&](uint32_t &v) {
		uint8_t b[4];
		if (!rd(b, 4)) return false;
		v = Le(b);
		return true;
	};
	char buf[0x40];
	auto str = [&](std::string &s) {   // 64 bytes, the last byte forced to 0 (buf[0x3f] = 0 before each table)
		if (!rd(buf, 0x40)) return false;
		buf[0x3f] = 0;
		s.assign(buf, strnlen(buf, 0x40));
		return true;
	};
	for (int part = 0; part < 2; part++) {
		std::map<uint32_t, LevelRec> &tab = part == 0 ? levels : groups;
		uint32_t n;
		if (!u32(n)) return false;
		for (uint32_t i = 0; i < n; i++) {
			uint32_t key, cnt;
			if (!u32(key)) return false;
			LevelRec &r = tab[key];
			r.id = key;
			if (!str(r.a) || !str(r.b) || !u32(cnt)) return false;
			for (uint32_t j = 0; j < cnt; j++) {
				uint32_t v;
				if (!u32(v)) return false;
				r.v.push_back((int32_t)v);
			}
		}
	}
	uint32_t n;
	if (!u32(n)) return false;
	for (uint32_t i = 0; i < n; i++) {
		uint32_t key, c, dd;
		uint8_t e[4];
		if (!u32(key)) return false;
		PuzzleRec &r = puzzles[key];
		r.id = key;
		if (!str(r.a) || !str(r.b) || !u32(c) || !u32(dd) || !rd(e, 4)) return false;
		r.c = (int32_t)c;
		r.d = (int32_t)dd;
		r.wildcard = e[0];
		r.hint = e[1];
		r.piece = e[2];
		r.story = e[3];
	}
	loaded = true;
	return true;
}

bool LevelTables::Load()   // 0x430280: <save folder>\puzzle.dat (owner decision 3: the data root until the user root has one)
{
	std::vector<uint8_t> d;
	for (const char *path : {"user:\\puzzle.dat", "data:\\puzzle.dat"}) {
		if (!os::ReadWhole(path, d)) continue;
		loadedFrom = path;
		return Parse(d);
	}
	// (the original then scanned the archive tree and wrote puzzle.dat: ScanPuzzleTree 0x431700, M8)
	return false;
}

// ================================================================ CRandomScreen (TU 23)
RandomGlobals &RandomG()
{
	static RandomGlobals g;
	return g;
}

bool CRandomScreen::Enter(HWND h, Surface *back)   // 0x43a260
{
	ScreenFramework &f = FW();
	RandomGlobals &g = RandomG();
	CScreen::Enter(h, back);
	m_busy = true;
	g.font = MakeFontFromStrings(0x1f, 0x20, 0x23, 0x24, -16);
	m_pTitle1 = dynamic_cast<CText *>(f.Obj(0xa8));
	m_pTitle2 = dynamic_cast<CText *>(f.Obj(0xac));
	RECT rc{4, 0xe3, 0x68, 0xfa};
	if (m_pTitle1) m_pTitle1->SetRect(rc);
	rc = RECT{rc.left + 2, rc.top + 2, rc.right + 2, rc.bottom + 2};
	if (m_pTitle2) m_pTitle2->SetRect(rc);
	Directory *dir = f.ScreensDir();
	g.pictures.Load("617.bmp", dir, 0, 0, 1);
	g.pictures.BuildMask(0xff0000);
	g.pictures.SetBitDepth(16);
	g.missing.Load("615.bmp", dir, 0, 0, 1);
	g.missing.BuildMask(0xff0000);
	g.missing.SetBitDepth(16);
	m_pList = dynamic_cast<CListBox *>(f.Obj(0xa5));
	if (GameState *gs = TheApp().game.get()) {   // SetEEC(0): the resume screen cleared, the state dirty
		gs->m_eec = 0;
		gs->m_bDirty = 1;
	}
	if (!m_pList || !m_pTitle1 || !m_pTitle2) return false;   // PORT: the original crashed on a missing object
	m_pList->SetItemCallback(ListItemCallback, 0x30, 0x64b0f8);
	for (int j = 0; j < 12; j++) {
		CScreenObject *o = f.Obj((unsigned)(j + 0x96));
		CButton *w = o && o->Type() == 1 ? static_cast<CButton *>(o) : nullptr;
		if (!w) continue;
		// SetupInAnim / SetupOutAnim ("%d.bmp" / "%dr.bmp" of j + 0x1fe, 16 frames of 60 pixels, 12 per second): the strips a
		// checked change plays (EVT2; before, the port showed the checked face at once and logged no repaint sequence)
		char s[16];
		std::snprintf(s, sizeof s, "%d.bmp", j + 0x1fe);
		w->SetupInAnim(s, 0x10, 0x3c, 12.0, false);
		std::snprintf(s, sizeof s, "%dr.bmp", j + 0x1fe);
		w->SetupOutAnim(s, 0x10, 0x3c, 12.0, false);
		w->SetColor(0x57a9ee);
		if (j > 4) {
			w->Move(0, 2);
			w->SetText(w->GetCaption());
		}
	}
	if (g_wideScreens) WideEnter();
	SelectType(g.lastType);
	CScreenObject *sel = f.Obj((unsigned)g.lastType);
	if (sel && sel->Type() == 1) static_cast<CButton *>(sel)->SetHover(true);
	m_pList->m_nSel = g.lastSel;
	m_pList->ScrollToSelection();
	InvalidateRect(ScreenWnd(m_pList->m_nScreenId), &m_pList->m_rc, 0);
	CScreenObject *play = f.Obj(0xa9);
	if (play && play->Type() == 1) {   // MoveText(0, 1)
		CButton *b = static_cast<CButton *>(play);
		if (!g_wideScreens) b->txt.y += 1;
		if (b->m_bShown) b->Invalidate();
	}
	m_busy = false;
	return true;
}

// PORT (UIX4, docs/PORT_SIZES.md): the wide view's larger letters, scroll bar and Play; the rows are as high as they were (48)
namespace {
constexpr int kRowEm = 20;
}
void CRandomScreen::WideEnter()
{
	RandomGlobals &g = RandomG();
	if (g.font) DeleteObject(g.font);
	g.font = MakeFontFromStrings(0x1f, 0x20, 0x23, 0x24, -kRowEm);
	CListBox &l = *m_pList;
	const int was = l.m_barW;
	if (wideframes::LargerList(l, l.m_rc.bottom - l.m_rc.top, wideframes::kListBar, wideframes::kListArrow)) l.m_rcInner.right = std::min<int>(l.m_rcInner.right, l.m_rc.right - l.m_barW - (was < l.m_barW ? 4 : 0));
	if (auto *b = dynamic_cast<CButton *>(FW().Obj(0xa9))) {
		const int w = wideframes::ButtonWidth(*b, 200), x = (int)(b->m_rc.left + b->m_rc.right) / 2;
		wideframes::LargerButton(*b, RECT{x - w / 2, 532, x - w / 2 + w, 532 + wideframes::kButtonH});
	}
}

bool CRandomScreen::Leave(int next)   // 0x43a850
{
	RandomGlobals &g = RandomG();
	g.pictures.Destroy();
	g.missing.Destroy();
	if (m_pList) g.lastSel = m_pList->m_nSel;
	m_items.clear();
	CScreen::Leave(next);
	App &app = TheApp();
	if (app.game && app.game->m_bDirty && next == 100) app.DropGame();   // Commit, unmount key 1, delete
	if (g.font) DeleteObject(g.font);
	g.font = nullptr;
	return true;
}

LRESULT CRandomScreen::HandleMsg(HWND h, UINT msg, WPARAM wp, LPARAM lp, bool def)   // 0x43b000
{
	if (msg != PB_WM_LIST_ACTIVATE) return CScreen::HandleMsg(h, msg, wp, lp, def);
	PlaySelected();
	return 0;
}

void CRandomScreen::OnEntered()   // slot 6 = CScreen::FirstVisitHelp 0x405340 (matched)
{
	GameState *g = TheApp().game.get();
	if (!g) return;   // PORT: the original dereferenced the missing state
	auto it = g->m_mapD78.find((uint32_t)m_nId);
	if (it == g->m_mapD78.end() || !it->second) {
		SetCursor(FW().wait);
		PostMessageA(m_hWnd, PB_WM_QUICKHELP, 0, 0);
	}
	g->m_mapD78[(uint32_t)m_nId] = 1;
	g->m_bDirty = 1;
}

void CRandomScreen::SelectType(int id)   // 0x43a980 (equivalent row)
{
	ScreenFramework &f = FW();
	RandomGlobals &g = RandomG();
	std::string s0 = LangString((uint32_t)id);
	wideframes::TypeLabel(m_pTitle1, m_pTitle2, s0, RECT{4, 0xe3, 0x68, 0xfa});
	SetFocusObject(m_pList->m_nId);
	m_pList->Clear();
	g.lastType = id;
	m_items.clear();
	MultiDirectory d2;
	if (!f.root || !d2.Open("Puzzles", f.root)) return;
	m_nGroup = id - 0x96;
	std::string s1 = LangString(0x15);
	LevelTables &t = Levels();
	for (auto &kv : t.puzzles) {
		if (kv.second.c != m_nGroup) continue;
		uint32_t key = kv.first;
		uint32_t lv = key / 10000;
		if (lv == 0) continue;
		uint32_t k = lv * 10000;
		uint32_t gg = (key - k) / 100 * 100;
		if (gg == 0) continue;
		uint32_t p = key % 100;
		ListRec r;
		std::string s2 = NameString(p + (gg / 100 + lv * 50) * 20);
		if (s2.empty()) {
			std::string tt = LangString((key - k) / 100 + 0x1cc);
			r.name = FormatLevel(s1, (int)lv, tt, p);
		} else {
			r.name = s2;
		}
		// the tables' operator[] (a missing level / group record is inserted empty: the same text)
		r.path = t.levels[k].b + "\\";
		r.path += t.groups[k + gg].b + "\\";
		r.path += kv.second.b;
		r.key = key;
		m_items.push_back(std::move(r));
	}
	for (size_t i = 0; i < m_items.size(); i++) m_pList->SetItem((unsigned)i, &m_items[i], false);
	if (!m_pList->m_items.empty()) {
		m_pList->m_nSel = 0;
		m_pList->ScrollToSelection();
		InvalidateRect(ScreenWnd(m_pList->m_nScreenId), &m_pList->m_rc, 0);
	}
	InvalidateRect(TheApp().mainWnd, nullptr, 0);
}

void CRandomScreen::PlaySelected()   // 0x43b040
{
	RandomGlobals &g = RandomG();
	LevelTables &t = Levels();
	GameState *gs = TheApp().game.get();
	g.lastSel = m_pList->m_nSel;
	// PORT: a selection past the items read past the vector in the original
	if (g.lastSel >= 0 && (size_t)g.lastSel < m_items.size() && !m_items[(size_t)g.lastSel].name.empty()) {
		const ListRec &it = m_items[(size_t)g.lastSel];
		uint32_t id = it.key;
		int32_t type = t.puzzles[id].c;
		auto played = gs ? gs->m_mapE28.find((uint32_t)type) : std::map<uint32_t, uint8_t>::iterator();
		bool known = gs && played != gs->m_mapE28.end() && played->second;
		if (!known) {
			uint32_t nxt = (uint32_t)(t.puzzles[id].c + 1);
			if (t.puzzles[nxt].c != -1) {
				if (ShowMessageId(0x3f7, 4, -1) == 6) {
					std::string s = t.levels[0].b + "\\";
					if (!t.groups[0].b.empty()) s += t.groups[0].b + "\\";
					s += t.puzzles[nxt].b;
					g.reqKey = t.puzzles[id].c;
					g.reqPath = s;
					g.reqGroup = t.puzzles[id].c;
					g.reqId = (int)id;
					g.reqFlag = 1;
					requests.push_back("tutorial " + std::to_string(nxt) + " " + s);
					GotoScreen(0x44d, true, 0);
					return;
				}
			}
		}
		g.reqKey = (int)it.key;
		g.reqPath = it.path;
		g.reqGroup = m_nGroup;
		requests.push_back("puzzle " + std::to_string(it.key) + " " + it.path);
		GotoScreen(0x44c, true, 0);
	} else {
		ShowMessageId(0x3fd, 0, -1);
	}
}

// ListItemCallback 0x43b550: the puzzle's picture (or the "not available" picture) and its name in the screen's font
int ListItemCallback(CListBox *c, int mode, CListBox::ItemMap::iterator it, int y, Surface *dib)
{
	RandomGlobals &g = RandomG();
	switch (mode) {
	case 0: {
		ListRec *d = (ListRec *)it->second.data;
		if (!d || !dib) return 0;
		RECT r = c->m_rcInner;
		GameState *gs = TheApp().game.get();
		auto has = gs ? gs->m_mapE08.find(d->key) : std::map<uint32_t, uint8_t>::iterator();
		if (gs && has != gs->m_mapE08.end() && has->second) {
			RECT hl = *c->GetRect();
			hl.top = y;
			hl.bottom = it->second.h + y;
			hl.right -= g_wideScreens ? c->m_barW : 0x17;
			dib->FillRect(&hl, 0x82475);
			unsigned n = d->key;
			dib->BitBlt(r.left, y + 5, 0x2e, 0x28, &g.pictures, (int)(n % 100) * 0x2e - 0x2e, (int)(n % 10000 / 100) * 0x28 - 0x28,
				kRopSrcCopy);
		} else {
			dib->BitBlt(r.left, y + 5, 0x2e, 0x28, &g.missing, 0, 0, kRopSrcCopy);
		}
		if (c->m_nHot == (int)it->first) {
			RECT hl = *c->GetRect();
			hl.top = y;
			hl.right -= g_wideScreens ? c->m_barW : 0x17;
			hl.bottom = it->second.h + y;
			dib->Bevel(&hl, true);
			InflateRect(&hl, -1, -1);
			dib->Bevel(&hl, true);
		}
		HDC dc = CreateSurfaceDC(*dib);
		HGDIOBJ old = SelectObject(dc, (HGDIOBJ)g.font);
		uint32_t col = c->m_color;
		int oldMode = SetBkMode(dc, TRANSPARENT);
		if (c->m_nSel == (int)it->first) {   // each channel x 1.4 (the double at 0x586930), clamped to 0..255
			auto cl = [](double v) { int i = (int)v; return i < 0 ? 0 : i > 255 ? 255 : i; };
			col = Rgb((uint32_t)cl(RedOf(col) * 1.4), (uint32_t)cl(GreenOf(col) * 1.4), (uint32_t)cl(BlueOf(col) * 1.4));
		}
		uint32_t oldCol = SetTextColor(dc, col);
		SetTextAlign(dc, 0);
		if (g_wideScreens) wideframes::RowText(dc, d->name, r.left + 0x38, y + 25, c->m_rc.right - c->m_barW - 6 - (r.left + 0x38), kRowEm);
		else TextOutA(dc, r.left + 0x38, y + 0xf, d->name.data(), (int)d->name.size());
		SetTextColor(dc, oldCol);
		SetBkMode(dc, oldMode);
		SelectObject(dc, old);
		DeleteDC(dc);
		return 0;
	}
	case 1: return 0x30;
	case 3: return 0;
	}
	return 0;
}

// the commands of the screen's buttons (AppInit: SetCommand(0x96, 0x414ef0), SetCommand(0xa9, 0x414f40))
void CmdSelectType(int id)   // 0x414ef0
{
	if (CRandomScreen *r = Random()) r->SelectType(id);
}

void CmdPlaySelected(int)   // 0x414f40
{
	if (CRandomScreen *r = Random()) r->PlaySelected();
}

} // namespace pb
