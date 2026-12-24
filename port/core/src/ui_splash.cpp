// ui_splash.cpp -- PUN1 (pb/start_picture.h, docs/PORT_PUNCH.md 4): src_tu/tu004_splash.cpp 0x412640, src_tu/tu026_splash.cpp 0x43f900 / 0x43ff40
#include "pb/start_picture.h"
#include "pb/ui.h"

namespace pb {

using namespace pbwin;

bool g_showStartPicture = false;
void (*g_startPictureHook)(const StartPicture &) = nullptr;

namespace {
const uint32_t kStepMs = 200;
const int kRightBar = 0x2ed;

void OnScreen(const StartPicture &p)
{
	if (Platform *pl = GetPlatform()) pl->Pump();   // PORT: a window that takes no events is not drawn on some systems
	Present(true);
	if (g_startPictureHook) g_startPictureHook(p);
}
} // namespace

bool StartPicture::Show(HWND window)
{
	Surface pic;
	if (!pic.LoadFile("splash.png", "data:", 0, 0) || !pic.HasPixels()) return false;
	m_wnd = window;
	HFONT font = MakeFontFromStrings(0x1f, 0x20, 0x23, 0x24, -12);
	const std::string line1 = LangString(0x40f), line2 = LangString(0x410);
	HDC m = CreateSurfaceDC(pic);
	SetTextAlign(m, TA_BASELINE | TA_CENTER);
	SetTextColor(m, 0x388fd1);
	SetBkColor(m, 0);
	SetBkMode(m, TRANSPARENT);
	HGDIOBJ old = SelectObject(m, font);
	TextOutA(m, 0x190, 0x244, line1.c_str(), (int)line1.size());
	TextOutA(m, 0x190, 0x244 + 15, line2.c_str(), (int)line2.size());
	SelectObject(m, old);
	HDC to = GetDC(m_wnd);
	BitBlt(to, 0, 0, pic.Width(), pic.Height(), m, 0, 0, kRopSrcCopy);
	ReleaseDC(m_wnd, to);
	DeleteDC(m);
	DeleteObject(font);
	m_bar.LoadFile("loadbar.png", "data:", 0, 0);
	m_start = timeGetTime();
	m_moves = 0;
	OnScreen(*this);
	return true;
}

void StartPicture::Tick()
{
	if (!m_wnd || !m_bar.HasPixels()) return;
	const int moves = (int)((timeGetTime() - m_start) / kStepMs);
	if (moves <= m_moves) return;
	m_moves = moves;
	const int w = m_bar.Width(), h = m_bar.Height();
	const int y1 = (int)(3u * (uint32_t)(moves - 1) % (uint32_t)h), y2 = (int)(((uint32_t)h / 2 + 3u * (uint32_t)(moves - 1)) % (uint32_t)h);
	HDC to = GetDC(m_wnd), src = CreateSurfaceDC(m_bar);
	BitBlt(to, 0, 0, w, y1, src, 0, h - y1, kRopSrcCopy);
	BitBlt(to, 0, y1, w, h - y1, src, 0, 0, kRopSrcCopy);
	BitBlt(to, kRightBar, 0, w, y2, src, 0, h - y2, kRopSrcCopy);
	BitBlt(to, kRightBar, y2, w, h - y2, src, 0, 0, kRopSrcCopy);
	DeleteDC(src);
	ReleaseDC(m_wnd, to);
	OnScreen(*this);
}

void StartPicture::End()
{
	m_bar.Destroy();
	m_wnd = nullptr;
}

} // namespace pb
