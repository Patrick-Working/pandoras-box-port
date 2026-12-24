// win_session.cpp -- APP1: the end of a Windows session (log off, shut down, restart). Windows sends WM_QUERYENDSESSION and then
// WM_ENDSESSION straight to the window procedure and ends the process soon after; SDL does not pass them on. The window's procedure is
// wrapped for these two messages only. The one file of the port with <windows.h> besides the tests; other systems: nothing to do
// (a quit request or SDL_EVENT_TERMINATING comes there).
#include "pb/session_end.h"

#include <utility>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

namespace pbsdl {

namespace {
HWND g_window = nullptr;
WNDPROC g_next = nullptr;
std::function<void()> g_save;

LRESULT CALLBACK SessionProc(HWND h, UINT m, WPARAM wp, LPARAM lp)
{
	WNDPROC next = g_next;
	if (h == g_window) {
		if (m == WM_QUERYENDSESSION) {
			if (g_save) g_save();   // now: after the answer only a moment is left
			return TRUE;
		}
		if (m == WM_ENDSESSION) {
			if (wp && g_save) g_save();   // what changed since the question
			return 0;
		}
		if (m == WM_NCDESTROY) StopWatchingSessionEnd();
	}
	return CallWindowProcW(next, h, m, wp, lp);
}
} // namespace

bool WatchSessionEnd(void *nativeWindow, std::function<void()> save)
{
	StopWatchingSessionEnd();
	HWND h = (HWND)nativeWindow;
	if (!h || !IsWindow(h)) return false;
	g_window = h;
	g_save = std::move(save);
	g_next = (WNDPROC)GetWindowLongPtrW(h, GWLP_WNDPROC);
	SetWindowLongPtrW(h, GWLP_WNDPROC, (LONG_PTR)&SessionProc);
	return true;
}

void StopWatchingSessionEnd()
{
	if (g_window && IsWindow(g_window) && (WNDPROC)GetWindowLongPtrW(g_window, GWLP_WNDPROC) == &SessionProc)
		SetWindowLongPtrW(g_window, GWLP_WNDPROC, (LONG_PTR)g_next);
	g_window = nullptr;
	g_save = nullptr;
}

std::vector<std::string> DiscDrives()
{
	std::vector<std::string> v;
	const UINT old = SetErrorMode(SEM_FAILCRITICALERRORS);   // (an empty drive: no box)
	const DWORD all = GetLogicalDrives();
	for (int i = 0; i < 26; i++) {
		const std::string root = std::string(1, (char)('A' + i)) + ":\\";
		if ((all >> i & 1) && GetDriveTypeA(root.c_str()) == DRIVE_CDROM && GetVolumeInformationA(root.c_str(), nullptr, 0, nullptr, nullptr, nullptr, nullptr, 0)) v.push_back(root);
	}
	SetErrorMode(old);
	return v;
}

} // namespace pbsdl

#else

namespace pbsdl {
bool WatchSessionEnd(void *, std::function<void()>) { return false; }
void StopWatchingSessionEnd() {}
std::vector<std::string> DiscDrives() { return {}; }
} // namespace pbsdl

#endif
