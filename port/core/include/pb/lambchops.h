// pb/lambchops.h -- milestone M20 (engineer PORT20): THE SLICES PLAY WINDOW, the exe's CLambChopsObject ("Lamb Chops", type 8 "SLICE",
// frame screen 10000; src_tu/tu080a_lambchops.cpp, TU 80 object 2, vtable of CBasePuzzle's 28 slots) over the board of pb/slices.h, and
// the Qz platform layer it drives (src_tu/tu081_qzdevice.cpp QzDevice + the two message helpers, tu082_qzplatform.cpp QzPlatform / QzBox,
// tu084_slicerender.cpp QzEngine::RenderFrame).
// THE EXE KEEPS ITS PLATFORM IN FILE GLOBALS (g_005bdba0 the display device, g_005bda38 the engine holder, g_005bdb78 the platform services:
// the sounds' handles, the cursor, the Animate flag m_animate +0xc) and the board in TU 83's globals; the port keeps the board and the
// device's back buffer in the object (PORT: freed with it, as SliceBoard_Shutdown 0x4c5380 / QzDevice::Close 0x4c1350 free them) and the
// platform's state that outlives a puzzle (m_animate, the handle counter) in one process-wide block (Platform() below), as the exe.
// PROOF (docs/PORT_M20.md): the message helpers by the exe's own code in the emulator (tests/m20_emu.py --winfrac); the play window by the
// event log at level 1 against the unchanged TEST.EXE (tools/BLD5/scripts/evt_slices_pw.txt) and by the hook's `dump` text at every station.
#ifndef PB_LAMBCHOPS_H
#define PB_LAMBCHOPS_H

#include "pb/puzzle.h"
#include "pb/slices.h"

#include <functional>
#include <memory>
#include <string>

namespace pb {
namespace slices {

// ---------------------------------------------------------------- the two message helpers (TU 81)
struct QzEvent {                                    // QzEvent, 0x1c bytes: +0 f00, +8 the time (s), +0x10 x, +0x14 y, +0x18 wparam
	uint32_t f00 = 0;
	double time = 0;
	float x = 0, y = 0;
	uint32_t wparam = 0;
};
// the Win32 calls the helpers make (the play window binds pbwin's; the tests serve them as the emulator serves the exe's imports)
struct WinOps {
	std::function<void(pbwin::HWND, pbwin::POINT &)> clientToScreen;   // ClientToScreen (HandleMsg's point)
	std::function<void(pbwin::HWND, pbwin::POINT &)> screenToClient;   // ScreenToClient [0x5d8c94] (Qz_FillMouseEvent)
	std::function<void(pbwin::HWND, pbwin::RECT &)> clientRect;        // GetClientRect [0x5d8d94]
	std::function<void(pbwin::POINT &)> cursorPos;                      // GetCursorPos (HandleMsg's point of every other message)
};
WinOps PbwinOps();                                  // the play window's: pbwin's own calls
// CLambChopsObject::HandleMsg 0x4c0970 at 0x4c09d6 .. 0x4c0a48: the MSG's point. The nine mouse messages 0x200 - 0x208 (read: 0x201,
// 0x202, 0x204, 0x205, 0x207, 0x208, 0x203, 0x206, 0x200) carry their client point in LPARAM: x = lp & 0xffff, y = lp >> 16 (UNSIGNED: a
// captured point left of / above the window becomes 65,5xx), mapped to the screen by ClientToScreen(H); every other message (the keys, the
// characters, the wheel 0x20a, WM_PAINT ...) takes GetCursorPos.
pbwin::POINT MessagePoint(const WinOps &w, pbwin::HWND h, pbwin::UINT msg, pbwin::LPARAM lp);
// Qz_FillMouseEvent 0x4c1490 (read at 0x4c1490 .. 0x4c1529): the screen point mapped to PUZZLE's client area (ScreenToClient), its client
// rectangle (GetClientRect); w = |right - left|, h = |top - bottom|; x = F(px / w) (fild / fidiv, stored), y = F(1.0 - py / h) (the
// quotient kept in st0), time = msg.time * 0.001 (a double)
void FillMouseEvent(const WinOps &w, pbwin::HWND puzzle, QzEvent *ev, const pbwin::MSG &m);
// Qz_MessageToEvent 0x4c1530: the event's kind = the message for 0x102 / 0x200 - 0x208 (0x209 not), 0x12 for 0x2 / 0x10 / 0x12, else 0;
// the point filled for each of them; wparam = the message's wParam for 0x2 / 0x10 / 0x12 / 0x102 / 0x200 only
unsigned MessageToEvent(const WinOps &w, pbwin::HWND puzzle, QzEvent *ev, const pbwin::MSG &m);

// ---------------------------------------------------------------- the hook's view of the board (src_test/testhook.cpp, BLD14)
// The rebuilt exe's test hook resolves its Slices commands from the live board: th_slpart (a part by name, "3" = "3obj", case ignored),
// th_slgroupof, th_slpoint (the click point = the part's box centre in its current view, projected with float constants and rounded by
// th_f2i; client coordinates of the puzzle window CW x CH), th_dumpslices (the `dump` text). The port's script runner (pb_evt) and the board
// test's replay (pb_m16_test) use THESE, so one script drives both sides and the dumps are compared line by line.
bool HookClickPoint(const Part *p, int cw, int ch, int &cx, int &cy);
Part *HookFindPart(const Board &b, const std::string &name);
Group *HookGroupOf(const Board &b, const Part *p, int *index = nullptr);
std::string HookDumpText(const Board &b, int ox, int oy, int cw, int ch);   // th_dumpslices (the window origin OX,OY in script coordinates)
// PORT21 (docs/EVENT_LOG.md v7): th_slstate, the board's STATE for the event log's level-2 `pz` lines: th_dumpslices's fields without the
// harness's (the window origin, the click points), plus `animate` = the flag the BOARD reads (Board::animate = the exe's
// g_005be7a4->m_animate, i.e. the byte g_005bdb84; NOT the port's process-wide copy Platform().animate)
std::string HookStateText(const Board &b);
// sldrag A B: the drop point is the target group's part FARTHEST from A's point (BLD14 v2); SKIPPED when A and B are in one group
struct HookDrag {
	bool ok = false, skipped = false;
	int ax = 0, ay = 0, bx = 0, by = 0, g1 = -1, g2 = -1;
	std::string drop;
};
HookDrag HookPlanDrag(const Board &b, const std::string &a, const std::string &t, int cw, int ch);   // client coordinates
// slhome NAME FLIP ROT, one action (th_slhome): 0 = nothing to do (at the orientation, or the part / group not found), 1 = a click at
// (cx, cy) (the group not selected: select; or the flip differs: a click on the selection flips it), 2 = a right click (turn -1)
int HookHomeStep(const Board &b, const std::string &name, int flip, int rot, int cw, int ch, int &cx, int &cy);

// ---------------------------------------------------------------- the platform's state that outlives a puzzle (g_005bdb78 QzPlatform)
struct PlatformState {
	bool animate = true;                            // +0xc m_animate (the constructor's 1; Start sets it from the setting 0x2777)
	int base = 100, next = 100, count = 0;          // +0x14 / +0x18 / +0x1c the sound handles (SetHandleBase 0x4c1910: base + 200)
	int cursor = 0;                                 // m_hCursor as the cursor's resource id (PORT: the exe's cursor resources are not loaded)
};
PlatformState &Platform();

} // namespace slices

// ---------------------------------------------------------------- CLambChopsObject (TU 80; the slots named as CBasePuzzle's in the port)
class LambChopsObject : public CBasePuzzle {
public:
	LambChopsObject(CRubikNotify *host, Directory *dirPuzzle, Directory *dirType);   // 0x4bf4e0
	~LambChopsObject() override;                                                       // 0x4bf6b0
	void Teardown() override;
	pbwin::HWND Start(pbwin::HINSTANCE inst, pbwin::HWND parent) override;              // slot 7 0x4bf7c0
	bool Tick(double dt) override;                                                     // slot 9 v09 0x4c0220 (the idle frame)
	pbwin::LRESULT HandleMsg(pbwin::HWND h, pbwin::UINT msg, pbwin::WPARAM wp, pbwin::LPARAM lp) override;   // slot 10 0x4c0970
	void OnPause() override;                                                           // slot 12 v12 0x4c05c0
	void OnResume() override;                                                          // slot 13 v13 0x4c07d0
	void OnButton(int id) override;                                                    // slot 20 v20 0x4c0570 (Flip / Rotate / Rotate)
	void OnToggle(int id, bool on) override;                                           // slot 21 v21 0x4c04d0 (Animate)
	void AutoSolve() override;                                                         // slot 22 v22 0x4c04b0 (Free Puzzle)
	bool HintStep();                                                                   // slot 23 v23 0x4c0420
	bool HasSelection();                                                               // slot 24 v24 0x4c0480
	void ShowHint(bool on) override;                                                   // slot 25 v25 0x4c0f10
	bool SaveState(Directory *dir) override;                                           // slot 26 v26 0x4c03e0
	bool Restart() override;                                                           // slot 27 v27 0x4c02d0
	void RefreshBoard(double t);                                                       // 0x4c02b0
	void PaintWindow(pbwin::HWND h);                                                   // HandleMsg's WM_PAINT (both branches)
	slices::Board *GetBoard() { return m_board.get(); }

	// the members (CLambChopsObject +0x154 ..)
	int m_hintMode = 0;                     // m_hintMode
	bool m_started = false;                 // +0x160
	bool m_inputOn = false;                 // +0x161
	bool m_dragging = false;                // +0x162 (the last mouse result was 2)
	bool m_solveRequested = false;          // the Free Puzzle's request (v22), done at the next idle frame (v09)
	bool m_won = false;
	unsigned m_lessonBits = 1;              // the tutorial's steps seen
	pbwin::HCURSOR m_hintCursor = nullptr;  // LoadCursorResource(0x2781)

private:
	bool InitBoard();                       // SliceBoard_Init 0x4c4050 (the board's part; the device and the platform are Start's)
	void ShutdownBoard();                   // SliceBoard_Shutdown 0x4c5380 (the sounds unloaded, the board freed)
	void RenderFrame();                     // QzBox::Tick 0x4c18b0 -> QzEngine::RenderFrame 0x4c7c00 (Present 0x4c13f0)
	void ShowTipById(unsigned id, pbwin::POINT p, int width, int delay);   // CBasePuzzle (the string by id, then ShowTip)
	void SetPlatformCursor(int id);         // QzPlatform::SetCursorHandle 0x4c1a70

	std::unique_ptr<slices::Board> m_board;     // TU 83's globals (PORT: owned here)
	Surface m_qzBack;                           // QzDevice surf[0] (Open 0x4c1250: the client size, 16 bit)
	int m_sound[11] = {};                       // the handles the eleven sound globals hold (Init's LoadSound order)
	double m_engineT0 = 0, m_engineFrame = 0, m_engineRender = 0;   // RenderFrame's g_005be7c0 / g_005be7b0 / g_005be7b8
};
LambChopsObject *LiveLambChops();               // the running Slices puzzle (null: none)

} // namespace pb
#endif
