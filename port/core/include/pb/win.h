// pb/win.h -- pbwin, milestone M4: the part of the Win32 USER / WINMM subset that the game's message-driven core needs
// (docs/PORT_PLAN.md section 3; PORT_REQUIREMENTS 2.1 window and message loop, 2.7 timing, 2.8 threads and locks,
// 5 input; docs/PORT_M4.md). No Windows headers, no SDL: a platform back end (pb_sdl) feeds input in through the
// Input* functions and presents the screen surface through the Platform interface.
//
// What the game relies on, and where it comes from (addresses of the matched sources in src_tu/):
//  * one UI thread, a thread message queue with the original message numbers and wParam / lParam packing
//    (lParam = y << 16 | x of the client point, 16 bits each): WinMain's loop 0x4199f0 (PeekMessage PM_REMOVE while
//    active, GetMessage while inactive, Sleep(2) + IdleTick 0x441910 when empty), the nested modal loop
//    CScrDialog::DoModal 0x4f4460 (ends on 0x8066), FlushInput 0x413f50 (ranged PeekMessage over the mouse and key
//    ranges), MainWndProc 0x444650, ScrDialogWndProc 0x4f4890 and the dispatcher 0x50a1b0, the puzzle child window
//    procedure 0x470230 (WM_CREATE reads CREATESTRUCT::lpCreateParams), CScreen::HandleMsg 0x4fa190;
//  * retrieval order of a Win32 queue: posted messages, input (mouse / keyboard, hit-tested and double-click
//    converted when they are read, so a SetCapture done while handling a button-down already redirects the
//    button-up), then WM_PAINT for windows with a non-empty update region, then WM_TIMER;
//  * invalidation and the paint pass: InvalidateRect (275 references), UpdateWindow (sends WM_PAINT at once),
//    BeginPaint / EndPaint (rcPaint = bounding box of the update region, validated), GetDC / ReleaseDC for the
//    direct drawing of the status bar, progress dialog and splash (APP_AND_SCREENS 4.5);
//  * capture (CScreen::Capture 0x4fae10, hover capture in 0x4fa190, CScrButton), keyboard focus (SetFocus to the
//    modal dialog: MainWndProc WM_SETFOCUS / WM_ACTIVATE, DoModal), activation (WM_ACTIVATEAPP pauses the game:
//    MainWndProc case 0x1c), WM_MOUSEACTIVATE (MA_NOACTIVATEANDEAT while a modal dialog is open), WM_SETCURSOR;
//  * timers (SetTimer with id = object id, 250 ms auto-repeat; WM_TIMER routed by CScreen::HandleMsg to the object),
//    timeGetTime / GetTickCount (Stopwatch 0x514b00-0x514bf0, GameClock 0x514c30), Sleep.
//
// Deviations are marked "PORT:" here and in the sources. Main ones:
//  PORT: windows have no non-client area (no caption, no border): AdjustWindowRect(Ex) returns its input, the client
//        rectangle is the window rectangle. "Screen" coordinates are the coordinates of the logical frame
//        (800 x 600); the main window covers it, as in the original's full-screen mode.
//  PORT: HWND, HDC, HCURSOR are port objects; GetWindowLongA / SetWindowLongA store pointer-sized values
//        (GetWindowLongPtr semantics, 64-bit clean).
//  PORT: SendMessage across threads is not supported (the game sends only on the UI thread); PostMessage is
//        thread-safe and wakes the platform's wait.
//  Not reproduced: non-client messages, WM_SIZE / WM_MOVE / WM_WINDOWPOS*, WM_NCACTIVATE, menu mode, IME.
#ifndef PB_WIN_H
#define PB_WIN_H
#if defined(_WINDOWS_) || defined(_INC_WINDOWS)
#error "pb/win.h replaces <windows.h>: do not include both in one translation unit"
#endif
#include "pb/region.h"
#include "pb/surface.h"

#include <atomic>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>

namespace pbwin {

// ---------------------------------------------------------------- types
using BYTE = uint8_t;
using WORD = uint16_t;
using SHORT = int16_t;
using DWORD = uint32_t;
using UINT = uint32_t;
using LONG = int32_t;
using BOOL = int;
using WPARAM = uintptr_t;
using LPARAM = intptr_t;
using LRESULT = intptr_t;
using LONG_PTR = intptr_t;
using UINT_PTR = uintptr_t;
using ATOM = uint16_t;

struct HWND__;
using HWND = HWND__ *;
struct HINSTANCE__;
using HINSTANCE = HINSTANCE__ *;
using HMODULE = HINSTANCE;
struct HICON__;
using HICON = HICON__ *;
struct HBRUSH__;
using HBRUSH = HBRUSH__ *;
struct HMENU__;
using HMENU = HMENU__ *;
struct Cursor;
using HCURSOR = const Cursor *;
struct DC;
using HDC = DC *;

using RECT = pb::Rect;
struct POINT {
	int32_t x = 0, y = 0;
};

using WNDPROC = LRESULT (*)(HWND, UINT, WPARAM, LPARAM);
using TIMERPROC = void (*)(HWND, UINT, UINT_PTR, DWORD);

struct MSG {
	HWND hwnd = nullptr;
	UINT message = 0;
	WPARAM wParam = 0;
	LPARAM lParam = 0;
	DWORD time = 0;      // GetTickCount when the message was generated
	POINT pt;            // cursor position (frame = screen coordinates) when the message was generated
};

struct PAINTSTRUCT {
	HDC hdc = nullptr;
	BOOL fErase = 0;
	RECT rcPaint;        // client coordinates: bounding box of the update region
};

struct WNDCLASSA {
	UINT style = 0;
	WNDPROC lpfnWndProc = nullptr;
	int cbClsExtra = 0;
	int cbWndExtra = 0;          // PORT: counted in pointer-sized slots of 4 bytes each (index 0, 4, 8, ...)
	HINSTANCE hInstance = nullptr;
	HICON hIcon = nullptr;
	HCURSOR hCursor = nullptr;
	HBRUSH hbrBackground = nullptr;   // PORT: kept, not drawn (DefWindowProc WM_ERASEBKGND does not fill)
	const char *lpszMenuName = nullptr;
	const char *lpszClassName = nullptr;
};

struct CREATESTRUCTA {
	void *lpCreateParams = nullptr;
	HINSTANCE hInstance = nullptr;
	HMENU hMenu = nullptr;
	HWND hwndParent = nullptr;
	int cy = 0, cx = 0, y = 0, x = 0;
	LONG style = 0;
	const char *lpszName = nullptr;
	const char *lpszClass = nullptr;
	DWORD dwExStyle = 0;
};

// critical section (2.8: the game lock 0x5ba380, the loading bar's section, DIBLock): recursive, as Win32's
struct CRITICAL_SECTION {
	std::recursive_mutex m;
};

// ---------------------------------------------------------------- packing helpers (windowsx.h / winuser.h)
constexpr WORD LOWORD(uintptr_t v) { return (WORD)(v & 0xffff); }
constexpr WORD HIWORD(uintptr_t v) { return (WORD)((v >> 16) & 0xffff); }
constexpr LPARAM MAKELPARAM(int lo, int hi) { return (LPARAM)(DWORD)(((DWORD)(WORD)lo) | ((DWORD)(WORD)hi << 16)); }
constexpr WPARAM MAKEWPARAM(int lo, int hi) { return (WPARAM)(DWORD)(((DWORD)(WORD)lo) | ((DWORD)(WORD)hi << 16)); }
constexpr int GET_X_LPARAM(LPARAM l) { return (int)(SHORT)LOWORD((uintptr_t)l); }
constexpr int GET_Y_LPARAM(LPARAM l) { return (int)(SHORT)HIWORD((uintptr_t)l); }
constexpr int GET_WHEEL_DELTA_WPARAM(WPARAM w) { return (int)(SHORT)HIWORD(w); }
inline const char *MAKEINTRESOURCEA(unsigned id) { return (const char *)(uintptr_t)(WORD)id; }
inline bool IS_INTRESOURCE(const char *p) { return ((uintptr_t)p >> 16) == 0; }

// ---------------------------------------------------------------- message numbers (Win32 values)
enum : UINT {
	WM_NULL = 0x0000, WM_CREATE = 0x0001, WM_DESTROY = 0x0002, WM_MOVE = 0x0003, WM_SIZE = 0x0005,
	WM_ACTIVATE = 0x0006, WM_SETFOCUS = 0x0007, WM_KILLFOCUS = 0x0008, WM_ENABLE = 0x000A, WM_PAINT = 0x000F,
	WM_CLOSE = 0x0010, WM_QUIT = 0x0012, WM_QUERYOPEN = 0x0013, WM_ERASEBKGND = 0x0014, WM_SHOWWINDOW = 0x0018,
	WM_ACTIVATEAPP = 0x001C, WM_SETCURSOR = 0x0020, WM_MOUSEACTIVATE = 0x0021, WM_GETMINMAXINFO = 0x0024,
	WM_DRAWITEM = 0x002B, WM_MEASUREITEM = 0x002C, WM_NCCREATE = 0x0081, WM_NCDESTROY = 0x0082,
	WM_KEYFIRST = 0x0100, WM_KEYDOWN = 0x0100, WM_KEYUP = 0x0101, WM_CHAR = 0x0102, WM_SYSKEYDOWN = 0x0104,
	WM_SYSKEYUP = 0x0105, WM_SYSCHAR = 0x0106, WM_KEYLAST = 0x0108, WM_COMMAND = 0x0111, WM_SYSCOMMAND = 0x0112,
	WM_TIMER = 0x0113, WM_CTLCOLOREDIT = 0x0133,
	WM_MOUSEFIRST = 0x0200, WM_MOUSEMOVE = 0x0200, WM_LBUTTONDOWN = 0x0201, WM_LBUTTONUP = 0x0202,
	WM_LBUTTONDBLCLK = 0x0203, WM_RBUTTONDOWN = 0x0204, WM_RBUTTONUP = 0x0205, WM_RBUTTONDBLCLK = 0x0206,
	WM_MBUTTONDOWN = 0x0207, WM_MBUTTONUP = 0x0208, WM_MBUTTONDBLCLK = 0x0209, WM_MOUSEWHEEL = 0x020A,
	WM_MOUSELAST = 0x020A, WM_CAPTURECHANGED = 0x0215, WM_USER = 0x0400, WM_APP = 0x8000,
};

// The game's private messages (APP_AND_SCREENS 4.2; senders and handlers named there).
enum : UINT {
	PB_WM_TOOLTIP_RELAY = 0x0407,   // WinMain loop -> tooltip window 0x5d4110 (dead: never set)
	PB_WM_MOVIE_EVENT = 0x040D,     // DirectShow graph notification -> Movie::PollEvents 0x42e460
	PB_WM_CONTINUE = 0x800B,        // MainWndProc -> current puzzle screen slot 16 (Continue)
	PB_WM_QUICKHELP = 0x8065,       // open the quick help of the screen (CScreen::OnEntered 0x4fb350, F1, IdleTick)
	PB_WM_BACK = 0x80b0,            // PORT (LST2): to a box, its harmless button (BackButton)
	PB_WM_ENDMODAL = 0x8066,        // end the modal loop of DoModal 0x4f4460, wParam = result
	PB_WM_PUZZLE_BUTTON = 0x8067,   // framework button cmd 14 -> puzzle slot 20 (wParam = id)
	PB_WM_PUZZLE_TOGGLE = 0x8068,   // toggle button -> puzzle slot 21 (wParam = id, lParam = state)
	PB_WM_LIST_SELECT = 0x8069,     // CListBox selection
	PB_WM_LIST_DELETE = 0x806A,     // CListBox Delete key
	PB_WM_EDIT_CHANGED = 0x806B,    // CEditBox changed (lParam 1 Enter-driven / 2 char)
	PB_WM_EDIT_ENTER = 0x806C,      // CEditBox Enter (wParam = object id)
	PB_WM_LIST_ACTIVATE = 0x806D,   // CListBox activate (double click / Enter)
	PB_WM_SHOW_WINDOW = 0x806E,     // MainWndProc: ShowWindow(wParam, SW_SHOW) unless minimised
	PB_WM_TOPMOST = 0x806F,         // MainWndProc: SetWindowPos(wParam, HWND_TOPMOST)
};

// virtual keys (winuser.h)
enum : UINT {
	VK_LBUTTON = 0x01, VK_RBUTTON = 0x02, VK_CANCEL = 0x03, VK_MBUTTON = 0x04, VK_BACK = 0x08, VK_TAB = 0x09,
	VK_CLEAR = 0x0C, VK_RETURN = 0x0D, VK_SHIFT = 0x10, VK_CONTROL = 0x11, VK_MENU = 0x12, VK_PAUSE = 0x13,
	VK_CAPITAL = 0x14, VK_ESCAPE = 0x1B, VK_SPACE = 0x20, VK_PRIOR = 0x21, VK_NEXT = 0x22, VK_END = 0x23,
	VK_HOME = 0x24, VK_LEFT = 0x25, VK_UP = 0x26, VK_RIGHT = 0x27, VK_DOWN = 0x28, VK_SNAPSHOT = 0x2C,
	VK_INSERT = 0x2D, VK_DELETE = 0x2E, VK_HELP = 0x2F, VK_LWIN = 0x5B, VK_RWIN = 0x5C, VK_APPS = 0x5D,
	VK_NUMPAD0 = 0x60, VK_MULTIPLY = 0x6A, VK_ADD = 0x6B, VK_SEPARATOR = 0x6C, VK_SUBTRACT = 0x6D, VK_DECIMAL = 0x6E,
	VK_DIVIDE = 0x6F, VK_F1 = 0x70, VK_F2, VK_F3, VK_F4, VK_F5, VK_F6, VK_F7, VK_F8, VK_F9, VK_F10, VK_F11, VK_F12,
	VK_NUMLOCK = 0x90, VK_SCROLL = 0x91, VK_LSHIFT = 0xA0, VK_RSHIFT = 0xA1, VK_LCONTROL = 0xA2,
	VK_RCONTROL = 0xA3, VK_LMENU = 0xA4, VK_RMENU = 0xA5, VK_OEM_1 = 0xBA, VK_OEM_PLUS = 0xBB, VK_OEM_COMMA = 0xBC,
	VK_OEM_MINUS = 0xBD, VK_OEM_PERIOD = 0xBE, VK_OEM_2 = 0xBF, VK_OEM_3 = 0xC0, VK_OEM_4 = 0xDB, VK_OEM_5 = 0xDC,
	VK_OEM_6 = 0xDD, VK_OEM_7 = 0xDE, VK_OEM_102 = 0xE2,
};

enum : WPARAM { MK_LBUTTON = 0x01, MK_RBUTTON = 0x02, MK_SHIFT = 0x04, MK_CONTROL = 0x08, MK_MBUTTON = 0x10 };
enum : UINT { PM_NOREMOVE = 0, PM_REMOVE = 1 };
enum : UINT { CS_VREDRAW = 0x1, CS_HREDRAW = 0x2, CS_DBLCLKS = 0x8, CS_OWNDC = 0x20 };
enum : DWORD {
	WS_POPUP = 0x80000000u, WS_CHILD = 0x40000000u, WS_MINIMIZE = 0x20000000u, WS_VISIBLE = 0x10000000u,
	WS_DISABLED = 0x08000000u, WS_CLIPSIBLINGS = 0x04000000u, WS_CLIPCHILDREN = 0x02000000u, WS_CAPTION = 0x00C00000u,
	WS_BORDER = 0x00800000u, WS_SYSMENU = 0x00080000u,
};
enum : int { GWL_WNDPROC = -4, GWL_HINSTANCE = -6, GWL_STYLE = -16, GWL_EXSTYLE = -20, GWL_USERDATA = -21 };
enum : int {
	SW_HIDE = 0, SW_SHOWNORMAL = 1, SW_SHOWMINIMIZED = 2, SW_SHOWMAXIMIZED = 3, SW_SHOWNOACTIVATE = 4, SW_SHOW = 5,
	SW_MINIMIZE = 6, SW_SHOWMINNOACTIVE = 7, SW_SHOWNA = 8, SW_RESTORE = 9,
};
enum : UINT {
	SWP_NOSIZE = 0x1, SWP_NOMOVE = 0x2, SWP_NOZORDER = 0x4, SWP_NOACTIVATE = 0x10, SWP_SHOWWINDOW = 0x40,
	SWP_HIDEWINDOW = 0x80,
};
inline const HWND HWND_TOP = (HWND)(intptr_t)0;
inline const HWND HWND_BOTTOM = (HWND)(intptr_t)1;
inline const HWND HWND_TOPMOST = (HWND)(intptr_t)-1;
inline const HWND HWND_NOTOPMOST = (HWND)(intptr_t)-2;
enum : int { WA_INACTIVE = 0, WA_ACTIVE = 1, WA_CLICKACTIVE = 2 };
enum : LRESULT { MA_ACTIVATE = 1, MA_ACTIVATEANDEAT = 2, MA_NOACTIVATE = 3, MA_NOACTIVATEANDEAT = 4 };
enum : int { HTCLIENT = 1 };
enum : WPARAM { SC_CLOSE = 0xF060, SC_MINIMIZE = 0xF020, SC_RESTORE = 0xF120 };
enum : int { SM_CXSCREEN = 0, SM_CYSCREEN = 1, SM_CXDOUBLECLK = 36, SM_CYDOUBLECLK = 37, SM_CXMENUCHECK = 71 };enum : int { IDOK = 1, IDCANCEL = 2, IDYES = 6, IDNO = 7 };
enum : UINT { MB_OK = 0, MB_OKCANCEL = 1, MB_YESNO = 4 };
enum : int { WHEEL_DELTA = 120 };
constexpr int CW_USEDEFAULT = (int)0x80000000;
constexpr UINT USER_TIMER_MINIMUM = 0x0A;
constexpr DWORD INFINITE = 0xFFFFFFFFu;

// ---------------------------------------------------------------- the platform side (implemented by pb_sdl)
class Platform {
public:
	virtual ~Platform() = default;
	virtual uint64_t NowMs() = 0;                 // a monotonic millisecond clock
	virtual void Sleep(uint32_t ms) = 0;          // block the calling thread (Sleep)
	virtual void Pump() = 0;                      // translate pending OS events into Input* calls (never blocks)
	virtual void Wait(uint32_t timeoutMs) = 0;    // block until an OS event, a Wake or the timeout (INFINITE)
	virtual void Wake() {}                        // from any thread: end a Wait early
	// show the frame: `screen` is the 16-bit X1R5G5B5 frame surface, `dirty` the part that changed since the last call
	virtual void Present(const pb::Surface &screen, const pb::Rect &dirty) = 0;
	virtual void CursorChanged(int resourceId, bool visible) { (void)resourceId; (void)visible; }
	virtual void MouseCaptureChanged(bool captured) { (void)captured; }
	virtual void WarpMouse(int x, int y) { (void)x; (void)y; }   // frame coordinates (SetCursorPos)
	virtual void Minimize() {}
	virtual void TextInputWanted(bool on) { (void)on; }
	virtual int MessageBox(const std::string &text, const std::string &caption, UINT type) { (void)text; (void)caption; (void)type; return IDOK; }
	// the platform's own next deadline (for example a touch long press), as a delay from now; INFINITE = none
	virtual uint32_t NextDeadline() { return INFINITE; }
	// EVT2: true when NowMs is the real time (a front end); false for the test programs' stepped clocks, which then take the
	// paint step of Config::paintStepMs
	virtual bool RealClock() { return false; }
};

// Where an input event came from (double-click tolerance; the touch front end, pb/touch.h).
enum class Source { Mouse, Touch };

struct Config {
	int frameWidth = 800, frameHeight = 600;   // the logical frame = the "screen" (GetSystemMetrics 0 / 1)
	DWORD doubleClickTime = 500;               // GetDoubleClickTime default
	int doubleClickMouse = 4;                  // SM_CXDOUBLECLK / SM_CYDOUBLECLK default (the whole box: |d| < 4 / 2)
	int doubleClickTouch = 16;                 // PORT (owner decision, PORT_REQUIREMENTS 5.3 item 6): box for taps
	// PORT: timeGetTime / GetTickCount start here (the original counted from boot; a value well above zero keeps
	// "0 = unset" assumptions of the game code false, as on a running machine). The counter wraps at 2^32.
	DWORD clockStart = 600000;
	uint32_t presentIntervalMs = 8;            // direct drawing (ReleaseDC / EndPaint) presents at most this often
	// PORT10: Win32's synthesized WM_MOUSEMOVE when a window is shown / hidden / moved / destroyed or the capture is released
	// or changes hands under a resting pointer (detail::SynthesizeMouseMove); off only for unit tests of exact queues
	bool synthMouseMoves = true;
	// EVT2, a harness rule shared with the exe's test hook (`set paintstep N`, docs/EVENT_LOG.md 6): with a stepped clock
	// (Platform::RealClock false) a WM_PAINT that a plain PeekMessage(PM_REMOVE) returns for the same window as the message it
	// returned just before (also that window's WM_PAINT, no idle in between: the window invalidated itself while painting)
	// moves timeGetTime by this many ms. Without it a self-repainting window (the type buttons' strips, CButton::Draw 0x501310)
	// would repaint forever on a clock that only idle frames move. 0 = off.
	DWORD paintStepMs = 10;
	// PORT-OL begin (M30): Win32's WM_SETCURSOR sent while an uncaptured mouse message is read (win_queue.cpp Consume). Off only for the
	// event-log runner: the exe's test hook injects its input at PeekMessageA without Windows' input processing, so the game never gets
	// a WM_SETCURSOR there (MEASURED: build/REF27/runs/ol_inputs1, `move 400,300 child` over the Outer Layer view writes no status.set,
	// though C3DSkinObject::OnSetCursor 0x46b750 sets the status text on every WM_SETCURSOR over the view)
	bool synthSetCursor = true;
	// PORT-OL end
};

// ---------------------------------------------------------------- lifetime and port-side calls
void Init(Platform *platform, const Config &config = Config());
void Shutdown();                               // destroys every window, clears the queue (also for tests)
Platform *GetPlatform();
const Config &GetConfig();
pb::Surface &Screen();                         // the frame surface (16 bit, X1R5G5B5) window DCs draw into
void Present(bool force);                      // show the frame if something changed (force: even if not due)

// input from the front ends, in frame coordinates (the platform maps window pixels, pb/frame.h)
void InputMouseMove(int x, int y, Source src = Source::Mouse);
void InputMouseButton(int button, bool down, int x, int y, Source src = Source::Mouse);   // 0 left, 1 right, 2 middle
void InputMouseWheel(int delta, int x, int y);      // delta in WHEEL_DELTA units (multiples of 120)
// a move to a point outside every object (touch: after the finger lifts; may lie outside the frame). Without
// capture it goes to the window that received the previous mouse message (PORT: there is no "outside" in Win32).
void InputNeutralMove(int x, int y);
// vk = generic virtual key (VK_SHIFT, not VK_LSHIFT); side 0 none, 1 left, 2 right; scan = set-1 scan code
void InputKey(UINT vk, int side, bool down, bool repeat, UINT scan = 0, bool extended = false);
void InputChar(BYTE ch);                            // one character of the language build's code page (WM_CHAR)
void SetAppActive(bool active);                     // OS focus / Android foreground: WM_ACTIVATEAPP etc.
void SetMinimized(bool minimized);
void RequestClose();                                // the OS close button / Android back-out: WM_SYSCOMMAND SC_CLOSE
bool AppActive();
HWND MainWindow();                                  // the first unowned top-level window (the game's main window)
uint32_t NextTimerDelay();                          // ms until the next timer is due (INFINITE: none)
bool InputPending();                                // anything in the posted or input queue
// PORT test hooks (EVT1): a WM_MOUSEMOVE even at the resting point and never merged (the exe's test harness does that); the
// pointer moved without any message (the harness's `cursor` and its start at the main window's centre)
void InputMouseMoveForced(int x, int y);
void SetCursorQuiet(int x, int y);
// PORT20 test hook: a double click message as the harness injects it (`dblclick`: WM_LBUTTONDBLCLK / WM_RBUTTONDBLCLK at the point, the
// button's state set down as th_make does), not made from two clicks by the double-click rule
void InputMouseDouble(int button, int x, int y);
// PORT21 test hook: the harness's `wheel X Y D [child]`: one WM_MOUSEWHEEL of delta D to TARGET (`child`: the open puzzle's window), or
// with TARGET null to the focus window (Windows' rule, as InputMouseWheel)
void InputMouseWheelTo(HWND target, int delta, int x, int y);

// EVT1 (docs/EVENT_LOG.md): observers for the event log (pb/evlog.h); nullptr = off. PORT test hook: they only read.
struct EventHooks {
	void (*input)(const MSG &m) = nullptr;                      // an input message read with PM_REMOVE (what the game receives)
	void (*timerSet)(HWND h, UINT_PTR id, UINT ms) = nullptr;   // SetTimer
	void (*timerKill)(HWND h, UINT_PTR id) = nullptr;           // KillTimer
	void (*blit)(HDC dst, int x, int y, int w, int h, HDC src, int sx, int sy, DWORD rop) = nullptr;   // BitBlt (level 3)
	// PORT26 (docs/EVENT_LOG.md v8, level 3 `drawbreak`): a plain PeekMessageA(PM_REMOVE) returned a message other than WM_PAINT while the
	// last one it returned was a WM_PAINT (a paint chain open); STEPS = the chain's repaints of the same window after its first
	void (*paintBreak)(const MSG &m, long steps) = nullptr;
	// CITY1 begin (hook 9.2 `set input paintsteps N`, docs/EVENT_LOG_V92.md D): a plain PeekMessageA(PM_REMOVE) returned a WM_PAINT that
	// took a paint step (same window as the WM_PAINT just before, Config::paintStepMs on, a stepped clock); STEPS = the chain's count after
	// it (paintChain, the `drawbreak` count). Called before the WM_PAINT is returned; the runner may run one idle frame there.
	void (*paintStep)(long steps) = nullptr;
	// CITY1 end
};
EventHooks &Hooks();

// ---------------------------------------------------------------- windows (USER32)
ATOM RegisterClassA(const WNDCLASSA *wc);
BOOL UnregisterClassA(const char *name, HINSTANCE inst);
HWND CreateWindowExA(DWORD exStyle, const char *className, const char *title, DWORD style, int x, int y, int w,
	int h, HWND parentOrOwner, HMENU menu, HINSTANCE inst, void *param);
BOOL DestroyWindow(HWND h);
BOOL IsWindow(HWND h);
BOOL IsWindowVisible(HWND h);
BOOL IsWindowEnabled(HWND h);
BOOL EnableWindow(HWND h, BOOL enable);
BOOL IsIconic(HWND h);
BOOL ShowWindow(HWND h, int cmd);
BOOL SetWindowPos(HWND h, HWND after, int x, int y, int cx, int cy, UINT flags);
BOOL MoveWindow(HWND h, int x, int y, int w, int h2, BOOL repaint);
BOOL GetWindowRect(HWND h, RECT *r);        // screen (frame) coordinates
BOOL GetClientRect(HWND h, RECT *r);
HWND GetParent(HWND h);                     // the parent of a child, the owner of a popup (Win32 rule)
LONG_PTR GetWindowLongA(HWND h, int index);
LONG_PTR SetWindowLongA(HWND h, int index, LONG_PTR value);
LRESULT DefWindowProcA(HWND h, UINT msg, WPARAM wp, LPARAM lp);
LRESULT CallWindowProcA(WNDPROC proc, HWND h, UINT msg, WPARAM wp, LPARAM lp);
HWND WindowFromPoint(POINT pt);
BOOL ScreenToClient(HWND h, POINT *p);
BOOL ClientToScreen(HWND h, POINT *p);
BOOL AdjustWindowRect(RECT *r, DWORD style, BOOL menu);                    // PORT: identity
BOOL AdjustWindowRectEx(RECT *r, DWORD style, BOOL menu, DWORD exStyle);   // PORT: identity
int GetSystemMetrics(int index);
HWND FindWindowA(const char *className, const char *title);

// ---------------------------------------------------------------- messages
BOOL PostMessageA(HWND h, UINT msg, WPARAM wp, LPARAM lp);
LRESULT SendMessageA(HWND h, UINT msg, WPARAM wp, LPARAM lp);
BOOL PeekMessageA(MSG *m, HWND h, UINT min, UINT max, UINT flags);
BOOL GetMessageA(MSG *m, HWND h, UINT min, UINT max);
LRESULT DispatchMessageA(const MSG *m);
BOOL TranslateMessage(const MSG *m);
void PostQuitMessage(int code);
UINT RegisterWindowMessageA(const char *name);
BOOL WaitMessage();
LONG GetMessageTime();
DWORD GetMessagePos();

// ---------------------------------------------------------------- timers and clock (USER32, WINMM, KERNEL32)
UINT_PTR SetTimer(HWND h, UINT_PTR id, UINT elapse, TIMERPROC proc);
BOOL KillTimer(HWND h, UINT_PTR id);
DWORD timeGetTime();
DWORD GetTickCount();
// PORT15, test harness only (the script command `clockto N`, docs/EVENT_LOG.md v6): timeGetTime() returns N from now on, counting on
// from there; the window timers keep their remaining time (they run on their own clock, TimerNow)
void SetClockForTest(DWORD now);
UINT timeBeginPeriod(UINT ms);              // PORT: no effect (the clock always has 1 ms resolution)
UINT timeEndPeriod(UINT ms);
void Sleep(DWORD ms);

// ---------------------------------------------------------------- invalidation and painting
BOOL InvalidateRect(HWND h, const RECT *r, BOOL erase);
BOOL InvalidateRegion(HWND h, const pb::Region &rgn, BOOL erase);   // InvalidateRgn with the port's region type
BOOL ValidateRect(HWND h, const RECT *r);
BOOL GetUpdateRect(HWND h, RECT *r, BOOL erase);
BOOL UpdateWindow(HWND h);
HDC BeginPaint(HWND h, PAINTSTRUCT *ps);
BOOL EndPaint(HWND h, const PAINTSTRUCT *ps);
HDC GetDC(HWND h);
int ReleaseDC(HWND h, HDC dc);

// ---------------------------------------------------------------- GDI objects (M3: fonts; pb/font.h)
using COLORREF = DWORD;           // 0x00BBGGRR
struct GdiObject {
	virtual ~GdiObject() = default;
	int kind = 0;                 // OBJ_FONT
	bool stock = false;           // GetStockObject: DeleteObject does nothing
};
struct HFONT__;
using HFONT = HFONT__ *;
using HGDIOBJ = GdiObject *;

// A DC is a target surface, an origin and an optional clip (pb/surface.h: "a DC is a surface and a clip").
// Window DCs draw into the frame surface at the window's position, clipped to its visible part (windows above it,
// children when WS_CLIPCHILDREN) and, in a paint, to the update region. M3 adds the text state (Win32 defaults:
// the stock SYSTEM_FONT, black text, white background, OPAQUE, TA_TOP | TA_LEFT | TA_NOUPDATECP, position (0, 0)).
struct DC {
	pb::Surface surface;        // shares the pixels of the target
	POINT origin;               // where logical (0, 0) lies on the surface
	bool clipped = false;
	pb::Region clip;            // surface coordinates (when clipped)
	HWND window = nullptr;      // window DCs: the window
	bool screen = false;        // draws into the frame surface (presentation follows)
	HFONT font = nullptr;       // nullptr = the stock SYSTEM_FONT
	COLORREF textColor = 0x000000;
	COLORREF bkColor = 0xFFFFFF;
	int bkMode = 2;             // OPAQUE
	UINT textAlign = 0;         // TA_TOP | TA_LEFT | TA_NOUPDATECP
	POINT cp;                   // current position (MoveToEx, TA_UPDATECP)
	GdiObject *pen = nullptr;   // M5: the selected pen (nullptr = the stock BLACK_PEN)
	GdiObject *brush = nullptr; // M5: the selected brush (nullptr = the stock WHITE_BRUSH)
};
HDC CreateSurfaceDC(const pb::Surface &s);  // a memory DC with a selected surface (PORT helper)
BOOL DeleteDC(HDC dc);
// BitBlt between DCs, clipped by the destination DC. The pixel work is pb::Surface::BitBlt (M2, 0x47cfc0 rules).
BOOL BitBlt(HDC dst, int x, int y, int w, int h, HDC src, int sx, int sy, DWORD rop);

// ---------------------------------------------------------------- text (GDI32, M3; core/src/win_text.cpp)
// The game's text calls (TEXT_AND_FONTS 3.3 / 3.4): CreateFontA with face "Book Antiqua", negative pixel heights,
// weights 0 / 500 / 700, ANTIALIASED_QUALITY; SetTextAlign (TA_BASELINE with left / right / centre, also TA_TOP,
// TA_BOTTOM, TA_UPDATECP), SetTextColor, SetBkColor, SetBkMode (TRANSPARENT, OPAQUE), SelectObject, TextOutA,
// GetTextExtentPoint32A, GetTextExtentPointA, LPtoDP. ExtTextOutA, DrawTextA (a subset, below), GetTextMetricsA,
// GetTextFaceA and GetCharWidth32A are provided for completeness and checked against GDI as well; the game itself
// does not call them (only the MediaView help library does). Strings are Windows-1252 bytes.
constexpr int LF_FACESIZE = 32;
struct LOGFONTA {
	LONG lfHeight = 0, lfWidth = 0, lfEscapement = 0, lfOrientation = 0, lfWeight = 0;
	BYTE lfItalic = 0, lfUnderline = 0, lfStrikeOut = 0, lfCharSet = 0, lfOutPrecision = 0, lfClipPrecision = 0,
		lfQuality = 0, lfPitchAndFamily = 0;
	char lfFaceName[LF_FACESIZE] = {};
};
struct TEXTMETRICA {
	LONG tmHeight = 0, tmAscent = 0, tmDescent = 0, tmInternalLeading = 0, tmExternalLeading = 0, tmAveCharWidth = 0,
		tmMaxCharWidth = 0, tmWeight = 0, tmOverhang = 0, tmDigitizedAspectX = 0, tmDigitizedAspectY = 0;
	BYTE tmFirstChar = 0, tmLastChar = 0, tmDefaultChar = 0, tmBreakChar = 0, tmItalic = 0, tmUnderlined = 0,
		tmStruckOut = 0, tmPitchAndFamily = 0, tmCharSet = 0;
};
struct SIZE {
	LONG cx = 0, cy = 0;
};
struct HFONT__ : GdiObject {
	LOGFONTA lf;
};
enum : int { FW_DONTCARE = 0, FW_NORMAL = 400, FW_MEDIUM = 500, FW_SEMIBOLD = 600, FW_BOLD = 700 };
enum : BYTE { ANSI_CHARSET = 0, DEFAULT_CHARSET = 1 };
enum : BYTE { DEFAULT_QUALITY = 0, NONANTIALIASED_QUALITY = 3, ANTIALIASED_QUALITY = 4 };
enum : UINT {
	TA_NOUPDATECP = 0, TA_UPDATECP = 1, TA_LEFT = 0, TA_RIGHT = 2, TA_CENTER = 6, TA_TOP = 0, TA_BOTTOM = 8,
	TA_BASELINE = 24,
};
enum : int { TRANSPARENT = 1, OPAQUE = 2 };
enum : UINT { ETO_OPAQUE = 0x2, ETO_CLIPPED = 0x4 };
enum : UINT {
	DT_TOP = 0x0, DT_LEFT = 0x0, DT_CENTER = 0x1, DT_RIGHT = 0x2, DT_VCENTER = 0x4, DT_BOTTOM = 0x8,
	DT_WORDBREAK = 0x10, DT_SINGLELINE = 0x20, DT_EXPANDTABS = 0x40, DT_NOCLIP = 0x100, DT_EXTERNALLEADING = 0x200,
	DT_CALCRECT = 0x400, DT_NOPREFIX = 0x800,
};
enum : int { OBJ_FONT = 6, ANSI_VAR_FONT = 12, SYSTEM_FONT = 13, DEFAULT_GUI_FONT = 17 };
enum : DWORD { FR_PRIVATE = 0x10 };
enum : DWORD { CT_CTYPE1 = 1 };
enum : WORD { C1_UPPER = 0x1, C1_LOWER = 0x2, C1_DIGIT = 0x4, C1_SPACE = 0x8, C1_PUNCT = 0x10, C1_CNTRL = 0x20,
	C1_BLANK = 0x40, C1_XDIGIT = 0x80, C1_ALPHA = 0x100 };

HFONT CreateFontA(int height, int width, int escapement, int orientation, int weight, DWORD italic, DWORD underline,
	DWORD strikeOut, DWORD charSet, DWORD outPrecision, DWORD clipPrecision, DWORD quality, DWORD pitchAndFamily,
	const char *face);
HFONT CreateFontIndirectA(const LOGFONTA *lf);
HGDIOBJ GetStockObject(int index);                 // SYSTEM_FONT, ANSI_VAR_FONT, DEFAULT_GUI_FONT (PORT: one stock font)
HGDIOBJ SelectObject(HDC dc, HGDIOBJ obj);         // fonts (returns the previous font)
BOOL DeleteObject(HGDIOBJ obj);
int GetObjectA(HGDIOBJ obj, int size, void *out);  // a font's LOGFONTA
COLORREF SetTextColor(HDC dc, COLORREF c);
COLORREF GetTextColor(HDC dc);
COLORREF SetBkColor(HDC dc, COLORREF c);
COLORREF GetBkColor(HDC dc);
int SetBkMode(HDC dc, int mode);
int GetBkMode(HDC dc);
UINT SetTextAlign(HDC dc, UINT align);
UINT GetTextAlign(HDC dc);
BOOL MoveToEx(HDC dc, int x, int y, POINT *old);
BOOL GetCurrentPositionEx(HDC dc, POINT *p);
BOOL TextOutA(HDC dc, int x, int y, const char *s, int n);
// PORT test hook (M7): when set and it returns true, TextOutA draws nothing (tests record the call instead)
extern std::function<bool(HDC, int, int, const char *, int)> g_textOutHook;
BOOL ExtTextOutA(HDC dc, int x, int y, UINT options, const RECT *rect, const char *s, UINT n, const int *dx);
// DrawTextA: DT_LEFT / CENTER / RIGHT, DT_TOP / VCENTER / BOTTOM (single line), DT_SINGLELINE, DT_WORDBREAK, line
// breaks at CR / LF / CR LF, DT_NOCLIP, DT_CALCRECT, DT_EXTERNALLEADING, DT_NOPREFIX; without DT_NOPREFIX "&x" draws x
// (PORT: the underline of the prefix character is not drawn), "&&" draws "&". Tabs are not expanded.
int DrawTextA(HDC dc, const char *s, int n, RECT *rect, UINT format);
BOOL GetTextExtentPoint32A(HDC dc, const char *s, int n, SIZE *size);
BOOL GetTextExtentPointA(HDC dc, const char *s, int n, SIZE *size);
BOOL GetTextMetricsA(HDC dc, TEXTMETRICA *tm);
int GetTextFaceA(HDC dc, int size, char *out);
BOOL GetCharWidth32A(HDC dc, UINT first, UINT last, int *widths);
BOOL LPtoDP(HDC dc, POINT *pts, int n);            // MM_TEXT: identity
BOOL DPtoLP(HDC dc, POINT *pts, int n);
// fonts private to the process (the port's start-up registers the game's BKANT.TTF, pb::LoadGameFonts)
int AddFontResourceExA(const char *path, DWORD flags, void *reserved);   // a pb::os path ("data:\\BKANT.TTF")
BOOL RemoveFontResourceExA(const char *path, DWORD flags, void *reserved);
void *AddFontMemResourceEx(const void *data, DWORD size, void *reserved, DWORD *numFonts);
BOOL RemoveFontMemResourceEx(void *handle);
// the locale calls of the text code (the system code page = Windows-1252; LOCALE_SYSTEM_DEFAULT 0x800)
BOOL GetStringTypeExA(DWORD locale, DWORD infoType, const char *s, int n, WORD *types);
BOOL IsDBCSLeadByte(BYTE c);                       // always FALSE in Windows-1252
char *CharNextA(const char *p);
char *CharPrevA(const char *start, const char *p);

// ---------------------------------------------------------------- M5: pens, brushes, lines, rectangles (core/src/win_gdi.cpp)
// The screen toolkit's vector drawing: CListBox::DrawScrollBar 0x504e70 (five solid one-pixel pens, MoveToEx / LineTo,
// a solid brush and FillRect), the edit control's background (WM_CTLCOLOREDIT brush). Only PS_SOLID pens of width
// 0 / 1 and solid brushes are used by these paths. LineTo follows GDI: the end point is not drawn; axis-aligned lines
// are exact; other lines use Bresenham (PORT: GDI's exact rule for diagonal lines was not measured; the game's
// diagonal lines belong to puzzles, M8).
enum : int { OBJ_PEN = 1, OBJ_BRUSH = 2 };
enum : int { PS_SOLID = 0, PS_NULL = 5 };
enum : int { WHITE_BRUSH = 0, LTGRAY_BRUSH = 1, GRAY_BRUSH = 2, DKGRAY_BRUSH = 3, BLACK_BRUSH = 4, NULL_BRUSH = 5,
	WHITE_PEN = 6, BLACK_PEN = 7, NULL_PEN = 8 };
struct HPEN__ : GdiObject {
	int style = PS_SOLID, width = 1;
	COLORREF color = 0;
};
using HPEN = HPEN__ *;
struct HBRUSH__ : GdiObject {
	bool null = false;
	COLORREF color = 0;
};
// M5: Windows 98's GDI rules where they differ from Windows 10's (measured on the retail main menu, build/BASE1, docs/
// PORT_M5.md): a solid text / pen colour goes to a 16-bit surface as (channel - 4) >> 3 (Windows 10 and M2's software
// GDI: channel >> 3), and TA_CENTER puts the odd pixel right of x. Off (Windows 10 rules) by default; the M5 application
// switches it with the text look setting (owner's choice), together with pb::font::SetSmoothing(None).
void SetWin98TextRules(bool on);
bool Win98TextRules();
uint32_t SolidPixel(const pb::Surface &s, COLORREF c);   // a solid colour as text / pens write it into `s`
HPEN CreatePen(int style, int width, COLORREF color);
HBRUSH CreateSolidBrush(COLORREF color);
HGDIOBJ GetStockGdiObject(int index);              // the stock brushes / pens (GetStockObject keeps the fonts)
BOOL LineTo(HDC dc, int x, int y);                 // GDI1: Windows 98's pens (pb::gdi rules 1 / 2, MEASURED: docs/GDI_M1.md)
BOOL Polyline(HDC dc, const POINT *pts, int n);    // M28 / GDI1: every segment by LineTo's pen rule
int FillRect(HDC dc, const RECT *r, HBRUSH b);     // USER32 FillRect: logical rectangle, right / bottom excluded
int FrameRect(HDC dc, const RECT *r, HBRUSH b);    // USER32 FrameRect (GDI1: was jessestrips.cpp's FrameRectB, M35)
BOOL Rectangle(HDC dc, int l, int t, int r, int b);
BOOL Ellipse(HDC dc, int l, int t, int r, int b);   // M8 (win_gdi.cpp)
// USER32 rectangle helpers (the toolkit calls them on its own rectangles)
BOOL IntersectRect(RECT *dst, const RECT *a, const RECT *b);
BOOL UnionRect(RECT *dst, const RECT *a, const RECT *b);
BOOL InflateRect(RECT *r, int dx, int dy);
BOOL OffsetRect(RECT *r, int dx, int dy);
BOOL PtInRect(const RECT *r, POINT p);
BOOL CopyRect(RECT *dst, const RECT *src);
BOOL SetRect(RECT *r, int l, int t, int rr, int b);
BOOL SetRectEmpty(RECT *r);
BOOL IsRectEmpty(const RECT *r);
BOOL EqualRect(const RECT *a, const RECT *b);
// system colours (Windows 98 "Windows Standard" scheme: the edit control's selection colours)
enum : int { COLOR_WINDOW = 5, COLOR_WINDOWTEXT = 8, COLOR_HIGHLIGHT = 13, COLOR_HIGHLIGHTTEXT = 14, COLOR_GRAYTEXT = 17 };
DWORD GetSysColor(int index);

// ---------------------------------------------------------------- M5: window text and the EDIT control (win_edit.cpp)
enum : UINT {
	WM_SETTEXT = 0x000C, WM_GETTEXT = 0x000D, WM_GETTEXTLENGTH = 0x000E, WM_SETFONT = 0x0030, WM_GETFONT = 0x0031,
	EM_GETSEL = 0x00B0, EM_SETSEL = 0x00B1, EM_LIMITTEXT = 0x00C5, EM_REPLACESEL = 0x00C2,
};
enum : WORD { EN_CHANGE = 0x0300, EN_UPDATE = 0x0400 };
BOOL SetWindowTextA(HWND h, const char *s);       // WM_SETTEXT
int GetWindowTextA(HWND h, char *buf, int max);    // WM_GETTEXT
int GetWindowTextLengthA(HWND h);
// The system "EDIT" class (CEditBox 0x44000000 child, subclassed by 0x509930). PORT: a single-line edit control of
// the Win32 rules the game uses: WM_SETTEXT / WM_GETTEXT, EM_SETSEL / EM_GETSEL / EM_LIMITTEXT, WM_SETFONT, WM_CHAR
// (printable characters, Backspace), WM_KEYDOWN (Left, Right, Home, End, Delete, Shift selection), WM_LBUTTONDOWN
// (caret to the click), EN_CHANGE through WM_COMMAND to the parent, the colours of WM_CTLCOLOREDIT from the parent,
// the selection in COLOR_HIGHLIGHT / COLOR_HIGHLIGHTTEXT, a one-pixel caret while focused. Registered by Init.
void RegisterEditClass();
// test helpers: the edit's caret visibility (blink phase) and its state
void EditSetCaretBlink(bool blinking);             // PORT: tests freeze the caret (true = blink every 500 ms, default)
// PORT (UIX1): the text LEFT and TOP pixels from the window's upper left corner (a field higher than its letters), and moved to the left when its end with the caret would
// lie beyond the right edge. Never called: the text at the top, as Win32's single line
void EditSetTextTop(HWND h, int top, int left = 1);

// ---------------------------------------------------------------- capture, focus, activation, cursor
HWND SetCapture(HWND h);
BOOL ReleaseCapture();
HWND GetCapture();
HWND SetFocus(HWND h);
HWND GetFocus();
HWND GetActiveWindow();
HWND SetActiveWindow(HWND h);
BOOL SetForegroundWindow(HWND h);
HCURSOR LoadCursorA(HINSTANCE inst, const char *name);   // resource id through MAKEINTRESOURCEA
HCURSOR SetCursor(HCURSOR c);
HCURSOR GetCursor();
int ShowCursor(BOOL show);
BOOL DestroyCursor(HCURSOR c);
BOOL GetCursorPos(POINT *p);
BOOL SetCursorPos(int x, int y);
struct Cursor {
	HINSTANCE inst = nullptr;
	unsigned resourceId = 0;     // 0x6d arrow, 0x73 wait, 0x74 I-beam, per-puzzle ids (PORT_REQUIREMENTS 2.9)
	std::string name;            // named cursors (IDC_* passed as integers keep resourceId)
};

// ---------------------------------------------------------------- keyboard state
SHORT GetKeyState(int vk);                  // as of the last message read from the queue
SHORT GetAsyncKeyState(int vk);             // physical state now (low bit: pressed since the last call)
BOOL GetKeyboardState(BYTE *state256);

// ---------------------------------------------------------------- dialogs, locks
int MessageBoxA(HWND owner, const char *text, const char *caption, UINT type);
void InitializeCriticalSection(CRITICAL_SECTION *cs);
void DeleteCriticalSection(CRITICAL_SECTION *cs);
void EnterCriticalSection(CRITICAL_SECTION *cs);
void LeaveCriticalSection(CRITICAL_SECTION *cs);
LONG InterlockedIncrement(std::atomic<LONG> *v);
LONG InterlockedDecrement(std::atomic<LONG> *v);
LONG InterlockedExchange(std::atomic<LONG> *v, LONG value);

} // namespace pbwin
#endif
