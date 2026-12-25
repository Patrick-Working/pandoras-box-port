// ui_story.cpp -- pb/story.h, milestone M9: the story path's screens (movie 40, mission 250, world map 400) and their objects.
#include "pb/story.h"
#include "pb/game_state.h"
#include "pb/media.h"
#include "pb/puzzle.h"
#include "pb/wide_frames.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace pb {

using namespace pbwin;

namespace {
GameState *Game() { return TheApp().game.get(); }   // g_005ba56c
CButton *Btn(unsigned id)
{
	CScreenObject *o = FW().Obj(id);
	return o && o->Type() == 1 ? static_cast<CButton *>(o) : nullptr;
}
HWND ScreenHwnd(int id)
{
	CScreen *s = FW().Scr(id);
	return s ? s->m_hWnd : nullptr;
}
} // namespace

// ================================================================ the video player (TU 19)
TestLog<std::string> g_videoLog;
bool g_introPlaying = false;   // g_005ba65c

namespace {
// VID1, only with a VideoSink: a movie was asked for and its end was not dealt with yet; it ended behind an open dialog
bool g_videoOpen = false, g_videoLeft = false;

void CloseVideo()   // the common part of 0x42e460 and 0x42e660: the sound back, the pointer back
{
	if (!g_videoOpen) return;
	g_videoOpen = false;
	if (SoundSink *s = GetSoundSink()) s->Pause(false);   // 0x43c210(0)
	ShowCursor(1);
}
} // namespace

void PlayVideo(const std::string &path, const RECT &rc)   // 0x42e260
{
	// PORT: without a movie player (pb/media.h VideoSink), or when it cannot play the file, the graph's "complete" event (EC_COMPLETE through
	// the notify message 0x40d) is posted at once, so the screens go on exactly as after the movie
	char b[64];
	std::snprintf(b, sizeof b, " %ld,%ld,%ld,%ld", (long)rc.left, (long)rc.top, (long)rc.right, (long)rc.bottom);
	g_videoLog.push_back(path + b);
	if (VideoSink *v = GetVideoSink()) {
		CloseVideo();
		if (SoundSink *s = GetSoundSink()) s->Pause(true);   // 0x43c210(1): a movie has its own sound
		ShowCursor(0);
		g_videoOpen = true;
		g_videoLeft = false;
		if (v->Play(path, rc)) return;   // the player posts the event at the movie's end
	}
	PostMessageA(TheApp().mainWnd, PB_WM_VIDEO_EVENT, 0, 0);
}

void VideoEvent()   // 0x42e460: the event loop of the graph; EC_COMPLETE / EC_USERABORT end the video
{
	ScreenFramework &f = FW();
	if (GetVideoSink()) {
		if (!g_videoOpen) return;   // (a click came first: StopVideo has dealt with it)
		CloseVideo();
		g_videoLeft = !f.modal.empty();
	} else {
		ShowCursor(1);
	}
	if (f.modal.empty()) {
		if (auto *m = dynamic_cast<CMovieScreen *>(f.Current())) m->OnMovieDone(1);
		return;
	}
	if (f.modal.back()) SendMessageA(f.modal.back()->m_hWnd, PB_WM_ENDMODAL, 0, 0);   // SendMessage(top dialog, 0x8066)
}

void StopVideo()   // 0x42e660: no event follows, the screen goes on at once
{
	VideoSink *v = GetVideoSink();
	if (!v) return;
	ScreenFramework &f = FW();
	v->Stop();
	CloseVideo();
	g_videoLeft = !f.modal.empty();
	if (f.modal.empty()) {
		if (f.current == 0x28)
			if (auto *m = dynamic_cast<CMovieScreen *>(f.Current())) m->OnMovieDone(0);
	} else if (f.modal.back()) {
		SendMessageA(f.modal.back()->m_hWnd, PB_WM_ENDMODAL, 0, 0);
	}
}

bool VideoPlaying()
{
	VideoSink *v = GetVideoSink();
	return v && v->Playing();
}

void VideoIdle()
{
	// PORT: the original's dialogs did not hear the 0x8066 that is SENT here (their loop 0x4f4460 only looks at posted messages), so a movie that
	// ended behind the quit question left the empty movie screen standing until the next click
	if (!g_videoLeft || !FW().modal.empty()) return;
	g_videoLeft = false;
	if (auto *m = dynamic_cast<CMovieScreen *>(FW().Current())) m->OnMovieDone(1);
}

void AbandonVideo()
{
	if (VideoSink *v = GetVideoSink()) v->Stop();
	if (g_videoOpen) ShowCursor(1);
	g_videoOpen = g_videoLeft = false;
}

std::vector<RECT> OpenDialogRects()
{
	std::vector<RECT> r;
	auto add = [&](HWND h) {
		RECT w;
		if (h && IsWindowVisible(h) && GetWindowRect(h, &w)) r.push_back(w);
	};
	for (auto &kv : FW().dialogs) add(kv.first);
	for (CScrDialog *d : FW().modal)
		if (d && !FW().dialogs.count(d->m_hWnd)) add(d->m_hWnd);
	return r;
}

// ================================================================ CMovieScreen (TU 14)
bool CMovieScreen::Enter(HWND h, Surface *back)   // 0x424480
{
	ShowCursor(0);
	InvalidateRect(TheApp().mainWnd, nullptr, 0);
	bool r = CScreen::Enter(h, back);
	m_surf90.Clear(0);
	return r;
}

bool CMovieScreen::Leave(int next)   // 0x4244d0
{
	ShowCursor(1);
	return CScreen::Leave(next);
}

LRESULT CMovieScreen::HandleMsg(HWND h, UINT msg, WPARAM wp, LPARAM lp, bool def)   // 0x4244f0
{
	switch (msg) {
	case WM_LBUTTONDOWN: case WM_RBUTTONDOWN: case WM_MBUTTONDOWN:
		g_videoLog.push_back("stop");   // f_0042e660
		StopVideo();
		return 0;
	}
	return CScreen::HandleMsg(h, msg, wp, lp, def);
}

bool CMovieScreen::Paint(const PAINTSTRUCT &ps)   // 0x424530
{
	m_surf90.Clear(0);
	return CScreen::Paint(ps);
}

void CMovieScreen::OnMovieDone(int) {}   // 0x424470

// ================================================================ CLevelAnimScreen (TU 9, screen 40)
bool CLevelAnimScreen::Enter(HWND h, Surface *back)   // 0x4191e0 (equivalent row)
{
	static const char *const kMovies[8] = {"open.avi", "int01.avi", "int02.avi", "int03.avi", "int04.avi", "int05.avi", "int06.avi", "int07.avi"};
	bool r = CMovieScreen::Enter(h, back);
	m_busy = true;
	// the back buffer to the window (BitBlt of g_005ba668): the pbwin paint cycle shows it with the next WM_PAINT
	InvalidateRect(TheApp().mainWnd, nullptr, 0);
	std::string name;
	RECT rc;
	GameState *g = Game();
	if (g_introPlaying) {
		m_frame.Load("aviback.png", FW().ScreensDir(), 0, 0, 1);
		name = kMovies[0];
		rc = RECT{0xb0, 0x84, 0x1c0, 0x150};
	} else if (g) {
		m_frame.Load("aviback.png", FW().ScreensDir(), 0, 0, 1);
		InsertBelowTop(0xfa);
		int lv = g->m_nLevel;
		// (the clip names indexed by the level from the label one entry before the table: level 1 = "open.avi")
		name = lv >= 1 && lv <= 8 ? kMovies[lv - 1] : kMovies[0];   // PORT: a level outside 1..8 read outside the table
		rc = RECT{0xb0, 0x84, 0x1c0, 0x150};
	} else {
		name = "msindeo.avi";
		rc = RECT{0x50, 0x3c, 0x280, 0x1e0};
	}
	std::string path = TheApp().root ? TheApp().root->FirstDiskDirName(name) : std::string();
	path += "\\";
	path += name;
	PlayVideo(path, rc);
	m_busy = false;
	return r;
}

bool CLevelAnimScreen::Leave(int next)   // 0x4194f0
{
	m_frame.Destroy();
	return CMovieScreen::Leave(next);
}

LRESULT CLevelAnimScreen::HandleMsg(HWND h, UINT msg, WPARAM wp, LPARAM lp, bool def)   // 0x419510
{
	switch (msg) {
	case WM_LBUTTONDOWN: case WM_RBUTTONDOWN: case WM_MBUTTONDOWN:
		g_videoLog.push_back("stop");
		StopVideo();
		return 0;
	}
	return CMovieScreen::HandleMsg(h, msg, wp, lp, def);
}

bool CLevelAnimScreen::Paint(const PAINTSTRUCT &ps)   // 0x419550: the frame picture, then the base screen's paint (not CMovieScreen's)
{
	RECT r = ps.rcPaint;
	if (m_frame.HasPixels()) m_surf90.BitBlt(r.left, r.top, r.right - r.left, r.bottom - r.top, &m_frame, r.left, r.top, kRopSrcCopy);
	return CScreen::Paint(ps);
}

void CLevelAnimScreen::OnMovieDone(int)   // 0x4195d0
{
	if (g_introPlaying) {
		g_introPlaying = false;
		GoBack(1);
		return;
	}
	App &a = TheApp();
	if (a.game) {
		if (a.game->m_nLevel != 8) {
			GoBack(1);
			return;
		}
		a.game->Commit();
	}
	a.game.reset();
	GotoScreen(100, true, -1);
}

// ================================================================ CStoryElement (TU 27)
CStoryElement::CStoryElement(int id, RECT rc, int nText, int action)   // 0x4401a0
	: CScreenObject(id, rc, 0), f80(action)
{
	f8c = nText % 10;
	f88 = ((nText - nText % 10) % 100) / 10;
	s40 = LangString((uint32_t)nText);
	rc90 = m_rc;
	InflateRect(&rc90, -15, -15);
}

// PORT (UIX4, docs/PORT_SIZES.md): the wide view's story in letters of 18, a size less for each line a page has too many (never under the disc's 14)
void CStoryElement::WideFonts()
{
	if (!g_wideScreens || !f78) return;
	const int room = (int)(rc90.bottom - rc90.top);
	for (int em = wideframes::kTextEm;; em--) {
		DeleteObject(f78);
		DeleteObject(f7c);
		f78 = MakeFontFromStrings(0x1f, 0x20, 0x23, 0x24, -em);
		f7c = MakeFontFromStrings(0x1f, 0x26, 0x23, 0x24, -em);
		t44.SetFonts(f78, f7c);
		HDC dc = CreateSurfaceDC(m24);
		t44.Wrap(dc, rc90.right - rc90.left);
		DeleteDC(dc);
		m_em = em;
		if (em <= 14 || ((int)t44.Lines().size() - 1) * (t44.LineHeight() + 4) <= room) return;
	}
}

void CStoryElement::SetStoryText(int n)   // 0x440360
{
	Music_Prop(0x43c070, -1, -1);   // f_0043c070 Music_StopStory (PORT: the silent facade records it)
	f8c = n % 10;
	f88 = ((n - n % 10) % 100) / 10;
	s40 = LangString((uint32_t)n);
	s40 += "\r";   // (then `+= (char)0`: the CStr's text ends there)
	t44.SetText(s40);
	HDC dc = CreateSurfaceDC(m24);
	t44.Wrap(dc, rc90.right - rc90.left);
	DeleteDC(dc);
	WideFonts();
	FW().log.push_back("story music " + std::to_string(f8c) + " " + std::to_string(f88));   // f_0043c000
	if (SoundSink *s = GetSoundSink()) s->SetStory(f8c, f88);
}

void CStoryElement::SetTextRect(const RECT &r)   // 0x440470
{
	rc90 = r;
	HDC dc = CreateSurfaceDC(m24);
	t44.Wrap(dc, rc90.right - rc90.left);
	DeleteDC(dc);
	WideFonts();
}

bool CStoryElement::Init(int screenId, const Surface &bmp)   // 0x4404d0
{
	CScreenObject::Init(screenId, bmp);
	f78 = MakeFontFromStrings(0x1f, 0x20, 0x23, 0x24, -14);
	f7c = MakeFontFromStrings(0x1f, 0x26, 0x23, 0x24, -14);
	s40 += "\r";
	t44.SetFonts(f78, f7c);
	t44.SetText(s40);
	rc90 = m_rc;
	InflateRect(&rc90, -15, -15);
	HDC dc = CreateSurfaceDC(bmp);
	t44.Wrap(dc, rc90.right - rc90.left);
	DeleteDC(dc);
	RebuildBackground();
	return true;
}

bool CStoryElement::Exit()   // 0x4405c0
{
	Music_Prop(0x43c070, -1, -1);   // Music_StopStory 0x43c070
	DeleteObject(f78);
	DeleteObject(f7c);
	f78 = f7c = nullptr;
	return true;   // (the original does not call the base Exit: m_bShown stays set)
}

void CStoryElement::RebuildBackground()   // 0x4405e0
{
	m30.Create(m_rc.right - m_rc.left, m_rc.bottom - m_rc.top, 16);
	m30.Clear(0);
	m38.Load("storyalpha0.bmp", FW().ScreensDir(), 0, 0, 1);
}

void CStoryElement::SetRect(const RECT &r)   // 0x440710
{
	CScreenObject::SetRect(r);
	RebuildBackground();
}

bool CStoryElement::Draw(const PAINTSTRUCT &ps)   // 0x440730 (partial row; checked by the retail picture A02)
{
	if (!m_bShown) return true;
	RECT t;
	if (!IntersectRect(&t, &m_rc, &ps.rcPaint)) return true;
	m24.AlphaBlend(m_rc.left, m_rc.top, m_rc.right - m_rc.left, m_rc.bottom - m_rc.top, &m30, &m38, 0, 0, -1, -1);
	if (s40.empty()) return true;
	HDC dc = CreateSurfaceDC(m24);
	SetTextAlign(dc, 0x18);
	SetTextColor(dc, 0x81d2f3);
	SetBkColor(dc, 0);
	SetBkMode(dc, TRANSPARENT);
	HGDIOBJ old = SelectObject(dc, (HGDIOBJ)f78);
	int x = rc90.left, y = rc90.top + 0x12 + (m_em - 14);
	const std::string &buf = t44.Text();
	for (const TlLine &ln : t44.Lines()) {
		if (ln.Len() != 1 && ln.first >= 0 && ln.first < (int)buf.size()) {
			int n = std::min(ln.Len(), (int)buf.size() - ln.first);
			if (ln.bold) {
				HGDIOBJ o = SelectObject(dc, (HGDIOBJ)f7c);
				TextOutA(dc, x, y, buf.data() + ln.first, n);
				SelectObject(dc, o);
			} else {
				TextOutA(dc, x, y, buf.data() + ln.first, n);
			}
		}
		y += t44.LineHeight() + 4;
	}
	SelectObject(dc, old);
	DeleteDC(dc);
	return true;
}

LRESULT CStoryElement::HandleMsg(HWND h, UINT msg, WPARAM w, LPARAM l, bool d)   // 0x440950
{
	POINT pt;
	switch (msg) {
	case WM_KEYDOWN:
		if ((w == VK_RETURN || w == VK_SPACE) && f80) {
			Music_PlaySound(0x15);
			RunCommand((unsigned)f80, m_nId);
		}
		break;
	case WM_LBUTTONDOWN:
		pt.x = (short)LOWORD(l); pt.y = (short)HIWORD(l);
		if (PtInRect(&m_rc, pt)) f84 = true;
		break;
	case WM_LBUTTONUP:
		if (!f84) {
			if (d) return DefWindowProcA(h, msg, w, l);
		} else {
			pt.x = (short)LOWORD(l); pt.y = (short)HIWORD(l);
			f84 = false;
			if (PtInRect(&m_rc, pt) && f80) {
				Music_PlaySound(0x15);
				RunCommand((unsigned)f80, m_nId);
			}
		}
		return 0;
	}
	return DefWindowProcA(h, msg, w, l);
}

// ================================================================ CMissionScreen (TU 13, screen 250)
static const RECT kStoryBox{148, 111, 650, 486};   // g_005bab78

bool CMissionScreen::Enter(HWND h, Surface *back)   // 0x423ef0
{
	CScreen::Enter(h, back);
	GameState *g = Game();
	int lv = g ? g->m_nLevel : 1;
	char s[32];
	std::snprintf(s, sizeof s, "box%d0.bmp", lv);
	m_box.Load(s, FW().ScreensDir(), 0, 0, 1);
	m_box.SetBitDepth(16);
	if (g && lv >= 1 && lv <= 7) {   // m_anMissionBox[level] = m_ebc[level - 1] (PORT: the index checked)
		g->m_ebc[lv - 1] = 1;
	}
	SetTimer(TheApp().mainWnd, (UINT_PTR)m_nId, 2000, nullptr);
	return true;
}

bool CMissionScreen::Leave(int next)   // 0x423fd0
{
	RemoveObject(0xfa);
	RemoveObject(0x15f);
	FW().objects.erase(0x15f);   // f_004fbe40: unregistered and deleted
	m_box.Destroy();             // PORT: the original kept the picture until the screen object died
	return CScreen::Leave(next);
}

bool CMissionScreen::Paint(const PAINTSTRUCT &ps)   // 0x424010
{
	if (m_box.HasPixels()) m_surf90.BitBlt(0, 0, 800, 600, &m_box, 0, 0, kRopSrcCopy);
	return CScreen::Paint(ps);
}

LRESULT CMissionScreen::HandleMsg(HWND h, UINT msg, WPARAM wp, LPARAM lp, bool def)   // 0x424080
{
	if (msg == WM_TIMER) {
		GameState *g = Game();
		int lv = g ? g->m_nLevel : 1;
		ScreenFramework &f = FW();
		CStoryElement *dlg = new CStoryElement(0xfb, kStoryBox, lv * 10 + 0x76d, 0);
		f.objects[0x15f].reset(dlg);   // f_004fbf00(dlg, 0x15f)
		AddObject(0xfa);
		if (CButton *w = Btn(0xfa)) {   // MoveTextR(0, 1): the label one pixel down
			if (g_wideScreens) {
				const int width = wideframes::ButtonWidth(*w, 160);
				wideframes::LargerButton(*w, RECT{401 - width / 2, 509, 401 - width / 2 + width, 509 + wideframes::kButtonH});
			} else
			w->txt.y += 1;
			if (w->m_bShown) w->Invalidate();
		}
		AddObject(0x15f);
		KillTimer(h, (UINT_PTR)m_nId);
		FW().opening = true;                                      // PORT (UIX4): (as CScreen::Enter)
		SetFocusObject(0xfa);
		FW().opening = false;
		dlg->SetStoryText(lv * 10 + 0x76d);
		InvalidateRect(h, nullptr, 0);
	}
	return CScreen::HandleMsg(h, msg, wp, lp, def);
}

// ================================================================ the world map (TU 12, screen 400)
// the city table g_005ba8a0 ($E 0x41e050): {label anchor, map point, label grows right}; the map reads it through the
// label g_005ba890 = the table - 16 (ids from 1: record id - 1)
static const CitySpot kCities[36] = {
	{{0x27e, 0x54}, {0x275, 0x59}, true}, {{0x2d6, 0xbd}, {0x2e3, 0xb8}, false}, {{0x1ed, 0x103}, {0x1e0, 0xff}, true},
	{{0x299, 0x13e}, {0x28c, 0x13a}, true}, {{0x2a1, 100}, {0x294, 0x60}, true}, {{0x1c2, 0x10d}, {0x1cf, 0x109}, false},
	{{0x255, 0x110}, {0x248, 0x10c}, true}, {{0x24a, 0x4b}, {0x23d, 0x51}, true}, {{0x2a3, 0x9c}, {0x296, 0x99}, true},
	{{0x19, 0x13c}, {0xc, 0x132}, true}, {{0x1dc, 0xe9}, {0x1cf, 0xe5}, true}, {{0x2d7, 0xf8}, {0x2e2, 0xf5}, false},
	{{0x252, 0x6e}, {0x255, 0x5c}, false}, {{0x1d5, 0x192}, {0x1c8, 0x18e}, true}, {{0xdb, 400}, {0xce, 0x18c}, true},
	{{0x24f, 0xb9}, {0x242, 0xb5}, true}, {{0x73, 299}, {0x80, 0x127}, false}, {{0x27e, 0x91}, {0x28b, 0x8d}, false},
	{{0x1e9, 0xb9}, {0x1de, 0xb5}, true}, {{0x1f1, 0x16d}, {0x1e4, 0x169}, true}, {{0xd9, 0xe7}, {0xcc, 0xe3}, true},
	{{599, 0x7f}, {0x264, 0x7b}, false}, {{599, 0x7f}, {0x264, 0x7b}, false}, {{0xd9, 0xe7}, {0xcc, 0xe3}, true},
	{{0x124, 0x1af}, {0x117, 0x1ab}, true}, {{0x2ae, 0xad}, {0x2a1, 0xa9}, true}, {{0x1d4, 0xa1}, {0x1c9, 0x9d}, true},
	{{0x5a, 0xe9}, {0x4d, 0xee}, true}, {{0x80, 0xff}, {0x73, 0xfb}, true}, {{0x2c4, 0x10d}, {0x2b7, 0x109}, true},
	{{0x2f2, 0x1cb}, {0x2ff, 0x1c7}, false}, {{0x31, 0x1a0}, {0x24, 0x19c}, true}, {{0x2d7, 0xf8}, {0x2e2, 0xf5}, false},
	{{0x5c, 0xcc}, {0x4f, 200}, true}, {{0x2c2, 0x84}, {0x2b5, 0x80}, true}, {{0xf6, 0x7c}, {0xe9, 0x78}, true}};

const CitySpot &CitySpotOf(int city)
{
	static const CitySpot none{{0, 0}, {0, 0}, true};
	return city >= 1 && city <= 36 ? kCities[city - 1] : none;   // PORT: an id outside the table read neighbouring data
}

namespace {
struct LevelIcon { const char *up, *down, *upMask, *downMask; POINT pos, textPos; };   // g_005ba798[7]
const LevelIcon kIcons[7] = {
	{"440u.bmp", "440d.bmp", "440ua.bmp", "440ua.bmp", {7, 63}, {38, 137}},
	{"441u.bmp", "441d.bmp", "440ua.bmp", "440ua.bmp", {80, 63}, {111, 137}},
	{"442u.bmp", "442d.bmp", "440ua.bmp", "440ua.bmp", {153, 63}, {184, 137}},
	{"443u.bmp", "443d.bmp", "440ua.bmp", "440ua.bmp", {226, 63}, {257, 137}},
	{"444u.bmp", "444d.bmp", "440ua.bmp", "440ua.bmp", {299, 63}, {330, 137}},
	{"445u.bmp", "445d.bmp", "440ua.bmp", "440ua.bmp", {372, 63}, {403, 137}},
	{"446u.bmp", "446d.bmp", "440ua.bmp", "440ua.bmp", {445, 63}, {476, 137}}};

bool SolvedOnMap(GameState *g, int key)   // m_mapDE8 find + value
{
	auto it = g->m_mapDE8.find((uint32_t)key);
	return it != g->m_mapDE8.end() && it->second;
}

std::vector<int> LevelCities(GameState *g)   // the level's city ids (puzzle.dat: the level record's list of group keys)
{
	std::vector<int> out;
	uint32_t base = (uint32_t)g->m_nLevel * 10000;
	for (int32_t k : Levels().levels[base].v) out.push_back((int)((k - (int32_t)base) / 100));
	return out;
}
} // namespace

void CMapScreen::OnEntered()   // 0x405340 FirstVisitHelp (one body for the map, city, gallery, practice and random screens)
{
	GameState *g = Game();
	if (!g) return;   // PORT: the original dereferenced the missing state
	auto it = g->m_mapD78.find((uint32_t)m_nId);
	if (it == g->m_mapD78.end() || !it->second) {
		SetCursor(FW().wait);
		PostMessageA(m_hWnd, PB_WM_QUICKHELP, 0, 0);
	}
	g->m_mapD78[(uint32_t)m_nId] = 1;
	g->m_bDirty = 1;
}

// PORT (UIX4, docs/PORT_SIZES.md): the wide view's map: names and legend in letters of 18, the marks and the ring a quarter larger, in the legend too
namespace {
constexpr double kMarks = 1.25;
constexpr int kLegendX = 512, kLegendY[3] = {463, 488, 512};   // its texts begin; the middles of its rows
}
void CMapScreen::WideEnter()
{
	for (HFONT *f : {&m_font398, &m_font3a0}) {
		DeleteObject(*f);
		*f = MakeFontFromStrings(0x1f, 0x20, 0x23, 0x24, -wideframes::kTextEm);
	}
	wideframes::Enlarge(m_marker, kMarks);
	wideframes::Enlarge(m_markerMask, kMarks);
	if (!m_surf88.HasPixels() || m_surf88.Width() != 800 || m_surf88.Height() != 600) return;
	m_disc = m_surf88;
	m_pieces.clear();
	wideframes::Piece(m_pieces, m_disc, 0, 0, RECT{0, 0, 800, 600});
	static const RECT kMark[3] = {{478, 449, 505, 476}, {482, 479, 500, 496}, {483, 502, 500, 520}};   // the ring, the ball, the star
	for (int k = 0; k < 3; k++) {
		const RECT &r = kMark[k];
		wideframes::Piece(m_pieces, m_disc, r, 492 - (int)((r.right - r.left) * kMarks / 2), kLegendY[k] - (int)((r.bottom - r.top) * kMarks / 2), RECT{475, 447, 672, 524}, kMarks);
	}
	Surface s;
	if (wideframes::Compose(s, 800, 600, nullptr, m_pieces)) m_surf88 = s;
	else m_pieces.clear();
}

bool CMapScreen::Enter(HWND h, Surface *back)   // 0x41ed00 (equivalent row)
{
	ScreenFramework &f = FW();
	GameState *g = Game();
	Directory *media = f.ScreensDir();
	Music_SetLocation(400);
	m_bWalking = false;
	m_redPen = CreatePen(0, 5, 0xff);
	m_blackPen = CreatePen(0, 5, 0);
	CScreen::Enter(h, back);
	if (!g) return true;   // PORT: the original dereferenced the missing state
	g->m_eec = (uint32_t)m_nId;   // the resume screen (0x41edb2: mov [eax + 0xeec], ecx)
	g->m_bDirty = 1;
	m_busy = true;
	m_foot.Load("405.bmp", media, 0, 0, 1);
	m_footMask.Load("405a.bmp", media, 0, 0, 1);
	m_surf2dc.Load("406a.bmp", media, 0, 0, 1);
	m_foot.SetBitDepth(16);
	m_path.clear();
	m_seaStrip[0].Load("serpent1.png", media, 0, 0, 1);
	m_seaStrip[1].Load("serpent2.png", media, 0, 0, 1);
	m_seaStrip[0].BuildMask(0xff0000);
	m_seaStrip[1].BuildMask(0xff0000);
	// PORT15 (docs/PORT_M15.md job 3e): the two sea creatures as Enter 0x41ed00 sets them up (36 / 63 frames, 15 per second, at
	// 33,318 / 38,486, no loop); which comes first is rand() % 2, its time 3000 + rand() % 2000 ms after Enter (before PORT15 the first
	// rand() call was missing and nothing was drawn)
	m_sea[0].SetStripSurface(&m_seaStrip[0], 0x24, (int)((unsigned)m_seaStrip[0].Width() / 0x24));
	m_sea[0].SetFrame(0);
	m_sea[0].SetFrameRate(15.0f);
	m_sea[0].SetPosition(33.0f, 318.0f);
	m_sea[0].SetVelocity(0, 0);
	m_sea[0].SetFirstFrame(0);
	m_sea[0].SetLastFrame(0x23);
	m_sea[0].loop = false;
	m_sea[1].SetStripSurface(&m_seaStrip[1], 0x3f, (int)((unsigned)m_seaStrip[1].Width() / 0x3f));
	m_sea[1].SetFrame(0);
	m_sea[1].SetFrameRate(15.0f);
	m_sea[1].SetPosition(38.0f, 486.0f);
	m_sea[1].SetVelocity(0, 0);
	m_sea[1].SetFirstFrame(0);
	m_sea[1].SetLastFrame(0x3e);
	m_sea[1].loop = false;
	m_seaCur = std::rand() % 2;
	{
		int r = std::rand() % 2000;
		m_seaNext = timeGetTime() + 3000 + (uint32_t)r;
	}
	m_seaPos = POINT{0, 0};
	for (int i = 0; i < 7; i++) {
		m_iconUp[i].Load(kIcons[i].up, media, 0, 0, 1);
		m_iconDown[i].Load(kIcons[i].down, media, 0, 0, 1);
		m_iconUpMask[i].Load(kIcons[i].upMask, media, 0, 0, 1);
		m_iconDownMask[i].Load(kIcons[i].downMask, media, 0, 0, 1);
		m_iconUp[i].SetBitDepth(16);
		m_iconDown[i].SetBitDepth(16);
		m_levelName[i] = LangString((uint32_t)(i + 0x1ae));
	}
	int lv = std::max(1, std::min(7, g->m_nLevel));   // PORT: the tables have 7 rows
	char s[32];
	std::snprintf(s, sizeof s, "%ds.bmp", g->m_nLevel + 0x1b7);
	m_current.Load(s, media, 0, 0, 1);
	m_current.SetBitDepth(16);
	m_surf2b4.Load("447.png", media, 0, 0, 1);
	m_surf2b4.SetBitDepth(16);
	int n = lv - 1, j;
	for (j = 0; j < n; j++) {   // the finished levels' portraits: hot spots 0x1b8 + j (their status texts)
		const LevelIcon &k = kIcons[j];
		RECT r{k.pos.x, k.pos.y, k.pos.x + m_iconUp[j].Width(), k.pos.y + m_iconUp[j].Height()};
		f.objects[(unsigned)(j + 0x1b8)].reset(new CHotSpot((j + 0x1b8), r, j + 0x1b8, j + 0x1b8, 0));
		AddObject(j + 0x1b8);
	}
	for (j = n + 1; j < 7; j++) {   // the later levels' portraits: hot spots 0x5aa + j
		const LevelIcon &k = kIcons[j];
		RECT r{k.pos.x, k.pos.y, k.pos.x + m_iconUp[j].Width(), k.pos.y + m_iconUp[j].Height()};
		f.objects[(unsigned)(j + 0x5aa)].reset(new CHotSpot((j + 0x5aa), r, j + 0x5aa, j + 0x5aa, 0));
		AddObject(j + 0x5aa);
	}
	if (CButton *b7 = Btn(0x708)) {   // the current level's portrait: button 0x708 over it (64 x 64)
		const LevelIcon &k = kIcons[lv - 1];
		b7->SetRect(RECT{k.pos.x, k.pos.y, k.pos.x + 0x40, k.pos.y + 0x40});
		AddObject(0x708);
		b7->SetStatusTextId((unsigned)(g->m_nLevel + 0x5b3));
		b7->m_bSound = false;
	}
	m_font398 = MakeFontFromStrings(0x1f, 0x20, 0x23, 0x24, -12);
	m_font39c = MakeFontFromStrings(0x1f, 0x20, 0x23, 0x24, -24);
	m_font3a0 = MakeFontFromStrings(0x1f, 0x20, 0x23, 0x24, -12);
	m_line1 = LangString(0x1c2);
	m_line2 = LangString(0x1c3);
	m_line3 = LangString(0x1c4);
	m_levelTitle = LangString((uint32_t)(g->m_nLevel + 0x1b8));
	m_pathDotName = "403b.bmp";
	m_pathDot.Load(m_pathDotName, media, 0, 0, 1);
	m_pathDot.SetBitDepth(16);
	m_pathDotMask.Load("403ua.bmp", media, 0, 0, 1);
	m_marker.Load("402.bmp", media, 0, 0, 1);
	m_marker.SetBitDepth(16);
	m_markerMask.Load("402a.bmp", media, 0, 0, 1);
	if (g_wideScreens) WideEnter();
	std::vector<int> cities = LevelCities(g);
	for (int id : cities) {   // every city of the level: its name label (0x1cc + id) and its button enabled
		f.objects[(unsigned)(id + 0x1cc)].reset(new CCityNameObject(id + 0x1cc));
		if (CButton *b = Btn((unsigned)(id + 400))) b->Enable();
	}
	// the cities shown: the level's route (developer flag g_005ba4b2 is 0 in the retail exe: never all cities)
	std::vector<int> v;
	int base = g->m_nLevel * 10000;
	auto show = [&](int id) { AddObject(id + 0x1cc); AddObject(id + 400); v.push_back(id); };
	auto sv = [&](int k) { return SolvedOnMap(g, k); };
	if (IsTestPlayer(g)) for (int id : cities) show(id);   // PORT: every city of the level (the developer flag's way)
	else switch (g->m_nLevel) {
	case 1:
		show(21); if (!sv(base + 2100)) break;
		show(6); if (!sv(base + 600)) break;
		show(16); if (!sv(base + 1600)) break;
		show(22); if (!sv(base + 2200)) break;
		show(10);
		break;
	case 2:
		show(14);
		if (sv(base + 1400)) {
			show(27); show(24); show(25);
			if (sv(base + 2700) && sv(base + 2400) && sv(base + 2500)) show(13);
		}
		break;
	case 3:
		show(23); show(12); show(11); show(15);
		if (sv(base + 2300) && sv(base + 1200) && sv(base + 1100) && sv(base + 1500)) show(2);
		break;
	case 4:
		show(9); show(19); show(7); show(31);
		if (sv(base + 900) && sv(base + 1900) && sv(base + 700) && sv(base + 3100)) show(29);
		break;
	case 5:
		show(18); show(5); show(32); show(3);
		if (sv(base + 1800) && sv(base + 500) && sv(base + 3200) && sv(base + 300)) show(30);
		break;
	case 6:
		show(1); show(8); show(33); show(28);
		if (sv(base + 100) && sv(base + 800) && sv(base + 3300) && sv(base + 2800)) show(20);
		break;
	case 7:
		show(26); if (!sv(base + 2600)) break;
		show(17); if (!sv(base + 1700)) break;
		show(4); if (!sv(base + 400)) break;
		show(35); if (!sv(base + 3500)) break;
		show(34);
		break;
	}
	for (int id : v) {
		CButton *bt = Btn((unsigned)(id + 400));
		if (!bt) continue;
		const CitySpot &c = CitySpotOf(id);
		bt->SetRect(RECT{c.mark.x - 7, c.mark.y - 7, 0, 0});
		if (sv(base + id * 100)) {
			// PORT15 (docs/PORT_M15.md job 3e): the found piece's star face, as Enter does it (bt->LoadFaces(f300) 0x501a50: the five
			// names of +0x300, "403b.bmp" then four cleared ones); before, only logged (the map showed the plain dot at New York)
			FW().log.push_back("map: solved face " + m_pathDotName + " for city " + std::to_string(id));
			char names[5][0x1c] = {};
			std::snprintf(names[0], sizeof names[0], "%s", m_pathDotName.c_str());
			bt->LoadFaces(names);
		}
		if (g_wideScreens) {                                      // PORT (UIX4): the mark anew from the disc, larger
			char names[5][0x1c] = {};
			std::snprintf(names[0], sizeof names[0], "%s", sv(base + id * 100) ? m_pathDotName.c_str() : "401b.bmp");
			bt->m_disc = bt->m_discMask = Surface();
			for (ShownPictures &p : bt->m_pieces) p.clear();
			bt->LoadFaces(names);
			wideframes::LargerStrip(*bt, c.mark.x, c.mark.y, kMarks);
		}
		bt->SetStatusTextId(g->m_ed8 == id ? 400u : (sv(base + id * 100) ? 0x192u : 0x191u));
	}
	m_busy = false;
	for (int id : cities)
		if (CButton *b = Btn((unsigned)(id + 400))) {   // SetShowCaption(false)
			b->m_bShowCaption = false;
			if (b->m_bShown) b->Invalidate();
		}
	InvalidateRect(m_hWnd, nullptr, 0);
	SetTimer(m_hWnd, (UINT_PTR)m_nId, 100, nullptr);
	return true;
}

bool CMapScreen::Leave(int next)   // 0x421b10
{
	ScreenFramework &f = FW();
	App &a = TheApp();
	m_marker.Destroy(); m_markerMask.Destroy(); m_pathDot.Destroy(); m_pathDotMask.Destroy();
	m_seaStrip[0].Destroy(); m_seaStrip[1].Destroy();
	m_sea[0].Unload(); m_sea[1].Unload();
	KillTimer(m_hWnd, (UINT_PTR)m_nId);
	if (a.game) {
		a.game->Commit();
		if (next == 100 && a.root) a.root->RemoveDir(1);
	}
	DeleteObject(m_redPen);
	DeleteObject(m_blackPen);
	if (a.game) {
		for (int id : LevelCities(a.game.get())) {
			RemoveObject(id + 400);
			RemoveObject(id + 0x1cc);
			f.objects.erase((unsigned)(id + 0x1cc));
		}
	}
	m_foot.Destroy(); m_footMask.Destroy(); m_surf2dc.Destroy();
	for (int i = 0; i < 7; i++) {
		m_iconUpMask[i].Destroy(); m_iconDownMask[i].Destroy(); m_iconUp[i].Destroy(); m_iconDown[i].Destroy();
	}
	m_surf2b4.Destroy();
	m_current.Destroy();
	int n = a.game ? a.game->m_nLevel - 1 : 0, j;
	for (j = 0; j < n; j++) { RemoveObject(j + 0x1b8); f.objects.erase((unsigned)(j + 0x1b8)); }
	for (j = n; j < 7; j++) { RemoveObject(j + 0x5aa); f.objects.erase((unsigned)(j + 0x5aa)); }
	if (next == 100) a.game.reset();
	RemoveObject(0x708);
	DeleteObject(m_font3a0);
	DeleteObject(m_font398);
	DeleteObject(m_font39c);
	m_font3a0 = m_font398 = m_font39c = nullptr;
	m_path.clear();
	m_bWalking = false;
	return CScreen::Leave(next);
}

bool CMapScreen::Paint(const PAINTSTRUCT &ps)   // 0x422130
{
	if (!m_f99 || m_busy) return false;
	GameState *g = Game();
	if (!g) return CScreen::Paint(ps);
	RECT rc = ps.rcPaint;
	m_surf90.BitBlt(rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top, &m_surf88, rc.left, rc.top, kRopSrcCopy);
	int lv = std::max(1, std::min(7, g->m_nLevel));
	int cur1 = lv - 1, i;
	for (i = 0; i < cur1; i++)
		m_surf90.AlphaBlend(kIcons[i].pos.x, kIcons[i].pos.y, m_iconUp[i].Width(), m_iconUp[i].Height(), &m_iconUp[i], &m_iconUpMask[i], 0, 0, -1, -1);
	for (i = cur1 + 1; i < 7; i++)
		m_surf90.AlphaBlend(kIcons[i].pos.x, kIcons[i].pos.y, m_iconDown[i].Width(), m_iconDown[i].Height(), &m_iconDown[i], &m_iconDownMask[i], 0, 0, -1, -1);
	m_surf90.BitBlt(kIcons[cur1].pos.x, kIcons[cur1].pos.y, m_current.Width(), m_current.Height(), &m_current, 0, 0, kRopSrcCopy);
	if (g_wideScreens) {
		if (!m_nameEdge) m_nameEdge = std::make_shared<wideframes::SoftEdge>();
		m_nameEdge->reach = wideframes::kNameReach;
		m_nameEdge->depth = wideframes::kNameDepth;
		m_nameEdge->Draw(m_surf90, m_font3a0, m_levelName[cur1], 0x1e, kIcons[cur1].textPos.x, kIcons[cur1].textPos.y + 5, rc);
	}
	HDC hdc = CreateSurfaceDC(m_surf90);
	SetTextAlign(hdc, 0x1e);
	SetTextColor(hdc, 0x64b0f8);
	SetBkColor(hdc, 0);
	SetBkMode(hdc, TRANSPARENT);
	HGDIOBJ old = SelectObject(hdc, (HGDIOBJ)m_font3a0);
	const std::string &nm = m_levelName[cur1];
	TextOutA(hdc, kIcons[cur1].textPos.x, kIcons[cur1].textPos.y + (g_wideScreens ? 5 : 0), nm.c_str(), (int)nm.size());
	SelectObject(hdc, (HGDIOBJ)m_font398);
	SetTextAlign(hdc, 0x18);
	SetTextColor(hdc, 0x103e);
	if (g_wideScreens) {
		const std::string *const lines[3] = {&m_line1, &m_line2, &m_line3};
		for (int k = 0; k < 3; k++) {
			const size_t from = std::min(lines[k]->size(), lines[k]->find_first_not_of(' '));   // (one of the disc's begins with a blank)
			TextOutA(hdc, kLegendX, wideframes::BaseLine(kLegendY[k], wideframes::kTextEm), lines[k]->c_str() + from, (int)(lines[k]->size() - from));
		}
	} else {
	TextOutA(hdc, 0x1f9, 0x1d2, m_line1.c_str(), (int)m_line1.size());
	TextOutA(hdc, 0x1f9, 0x1eb, m_line2.c_str(), (int)m_line2.size());
	TextOutA(hdc, 0x1f9, 0x204, m_line3.c_str(), (int)m_line3.size());
	}
	SelectObject(hdc, (HGDIOBJ)m_font39c);
	TextOutA(hdc, 0xd, 0x23c, m_levelTitle.c_str(), (int)m_levelTitle.size());
	SelectObject(hdc, old);
	DeleteDC(hdc);
	if (g->m_ed8) {   // the current-location marker centred on the city's button
		if (CScreenObject *o = FW().Obj((unsigned)(g->m_ed8 + 400))) {
			RECT r = *o->GetRect();
			int x = r.left - ((m_marker.Width() - r.right + r.left) >> 1), y = r.top - ((m_marker.Height() - r.bottom + r.top) >> 1);
			m_surf90.AlphaBlend(x, y, m_marker.Width(), m_marker.Height(), &m_marker, &m_markerMask, 0, 0, -1, -1);
		}
	}
	for (unsigned id : m_vec0c) {
		CScreenObject *o = FW().Obj(id);
		if (o && !o->Draw(ps)) return false;
	}
	if (m_seaPos.x != 0 || m_seaPos.y != 0) m_sea[m_seaCur].DrawTo(&m_surf90);   // PORT15: the moving sea creature (0x422130)
	if (m_bWalking) {
		AdvanceWalk();
		if (!m_f99) return false;
	}
	return StatusBarDraw();
}

void CMapScreen::Shown(ShownPictures &o) const   // PORT (HDG1): as Paint 0x422130
{
	const GameState *g = Game();
	if (!m_f99 || !g) return CScreen::Shown(o);
	if (m_pieces.empty()) AddShown(o, m_surf88, 0, 0);
	else wideframes::AddPieces(o, m_pieces, m_surf88, 0, 0, false);
	const int cur = std::max(1, std::min(7, (int)g->m_nLevel)) - 1;
	for (int i = 0; i < 7; i++) {
		const Surface &s = i < cur ? m_iconUp[i] : i > cur ? m_iconDown[i] : m_current;
		AddShown(o, s, RECT{0, 0, s.Width(), s.Height()}, kIcons[i].pos.x, kIcons[i].pos.y, false, i != cur);
	}
	for (unsigned id : m_vec0c)
		if (const CScreenObject *p = FW().Obj(id)) p->Shown(o);
}

LRESULT CMapScreen::HandleMsg(HWND h, UINT msg, WPARAM wp, LPARAM lp, bool def)   // 0x422560 (partial row in src_tu)
{
	// PORT15 (docs/PORT_M15.md job 3e): the sea creatures on every WM_TIMER (the map's 100 ms timer). One moves: its strip runs on
	// timeGetTime in seconds and its place is restored from the background (the rectangle of the WHOLE strip surface, as the
	// original) and invalidated; at its last frame it stops and the next comes 3000 + rand() % 2000 ms later. Else, once that time
	// has come: rand() % 2 picks the creature, the second at one of six places, the first anywhere inside one of ten boxes.
	static const POINT kSeaBox[20] = {   // g_005ba6c0 ($E 0x41d450): ten boxes, two corners each
		{0x6, 0xd1}, {0x6, 0x101}, {0x21, 0x13e}, {0x21, 0x13e}, {0x4d, 0x16d}, {0x4d, 0x16d}, {0x6, 0x1ca}, {0x6, 0x1ca}, {0x44, 0x203},
		{0x44, 0x203}, {0x11f, 0xb2}, {0x11f, 0xdf}, {0xec, 0xfe}, {0x115, 0x112}, {0x13d, 0x17b}, {0x15a, 0x20b}, {0x2b4, 0x204},
		{0x2b4, 0x204}, {0x223, 0x180}, {0x223, 0x180}};
	static const POINT kSeaSpot[6] = {   // g_005ba760 ($E 0x41d5b0)
		{0x1c, 0x14e}, {0x26, 0x1e6}, {0x26, 0x207}, {0x124, 0x1d1}, {0x124, 0x205}, {0x21b, 0x185}};
	if (msg == WM_TIMER) {
		if (m_seaPos.x != 0 || m_seaPos.y != 0) {
			m_seaClock = (int)timeGetTime();
			float fx, fy;
			m_sea[m_seaCur].GetPosition(&fx, &fy);
			RECT rc{(int)fx, (int)fy, 0, 0};
			rc.bottom = m_seaStrip[m_seaCur].Height() + rc.top;
			rc.right = m_seaStrip[m_seaCur].Width() + rc.left;
			m_sea[m_seaCur].Update((float)((double)m_seaClock * 0.001));
			m_surf90.BitBlt(rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top, &m_surf88, rc.left, rc.top, kRopSrcCopy);
			InvalidateRect(m_hWnd, &rc, 0);
			if ((unsigned)m_sea[m_seaCur].frame == m_sea[m_seaCur].last) {
				m_seaPos = POINT{0, 0};
				int r = std::rand() % 2000;
				m_seaNext = timeGetTime() + 3000 + (uint32_t)r;
			}
		} else if (timeGetTime() > m_seaNext) {
			m_seaCur = std::rand() % 2;
			m_seaClock = (int)timeGetTime();
			m_sea[m_seaCur].SetFrame(0);
			m_sea[m_seaCur].ResetClock();
			if (m_seaCur != 0) {
				int r = std::rand() % 6;
				m_seaPos = kSeaSpot[r];
			} else {
				int r = std::rand() % 10;
				int x0 = kSeaBox[2 * r].x, x1 = kSeaBox[2 * r + 1].x, y0 = kSeaBox[2 * r].y, y1 = kSeaBox[2 * r + 1].y;
				int x = x0 != x1 ? std::rand() % (x1 - x0) + x0 : x0;
				int y = y0 != y1 ? std::rand() % (y1 - y0) + y0 : y0;
				m_seaPos = POINT{x, y};
			}
			m_sea[m_seaCur].SetPosition((float)m_seaPos.x, (float)m_seaPos.y);
		}
	}
	return CScreen::HandleMsg(h, msg, wp, lp, def);
}

void CMapScreen::AdvanceWalk()   // 0x422830
{
	GameState *g = Game();
	if (m_pathPos == (int)m_path.size() - 1) {
		if (g) {
			g->m_ed8 = m_walkTo;
			g->m_bDirty = 1;
		}
		GotoScreen(0x1f4, true, 0);
		return;
	}
	double d = (double)timeGetTime() - m_walkStart;
	if (d > 150.0) {
		int n = (int)(d * 0.006666666666666667);
		unsigned idx = (unsigned)(m_pathPos += n);
		m_walkStart = (double)(n * 0x96) + m_walkStart;
		if (idx >= m_path.size()) m_pathPos = (int)m_path.size() - 1;
	}
	for (int i = 0; i < m_pathPos && i < (int)m_path.size(); i++)
		m_surf90.AlphaBlend(m_path[(size_t)i].x, m_path[(size_t)i].y, m_foot.Width(), m_foot.Height(), &m_foot, &m_footMask, 0, 0, -1, -1);
	InvalidateRect(m_hWnd, nullptr, 0);
}

void CMapScreen::StartWalk(int from, int to)   // 0x4229a0 (equivalent row)
{
	m_walkFrom = from;
	m_bWalking = true;
	m_walkTo = to;
	CScreenObject *oa = FW().Obj((unsigned)(from + 400)), *ob = FW().Obj((unsigned)(to + 400));
	RECT a = oa ? *oa->GetRect() : RECT{}, b = ob ? *ob->GetRect() : RECT{};
	POINT p1{(a.right - a.left) / 2 + a.left, (a.bottom - a.top) / 2 + a.top};
	POINT p2{(b.right - b.left) / 2 + b.left, (b.bottom - b.top) / 2 + b.top};
	InvalidateRect(m_hWnd, nullptr, 0);
	m_pathPos = 0;
	m_walkStart0 = m_walkStart = (double)timeGetTime();
	BuildPathLine(p1.x, p1.y, p2.x, p2.y);
	if (GameState *g = Game())
		for (int id : LevelCities(g))
			if (CButton *bt = Btn((unsigned)(id + 400))) {   // SetDisabled(true)
				bt->f2dd = true;
				if (bt->m_bShown) {
					if (!bt->bmp.HasPixels()) bt->CreateDisabled();
					bt->Invalidate();
				}
			}
}

void CMapScreen::BuildPathLine(int x0, int y0, int x1, int y1)   // 0x422c20
{
	double dx = x1 - x0, dy = y1 - y0, fx = x0, fy = y0;
	double len = std::sqrt((double)(y0 - y1) * (y0 - y1) + (double)(x0 - x1) * (x0 - x1)) * 0.06666666666666667;   // g_00586688 (exe bytes: 1/15)
	bool flat = (double)(x1 - x0) > (double)(y1 - y0);
	double sx = flat ? 1.0 : (double)(x1 - x0) / (double)(y1 - y0);
	double sy = flat ? (double)(y1 - y0) / (double)(x1 - x0) : 1.0;
	double t = (flat ? dx : dy) / len;
	sx = t * sx;
	sy = sy * t;
	fx += sx;
	fy += sy;
	double n = len - 1.0;
	int i = 0;
	if (0.0 < n) {
		do {
			m_path.push_back(POINT{(int)(fx - 3.0), (int)(fy - 3.0)});
			fx += sx;
			i++;
			fy += sy;
		} while (i < n);
	}
}

void CMapScreen::CityClicked(int objectId)   // 0x422f30 (command 0x190 of the city buttons 401 .. 435)
{
	int k = objectId - 400;
	GameState *g = Game();
	if (!g) return;
	if (g->m_ed8) {
		// PORT24: DeleteCityRecord 0x4289d0 itself (it was only logged): the record folder of the city left is removed from the player
		if (g->m_ed8 != k) {
			FW().log.push_back("delete city record " + std::to_string((g->m_ed8 + g->m_nLevel * 100) * 100));
			DeleteCityRecord(*g, (g->m_ed8 + g->m_nLevel * 100) * 100);
		}
		StartWalk(g->m_ed8, k);
		return;
	}
	g->m_ed8 = k;
	g->m_bDirty = 1;
	GotoScreen(0x1f4, true, 0);
}

// ================================================================ CCityNameObject (TU 12)
static HFONT g_labelFont = nullptr;   // g_005bab70
static int g_labelRefs = 0;           // g_005bab74

bool CCityNameObject::Init(int screenId, const Surface &bmp)   // 0x423040
{
	if (!CScreenObject::Init(screenId, bmp)) return false;
	if (g_labelRefs == 0) g_labelFont = MakeFontFromStrings(0x1f, 0x22, 0x23, 0x24, g_wideScreens ? -wideframes::kTextEm : -12);
	g_labelRefs++;
	m_text = LangString((uint32_t)m_nId);
	SIZE sz{0, 0};
	HDC dc = CreateSurfaceDC(bmp);
	if (dc) {
		HGDIOBJ old = SelectObject(dc, (HGDIOBJ)g_labelFont);
		GetTextExtentPoint32A(dc, m_text.c_str(), (int)m_text.size(), &sz);
		SelectObject(dc, old);
		DeleteDC(dc);
	}
	const CitySpot &c = CitySpotOf(m_nId - 0x1cc);
	m_rc.bottom = c.label.y;
	m_rc.top = m_rc.bottom - sz.cy;
	if (c.leftAlign) {
		m_rc.left = c.label.x;
		m_rc.right = m_rc.left + sz.cx;
	} else {
		m_rc.right = c.label.x;
		m_rc.left = m_rc.right - sz.cx;
	}
	m_rcLabel = m_rc;
	m_rcLabel.bottom += 3;
	m_rcLabel.top += 3;
	m_right = c.leftAlign;
	if (g_wideScreens) {
		// PORT (UIX4): the larger name beside its larger mark; on the mark's other side where it would cross the edge of the inserted map of Europe or of the screen
		const bool inset = c.mark.x > 535 && c.mark.x < 746 && c.mark.y > 40 && c.mark.y < 192;
		const int gap = std::abs(c.label.x - c.mark.x) + 2, right = inset ? 740 : c.mark.x < 535 && c.mark.y < 200 ? 530 : 794, left = inset ? 542 : 6;
		if (m_right && c.mark.x + gap + sz.cx > right) m_right = false;
		if (!m_right && c.mark.x - gap - sz.cx < left) m_right = true;
		// as the disc has it beside, over or under its mark; Dublin a little higher and Amsterdam in the middle of its mark: the two stand side by side
		m_rc.bottom = m_nId == 0x1cc + 1 ? c.mark.y + 6 : c.label.y + (m_nId == 0x1cc + 8 ? -2 : 2);
		m_rc.top = m_rc.bottom - sz.cy;
		m_rc.left = m_right ? c.mark.x + gap : c.mark.x - gap - sz.cx;
		m_rc.right = m_rc.left + sz.cx;
		m_rcLabel = RECT{m_rc.left - 2, m_rc.bottom - 18, m_rc.right + 2, m_rc.bottom + 6};
	}
	const int wide = m_rcLabel.right - m_rcLabel.left, small = g_wideScreens ? wide * 2 / 3 : wide;   // (the soft plate: made as large as the disc's, then enlarged)
	Directory *media = FW().ScreensDir();
	Surface mid, top, bot, left, right;
	left.Load("420l.bmp", media, 0, 0, 1);
	m_back.Create(wide, g_wideScreens ? (int)(m_rcLabel.bottom - m_rcLabel.top) : left.Height(), 16);
	m_back.Clear(0xa2bdd5);
	m_mask.Create(small, left.Height(), 8);
	m_mask.SetGrayPalette();
	mid.Load("420m.bmp", media, 0, 0, 1);
	top.Load("420t.bmp", media, 0, 0, 1);
	bot.Load("420b.bmp", media, 0, 0, 1);
	right.Load("420r.bmp", media, 0, 0, 1);
	unsigned mw = (unsigned)m_mask.Width();
	unsigned stepw = (unsigned)std::max(1, mid.Width());   // PORT: a missing piece of zero width looped forever
	for (unsigned x = 0; x < mw; x += stepw) {
		if (mw < (unsigned)mid.Width() + x) {
			m_mask.BitBlt((int)x, 0, (int)(mw - x), mid.Height(), &mid, 0, 0, kRopSrcCopy);
			m_mask.BitBlt((int)x, 0, (int)(mw - x), top.Height(), &top, 0, 0, kRopSrcCopy);
			m_mask.BitBlt((int)x, m_mask.Height() - bot.Height(), (int)(mw - x), bot.Height(), &bot, 0, 0, kRopSrcCopy);
		} else {
			m_mask.BitBlt((int)x, 0, mid.Width(), mid.Height(), &mid, 0, 0, kRopSrcCopy);
			m_mask.BitBlt((int)x, 0, top.Width(), top.Height(), &top, 0, 0, kRopSrcCopy);
			m_mask.BitBlt((int)x, m_mask.Height() - bot.Height(), bot.Width(), bot.Height(), &bot, 0, 0, kRopSrcCopy);
		}
	}
	m_mask.BitBlt(0, 0, left.Width(), left.Height(), &left, 0, 0, kRopSrcCopy);
	m_mask.BitBlt((int)mw - right.Width(), 0, right.Width(), right.Height(), &right, 0, 0, kRopSrcCopy);
	if (g_wideScreens) wideframes::Enlarge(m_mask, wide, (int)(m_rcLabel.bottom - m_rcLabel.top));
	InvalidateRect(ScreenHwnd(m_nScreenId), &m_rcLabel, 0);
	return true;
}

bool CCityNameObject::Exit()   // 0x423650
{
	if (--g_labelRefs == 0) {
		DeleteObject(g_labelFont);
		g_labelFont = nullptr;
	}
	m_back.Destroy();
	m_mask.Destroy();
	return CScreenObject::Exit();
}

LRESULT CCityNameObject::HandleMsg(HWND h, UINT u, WPARAM w, LPARAM l, bool d)   // 0x423690
{
	if (d) return DefWindowProcA(h, u, w, l);
	return 0;
}

bool CCityNameObject::Draw(const PAINTSTRUCT &)   // 0x4236c0
{
	m24.AlphaBlend(m_rcLabel.left, m_rcLabel.top, m_rcLabel.right - m_rcLabel.left, m_rcLabel.bottom - m_rcLabel.top, &m_back, &m_mask, 0, 0, -1, -1);
	HDC dc = CreateSurfaceDC(m24);
	int x = 0, y = 0;
	if (!m_right) {
		SetTextAlign(dc, 0x1a);
		x = m_rc.right;
		y = m_rc.bottom;
	} else {
		SetTextAlign(dc, 0x18);
		x = m_rc.left;
		y = m_rc.bottom;
	}
	SetTextColor(dc, 0);
	SetBkMode(dc, TRANSPARENT);
	HGDIOBJ old = SelectObject(dc, (HGDIOBJ)g_labelFont);
	TextOutA(dc, x, y, m_text.c_str(), (int)m_text.size());
	SelectObject(dc, old);
	DeleteDC(dc);
	return true;
}

// ================================================================ commands
namespace {
void CmdCityClicked(int id)   // 0x190 (the map's city buttons)
{
	if (auto *m = dynamic_cast<CMapScreen *>(FW().Current())) m->CityClicked(id);
}
} // namespace

template <class F> void OnCity(F f)
{
	if (auto *c = dynamic_cast<CCityScreen *>(FW().Current())) f(c);
}

void RegisterStoryCommands()   // AppInit's SetCommand lines of the story screens (tu029: 0x190, 0x1f8, 0x206, 0x207, 0x257, 0xff)
{
	ScreenFramework &f = FW();
	f.commands[0x190] = CmdCityClicked;                                                    // 0x414f80
	f.commands[0x1f8] = [](int id) {   // 0x415050: the city's StartPuzzle, else the practice city's Select
		if (dynamic_cast<CCityScreen *>(FW().Current())) OnCity([&](CCityScreen *c) { c->StartPuzzle(id); });
		else PracticeCitySelect(id);
	};
	f.commands[0x206] = [](int id) { OnCity([&](CCityScreen *c) { c->Cmd518_PlaySound(id); }); };   // 0x415190
	f.commands[0x207] = [](int id) { OnCity([&](CCityScreen *c) { c->Cmd519_StartCityPuzzle(id); }); };   // 0x4150f0
	f.commands[0x257] = [](int id) { OnCity([&](CCityScreen *c) { c->Cmd599_ShowBonusPanel(id); }); };   // 0x415140
	f.commands[0xff] = [](int id) { OnCity([&](CCityScreen *c) { (void)id; c->EnableMenuButtons(); }); };   // 0x4151e0
	// CPuzzleScreen::Finish 0x436fa0, mode 2: screen 500's SetLastResult(ok) (inline: m_lastResult, +0x7ec; tu022 line 747)
	// and OnPuzzleFinished 0x40a130 (the shared empty function). PORT10: M9 left the two hooks unset, so a solved city puzzle
	// gave no reward (found by pb_m10_test against retail C_city_after_b: G stayed 0, the spot not shown solved).
	onCityResult = [](int ok) {
		if (auto *c = dynamic_cast<CCityScreen *>(FW().Scr(500))) c->m_lastResult = ok;
	};
	onCitySolved = [] {};
}

} // namespace pb
