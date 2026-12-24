// pb/start_picture.h -- PUN1 (docs/PORT_PUNCH.md 4): the picture shown while the game loads (TU 4 InitDisplay 0x412640, TU 26 0x43f900):
// splash.png with two lines of text, and loadbar.png moving down both sides every 200 ms until the loading is over. As in the original
// it stands as long as the loading takes and no key or click ends it (AppInit throws the input away, FlushInput 0x413f50).
#ifndef PB_START_PICTURE_H
#define PB_START_PICTURE_H
#include "pb/surface.h"
#include "pb/win.h"

namespace pb {

class StartPicture {
public:
	bool Show(pbwin::HWND window);   // 0x43f900; false: no picture, nothing is drawn
	// PORT: the original's thread 0x43ff40 drew the strips; here the loading calls this between its steps. A step longer than 200 ms draws once,
	// at the place the strips have by then
	void Tick();
	void End();                      // 0x43fce0
	int Moves() const { return m_moves; }
private:
	pbwin::HWND m_wnd = nullptr;
	Surface m_bar;
	uint32_t m_start = 0;
	int m_moves = 0;                 // the 200 ms steps drawn so far
};

// PORT: only the program shows it (pb_game); the test programs start without it. The hook is for tests: called after every drawing
extern bool g_showStartPicture;
extern void (*g_startPictureHook)(const StartPicture &);

} // namespace pb
#endif
