// pb/ui.h -- milestone M5 "first screen": the screen framework of the original (TU 114 src_tu/tu114_screen.cpp and the
// object TUs 115-121, 125; docs/understanding/APP_AND_SCREENS.md = AS, UI_TOOLKIT.md, GAME_SCREENS.md = GS) on pbwin.
//
//  * ScreenFramework: the registries (objects g_005d4190, screens g_005d41b8, commands g_005d4100, dialog windows
//    g_005d41a0, the modal stack g_005d40a0, the history g_005d4160), the "screens" directory g_005d4118, the back
//    surface g_005d4140, Init 0x4f88d0, GotoScreen 0x4f8f80, InsertBelowTop 0x4f9180, GoBack 0x4f93e0, OpenDialog
//    0x4f9560, CloseDialog 0x4f9690, RunModal 0x4f9700, LoadScreenDefinitions 0x4fb7f0, Dispatch 0x50a1b0.
//  * CScreen (vtable 0x5860a4) and the six object kinds of screen.dat: CButton (1), CBitmap (2), CText (3), CHotSpot (4),
//    CListBox (5), CEditBox (6) on the base CScreenObject (vtable 0x586694).
//  * StatusBar (TU 116: 0x4fedc0 .. 0x4fef70), the silent sound facade (Music_LoadSound 0x43c500, Music_PlaySound
//    0x43c6b0, Music_FreeSound 0x43c5c0, Music_SetLocation 0x43be10: calls are recorded, nothing is played),
//    MakeFontFromStrings 0x415ef0, the string modules (LANGENU / STATENU through M1's tables).
// Every member names the address it mirrors; deviations are marked "PORT:". Original quirks are kept (AS 5.1), crashes and
// memory errors are fixed (owner decision): a missing command handler is not called (the original called address 0),
// unknown object ids in a screen's list are skipped, screen.dat records are read field by field (little-endian, never by
// copying structures: 64-bit clean).
#ifndef PB_UI_H
#define PB_UI_H
#include "pb/game_state.h"
#include "pb/help.h"
#include "pb/multi.h"
#include "pb/sprite.h"
#include "pb/strings.h"
#include "pb/surface.h"
#include "pb/test_log.h"
#include "pb/text_layout.h"
#include "pb/win.h"

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace pb {
namespace wideframes { struct SoftEdge; }

class CScreen;
class CScreenObject;
class CScrDialog;

// ---------------------------------------------------------------- strings and fonts
// LoadString of the language module (g_005d4138 = LANGENU, g_005ba530) and the status module (g_005d409c = STATENU).
// CStr::LoadString: the string, or "" when the id is absent.
std::string LangString(uint32_t id);
std::string StatusString(uint32_t id);
// LoadStringA + atoi as the original's font code reads its numbers (0 when the string is absent)
int LangInt(uint32_t id);
// MakeFontFromStrings 0x415ef0: CreateFontA(height, 0, 0, 0, weight, 0, 0, 0, charset, 0, 0, ANTIALIASED_QUALITY, pitch,
// face) with face = string `face`, weight / charset / pitch = atoi of the strings `weight`, `charset`, `pitch`
pbwin::HFONT MakeFontFromStrings(int face, int weight, int charset, int pitch, int height);

// ---------------------------------------------------------------- sound facade (PORT: silent; owner decision for M5)
// The game's sound map id -> one voice (AU 4). M5 keeps the interface and records the calls (tests read them); M10
// brings the mixer. Nothing is played.
struct SoundCall { std::string what; int id; std::string name; };
// 0x43c500 (FindFile + load under key id); `dir`: the opened mount table it is looked for in (null: the screens' folder g_005d4118)
bool Music_LoadSound(int id, const std::string &name, Directory *dir = nullptr);
bool Music_FreeSound(int id);                              // 0x43c5c0
bool Music_PlaySound(int id);                              // 0x43c6b0
bool Music_SetLocation(int id);                            // 0x43be10
// EVT1: the music engine's other property setters, each by its own address (0x43c070 StopStory, 0x43c090 InPuzzle(v),
// 0x43bf10 Trickster(idx)); recorded in SoundLog as {"location", record} as before, logged as music.prop with `value`
void Music_Prop(uint32_t addr, int value, int record);
TestLog<SoundCall> &SoundLog();                            // PORT: test hook

// ---------------------------------------------------------------- settings (PORT: a file instead of the registry)
// RegSettings (the HKCU "...\Pandora's Box\1.0" values Sound, Music, Timer (1-byte REG_BINARY, default 1) and
// PlayerName (string, 0x19 bytes)): owner decision, a text file "pandora.ini" in the per-platform user root
// ("user:" of pb::os). Lines "Name=value"; unknown lines are kept. Values are Windows-1252 bytes as the game holds them.
class Settings {
public:
	bool Load(const std::string &gamePath = "user:\\pandora.ini");
	bool Save(const std::string &gamePath = "user:\\pandora.ini") const;
	std::string Get(const std::string &name, const std::string &def = "") const;
	int GetInt(const std::string &name, int def) const;
	void Set(const std::string &name, const std::string &value);
	void SetInt(const std::string &name, int value);
	const std::vector<std::pair<std::string, std::string>> &All() const { return m_values; }
private:
	std::vector<std::pair<std::string, std::string>> m_values;   // file order
};
Settings &GameSettings();

// ---------------------------------------------------------------- screen.dat reader (CArchive over CMultiFile)
class RecordReader {
public:
	RecordReader(const uint8_t *data, size_t size) : m_p(data), m_n(size) {}
	bool Bytes(void *out, size_t n);       // CBaseFile::Read01: false (and nothing read) when fewer bytes remain
	bool U32(uint32_t &v);
	bool I32(int32_t &v);
	bool Seek(long delta);                 // v17(delta, FILE_CURRENT)
	size_t Pos() const { return m_pos; }
	size_t Size() const { return m_n; }
private:
	const uint8_t *m_p;
	size_t m_n, m_pos = 0;
};

// PORT (HDG1, docs/PORT_HDUI.md): one picture of the disc as a screen or a box puts it into the frame, told by whoever paints it. Only looked at, and only by
// the wide view: the game itself never asks
struct ShownPicture {
	const Surface *s = nullptr;
	pbwin::RECT src{};              // the part of S that is one picture (a state of a strip)
	int x = 0, y = 0;               // where its upper left corner lies
	pbwin::RECT clip{};             // only this part of the frame is drawn (the text of a help box is scrolled)
	bool button = false;            // its edges show what lies round it, too
	bool mask = false;              // laid over through an alpha map
	// UIX1 (pb/wide_frames.h): one of the pieces a larger picture of the wide view was made of: ZOOM times enlarged, upside down; AS: that picture, which lies
	// at AX, AY (what is seen is compared with it, not with S)
	double zoom = 1;
	bool flip = false;
	const Surface *as = nullptr;
	int ax = 0, ay = 0;
	int layer = 0;                  // LST2: 0: the screen's; 1 .. of the box so high above it
	bool ground = false;            // LST2: one of the tiles under a long text, which is scrolled: all of it can be made once for each place between two pixels
};
using ShownPictures = std::vector<ShownPicture>;
void AddShown(ShownPictures &o, const Surface &s, int x, int y);          // all of S; nothing when it has no pixels
void AddShown(ShownPictures &o, const Surface &s, const pbwin::RECT &src, int x, int y, bool button, bool mask);

// ---------------------------------------------------------------- the screen objects
class CScreenObject {   // vtable 0x586694, 0x30 bytes
public:
	CScreenObject() = default;                                           // 0x423b70
	CScreenObject(int id, pbwin::RECT rc, int f20);                      // 0x5070b0
	virtual ~CScreenObject() = default;                                  // 0x507110
	virtual int Type() const = 0;                                        // PORT: the screen.dat type (dynamic_cast stand-in)
	virtual void LoadResources() {}                                      // slot 1 (0x401cd0)
	virtual void FreeResources() {}                                      // slot 2
	virtual bool Load(RecordReader &r);                                  // slot 4 0x507240
	virtual bool Init(int screenId, const Surface &bmp);                 // slot 5 0x5071e0
	virtual bool Exit();                                                 // slot 6 0x507200
	virtual bool SetFocus() { return false; }                            // slot 7 0x423bb0
	virtual bool CanTabTo() { return false; }                            // slot 8 0x423bb0
	virtual bool KillFocus() { return true; }                            // slot 9 0x425990
	virtual bool HitTest(const pbwin::POINT &pt);                        // slot 10 0x423bc0
	virtual void MouseEnter(const pbwin::POINT &) {}                     // slot 11 0x423bf0
	virtual void MouseLeave(const pbwin::POINT &) {}                     // slot 12 0x423bf0
	virtual pbwin::LRESULT HandleMsg(pbwin::HWND h, pbwin::UINT msg, pbwin::WPARAM wp, pbwin::LPARAM lp, bool def);   // slot 13 0x423c00
	virtual bool Draw(const pbwin::PAINTSTRUCT &) { return true; }       // slot 14 0x423c30
	virtual void SetRect(const pbwin::RECT &r);                          // slot 15 0x507120
	pbwin::RECT *GetRect() { return &m_rc; }                             // slot 16 0x423c40
	virtual void Shown(ShownPictures &) const {}                         // PORT (HDG1)

	int Id() const { return m_nId; }
	int m_nId = 0;                  // +0x04
	int m_nScreenId = -1;           // +0x08
	pbwin::RECT m_rc;               // +0x0c
	bool m_bShown = false;          // +0x1c
	Directory *f20 = nullptr;       // +0x20 own resource directory (0 = the screens directory)
	Surface m24;                    // +0x24 the owning screen's back surface (shares the pixels)
	bool f2c = false;               // +0x2c resources loaded by the screen (LoadObjectResources)
};

// CText (vtable 0x58c33c, 0x6c bytes, type 3): one line in the language font
struct TextStyle {      // +0x30, 0x30 bytes of the record
	uint32_t textId = 0;            // +0x30 (f30) LANGENU id (0 = text set by code)
	int32_t fontHeight = 0;         // +0x34
	uint32_t align = 0;             // +0x38 0 left, 1 right, 2 centre
	uint32_t f3c = 0;
	uint32_t color = 0;             // +0x40 COLORREF
	char face[0x1c] = {};           // +0x44 (ignored: Init always takes LANGENU 0x1f, AS 5.1)
};
class CText : public CScreenObject {
public:
	CText() = default;
	CText(int id, pbwin::RECT rc, const TextStyle &st, const std::string &text, int f);   // 0x4fe660
	~CText() override;
	int Type() const override { return 3; }
	bool Load(RecordReader &r) override;                                 // 0x4fe7b0
	bool Init(int screenId, const Surface &bmp) override;               // 0x4fe8f0
	bool Exit() override;                                                // 0x4fe9c0
	void MouseEnter(const pbwin::POINT &) override;                      // 0x4fe8e0 status text
	bool Draw(const pbwin::PAINTSTRUCT &ps) override;                    // 0x4fea20
	bool SetText(const std::string &s);                                  // 0x4fe800
	bool SetFont(pbwin::HFONT f);                                        // 0x4fe870
	void Place(Surface *surf, int left, int top, bool inval);            // 0x4feb40 measure and place
	TextStyle style;
	pbwin::HFONT f60 = nullptr;
	std::string s64;                // caption
	std::string s68;                // status text
	std::shared_ptr<wideframes::SoftEdge> m_edge;   // PORT (UIX4): a soft dark edge round the letters (pb/wide_frames.h)
	int m_lineStep = 0;             // PORT (UIX4): a text of two lines, parted by \n: from the first to the second
};

// CHotSpot (vtable 0x58c2f4, 0x44 bytes, type 4)
class CHotSpot : public CScreenObject {
public:
	CHotSpot() = default;
	CHotSpot(int id, pbwin::RECT rc, int p7, int p8, int action) : CScreenObject(id, rc, 0), f30(p7), f34(p8), f3c((unsigned)action) {}   // 0x4ff150
	int Type() const override { return 4; }
	bool Load(RecordReader &r) override;                                 // 0x4ff280
	bool Init(int screenId, const Surface &bmp) override;               // 0x4ff2d0
	bool Exit() override;                                                // 0x4ff310
	void MouseEnter(const pbwin::POINT &) override;                      // 0x4ff300
	pbwin::LRESULT HandleMsg(pbwin::HWND h, pbwin::UINT msg, pbwin::WPARAM wp, pbwin::LPARAM lp, bool def) override;   // 0x4ff320
	void Fire();                                                         // 0x4ff3f0
	void SetCommand(unsigned c) { f3c = c; }                             // 0x4ff4a0
	int32_t f30 = 0, f34 = 0;       // the record's point (no reader use found, AS 6)
	std::string s38;                // status text
	unsigned f3c = 0;               // command id (code only)
	bool f40 = false;               // pressed
};

// CBitmap (vtable 0x58c384, 0x68 bytes, type 2)
class CBitmap : public CScreenObject {
public:
	CBitmap() = default;
	~CBitmap() override;
	int Type() const override { return 2; }
	void LoadResources() override;                                       // 0x503ad0
	void FreeResources() override;                                       // 0x503c50
	bool Load(RecordReader &r) override;                                 // 0x5037e0
	bool Init(int screenId, const Surface &bmp) override;               // 0x503c70
	bool Exit() override;                                                // 0x503d30
	void MouseEnter(const pbwin::POINT &) override;                      // 0x503e50
	pbwin::LRESULT HandleMsg(pbwin::HWND h, pbwin::UINT msg, pbwin::WPARAM wp, pbwin::LPARAM lp, bool def) override;   // 0x503e60
	bool Draw(const pbwin::PAINTSTRUCT &ps) override;                    // 0x503d90
	void Shown(ShownPictures &o) const override;
	void Fire();
	bool SetImage(const std::string &name, Directory *src);              // 0x503970 (M9)
	void SetCommand(unsigned c) { m_command = c; }                       // 0x503ff0
	void SetStatusTextId(unsigned id);                                   // 0x503830
	char m_name[0x20] = {};         // +0x30 the record's file name
	std::string m_nameStr;          // +0x50
	Surface m_image;
	std::string m_status;
	unsigned m_command = 0;
	bool m_pressed = false;
};

// CButton (vtable 0x58c3cc, 0x2e8 bytes, type 1)
struct ButtonDef {      // +0x120, 0xf0 bytes of the record
	uint32_t labelId = 0;           // +0x120 LANGENU id of the label drawn on the face
	uint32_t f124 = 0;
	uint8_t faces[5][0x1c] = {};    // +0x128 file names, or u32 0x80000000 | bitmap object id
	uint32_t group[15] = {};        // +0x1b4 radio group
	uint32_t cmd = 0, arg = 0;      // +0x1f0, +0x1f4
	uint32_t extra[6] = {};         // +0x1f8 (0 in all data)
};
class CButton : public CScreenObject {
public:
	CButton();                                                           // inline in LoadScreenDefinitions 0x4fb7f0
	~CButton() override;                                                 // 0x4ffd30
	int Type() const override { return 1; }
	void LoadResources() override;                                       // 0x502330
	void FreeResources() override;                                       // 0x502680
	bool Load(RecordReader &r) override;                                 // 0x502df0
	bool Init(int screenId, const Surface &bmp) override;               // 0x5026c0
	bool Exit() override;                                                // 0x502bd0
	bool SetFocus() override { m_bFocused = true; m_focusDefined = true; return true; }     // 0x4fdc60
	bool CanTabTo() override { return !f2dd; }                           // 0x4fdc80
	bool KillFocus() override { m_bFocused = false; m_focusDefined = true; return true; }  // 0x4fdc70
	bool HitTest(const pbwin::POINT &pt) override;                       // 0x503090 (equivalent row)
	void MouseEnter(const pbwin::POINT &) override;                      // 0x500e70
	void MouseLeave(const pbwin::POINT &) override;                      // 0x501060 (equivalent row)
	pbwin::LRESULT HandleMsg(pbwin::HWND h, pbwin::UINT msg, pbwin::WPARAM wp, pbwin::LPARAM lp, bool def) override;   // 0x500880
	bool Draw(const pbwin::PAINTSTRUCT &ps) override;                    // 0x501310 (equivalent row)
	void SetRect(const pbwin::RECT &r) override;                         // 0x4ff820
	void Shown(ShownPictures &o) const override;
	void Fire();                                                         // 0x500150
	void SetHover(bool h);                                               // 0x4ff660 (sets the checked state; the old name)
	// EVT2: the radio buttons' strips (PUZZLES ONLY / gallery type buttons): a checked change plays the in or out strip
	void SetupInAnim(const std::string &name, int frames, int w, double rate, bool key);    // 0x5011b0
	void StopInAnim();                                                   // 0x501240
	void SetupOutAnim(const std::string &name, int frames, int w, double rate, bool key);   // 0x501260
	void StopOutAnim();                                                  // 0x5012f0
	void Invalidate();                                                   // inline / 0x401cf0
	void CreateDisabled();                                               // 0x4ffe10
	void SetText(const std::string &s);                                  // 0x502e70
	void SetLabelFont(int h);                                            // 0x502cb0 SetLabelFont
	void SetStatusTextId(unsigned id);                                   // 0x4ff640
	void LoadFaces(const char names[5][0x1c]);                           // 0x501a50 (M9: the city's face and puzzle buttons)
	void SetImage(const char *name);                                     // 0x501ee0 (an alpha map as the only face mask)
	void Disable();                                                      // inline (0x42faf0 SetDisabled)
	void Enable();
	// the inline setters CMainScreen::Enter 0x41ac20 uses
	void SetColor(uint32_t c) { m_textColor = c; if (m_bShown) Invalidate(); }
	void SetFrame(bool f) { m_bHover2 = f; if (m_bShown) Invalidate(); }
	void SetOffset(pbwin::POINT p) { m_off = p; if (m_bShown) Invalidate(); }
	void Move(int dx, int dy) { m_pos.x += dx; m_pos.y += dy; if (m_bShown) Invalidate(); }   // inline (CButton.h)
	void MoveText(int dx, int dy) { txt.x += dx; txt.y += dy; if (m_bShown) Invalidate(); }   // inline (CButton.h): the label (+0x2a4)
	std::string GetCaption() const { return m_caption; }                // 0x418db0
	Surface *FaceOrMask(int i) { return i < 5 ? &m_face[i] : &m_mask[i - 5]; }   // the two arrays as the original's memory

	ButtonDef m_def;
	uint32_t m_mode = 0;            // +0x210 1 push, 2 toggle, 3 radio
	pbwin::HFONT m_font = nullptr;  // +0x30
	Surface m_face[5];              // +0x214
	Surface m_disc, m_discMask;     // PORT (UIX1): the disc's strip, where the faces are larger ones made of it
	ShownPictures m_pieces[5];      // PORT (UIX1): what a larger face of the wide view is made of (empty: the disc's own face)
	Surface m_mask[5];              // +0x23c
	Surface bmp;                    // +0x264 the disabled face (an alpha map)
	std::string m_label;            // +0x26c drawn on the face
	std::string m_status;           // +0x270
	std::string m_caption;          // +0x274 drawn under the face while hovered
	pbwin::RECT m_rcFace;           // +0x278
	pbwin::RECT m_rcHover;          // +0x288
	int m_nStripW = 0;              // +0x298 frame width of a one-picture strip of four faces
	bool m_bMaskOnly = false;       // +0x29c
	bool m_bSound = true;           // +0x29d
	bool m_bAnimating = false;      // +0x29e a strip runs (Draw 0x501310 plays it, one frame per paint, by the clock)
	CompositeSprite m_animIn;       // +0x34 the strip played when the button becomes checked
	CompositeSprite m_animOut;      // +0x9c the strip played when it is unchecked
	int m_nInFrames = 0;            // +0x104
	int m_nOutFrames = 0;           // +0x108
	int m_nAnimDir = 0;             // +0x10c 1 = in, -1 = out
	double m_inRate = 0, m_outRate = 0;
	uint32_t m_textColor = 0x64b0f8;// +0x2a0
	pbwin::POINT txt;               // +0x2a4 label position in the face
	pbwin::POINT m_pressOff;        // +0x2ac
	pbwin::POINT m_pos;             // +0x2b4
	pbwin::POINT m_off;             // +0x2bc
	bool m_bHover2 = false;         // +0x2c4 the caption goes to m_off (right aligned) instead of under the face
	bool m_bHover = false;          // +0x2d8
	bool m_bTracking = false;       // +0x2d9
	bool f2da = false;              // +0x2da checked
	bool m_bPressedLook = false;    // +0x2db
	bool m_bSelected = false;       // +0x2dc
	bool f2dd = false;              // +0x2dd disabled
	bool m_bShowCaption = true;     // +0x2de
	bool f2df = false;              // +0x2df
	bool m_bFocused = false;        // +0x2e0
	// EVT2, for the event log only: the exe's +0x2e0 is written only by SetFocus / KillFocus (0x4fdc60 / 0x4fdc70, called only by
	// CScreen::SetFocusObject 0x4f9ff0); neither constructor (0x4ffb40, the inline one of LoadScreenDefinitions 0x4fb7f0) nor Init
	// 0x5026c0 sets it, so before that it is uninitialised heap memory (the game never reads it). The log writes `?` until then.
	bool m_focusDefined = false;
};

// CListBox (vtable 0x58c414, 0xfc bytes, type 5)
class CListBox : public CScreenObject {
public:
	struct Item { int h = 0; void *data = nullptr; };
	using ItemMap = std::map<unsigned, Item>;
	// item callback: mode 0 draw at y, 1 measure, 2 free, 3 "partial rows allowed"
	using ItemProc = int (*)(CListBox *c, int mode, ItemMap::iterator item, int y, Surface *dib);
	CListBox();                                                          // 0x4fde00
	~CListBox() override;                                                // 0x504140
	int Type() const override { return 5; }
	void LoadResources() override;                                       // 0x504290
	void FreeResources() override;                                       // 0x504530
	bool Load(RecordReader &r) override;                                 // 0x509490
	bool Init(int screenId, const Surface &bmp) override;               // 0x504570
	bool Exit() override;                                                // 0x5045c0
	bool SetFocus() override { m_nHot = m_nSel; return true; }           // 0x4fdfe0
	bool CanTabTo() override { return !m_items.empty(); }                // 0x5045f0
	void MouseEnter(const pbwin::POINT &pt) override;                    // 0x5058b0
	void MouseLeave(const pbwin::POINT &pt) override;                    // 0x505a90
	pbwin::LRESULT HandleMsg(pbwin::HWND h, pbwin::UINT msg, pbwin::WPARAM wp, pbwin::LPARAM lp, bool def) override;   // 0x505dd0
	bool Draw(const pbwin::PAINTSTRUCT &ps) override;                    // 0x504ab0
	void Shown(ShownPictures &o) const override;
	void SetItemCallback(ItemProc cb, int itemHeight, uint32_t color);   // 0x5040b0
	void Clear();                                                        // 0x504600
	void SetItem(unsigned key, void *data, bool redraw);                 // 0x5046b0
	void RemoveItem(unsigned key);                                       // 0x5049b0
	void DrawScrollBar(pbwin::HDC dc, bool hot, bool pressed);           // 0x504e70 (equivalent row)
	int HitTestPart(const pbwin::POINT &pt);                             // 0x5052f0
	void ScrollToSelection();                                            // 0x5054d0
	void ScrollToHover();                                                // 0x5055b0
	void DragThumb(const pbwin::POINT &pt);                              // 0x506ae0
	int TopRow() const;                                                  // PORT (LST1): the first row that is shown, counted from 0
	int LastTopRow() const;                                              // the same when the last page is shown
	void ShowFromRow(int row);
	char m_frameName[0x1c] = {};    // +0x30
	pbwin::RECT m_rcInner;          // +0x4c
	ItemProc m_callback = nullptr;  // +0x5c
	ItemMap m_items;                // +0x60
	unsigned m_top = 0;             // +0x70
	unsigned m_last = 0;            // +0x74
	int m_nSel = -1;                // +0x78
	bool m_partial = false;         // +0x7c
	int m_nHot = -1;                // +0x84
	int m_pressed = -1;             // +0x88
	Surface m_frame;                // +0x8c
	Surface m_disc;                 // PORT (UIX1): the disc's frame, where M_FRAME is a longer one made of M_PIECES
	ShownPictures m_pieces, m_arrowPieces[4];   // (the arrows: up, up pressed, down, down pressed)
	Surface m_arrowDisc[4];
	int m_barW = 0x17, m_barH = 0x17;           // PORT (UIX1): the scroll bar's width, its arrows' height (the original's constants)
	int m_wideRow = 0, m_wideEm = 0;            // PORT (UIX1): wideframes::NameItem: a row's height, its letters
	Surface m_up[2], m_down[2];     // +0x94, +0xa4
	pbwin::HFONT m_font = nullptr;  // +0xb4
	uint32_t m_color = 0;           // +0xb8
	int m_rowHeight = 0;            // +0xbc
	pbwin::RECT m_rcThumb, m_rcBelow, m_rcAbove;   // +0xc0, +0xd0, +0xe0
	pbwin::POINT m_drag{0, 0};      // +0xf0 the button-down point inside the thumb
	bool m_hasBar = true;           // +0xf8
	bool m_sound = true;            // +0xf9
};
// TextItemCallback 0x505af0: a CStr* item drawn in the list's font and colour
int TextItemCallback(CListBox *c, int mode, CListBox::ItemMap::iterator item, int y, Surface *dib);

// CEditBox (vtable 0x58c2ac, 0x98 bytes, type 6): a real EDIT child window (pbwin's EDIT class)
class CEditBox : public CScreenObject {
public:
	CEditBox() = default;
	~CEditBox() override;
	int Type() const override { return 6; }
	bool Load(RecordReader &r) override;                                 // 0x509490
	bool Init(int screenId, const Surface &bmp) override;               // 0x5094e0
	bool Exit() override;                                                // 0x509850
	bool SetFocus() override;                                            // 0x4fe5d0
	bool CanTabTo() override { return true; }                            // 0x425990
	bool KillFocus() override;                                           // 0x4fe5f0
	void MouseEnter(const pbwin::POINT &) override;                      // 0x5098f0
	void MouseLeave(const pbwin::POINT &) override { m_hover = false; }  // 0x509920
	pbwin::LRESULT HandleMsg(pbwin::HWND h, pbwin::UINT msg, pbwin::WPARAM wp, pbwin::LPARAM lp, bool def) override;   // 0x509640
	static pbwin::LRESULT SubclassProc(pbwin::HWND h, pbwin::UINT msg, pbwin::WPARAM wp, pbwin::LPARAM lp);   // 0x509930 (equivalent row)
	void Limit(int n);              // EM_LIMITTEXT
	void SetText(const std::string &s);
	std::string GetText();
	void SetSel(int a, int b);      // EM_SETSEL
	void GetSel(int &a, int &b);    // EM_GETSEL
	char m_frameName[0x1c] = {};
	pbwin::RECT m_rcInner;
	pbwin::HWND m_hEdit = nullptr;  // +0x5c
	char m_text[0x34] = {};         // GetWindowTextA buffer the main screen uses (0x32 bytes)
	bool m_hover = false;
};

// ---------------------------------------------------------------- CScreen (vtable 0x5860a4, 0xa8 bytes)
class CScreen {
public:
	CScreen() = default;
	virtual ~CScreen() = default;
	virtual bool Load(RecordReader &r);                                  // slot 2 0x4fb590
	virtual bool AddObject(int id);                                      // slot 3 0x4f9d50
	virtual bool RemoveObject(int id);                                   // slot 4 0x4f9f50
	virtual bool RemoveAllObjectsBut(int id);                            // slot 5 0x4f9ab0
	virtual void OnEntered();                                            // slot 6 0x4fb350
	virtual void LoadObjectResources();                                  // slot 7 0x4fb020
	virtual void FreeObjectResources();                                  // slot 8 0x4fb080
	virtual bool Enter(pbwin::HWND h, Surface *back);                    // slot 9 0x4fb0f0
	virtual bool Leave(int next);                                        // slot 10 0x4fb380
	virtual pbwin::LRESULT HandleMsg(pbwin::HWND h, pbwin::UINT msg, pbwin::WPARAM wp, pbwin::LPARAM lp, bool def);   // slot 11 0x4fa190 (equivalent row)
	virtual bool Paint(const pbwin::PAINTSTRUCT &ps);                    // slot 12 0x4fb410
	virtual void Shown(ShownPictures &o) const;                          // PORT (HDG1): in the order of Paint, the lowest first
	bool SetFocusObject(int id);                                         // 0x4f9ff0
	bool ReinsertObject(int id);                                         // 0x4f9b80 (quirk kept: a no-op reorder)
	void Capture(int id);                                                // 0x4fae10
	pbwin::HWND Hwnd() const { return m_hWnd; }

	int m_nId = 0;                  // +0x04
	pbwin::HWND m_hWnd = nullptr;   // +0x08
	std::vector<unsigned> m_vec0c;  // +0x0c object ids, paint order (last = top-most)
	std::vector<unsigned> m_capture;// +0x1c the capture stack
	char m_background[0x20] = {};   // +0x4c
	char m_helpFile[0x1c] = {};     // +0x6c
	Surface m_surf88;               // +0x88 the background picture (16 bit)
	Surface m_surf90;               // +0x90 the back surface it draws into
	Surface m_disc;                 // PORT (UIX1): the disc's background, where m_surf88 is a larger one of the wide view, made of M_PIECES
	ShownPictures m_pieces;
	bool m_f98 = true;              // +0x98 first visit (quick help)
	bool m_f99 = false;             // +0x99 entered
	int m_f9c = 0;                  // +0x9c hover object id (0 = none)
	int m_nFocus = -1;              // +0xa0
	bool m_fa4 = false;             // +0xa4 focus accepted
	bool m_busy = false;            // +0xa5
	bool m_fa6 = false;             // +0xa6 hover active
	bool m_fa7 = false;             // +0xa7 resources loaded
};

// ---------------------------------------------------------------- dialogs (CScrDialog vtable 0x58c20c; subset, PORT)
// A dialog is a window whose content is a screen.dat screen. M5 provides what the main-menu path needs: Create
// (ScrDialogWindowClass popup owned by the main window), the content screen's Enter / Paint / HandleMsg in the dialog's
// own back surface, DoModal 0x4f4460 (own message loop until 0x8066), the result in fc.
class CScrDialog {
public:
	explicit CScrDialog(int screenId) : m_screenId(screenId) {}          // 0x4f3e50
	virtual ~CScrDialog() = default;                                     // 0x4f3ea0
	virtual pbwin::HWND Create(pbwin::RECT r);                           // slot 0 0x4f3eb0
	virtual bool OnCreate(pbwin::HWND h, pbwin::RECT r);                 // slot 1 0x4f4070
	virtual bool Destroy();                                              // slot 2 0x4f4200
	virtual pbwin::LRESULT WindowProc(pbwin::HWND h, pbwin::UINT msg, pbwin::WPARAM wp, pbwin::LPARAM lp, bool def);   // slot 4 0x4f4640
	virtual bool PaintDlg(const pbwin::PAINTSTRUCT &ps);                 // slot 5 0x4f4800
	virtual int DoModal();                                               // slot 6 0x4f4460
	virtual bool OnEscape() { return false; }                            // PORT (PUN1): true = the box takes Esc itself
	void Resize(pbwin::RECT r);                                          // 0x4f42f0
	void CenterOnMain();                                                 // 0x4f43b0
	virtual void Wider(CScreen &) {}                                     // PORT (UIX1): the wide view's own background, before the box takes its size from it
	virtual void Shown(ShownPictures &o) const;                          // PORT (HDG1): in the box's own pixels
	int m_screenId;                 // +0x04
	pbwin::HWND m_hWnd = nullptr;   // +0x08
	int fc = 0;                     // +0x0c result
	bool f10 = false;               // +0x10 created
	bool f11 = true;                // +0x11 update the main window when destroyed
	Surface m14;                    // +0x14 own back surface
};

// PORT (LST2, docs/PORT_TOUCH.md 12): a phone's Back key over a box: the button that changes nothing, as if it were pressed: Cancel, No, Stay, OK
// where there is no other, Continue of a solved puzzle. BackKey: false: there is no box (or the drop menu, which Esc closes)
class CButton;
CButton *BackButton(const CScrDialog &d);
extern int g_backPlant;                                          // tests: 1: it takes the box's first button
bool BackKey();
void PressBack(const CScrDialog &d);

// CMessageDialog (vtable 0x58c22c): a framework message box: the text (LANGENU id or a string) wrapped by TextLayout into a
// frame of four bitmaps (dia_top / dia_lft / dia_rt / dia_btm), the buttons of the type laid out on the bottom edge.
class CMessageDialog : public CScrDialog {
public:
	CMessageDialog(int screen, unsigned textId, int type);               // 0x4f4be0
	CMessageDialog(int screen, const std::string &text, int type, bool) : CScrDialog(screen), m_text(text), m_type(type) {}   // 0x4f4cc0
	~CMessageDialog() override = default;
	pbwin::HWND Create(pbwin::RECT r) override;                          // 0x4f6060
	bool Destroy() override;                                             // 0x4f63c0
	bool PaintDlg(const pbwin::PAINTSTRUCT &ps) override;                // 0x4f4e30 (equivalent row)
	void LayoutButtons();                                                // 0x4f50a0
	void Shown(ShownPictures &o) const override;
	std::string m_text;
	int m_type = 0;
	pbwin::HFONT m_font = nullptr;
	TextLayout m_layout;
	bool m_leftAlign = false;
	Surface m_left, m_right, m_top, m_bottom;
	unsigned m_rows = 1;
	// PORT (UIX1, docs/PORT_SIZES.md): the wide view's box: the same frame 1.5 times as large, put together to one picture
	static constexpr double kWideZoom = 1.5;
	static constexpr int kWideW = 723, kWideTop = 34, kWideSide = 18, kWideFoot = 94, kWideMost = 540, kWideEm = 22;   // (540: the heading of a puzzle on the beam above stays to be read)
	bool WideFrame(int inner);                                           // INNER: the height of the field between the upper rail and the wood with the buttons
	void WideButtons(const std::vector<unsigned> &ids, unsigned focus);
	Surface m_wide, m_tileDisc;
	ShownPictures m_widePieces;
	int m_firstLine = 0, m_lineStep = 0;
};

// ---------------------------------------------------------------- M7: the help dialog (TU 112 CMediaDialog, TU 123, TU 124)
// CScrMediaView (vtable 0x58c46c, 0x128 bytes): the screen object 0x4e2 that shows a help topic. The original laid the topic
// out with the MediaView engine into a hidden media window and rendered it into m_text; the port reads the owner's title
// with pb::help (D-help) and paints the same surface. Everything else (tile, scroll bar, arrows, hit test, scroll steps) is
// TU 124 (every row matched).
class CScrMediaView : public CScreenObject {
public:
	explicit CScrMediaView(int id);                                      // 0x5078d0
	~CScrMediaView() override;                                           // 0x507a60
	int Type() const override { return 7; }                              // PORT: no screen.dat kind (made by code)
	bool Init(int screenId, const Surface &bmp) override;               // slot 5 0x507b00
	bool Exit() override;                                                // slot 6 0x507da0
	void MouseEnter(const pbwin::POINT &p) override;                     // slot 11 0x5091d0
	void MouseLeave(const pbwin::POINT &p) override;                     // slot 12 0x509270
	pbwin::LRESULT HandleMsg(pbwin::HWND h, pbwin::UINT msg, pbwin::WPARAM wp, pbwin::LPARAM lp, bool def) override;   // 0x508370
	bool Draw(const pbwin::PAINTSTRUCT &ps) override;                    // slot 14 0x508930
	void Shown(ShownPictures &o) const override;
	int ScrolledBy() const;                                              // PORT (HDG1): pixels of the text above the view
	void SetRect(const pbwin::RECT &r) override;                         // slot 15 0x507e00
	void OpenFile(const std::string &name);                              // 0x507ee0
	void ShowTopic(const std::string &topic);                            // 0x507fe0
	void ShowText(std::vector<help::FontDesc> fonts, help::Topic topic); // PORT (PUN1): a text that is no help title; scrolls by its rows
	void ScrollText(int rows);                                           // PORT (PUN1): by pixel rows of the text (keys, wheel)
	void TileBackground();                                               // 0x5081d0
	void CloseFile();                                                    // 0x508230
	bool ScrollUp();                                                     // 0x508270
	bool ScrollDown();                                                   // 0x5082f0
	int HitTestScrollBar(const pbwin::POINT &p);                         // 0x508c40
	void RecalcScrollBar();                                              // 0x508d30
	void DrawScrollBar(pbwin::HDC dc, bool hot, bool pressed);           // 0x508e20
	void SetThumbPos(int x, int y);                                      // 0x5092d0
	int LastTopPixel() const;                                            // PORT (LST1): ScrolledBy at the end
	void ShowFromPixel(int y);                                           // to a single pixel; M_POS, in pixels of the thumb, is too coarse
	Surface m_text;                 // +0x30 the rendered topic
	bool m_hasTitle = false;        // +0x40 (the title handle)
	std::unique_ptr<help::Title> m_title;   // PORT: the reader in place of the MediaView title / view
	help::Topic m_topic;
	help::Layout m_layout;
	Surface m_up[2], m_down[2];     // +0x54, +0x64
	pbwin::RECT m_rcThumb{}, m_rcBelow{}, m_rcAbove{};   // +0x74, +0x84, +0x94
	pbwin::POINT m_drag{};          // +0xa4
	int m_thumbPos = 0;             // +0xac
	pbwin::RECT m_rcTopic{};        // +0xb0
	pbwin::RECT m_rcText{};         // +0xc0
	pbwin::RECT m_rcWindow{};       // +0xd0 the media window (height 2000)
	double m_zoom = 1.0;            // +0xe0
	int m_track = 0, m_textHeight = 0, m_thumbHeight = 0, m_thumbMax = 0;   // +0xe8 ..
	int m_pageUp = -100, m_pageDown = 100, m_lineUp = -10, m_lineDown = 10;
	bool m_hasBar = true;           // +0x108
	int m_pos = 0;                  // +0x10c
	float m_scale = 0;              // +0x110
	int m_nHot = -1, m_pressed = -1;   // +0x114, +0x118
	Surface m_tile;                 // +0x120 gldt458.bmp
	// PORT (UIX1): the wide view's larger text (pb::help::Title::SetZoom), the tile ZOOM times enlarged, the scroll bar of the lists
	void Larger(double textZoom, double tileZoom, int barW, int barH);   // before its first SetRect
	double m_textZoom = 1;
	Surface m_disc, m_arrowDisc[4];
	ShownPictures m_pieces, m_arrowPieces[4];
	int m_barW = 0x17, m_barH = 0x17;
	int m_textLeft = 0;             // the text this far to the right (half the scroll bar's room where there is no bar)
	int m_textTop = 0;
	void CentreText();               // when all of it is seen at once: in the middle of the field, not of what a bar leaves
private:
	void Render(bool found);                                             // the second half of 0x507fe0
	bool m_long = false;            // PORT (PUN1): ShowText
	int m_exact = 0, m_exactAt = -1;   // PORT (LST1): the pixel shown while M_POS is still M_EXACTAT
};

// CMediaDialog (vtable 0x58c24c): a CMessageDialog without text whose content screen holds a CScrMediaView sized to the
// topic (at most 23 frame rows) and the dialog type's buttons.
class CMediaDialog : public CMessageDialog {
public:
	CMediaDialog(int screenId, const std::string &file, const std::string &topic, int type);   // 0x4f63e0
	pbwin::HWND Create(pbwin::RECT r) override;                          // 0x4f6510 (partial row: checked on the retail pictures)
	bool Destroy() override;                                             // 0x4f67d0
	pbwin::LRESULT WindowProc(pbwin::HWND h, pbwin::UINT msg, pbwin::WPARAM wp, pbwin::LPARAM lp, bool def) override;   // PORT (UIX1): the keys and the wheel scroll
	bool ScrollKeys(pbwin::UINT msg, pbwin::WPARAM wp);                  // PORT (PUN1): true: it was one of them, the text has moved
	std::string m_file, m_topic;
	CScrMediaView *m_view = nullptr;
protected:
	virtual bool Scrolls() const;                                        // PORT: do they here
	CMediaDialog(int screenId, int type) : CMessageDialog(screenId, 0u, type) {}   // PORT (PUN1): with a text of its own (Fill)
	virtual void Fill();                                                 // the view gets its text
};

// CHelpTopic::Show 0x5075d0 (partial row): the quick help of a screen: "help\pandora.m20", topic = the screen's help file
// name without its extension, CMediaDialog(0x386, ..., 0x40000000) run modally (sound 0x18); one at a time (g_005d425c)
bool ShowHelpTopic(const std::string &helpFile);

// ---------------------------------------------------------------- M7: the level tables (TU 21) and screen 150 (TU 23)
// puzzle.dat (LoadPuzzleInfo 0x430280): levels g_005bae60, groups g_005bade0, puzzles g_005bae50; names cut at 63 bytes
struct LevelRec { uint32_t id = 0; std::string a, b; std::vector<int32_t> v; };
struct PuzzleRec { uint32_t id = 0; std::string a, b; int32_t c = 0, d = 0; uint8_t wildcard = 0, hint = 0, piece = 0, story = 0; };
struct LevelTables {
	std::map<uint32_t, LevelRec> levels, groups;
	std::map<uint32_t, PuzzleRec> puzzles;
	bool loaded = false;                                             // g_005bae70
	std::string loadedFrom;
	bool Load();                                                     // user:\puzzle.dat, else data:\puzzle.dat (owner decision 3)
	bool Parse(const std::vector<uint8_t> &d);
};
LevelTables &Levels();

struct ListRec { std::string name, path; uint32_t key = 0; };   // 12 bytes in the original (two CStr*, the key)

// CRandomScreen (vtable 0x5863f8, screen 150): the PUZZLES ONLY screen
class CRandomScreen : public CScreen {
public:
	bool Enter(pbwin::HWND h, Surface *back) override;                  // 0x43a260
	bool Leave(int next) override;                                       // 0x43a850
	pbwin::LRESULT HandleMsg(pbwin::HWND h, pbwin::UINT msg, pbwin::WPARAM wp, pbwin::LPARAM lp, bool def) override;   // 0x43b000
	void OnEntered() override;                                           // slot 6 = 0x405340 FirstVisitHelp (NOT CScreen's)
	void SelectType(int id);                                             // 0x43a980 (equivalent row)
	void WideEnter();                                                    // PORT (UIX4)
	void PlaySelected();                                                 // 0x43b040
	CListBox *m_pList = nullptr;     // +0xa8 (0xa5)
	CText *m_pTitle1 = nullptr;      // +0xac (0xa8)
	CText *m_pTitle2 = nullptr;      // +0xb0 (0xac)
	std::vector<ListRec> m_items;    // +0xb4
	int m_nGroup = 0;                // +0xc4
	TestLog<std::string> requests;       // PORT test hook: the puzzle screens asked for (M8)
};
// the screen's globals (TU 23)
struct RandomGlobals {
	Surface pictures, missing;       // g_005baec8 617.bmp, g_005baed8 615.bmp
	pbwin::HFONT font = nullptr;     // g_005baed0
	int lastSel = 0;                 // g_005baee0
	int lastType = 0x96;             // g_005a9d40
	int reqKey = 0, reqGroup = 0, reqId = 0, reqFlag = 0;   // g_005baea0, g_005baec0, g_005baeac, g_005bae98
	std::string reqPath;             // g_005baed4
};
RandomGlobals &RandomG();
int ListItemCallback(CListBox *c, int mode, CListBox::ItemMap::iterator item, int y, Surface *dib);   // 0x43b550
CListBox::ItemProc GalleryItemCallback();                            // PORT13: the gallery's item callback 0x417e40 (the event log's list content)
void CmdSelectType(int id);                                          // 0x414ef0 (command 0x96)
void CmdPlaySelected(int id);                                        // 0x414f40 (command 0xa9)

// ---------------------------------------------------------------- the framework
using ScrCommand = void (*)(int id);
using ScreenFactory = std::unique_ptr<CScreen> (*)(int id);

struct ScreenFramework {
	std::map<unsigned, std::unique_ptr<CScreenObject>> objects;   // g_005d4190
	std::map<int, std::unique_ptr<CScreen>> screens;             // g_005d41b8
	std::map<unsigned, ScrCommand> commands;                     // g_005d4100
	std::map<pbwin::HWND, CScrDialog *> dialogs;                 // g_005d41a0
	std::vector<CScrDialog *> modal;                             // g_005d40a0
	std::vector<int> history;                                    // g_005d4160
	MultiDirectory *root = nullptr;                              // g_005d41cc
	std::vector<std::unique_ptr<MultiDirectory>> screensChain;   // g_005d4118 ("screens")
	Directory *ScreensDir() { return screensChain.empty() ? nullptr : screensChain.back().get(); }
	Surface back;                                                // g_005d4140 (shares the pixels of the app's back surface)
	pbwin::HWND mainWnd = nullptr;                               // g_005d40fc
	int current = -1;                                            // g_005b279c
	bool opening = false;                                        // PORT (UIX4): a screen or box gives its first object the focus just now
	ScreenFactory factory = nullptr;                             // g_005d413c
	pbwin::LPARAM lastMove = -1;                                 // g_005d41d0 (PORT: starts at a value no move has)
	pbwin::HCURSOR arrow = nullptr, wait = nullptr, ibeam = nullptr;   // g_005d41b0, g_005d41c8, g_005d42a0
	const StringTables *strings = nullptr;                       // g_005d4138 / g_005d409c
	// status bar (TU 116)
	std::string statusShown, statusPending;                      // g_005d4208, g_005d4200
	pbwin::RECT statusRect;                                      // g_005d41f0
	pbwin::HFONT statusFont = nullptr;                           // g_005d4204
	uint32_t statusDue = 0;                                      // g_005d420c
	// shared fonts of the toolkit
	pbwin::HFONT labelFont14 = nullptr, labelFont16 = nullptr;   // g_005d422c, g_005d4234
	int labelRef14 = 0, labelRef16 = 0;                          // g_005d4230, g_005d4238
	pbwin::HFONT editFont = nullptr;                             // g_005d42ac
	int editRef = 0;                                             // g_005d42b0
	pbwin::WNDPROC editProc = nullptr;                           // g_005d4270
	bool editPaint = false, editChanged = false, editDbcs = false;   // g_005d42a4, g_005d42a5, g_005d42b8
	int editKind = 0;                                            // g_005d42a8
	CScrDialog *quitDialog = nullptr;                            // g_005d4218
	std::function<void(CScrDialog *)> modalIdle;                 // PORT test hook: called when DoModal's queue is empty
	TestLog<std::string> log;                                    // PORT: the game's log stream (g_005d4ce8)

	CScreenObject *Obj(unsigned id);       // g_005d4190[id] (PORT: nullptr when absent; the original inserted a null)
	CScreen *Scr(int id);                  // g_005d41b8[id]
	CScreen *Current() { return Scr(current); }
};
ScreenFramework &FW();

bool ScreenFrameworkInit(pbwin::HWND mainWnd, MultiDirectory *root, const Surface &back, const StringTables *strings,
	ScreenFactory factory);                                          // 0x4f88d0
void ScreenFrameworkShutdown();                                      // 0x4f8df0
// PORT16 (docs/PORT_M16.md job 0): App::Shutdown 0x443460 run INSIDE a modal box's loop (WM_CLOSE dispatched by DoModal 0x4f4460)
// deletes screens, objects and the puzzle whose frames are still on the stack below the box; the original's code after the box
// then writes into the freed blocks (CPuzzleScreen::Finish 0x436fa0: m_finished after ShowSolvedDialog 0x435220). The port keeps
// those blocks (not their state: they are left as the original leaves them) until the outer loop has ended.
// PORT17 (docs/PORT_M17.md job 0 a), measured under the guard allocator (pb_evt_guard, port/build.py --m16) on six quit-inside-a-box
// scripts (ref_rotascope, boxquit_fp / _ov / _restart / _free / _hintbox), each kept kind removed one at a time: only the SCREENS are
// needed (without them ref_rotascope, boxquit_fp, boxquit_ov and boxquit_hintbox fault; boxquit_restart and boxquit_free need nothing).
// Keeping the OBJECTS, the PUZZLE and the GAMESTATE is a PRECAUTION NO TEST REACHES (all six end clean without each). The GameState's
// keep cannot help a reader through Game() at all (App::Shutdown nulls the pointer, as the exe's g_005ba56c): see CCityScreen::Tick.
void KeepShutdownLeftovers(bool on);                                 // set by App::Shutdown when a modal loop is on the stack
bool KeepingShutdownLeftovers();
void DeferShutdownDelete(std::shared_ptr<void> p);                   // kept until ReleaseShutdownLeftovers
void ReleaseShutdownLeftovers();                                     // the host after its loop; ScreenFrameworkInit
bool LoadScreenDefinitions(const std::string &name);                 // 0x4fb7f0
// the record loop of LoadScreenDefinitions on a screen.dat image (tests: the French and demo files); consumed = bytes read
bool ParseScreenDat(const uint8_t *bytes, size_t size, std::map<int, std::unique_ptr<CScreen>> &screens,
	std::map<unsigned, std::unique_ptr<CScreenObject>> &objects, ScreenFactory factory, size_t *consumed);
// PORT25 (docs/PORT_M25.md job 0 a): App::PauseStopwatches 0x444610 / ResumeStopwatches 0x444630 (src_tu/tu031_mainwnd.cpp): the puzzle
// time g_005ba548 and the frame time g_005ba590 paused / resumed; called by every modal loop (CScrDialog::DoModal 0x4f4460, CSaveDlg's
// own DoModal 0x43e580). Defined with the stopwatches in puzzle_host.cpp.
void PauseStopwatches();                                             // 0x444610
void ResumeStopwatches();                                            // 0x444630
void GotoScreen(int id, bool push, int npop);                        // 0x4f8f80
void InsertBelowTop(int id);                                         // 0x4f9180
void GoBack(unsigned n);                                             // 0x4f93e0
void OpenDialog(CScrDialog *d);                                      // 0x4f9560
void CloseDialog(CScrDialog *d);                                     // 0x4f9690
// PORT (EVT2): the window of a dialog whose modal loop was ended by WM_QUIT. The exe calls no CloseDialog there (e.g.
// ShowSolvedDialog 0x435220, ConfirmQuit 0x4ff560: `delete` after RunModal; the window goes with the main window), so this
// destroys the port's window without the CloseDialog event.
void DropDialogWindow(CScrDialog *d);
void RunModal(CScrDialog *d);                                        // 0x4f9700 (nullptr = pop)
pbwin::LRESULT Dispatch(pbwin::HWND h, pbwin::UINT msg, pbwin::WPARAM wp, pbwin::LPARAM lp, bool def);   // 0x50a1b0
void RunCommand(unsigned cmd, int objectId);                         // command map lookup (PORT: a missing handler is skipped)
// status bar
bool StatusBarInit();                                                // 0x4fedc0
void StatusBarShutdown();                                            // 0x4fee10
void StatusBarTick(uint32_t now);                                    // 0x4fee20
bool StatusBarSetText(const std::string &s);                         // 0x4fee60
bool StatusBarSetTextId(unsigned id);                                // 0x4fef00
bool StatusBarDraw();                                                // 0x4fef70
bool ConfirmQuit();                                                  // 0x4ff560 (the quit question, string 1000)
// MessageBox::ShowId 0x4f6d80: CMessageDialog(1200, LANGENU id, type) run modally (sound 0x16); the button's result
// (IDOK 1, IDYES 6, IDNO 7); `def` != -1 with a dialog already open returns `def`. PORT: a test hook can answer.
int ShowMessageId(unsigned id, int type, int def);
extern std::function<int(unsigned id, int type)> g_messageHook;     // PORT test hook (set: no dialog is shown)
// M8: MessageBox::ShowText 0x4f6e00 (the same box with a text; the hook sees id 0)
int ShowMessageText(const std::string &text, int type, int def);
int ShowMessageMedia(const std::string &file, const std::string &topic, int type, int def);   // PORT13: MessageBox::ShowMedia 0x4f6ec0

// ---------------------------------------------------------------- CMainScreen (vtable 0x586520, screen 100)
class CMainScreen : public CScreen {
public:
	CMainScreen();                                                       // 0x41a8f0
	~CMainScreen() override;                                             // 0x41ab10
	bool Enter(pbwin::HWND h, Surface *back) override;                   // 0x41ac20
	bool Leave(int next) override;                                       // 0x41b650
	pbwin::LRESULT HandleMsg(pbwin::HWND h, pbwin::UINT msg, pbwin::WPARAM wp, pbwin::LPARAM lp, bool def) override;   // 0x41c700 (equivalent row)
	void OnEntered() override {}                                         // NoOp (GS 3.1)
	void RefreshSlots();                                                 // 0x41b710 (partial, class-size tier)
	void AutoCompleteName(bool exact);                                   // 0x41cd70
	void Play();                                                         // 0x41bc90 (the screens it opens: M7 / M8)
	bool OpenSelectedPlayer();                                           // 0x41c520
	void DeletePlayer();                                                 // the 0x806a case of HandleMsg 0x41c700
	void Cmd103_Gallery();                                               // 0x41c3b0
	// PORT (UIX1, docs/PORT_SIZES.md): the wide view's larger places: the box to its lower end, name and list in rows of 44, PLAY large; the five wood
	// buttons are the housing's (pb/housing.h), the game's own ones stand small under its covers and do the work
	void WideEnter();
	void WideFonts();                                                    // one letter size for the name and the list: what the longest of them allows
	pbwin::HFONT m_nameFont = nullptr;
	void Cmd106_Load();                                                  // 0x41c3e0
	void Cmd102_Tutorial();                                              // 0x41c4d0
	void Cmd104_PuzzlesOnly();                                           // 0x41c500
	CListBox *m_pList = nullptr;
	CEditBox *m_pEdit = nullptr;
	CText *m_pCaption = nullptr;
	std::vector<std::unique_ptr<std::string>> m_names;   // the player names (r<name>.ply)
	std::string m_noSave, m_hasSave;                     // LANGENU 0x6e / 0x6d
	bool m_bFirst = true;
	bool m_bNameOk = false;
	TestLog<std::string> requests;                       // PORT test hook: what the commands asked for (M6 / M7)
	static std::string s_name;                           // s_005ba698 the player name
};

// ---------------------------------------------------------------- the application shell (subset of TU 10 / 29 / 31)
// AppInit 0x441df0 (the screen part), CreateScreen 0x413890, MainWndProc 0x444650 (the messages the screens need),
// IdleTick 0x441910 (the status-line tick), the command registrations of AppInit.
class App {
public:
	bool Init(const StringTables *strings, MultiDirectory *root);       // window, back surface, framework, screen.dat, screen 100
	void Shutdown();                                                     // 0x443460 (the screen part)
	// one pass of WinMain's loop (false: WM_QUIT); *idle (when given) = the queue was empty and IdleTick ran (APP1: the program
	// then waits a moment, the original's Sleep(2))
	bool PumpOnce(bool *idle = nullptr);
	void RunUntilIdle(int maxMessages = 10000);                          // PORT test helper: dispatch until the queue is empty
	static pbwin::LRESULT MainWndProc(pbwin::HWND h, pbwin::UINT msg, pbwin::WPARAM wp, pbwin::LPARAM lp);   // 0x444650 (subset)
	pbwin::HWND mainWnd = nullptr;   // g_005ba5c0
	Surface back;                    // g_005ba668 (800 x 600 x 16)
	pbwin::HBRUSH editBrush = nullptr;   // g_005ba588
	bool quitPosted = false;
	std::unique_ptr<GameState> game;     // g_005ba56c (M6)
	MultiDirectory *root = nullptr;      // g_005ba564 (the mount table; key 1 = the player's Autosave directory)
	// PORT (owner's touch decision "terminate saving left to M6"): when the platform sends the app to the background
	// (Android, a closed browser tab) the open player is committed as at the original's commit points
	bool OnBackground();
	// APP1: the session or the process is ending and nobody can be asked: what a confirmed quit writes (the running puzzle's record, the
	// player, the best times, the settings), without a question and without closing anything
	void SaveForTermination();
	void RecordRunningPuzzle(double notCounted = 0);   // the quit question's Yes: a running city / workshop puzzle's attempt time and state record (M9)
	bool active = true;                  // g_005ba4d8 (WM_ACTIVATEAPP)
	void DropGame();                     // commit, unmount key 1, delete (CMainScreen::Enter's first block)
};
App &TheApp();
std::unique_ptr<CScreen> CreateScreen(int id);                       // 0x413890 (PORT: 100 and the base class)

} // namespace pb
#endif
