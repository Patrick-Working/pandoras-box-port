// pb/story.h -- milestone M9: the story path's screens (docs/PORT_M9.md).
// Sources (read for understanding; every row confirmed against bin/PANDORA.EUL as listed in PORT_M9.md):
//   src_tu/tu014_movie.cpp CMovieScreen (vtable 0x586430), tu009_levelanim.cpp CLevelAnimScreen (screen 40, vtable 0x5864c4),
//   tu019_video.cpp (the video player 0x42e260 / its event 0x42e460), tu013_mission.cpp CMissionScreen (screen 250,
//   vtable 0x5863c0), tu027_story.cpp CStoryElement (vtable 0x5869a4), tu012_mapscreen.cpp CMapScreen (screen 400, vtable
//   0x5865ec) and CCityNameObject (vtable 0x586624), tu001_cityscreen.cpp FirstVisitHelp 0x405340 (slot 6 of the map, city,
//   gallery, practice and random screens: one folded body).
// PORT deviations (marked in the code): without a VideoSink (pb_evt, the tests) no video is played (the player posts its
// "complete" event at once: the screens pass through exactly as after the movie; with one: docs/PORT_VIDEO.md); the map's two sea creatures (sprites "serpent1.png" / "serpent2.png", a
// random appearance 3-5 s after Enter) are not drawn yet.
#ifndef PB_STORY_H
#define PB_STORY_H
#include "pb/ui.h"
#include "pb/text_layout.h"
#include "pb/sprite.h"

#include <deque>
#include <functional>
#include <string>
#include <vector>

namespace pb {

enum : pbwin::UINT { PB_WM_VIDEO_EVENT = 0x40d };   // the video graph's notify message (SetNotifyWindow(main, 0x40d))

// the video player (TU 19): Play 0x42e260 (PORT: without a VideoSink nothing is shown and the "complete" event is posted at once),
// the event handler 0x42e460 (MainWndProc's 0x40d)
void PlayVideo(const std::string &path, const pbwin::RECT &rc);
void VideoEvent();                                // 0x42e460
// VID1 (docs/PORT_VIDEO.md); all four do nothing when no VideoSink is set (pb_evt, the test programs)
void StopVideo();                                 // 0x42e660: a click, Enter, Esc or Space ends the movie
bool VideoPlaying();                              // g_005bab98
void VideoIdle();                                 // PORT: a movie that ended behind a dialog: go on once the dialog is closed
void AbandonVideo();                              // PORT: the game is quit: the movie ends and nothing follows
std::vector<pbwin::RECT> OpenDialogRects();       // the dialogs' places in the frame: they stay above the movie
extern TestLog<std::string> g_videoLog;           // PORT test hook: the videos asked for

class CMovieScreen : public CScreen {   // vtable 0x586430
public:
	bool Enter(pbwin::HWND h, Surface *back) override;                  // slot 9 0x424480
	bool Leave(int next) override;                                       // slot 10 0x4244d0
	pbwin::LRESULT HandleMsg(pbwin::HWND h, pbwin::UINT msg, pbwin::WPARAM wp, pbwin::LPARAM lp, bool def) override;   // slot 11 0x4244f0
	bool Paint(const pbwin::PAINTSTRUCT &ps) override;                   // slot 12 0x424530
	virtual void OnMovieDone(int completed);                             // slot 13 0x424470 (empty)
};

class CLevelAnimScreen : public CMovieScreen {   // vtable 0x5864c4, screen 40
public:
	void OnEntered() override {}                                         // slot 6 = 0x401cd0 (the empty function: no quick help)
	bool Enter(pbwin::HWND h, Surface *back) override;                  // 0x4191e0 (equivalent row)
	bool Leave(int next) override;                                       // 0x4194f0
	pbwin::LRESULT HandleMsg(pbwin::HWND h, pbwin::UINT msg, pbwin::WPARAM wp, pbwin::LPARAM lp, bool def) override;   // 0x419510
	bool Paint(const pbwin::PAINTSTRUCT &ps) override;                   // 0x419550
	void OnMovieDone(int completed) override;                            // 0x4195d0
	Surface m_frame;                                                     // "aviback.png"
};
extern bool g_introPlaying;                                              // g_005ba65c

// CStoryElement (vtable 0x5869a4): the story text box of the mission screen (object 0x15f)
class CStoryElement : public CScreenObject {
public:
	CStoryElement(int id, pbwin::RECT rc, int nText, int action);       // 0x4401a0
	~CStoryElement() override = default;                                 // 0x4402e0
	int Type() const override { return 0x101; }                          // PORT: a code-made object (no screen.dat type)
	bool Init(int screenId, const Surface &bmp) override;               // slot 5 0x4404d0
	bool Exit() override;                                                // slot 6 0x4405c0
	pbwin::LRESULT HandleMsg(pbwin::HWND h, pbwin::UINT msg, pbwin::WPARAM wp, pbwin::LPARAM lp, bool def) override;   // slot 13 0x440950
	bool Draw(const pbwin::PAINTSTRUCT &ps) override;                    // slot 14 0x440730 (partial row, checked by the picture)
	void SetRect(const pbwin::RECT &r) override;                         // slot 15 0x440710
	void SetStoryText(int n);                                            // 0x440360
	void SetTextRect(const pbwin::RECT &r);                              // 0x440470
	void RebuildBackground();                                            // 0x4405e0
	std::string s40;                 // +0x40 the text
	TextLayout t44;                  // +0x44
	Surface m30, m38;                // +0x30 the black panel, +0x38 its alpha map "storyalpha0.bmp"
	pbwin::HFONT f78 = nullptr, f7c = nullptr;   // regular / bold (-14)
	int f80 = 0;                     // action id (0: none)
	bool f84 = false;                // pressed
	int f88 = 0, f8c = 0;            // the text id's tens / units (the story music)
	pbwin::RECT rc90{};              // the text rectangle (m_rc inset by 15)
	void WideFonts();                // PORT (UIX4)
	int m_em = 14;                   // PORT (UIX4): the letters' height
};

class CMissionScreen : public CScreen {   // vtable 0x5863c0, screen 250
public:
	bool Enter(pbwin::HWND h, Surface *back) override;                  // 0x423ef0
	bool Leave(int next) override;                                       // 0x423fd0
	pbwin::LRESULT HandleMsg(pbwin::HWND h, pbwin::UINT msg, pbwin::WPARAM wp, pbwin::LPARAM lp, bool def) override;   // 0x424080
	bool Paint(const pbwin::PAINTSTRUCT &ps) override;                   // 0x424010
	Surface m_box;                   // +0xa8 "box<level>0.bmp"
};

// CCityNameObject (vtable 0x586624): a city's name label on the world map (object 0x1cc + city id)
class CCityNameObject : public CScreenObject {
public:
	explicit CCityNameObject(int id) { m_nId = id; }                     // (CScreenObject's default constructor + the id)
	~CCityNameObject() override = default;                               // 0x422fd0
	int Type() const override { return 0x102; }                          // PORT: a code-made object
	bool Init(int screenId, const Surface &bmp) override;               // slot 5 0x423040
	bool Exit() override;                                                // slot 6 0x423650
	pbwin::LRESULT HandleMsg(pbwin::HWND h, pbwin::UINT msg, pbwin::WPARAM wp, pbwin::LPARAM lp, bool def) override;   // 0x423690
	bool Draw(const pbwin::PAINTSTRUCT &ps) override;                    // slot 14 0x4236c0
	std::string m_text;
	pbwin::RECT m_rcLabel{};
	Surface m_back, m_mask;
	bool m_right = true;                                                 // PORT (UIX4): it stands to the right of its mark
};

struct CitySpot { pbwin::POINT label, mark; bool leftAlign; };   // g_005ba8a0[36] (20 bytes each)
const CitySpot &CitySpotOf(int city);                            // city id 1..36 (the map's view g_005ba890 = the table - 16)

class CMapScreen : public CScreen {   // vtable 0x5865ec, screen 400
public:
	void OnEntered() override;                                           // slot 6 0x405340 (FirstVisitHelp)
	bool Enter(pbwin::HWND h, Surface *back) override;                  // slot 9 0x41ed00 (equivalent row)
	void WideEnter();                                                    // PORT (UIX4)
	bool Leave(int next) override;                                       // slot 10 0x421b10
	pbwin::LRESULT HandleMsg(pbwin::HWND h, pbwin::UINT msg, pbwin::WPARAM wp, pbwin::LPARAM lp, bool def) override;   // 0x422560 (partial)
	bool Paint(const pbwin::PAINTSTRUCT &ps) override;                   // slot 12 0x422130
	void Shown(ShownPictures &o) const override;
	void AdvanceWalk();                                                  // 0x422830
	void StartWalk(int from, int to);                                    // 0x4229a0 (equivalent row)
	void BuildPathLine(int x0, int y0, int x1, int y1);                  // 0x422c20
	void CityClicked(int objectId);                                      // 0x422f30 (command 0x190)
	Surface m_marker, m_markerMask;          // "402.bmp" / "402a.bmp"
	Surface m_pathDot, m_pathDotMask;        // "403b.bmp" / "403ua.bmp"
	Surface m_iconUp[7], m_iconDown[7], m_iconUpMask[7], m_iconDownMask[7];
	Surface m_current;                       // "<level + 0x1b7>s.bmp"
	Surface m_seaStrip[2];                   // "serpent1.png" / "serpent2.png"
	CompositeSprite m_sea[2];                // +0x1d0 / +0x238 the two sea creatures (PORT15: ported, HandleMsg 0x422560)
	pbwin::POINT m_seaPos{0, 0};             // +0x2a4 where the moving creature is (0, 0 = none moves)
	int m_seaCur = 0;                        // +0x2ac which creature
	int m_seaClock = 0;                      // +0x2b0
	Surface m_surf2b4;                       // "447.png"
	std::string m_line1, m_line2, m_line3, m_levelTitle;
	std::string m_levelName[7];              // LevelIcon::name (strings 0x1ae + i)
	Surface m_foot, m_footMask, m_surf2dc;   // "405.bmp" / "405a.bmp" / "406a.bmp"
	std::vector<pbwin::POINT> m_path;
	int m_pathPos = 0, m_walkFrom = 0, m_walkTo = 0;
	std::string m_pathDotName;               // "403b.bmp"
	bool m_bWalking = false;
	pbwin::HGDIOBJ m_redPen = nullptr, m_blackPen = nullptr;
	std::shared_ptr<wideframes::SoftEdge> m_nameEdge;   // PORT (UIX4): round the trickster's name
	pbwin::HFONT m_font398 = nullptr, m_font39c = nullptr, m_font3a0 = nullptr;
	double m_walkStart = 0, m_walkStart0 = 0;
	uint32_t m_seaNext = 0;
};

// ---------------------------------------------------------------- the city (TU 1, screen 500; vtable read from the exe: see PORT_M9)
// CStatemachine: a queue of events and the state; Push asks Filter (slot 1) whether the state may go to
// the event (1 yes, 0 no, -1 skip it and take the next queued one)
class CStatemachine {   // vtable 0x5860dc
public:
	virtual ~CStatemachine() = default;
	virtual int Filter(int from, int to) { (void)from; (void)to; return 1; }   // 0x40de00
	bool Push(int c);                                    // 0x40dc50
	bool Contains(int v) const;                          // 0x40dd70
	int Pop();                                           // 0x40de10
	std::deque<int> q;                                   // +0x04 (std::queue<int>'s deque)
	int m_state = -1;                                    // +0x34
	int m_default = -1;                                  // +0x38
};

class CCityScreen : public CScreen {   // vtable 0x586060
public:
	class CItemsMachine : public CStatemachine {   // vtable 0x586098
	public:
		explicit CItemsMachine(CCityScreen *o) : m_owner(o) {}
		int Filter(int from, int to) override { return m_owner->Step(from, to); }   // 0x40dfa0
		CCityScreen *m_owner;
	};
	CCityScreen();                                                       // 0x4031b0
	~CCityScreen() override;                                             // 0x4034f0
	void OnEntered() override;                                           // slot 6 0x405340 (FirstVisitHelp)
	bool Enter(pbwin::HWND h, Surface *back) override;                  // slot 9 0x403be0
	void WideEnter();                                                    // PORT (UIX4)
	bool Leave(int next) override;                                       // slot 10 0x404e10
	pbwin::LRESULT HandleMsg(pbwin::HWND h, pbwin::UINT msg, pbwin::WPARAM wp, pbwin::LPARAM lp, bool def) override;   // 0x404fc0
	bool Paint(const pbwin::PAINTSTRUCT &ps) override;                   // slot 12 0x4053e0
	void Shown(ShownPictures &o) const override;
	void Cmd599_ShowBonusPanel(int id);                                  // 0x4037a0
	void Cmd518_PlaySound(int id);                                       // 0x4037c0
	void Cmd519_StartCityPuzzle(int cmd);                                // 0x4037d0
	void EnableMenuButtons();                                            // 0x404cd0
	void StartPuzzle(int objectId);                                      // 0x406130
	void Tick();                                                         // 0x406e80
	void UpdateSolvedCounter();                                          // 0x407c00
	void UpdateFreePuzzleCounter();                                      // 0x407cb0
	void UpdateHintCounter();                                            // 0x407d60
	void AnimateCounterBlink();                                          // 0x407e10 (partial row)
	void StartRewardFlyout(int slot, bool fly);                          // 0x406a40 (partial row; PORT13): the Free Puzzle token
	void StartRewardFlyout_b(int slot, bool fly);                        // 0x406c60 (partial row; PORT13): the hint
	void LoadLevelSprites();                                             // 0x4083a0 (equivalent row)
	void Refresh();                                                      // 0x408870
	void ShowBonusPanel(int on);                                         // 0x409680
	void SetTitleWipe(bool on);                                          // 0x4097c0 (equivalent row)
	void ShowTitle(bool show);                                           // 0x409ad0
	void ShowSubtitle(bool on);                                          // 0x409ea0
	void UpdateFaceButtons();                                            // 0x40a020
	int Step(int from, int to);                                          // 0x40a140
	void UpdateProgress();                                               // 0x40b1f0
	void LoadAssets(int city);                                           // the loader thread 0x411420 (PORT: run inline)
	Surface m_cntSolved, m_cntHint, m_cntFree;                           // "570.bmp" / "571.bmp" / "572.bmp"
	bool m_bonusChanged = false;
	CompositeSprite m_puzzleSpr[10];
	CompositeSprite m_spr4d4, m_spr53c, m_sparkle, m_spr60c, m_spr674, m_spr6dc, m_spr744;
	Surface m_title;                                                     // "<level + 0x707>.bmp"
	std::string m_helpTopic;
	int m_faceState[5] = {};
	int m_curPuzzle = -1;
	bool m_pieceFound = false;
	int m_7d8 = 1;
	uint32_t m_tAnim = 0;
	int m_7e0 = 0;
	uint32_t m_tDelay = 0;
	int m_lastPuzzleId = 0;
	int m_lastResult = -1;
	bool m_facesOn = false;
	int m_wipeDir = 0;
	uint32_t m_wipeStart = 0;
	int m_parBonus = 0;
	int m_pieceSlot = 0;
	bool m_animating = false, m_805 = false, m_panelShown = false, m_msgShown = false, m_808 = false;
	Surface m_icons[10];
	Surface m_surf85c, m_surf864, m_surf86c, m_surf874, m_surf87c, m_surf884, m_surf88c, m_surf894;
	Surface m_corner[4];
	Surface m_surf8bc;
	float m_8c4 = 0;
	int m_8c8 = 0, m_8d0 = 0, m_8d8 = 0;
	uint32_t m_8cc = 0, m_8d4 = 0, m_8dc = 0;
	bool m_lowMemory = false;
	CItemsMachine m_items{this};
	int m_cachedLevel = -1, m_cachedCity = -1;                           // g_005a92f8 / g_005a92fc (the loader's caches)
};
extern TestLog<std::string> g_cityLog;   // PORT test hook: messages / steps of the city screen

void RegisterStoryCommands();
// ---------------------------------------------------------------- the drop-down menu, the Save / Load / Options dialogs (M9)
void ShowDropMenu();                         // 0x414290 (command 0x36)
struct MenuUnder { int left = 0, top = 0, w = 0, h = 0; std::vector<uint16_t> px; std::shared_ptr<TextNotes> notes; };   // (NOTES: TXT1, the texts there)
extern MenuUnder g_menuUnder;            // PORT: the screen under the open menu, for the wide view (it shows a box of its own); w 0: not open
extern int g_menuSelected;               // PORT: the selected item of the open menu (-1: none), for the wide view
extern TestLog<std::string> g_menuLog;   // PORT test hook
extern std::function<void(int)> g_menuHook;  // PORT test hook: the chosen command, after the menu closed
// PORT test hook (EVT1): when set, the popup is not shown; the function gets the items (id, text) and returns the command
extern std::function<int(const std::vector<std::pair<int, std::string>> &)> g_menuAnswer;
void ShowSaveDialog();                      // CSaveDlg(0x66) modal
int RunLoadDialog();                         // CLoadDlg(0x65) modal: 1 = a save was loaded into Autosave
void ShowOptionsDialog();                    // COptionsDlg(0x67) modal
void ShowCreditsDialog();                    // CCreditsDialog(0x4b1) modal 0x4279b0 (APP1, ui_about.cpp)
void ShowAboutDialog();                      // CAboutDialog(0x4b2) modal 0x427a30 (APP1, ui_about.cpp)
extern std::string g_aboutStandIn;           // PORT (UIX1): not empty: shown in that box in place of the disc's text (the tests' pictures show nobody's data)
struct AboutSize { int lines, width, first, last; };   // the disc's own text in that box: its widest line, its first and last base line
AboutSize MeasureAbout();
void ShowEulaDialog();                       // PORT: the disc's EULA.RTF in a box (PUN1, ui_eula.cpp; the original: WordPad, 0x427960)
// PORT (UIX1): "Port Info", the same button in the wide view (ui_eula.cpp). What only the program knows, and the way to open a web page
struct PortFacts { std::string version, hd; };   // HD: "on", "off", "" = none loaded
extern std::function<PortFacts()> g_portFacts;
extern std::function<void(const std::string &)> g_openAddress;
void ShowPortInfo();
bool PortInfoLink(pbwin::RECT &r);           // (tests) the place of its link in the box in front; false: not to be seen
extern int g_linkPlant;                      // (tests) planted errors: 1 opens while it is held, 2 opens without having been pressed
std::string FindEulaFile();                  // its game path, "" = not there
std::string AboutText();                     // the text of that box, one line per CR; without the original's product ID line
void RegisterSaveLoadCommands();             // 0x2bf, 0x2c0, 0x2c2, 0x2c3, 0x2cb, 0x2cc, 0x2cd
extern std::function<void(uint32_t key, const std::string &title, int right)> g_galleryRowHook;   // (tests) a row's title as it is drawn, and its right edge
std::unique_ptr<CScreen> NewGalleryScreen(); // CGalleryScreen (screen 600, ui_gallery.cpp)
void RegisterGalleryCommands();              // 0x25d, 0x28a
std::unique_ptr<CScreen> NewPracticeCityScreen();   // CPracticeCityScreen (screen 501, the tutorial)
bool PracticeCitySelect(int id);             // the 0x1f8 command on screen 501 (CmdPuzzleButton's else branch)                // AppInit's SetCommand of the story screens' commands (0x190 ...)

} // namespace pb
#endif
