// puzzle_host.cpp -- M8: the puzzle host (pb/puzzle.h): CRubikNotify (TU 15 / 16h), the panel root, the progress box (TU 112),
// CBasePuzzle (TU 37), the launcher (TU 16), the timer display (TU 30), the frame screens (TU 22) and the frame commands (TU 6,
// 0x427150). Every function names the address it mirrors; "PORT:" marks a deviation.
#include "pb/puzzle.h"
#include "pb/wide_frames.h"
#include "pb/media.h"
#include "pb/rotascope.h"
#include "pb/focuspoint.h"
#include "pb/overlap.h"
#include "pb/lambchops.h"
#include "pb/imagehole.h"
// PORT-FF begin (M29)
#include "pb/findfill.h"
// PORT-FF end
#include "pb/jessestrips.h"   // ---- LANE JS (PORT-JS, M31): one line
// PORT-OL begin
#include "pb/outerlayer.h"
// PORT-OL end
// LANELB (PORT-LB, M32 Lens Bender) start
#include "pb/lensbender.h"
// LANELB end
// LANE IL (PORT-IL, M33) BEGIN
#include "pb/interlock.h"
// LANE IL (PORT-IL, M33) END
#include "pb/evlog.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <stdexcept>

namespace pb {

using namespace pbwin;

PlayGlobals &PG()
{
	static PlayGlobals g;
	return g;
}

const PuzzleType &PuzzleTypeOf(int index)   // g_005bac50 (StaticInit_PuzzleTypeTable 0x426030, the exe's literals)
{
	static const PuzzleType t[12] = {
		{"IMG", "Image Hole", 2000}, {"FPN", "Focal Point", 3000}, {"RTT", "Rotoscope", 4000}, {"OVER", "Overlapse", 5000},
		{"3DSkin", "3D Skin", 6000}, {"alias", "alias", 7000}, {"JES", "Jesse Strips", 8000}, {"alias", "alias", 9000},
		{"SLICE", "Lamb Chops", 10000}, {"BGL", "Bumpy Glass", 11000}, {"Trigrams", "Trigrams", 12000}, {"FNF", "Find & Fill", 13000},
	};
	return t[index < 0 || index > 11 ? 0 : index];
}

namespace {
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
CPuzzleScreen *CurPuzzleScreen() { return dynamic_cast<CPuzzleScreen *>(FW().Current()); }
GameState *Game() { return TheApp().game.get(); }
void BtnEnable(unsigned id) { if (CButton *b = Btn(id)) b->Enable(); }
void BtnDisable(unsigned id) { if (CButton *b = Btn(id)) b->Disable(); }
void BtnSetDisabled(unsigned id, bool d) { if (d) BtnDisable(id); else BtnEnable(id); }   // SetDisabled 0x42faf0
void SetOverlayText(CButton *b, const std::string &s)   // CButton::SetOverlayText 0x425830: the label drawn on the face
{
	if (!b) return;
	b->m_label = s;
	if (b->m_bShown) b->Invalidate();
}
void MoveLabel(CButton *b, int dx, int dy)   // the inline Move of 0x435810 (m_pos: where the caption / label is drawn)
{
	if (!b) return;
	b->m_pos.x += dx;
	b->m_pos.y += dy;
	if (b->m_bShown) b->Invalidate();
}
void MoveText(CButton *b, int dx, int dy)   // CButton::MoveText (inline): the label position inside the face
{
	if (!b) return;
	b->txt.x += dx;
	b->txt.y += dy;
	if (b->m_bShown) b->Invalidate();
}
// a code-made object (f_004fbf60 / f_004fc140) put into the registry and added to the current screen (CScreen::AddObject)
bool AddToCurrent(unsigned key, std::unique_ptr<CScreenObject> o)
{
	ScreenFramework &f = FW();
	f.objects[key] = std::move(o);
	CScreen *s = f.Current();
	if (!s || !s->AddObject((int)key)) {
		f.objects.erase(key);   // f_004fbe40
		return false;
	}
	return true;
}
bool MakeButton(int mode, int key, const std::vector<std::string> &faces, const RECT &r, Directory *dir)   // the slots 25 / 27
{
	std::unique_ptr<CButton> b(new CButton);   // CButton(mode, key, rc, def, e) 0x4ff6d0 (tu118): colour 0x64b0f8
	b->m_nId = key;
	b->m_rc = r;
	b->f20 = dir;
	b->m_def.labelId = 0;
	b->m_def.f124 = (uint32_t)key;
	for (size_t k = 0; k < faces.size() && k < 5; k++) std::strncpy((char *)b->m_def.faces[k], faces[k].c_str(), 0x19);
	b->m_def.cmd = 0xe;
	b->m_mode = (uint32_t)mode;
	b->m_textColor = 0x64b0f8;
	return AddToCurrent((unsigned)key, std::move(b));
}
} // namespace

// ================================================================ CRubikNotify
CRubikNotify &Host()
{
	static CRubikNotify h;
	return h;
}

void CRubikNotify::RequestQuit() { PostMessageA(TheApp().mainWnd, WM_CLOSE, 0, 0); }   // 0x424ae0
int CRubikNotify::GetPauseCount() { return PG().pause; }                                // 0x424ac0
bool CRubikNotify::IsSoundOn() { return PG().sound; }
bool CRubikNotify::IsMusicOn() { return PG().music; }
bool CRubikNotify::IsAudioAvailable() { return PG().audio; }
bool CRubikNotify::IsTimerEnabled() { return PG().timerOption; }

// PORT25 (docs/PORT_M25.md job 0 a): App::PauseStopwatches 0x444610 / ResumeStopwatches 0x444630 (tu031), the calls of every modal loop
// (pb/ui.h). Before M25 the port's modal loops did not pause them ("the stopwatches come with M8", never added): a box opened while a
// puzzle ran without its own pause (the quit question, the Free Puzzle's question) counted into the puzzle's time; found by the saved
// player record (tools/BLD5/plyrecord.py: evt_sl_save's attempt time D98 port 61.45 s / exe 60.40 s, the quit question's 1.05 s).
void PauseStopwatches()   // 0x444610
{
	PG().watch.Pause(true);
	PG().frame.Pause(true);
}

void ResumeStopwatches()   // 0x444630
{
	PG().watch.Pause(false);
	PG().frame.Pause(false);
}

void CRubikNotify::PauseTimers()   // 0x424860
{
	PG().watch.Pause(true);
	PG().frame.Pause(true);
}

void CRubikNotify::ResumeTimers()   // 0x424880
{
	PG().watch.Pause(false);
	PG().frame.Pause(false);
}

void CRubikNotify::Pause()   // 0x4248a0
{
	PlayGlobals &g = PG();
	if (g.pause == 0) {
		if (!g.puzzle) return;
		if (CPuzzleScreen *s = CurPuzzleScreen()) s->DisableHelpers();
		g.puzzle->OnPause();
		InvalidateRect(TheApp().mainWnd, nullptr, 0);
		InvalidateRect(g.puzzle->m_hwndPuzzle, nullptr, 0);
		g.watch.Pause(true);
		g.frame.Pause(true);
		if (CButton *b = Btn(0x12f)) b->SetHover(true);
	}
	if (g.puzzle) {
		int n = g.pause + 1;
		g.pause = n < 0 ? 0 : n > 0x7ffffffd ? 0x7ffffffd : n;
	}
}

void CRubikNotify::Resume()   // 0x4249b0
{
	PlayGlobals &g = PG();
	if (g.puzzle) {
		int n = g.pause - 1;
		g.pause = n < 0 ? 0 : n > 0x7ffffffd ? 0x7ffffffd : n;
	}
	if (g.pause == 0 && g.puzzle) {
		if (CPuzzleScreen *s = CurPuzzleScreen()) s->EnableHelpers();
		g.puzzle->OnResume();
		InvalidateRect(TheApp().mainWnd, nullptr, 0);
		InvalidateRect(g.puzzle->m_hwndPuzzle, nullptr, 0);
		g.watch.Pause(false);
		g.frame.Pause(false);
		if (CButton *b = Btn(0x12f)) b->SetHover(false);
	}
}

bool CRubikNotify::NotifyFinish()   // 0x424c90
{
	CPuzzleScreen *s = CurPuzzleScreen();
	return s ? s->Finish(m_result) : false;   // PORT: the original's dynamic_cast result was not checked
}

bool CRubikNotify::SetMode(int mode)   // 0x424b10
{
	if (mode != 1) {
		PG().watch.Stop();
		UpdateTimerDisplay();
	}
	BtnDisable(0x34);
	BtnDisable(0x36);
	BtnDisable(0x32);
	m_result = mode;
	PG().log.push_back("SetMode " + std::to_string(mode));
	return true;
}

bool CRubikNotify::AddToggleButton(int key, const std::vector<std::string> &faces, const RECT &r, Directory *dir)   // 0x424eb0
{
	return MakeButton(2, key, faces, r, dir);
}

bool CRubikNotify::AddPushButton(int key, const std::vector<std::string> &faces, const RECT &r, Directory *dir)   // 0x425030
{
	return MakeButton(1, key, faces, r, dir);
}

bool CRubikNotify::AddRadioGroup(int key, const std::vector<std::string> &faces, const std::vector<int> &group, const RECT &r, Directory *dir)   // 0x424cf0
{
	std::unique_ptr<CButton> b(new CButton);   // f_004fbf60(3, key, r, d, e): CButton(3, ...) with d.group = the group's ids
	b->m_nId = key;
	b->m_rc = r;
	b->f20 = dir;
	b->m_def.labelId = 0;
	b->m_def.f124 = (uint32_t)key;
	for (size_t k = 0; k < faces.size() && k < 5; k++) std::strncpy((char *)b->m_def.faces[k], faces[k].c_str(), 0x19);
	for (size_t j = 0; j < group.size() && j < 15; j++) b->m_def.group[j] = (uint32_t)group[j];
	b->m_def.cmd = 0xe;
	b->m_mode = 3;
	b->m_textColor = 0x64b0f8;
	return AddToCurrent((unsigned)key, std::move(b));
}

bool CRubikNotify::AddBitmapObject(int key, const std::string &name, const RECT &r, Directory *dir)   // 0x425370
{
	std::unique_ptr<CBitmap> b(new CBitmap);   // f_004fc050 -> CBitmap(key, r, name, src, 0) 0x503680
	b->m_nId = key;
	b->m_rc = r;
	b->f20 = dir;
	std::strncpy(b->m_name, name.c_str(), 0x19);
	b->m_command = 0;
	return AddToCurrent((unsigned)key, std::move(b));
}

bool CRubikNotify::AddText(int key, const std::string &text, const std::string &font, int height, int align, uint32_t color,
	const RECT &r)   // 0x4251b0 -> f_004fc140 (CText 0x4fe660)
{
	TextStyle st;
	st.textId = 0;
	st.fontHeight = height;
	st.align = (uint32_t)(align >= 0 && align <= 2 ? align : 0);
	st.f3c = 0;
	st.color = color;
	std::strncpy(st.face, font.c_str(), 0x19);
	return AddToCurrent((unsigned)key, std::unique_ptr<CScreenObject>(new CText(key, r, st, text, 0)));
}

bool CRubikNotify::SetText(int key, const std::string &s)   // 0x4252c0
{
	CText *t = Txt((unsigned)key);
	return t && t->SetText(s);
}

bool CRubikNotify::RemoveObject(int key)   // 0x425310
{
	ScreenFramework &f = FW();
	CScreen *s = f.Current();
	if (s && !s->RemoveObject(key)) return false;
	f.objects.erase((unsigned)key);   // f_004fbe40
	return true;
}

void CRubikNotify::SetPuzzleSetting(int key, int value)   // 0x425a90
{
	if (GameState *g = Game()) {
		g->m_mapDC8[(uint32_t)key] = value;
		g->m_bDirty = 1;
	}
}

int CRubikNotify::GetPuzzleSetting(int key)   // 0x4259f0 (equivalent row)
{
	GameState *g = Game();
	if (!g) return 0;
	auto it = g->m_mapDC8.find((uint32_t)key);
	return it == g->m_mapDC8.end() ? 0 : it->second;
}

void CRubikNotify::SetPuzzleTypeFlag(bool on)   // 0x425f50
{
	if (GameState *g = Game()) {
		g->m_mapD88[(uint32_t)CurPuzzleTypeKey()] = on;
		g->m_bDirty = 1;
	}
}

bool CRubikNotify::GetPuzzleTypeFlag()   // 0x425ee0
{
	GameState *g = Game();
	if (!g) return false;
	auto it = g->m_mapD88.find((uint32_t)CurPuzzleTypeKey());
	return it != g->m_mapD88.end() && it->second;
}

void CRubikNotify::AfterHintUsed(bool used)   // 0x4254c0
{
	CButton *w = Btn(0x133);
	if (w) w->SetHover(false);
	GameState *gs = Game();
	if (used && gs) {
		gs->m_nHints = gs->m_nHints - 1;
		gs->m_mapE58[(uint32_t)RandomG().reqKey] = 1;
		gs->m_bDirty = 1;
	}
	PG().hintShown = false;
	int hints = gs ? gs->m_nHints : 0;
	if (hints) BtnEnable(0x133); else BtnDisable(0x133);
	char s[16];
	std::snprintf(s, sizeof s, "%03d", hints);
	SetOverlayText(w, s);
	BtnEnable(0x130);
	if (PG().mode == 2 || PG().mode == 4) {
		if (gs && gs->m_ee8) BtnEnable(0x132); else BtnDisable(0x132);
	}
	PG().log.push_back(std::string("AfterHintUsed ") + (used ? "1" : "0"));
}

int CRubikNotify::GetMusicLevel()   // 0x4246b0
{
	GameState *g = Game();
	int level = g ? g->m_nLevel : 0;
	switch (PG().mode) {
	case 1: return 8;
	case 2: case 4: return level;
	case 3: case 5: return 0;
	}
	return level;
}

// ================================================================ the panel root (TU 102 MVC band)
void CMainPanel::Draw(Surface *dc, const RECT *clip)   // 0x5740d0: copy the background, then the children (none)
{
	RECT r = *clip;
	dc->BitBlt(r.left, r.top, r.right - r.left, r.bottom - r.top, &m_back, clip->left, clip->top, kRopSrcCopy);
}

void CMainPanel::Invalidate(const RECT *r)   // 0x573b60
{
	RECT rc{0, 0, m_rc.right - m_rc.left, m_rc.bottom - m_rc.top};
	if (r) rc = *r;
	Draw(m_work, &rc);
	InvalidateRect(m_wnd, &rc, 0);
}

int CMainPanel::HandleMsg(MSG *m, char *f)   // 0x574130: mouse -> MouseMsg (no children: *f = 1, 0); keys -> the focus (none)
{
	if (m->message >= 0x200 && m->message <= 0x209) *f = 1;
	return 0;
}

// ================================================================ CProgressDialog (TU 112)
HWND CProgressDialog::Create(RECT)   // 0x4f6970
{
	char used[13] = {1};
	f11 = false;
	for (int k = 0; k < 12; k++) {
		int r = std::rand() % 13, j;
		for (j = r; j < 13; j++)
			if (!used[j]) { used[j] = 1; m_order[k] = j; break; }
		if (j == 13)
			for (j = 0; j < r; j++)
				if (!used[j]) { used[j] = 1; m_order[k] = j; break; }
	}
	m_title = LangString(0x403);
	m_font = MakeFontFromStrings(0x1f, 0x22, 0x23, 0x24, -17);
	Directory *dir = FW().ScreensDir();
	m_art.Load("LoadArt.png", dir, 0, 0, 1);
	m_art.SetBitDepth(16);
	m_artMask.Load("LoadArta.png", dir, 0, 0, 1);
	HWND hw = CScrDialog::Create(RECT{0, 0, 300, 220});
	if (hw) {
		ShowWindow(hw, SW_SHOW);
		SetWindowPos(hw, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
	}
	return hw;
}

bool CProgressDialog::Destroy()   // 0x4f6be0
{
	if (m_font) DeleteObject(m_font);
	m_font = nullptr;
	m_art.Destroy();
	m_artMask.Destroy();
	return CScrDialog::Destroy();
}

void CProgressDialog::SetProgress(int percent)   // 0x4f6c10
{
	m_percent = percent;
	m14.BitBlt(0, 0, 300, 220, &m_art, 0, 0, kRopSrcCopy);
	int n = (m_percent * 12) / 95;
	if (n > 13) n = 12;
	for (int i = 0; i < n && i < 12; i++) m14.AlphaBlend(0, 0, 300, 220, &m_art, &m_artMask, 0, m_order[i] * 220, -1, -1);
	HDC hdc = CreateSurfaceDC(m14);
	SetTextAlign(hdc, TA_CENTER | TA_BASELINE);
	SetTextColor(hdc, 0x588eb6);
	SetBkColor(hdc, 0);
	SetBkMode(hdc, TRANSPARENT);
	HGDIOBJ old = SelectObject(hdc, (HGDIOBJ)m_font);
	TextOutA(hdc, 154, 20, m_title.data(), (int)m_title.size());
	SetTextColor(hdc, 0);
	TextOutA(hdc, 155, 21, m_title.data(), (int)m_title.size());
	SelectObject(hdc, old);
	if (m_hWnd) {
		HDC wdc = GetDC(m_hWnd);
		BitBlt(wdc, 0, 0, m14.Width(), m14.Height(), hdc, 0, 0, kRopSrcCopy);
		ReleaseDC(m_hWnd, wdc);
	}
	DeleteDC(hdc);
}

// ================================================================ CBasePuzzle (TU 37)
int g_puzzleWindows = 0;   // g_005bb488

CBasePuzzle::CBasePuzzle(CRubikNotify *host, Directory *dirPuzzle, Directory *dirType)   // 0x46ebb0
	: m_dirPuzzle(dirPuzzle), m_dirType(dirType), m_host(host)
{
}

CBasePuzzle::~CBasePuzzle()
{
	if (!m_tornDown) TeardownBase();
}

void CBasePuzzle::EndNow()   // PORT (puzzle.h): what `delete puzzle` does in the exe, the block kept
{
	if (m_tornDown) return;
	Teardown();
	TeardownBase();
	m_tornDown = true;
}

void CBasePuzzle::TeardownBase()   // the destructor 0x46ee00
{
	m_tipText.clear();
	if (m_fontTip) DeleteObject(m_fontTip);
	if (m_fontPrompt) DeleteObject(m_fontPrompt);
	if (m_fontBanner) DeleteObject(m_fontBanner);
	m_fontTip = m_fontPrompt = m_fontBanner = nullptr;
	if (m_hwndPuzzle) SetWindowLongA(m_hwndPuzzle, GWL_USERDATA, 0);
	m_hwndParent = nullptr;
	if (m_hwndPuzzle) DestroyWindow(m_hwndPuzzle);
	m_hwndPuzzle = nullptr;
	if (m_progress) DropDialogWindow(m_progress.get());   // PORT: a box still open (Start failed half way) is closed (no event)
	--g_puzzleWindows;
	if (g_puzzleWindows == 0) UnregisterClassA("BasePuzzleWindowClass", nullptr);
	m_work.Destroy();
	m_backdrop.Destroy();
}

HWND CBasePuzzle::Start(HINSTANCE inst, HWND parent)   // 0x46f020
{
	m_hwndParent = parent;
	m_hwndPuzzle = nullptr;
	m_hInstance = inst;
	m_waitCursor = LoadCursorA(nullptr, MAKEINTRESOURCEA(0x73));
	m_fontTip = MakeFontFromStrings(0x1f, 0x22, 0x23, 0x24, -LangInt(0x28));
	m_fontPrompt = MakeFontFromStrings(0x1f, 0x22, 0x23, 0x24, -18);
	m_fontBanner = MakeFontFromStrings(0x1f, 0x20, 0x23, 0x24, -40);
	m_textContinue = LangString(0x135);
	if (g_puzzleWindows == 0) {
		WNDCLASSA wc;
		wc.style = CS_DBLCLKS | CS_OWNDC;
		wc.lpfnWndProc = &PuzzleWndProc;
		wc.hInstance = m_hInstance;
		wc.hCursor = LoadCursorA(nullptr, MAKEINTRESOURCEA(0x6d));
		wc.hbrBackground = (HBRUSH)GetStockGdiObject(GRAY_BRUSH);
		wc.lpszClassName = "BasePuzzleWindowClass";
		if (!RegisterClassA(&wc)) throw std::runtime_error("unable to register puzzle object window class");
	}
	g_puzzleWindows++;
	char name[32];
	std::snprintf(name, sizeof name, "%d.png", m_host->GetMusicLevel() + 0x6a4);
	m_backdrop.Load(name, FW().ScreensDir(), 0, 0, 1);
	return nullptr;
}

LRESULT CBasePuzzle::HandleMsg(HWND h, UINT msg, WPARAM wp, LPARAM lp)   // 0x46f7e0
{
	if (msg != WM_ERASEBKGND) return DefWindowProcA(h, msg, wp, lp);
	return 1;
}

bool CBasePuzzle::CreateBackBuffer(int w, int h, int bpp)   // 0x46f810
{
	if (w == 0) w = 0x288;
	if (h == 0) h = 0x21c;
	if (bpp == 0) bpp = 0x10;
	return m_work.Create(w, h, bpp);
}

bool CBasePuzzle::CreatePuzzleWindow(int w, int h)   // 0x46f850
{
	int x = 0;
	if (w == 0) {
		w = 0x288;
		x = 0x4c;
	}
	if (h == 0) h = 0x21c;
	RECT rc{0, 0, w, h};
	AdjustWindowRectEx(&rc, 0x46000000, 0, 0);
	HWND hw = CreateWindowExA(0, "BasePuzzleWindowClass", "", 0x46000000, x, 0x2a, rc.right - rc.left, rc.bottom - rc.top,
		m_hwndParent, nullptr, m_hInstance, this);
	m_hwndPuzzle = hw;
	if (!hw) return false;
	SetWindowLongA(hw, GWL_USERDATA, (LONG_PTR)this);
	ShowWindow(m_hwndPuzzle, SW_SHOW);
	return true;
}

void CBasePuzzle::PaintBackdrop(Surface *dc)   // 0x46f940
{
	int w1 = m_backdrop.Width(), w2 = m_work.Width(), h1 = m_backdrop.Height(), h2 = m_work.Height();
	dc->BitBlt(0, 0, m_work.Width(), m_work.Height(), &m_backdrop, (w1 - w2) >> 1, (h1 - h2) >> 1, kRopSrcCopy);
}

void CBasePuzzle::PaintBackdropDC(HDC dc)   // 0x46f940 (the exe's form: the backdrop's DC BitBlt into DC at the back buffer's size)
{
	int w1 = m_backdrop.Width(), w2 = m_work.Width(), h1 = m_backdrop.Height(), h2 = m_work.Height();
	HDC src = CreateSurfaceDC(m_backdrop);
	BitBlt(dc, 0, 0, m_work.Width(), m_work.Height(), src, (w1 - w2) >> 1, (h1 - h2) >> 1, kRopSrcCopy);
	DeleteDC(src);
}

void CBasePuzzle::PaintOverlays(HDC hdc)   // 0x46f9c0 (partial row, proven equivalent)
{
	if (m_host->GetPauseCount()) return;
	if (m_showContinue) {
		RECT rc;
		GetClientRect(m_hwndPuzzle, &rc);
		SetTextAlign(hdc, TA_BASELINE | TA_CENTER);
		SetTextColor(hdc, 0x2d87e0);
		SetBkColor(hdc, 0);
		SetBkMode(hdc, TRANSPARENT);
		HGDIOBJ old = SelectObject(hdc, (HGDIOBJ)m_fontBanner);
		wideframes::EdgedText(hdc, (rc.right - rc.left) / 2, rc.bottom - rc.top - 5, m_textContinue.data(), (int)m_textContinue.size(), 0x2d87e0);
		SelectObject(hdc, old);
	}
	int lh = m_tipLayout.LineHeight();
	if (!m_tipText.empty() && timeGetTime() - m_tipStart > (uint32_t)m_tipDelay && !PG().menuOpen) {
		if (!m_tipShown) {
			m_tipShown = true;
			m_host->PauseTimers();
			std::string s = m_tipText;
			m_tipText.clear();
			ShowMessageText(s, 0, -1);
			m_tipText = s;
			m_host->ResumeTimers();
			RECT r{m_tipPos.x, m_tipPos.y - lh, m_tipPos.x + m_tipLayout.WrapWidth(), (lh + 4) * m_tipLayout.GetLineCount() + m_tipPos.y};
			InvalidateRect(m_hwndPuzzle, &r, 0);
		} else {
			SetTextColor(hdc, 0xc9e1f9);
			SetTextAlign(hdc, TA_BASELINE);
			SetBkColor(hdc, 0);
			SetBkMode(hdc, TRANSPARENT);
			HGDIOBJ old = SelectObject(hdc, (HGDIOBJ)m_fontTip);
			int y = m_tipPos.y;
			for (int i = 0; i < m_tipLayout.GetLineCount(); i++, y += lh + 4)
				if (m_tipLayout.GetLineLength(i) != 1)
					wideframes::EdgedText(hdc, m_tipPos.x, y, m_tipText.data() + m_tipLayout.GetLineStart(i), m_tipLayout.GetLineLength(i), 0xc9e1f9);
			SelectObject(hdc, old);
		}
	} else if (!m_tipText.empty()) {
		RECT r{m_tipPos.x, m_tipPos.y - lh, m_tipPos.x + m_tipLayout.WrapWidth(), (lh + 4) * m_tipLayout.GetLineCount() + m_tipPos.y};
		InvalidateRect(m_hwndPuzzle, &r, 0);
	}
	if (!m_promptText.empty()) {
		SetTextColor(hdc, 0xc9e1f9);
		SetTextAlign(hdc, TA_BASELINE);
		SetBkColor(hdc, 0);
		SetBkMode(hdc, TRANSPARENT);
		HGDIOBJ old = SelectObject(hdc, (HGDIOBJ)m_fontPrompt);
		int y = m_promptPos.y, plh = m_promptLayout.LineHeight();
		for (int i = 0; i < m_promptLayout.GetLineCount(); i++) {
			if (m_promptLayout.GetLineLength(i) != 1)
				wideframes::EdgedText(hdc, m_promptPos.x, y, m_promptText.data() + m_promptLayout.GetLineStart(i), m_promptLayout.GetLineLength(i), 0xc9e1f9);
			y += plh + 4;
		}
		SelectObject(hdc, old);
	}
}

void CBasePuzzle::ShowTip(const std::string &text, POINT pos, int width, int delay)   // 0x46ff10
{
	if (evlog::On())   // PORT26 (docs/EVENT_LOG.md v8): the `tip` line at the entry, every call (the hook's detour 0x46ff10)
		evlog::Emit("tip", 0x46ff10, std::to_string(delay) + " " + std::to_string(pos.x) + "," + std::to_string(pos.y) + " " + std::to_string(width) + " " +
			evlog::TipText(text));
	if (text == m_tipText) return;
	InvalidateRect(m_hwndPuzzle, &m_tipRect, 0);
	m_tipDelay = delay;
	m_tipText.clear();
	if (!text.empty() && delay == 0) {
		m_tipShown = true;
		m_host->PauseTimers();
		ShowMessageText(text, 0, -1);
		m_host->ResumeTimers();
	} else {
		m_tipShown = false;
	}
	m_tipStart = timeGetTime();
	m_tipText = text;
	m_tipPos = pos;
	m_tipLayout.SetFonts(m_fontTip, nullptr);
	m_tipLayout.SetText(m_tipText);
	HDC dc = CreateSurfaceDC(FW().back);
	m_tipLayout.Wrap(dc, width);
	DeleteDC(dc);
	int n = m_tipLayout.GetLineCount(), lh = m_tipLayout.LineHeight();
	m_tipRect = RECT{pos.x, pos.y - lh, pos.x + width, (lh + 4) * n + pos.y};
	if (g_wideScreens) m_tipRect = RECT{m_tipRect.left - 1, m_tipRect.top - 1, m_tipRect.right + 1, m_tipRect.bottom + 1};   // PORT (UIX4): its dark line
	InvalidateRect(m_hwndPuzzle, &m_tipRect, 0);
}

void CBasePuzzle::ShowPrompt(const std::string &text, POINT pos, int width)   // 0x4700a0
{
	if (evlog::On())   // PORT26 (docs/EVENT_LOG.md v8): the `tip` line at the entry, every call (the hook's detour 0x4700a0)
		evlog::Emit("tip", 0x4700a0, std::to_string(pos.x) + "," + std::to_string(pos.y) + " " + std::to_string(width) + " " + evlog::TipText(text));
	if (text == m_promptText) return;
	InvalidateRect(m_hwndPuzzle, &m_promptRect, 0);
	m_promptText.clear();
	if (!text.empty() && !m_host->GetPuzzleTypeFlag()) {   // the first prompt of a type is also shown as a message box
		m_host->PauseTimers();
		ShowMessageText(text, 0, -1);
		m_host->ResumeTimers();
		m_host->SetPuzzleTypeFlag(true);
	}
	m_promptText = text;
	m_promptPos = pos;
	m_promptLayout.SetFonts(m_fontPrompt, nullptr);
	m_promptLayout.SetText(m_promptText);
	HDC dc = CreateSurfaceDC(FW().back);
	m_promptLayout.Wrap(dc, width);
	DeleteDC(dc);
	int n = m_promptLayout.GetLineCount(), lh = m_promptLayout.LineHeight();
	m_promptRect = RECT{pos.x, pos.y - lh, pos.x + width, (lh + 4) * n + pos.y};
	if (g_wideScreens) m_promptRect = RECT{m_promptRect.left - 1, m_promptRect.top - 1, m_promptRect.right + 1, m_promptRect.bottom + 1};   // PORT (UIX4): its dark line
	InvalidateRect(m_hwndPuzzle, &m_promptRect, 0);
}

void CBasePuzzle::ShowMessage(const std::string &text, const std::string &)   // 0x470350
{
	// PORT27: the exe's own box (CMessageDialog(0x4b0, text, 0), OpenDialog, RunModal, delete): NOT MessageBox::ShowText 0x4f6e00, so no
	// sound 0x16 and no test of an open modal (found by evt_ih_strikes: the three-strike box; before M27 the port played 0x16 here)
	m_host->PauseTimers();
	std::unique_ptr<CMessageDialog> d(new CMessageDialog(0x4b0, text, 0, true));
	try {
		OpenDialog(d.get());
		RunModal(d.get());
	} catch (const std::exception &e) {
		FW().log.push_back(std::string("message box: ") + e.what());
	}
	if (d->m_hWnd) DropDialogWindow(d.get());   // PORT: a loop ended by WM_QUIT left the window
	d.reset();
	m_host->ResumeTimers();
}

HCURSOR CBasePuzzle::PushCursor(HCURSOR c)   // 0x46f480
{
	HCURSOR old = SetCursor(c);
	m_cursorStack.push(old);
	return old;
}

void CBasePuzzle::PopCursor()   // 0x46f630
{
	if (m_cursorStack.empty()) return;   // PORT: top() of an empty stack
	HCURSOR c = m_cursorStack.top();
	m_cursorStack.pop();
	if (c) SetCursor(c);
}

bool CBasePuzzle::OpenProgress()   // 0x470400
{
	if (m_noProgress) return false;
	PushCursor(m_waitCursor);
	m_progress.reset(new CProgressDialog(0x4b0));
	try {
		OpenDialog(m_progress.get());
	} catch (const std::exception &e) {   // PORT: the original let the exception end the game
		FW().log.push_back(std::string("progress box: ") + e.what());
	}
	return true;
}

void CBasePuzzle::SetProgress(int percent)   // 0x4704a0
{
	if (!m_noProgress && m_progress && m_progress->m_hWnd) m_progress->SetProgress(percent);
	PG().log.push_back("progress " + std::to_string(percent));
}

void CBasePuzzle::CloseProgress()   // 0x4704c0
{
	if (m_noProgress) return;
	if (m_progress) CloseDialog(m_progress.get());
	m_progress.reset();
	PopCursor();
}

LRESULT PuzzleWndProc(HWND h, UINT m, WPARAM w, LPARAM l)   // 0x470230
{
	switch (m) {
	case WM_CREATE:
		SetWindowLongA(h, GWL_USERDATA, (LONG_PTR)reinterpret_cast<const CREATESTRUCTA *>(l)->lpCreateParams);
		break;
	case WM_DESTROY:
		SetWindowLongA(h, GWL_USERDATA, 0);
		break;
	case WM_MOUSEMOVE: case WM_LBUTTONDOWN: case WM_LBUTTONUP:
	case WM_RBUTTONDOWN: case WM_RBUTTONUP: case WM_MBUTTONDOWN: case WM_MBUTTONUP:
		if (!FW().modal.empty() && FW().modal.back()) return 0;
		// fall through
	default:
		if (CBasePuzzle *p = (CBasePuzzle *)GetWindowLongA(h, GWL_USERDATA)) return p->HandleMsg(h, m, w, l);
		break;
	}
	return DefWindowProcA(h, m, w, l);
}

// ================================================================ the launcher (TU 16)
int CurPuzzleTypeKey()   // 0x427190
{
	if (PG().typeIndex == -1) return 0;
	return PuzzleTypeOf(PG().typeIndex).id;
}

bool LaunchPuzzle(int n, const std::string &name, bool lesson, bool p4)   // 0x4267e0
{
	PlayGlobals &g = PG();
	App &app = TheApp();
	Host().SetMode(1);
	BtnEnable(0x34);
	BtnEnable(0x36);
	BtnEnable(0x32);
	std::string path = name, file;
	Directory *dir;
	g.dirSub1.reset(new MultiDirectory);
	g.dirSub2.reset(new MultiDirectory);
	size_t i = path.find('\\');
	if (i != std::string::npos) {
		std::string sub1 = path.substr(0, i);
		path = path.substr(i + 1);
		g.dirSub1->Open(sub1, app.root);
		dir = g.dirSub1.get();
		i = path.find('\\');
		file = path;
		if (i != std::string::npos) {
			std::string sub2 = path.substr(0, i);
			path = path.substr(i + 1);
			g.dirSub2->Open(sub2, g.dirSub1.get());
			dir = g.dirSub2.get();
			file = path;
		}
	} else {
		file = name;
		dir = app.root;
	}
	g.dirPuzzle.reset(new MultiDirectory);
	g.dirType.reset(new MultiDirectory);
	g.dirPuzzle->Open(file, dir);
	g.dirType->Open(PuzzleTypeOf(n).code, app.root);
	g.typeIndex = n;
	g.pause = 0;
	switch (n) {
	case 0: g.puzzle.reset(new ih::ImageHoleObject(&Host(), g.dirPuzzle.get(), g.dirType.get())); break;      // M27 (Image Hole)
	case 1: g.puzzle.reset(new focus::FocusPointObject(&Host(), g.dirPuzzle.get(), g.dirType.get())); break;   // M11
	case 2: g.puzzle.reset(new rota::RotascopeObject(&Host(), g.dirPuzzle.get(), g.dirType.get())); break;
	case 3: g.puzzle.reset(new over::OverlapObject(&Host(), g.dirPuzzle.get(), g.dirType.get())); break;   // M12
	case 8: g.puzzle.reset(new LambChopsObject(&Host(), g.dirPuzzle.get(), g.dirType.get())); break;       // M20 (Slices)
	// PORT-FF begin (M29): Find and Fill (type 11, CFindNFillObject 0x495200)
	case 11: g.puzzle.reset(new ff::FindFillObject(&Host(), g.dirPuzzle.get(), g.dirType.get())); break;
	// PORT-FF end
	// ---- LANE JS (PORT-JS, M31) BEGIN
	case 6: g.puzzle.reset(new js::JesseStripsObject(&Host(), g.dirPuzzle.get(), g.dirType.get())); break;   // M31 (Jesse's Strips)
	// ---- LANE JS END
	// PORT-OL begin (M30: Outer Layer, type 4 "3DSKIN", C3DSkinObject 0x45fb30)
	case 4: g.puzzle.reset(new ol::OuterLayerObject(&Host(), g.dirPuzzle.get(), g.dirType.get())); break;
	// PORT-OL end
	// LANELB (PORT-LB, M32 Lens Bender) start
	case 9: g.puzzle.reset(new lb::LensBenderObject(&Host(), g.dirPuzzle.get(), g.dirType.get())); break;   // M32 (Lens Bender)
	// LANELB end
	// LANE IL (PORT-IL, M33) BEGIN
	case 10: g.puzzle.reset(new il::InterlockObject(&Host(), g.dirPuzzle.get(), g.dirType.get())); break;   // M33 (Interlock, "Trigrams")
	// LANE IL (PORT-IL, M33) END
	default:   // PORT: the other types are not built yet (M8 Rotascope, M11 Focus Point, M12 Overlap, M20 Slices); "cannot start"
		g.puzzle.reset();
		break;
	}
	if (GameState *gs = app.game.get()) {   // GameState::MarkTypeSeen
		gs->m_mapE28[(uint32_t)n] = 1;
		gs->m_bDirty = 1;
	}
	g.log.push_back("launch type " + std::to_string(n) + " " + name);
	if (!g.puzzle) throw std::runtime_error(LangString(0x42d));
	g.puzzle->m_lessonMode = lesson;
	g.puzzle->m_noProgress = p4;
	MSG m;   // FlushInput 0x413f50
	while (PeekMessageA(&m, nullptr, WM_MOUSEFIRST, 0x209, PM_REMOVE)) {}
	while (PeekMessageA(&m, nullptr, WM_KEYFIRST, 0x108, PM_REMOVE)) {}
	if (SoundSink *k = GetSoundSink()) k->SetProperty(kSoundTransition, -1);   // SND1: 0x43c0b0
	if (!g.puzzle->Start(nullptr, app.mainWnd)) throw std::runtime_error(LangString(0x42d));
	if (!p4) Music_Prop(0x43c090, 1, 1);   // Music_SetInPuzzle(1) 0x43c090 (PORT: the facade records it)
	else Music_SetLocation(1000);
	g.watch.Start();
	g.frame.Start();
	GameState *gs = app.game.get();
	uint32_t key = (uint32_t)RandomG().reqKey;
	double spent = 0.0;   // g_00586160
	if (gs) {
		if (g.mode == 1) {
			auto it = gs->m_mapDA8.find(key);
			if (it != gs->m_mapDA8.end()) spent = it->second;
		} else if (g.mode > 1 && g.mode <= 5) {
			auto it = gs->m_mapD98.find(key);
			if (it != gs->m_mapD98.end()) spent = it->second;
		}
	}
	if (g.mode >= 1 && g.mode <= 5) {
		g.watch.Rewind(spent);
		g.frame.Rewind(spent);
	}
	g.watch.SetBase(timeGetTime());
	g.frame.SetBase(timeGetTime());
	CreateTimerTexts();
	return true;
}

bool ShutdownPuzzle()   // 0x4271b0
{
	PlayGlobals &g = PG();
	g.watch.Stop();
	g.frame.Stop();
	if (g.puzzle && g.endsInOwnCall) {   // the puzzle's own code is on the stack: ended now, its block freed later (puzzle.h EndNow)
		g.endsInOwnCall = false;
		std::unique_ptr<CBasePuzzle> p = std::move(g.puzzle);
		p->EndNow();
		DeferShutdownDelete(std::shared_ptr<void>(std::move(p)));
	} else if (KeepingShutdownLeftovers() && g.puzzle) {
		DeferShutdownDelete(std::shared_ptr<void>(std::move(g.puzzle)));   // PORT16 (ui.h)
	}
	g.puzzle.reset();
	if (g.dirSub1) g.dirSub1->Close();
	g.log.push_back("shutdown");
	return true;
}

void SavePuzzleState(Directory *dir)   // 0x427200
{
	PlayGlobals &g = PG();
	if (evlog::On(2)) {   // PORT26 (docs/EVENT_LOG.md v8): the attempt time saved with the state (map +0xd98 at g_005baea0), x 1000 rounded
		uint32_t key = (uint32_t)RandomG().reqKey;
		GameState *gs = Game();
		bool have = false;
		double v = 0;
		if (gs) {
			auto it = gs->m_mapD98.find(key);
			if (it != gs->m_mapD98.end()) { v = it->second; have = true; }
		}
		if (have) {
			double m = v * 1000.0;
			evlog::Emit("game", 0x427200, "save " + std::to_string(key) + " " + std::to_string((long)(m < 0 ? m - 0.5 : m + 0.5)));
		} else evlog::Emit("game", 0x427200, "save " + std::to_string(key) + " none");
	}
	if (!g.puzzle) return;
	MultiDirectory r;
	r.AddDir(dir, 1);
	g.puzzle->SaveState(&r);
	r.RemoveDir(1);
}

// ================================================================ the timer display (TU 30)
std::string TimeText(uint32_t ms)   // the h / m / s split of 0x443b90 and GetTimeFormatA(0, 0xc): "H:mm:ss" (US locale)
{
	double t = (double)ms * 0.001;
	unsigned h = (unsigned)std::floor(t * (1.0 / 3600.0));
	t = t - (double)h * 3600.0;
	unsigned m = (unsigned)std::floor(t * (1.0 / 60.0));
	t = t - (double)m * 60.0;
	int sec = (int)std::floor(t);
	char b[32];
	std::snprintf(b, sizeof b, "%u:%02u:%02d", (unsigned)(uint16_t)h, (unsigned)(uint16_t)m, (int)(uint16_t)sec);
	return b;
}

bool CreateTimerTexts()   // 0x443960
{
	PlayGlobals &g = PG();
	g.timerShown = g.timerOption;
	if (g.timeText) {
		FW().objects.erase((unsigned)g.timeText->m_nId);   // f_004fbe40 (the screen keeps the id in its list)
		g.timeText = nullptr;
		FW().objects.erase((unsigned)g.timeShadow->m_nId);
		g.timeShadow = nullptr;
	}
	if (!Host().AddText(0x1a, "", "Book Antiqua", 0x14, 2, 0, RECT{0x1fd, 2, 0x267, 0x1b})) return false;   // g_005aa730
	g.timeShadow = Txt(0x1a);
	if (!Host().AddText(0x19, "", "Book Antiqua", 0x14, 2, 0x64b0f8, RECT{0x1fb, 0, 0x265, 0x19})) return false;
	g.timeText = Txt(0x19);
	UpdateTimerDisplay();
	return true;
}

void UpdateTimerDisplay()   // 0x443b90
{
	PlayGlobals &g = PG();
	if (g.timerShown != g.timerOption && !g.timerOption) {
		if (g.timeText) g.timeText->SetText("");
		if (g.timeShadow) g.timeShadow->SetText("");
	}
	g.timerShown = g.timerOption;
	if (g.timerShown && RandomG().reqKey / 10000 != 0) {
		double t = (double)g.watch.Running() * 0.001;
		unsigned h = (unsigned)std::floor(t * (1.0 / 3600.0));
		t = t - (double)h * 3600.0;
		unsigned m = (unsigned)std::floor(t * (1.0 / 60.0));
		t = t - (double)m * 60.0;
		int sec = (int)std::floor(t);
		if (g.lastSec == sec && g.lastMin == (int)m && g.lastHour == (int)h) return;
		g.lastSec = sec;
		g.lastMin = (int)m;
		g.lastHour = (int)h;
		std::string text = TimeText(g.watch.Running());
		if (g.timeText) g.timeText->SetText(text);
		if (g.timeShadow) g.timeShadow->SetText(text);
	}
}

void PuzzleIdleTick()   // the puzzle part of IdleTick 0x441910
{
	PlayGlobals &g = PG();
	if (g.pause != 0 || !g.puzzle) return;
	double d = (double)(unsigned)g.frame.Elapsed() * 0.001;
	if (d > 1.0 / 120.0) {   // MAX_FPS 120
		g.frame.f4 = (int32_t)timeGetTime();
		g.puzzle->Tick(d);
		UpdateTimerDisplay();
		if (g.firstHelp) {
			g.firstHelp = false;
			PostMessageA(TheApp().mainWnd, PB_WM_QUICKHELP, 0, 0);
		}
	}
}

// ================================================================ the frame screens (TU 22)
bool CPuzzleScreen::Enter(HWND h, Surface *back)   // 0x435810
{
	PlayGlobals &g = PG();
	GameState *gs = Game();
	g.firstHelp = false;
	g.leftFor = 0;
	m_finished = false;
	g.ended = false;
	g.finished = false;
	g.helpersLocked = false;
	if (g.mode == 0) g.mode = 2;
	CScreen::Enter(h, back);
	m_busy = true;
	switch (m_nId) {
	case 0x44c: case 0x44d: case 0x44f: break;
	default:
		if (gs) {   // SetEEC / SetEF0: the resume screen and puzzle
			gs->m_eec = (uint32_t)m_nId;
			gs->m_ef0 = RandomG().reqKey;
			gs->m_bDirty = 1;
		}
	}
	bool helpers = g.mode == 2 || g.mode == 4;   // (|| g_005ba4b1: never set)
	char s[16];
	CButton *w = Btn(0x133);
	if (helpers && gs) {
		if (gs->m_nHints) BtnEnable(0x133); else BtnDisable(0x133);
		std::snprintf(s, sizeof s, "%03d", gs->m_nHints);
		SetOverlayText(w, s);
		if (w) w->SetLabelFont(0xc);
	} else {
		BtnDisable(0x133);
		SetOverlayText(w, "");
	}
	if (w) w->SetHover(false);
	w = Btn(0x132);
	if (helpers && gs) {
		if (gs->m_ee8) BtnEnable(0x132); else BtnDisable(0x132);
		std::snprintf(s, sizeof s, "%03d", gs->m_ee8);
		SetOverlayText(w, s);
		if (w) w->SetLabelFont(0xc);
		MoveText(w, 0, 2);
	} else {
		BtnDisable(0x132);
		SetOverlayText(w, "");
	}
	for (unsigned id : {0x12fu, 0x130u}) {
		if (CButton *b = Btn(id)) {
			b->SetColor(0x64b0f0);
			MoveLabel(b, 0, -3);
			b->Enable();
		}
	}
	for (unsigned id : {0x132u, 0x133u}) {
		if (CButton *b = Btn(id)) {
			b->SetColor(0x64b0f0);
			MoveLabel(b, 0, -3);
		}
	}
	if (CButton *b = Btn(0x133)) b->SetHover(false);
	SetFocusObject(-1);
	StatusBarSetText("");
	RandomGlobals &rg = RandomG();
	try {
		LaunchPuzzle(rg.reqGroup, rg.reqPath, g.mode == 3 || g.mode == 5, g.mode == 4);
		if (g.puzzle) {   // Redraw (inline): no Continue banner, the puzzle window repainted
			g.puzzle->m_showContinue = false;
			InvalidateRect(g.puzzle->m_hwndPuzzle, nullptr, 0);
		}
	} catch (const std::exception &e) {   // PORT: the original's exception ended the game (WinMain's catch)
		FW().log.push_back(std::string("puzzle not started: ") + e.what());
		g.log.push_back(std::string("launch failed: ") + e.what());
		g.puzzle.reset();
		// PORT (M9): the refusal shown in the original's words (string 0x42d, the text of the exception the original's WinMain
		// caught before it ended the game); the frame screen stays, back works
		m_busy = false;
		ShowMessageText(e.what(), 0, -1);
	}
	m_busy = false;
	return true;
}

bool CPuzzleScreen::Leave(int id)   // 0x435df0
{
	PlayGlobals &g = PG();
	if (g.pause) {
		g.pause = 0;
		if (SoundSink *k = GetSoundSink()) k->Pause(false);   // Audio::SetPaused(0) 0x43c210
	}
	g.leftFor = id;
	if (!g.finished) Finish(2);
	ShutdownPuzzle();
	CScreen::Leave(id);
	g.mode = 0;
	if (id == 100) Music_SetLocation(100);
	else Music_Prop(0x43c090, 0, 0);   // EVT1: Music_SetInPuzzle(0) 0x43c090 (tu022 0x435df0's else branch; found by the event log)
	return true;
}

LRESULT CPuzzleScreen::HandleMsg(HWND h, UINT msg, WPARAM wp, LPARAM lp, bool def)   // 0x435740
{
	if (msg != PB_WM_QUICKHELP) return CScreen::HandleMsg(h, msg, wp, lp, def);
	PG().watch.Pause(true);
	PG().frame.Pause(true);
	ShowHelpTopic(std::string(m_helpFile, strnlen(m_helpFile, sizeof m_helpFile)));
	PG().watch.Pause(false);
	PG().frame.Pause(false);
	return 0;
}

void CPuzzleScreen::OnEntered()   // 0x435e70
{
	GameState *g = Game();
	if (!g) return;   // PORT: the original dereferenced the missing state
	auto it = g->m_mapD78.find((uint32_t)m_nId);
	if (it == g->m_mapD78.end() || !it->second) {
		SetCursor(FW().wait);
		PG().firstHelp = true;
	}
	g->m_mapD78[(uint32_t)m_nId] = 1;
	g->m_bDirty = 1;
}

void CPuzzleScreen::ToggleHint()   // 0x435f10
{
	PlayGlobals &g = PG();
	CButton *b = Btn(0x133);
	if (!b) return;
	if (!b->f2da) {
		if (g.puzzle) g.puzzle->ShowHint(false);
		g.hintShown = false;
		BtnEnable(0x130);
		if (g.mode == 2) {
			if (Game() && Game()->m_ee8) BtnEnable(0x132); else BtnDisable(0x132);
		}
	} else {
		g.hintShown = true;
		Music_PlaySound(0x133);
		if (g.puzzle) g.puzzle->ShowHint(true);
		BtnDisable(0x132);
		BtnDisable(0x130);
	}
}

void CPuzzleScreen::DisableHelpers()   // 0x436120
{
	BtnDisable(0x132);
	BtnDisable(0x133);
	BtnDisable(0x130);
}

void CPuzzleScreen::EnableHelpers()   // 0x436280
{
	PlayGlobals &g = PG();
	if (m_finished || g.helpersLocked) return;
	if (g.mode == 2 || g.mode == 4) {
		if (!g.hintShown) {
			if (Game() && Game()->m_ee8) BtnEnable(0x132); else BtnDisable(0x132);
		}
		if (Game() && Game()->m_nHints) BtnEnable(0x133); else BtnDisable(0x133);
	}
	if (!g.hintShown) BtnEnable(0x130);
}

void CPuzzleScreen::Continue()   // 0x436770 (the city part, mode 2: M9)
{
	PlayGlobals &g = PG();
	// PORT24 (docs/PORT_M24.md): after a SOLVED city puzzle (mode 2, g_005baea4 == 0) the level folder of the puzzle (g_005bac30) is
	// closed and the puzzle's saved record is deleted (GameState::DeletePuzzleRecord 0x428c50; tu022 Continue). Before PORT24 the port
	// kept it: a puzzle left unsolved, entered again and solved kept its state.txt in the player (evt_sl_resume_solve: the archive's
	// summary 13 entries in the port, 11 in the exe).
	if (g.mode == 2 && g.result == 0) {
		if (g.dirSub1) g.dirSub1->Close();
		if (GameState *gs = Game()) DeletePuzzleRecord(*gs, RandomG().reqKey);
	}
	for (unsigned id : {0x34u, 0x36u, 0x32u, 0x12fu, 0x130u, 0x132u, 0x133u}) BtnEnable(id);
	g.helpersLocked = false;
	RemoveObject(0x135);
	GoBack(1);
}

std::function<void()> onCitySolved;
std::function<void(int)> onCityResult;

// GameState::EnsurePuzzleRecordDir 0x42a740 (equivalent row): the puzzle's record directories under Autosave, made when
// missing: <level>\<group>\<puzzle> (the group level is left out when the group's folder name is empty). The names are
// the level tables' second strings (puzzle.dat); the tables' operator[] inserts an empty record for a missing key (kept).
bool EnsurePuzzleRecordDir(GameState &gs, int id)
{
	LevelTables &t = Levels();
	uint32_t grp = (uint32_t)(id / 100 * 100), lvl = (uint32_t)(id / 10000 * 10000);
	WadDirectory a, b, c;
	if (!a.Open(t.levels[lvl].b, &gs.m_autosaveDir) && !a.Create(t.levels[lvl].b, &gs.m_autosaveDir)) return false;
	if (t.groups[grp].b.empty()) {
		if (!c.Open(t.puzzles[(uint32_t)id].b, &a) && !c.Create(t.puzzles[(uint32_t)id].b, &a)) return false;
		c.Close();
	} else {
		if (!b.Open(t.groups[grp].b, &a) && !b.Create(t.groups[grp].b, &a)) return false;
		if (!c.Open(t.puzzles[(uint32_t)id].b, &b) && !c.Create(t.puzzles[(uint32_t)id].b, &b)) return false;
		c.Close();
		b.Close();
	}
	a.Close();
	return true;
}

// PORT24: GameState::DeletePuzzleRecord 0x428c50 (tu018): the level's record folder under Autosave opened; when the puzzle's group key
// equals its level key (grp - lvl == 0, the exe's own test; EnsurePuzzleRecordDir tests the group's NAME instead: kept) the puzzle's
// folder is removed from the level folder, else from the group's folder (CWADDirectory slot 3 v3 = DeleteSubdirTree 0x48c500). True
// when the level folder is missing (nothing to delete).
bool DeletePuzzleRecord(GameState &gs, int id)
{
	LevelTables &t = Levels();
	uint32_t grp = (uint32_t)(id / 100 * 100), lvl = (uint32_t)(id / 10000 * 10000);
	WadDirectory level, group;
	if (level.Open(t.levels[lvl].b, &gs.m_autosaveDir)) {
		if (grp - lvl == 0) {
			bool r = level.DeleteSubdirTree(t.puzzles[(uint32_t)id].b);
			group.Close();
			level.Close();
			return r;
		}
		if (group.Open(t.groups[grp].b, &level)) {
			bool r = group.DeleteSubdirTree(t.puzzles[(uint32_t)id].b);
			group.Close();
			level.Close();
			return r;
		}
	}
	return true;
}

// PORT24: GameState::DeleteCityRecord 0x4289d0 (tu018): the level's record folder opened, the city's (group's) folder removed from it
bool DeleteCityRecord(GameState &gs, int id)
{
	LevelTables &t = Levels();
	uint32_t lvl = (uint32_t)(id / 10000 * 10000);
	WadDirectory d;
	if (d.Open(t.levels[lvl].b, &gs.m_autosaveDir)) return d.DeleteSubdirTree(t.groups[(uint32_t)id].b);
	return true;
}

// the state record of the running puzzle (Finish's branch for modes 2 / 4 when not solved, and the quit path of
// MainWndProc / the app): EnsurePuzzleRecordDir, then the level, group and puzzle directories opened and the puzzle's
// slot 26 (SavePuzzleState 0x427200) writes into the puzzle's one
bool SavePuzzleRecord(GameState &gs, int key)
{
	EnsurePuzzleRecordDir(gs, key);
	LevelTables &t = Levels();
	uint32_t grp = (uint32_t)(key / 100 * 100), lvl = (uint32_t)(key / 10000 * 10000);
	WadDirectory level, group, puzzle;
	if (!level.Open(t.levels[lvl].b, &gs.m_autosaveDir)) return false;
	if (t.groups[grp].b.empty()) {
		if (!puzzle.Open(t.puzzles[(uint32_t)key].b, &level)) return false;
		SavePuzzleState(&puzzle);
		puzzle.Close();
		level.Close();
	} else {
		if (!group.Open(t.groups[grp].b, &level)) return false;
		if (!puzzle.Open(t.puzzles[(uint32_t)key].b, &group)) return false;
		SavePuzzleState(&puzzle);
		puzzle.Close();
		group.Close();
		level.Close();
	}
	return true;
}

bool CPuzzleScreen::Finish(int ok)   // 0x436fa0 (modes 1 to 5; the workshop's level step and the city's own steps: below)
{
	PlayGlobals &g = PG();
	GameState *gs = Game();
	bool flag = false;
	if (evlog::On(2))   // PORT26 (docs/EVENT_LOG.md v8): the puzzle stopwatch g_005ba548 at the entry (the hook's detour 0x436fa0)
		evlog::Emit("game", 0x436fa0, "finish " + std::to_string(ok) + " " + std::to_string(g.watch.Running()));
	if (g.mode == 2 && g.leftFor == 500) g.log.push_back("loader start city " + std::to_string(gs ? gs->m_ed8 : 0));   // LoaderStart 0x411310
	g.helpersLocked = true;
	g.ended = true;
	g.finished = true;
	g.result = ok;
	uint32_t key = (uint32_t)RandomG().reqKey;
	double t = (double)g.watch.Running() * 0.001;
	if (gs) {
		if (g.mode == 1) gs->m_mapDA8[key] = t;
		else if (g.mode > 1 && g.mode <= 5) gs->m_mapD98[key] = t;
		gs->m_bDirty = 1;
	}
	g.log.push_back("finish " + std::to_string(ok) + " time " + std::to_string(t));   // LogPuzzleResult 0x439120
	FW().log.push_back("Puzzle:" + std::to_string(key) + ",hint " + std::string(gs && gs->m_mapE58.count(key) && gs->m_mapE58[key] ? "true" : "false")
		+ ",WC " + std::string(gs && gs->m_mapE48.count(key) && gs->m_mapE48[key] ? "true" : "false") + ",Solved " + (ok == 0 ? "true" : "false"));
	if (ok == 0) {
		for (unsigned id : {0x34u, 0x36u, 0x32u, 0x12fu, 0x130u, 0x132u, 0x133u}) BtnSetDisabled(id, true);
		bool notRandom = g.mode != 1;
		if (gs) {
			auto first = gs->m_mapDB8.find(key);
			if (first == gs->m_mapDB8.end() || first->second == 0.0) {
				double tt = 0;
				auto &mp = notRandom ? gs->m_mapD98 : gs->m_mapDA8;
				auto it = mp.find(key);
				if (it != mp.end()) tt = it->second;
				gs->m_mapDB8[key] = tt;   // SetFirstSolveTime 0x43a0f0
				bool hint = gs->m_mapE58.count(key) && gs->m_mapE58[key];
				bool wc = gs->m_mapE48.count(key) && gs->m_mapE48[key];
				if (TheBestTimes().Get(key) > tt && !hint && !wc && !IsTestPlayer(gs)) TheBestTimes().Set(key, gs->m_name, tt);
			}
			gs->m_mapE08[key] = 1;
			gs->m_bDirty = 1;
			if (g.mode == 1) gs->m_mapDA8[key] = 0.0;   // SetRandomTime(key, 0)
		}
		if (g.mode != 2) Music_PlaySound(0x82);
		m_finished = true;
		if (!ShowSolvedDialog()) {
			flag = false;
			AddObject(0x135);
			if (CButton *b = Btn(0x135)) {
				RECT rc = *b->GetRect();
				int w = rc.right - rc.left, x = LangInt(0x27);
				rc.left = x;
				rc.right = x + w;
				b->SetRect(rc);
				MoveText(b, 0, 2);
			}
		} else {
			flag = true;
			m_finished = false;
		}
		if (g.mode == 2) {
			if (onCitySolved) onCitySolved();   // CCityScreen::OnPuzzleFinished 0x40a130 (the city screen of M9)
		} else if (g.mode == 4 && gs) {
			// the workshop's level step: levels 1..7 -> SetLevel(level + 1) (the texts 0x2748 .. 0x2874 are loaded and not
			// used); ed8 = 0
			if (gs->m_nLevel >= 1 && gs->m_nLevel <= 7) gs->m_nLevel++;
			gs->m_ed8 = 0;
			gs->m_bDirty = 1;
		}
	} else if ((g.mode == 2 || g.mode == 4) && gs) {
		if (!SavePuzzleRecord(*gs, (int)key)) return false;
	}
	if (g.mode == 2 && onCityResult) onCityResult(ok);   // CCityScreen::SetLastResult
	if (flag) PostMessageA(TheApp().mainWnd, PB_WM_CONTINUE, 0, 0);
	return true;
}

bool CRandomPuzzleScreen::Enter(HWND h, Surface *back)   // 0x437ea0
{
	PG().mode = 1;
	CPuzzleScreen::Enter(h, back);
	m_busy = true;
	std::string s = LangString((uint32_t)RandomG().reqGroup + 0x96);
	if (CText *t = Txt(0x136)) t->SetText(s);
	if (CText *t = Txt(0x137)) t->SetText(s);
	m_busy = false;
	return true;
}

LRESULT CRandomPuzzleScreen::HandleMsg(HWND h, UINT msg, WPARAM wp, LPARAM lp, bool def)   // 0x437fb0
{
	if (msg != PB_WM_QUICKHELP) return CScreen::HandleMsg(h, msg, wp, lp, def);
	CScreen *frame = FW().Scr(PuzzleTypeOf(RandomG().reqGroup).id);   // the quick help of the type's frame screen
	std::string help = frame ? std::string(frame->m_helpFile, strnlen(frame->m_helpFile, sizeof frame->m_helpFile)) : std::string();
	PG().watch.Pause(true);
	PG().frame.Pause(true);
	FW().log.push_back("quick help " + help);
	ShowHelpTopic(help);
	PG().watch.Pause(false);
	PG().frame.Pause(false);
	return 0;
}

void CRandomPuzzleScreen::OnEntered()   // 0x4380e0: the first-visit flag of the type's frame screen
{
	GameState *g = Game();
	if (!g) return;
	uint32_t k = (uint32_t)PuzzleTypeOf(RandomG().reqGroup).id;
	auto it = g->m_mapD78.find(k);
	if (it == g->m_mapD78.end() || !it->second) {
		SetCursor(FW().wait);
		PG().firstHelp = true;
	}
	g->m_mapD78[k] = 1;
	g->m_bDirty = 1;
}

void CRandomPuzzleScreen::EnableHelpers()   // 0x4383c0: only the help (0x131) and restart buttons
{
	if (m_finished || PG().helpersLocked) return;
	if (CButton *b = Btn(0x131)) {
		b->f2dd = false;
		if (b->m_bShown) b->Invalidate();
	}
	BtnEnable(0x130);
}

bool CPracticeCityPuzzleScreen::Enter(HWND h, Surface *back)   // 0x438560 (M11)
{
	PG().mode = 5;
	CPuzzleScreen::Enter(h, back);
	m_busy = true;
	std::string s = LangString((uint32_t)RandomG().reqGroup + 0x96);
	if (CText *t = Txt(0x136)) t->SetText(s);
	if (CText *t = Txt(0x137)) t->SetText(s);
	// (g_005ba4b1 is never set in the retail exe: the helper buttons always go grey without their counts)
	for (unsigned id : {0x132u, 0x133u}) {
		BtnDisable(id);
		SetOverlayText(Btn(id), "");
	}
	m_busy = false;
	return true;
}

void CPracticeCityPuzzleScreen::OnEntered()   // 0x438900: the type's help marked seen without showing it
{
	GameState *g = Game();
	if (!g) return;
	g->m_mapD78[(uint32_t)PuzzleTypeOf(RandomG().reqGroup).id] = 1;
	g->m_bDirty = 1;
}

// ---- PORT13: the practice frame 1101 (mode 3)
bool CPracticePuzzleScreen::Enter(HWND h, Surface *back)   // 0x438180
{
	PG().mode = 3;
	CPuzzleScreen::Enter(h, back);
	m_busy = true;
	std::string s = LangString((uint32_t)RandomG().reqGroup + 0x96);
	if (CText *t = Txt(0x136)) t->SetText(s);
	if (CText *t = Txt(0x137)) t->SetText(s);
	m_busy = false;
	return true;
}

void CPracticePuzzleScreen::OnEntered()   // 0x438900 (CPracticeCityPuzzleScreen's body)
{
	GameState *g = Game();
	if (!g) return;
	g->m_mapD78[(uint32_t)PuzzleTypeOf(RandomG().reqGroup).id] = 1;
	g->m_bDirty = 1;
}

void CPracticePuzzleScreen::Continue()   // 0x436ba0: re-enables everything; after a redirect (g_005baeac) the recorded puzzle, else back
{
	PlayGlobals &g = PG();
	RandomGlobals &rg = RandomG();
	if (g.mode == 2 && g.result == 0) {   // PORT24: as CPuzzleScreen::Continue 0x436770 (not reached in mode 3: the practice frame)
		if (g.dirSub1) g.dirSub1->Close();
		if (GameState *gs = Game()) DeletePuzzleRecord(*gs, rg.reqKey);
	}
	for (unsigned id : {0x34u, 0x36u, 0x32u, 0x12fu, 0x130u, 0x132u, 0x133u}) BtnEnable(id);
	g.helpersLocked = false;
	RemoveObject(0x135);
	if (rg.reqId) {
		int v = rg.reqId;
		rg.reqId = 0;
		LevelTables &t = Levels();
		uint32_t level = (uint32_t)(v / 10000 * 10000), group = (uint32_t)(v / 100 * 100);
		std::string s = t.levels[level].b + "\\";
		if (!t.groups[group].b.empty()) s += t.groups[group].b + "\\";
		s += t.puzzles[(uint32_t)v].b;
		rg.reqPath = s;
		rg.reqGroup = t.puzzles[(uint32_t)v].c;
		rg.reqKey = v;
		if (rg.reqFlag == 1) {
			rg.reqFlag = 0;
			GotoScreen(0x44c, true, 1);
		} else {
			rg.reqFlag = 0;
			GotoScreen(PuzzleTypeOf(t.puzzles[(uint32_t)v].c).id, true, 1);
		}
	} else {
		GoBack(1);
	}
}

// ---- CITY1 begin (docs/PORT_M40.md): THE WORKSHOP FRAME 1102 (mode 4: the level's own puzzles). Before CITY1 screen 0x44e was a base
// CScreen (ui_main.cpp's PORT note): the city's fifth face started no puzzle. Read in src_tu/tu022_puzzlescreen.cpp (0x438960, 0x438ae0,
// 0x436980, 0x438c10 = UF19's proven text) and tu018 (DeleteLevelRecord 0x428c20).
bool DeleteLevelRecord(GameState &gs, int id)   // GameState::DeleteLevelRecord 0x428c20: the level's folder removed from Autosave
{
	return gs.m_autosaveDir.DeleteSubdirTree(Levels().levels[(uint32_t)id].b);
}

bool CWorkShopPuzzleScreen::Enter(HWND h, Surface *back)   // 0x438960
{
	PG().mode = 4;
	CPuzzleScreen::Enter(h, back);
	m_busy = true;
	m_surf88.Load("300f.bmp", FW().ScreensDir(), 0, 0, 1);   // the workshop's frame picture (no SetBitDepth: as the exe)
	if (m_surf88.HasPixels()) m_surf90.BitBlt(0, 0, m_surf90.Width(), m_surf90.Height(), &m_surf88, 0, 0, kRopSrcCopy);
	GameState *gs = Game();
	std::string s = LangString((uint32_t)(gs ? gs->m_nLevel : 0) + 0x4c4);   // the level's name
	if (CText *t = Txt(0x136)) t->SetText(s);
	if (CText *t = Txt(0x137)) t->SetText(s);
	m_busy = false;
	return true;
}

LRESULT CWorkShopPuzzleScreen::HandleMsg(HWND h, UINT msg, WPARAM wp, LPARAM lp, bool def)   // 0x438ae0 (CRandomPuzzleScreen's form)
{
	if (msg != PB_WM_QUICKHELP) return CScreen::HandleMsg(h, msg, wp, lp, def);
	CScreen *frame = FW().Scr(PuzzleTypeOf(RandomG().reqGroup).id);   // the quick help of the type's frame screen
	std::string help = frame ? std::string(frame->m_helpFile, strnlen(frame->m_helpFile, sizeof frame->m_helpFile)) : std::string();
	PG().watch.Pause(true);
	PG().frame.Pause(true);
	FW().log.push_back("quick help " + help);
	ShowHelpTopic(help);
	PG().watch.Pause(false);
	PG().frame.Pause(false);
	return 0;
}

void CWorkShopPuzzleScreen::OnEntered()   // 0x4380e0 (folded with CRandomPuzzleScreen's)
{
	GameState *g = Game();
	if (!g) return;
	uint32_t k = (uint32_t)PuzzleTypeOf(RandomG().reqGroup).id;
	auto it = g->m_mapD78.find(k);
	if (it == g->m_mapD78.end() || !it->second) {
		SetCursor(FW().wait);
		PG().firstHelp = true;
	}
	g->m_mapD78[k] = 1;
	g->m_bDirty = 1;
}

void CWorkShopPuzzleScreen::Continue()   // 0x436980: after the level's last puzzle the level's records deleted, the level screen 40
{
	PlayGlobals &g = PG();
	if (g.mode == 4 && g.result == 0) {
		if (g.dirSub1) g.dirSub1->Close();
		if (GameState *gs = Game()) DeleteLevelRecord(*gs, (gs->m_nLevel - 1) * 10000);   // (the level was already raised by Finish)
	}
	for (unsigned id : {0x34u, 0x36u, 0x32u, 0x12fu, 0x130u, 0x132u, 0x133u}) BtnEnable(id);
	g.helpersLocked = false;
	RemoveObject(0x135);
	if (g.result == 0) GotoScreen(0x28, true, 2);
	else GoBack(1);
}

bool CWorkShopPuzzleScreen::Finish(int ok)   // 0x438c10: solved -> the next puzzle of the level; the last one through CPuzzleScreen::Finish
{
	if (ok != 0) return CPuzzleScreen::Finish(ok);
	PlayGlobals &g = PG();
	GameState *gs = Game();
	if (!gs) return CPuzzleScreen::Finish(ok);   // PORT: no state (the exe dereferences it)
	RandomGlobals &rg = RandomG();
	g.ended = true;
	g.finished = true;
	g.result = 0;
	int tm = (int)((double)g.watch.Running() * 0.001);
	double dt = (double)g.watch.Running() * 0.001;
	uint32_t key = (uint32_t)rg.reqKey;
	gs->m_mapD98[key] = dt;
	gs->m_bDirty = 1;
	g.log.push_back("finish 0 time " + std::to_string(dt));   // LogPuzzleResult 0x439120(0)
	FW().log.push_back("Puzzle:" + std::to_string(key) + ",hint " + std::string(gs->m_mapE58.count(key) && gs->m_mapE58[key] ? "true" : "false")
		+ ",WC " + std::string(gs->m_mapE48.count(key) && gs->m_mapE48[key] ? "true" : "false") + ",Solved true");
	auto first = gs->m_mapDB8.find(key);
	if (first == gs->m_mapDB8.end() || first->second == 0.0) {
		double cur = 0;
		auto it = gs->m_mapD98.find(key);
		if (it != gs->m_mapD98.end()) cur = it->second;
		gs->m_mapDB8[key] = cur;   // SetFirstSolveTime 0x43a0f0
		bool hint = gs->m_mapE58.count(key) && gs->m_mapE58[key];
		bool wc = gs->m_mapE48.count(key) && gs->m_mapE48[key];
		if (cur < TheBestTimes().Get(key) && !hint && !wc && !IsTestPlayer(gs)) TheBestTimes().Set(key, gs->m_name, cur);
	}
	gs->m_mapE08[key] = 1;
	gs->m_bDirty = 1;
	gs->m_mapD98[key] = 0.0;
	gs->m_bDirty = 1;
	int lv = gs->m_nLevel;
	if (lv < 1 || lv > 7) return CPuzzleScreen::Finish(0);   // PORT: m_puzzleNo[] holds levels 1 .. 7 (the exe indexes on; never reached)
	int32_t &no = gs->m_ea0[lv - 1];   // m_puzzleNo[level] (+0xe9c + 4 level)
	no++;
	LevelTables &t = Levels();
	uint32_t base = (uint32_t)(lv * 10000);
	if (!t.puzzles.count(base + (uint32_t)no)) return CPuzzleScreen::Finish(0);   // the level's last puzzle
	if (g.dirSub1) g.dirSub1->Close();
	DeletePuzzleRecord(*gs, (int)key);
	std::string s = t.levels[base].b + "\\";
	if (!t.groups[base].b.empty()) s += t.groups[base].b + "\\";
	base += (uint32_t)no;
	s += t.puzzles[base].b;
	rg.reqPath = s;
	rg.reqGroup = t.puzzles[base].c;
	rg.reqKey = (int)base;
	gs->m_mapD98[base] = (double)tm;   // (the next puzzle's attempt time = the whole seconds of the running watch: the exe's)
	gs->m_bDirty = 1;
	// PORT: the screen change runs INSIDE the solved puzzle's own call (NotifyFinish 0x424c90 from its code): Leave's ShutdownPuzzle
	// 0x4271b0 deletes that puzzle while its frames are still on the stack, and the exe returns into the freed block. The port ends the
	// puzzle at the same moment (its window, its buttons, its globals: puzzle.h EndNow) and frees only the block later (FIN1: the whole
	// delete was put off before, so the first puzzle's window stayed and took the clicks of every later screen).
	g.endsInOwnCall = true;
	GotoScreen(0x44e, true, 1);
	g.endsInOwnCall = false;
	return false;
}
// ---- CITY1 end

// ================================================================ the solved message (0x435220)
namespace {
class CSuccessDlg : public CScrDialog {   // TU 28: screen 130 (successdlg.bmp, buttons 0x82 View / 0x83 Continue)
public:
	CSuccessDlg(int id, const std::string &text) : CScrDialog(id), m_text(text) { m_leftAlign = LangInt(0x2a) != 0; }   // 0x441130
	HWND Create(RECT rc) override   // 0x4413d0
	{
		m_font = MakeFontFromStrings(0x1f, 0x20, 0x23, 0x24, g_wideScreens ? -kWideEm : -16);
		HWND hw = CScrDialog::Create(rc);
		if (!hw) return hw;
		if (CScreen *s = FW().Scr(m_screenId)) s->AddObject(0x84);
		HDC dc = CreateSurfaceDC(m14);
		m_layout.SetFonts(m_font, nullptr);
		m_layout.SetText(m_text);
		m_layout.Wrap(dc, g_wideScreens ? (int)(0x154 * kWideZoom) : 0x154);
		DeleteDC(dc);
		int n = m_layout.GetLineCount();
		if (g_wideScreens) { WidePlaces(n); return hw; }
		m_firstY = 0x91 - (n * 20 >> 1);
		int bottom = m14.Height();
		if (CButton *b = Btn(0x82)) {
			RECT t = *b->GetRect();
			int x = (int)((m14.Width() - (t.right - t.left) * 2) / 3.0);
			int y = t.top - t.bottom + bottom - 0xf;
			b->SetRect(RECT{x, y, t.right - t.left + x, t.bottom - t.top + y});
			MoveText(b, 0, 2);
			if (CButton *b2 = Btn(0x83)) {
				RECT t2 = *b2->GetRect();
				int x2 = (int)(x * 2.0 + (t2.right - t2.left));
				int y2 = t2.top - t2.bottom + bottom - 0xf;
				b2->SetRect(RECT{x2, y2, t2.right - t2.left + x2, t2.bottom - t2.top + y2});
				MoveText(b2, 0, 2);
			}
		}
		return hw;
	}
	bool Destroy() override   // 0x441780
	{
		if (m_font) DeleteObject(m_font);
		m_font = nullptr;
		return CScrDialog::Destroy();
	}
	bool PaintDlg(const PAINTSTRUCT &ps) override   // 0x441280 (equivalent row)
	{
		bool r = CScrDialog::PaintDlg(ps);
		HDC dc = CreateSurfaceDC(m14);
		SetTextAlign(dc, m_leftAlign ? TA_BASELINE : (TA_CENTER | TA_BASELINE));
		SetTextColor(dc, 0xf3f);
		SetBkColor(dc, 0);
		SetBkMode(dc, TRANSPARENT);
		HGDIOBJ old = SelectObject(dc, (HGDIOBJ)m_font);
		int y = m_firstY, cx = m_leftAlign ? 0x32 : (int)((unsigned)m14.Width() >> 1);
		for (int i = 0; i < m_layout.GetLineCount(); i++) {
			if (m_layout.GetLineLength(i) != 1)
				TextOutA(dc, cx, y, m_text.data() + m_layout.GetLineStart(i), m_layout.GetLineLength(i));
			y += m_layout.LineHeight() + (g_wideScreens ? 6 : 4);
		}
		SelectObject(dc, old);
		DeleteDC(dc);
		return r;
	}
	// PORT (UIX1, docs/PORT_SIZES.md): the whole picture 1.5 times as large, as the other boxes; letters of 24, buttons 48 high
	static constexpr double kWideZoom = 1.5;
	static constexpr int kWideEm = 24;
	void Wider(CScreen &s) override
	{
		if (!s.m_surf88.HasPixels()) return;
		const int w = (int)(s.m_surf88.Width() * kWideZoom), h = (int)(s.m_surf88.Height() * kWideZoom);
		ShownPictures v;
		Surface t;
		s.m_disc = s.m_surf88;
		wideframes::Piece(v, s.m_disc, RECT{0, 0, s.m_disc.Width(), s.m_disc.Height()}, 0, 0, RECT{0, 0, w, h}, kWideZoom);
		if (!wideframes::Compose(t, w, h, nullptr, v)) return;
		s.m_surf88 = t;
		s.m_pieces = v;
	}
	void WidePlaces(int lines)
	{
		m_firstY = wideframes::BaseLine((int)(0x91 * kWideZoom) - (lines - 1) * (m_layout.LineHeight() + 6) / 2, kWideEm);
		if (auto *t = dynamic_cast<CText *>(FW().Obj(0x84))) {      // "Congratulations!" on the wood above
			t->SetFont(MakeFontFromStrings(0x1f, 0x20, 0x23, 0x24, -28));
			t->SetRect(RECT{30, 24, m14.Width() - 30, wideframes::BaseLine(46, 28) + 5});
		}
		const int w = 200, gap = (m14.Width() - 2 * w) / 3;
		for (unsigned k = 0; k < 2; k++)
			if (CButton *b = Btn(0x82 + k)) wideframes::LargerButton(*b, RECT{gap + (int)k * (w + gap), 374, gap + (int)k * (w + gap) + w, 374 + wideframes::kButtonH});
	}
	std::string m_text;
	bool m_leftAlign = false;
	HFONT m_font = nullptr;
	TextLayout m_layout;
	int m_firstY = 0;
};
} // namespace

bool ShowSolvedDialog()   // 0x435220
{
	PlayGlobals &g = PG();
	std::string text;
	if (g.mode == 3) text = LangString(0x404);
	else if (g.mode == 5) text = LangString(0x405);
	else {
		if (g.mode == 2)
			if (SoundSink *k = GetSoundSink()) k->SetProperty(kSoundSuccess, -1);   // SND1: Music_Success 0x43c0d0
		int key = RandomG().reqKey;
		int level = key / 10000, rest = key - level * 10000, group = rest / 100, puzzle = key - (group + level * 100) * 100;
		std::string time = TimeText(g.watch.Running());
		std::string fmt;
		if (const StringTables *t = FW().strings) t->Get(StringModule::Puz, (uint32_t)(puzzle + (group + level * 0x32) * 0x14), fmt);
		std::string name, award, reward, tail;
		std::string *dst = nullptr;
		for (size_t i = 0; i < fmt.size(); i++) {
			if (fmt[i] == '%' && i + 1 < fmt.size()) {
				switch (fmt[++i]) {
				case 'n': dst = &name; break;
				case 'a': dst = &award; break;
				case 'c': tail += time; break;
				case 'r': dst = &reward; break;
				case 't': dst = &tail; break;
				}
			} else if (dst) {
				*dst += fmt[i];
			}
		}
		text = name;
		if (!name.empty()) text += "\r";
		text += award;
		if (!award.empty()) text += "\r";
		text += tail;
		if (!tail.empty()) text += "\r";
		text += reward;
	}
	g.log.push_back("solved dialog: " + text);
	if (g_messageHook) return g_messageHook(0x82, 0) == 0;   // PORT test hook: answers the box (0 = Continue)
	std::unique_ptr<CSuccessDlg> d(new CSuccessDlg(0x82, text));
	int r = 1;
	try {
		OpenDialog(d.get());
		RunModal(d.get());
		r = d->fc;
	} catch (const std::exception &e) {
		FW().log.push_back(std::string("success box: ") + e.what());
	}
	if (d->m_hWnd) DropDialogWindow(d.get());   // PORT: WM_QUIT ended the loop (0x435220 deletes the box: no CloseDialog; EVT2)
	return r == 0;
}

// ================================================================ the frame commands (TU 6, 0x427150)
void CmdTogglePause(int)   // 0x414e10
{
	if (PG().pause) {
		Host().Resume();
		if (SoundSink *k = GetSoundSink()) k->Pause(false);   // SND1: 0x43c210
		Music_PlaySound(0x12f);
		return;
	}
	Music_PlaySound(0x12f);
	Host().Pause();
	if (SoundSink *k = GetSoundSink()) k->Pause(true);   // (it stops every effect, pause.wav too, as the original does)
}

void CmdRestart(int)   // 0x427150: "Restart the puzzle?" (0x406) with the stopwatches paused; Yes -> puzzle slot 27
{
	Host().PauseTimers();
	if (ShowMessageId(0x406, 4, -1) == 6) {
		Music_PlaySound(0x130);
		if (PG().puzzle) PG().puzzle->Restart();
		PG().log.push_back("restart");
	}
	Host().ResumeTimers();
}

void CmdHelp(int) { PostMessageA(TheApp().mainWnd, PB_WM_QUICKHELP, 0, 0); }   // 0x414e50

void CmdFreePuzzle(int id)   // 0x436430 (modes other than the workshop)
{
	GameState *gs = Game();
	if (!gs) return;
	if (PG().mode == 4) {
		if (gs->m_ee8 < 3) { ShowMessageId(0x412, 0, -1); return; }
		if (ShowMessageId(0x411, 4, -1) != 6) return;
		gs->m_ee8 -= 3;
	} else {
		if (ShowMessageId(0x3e9, 4, -1) != 6) return;
		gs->m_ee8--;
	}
	Music_PlaySound(0x132);
	gs->m_mapE48[(uint32_t)RandomG().reqKey] = 1;
	gs->m_bDirty = 1;
	CButton *w = Btn((unsigned)id);
	if (gs->m_ee8) BtnEnable((unsigned)id); else BtnDisable((unsigned)id);
	char s[16];
	std::snprintf(s, sizeof s, "%03d", gs->m_ee8);
	SetOverlayText(w, s);
	if (PG().puzzle) PG().puzzle->AutoSolve();
}

void CmdToggleHint(int) { if (CPuzzleScreen *s = CurPuzzleScreen()) s->ToggleHint(); }   // 0x414e70
void CmdContinue(int) { if (CPuzzleScreen *s = CurPuzzleScreen()) s->Continue(); }       // 0x414eb0

void RegisterPuzzleCommands()
{
	ScreenFramework &f = FW();
	f.commands[0x12f] = CmdTogglePause;
	f.commands[0x130] = CmdRestart;
	f.commands[0x131] = CmdHelp;
	f.commands[0x132] = CmdFreePuzzle;
	f.commands[0x133] = CmdToggleHint;
	f.commands[0x135] = CmdContinue;
}

} // namespace pb
