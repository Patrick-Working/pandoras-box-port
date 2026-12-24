// pb/puzzle.h -- milestone M8: the puzzle host (docs/understanding/UI_TOOLKIT.md 2.1, GAME_SCREENS.md 3.2 / 4.7, PUZZLES_D.md).
// Sources: src_tu/tu037_basepuzzle.cpp (CBasePuzzle, TU 37), tu015_rubiknotify.cpp + tu016h_notifyslots.cpp (CRubikNotify,
// the service interface the puzzles call), tu016_puzzlehost.cpp (the type table, LaunchPuzzle 0x4267e0, ShutdownPuzzle
// 0x4271b0, SavePuzzleState 0x427200), tu022_puzzlescreen.cpp (CPuzzleScreen and CRandomPuzzleScreen), tu030_timerdisplay.cpp
// (the timer texts), tu006_app.cpp (the frame commands 0x12f / 0x131 / 0x133 / 0x135), 0x427150 (Restart, read from the
// exe's instructions: no source row), tu029_appinit.cpp IdleTick 0x441910 (the puzzle tick), tu112_scrdialog.cpp
// (CProgressDialog, the "Loading..." box).
// Virtual slots from the exe's vtables (build/PORT8/vtables.txt): CBasePuzzle 0x589584, CRubikNotify 0x5866f4,
// CPuzzleScreen 0x5862dc, CRandomPuzzleScreen 0x586374, CMainPanel 0x593080.
// PORT deviations are marked "PORT:" (main ones: the puzzle's sounds are the silent facade's; the developer flags
// g_005ba4b0 / b1 / b2 are constant 0 as in the retail exe; modes 2 to 5 (city, practice, workshop) need M9 / the city
// screens and are entered only as far as their code is shared with mode 1).
#ifndef PB_PUZZLE_H
#define PB_PUZZLE_H
#include "pb/stopwatch.h"
#include "pb/text_layout.h"
#include "pb/ui.h"
#include "pb/game_state.h"

#include <functional>
#include <memory>
#include <stack>
#include <string>
#include <vector>

namespace pb {

class CBasePuzzle;
class CPuzzleScreen;

// ---------------------------------------------------------------- the play globals (TU 23 / 22 / 16)
struct PlayGlobals {
	int mode = 0;                    // g_005bae9c 1 random, 2 city, 3 practice, 4 workshop, 5 practice city
	int leftFor = 0;                 // g_005bae90 the screen the puzzle screen was left for
	int result = 0;                  // g_005baea4 the last Finish (0 solved)
	bool ended = false, finished = false;   // g_005baea8 / g_005baea9
	bool hintShown = false;          // g_005baeaa
	bool helpersLocked = false;      // g_005ba4fe
	bool menuOpen = false;           // g_005ba426 the drop-down menu is open (no timed tip then; the menu: not ported yet)
	bool firstHelp = false;          // g_005ba57d the first quick help is due (IdleTick posts 0x8065)
	int pause = 0;                   // g_005ba580 pause depth
	int typeIndex = -1;              // g_005a99f4 the running puzzle's type
	Stopwatch watch, frame;          // g_005ba548 (puzzle time), g_005ba590 (frame time: IdleTick's tick)
	bool timerOption = true;         // g_005ba674 options 'Timer'
	bool sound = true, music = true, audio = false;   // g_005ba57c, g_005ba4f4, g_005ba4c8 (PORT: no audio device: M10)
	// the timer display (TU 30)
	bool timerShown = true;          // g_005bb10a
	CText *timeText = nullptr, *timeShadow = nullptr;   // g_005bb10c / g_005bb110
	int lastSec = -1, lastMin = -1, lastHour = -1;      // g_005bb114 / 118 / g_005aa72c
	// the running puzzle
	std::unique_ptr<CBasePuzzle> puzzle;   // g_005bad38
	bool endsInOwnCall = false;      // PORT: the next ShutdownPuzzle runs inside the puzzle's own call (CWorkShopPuzzleScreen::Finish)
	std::unique_ptr<MultiDirectory> dirPuzzle, dirType, dirSub1, dirSub2;   // g_005bac10, g_005bace8, g_005bac30, g_005bad10
	TestLog<std::string> log;        // PORT test hook: what the host did (launch, finish, restart ...)
};
PlayGlobals &PG();

// the puzzle types (g_005bac50, 12 x {folder, title, frame screen id}; StaticInit_PuzzleTypeTable 0x426030)
struct PuzzleType { const char *code; const char *name; int id; };
const PuzzleType &PuzzleTypeOf(int index);

// ---------------------------------------------------------------- CRubikNotify (vtable 0x5866f4, 48 slots): the host API
class CRubikNotify {
public:
	bool Init(const std::string &title) { (void)title; return true; }   // slot 0 0x424ad0
	void RequestQuit();                      // slot 3 0x424ae0
	void Pause();                            // slot 4 0x4248a0
	void Resume();                           // slot 5 0x4249b0
	int GetPauseCount();                     // slot 6 0x424ac0
	bool IsSoundOn();                        // slot 11
	bool IsMusicOn();                        // slot 12
	bool IsAudioAvailable();                 // slot 13 0x424830
	bool GetFlag4B1() { return false; }      // slot 14 0x424850 (g_005ba4b1: never set in the retail exe)
	void PauseTimers();                      // slot 15 0x424860
	void ResumeTimers();                     // slot 16 0x424880
	bool IsTimerEnabled();                   // slot 19 0x424840
	bool NotifyFinish();                     // slot 20 0x424c90
	bool SetMode(int mode);                  // slot 22 0x424b10
	bool AddToggleButton(int key, const std::vector<std::string> &faces, const pbwin::RECT &r, Directory *dir);   // slot 27 0x424eb0
	bool AddPushButton(int key, const std::vector<std::string> &faces, const pbwin::RECT &r, Directory *dir);     // slot 25 0x425030
	// PORT27 (Image Hole): slot 26 AddRadioGroup 0x424cf0 (a radio button, mode 3, with its group's ids) and slot 28 AddBitmapObject
	// 0x425370 (f_004fc050: a CBitmap of the file NAME in DIR)
	bool AddRadioGroup(int key, const std::vector<std::string> &faces, const std::vector<int> &group, const pbwin::RECT &r, Directory *dir);
	bool AddBitmapObject(int key, const std::string &name, const pbwin::RECT &r, Directory *dir);
	bool AddText(int key, const std::string &text, const std::string &font, int height, int align, uint32_t color, const pbwin::RECT &r);   // slot 30 0x4251b0
	bool SetText(int key, const std::string &s);   // slot 31 0x4252c0
	bool RemoveObject(int key);              // slot 32 0x425310
	void SetPuzzleSetting(int key, int value);   // slot 42 0x425a90
	int GetPuzzleSetting(int key);           // slot 43 0x4259f0 (equivalent row)
	void SetPuzzleTypeFlag(bool on);         // slot 44 0x425f50
	bool GetPuzzleTypeFlag();                // slot 45 0x425ee0
	void AfterHintUsed(bool used);           // slot 46 0x4254c0
	int GetMusicLevel();                     // slot 47 0x4246b0
	int m_result = 1;                        // +4
};
CRubikNotify &Host();                        // g_005babc0

// ---------------------------------------------------------------- the panel root (CMainPanel vtable 0x593080; CPanel 0x593040)
// Rotascope's panel tree is the root alone (no children): Draw copies the background, Invalidate redraws and invalidates.
class CMainPanel {
public:
	CMainPanel(pbwin::HWND wnd, Surface *work, const pbwin::RECT &r) : m_rc(r), m_wnd(wnd), m_work(work) {}   // 0x573fe0
	void Draw(Surface *dc, const pbwin::RECT *clip);     // slot 1 0x5740d0 (+ CPanel::Draw 0x573ac0: no children)
	void Invalidate(const pbwin::RECT *r);               // slot 3 0x573b60
	int HandleMsg(pbwin::MSG *m, char *f);               // slot 4 0x574130 (no focus / children: nothing)
	pbwin::RECT m_rc;                        // +0xc
	Surface m_back;                          // +0x38
	pbwin::HWND m_wnd;                       // g_005d60f4
	Surface *m_work;                         // g_005d60f0
};

// ---------------------------------------------------------------- CProgressDialog (TU 112, screen 0x4b0): the "Loading..." box
class CProgressDialog : public CScrDialog {
public:
	explicit CProgressDialog(int screen) : CScrDialog(screen) {}   // 0x4f6890
	pbwin::HWND Create(pbwin::RECT r) override;   // 0x4f6970
	bool Destroy() override;                 // 0x4f6be0
	void SetProgress(int percent);           // 0x4f6c10
	int m_percent = 0;
	int m_order[12] = {};
	std::string m_title;
	pbwin::HFONT m_font = nullptr;
	Surface m_art, m_artMask;
};

// ---------------------------------------------------------------- CBasePuzzle (vtable 0x589584, base CScrDialog, 0x154 bytes)
class CBasePuzzle {
public:
	CBasePuzzle(CRubikNotify *host, Directory *dirPuzzle, Directory *dirType);   // 0x46ebb0
	virtual ~CBasePuzzle();                  // slot 3 0x46ede0
	// PORT: the exe may delete a puzzle INSIDE that puzzle's own call (a workshop's next puzzle: NotifyFinish 0x424c90 -> 0x438c10 ->
	// GotoScreen -> ShutdownPuzzle 0x4271b0): the destructor's work is done at once (window, buttons, sounds, settings, the type's
	// globals) and the call then returns into the freed block. EndNow does that work at the same moment; the C++ object stays valid
	// (empty) for the frames still on the stack and its block is freed later (DeferShutdownDelete, ui.h). Teardown = the body of the
	// type's own destructor, which calls it; the base's part is TeardownBase. Each runs once (m_tornDown).
	void EndNow();
	virtual void Teardown() {}
	bool m_tornDown = false;
	virtual pbwin::HWND Start(pbwin::HINSTANCE inst, pbwin::HWND parent);   // slot 7 0x46f020 (base part; returns 0)
	virtual bool Close() { return true; }    // slot 8 (0x4724c0 in every puzzle)
	virtual bool Tick(double) { return false; }   // slot 9 0x4254a0
	virtual pbwin::LRESULT HandleMsg(pbwin::HWND h, pbwin::UINT msg, pbwin::WPARAM wp, pbwin::LPARAM lp);   // slot 10 0x46f7e0
	virtual void RelayMouse(pbwin::LPARAM msg) { (void)msg; }   // slot 11 0x46f920 (m_relayWnd is never set)
	virtual void OnPause() {}                // slot 12
	virtual void OnResume() {}               // slot 13
	virtual void SoundOff() {}               // slot 16 (0x401cd0 for Rotascope)
	virtual void SoundOn() {}                // slot 17
	virtual void MusicOff() {}               // slot 18
	virtual void MusicOn() {}                // slot 19
	virtual void OnButton(int) {}            // slot 20 0x423bf0
	virtual void OnToggle(int, bool) {}      // slot 21 0x423b60
	virtual void AutoSolve() {}              // slot 22
	virtual void ShowHint(bool) {}           // slot 25 0x423bf0
	virtual bool SaveState(Directory *) { return false; }   // slot 26 0x425490
	virtual bool Restart() { return false; } // slot 27 0x46f470
	bool CreateBackBuffer(int w, int h, int bpp);   // 0x46f810
	bool CreatePuzzleWindow(int w, int h);   // 0x46f850
	void PaintBackdrop(Surface *dc);         // 0x46f940
	void PaintBackdropDC(pbwin::HDC dc);     // 0x46f940 as the exe calls it: BitBlt into a DC (PORT20: Lamb Chops' paused paint)
	void PaintOverlays(pbwin::HDC hdc);      // 0x46f9c0 (partial row, proven equivalent)
	void ShowTip(const std::string &text, pbwin::POINT pos, int width, int delay);   // 0x46ff10
	void ShowPrompt(const std::string &text, pbwin::POINT pos, int width);          // 0x4700a0
	void ShowMessage(const std::string &text, const std::string &caption);          // 0x470350
	bool OpenProgress();                     // 0x470400
	void SetProgress(int percent);           // 0x4704a0
	void CloseProgress();                    // 0x4704c0
	pbwin::HCURSOR PushCursor(pbwin::HCURSOR c);   // 0x46f480
	void PopCursor();                        // 0x46f630
	pbwin::HWND Wnd() const { return m_hwndPuzzle; }

	Directory *m_dirPuzzle;                  // +0x4c
	Directory *m_dirType;                    // +0x50
	Surface m_backdrop;                      // +0x54
	std::unique_ptr<CProgressDialog> m_progress;   // +0x70
	std::stack<pbwin::HCURSOR> m_cursorStack;      // +0x1c
	CRubikNotify *m_host;                    // +0xe0
	Surface m_work;                          // +0xe4 648 x 540 x 16
	pbwin::HINSTANCE m_hInstance = nullptr;  // +0xec
	pbwin::HWND m_relayWnd = nullptr;        // +0xf4
	bool m_showContinue = false;             // +0xf8
	pbwin::HFONT m_fontBanner = nullptr;     // +0xfc
	std::string m_textContinue;
	std::string m_tipText;                   // +0x104
	TextLayout m_tipLayout;
	pbwin::POINT m_tipPos;
	pbwin::RECT m_tipRect;
	pbwin::HFONT m_fontTip = nullptr;        // +0x120
	int m_tipDelay = 0;
	uint32_t m_tipStart = 0;
	bool m_tipShown = false;
	std::string m_promptText;                // +0x128
	TextLayout m_promptLayout;
	pbwin::POINT m_promptPos;
	pbwin::RECT m_promptRect;
	pbwin::HFONT m_fontPrompt = nullptr;     // +0x144
	bool m_lessonMode = false;               // +0x148
	bool m_noProgress = false;               // +0x149
	pbwin::HWND m_hwndPuzzle = nullptr;      // +0x14c
	pbwin::HWND m_hwndParent = nullptr;      // +0x150
	pbwin::HCURSOR m_waitCursor = nullptr;
private:
	void TeardownBase();                     // 0x46ee00
};
extern int g_puzzleWindows;                  // g_005bb488 (the window class is registered by the first)
pbwin::LRESULT PuzzleWndProc(pbwin::HWND h, pbwin::UINT m, pbwin::WPARAM w, pbwin::LPARAM l);   // 0x470230

// ---------------------------------------------------------------- the launcher (TU 16) and the timer display (TU 30)
// LaunchPuzzle 0x4267e0: n = type, name = the puzzle path ("LEVEL.01.MAUI\CITY.06.CAIRO\PUZZLE.03.RTT"), lesson, flag 4 (no progress)
bool LaunchPuzzle(int n, const std::string &name, bool lesson, bool p4);
bool ShutdownPuzzle();                       // 0x4271b0
void SavePuzzleState(Directory *dir);        // 0x427200
int CurPuzzleTypeKey();                      // 0x427190
bool CreateTimerTexts();                     // 0x443960
void UpdateTimerDisplay();                   // 0x443b90
std::string TimeText(uint32_t ms);           // the h:mm:ss of GetTimeFormatA(0, 0xc) as the US locale writes it
void PuzzleIdleTick();                       // the puzzle part of IdleTick 0x441910 (120 Hz tick, timer, first help)

// ---------------------------------------------------------------- the frame screens (TU 22)
class CPuzzleScreen : public CScreen {   // vtable 0x5862dc (frames >= 2000; the city puzzle, mode 2)
public:
	bool Enter(pbwin::HWND h, Surface *back) override;                  // slot 9 0x435810
	bool Leave(int next) override;                                       // slot 10 0x435df0
	pbwin::LRESULT HandleMsg(pbwin::HWND h, pbwin::UINT msg, pbwin::WPARAM wp, pbwin::LPARAM lp, bool def) override;   // slot 11 0x435740
	void OnEntered() override;                                           // slot 6 0x435e70
	virtual void DisableHelpers();                                       // slot 13 0x436120
	virtual void EnableHelpers();                                        // slot 14 0x436280
	virtual void ToggleHint();                                           // slot 15 0x435f10
	virtual void Continue();                                             // slot 16 0x436770
	virtual bool Finish(int ok);                                         // slot 17 0x436fa0
	bool m_finished = false;
};
class CRandomPuzzleScreen : public CPuzzleScreen {   // vtable 0x586374 (screen 1100, mode 1)
public:
	bool Enter(pbwin::HWND h, Surface *back) override;                  // slot 9 0x437ea0
	pbwin::LRESULT HandleMsg(pbwin::HWND h, pbwin::UINT msg, pbwin::WPARAM wp, pbwin::LPARAM lp, bool def) override;   // slot 11 0x437fb0
	void OnEntered() override;                                           // slot 6 0x4380e0
	void EnableHelpers() override;                                       // slot 14 0x4383c0
};
// M11: the tutorial's lesson frame (vtable 0x586290, screen 1103, mode 5). Its HandleMsg 0x4387d0 and EnableHelpers 0x4383c0
// are CRandomPuzzleScreen's bodies (the exe folds EnableHelpers; HandleMsg is the same quick help of the type's frame)
class CPracticeCityPuzzleScreen : public CRandomPuzzleScreen {
public:
	bool Enter(pbwin::HWND h, Surface *back) override;                  // slot 9 0x438560
	void OnEntered() override;                                           // slot 6 0x438900 (the type's help marked seen, not shown)
};
// PORT13: the practice frame (vtable 0x586328, screen 1101, mode 3): a type's lesson offered before its first puzzle (the city's
// StartPuzzle 0x406130 and the Puzzles Only list answer Yes to 0x3f7). HandleMsg 0x438290 is CRandomPuzzleScreen's body,
// EnableHelpers is folded with it (0x4383c0), slot 6 is CPracticeCityPuzzleScreen's 0x438900; Continue 0x436ba0 starts the recorded
// puzzle (g_005baeac) after the lesson.
class CPracticePuzzleScreen : public CRandomPuzzleScreen {
public:
	bool Enter(pbwin::HWND h, Surface *back) override;                  // slot 9 0x438180
	void OnEntered() override;                                           // slot 6 0x438900
	void Continue() override;                                            // slot 16 0x436ba0
};
// CITY1 begin (docs/PORT_M40.md): the workshop frame (vtable 0x586244, screen 1102 = 0x44e, mode 4): the level's own puzzles, started
// by the city's fifth trickster face (CCityScreen::Cmd519_StartCityPuzzle 0x4037d0). Slot 6 is CRandomPuzzleScreen's 0x4380e0, slot 14
// CPuzzleScreen's 0x436280 (the hint and the Free Puzzle in mode 4).
class CWorkShopPuzzleScreen : public CPuzzleScreen {
public:
	bool Enter(pbwin::HWND h, Surface *back) override;                  // slot 9 0x438960
	pbwin::LRESULT HandleMsg(pbwin::HWND h, pbwin::UINT msg, pbwin::WPARAM wp, pbwin::LPARAM lp, bool def) override;   // slot 11 0x438ae0
	void OnEntered() override;                                           // slot 6 0x4380e0
	void Continue() override;                                            // slot 16 0x436980
	bool Finish(int ok) override;                                        // slot 17 0x438c10
};
bool DeleteLevelRecord(GameState &gs, int id);   // GameState::DeleteLevelRecord 0x428c20
// CITY1 end
bool ShowSolvedDialog();                     // 0x435220 (CSuccessDlg, screen 130)
// the city screen's two calls from Finish (mode 2): OnPuzzleFinished 0x40a130 (solved) and SetLastResult (every end);
// set by the city screen (M9) while it exists
extern std::function<void()> onCitySolved;
extern std::function<void(int)> onCityResult;
// GameState::EnsurePuzzleRecordDir 0x42a740 and Finish's record save (modes 2 / 4): see puzzle_host.cpp
bool EnsurePuzzleRecordDir(GameState &gs, int id);
bool SavePuzzleRecord(GameState &gs, int key);
// PORT24: GameState::DeletePuzzleRecord 0x428c50 (CPuzzleScreen::Continue 0x436770 after a solved city puzzle) and DeleteCityRecord
// 0x4289d0 (CMapScreen::Cmd400_CityClicked 0x422f30 when another city is chosen): see puzzle_host.cpp
bool DeletePuzzleRecord(GameState &gs, int id);
bool DeleteCityRecord(GameState &gs, int id);
void CmdTogglePause(int id);                 // 0x414e10 (0x12f; also Pause / F3)
void CmdRestart(int id);                     // 0x427150 (0x130)
void CmdHelp(int id);                        // 0x414e50 (0x131)
void CmdFreePuzzle(int id);                  // 0x436430 (0x132)
void CmdToggleHint(int id);                  // 0x414e70 (0x133)
void CmdContinue(int id);                    // 0x414eb0 (0x135)
void RegisterPuzzleCommands();               // AppInit's SetCommand(0x12f .. 0x135)
// MessageBox::ShowText 0x4f6e00: CMessageDialog(0x4b0, text, type) run modally (as ShowMessageId with a text)
int ShowMessageText(const std::string &text, int type, int def);

} // namespace pb
#endif
