// pb/session_end.h -- APP1: the end of a Windows session (log off, shut down, restart). No SDL and no pb/win.h here: win_session.cpp
// includes <windows.h>.
#ifndef PB_SESSION_END_H
#define PB_SESSION_END_H
#include <functional>
#include <string>
#include <vector>

namespace pbsdl {

// Windows: calls `save` when the session ends (WM_QUERYENDSESSION / WM_ENDSESSION reach only the window procedure, SDL drops
// them). `nativeWindow` = the HWND. False: nothing to watch on this system (elsewhere the end comes as a quit request or as
// SDL_EVENT_TERMINATING). win_session.cpp
bool WatchSessionEnd(void *nativeWindow, std::function<void()> save);
void StopWatchingSessionEnd();

// ISO1: the drives with a disc in them ("D:\\"); elsewhere none
std::vector<std::string> DiscDrives();

} // namespace pbsdl
#endif
