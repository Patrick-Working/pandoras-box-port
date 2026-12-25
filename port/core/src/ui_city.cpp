// ui_city.cpp -- pb/story.h, milestone M9: the city screen (TU 1 src_tu/tu001_cityscreen.cpp, screen 500, vtable 0x586060), its
// loader (TU 2 tu002_loader.cpp, the thread 0x411420: PORT run inline, no thread) and its state machine (CStatemachine
// 0x40dc50 / 0x40dd70 / 0x40de00 / 0x40de10, CItemsMachine::Filter 0x40dfa0).
// PORT deviations: the loader runs on the caller's thread (the original's critical section and semaphore guarded a thread
// that the screen joined at once); the diagnostic bitmap sums Checksum 0x40ba00 ("citysum" log lines) are recorded, not
// computed; the hidden Freebie game (Ctrl+Shift click at 303, 253 in city 25) is recorded, not run. PORT13: the reward fly-outs
// StartRewardFlyout 0x406a40 / 0x406c60 and the reward boxes of MessageBox::ShowMedia 0x4f6ec0 (the "free", "hint", "free10"
// topics of help\message.m20 in a CMediaDialog) are ported.
#include "pb/story.h"
#include "pb/media.h"
#include "pb/evlog.h"
#include "pb/game_state.h"
#include "pb/puzzle.h"
#include "pb/wide_frames.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace pb {

using namespace pbwin;

TestLog<std::string> g_cityLog;

namespace {
GameState *Game() { return TheApp().game.get(); }
CScreenObject *Obj(unsigned id) { return FW().Obj(id); }
CButton *Btn(unsigned id)
{
	CScreenObject *o = FW().Obj(id);
	return o && o->Type() == 1 ? static_cast<CButton *>(o) : nullptr;
}
CText *Txt(unsigned id)
{
	CScreenObject *o = FW().Obj(id);
	return o && o->Type() == 3 ? static_cast<CText *>(o) : nullptr;
}
CBitmap *Bmp(unsigned id)
{
	CScreenObject *o = FW().Obj(id);
	return o && o->Type() == 2 ? static_cast<CBitmap *>(o) : nullptr;
}
void SetDisabled(CButton *b, bool d)   // the inline CButton::SetDisabled (0x42faf0)
{
	if (!b) return;
	b->f2dd = d;
	if (b->m_bShown) {
		if (d && !b->bmp.HasPixels()) b->CreateDisabled();
		b->Invalidate();
	}
}
bool MapHas(const GameState::ByteMap &m, uint32_t k)   // find + value (the bool maps)
{
	auto it = m.find(k);
	return it != m.end() && it->second;
}
std::string Upper(std::string s)   // CStr::MakeUpper (single-byte code page)
{
	for (char &c : s) {
		unsigned char u = (unsigned char)c;
		if ((u >= 'a' && u <= 'z') || (u >= 0xe0 && u <= 0xfe && u != 0xf7)) c = (char)(u - 0x20);
	}
	return s;
}
float CosDeg(float x)   // 0x40ed40: quarter-wave folding through sin (constants of the exe: 90, 180, 270, 1, pi / 180)
{
	const double k = 3.141592653589793 / 180.0;
	if (x <= 90.0f) return (float)std::sin(1.0f * k * (90.0f - x));
	if (x <= 180.0f) return -(float)std::sin(1.0f * k * (x - 90.0f));
	if (x <= 270.0f) return -(float)std::sin(1.0f * k * (270.0f - x));
	return (float)std::sin(1.0f * k * (x - 270.0f));
}

struct FaceSpot { POINT pos, anchor; int w, h; };
const FaceSpot kFaces[35] = {   // g_005ba000 ($E 0x402880): per level 5 trickster-face buttons
	{{0x138, 0x75}, {0x134, 0x4e}, 0x24, 0x8c}, {{0x1ab, 0xa4}, {0x185, 0xa1}, 0x24, 0x8c}, {{0x138, 0x118}, {0x134, 0xf0}, 0x24, 0x8c},
	{{0x108, 0xa4}, {0xe3, 0xa1}, 0x24, 0x8c}, {{0x14f, 0xbf}, {0x134, 0xa0}, 0x24, 0x8c}, {{0x1ab, 0xa4}, {0x185, 0xa1}, 0x24, 0x8c},
	{{0x138, 0x118}, {0x134, 0xf0}, 0x24, 0x8c}, {{0x108, 0xa4}, {0xe3, 0xa1}, 0x24, 0x8c}, {{0x138, 0x75}, {0x134, 0x4e}, 0x24, 0x8c},
	{{0x14f, 0xbf}, {0x134, 0xa0}, 0x24, 0x8c}, {{0x138, 0x75}, {0x134, 0x4e}, 0x24, 0x8c}, {{0x1ab, 0xa4}, {0x185, 0xa1}, 0x24, 0x8c},
	{{0x138, 0x118}, {0x134, 0xf0}, 0x24, 0x8c}, {{0x108, 0xa4}, {0xe3, 0xa1}, 0x24, 0x8c}, {{0x14f, 0xbf}, {0x134, 0xa0}, 0x24, 0x8c},
	{{0x138, 0x74}, {0x134, 0x4e}, 0x24, 0x8c}, {{0x1ab, 0xa4}, {0x185, 0xa1}, 0x24, 0x8c}, {{0x138, 0x118}, {0x134, 0xf0}, 0x24, 0x8c},
	{{0x108, 0xa4}, {0xe3, 0xa1}, 0x24, 0x8c}, {{0x14f, 0xbf}, {0x134, 0xa0}, 0x24, 0x8c}, {{0x138, 0x75}, {0x134, 0x4e}, 0x24, 0x8c},
	{{0x1ab, 0xa4}, {0x185, 0xa1}, 0x24, 0x8c}, {{0x138, 0x118}, {0x134, 0xf0}, 0x24, 0x8c}, {{0x108, 0xa4}, {0xe3, 0xa1}, 0x24, 0x8c},
	{{0x14f, 0xbf}, {0x134, 0xa0}, 0x24, 0x8c}, {{0x10d, 0x87}, {0xf4, 0x62}, 0x24, 0x8c}, {{0x184, 0xf5}, {0x161, 0xd9}, 0x24, 0x8c},
	{{0x115, 0xef}, {0xf3, 0xd0}, 0x24, 0x8c}, {{0x17c, 0x8c}, {0x160, 0x62}, 0x24, 0x8c}, {{0x149, 0xc2}, {0x12a, 0xa4}, 0x24, 0x8c},
	{{0x10d, 0x87}, {0xf0, 0x62}, 0x24, 0x8c}, {{0x184, 0xf5}, {0x165, 0xe3}, 0x24, 0x8c}, {{0x115, 0xef}, {0xee, 0xd9}, 0x24, 0x8c},
	{{0x17c, 0x8c}, {0x162, 0x65}, 0x24, 0x8c}, {{0x149, 0xc2}, {0x12a, 0xa6}, 0x24, 0x8c}};
struct CityFlag { int n; bool b; };
const CityFlag kCityFlags[36] = {   // g_005b9ed8 ($E 0x4024c0): flag b = the visit is recorded (map e38)
	{1, false}, {1, true}, {2, true}, {4, true}, {3, false}, {2, true}, {2, false}, {3, true}, {2, true}, {1, true}, {5, false}, {4, true},
	{3, true}, {5, false}, {2, true}, {5, true}, {3, false}, {2, false}, {1, true}, {2, true}, {5, false}, {1, false}, {4, false}, {1, true},
	{3, true}, {4, true}, {1, false}, {1, true}, {4, true}, {5, false}, {5, false}, {4, true}, {3, true}, {3, true}, {5, false}, {4, false}};
const int kPerLevel[7] = {0xbb8, 0x9c4, 0xdac, 0x8ca, 0xbb8, 0xcb2, 0xabe};   // g_00586040 (the exe's bytes): the level-end delay, ms
} // namespace

// ================================================================ CStatemachine
bool CStatemachine::Push(int c)   // 0x40dc50
{
	int r = Filter(m_state, c);
	while (r == -1) {
		m_state = c;
		if (q.empty()) { m_state = -1; c = -1; }
		else { c = q.front(); q.pop_front(); }
		r = Filter(m_state, c);
	}
	if (r == 1) { m_state = c; return true; }
	return false;
}

bool CStatemachine::Contains(int v) const { return std::find(q.begin(), q.end(), v) != q.end(); }   // 0x40dd70

int CStatemachine::Pop()   // 0x40de10
{
	if (q.empty()) { m_state = -1; return -1; }
	int x = q.front();
	q.pop_front();
	return x;
}

// ================================================================ CCityScreen
CCityScreen::CCityScreen()   // 0x4031b0 (GlobalMemoryStatus: under 24 MB of RAM the sparkle animations are left out)
{
	m_lastResult = -1;
	m_lastPuzzleId = 0;
	m_lowMemory = false;   // PORT: every target of the port has far more than 24 MB
}

CCityScreen::~CCityScreen() { Music_FreeSound(0xd2); }   // 0x4034f0

void CCityScreen::OnEntered()   // 0x405340 (the folded FirstVisitHelp)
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

void CCityScreen::LoadAssets(int city)   // the loader thread 0x411420 (PORT: inline)
{
	GameState *g = Game();
	Directory *media = FW().ScreensDir();
	char s[32];
	if (m_cachedLevel != g->m_nLevel) {
		m_cachedLevel = -1;
		m_surf87c.Destroy();
		m_title.Destroy();
		Music_FreeSound(0xd2);
		static const char *const names[8] = {"", "C_Maui.wav", "C_Puck.wav", "C_Eris.wav", "C_Coyote.wav", "C_Monkey.wav", "C_Anansi.wav", "C_Raven.wav"};
		Music_LoadSound(0xd2, names[g->m_nLevel >= 1 && g->m_nLevel <= 7 ? g->m_nLevel : 0]);
	}
	if (!m_surf87c.HasPixels()) {
		std::snprintf(s, sizeof s, "%d.bmp", g->m_nLevel + 500);
		m_surf87c.Load(s, media, 0, 0, 1);
		m_surf87c.SetBitDepth(16);
		m_sparkle.SetStripSurface(&m_surf87c, 0x3c, 0x4d);   // the spinning box: 60 frames of 77 pixels, 15 fps at 693, 436
		m_sparkle.SetFrame(0);
		m_sparkle.SetFrameRate(15.0f);
		m_sparkle.SetPosition(693.0f, 436.0f);
		m_sparkle.SetVelocity(0, 0);
		m_sparkle.SetFirstFrame(0);
		m_sparkle.SetLastFrame(0x3b);
	}
	if (!m_title.HasPixels()) {
		std::snprintf(s, sizeof s, "%d.bmp", g->m_nLevel + 0x707);
		m_title.Load(s, media, 0, 0, 1);
	}
	m_cachedLevel = g->m_nLevel;
	if (m_cachedCity != city) {
		m_cachedCity = -1;
		m_surf85c.Destroy();
		m_surf864.Destroy();
	}
	if (!m_surf85c.HasPixels()) {
		std::snprintf(s, sizeof s, "%d.bmp", city + 0x640);
		m_surf85c.Load(s, media, 0, 0, 1);
		m_surf85c.BuildMask(0xff0000);
	}
	if (!m_surf864.HasPixels()) {
		std::snprintf(s, sizeof s, "%dr.bmp", city + 0x640);
		m_surf864.Load(s, media, 0, 0, 1);
	}
	m_cachedCity = city;
	auto loop = [&](Surface &sf, const char *name, CompositeSprite &sp) {
		if (sf.HasPixels()) return;
		sf.Load(name, media, 0, 0, 1);
		sf.BuildMask(0xff0000);
		sf.SetBitDepth(16);
		sp.SetStripSurface(&sf, 0x10, 0x23);
		sp.SetFrame(0);
		sp.SetFrameRate((float)(std::rand() % 8 + 8));
		sp.SetPosition(0, 0);
		sp.SetVelocity(0, 0);
		sp.SetFirstFrame(0);
		sp.SetLastFrame(0xf);
	};
	loop(m_surf86c, "hintloop.bmp", m_spr4d4);
	loop(m_surf874, "wcloop.bmp", m_spr53c);
	for (auto &p : {std::make_pair(&m_cntSolved, "570.bmp"), std::make_pair(&m_cntHint, "571.bmp"), std::make_pair(&m_cntFree, "572.bmp")})
		if (!p.first->HasPixels()) {
			p.first->Load(p.second, media, 0, 0, 1);
			p.first->SetBitDepth(16);
			if (g_wideScreens) wideframes::Enlarge(*p.first, wideframes::kCounters);
		}
	if (!m_lowMemory && !m_surf884.HasPixels()) {
		m_surf884.Load("sparkle1.png", media, 0, 0, 1);
		m_surf884.BuildMask(0xff0000);
		m_surf884.SetBitDepth(16);
		m_spr60c.SetStripSurface(&m_surf884, 0x26, 0x41);
		m_spr60c.SetFrame(0);
		m_spr60c.SetFrameRate(30.0f);
		m_spr60c.SetPosition(0, 0);
		m_spr60c.SetVelocity(0, 0);
		m_spr60c.SetFirstFrame(0);
		m_spr60c.SetLastFrame(0x25);
		m_spr60c.loop = false;
	}
	const char *corners[4] = {"1650.bmp", "1651.bmp", "1652.bmp", "1653.bmp"};
	for (int i = 0; i < 4; i++)
		if (!m_corner[i].HasPixels()) {
			m_corner[i].Load(corners[i], media, 0, 0, 1);
			m_corner[i].BuildMask(0xff0000);
		}
}

// PORT (UIX4): where counter K is (0 solved, 1 hint, 2 free), as large as its picture S: 0x21 and 0x1b6, 0x1d2, 0x1ee, or the wide view's
static RECT CounterRect(const CScreen &s, int k, const Surface &c)
{
	const POINT p = wideframes::CounterAt(s, k);
	return RECT{p.x, p.y, p.x + c.Width(), p.y + c.Height()};
}

void CCityScreen::WideEnter()   // PORT (UIX4, docs/PORT_SIZES.md): the counters, and the words on the wood
{
	if (!wideframes::LargerCounters(*this)) return;
	wideframes::Reletter(Txt(0x204), 552, wideframes::kTextEm);
	wideframes::Reletter(Txt(0x205), 552, wideframes::kTextEm);
	for (unsigned id : {0x204u, 0x205u})
		if (CText *t = Txt(id)) {
			t->m_edge = std::make_shared<wideframes::SoftEdge>();
			t->m_edge->reach = wideframes::kNameReach;
			t->m_edge->depth = wideframes::kNameDepth;
		}
}

bool CCityScreen::Enter(HWND h, Surface *back)   // 0x403be0
{
	GameState *g = Game();
	if (!g) return CScreen::Enter(h, back);   // PORT: the original dereferenced the missing state
	int msg = 0;
	bool help = false, c3 = false, c1 = false, c4 = false, c2 = false;
	m_facesOn = false;
	m_msgShown = false;
	if (m_nId == 500) Music_SetLocation(g->m_ed8 + 500);
	if (!CScreen::Enter(h, back)) return false;
	g->m_eec = (uint32_t)m_nId;   // the resume screen (0x403c95: mov [eax + 0xeec], ecx)
	g->m_bDirty = 1;
	m_busy = true;
	m_curPuzzle = -1; m_pieceFound = false; m_7d8 = 1; m_bonusChanged = false; m_wipeDir = 0; m_wipeStart = 0;
	m_panelShown = false; m_animating = false; m_805 = false; m_808 = false;
	int base = (g->m_nLevel * 100 + g->m_ed8) * 100;
	UpdateSolvedCounter();
	UpdateFreePuzzleCounter();
	UpdateHintCounter();
	if (g_wideScreens) WideEnter();
	ShowTitle(true);
	m_parBonus = 0;
	LevelTables &t = Levels();
	if (m_lastPuzzleId != 0 && m_lastResult == 0) {   // back from a solved city puzzle: its rewards
		int sub = m_lastPuzzleId % 10000 / 100;
		g->m_mapDF8[(uint32_t)m_lastPuzzleId] = 1;
		g->m_bDirty = 1;
		if (sub != 0) {
			m_curPuzzle = m_lastPuzzleId % 100 - 1;
			m_tAnim = timeGetTime();
			m_items.q.push_back(1);
			m_items.q.push_back(2);
			PuzzleRec &v = t.puzzles[(uint32_t)m_lastPuzzleId];
			if (v.d != 0 && !MapHas(g->m_mapE48, (uint32_t)m_lastPuzzleId) && !MapHas(g->m_mapE58, (uint32_t)m_lastPuzzleId)) {
				auto it = g->m_mapD98.find((uint32_t)m_lastPuzzleId);
				double tt = it == g->m_mapD98.end() ? 0 : it->second;
				if (tt <= (double)t.puzzles[(uint32_t)m_lastPuzzleId].d) {
					if (!MapHas(g->m_mapDD8, (uint32_t)base) && !MapHas(g->m_mapDE8, (uint32_t)base)) {
						g->m_mapDD8[(uint32_t)base] = 1;
						g->m_bDirty = 1;
						m_parBonus = 1;
					} else {
						m_parBonus = 2;
						for (int k = 0; k < 3; k++) { g->m_ee8++; g->m_bDirty = 1; }
						char s[16];
						std::snprintf(s, sizeof s, "%d", g->m_ee8);
						if (CText *w = Txt(0x1f7)) w->SetText(s);
					}
				}
			}
		}
		PuzzleRec &r = t.puzzles[(uint32_t)m_lastPuzzleId];
		if (r.wildcard) { c3 = true; c2 = true; }
		if (r.hint) { c3 = true; c1 = true; }
		if (r.piece) { c3 = true; c4 = true; }
		if (!c2 && !c1 && !c4) c3 = true;
		g->m_mapD98[(uint32_t)m_lastPuzzleId] = 0;
		g->m_bDirty = 1;
		m_lastPuzzleId = 0;
	}
	int count = 0;
	for (int i = 0; i < 10; i++) {
		uint32_t id = (uint32_t)(base + i + 1);
		if (!t.puzzles.count(id)) count++;
		else if (t.puzzles[id].c == -1) count++;
		else if (MapHas(g->m_mapDF8, id)) count++;
		if (t.puzzles[id].piece) m_pieceSlot = i + 1;
	}
	if (c3) {
		int old = g->m_ee8;
		int n = ++g->m_ee4;
		if (n % 10 == 0) {
			g->m_ee8++;
			if (n == 10) g->m_helpFree10 = 1;
		}
		g->m_bDirty = 1;
		if (old != g->m_ee8) m_bonusChanged = true;
	}
	if (c2) { g->m_ee8++; g->m_bDirty = 1; }
	if (c4) {
		g->m_mapDE8[(uint32_t)base] = 1;
		g->m_bDirty = 1;
		m_pieceFound = true;
	}
	if (c1) { g->m_nHints++; g->m_bDirty = 1; }
	if (g->m_ed8 >= 0 && g->m_ed8 < 36 && kCityFlags[g->m_ed8].b && !MapHas(g->m_mapE38, (uint32_t)g->m_ed8)) {
		g->m_mapE38[(uint32_t)g->m_ed8] = 1;
		g->m_bDirty = 1;
	}
	if (count == 10 && !m_msgShown && !MapHas(g->m_mapE18, (uint32_t)base)) {
		g->m_mapE18[(uint32_t)base] = 1;
		g->m_bDirty = 1;
		if (!c4) { m_msgShown = true; msg = 0x3f3; }
	}
	if (((g->m_helpFree && c2) || (g->m_helpHint && c1) || m_parBonus != 0) && !m_msgShown && m_parBonus != 0) {
		msg = (m_parBonus != 1) + 0x40c;
		help = false;
		m_msgShown = true;
	}
	if (c4 && !m_msgShown) {
		msg = 0;
		m_msgShown = true;
	}
	if (m_bonusChanged && g->m_helpFree10 && !m_msgShown) {
		g->m_helpFree10 = 0;
		g->m_bDirty = 1;
		m_msgShown = true;
		msg = 0x3f4;
		m_helpTopic = "free10";
		help = true;
	}
	UpdateProgress();
	if (c4) {
		if (m_faceState[4] == 2 && m_pieceFound) { m_805 = false; m_animating = false; }
		else { m_805 = true; m_animating = true; }
	}
	if (c2) {
		for (int e : {9, 10, 0xb, 0xc}) m_items.q.push_back(e);
	} else if (c1) {
		for (int e : {5, 6, 7, 8}) m_items.q.push_back(e);
	} else if (c4) {
		m_items.q.push_back(0xd);
		m_items.q.push_back(4);
		if (!m_lowMemory) m_items.q.push_back(0x15);
		m_items.q.push_back(0xe);
		if (m_faceState[4] == 2) {
			if (!m_lowMemory) m_items.q.push_back(0x10);
			for (int e : {0x12, 0x16, 0xf, 0x14}) m_items.q.push_back(e);
		} else {
			for (int e : {0x10, 0x13, 0x16, 0x11}) m_items.q.push_back(e);
		}
	} else if (c3) {
		m_items.q.push_back(3);
		m_items.q.push_back(4);
	}
	m_items.q.push_back(0x17);
	LoadAssets(g->m_ed8);   // LoaderStart(0, city) + LoaderJoin (PORT: inline)
	LoadLevelSprites();
	Refresh();
	SetTimer(m_hWnd, (UINT_PTR)m_nId, 0xfa, nullptr);
	SetTimer(m_hWnd, 0x29a, 0x42, nullptr);
	m_busy = false;
	InvalidateRect(m_hWnd, nullptr, 0);
	if (m_parBonus != 0) Music_PlaySound(0xd3);
	if (msg != 0 && m_nId == 500) {
		g_cityLog.push_back("message " + std::to_string(msg) + (help ? " help " + m_helpTopic : ""));
		if (help) ShowMessageMedia("help\\message.m20", m_helpTopic, 0, (int)0xfeedbeef);   // MessageBox::ShowMedia 0x4f6ec0 (PORT13)
		else ShowMessageId((unsigned)msg, 0, (int)0xfeedbeef);
		if (msg == 0x3f3) {
			SetDisabled(Btn(0x32), false);
			SetDisabled(Btn(0x34), false);
			SetDisabled(Btn(0x36), false);
			GoBack(1);
		}
	}
	return true;
}

bool CCityScreen::Leave(int next)   // 0x404e10
{
	GameState *g = Game();
	m_items.q.clear();
	m_items.m_state = -1;
	int lv = g ? g->m_nLevel : 1;
	for (int i = 0; i < 5; i++) RemoveObject(i + (lv + 0x5db) * 10);
	if (RemoveObject(0x73a)) FW().objects.erase(0x73a);
	ShowSubtitle(false);
	KillTimer(m_hWnd, (UINT_PTR)m_nId);
	KillTimer(m_hWnd, 0x29a);
	if (g)
		for (int i = 0; i <= 5; i++) {
			RemoveObject(i + (lv + 0xaa) * 10);
			RemoveObject(i + (lv + 0x96) * 10);
		}
	for (int i = 0; i < 10; i++) {
		m_icons[i].Destroy();
		m_puzzleSpr[i].Unload();
	}
	RemoveObject(0xfb); RemoveObject(0xfc); RemoveObject(0xfd); RemoveObject(0xff);
	m_spr674.Unload();
	m_surf88c.Destroy();
	m_spr6dc.Unload();
	m_surf894.Destroy();
	m_surf8bc.Destroy();
	return CScreen::Leave(next);
}

LRESULT CCityScreen::HandleMsg(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, bool x)   // 0x404fc0
{
	GameState *g = Game();
	if (msg != WM_TIMER) {
		if (msg == WM_LBUTTONDOWN && (wp & MK_CONTROL) && (wp & MK_SHIFT) && g && g->m_ed8 == 0x19) {
			float fx = (float)(short)LOWORD(lp), fy = (float)(short)HIWORD(lp);
			float dy = fy - 253.0f, dx = fx - 303.0f;
			if ((float)std::sqrt(dx * dx + dy * dy) < 5.0f) g_cityLog.push_back("freebie game 0x7ce");   // PORT: CFreebieGame not ported
		}
	} else if (wp == 0x29a) {
		if (m_items.m_state == 0x16 && timeGetTime() >= m_tDelay) {
			int c = m_items.Pop();
			if (c >= 0) m_items.Push(c);
		}
		m_tAnim = timeGetTime();
		float fx, fy;
		m_sparkle.GetPosition(&fx, &fy);
		RECT r{(int)fx, (int)fy, (int)fx + 0x4d, (int)fy + 0x54};
		m_sparkle.Update((float)(m_tAnim * 0.001));
		m_sparkle.DrawTo(&m_surf90);
		InvalidateRect(TheApp().mainWnd, &r, 0);   // (the original blitted the back buffer straight to the window when idle)
	} else if (m_items.m_state == 7) {
		RECT rc = CounterRect(*this, 1, m_cntHint);
		InvalidateRect(hwnd, &rc, 0);
	} else if (m_items.m_state == 0xb) {
		RECT rc = CounterRect(*this, 2, m_cntFree);
		InvalidateRect(hwnd, &rc, 0);
	} else if (m_items.m_state == 4) {
		RECT rc = CounterRect(*this, 0, m_cntSolved);
		InvalidateRect(hwnd, &rc, 0);
	}
	return CScreen::HandleMsg(hwnd, msg, wp, lp, x);
}

bool CCityScreen::Paint(const PAINTSTRUCT &ps)   // 0x4053e0
{
	if (!m_f99 || m_busy) return false;
	RECT rc = ps.rcPaint;
	m_surf90.BitBlt(rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top, &m_surf88, rc.left, rc.top, kRopSrcCopy);
	if (m_items.m_state == 0xe && m_wipeDir == 0) {
		int c = m_items.Pop();
		if (c >= 0) m_items.Push(c);
	}
	auto clipBlt = [&](int l, int tp, Surface &src) {
		RECT a{l, tp, l + src.Width(), tp + src.Height()}, o;
		if (IntersectRect(&o, &rc, &a)) m_surf90.BitBlt(o.left, o.top, o.right - o.left, o.bottom - o.top, &src, o.left - a.left, o.top - a.top, kRopSrcCopy);
	};
	if (m_wipeDir != 0) {
		float f = (float)(timeGetTime() - m_wipeStart) * (1.0f / 550.0f);
		if (f < 1.0f && (!m_lowMemory || (!m_items.Contains(0x10) && !m_items.Contains(0x12)))) {
			float gg = (float)std::fmod(f * 180.0f, 360.0);
			if (gg < 0.0f) gg += 360.0f;
			float v = 0.5f - CosDeg(gg) * 0.5f;
			unsigned w = (unsigned)m_title.Width();
			int n = m_wipeDir == 1 ? (int)((1.0f - v) * (float)w) : (int)((float)w * v);
			int xo = n < 0x48 ? 0 : n - 0x48;
			m_surf90.BitBlt(xo + 0x8e, 0x19, (int)w - xo, m_title.Height(), &m_title, xo, 0, kRopSrcCopy);
			m_surf90.BitBlt(0x8e, 0x19, n, m_surf85c.Height(), &m_surf85c, (int)w - n, 0, kRopSrcCopy);
			m_surf90.BitBlt(0x8e, 0x19, m_corner[0].Width(), m_corner[0].Height(), &m_corner[0], 0, 0, kRopSrcCopy);
			m_surf90.BitBlt(0x8e, m_surf85c.Height() - m_corner[1].Height() + 0x19, m_corner[1].Width(), m_corner[1].Height(), &m_corner[1], 0, 0, kRopSrcCopy);
		} else {
			if (m_wipeDir == -1) ShowTitle(true);
			else if (m_wipeDir == 1 && m_faceState[4] == 2 && !m_pieceFound) ShowSubtitle(true);
			m_wipeDir = 0;
			UpdateFaceButtons();
			RECT r{10, 0x41, m_surf864.Width() + 10, m_surf864.Height() + 0x41};
			InvalidateRect(TheApp().mainWnd, &r, 0);
		}
	}
	if (m_wipeDir == 0) {
		if (m_facesOn) {
			clipBlt(10, 0x41, m_surf864);
			clipBlt(0x8e, 0x19, m_title);
		} else {
			clipBlt(0x8e, 0x19, m_surf85c);
		}
	}
	AnimateCounterBlink();
	for (unsigned id : m_vec0c) {
		CScreenObject *o = Obj(id);
		if (o && !o->Draw(ps)) return false;
	}
	if (m_pieceFound && m_faceState[4] == 2 && m_facesOn && m_wipeDir == 0) {
		int l = m_items.m_state;
		if (l == 0x12 || l == 0x16 || (l == 0xe && !m_items.Contains(0x10))) {
			m_spr6dc.SetFrame(0);
			m_spr6dc.DrawTo(&m_surf90);
		}
	}
	if (m_panelShown) {
		m_surf90.BitBlt(0x8e, 0x19, m_corner[0].Width(), m_corner[0].Height(), &m_corner[0], 0, 0, kRopSrcCopy);
		m_surf90.BitBlt(0x8e, m_surf85c.Height() - m_corner[1].Height() + 0x19, m_corner[1].Width(), m_corner[1].Height(), &m_corner[1], 0, 0, kRopSrcCopy);
		m_surf90.BitBlt(m_surf85c.Width() - m_corner[2].Width() + 0x8e, 0x19, m_corner[2].Width(), m_corner[2].Height(), &m_corner[2], 0, 0, kRopSrcCopy);
		m_surf90.BitBlt(m_surf85c.Width() - m_corner[3].Width() + 0x8e, m_surf85c.Height() - m_corner[3].Height() + 0x19, m_corner[3].Width(), m_corner[3].Height(), &m_corner[3], 0, 0, kRopSrcCopy);
	}
	for (int i = 0; i < 10; i++) {
		CScreenObject *o = Obj((unsigned)(i + 0x1f8));
		if (o && m_icons[i].HasPixels()) {
			RECT r = *o->GetRect();
			m_surf90.BitBlt(r.left, r.top, m_icons[i].Width(), m_icons[i].Height(), &m_icons[i], 0, 0, kRopSrcCopy);
		}
	}
	if (m_808) {
		if (CScreenObject *o = Obj(0x206)) {
			RECT r = *o->GetRect(), o2;
			if (IntersectRect(&o2, &rc, &r))
				m_surf90.BitBlt(o2.left, o2.top, o2.right - o2.left, o2.bottom - o2.top, &m_surf8bc, o2.left - r.left, o2.top - r.top, kRopSrcCopy);
		}
	}
	Tick();
	if (GetUpdateRect(TheApp().mainWnd, nullptr, 0)) {
		float x, y;
		m_sparkle.GetPosition(&x, &y);
		RECT r{(int)x, (int)y, (int)x + 0x4d, (int)y + 0x54};
		InvalidateRect(TheApp().mainWnd, &r, 0);
	}
	if (m_items.m_state == -1 && !m_items.q.empty()) {   // Kick
		int c = m_items.Pop();
		if (c >= 0) m_items.Push(c);
	}
	return StatusBarDraw();
}

void CCityScreen::Shown(ShownPictures &o) const   // PORT (HDG1): as Paint 0x4053e0; the photograph is left out while it slides
{
	if (!m_f99) return;
	if (m_pieces.empty()) AddShown(o, m_surf88, 0, 0);
	else wideframes::AddPieces(o, m_pieces, m_surf88, 0, 0, false);
	if (m_wipeDir != 0 || m_facesOn) {
		if (m_wipeDir == 0) AddShown(o, m_surf864, 10, 0x41);
		AddShown(o, m_title, 0x8e, 0x19);
	} else {
		AddShown(o, m_surf85c, 0x8e, 0x19);
	}
	for (unsigned id : m_vec0c)
		if (const CScreenObject *p = Obj(id)) p->Shown(o);
	if (m_panelShown) {
		const int r = 0x8e + m_surf85c.Width(), b = 0x19 + m_surf85c.Height();
		AddShown(o, m_corner[0], 0x8e, 0x19);
		AddShown(o, m_corner[1], 0x8e, b - m_corner[1].Height());
		AddShown(o, m_corner[2], r - m_corner[2].Width(), 0x19);
		AddShown(o, m_corner[3], r - m_corner[3].Width(), b - m_corner[3].Height());
	}
	for (int i = 0; i < 10; i++)
		if (CScreenObject *p = Obj((unsigned)(i + 0x1f8))) AddShown(o, m_icons[i], p->GetRect()->left, p->GetRect()->top);
	if (m_808)
		if (CScreenObject *p = Obj(0x206)) AddShown(o, m_surf8bc, p->GetRect()->left, p->GetRect()->top);
}

void CCityScreen::Tick()   // 0x406e80
{
	if (evlog::On()) {   // PORT14: the fly-outs in flight, read at the entry as the hook does (docs/EVENT_LOG.md v5)
		evlog::FlySprite t{m_spr53c.x, m_spr53c.y, m_spr53c.vx, m_spr53c.vy}, h{m_spr4d4.x, m_spr4d4.y, m_spr4d4.vx, m_spr4d4.vy};
		evlog::FlyoutTick(this, m_items.m_state, t, h, m_8c4);
	}
	GameState *g = Game();
	// PORT (PORT17, docs/PORT_M17.md job 0 a): a quit while a reward box opened from Paint 0x4053e0 is modal (tools/BLD5/scripts/
	// boxquit_hintbox) runs App::Shutdown 0x443460 under the box: it deletes the GameState and sets g_005ba56c to NULL; after the box Paint
	// goes on into this Tick, whose first read is [g_005ba56c + 0xedc] (0x406ea9): the ORIGINAL faults there (a null pointer, read in the
	// exe's code, not run). The port returns instead; nothing else of the game runs afterwards (the quit ends the loop).
	if (!g) return;
	m_tAnim = timeGetTime();
	int base = (g->m_nLevel * 100 + g->m_ed8) * 100;
	float x, y;
	if (MapHas(g->m_mapDD8, (uint32_t)base) && !MapHas(g->m_mapDE8, (uint32_t)base)) {   // the par-time token glints on the piece slot
		m_spr744.GetPosition(&x, &y);
		RECT rc{(int)x, (int)y, (int)x + 0x3c, (int)y + 0x3c};
		InvalidateRect(TheApp().mainWnd, &rc, 0);
		m_spr744.Update((float)(m_tAnim * 0.001));
		m_spr744.DrawTo(&m_surf90);
	}
	m_sparkle.Update((float)(m_tAnim * 0.001));
	m_sparkle.DrawTo(&m_surf90);
	int ev = m_items.m_state;
	auto next = [&]() { int c = m_items.Pop(); if (c >= 0) m_items.Push(c); };
	if (ev == 3) {
		CScreenObject *o = Obj((unsigned)(m_curPuzzle + 0x1f8));
		RECT rc = o ? *o->GetRect() : RECT{};
		if (timeGetTime() - m_8cc > 0x7d) {
			m_8cc = timeGetTime();
			m_8c8++;
			InvalidateRect(TheApp().mainWnd, &rc, 0);
		}
		if (m_8c8 & 1) {
			m_surf90.Tint(rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top, &m_surf90, rc.left, rc.top, 1.3f, 1.3f, 1.3f, 0);
			InvalidateRect(TheApp().mainWnd, &rc, 0);
		}
		if (m_8c8 == 12) next();
	} else if (ev == 5 || ev == 6 || ev == 9 || ev == 10) {
		CompositeSprite &sp = (ev == 5 || ev == 6) ? m_spr4d4 : m_spr53c;
		sp.GetPosition(&x, &y);   // PORT13: the old place first (the fly-out moves now), as 0x406e80
		RECT r0{(int)x, (int)y, (int)x + 0x23, (int)y + 0x26};
		InvalidateRect(TheApp().mainWnd, &r0, 0);
		sp.Update((float)(m_tAnim * 0.001));
		sp.DrawTo(&m_surf90);
		sp.GetPosition(&x, &y);
		RECT rc{(int)x, (int)y, (int)x + 0x23, (int)y + 0x26};
		InvalidateRect(TheApp().mainWnd, &rc, 0);
		uint32_t start = (ev == 5 || ev == 6) ? m_8dc : m_8d4;
		if ((float)(timeGetTime() - start) > m_8c4 * 1000.0f) next();
	} else if (ev == 0x15) {
		if (m_lowMemory) next();
		else {
			// PORT13: the sprite's 100 x 100 place invalidated first, as 0x406e80 does (the paint runs the strip at once: 38 frames
			// at 30 per second inside one frame of self-repaints; without it the port played it over 1.26 s of idle frames)
			m_spr60c.GetPosition(&x, &y);
			RECT r60{(int)x, (int)y, (int)x + 100, (int)y + 100};
			InvalidateRect(TheApp().mainWnd, &r60, 0);
			m_spr60c.Update((float)(m_tAnim * 0.001));
			m_spr60c.DrawTo(&m_surf90);
			if ((unsigned)m_spr60c.frame == m_spr60c.last) next();
		}
	} else if (ev == 0x10 || ev == 0xf) {
		CompositeSprite &sp = ev == 0x10 ? m_spr674 : m_spr6dc;
		Rect sr = sp.GetRect();   // PORT13: the sprite's rectangle (GetRect 0x50bac0), as 0x406e80 (was the whole window)
		RECT rr{sr.left, sr.top, sr.right, sr.bottom};
		InvalidateRect(TheApp().mainWnd, &rr, 0);
		sp.Update((float)(m_tAnim * 0.001));
		sp.DrawTo(&m_surf90);
		if ((unsigned)sp.frame == sp.last) next();
	} else if (ev == 2) {
		CompositeSprite &sp = m_puzzleSpr[std::max(0, std::min(9, m_curPuzzle))];
		sp.Update((float)(m_tAnim * 0.001));
		sp.DrawTo(&m_surf90);
		sp.GetPosition(&x, &y);
		RECT rc{(int)x, (int)y, (int)(x + 60.0f), (int)(y + 60.0f)};
		InvalidateRect(m_hWnd, &rc, 0);
		if ((unsigned)sp.frame == sp.last) next();
	} else if (ev == 1) {
		next();
	}
	if (m_wipeDir != 0) {
		RECT r{0x8e, 0x19, m_title.Width() + 0x8e, m_title.Height() + 0x19};
		InvalidateRect(TheApp().mainWnd, &r, 0);
	}
}

void CCityScreen::Refresh()   // 0x408870
{
	GameState *g = Game();
	ScreenFramework &f = FW();
	Directory *media = f.ScreensDir();
	LevelTables &t = Levels();
	char names[5][0x1c];
	int lv = g->m_nLevel;
	char s[32];
	CBitmap *w = Bmp(0x206);
	if (w) {
		std::snprintf(s, sizeof s, "%d.bmp", lv + 0x209);
		w->SetImage(s, media);
		w->SetCommand(0x206);
	}
	int base = (lv * 100 + g->m_ed8) * 100;
	CButton *w2 = Btn(0x207);
	ReinsertObject(0x207);
	if (m_faceState[4] == 2) {
		if (!m_805) SetDisabled(w2, false);
		if (w2) w2->SetStatusTextId((unsigned)((lv * 5 + 0x2ee) * 2));
		if (w) w->SetStatusTextId((unsigned)((lv * 5 + 0x2ee) * 2));
	} else {
		SetDisabled(w2, m_805);
		if (w2) w2->SetStatusTextId((unsigned)((lv * 5 + 0x352) * 2));
		if (w) w->SetStatusTextId((unsigned)((lv * 5 + 0x352) * 2));
	}
	if (CText *w3 = Txt(0x205)) w3->SetText(Upper(LangString((uint32_t)(lv + 0x1ad))));
	std::memset(names, 0, sizeof names);
	for (int i = 0; i < 5; i++) {   // the five trickster faces
		int id = i + (lv * 5 + 0x1d47) * 2;
		CButton *b = Btn((unsigned)id);
		if (!b) continue;
		std::memset(names, 0, sizeof names);
		std::snprintf(names[0], sizeof names[0], m_faceState[i] == 2 ? "%df.bmp" : "%dnf.bmp", id);
		b->LoadFaces(names);
		b->LoadResources();
		std::snprintf(names[0], sizeof names[0], "%da.bmp", id);
		b->SetImage(names[0]);
		const FaceSpot &rec = kFaces[std::max(0, std::min(34, lv * 5 - 5 + i))];
		RECT rc = *b->GetRect();
		int x = rec.pos.x, y = rec.pos.y;
		if (i == 4 && m_faceState[4] == 2 && lv != 6 && lv != 7) y--;
		OffsetRect(&rc, x - rc.left, y - rc.top);
		b->SetRect(rc);
		AddObject(id);
	}
	{   // the bonus / story panel 0x73a (shown by ShowBonusPanel)
		RECT r{0x8e, 0x19, 0x8e + m_title.Width(), 0x19 + m_title.Height()};
		f.objects[0x73a].reset(new CStoryElement(0x73a, r, 0x777, 0x257));
	}
	if (m_faceState[4] == 2 && !m_pieceFound) {
		m_items.q.push_back(1);
		m_items.q.push_back(0xe);
	}
	for (int j = 0; j < 10; j++) {   // the ten puzzle buttons
		uint32_t k = (uint32_t)(base + j + 1);
		CButton *btn = Btn((unsigned)(0x1f8 + j));
		if (!btn) continue;
		if (t.puzzles.count(k) && t.puzzles[k].c != -1) {
			AddObject(btn->m_nId);
			int c = t.puzzles[k].c;
			std::memset(names, 0, sizeof names);
			std::snprintf(names[0], sizeof names[0], "%du.bmp", c + 0x96);
			std::snprintf(names[1], sizeof names[1], "%dd.bmp", c + 0x96);
			std::snprintf(names[2], sizeof names[2], "%duh.bmp", c + 0x96);
			std::snprintf(names[3], sizeof names[3], "%ddh.bmp", c + 0x96);
			btn->LoadFaces(names);
			SetDisabled(btn, m_805);
			btn->m_pos.y += 2;   // (the inline SetP of +0x2b4, the caption position)
			if (btn->m_bShown) btn->Invalidate();
			btn->SetColor(0x64b0f8);
			btn->SetText(LangString((uint32_t)(c + 0x96)));
			RECT r = *btn->GetRect();
			CompositeSprite &sp = m_puzzleSpr[j];
			std::snprintf(s, sizeof s, "%d.bmp", c + 0x1fe);
			sp.LoadStrip(s, 0x10, 0x3c, media, 0xff0000);
			sp.SetFrame(0);
			sp.SetFrameRate(12.0f);
			sp.SetPosition((float)r.left, (float)r.top);
			sp.SetVelocity(0, 0);
			sp.SetFirstFrame(0);
			sp.SetLastFrame(0xf);
			sp.loop = false;
		} else {
			SetDisabled(btn, true);
			RemoveObject(btn->m_nId);
		}
		if (MapHas(g->m_mapDF8, k)) {   // a puzzle of this city already solved: its icon over the button
			std::snprintf(s, sizeof s, "%d.bmp", t.puzzles[k].c + 0x226);
			m_icons[j].Load(s, media, 0, 0, 1);
			SetDisabled(btn, true);
			RemoveObject(btn->m_nId);
		} else {
			m_icons[j].Destroy();
		}
	}
	if (m_805 || !m_items.q.empty()) {
		SetDisabled(Btn(0x32), true);
		SetDisabled(Btn(0x34), true);
		SetDisabled(Btn(0x36), true);
	}
	UpdateFaceButtons();
}

void CCityScreen::LoadLevelSprites()   // 0x4083a0 (equivalent row)
{
	GameState *g = Game();
	Directory *media = FW().ScreensDir();
	int lv = g->m_nLevel;
	char s[32];
	// PORT15 (docs/PORT_M15.md job 2): the two strips of a found piece, as 0x4083a0 loads them (read in the exe's code 0x4083c7 ..
	// 0x408617; before, only logged). The face's strip m_spr674 ("<face + 0x3a8c + level x 10>t.bmp", the FaceSpot record
	// g_005ba000[level x 5 + m_7d8 - 7]: at its anchor, rec.w frames of rec.h pixels, 13 per second, frames 0 .. 0x23, no loop) is
	// what Tick 0x406e80's state 0x10 plays inside one frame of self-repaints (2.7 s of the clock: 270 paint steps at spot 6 of New
	// York, the 2,700 ms the port's clock lacked from k06_after on); the level's strip m_spr6dc ("<level x 10 + 0x3a92>s.bmp", the
	// AnimRect g_005b9dd0[level - 1]: 15 per second, frames 0 .. rec.w - 1, no loop) is state 0xf's (reached by no script yet).
	auto strip = [&](CompositeSprite &sp, Surface &surf, int w, int h) {
		unsigned frameW = (unsigned)w * (unsigned)h == (unsigned)surf.Width() ? (unsigned)h : (unsigned)surf.Width() / (unsigned)w;
		sp.SetStripSurface(&surf, w, (int)frameW);
		sp.SetFrame(0);
	};
	if (m_pieceFound && (m_faceState[4] != 2 || !m_lowMemory)) {
		g_cityLog.push_back("piece animation " + std::to_string(m_7d8 + 0x3a8c + lv * 10) + "t.bmp");
		const FaceSpot &rec = kFaces[std::max(0, std::min(34, lv * 5 + m_7d8 - 7))];
		std::snprintf(s, sizeof s, "%dt.bmp", m_7d8 + 0x3a8c + lv * 10);
		m_surf88c.Load(s, media, 0, 0, 1);
		m_surf88c.SetBitDepth(16);
		strip(m_spr674, m_surf88c, rec.w, rec.h);
		m_spr674.SetFrameRate(13.0f);
		m_spr674.SetPosition((float)rec.anchor.x, (float)rec.anchor.y);
		m_spr674.SetVelocity(0, 0);
		m_spr674.SetFirstFrame(0);
		m_spr674.SetLastFrame(0x23);
		m_spr674.loop = false;
	}
	if (m_faceState[4] == 2) {
		std::snprintf(s, sizeof s, "%d.bmp", lv + 0x6b8);
		m_surf8bc.Load(s, media, 0, 0, 1);
		m_surf8bc.SetBitDepth(16);
		if (m_pieceFound) {
			static const int kStrip[7][4] = {   // g_005b9dd0 ($E 0x4030e0): x, y, frames, frame width
				{0x14f, 0xbe, 0x70, 0x52}, {0x14f, 0xbe, 0x70, 0x52}, {0x14f, 0xbe, 0x70, 0x52}, {0x14f, 0xbe, 0x70, 0x52},
				{0x14f, 0xbe, 0x70, 0x52}, {0x149, 0xc2, 0x70, 0x52}, {0x149, 0xc2, 0x70, 0x52}};
			const int *rec = kStrip[std::max(0, std::min(6, lv - 1))];
			std::snprintf(s, sizeof s, "%ds.bmp", lv * 10 + 0x3a92);
			m_surf894.Load(s, media, 0, 0, 1);
			m_surf894.SetBitDepth(16);
			strip(m_spr6dc, m_surf894, rec[2], rec[3]);
			m_spr6dc.SetFrameRate(15.0f);
			m_spr6dc.SetPosition((float)rec[0], (float)rec[1]);
			m_spr6dc.SetVelocity(0, 0);
			m_spr6dc.SetFirstFrame(0);
			m_spr6dc.SetLastFrame(rec[2] - 1);
			m_spr6dc.loop = false;
		}
	}
	if (CScreenObject *o = Obj((unsigned)(m_pieceSlot + 0x1f7))) {   // the par-time glint over the piece puzzle's button
		RECT rc = *o->GetRect();
		m_spr744.LoadStripWithAlpha("529.bmp", "529a.bmp", 0x1e, 0x3c, media);
		m_spr744.SetFrame(0);
		m_spr744.SetFrameRate((float)(std::rand() % 8 + 0x1a));
		m_spr744.SetPosition((float)rc.left, (float)rc.top);
		m_spr744.SetVelocity(0, 0);
		m_spr744.SetFirstFrame(0);
		m_spr744.SetLastFrame(0x1d);
	}
	for (int i = 1; i <= 5; i++)
		AddObject(m_faceState[i - 1] == 2 ? i + (lv * 5 + 0x2ee) * 2 : i + (lv * 5 + 0x352) * 2);
	int id = m_faceState[4] == 2 ? (lv * 5 + 0x2ee) * 2 : (lv * 5 + 0x352) * 2;
	AddObject(id);
	if (CScreenObject *o = Obj((unsigned)id)) {
		if (o->Type() == 4) static_cast<CHotSpot *>(o)->SetCommand(0x206);
		else if (o->Type() == 2) static_cast<CBitmap *>(o)->SetCommand(0x206);
	}
}

void CCityScreen::ShowBonusPanel(int on)   // 0x409680
{
	auto *w = dynamic_cast<CStoryElement *>(Obj(0x73a));
	if (!w) return;
	GameState *g = Game();
	if (on) {
		AddObject(0x73a);
		w->SetStoryText(on + ((g ? g->m_nLevel : 1) + 0xbe) * 10);
		RECT r = w->rc90;
		r.left += 0x14; r.top += 0xa;   // Rect::Deflate(0x14, 0xa, 0, 0) 0x5144a0
		w->SetTextRect(r);
		m_panelShown = true;
	}
	RECT rc = w->m_rc;
	InvalidateRect(TheApp().mainWnd, &rc, 0);
	if (!on) {
		RemoveObject(0x73a);
		m_panelShown = false;
	}
}

void CCityScreen::SetTitleWipe(bool on)   // 0x4097c0 (equivalent row)
{
	if (on == m_facesOn) return;
	m_facesOn = on;
	uint32_t t;
	if (m_wipeDir != 0) {
		uint32_t now = timeGetTime(), d = now - m_wipeStart;
		t = now;
		if (d < 0x226) t = now + d - 0x226;
	} else {
		ShowTitle(false);
		ShowSubtitle(false);
		t = timeGetTime();
	}
	m_wipeStart = t;
	bool quiet = m_lowMemory && (m_items.Contains(0x10) || m_items.Contains(0x12));
	if (m_facesOn) {
		m_wipeDir = 1;
		if (!quiet) Music_PlaySound(0xd0);
	} else {
		m_wipeDir = -1;
		if (!quiet) Music_PlaySound(0xd1);
	}
	UpdateFaceButtons();
	RECT rc{0x8e, 0x19, m_title.Width() + 0x8e, m_title.Height() + 0x19};
	InvalidateRect(TheApp().mainWnd, &rc, 0);
}

// PORT (UIX4): the dark edge of a name on the city's picture hangs on its shadow, the lower of its two labels
static void Edge(CText *t, bool on)
{
	if (!t || !g_wideScreens) return;
	if (on) {
		if (!t->m_edge) t->m_edge = std::make_shared<wideframes::SoftEdge>();
		t->m_edge->reach = wideframes::kTitleReach;
		t->m_edge->depth = wideframes::kTitleDepth;
	}
	if (!t->m_edge || t->m_nScreenId == -1) return;
	const RECT r = t->m_edge->Around(t->m_rc);
	InvalidateRect(TheApp().mainWnd, &r, 0);
}

void CCityScreen::ShowTitle(bool show)   // 0x409ad0: the city's name in two labels (shadow 0x20a at 400, 0x40; text 0x20d at 402, 0x42)
{
	if (show) {
		AddObject(0x20d);
		AddObject(0x20a);
		GameState *g = Game();
		std::string s = LangString((uint32_t)((g ? g->m_ed8 : 0) + 0x1cc));
		int h = LangInt(0x25);
		if (CText *t = Txt(0x20a)) {
			t->SetText(s);
			t->SetFont(MakeFontFromStrings(0x1f, 0x20, 0x23, 0x24, -h));   // CreateFontA(-height) of the helpers (height = string 0x25)
			t->Place(&m_surf88, 400, 0x40, true);
		}
		if (CText *t = Txt(0x20d)) {
			t->SetText(s);
			t->SetFont(MakeFontFromStrings(0x1f, 0x20, 0x23, 0x24, -h));
			t->Place(&m_surf88, 0x192, 0x42, true);
			Edge(t, true);
		}
	} else {
		Edge(Txt(0x20d), false);
		RemoveObject(0x20d);
		RemoveObject(0x20a);
	}
}

void CCityScreen::ShowSubtitle(bool on)   // 0x409ea0
{
	if (on) {
		AddObject(0x73c);
		AddObject(0x73b);
		GameState *g = Game();
		std::string s = LangString((uint32_t)((g ? g->m_nLevel : 1) + 0x73a));
		if (CText *l = Txt(0x73b)) { l->SetText(s); l->Place(&m_surf88, 400, 0x182, true); }
		if (CText *l = Txt(0x73c)) { l->SetText(s); l->Place(&m_surf88, 0x192, 0x184, true); }
	} else {
		RemoveObject(0x73b);
		RemoveObject(0x73c);
	}
}

void CCityScreen::UpdateFaceButtons()   // 0x40a020
{
	GameState *g = Game();
	int lv = g ? g->m_nLevel : 1;
	for (int i = 0; i < 5; i++) {
		int k = i + (lv + 0x5db) * 10;
		if (!m_facesOn || m_wipeDir != 0 || m_faceState[i] == 0 || (m_pieceFound && m_7d8 - 2 == i)) {
			RemoveObject(k);
		} else {
			AddObject(k);
			if (CButton *b = Btn((unsigned)k)) b->SetStatusTextId((unsigned)((m_faceState[i] != 2) + 0x3c8c));
		}
	}
	if (!m_facesOn || m_wipeDir != 0) ShowBonusPanel(0);
	else if (m_panelShown) {
		ReinsertObject(0x73a);
		ReinsertObject(0xff);
	}
}

int CCityScreen::Step(int mode, int ev)   // 0x40a140 (CItemsMachine's transitions)
{
	GameState *g = Game();
	if (mode == 1) g_cityLog.push_back("citysum1 (PORT: the diagnostic sum is not computed)");
	switch (ev) {
	case 1:
		return 1;
	case 2: {
		CompositeSprite &sp = m_puzzleSpr[std::max(0, std::min(9, m_curPuzzle))];
		sp.ResetClock();
		sp.SetFrame(0);
		float x, y;
		sp.GetPosition(&x, &y);
		RECT rc{(int)x, (int)y, (int)(x + 60.0f), (int)(y + 60.0f)};
		m_tAnim = timeGetTime();
		InvalidateRect(m_hWnd, &rc, 0);
		Music_PlaySound(0xc8);
		return 1;
	}
	case 3: {
		m_8c8 = 0;
		m_8cc = timeGetTime();
		RECT rc = CounterRect(*this, 0, m_cntSolved);
		if (m_bonusChanged) StartRewardFlyout(m_curPuzzle, true);   // 0x406a40 (PORT13)
		m_tAnim = timeGetTime();
		InvalidateRect(m_hWnd, &rc, 0);
		Music_PlaySound(0xc9);
		return 1;
	}
	case 4:
		m_8c8 = 0;
		m_8cc = timeGetTime();
		return 1;
	case 5: case 6:
		m_8d8 = 0;
		m_8dc = timeGetTime();
		StartRewardFlyout_b(m_curPuzzle, ev == 6);   // 0x406c60 (PORT13)
		if (ev == 5) Music_PlaySound(0xcb);
		return 1;
	case 7:
		m_8d8 = 0;
		m_8dc = timeGetTime();
		return 1;
	case 8:
		if (g && g->m_helpHint && !m_msgShown) {
			g->m_helpHint = 0;
			g->m_bDirty = 1;
			m_helpTopic = "hint";
			g_cityLog.push_back("message help hint");
			int r = ShowMessageMedia("help\\message.m20", m_helpTopic, 0, (int)0xfeedbeef);   // 0x4f6ec0 (PORT13)
			if (r == (int)0xfeedbeef) { g->m_helpHint = 1; g->m_bDirty = 1; }
		}
		return -1;   // (falls into case 0xd in the original)
	case 0xd:
		return -1;
	case 9: case 10:
		m_8d0 = 0;
		m_8d4 = timeGetTime();
		StartRewardFlyout(m_curPuzzle, ev == 10);   // 0x406a40 (PORT13)
		if (ev == 9) Music_PlaySound(0xca);
		return 1;
	case 0xb:
		m_8d0 = 0;
		m_8d4 = timeGetTime();
		return 1;
	case 0xc:
		if (g && g->m_helpFree && !m_msgShown) {
			g->m_helpFree = 0;
			g->m_bDirty = 1;
			m_helpTopic = "free";
			g_cityLog.push_back("message help free");
			int r = ShowMessageMedia("help\\message.m20", m_helpTopic, 0, (int)0xfeedbeef);   // 0x4f6ec0 (PORT13)
			if (r == (int)0xfeedbeef) { g->m_helpFree = 1; g->m_bDirty = 1; }
		}
		return -1;
	case 0xe:
		g_cityLog.push_back("citysum2");
		SetTitleWipe(true);
		return 1;
	case 0x10: {
		Music_PlaySound(0xd4);
		if (CScreenObject *b = Obj((unsigned)(m_7d8 + 0x3a8c + (g ? g->m_nLevel : 1) * 10))) {
			RECT rc = *b->GetRect();
			m_tAnim = timeGetTime();
			InvalidateRect(m_hWnd, &rc, 0);
		}
		return 1;
	}
	case 0x11:
		m_pieceFound = false;
		if (m_7d8 <= 5) ShowBonusPanel(m_7d8);
		if (m_animating) {
			AddObject(0xff);
			// PORT15 (docs/PORT_M15.md job 3d): the LABEL 2 pixels down (0x40a980 adds to +0x2a4 / +0x2a8, CButton::txt), not the
			// caption (+0x2b4): the Continue label of the piece story box was 2 pixels high (k06_after / k06_city1, 335 px)
			if (CButton *b = Btn(0xff)) b->MoveText(0, 2);
		}
		return -1;
	case 0x12: {
		m_808 = true;
		if (CScreenObject *b = Obj(0x206)) {
			RECT rc = *b->GetRect();
			InvalidateRect(m_hWnd, &rc, 0);
		}
		m_7e0 = kPerLevel[std::max(0, std::min(6, (g ? g->m_nLevel : 1) - 1))];
		g_cityLog.push_back("citysum2 4");
		Music_Prop(0x43bf10, (g ? g->m_nLevel : 1) - 1, -1000 - ((g ? g->m_nLevel : 1) - 1));   // f_0043bf10(level - 1): the level-end music (PORT: recorded)
		return -1;
	}
	case 0x13:
		m_pieceFound = false;
		UpdateFaceButtons();
		m_7e0 = m_lowMemory ? 3000 : 0x640;
		return -1;
	case 0xf: {
		m_spr6dc.SetFrame(0);
		m_spr6dc.ResetClock();
		m_tAnim = timeGetTime();
		Rect sr = m_spr6dc.GetRect();   // PORT13: the sprite's rectangle, as 0x40a140 (was the whole window)
		RECT rr{sr.left, sr.top, sr.right, sr.bottom};
		InvalidateRect(m_hWnd, &rr, 0);
		Music_PlaySound(0xd5);
		return 1;
	}
	case 0x14:
		ShowSubtitle(true);
		Music_SetLocation((g ? g->m_ed8 : 0) + 500);
		return -1;
	case 0x15:
		if (!m_lowMemory) {
			if (CScreenObject *b = Obj((unsigned)(m_curPuzzle + 0x1f8))) {
				RECT rc = *b->GetRect();
				float x = (float)((rc.right - rc.left) >> 1) + rc.left - 32.0f;
				float y = (float)((rc.bottom - rc.top) >> 1) + rc.top - 32.0f;
				m_spr60c.SetFrame(0);
				m_spr60c.SetPosition(x, y);
				m_spr60c.ResetClock();
				m_tAnim = timeGetTime();
				InvalidateRect(m_hWnd, &rc, 0);
			}
		}
		return 1;
	case 0x16:
		m_tDelay = timeGetTime() + (uint32_t)m_7e0;
		return 1;
	case 0x17:
		if (!m_805) {
			SetDisabled(Btn(0x32), false);
			SetDisabled(Btn(0x34), false);
			SetDisabled(Btn(0x36), false);
		}
		m_pieceFound = false;
		UpdateFaceButtons();
		return -1;
	default:
		return 0;
	}
}

void CCityScreen::UpdateProgress()   // 0x40b1f0: the level's chain of cities: how many have their piece (map de8)
{
	GameState *g = Game();
	int n = 0, base = g->m_nLevel * 10000;
	static const int chain[7][5] = {{2100, 600, 1600, 2200, 1000}, {2700, 2400, 1400, 2500, 1300}, {2300, 200, 1200, 1100, 1500},
		{900, 1900, 700, 3100, 2900}, {1800, 500, 3200, 300, 3000}, {100, 800, 3300, 2800, 2000}, {2600, 1700, 400, 3500, 3400}};
	if (g->m_nLevel >= 1 && g->m_nLevel <= 7)
		for (int k : chain[g->m_nLevel - 1]) n += MapHas(g->m_mapDE8, (uint32_t)(base + k));
	for (int i = 1; i <= 5; i++) m_faceState[i - 1] = i <= n ? 2 : (i == n + 1 ? 1 : 0);
	m_7d8 = 1;
	for (int i = 0; i < 5; i++)
		if (m_faceState[i] == 2) m_7d8++;
}

void CCityScreen::UpdateSolvedCounter() { if (CText *l = Txt(0x1f5)) l->SetText(std::to_string(Game()->m_ee4)); }      // 0x407c00
void CCityScreen::UpdateFreePuzzleCounter() { if (CText *l = Txt(0x1f7)) l->SetText(std::to_string(Game()->m_ee8)); }  // 0x407cb0
void CCityScreen::UpdateHintCounter() { if (CText *l = Txt(0x1f6)) l->SetText(std::to_string(Game()->m_nHints)); }     // 0x407d60

void CCityScreen::AnimateCounterBlink()   // 0x407e10 (partial row)
{
	int s = m_items.m_state;
	auto blink = [&](Surface &icon, int k, uint32_t &clock, int &count, uint32_t period, int end, unsigned sound, bool fromPop1) {
		RECT rc = CounterRect(*this, k, icon);
		if (timeGetTime() - clock > period) {
			clock = timeGetTime();
			count++;
			InvalidateRect(TheApp().mainWnd, &rc, 0);
		}
		if (count & 1) {
			m_surf90.BitBlt(rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top, &icon, 0, 0, kRopSrcCopy);
			InvalidateRect(TheApp().mainWnd, &rc, 0);
		}
		if (count == end) {
			if (sound) Music_PlaySound(sound);
			UpdateSolvedCounter();
			UpdateFreePuzzleCounter();
			UpdateHintCounter();
			(void)fromPop1;
			int c = m_items.Pop();
			if (c >= 0) m_items.Push(c);
		}
	};
	if (s == 4) blink(m_cntSolved, 0, m_8cc, m_8c8, 0x7d, 0xc, (!m_pieceFound || !m_lowMemory) ? 0xcd : 0, true);
	else if (s == 0xb) blink(m_cntFree, 2, m_8d4, m_8d0, 0xfa, 6, 0xce, true);
	else if (s == 7) blink(m_cntHint, 1, m_8dc, m_8d8, 0xfa, 6, 0xcf, false);
}

// PORT13: the reward fly-outs (partial rows; the text of src_tu/tu001_cityscreen.cpp FX10, whose rows ran as our text in BLD12's A/B
// up to spot 5 with no difference). The token (0x406a40: the Free Puzzle counter 572.bmp at 0x21,0x1ee, sprite +0x53c "wcloop") or the
// hint (0x406c60: the hint counter 571.bmp at 0x21,0x1d2, sprite +0x4d4 "hintloop") starts at the solved puzzle button's centre
// minus (17, 19) (exe floats 0x58613c / 0x586138) and, with `fly`, moves to the counter's centre minus the same at 266.66666 pixels per
// second (0x58603c): m_8c4 = the flight's seconds; without, it stays for 1 s (Tick 0x406e80 plays it for m_8c4 s).
namespace {
const float kFlyX = 17.0f, kFlyY = 19.0f, kFlySpeed = 266.66666f;   // exe 0x58613c, 0x586138, 0x58603c
}
static void Flyout(CCityScreen *s, int slot, bool fly, Surface &counter, int k, int &count, uint32_t &clock, CompositeSprite &spr)
{
	count = 0;
	clock = timeGetTime();
	RECT r = CounterRect(*s, k, counter);
	InvalidateRect(s->m_hWnd, &r, 0);
	float dx = (float)((r.right + r.left) / 2) - kFlyX, dy = (float)((r.bottom + r.top) / 2) - kFlyY;
	CScreenObject *b = FW().objects.count((unsigned)(slot + 0x1f8)) ? FW().objects[(unsigned)(slot + 0x1f8)].get() : nullptr;
	r = b ? *b->GetRect() : RECT{};   // PORT: the original's operator[] made an empty entry for a missing button (not reached)
	float cx = (float)((r.right + r.left) / 2) - kFlyX, cy = (float)((r.top + r.bottom) / 2) - kFlyY;
	if (fly) {
		dx -= cx;
		dy -= cy;
		float len = (float)std::sqrt(dx * dx + dy * dy);
		if (len != 0.0f) { dx /= len; dy /= len; }   // V2f::scale_d360 0x40d360 (divides when not 0)
		dx = kFlySpeed * dx;
		dy = kFlySpeed * dy;
		s->m_8c4 = len / kFlySpeed;
	} else {
		dx = dy = 0.0f;
		s->m_8c4 = 1.0f;
	}
	spr.SetPosition(cx, cy);
	spr.SetVelocity(dx, dy);
	spr.ResetClock();
	s->m_tAnim = timeGetTime();
	InvalidateRect(s->m_hWnd, &r, 0);
}
void CCityScreen::StartRewardFlyout(int slot, bool fly)   // 0x406a40
{
	if (evlog::On()) evlog::FlyoutCall(0x406a40, slot, fly, this, {m_spr53c.x, m_spr53c.y, m_spr53c.vx, m_spr53c.vy});   // PORT14: the entry (EVENT_LOG v5)
	Flyout(this, slot, fly, m_cntFree, 2, m_8d0, m_8d4, m_spr53c);
}
void CCityScreen::StartRewardFlyout_b(int slot, bool fly)   // 0x406c60
{
	if (evlog::On()) evlog::FlyoutCall(0x406c60, slot, fly, this, {m_spr4d4.x, m_spr4d4.y, m_spr4d4.vx, m_spr4d4.vy});   // PORT14: the entry (EVENT_LOG v5)
	Flyout(this, slot, fly, m_cntHint, 1, m_8d8, m_8dc, m_spr4d4);
}

void CCityScreen::StartPuzzle(int d)   // 0x406130 (command 0x1f8 of the ten puzzle buttons; d = the button's id)
{
	GameState *g = Game();
	RandomGlobals &rg = RandomG();
	LevelTables &t = Levels();
	m_lastResult = -1;
	uint32_t lvl = (uint32_t)g->m_nLevel * 10000, grp = lvl + (uint32_t)g->m_ed8 * 100, id = grp + (uint32_t)d - 0x1f7;
	int type = t.puzzles[id].c;
	if (!MapHas(g->m_mapE28, (uint32_t)type)) {   // a type not played yet: the lesson offered (0x3f7)
		uint32_t next = (uint32_t)type + 1;
		if (t.puzzles[next].c != -1) {
			m_msgShown = true;
			if (ShowMessageId(0x3f7, 4, (int)0xfeedbeef) == 6) {
				std::string s = t.levels[0].b + "\\";
				if (!t.groups[0].b.empty()) s += t.groups[0].b + "\\";
				s += t.puzzles[next].b;
				rg.reqKey = t.puzzles[id].c;
				rg.reqPath = s;
				rg.reqGroup = t.puzzles[id].c;
				rg.reqId = (int)id;   // g_005baeac (PORT13: the practice frame's Continue starts this puzzle)
				rg.reqFlag = 2;       // g_005bae98
				PG().log.push_back("practice from city " + std::to_string(id));
				m_lastPuzzleId = (int)id;
				GotoScreen(0x44d, true, 0);
				return;
			}
		}
	}
	m_lastPuzzleId = (int)id;
	std::string s = t.levels[lvl].b + "\\" + t.groups[grp].b + "\\" + t.puzzles[id].b;
	if (t.puzzles[id].d) {   // the par time (0x40b with the h:mm:ss of the record's seconds)
		double v = t.puzzles[id].d;
		unsigned h = (unsigned)std::floor(v * (1.0 / 3600));
		v = v - h * 3600.0;
		unsigned m = (unsigned)std::floor(v * (1.0 / 60));
		v = v - m * 60.0;
		unsigned sec = (unsigned)std::floor(v);
		char tb[32];
		std::snprintf(tb, sizeof tb, "%u:%02u:%02u", h & 0xffff, m & 0xffff, sec & 0xffff);
		std::string fmt = LangString(0x40b), msg;
		size_t p = fmt.find("%s");
		msg = p == std::string::npos ? fmt : fmt.substr(0, p) + tb + fmt.substr(p + 2);
		g_cityLog.push_back("par time " + std::string(tb));
		if (SoundSink *k = GetSoundSink()) k->SetProperty(kSoundChallenge, -1);   // SND1: 0x43c0f0
		ShowMessageText(msg, 0, (int)0xfeedbeef);
	}
	rg.reqKey = (int)id;
	rg.reqPath = s;
	rg.reqGroup = t.puzzles[id].c;
	GotoScreen(PuzzleTypeOf(t.puzzles[id].c).id, true, 0);
}

void CCityScreen::Cmd599_ShowBonusPanel(int) { if (!m_animating) ShowBonusPanel(0); }   // 0x4037a0
void CCityScreen::Cmd518_PlaySound(int) { Music_PlaySound(0xd2); }                       // 0x4037c0

void CCityScreen::Cmd519_StartCityPuzzle(int cmd)   // 0x4037d0
{
	if (cmd < 15000 || cmd > 0x3afc) {
		SetTitleWipe(!m_facesOn);
		InvalidateRect(TheApp().mainWnd, nullptr, 0);
		return;
	}
	int sub = (cmd - 15000) % 10 + 1;
	if (sub == 5 && m_faceState[4] == 2) {   // the level's workshop puzzle
		GameState *g = Game();
		LevelTables &t = Levels();
		uint32_t id = (uint32_t)g->m_nLevel * 10000;
		std::string path = t.levels[id].b + "\\";
		if (!t.groups[id].b.empty()) path += t.groups[id].b + "\\";
		id += (uint32_t)(g->m_nLevel >= 1 && g->m_nLevel <= 7 ? g->m_ea0[g->m_nLevel - 1] : 0);   // m_puzzleNo[level] (+0xe9c + 4 level)
		path += t.puzzles[id].b;
		RandomG().reqPath = path;
		RandomG().reqGroup = t.puzzles[id].c;
		RandomG().reqKey = (int)id;
		GotoScreen(0x44e, true, 0);
	} else {
		ShowBonusPanel(sub);
	}
}

void CCityScreen::EnableMenuButtons()   // 0x404cd0 (command 0xff)
{
	RemoveObject(0xff);
	for (unsigned id : {0x32u, 0x34u, 0x36u})
		if (CButton *b = Btn(id)) {
			b->f2dd = false;
			if (b->m_bShown) b->Invalidate();
		}
	GoBack(1);
}

} // namespace pb
