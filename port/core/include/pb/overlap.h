// pb/overlap.h -- milestone M12: the Overlap puzzle (type 3 "OVER", the exe's "Overlapse"; frame screen 5000).
// Sources: src_tu/tu100_overlapse.cpp (TU 100, COverlapseObject, vtable 0x58b5c0), tu101_gamestate.cpp (TU 101, CGameState:
// the PUZZLE.FSH stream, placing, the filled cells, the held piece), tu102_overlapsepanels.cpp (TU 102, the panels CFishPanel,
// CGridPanel, CStackPanel, CStackButton, CCycleButton), tu103_piece.cpp (TU 103, CPiece and the shape table), and the panel
// tree the type is built on (the exe's 0x5738f0 - 0x574590: CPanel vtable 0x593040, CMainPanel 0x593080, CGameButton 0x5930b0;
// the containers CBitField 0x574610 - 0x574720 and CIDeque 0x574810 - 0x574a40), read from the exe's instructions (the
// src/ stand-ins of that band are not consolidated; docs/PORT_M12.md lists what was read).
// The exe keeps the play state and the panels in globals (g_005d1ba0 the state, g_005d1b68 .. g_005d1b78 the panels and the
// object, g_005b1288 .. g_005b129c the cursor points, g_005d1bc8 the keyboard's stack); the port keeps them in one block,
// Globals(), with the exe's names in the comments.
// The hidden game of TU 100's head (0x4de180 - 0x4df1c4, "FreebieTetris") is not ported: no code of the exe creates it
// (docs/PORT_M12.md, "what stays out").
#ifndef PB_OVERLAP_H
#define PB_OVERLAP_H
#include "pb/puzzle.h"

#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <memory>
#include <string>
#include <vector>

namespace pb {
namespace over {

// ---------------------------------------------------------------- a bounded little-endian stream (CMemStream's reads / writes)
struct Reader {
	const uint8_t *p = nullptr;
	size_t n = 0, at = 0;
	bool short_ = false;                      // a read ran past the end (PORT: the exe read on unbounded)
	void Read(void *dst, size_t k);           // r1: k bytes (zeros past the end)
	int32_t I4() { uint8_t b[4]; Read(b, 4); return (int32_t)((uint32_t)b[0] | (uint32_t)b[1] << 8 | (uint32_t)b[2] << 16 | (uint32_t)b[3] << 24); }
};
struct Writer {
	std::vector<uint8_t> b;
	void Put(const void *src, size_t k) { const uint8_t *s = (const uint8_t *)src; b.insert(b.end(), s, s + k); }
	void I4(int32_t v) { uint8_t t[4] = {(uint8_t)v, (uint8_t)(v >> 8), (uint8_t)(v >> 16), (uint8_t)(v >> 24)}; Put(t, 4); }
};

// ---------------------------------------------------------------- CBitField (vtable 0x58b644): one bit per cell
struct BitField {
	std::vector<uint8_t> bits;               // +4 (empty = the exe's null pointer)
	int32_t n = 0;                            // +8 bit count
	explicit BitField(int count = 0) { Allocate(count); }
	bool Allocate(int count);                 // 0x574660
	bool Load(Reader &s);                     // 0x5746d0
	void Save(Writer &s) const;               // 0x574720
	int StreamSize() const { return ((n + 7) >> 3) + 4; }   // 0x4e18a0
	void Set(int i, bool v);                  // inline (TryPlacePiece / SetCell 0x4e21f0)
	int Byte(int i) const { return i >= 0 && (size_t)i < bits.size() ? (int8_t)bits[(size_t)i] : 0; }   // PORT: bounded read
};

// ---------------------------------------------------------------- CIDeque (vtable 0x58b65c): the ring of piece ids of a stack
struct IDeque {
	std::vector<int32_t> buf;                 // +4
	int32_t size = 0;                         // +8 (= capacity + 1)
	int32_t cur = 0;                          // +0xc the top slot
	int32_t cnt = 0;                          // +0x10 the slot below the bottom
	explicit IDeque(int n = 0x30) { Init(n); }
	bool Init(int n);                         // 0x574810
	bool Load(Reader &s);                     // 0x574870
	void Save(Writer &s) const;               // 0x5748d0
	int StreamSize() const { return size * 4 + 0xc; }   // 0x574940
	bool Assign(const IDeque &o);             // 0x574a40
	void Push(int v);                         // 0x574950
	int Pop();                                // 0x574980
	void PushBack(int v);                     // 0x5749a0 (the bottom)
	int PopFront();                           // 0x5749d0
	int PeekFront() const;                    // 0x5749f0
	bool Contains(int x) const;               // 0x574a10
	int Count() const { int k = cur - cnt; if (k < 0) k += size; return k; }   // inline
	int Top() const { return At(cur); }       // inline
	int At(int i) const { return i >= 0 && (size_t)i < buf.size() ? buf[(size_t)i] : 0; }   // PORT: bounded
	void Put(int i, int v) { if (i >= 0 && (size_t)i < buf.size()) buf[(size_t)i] = v; }
};

struct CellSize { int32_t w = 0, h = 0; };
struct ShapeRow { int32_t dx[2], dy[2]; };    // cell 1 = cell 0 + (dx[0], dy[0]), cell 2 = cell 1 + (dx[1], dy[1])
extern const ShapeRow kShapes[8];             // g_005d1bd8 [shape * 4 + orientation] (filled by the static initialiser)
extern const int32_t kOrigins[8][2];          // g_005b1388 (.data): the home cell's place in the shape's box

// ---------------------------------------------------------------- CPiece (vtable 0x58b78c, 0x24 bytes)
struct Piece {
	int32_t x = 0, y = 0;                     // +4 the home cell (cell 0)
	int32_t shape = 0, orient = 0;            // +0xc 0 straight, 1 L; +0x10 the orientation of the solution
	int32_t rot = 0;                          // +0x14 the rotation shown (0..3)
	int32_t hole = -1;                        // +0x18 the cell drawn transparent (-1 none)
	int32_t stack = 0, id = 0;                // +0x1c, +0x20
	bool Load(Reader &s);                     // 0x4e4960
	void Save(Writer &s) const;               // 0x4e49e0
	static constexpr int kBytes = 0x20;       // 0x4e4aa0
	const ShapeRow &Row() const;              // 0x4e4ab0 GetShapeRow
	const ShapeRow &CurrentRowAndExtent(CellSize *extent, CellSize *shift) const;   // 0x4e4ad0
	pbwin::POINT CurrentOrigin() const;       // 0x4e4b60
	CellSize Cell(int n) const;               // 0x4e4ba0
	void ReturnToStack(int idx, bool back);   // 0x4e4be0
	void BringToTop();                        // 0x4e4c40
	void Rotate(int d);                       // 0x4e4d40
};

// ---------------------------------------------------------------- CGameState (vtable 0x58b63c, 0x274 bytes)
struct GameState {
	GameState();                              // 0x4e14e0
	~GameState();                             // 0x4e15f0
	GameState(const GameState &) = delete;
	GameState &operator=(const GameState &) = delete;
	int32_t cols = 0, rows = 0, cell = 0;     // +4
	int32_t nPieces = 0, nStacks = 0;         // +0x10
	int32_t f18 = 0;
	int32_t selected = -1;                    // +0x1c the held piece
	int32_t f20 = 0, f24 = 0;
	char picture[0x104] = {};                 // +0x28
	char background[0x104] = {};              // +0x12c
	std::vector<Piece> pieces;                // +0x230 (empty = null)
	std::vector<IDeque> stacks;               // +0x234
	std::unique_ptr<BitField> filled;         // +0x238
	int32_t placed = 0, autoCount = 0;        // +0x23c (hints), +0x240 (pieces covered and dropped)
	Surface pictureSurf;                      // +0x244
	Surface cursor;                           // +0x24c the held piece (225 x 225 x 16)
	int32_t f254 = 0, marginX = 0, marginY = 0;
	CellSize held;                            // +0x260
	std::vector<uint8_t> blob;                // +0x268 / +0x26c the picture's bytes
	bool hasBlob = false;                     // (the exe's pointer is non-zero)
	int32_t blobFormat = 0;                   // +0x270

	bool Init(bool reset);                    // 0x4e1690
	void Free();                              // 0x4e1950
	bool Assign(const GameState &o);          // 0x4e19e0 (Restart / the undo snapshot)
	bool Load(Reader &s);                     // 0x4e1c30
	bool Save(Writer &s) const;               // 0x4e1e60
	int StreamSize() const;                   // 0x4e2020
	bool TryPlacePiece(int x, int y, bool hint);   // 0x4e20a0
	void SetCell(CellSize p, bool v);         // 0x4e21f0
	bool IsCellFilled(CellSize p) const;      // 0x4e2250
	void SelectPiece(int idx);                // 0x4e22a0
	Piece *HeldPiece();                       // 0x4e2320
	Piece *GetPiece(int i);                   // 0x4e2340 (PORT: nullptr out of range)
	IDeque *GetStack(int i);                  // 0x4e2360 (PORT: nullptr out of range)
	CellSize RenderPiece(Surface *dst, int idx);   // 0x4e2380
	bool RefreshHoles();                      // 0x4e2630
	bool AutoRemoveFromStack(int idx);        // 0x4e26b0
	bool AutoPlaceNext();                     // 0x4e2750
	void PlaySoundId(int id);                 // 0x4ef110 (the framework sound 0x43c6b0)
	// PORT: the name fields read bounded (the exe read them as C strings; a field without its 0 read on)
	std::string BackgroundName() const { return std::string(background, strnlen(background, sizeof background)); }
};

// ---------------------------------------------------------------- the panel tree (0x5738f0 - 0x574590)
class MainPanel;
class Panel {                                 // CPanel, vtable 0x593040, 0x38 bytes
public:
	Panel(Panel *parent, const pbwin::RECT *r);   // 0x5738f0 (flags 0x81)
	virtual ~Panel();                         // 0x573980 (the children deleted, first to last)
	virtual void Draw(Surface *dc, const pbwin::RECT *clip);          // 1: 0x573ac0 the visible children
	virtual void InvalidateTwo(const pbwin::RECT *a, const pbwin::RECT *b);   // 2: 0x573c00
	virtual void Invalidate(const pbwin::RECT *r);                     // 3: 0x573b60 (0 = the whole panel)
	virtual int HandleMsg(pbwin::MSG *m, char *f);                     // 4: 0x573c60
	virtual int MouseMsg(pbwin::MSG *m, pbwin::POINT pt, char *f);     // 5: 0x573c80 (pt in the parent's coordinates)
	virtual void SetFlag8(bool on);           // 6: 0x573e10 (+ Invalidate(0))
	virtual void SetFlag4(Panel *p);          // 7: 0x573e40 gets the focus
	virtual bool ClearFlag4(Panel *p);        // 8: 0x573e60 loses the focus
	virtual void SetFlag2(Panel *p);          // 9: 0x573e80 gets the capture
	virtual bool LoseCapture(Panel *p);       // 10: 0x573e90 loses the capture
	Panel *GetParent() const { return m_parent; }   // 0x573ea0
	void AddChild(Panel *c);                  // 0x573eb0 (at the tail)
	void ToScreenRect(pbwin::RECT *r) const;  // 0x573ee0 (this panel's origin and its ancestors')
	void ToScreenPoint(pbwin::POINT *p) const;    // 0x573f10
	void ToLocalRect(pbwin::RECT *r) const;   // 0x573f40
	void ToLocalPoint(pbwin::POINT *p) const; // 0x573f90
	MainPanel *GetRoot();                     // 0x573fd0
	Panel *Child(int n) const { return n >= 0 && (size_t)n < m_kids.size() ? m_kids[(size_t)n].get() : nullptr; }
	uint32_t m_fl = 0x81;                     // +8: 0x80 visible, 1 enabled, 2 capture, 4 focus, 8 hover, 0x10 lets messages pass
	pbwin::RECT m_rc{0, 0, 0, 0};             // +0xc in the parent's coordinates
	std::vector<std::unique_ptr<Panel>> m_kids;   // +0x1c the child list (TList<CPanel>)
	Panel *m_parent = nullptr;                // +0x30
	uint8_t m_down = 0;                       // +0x34
	std::string m_name;                       // (test hook: the panel's name in the traces)
};

class MainPanel : public Panel {              // CMainPanel, vtable 0x593080
public:
	MainPanel(pbwin::HWND wnd, Surface *work, const pbwin::RECT *r);   // 0x573fe0 (g_005d60f4 / g_005d60f0)
	void Draw(Surface *dc, const pbwin::RECT *clip) override;          // 0x5740d0 the background, then the children
	int HandleMsg(pbwin::MSG *m, char *f) override;                     // 0x574130
	int MouseMsg(pbwin::MSG *m, pbwin::POINT pt, char *f) override;     // 0x5741f0
	void SetFlag8(bool on) override;          // 0x574270 (no Invalidate)
	bool SetFocusPanel(Panel *p);             // 0x574290 (names/ SetHover)
	Panel *Capture() const { return m_capture; }   // 0x5742d0
	bool SetCapturePanel(Panel *p);           // 0x5742e0
	void ReleaseCapturePanel() { SetCapturePanel(nullptr); }   // 0x574320
	Surface *GetBackground() { return &m_back; }   // 0x574330
	Surface m_back;                           // +0x38
	Panel *m_focus = nullptr;                 // +0x40
	Panel *m_capture = nullptr;               // +0x48
	pbwin::HWND m_wnd = nullptr;              // g_005d60f4
	Surface *m_work = nullptr;                // g_005d60f0
};

class GameButton : public Panel {             // CGameButton, vtable 0x5930b0, 0x3c bytes
public:
	GameButton(Panel *parent, const pbwin::RECT *r) : Panel(parent, r) {}   // 0x574340
	int HandleMsg(pbwin::MSG *m, char *f) override;                     // 0x574370 (Return / Space)
	int MouseMsg(pbwin::MSG *m, pbwin::POINT pt, char *f) override;     // 0x5743d0
	virtual void SetValueAndRefresh(int x, int y, bool down);           // 11: 0x574440
	bool IsPressed() const { return m_pressed != 0; }   // 0x574480
	uint8_t m_pressed = 0;                    // +0x38
};

// ---------------------------------------------------------------- the panels of the type (TU 102)
class FishPanel : public Panel {              // the play area (vtable 0x58b67c)
public:
	FishPanel(Panel *parent, const pbwin::RECT *r);   // 0x4e2b90
	void Draw(Surface *dc, const pbwin::RECT *clip) override;          // 0x4e2bf0
	int HandleMsg(pbwin::MSG *m, char *f) override;                     // 0x4e2c90 the keyboard
	int MouseMsg(pbwin::MSG *m, pbwin::POINT pt, char *f) override;     // 0x4e2ff0
	void SetShowCursor(bool b) { m_showCursor = b; }   // 0x4e31c0
	void MoveCursor(pbwin::POINT *pos, bool center);   // 0x4e31d0
	void ResetPlacePoint();                   // 0x4e33d0
	bool m_showCursor = true;                 // +0x38
};
class GridPanel : public Panel {              // the picture (vtable 0x58b6ac)
public:
	GridPanel(Panel *parent, const pbwin::RECT *r);   // 0x4e33e0
	void Draw(Surface *dc, const pbwin::RECT *clip) override;          // 0x4e3410
	int MouseMsg(pbwin::MSG *m, pbwin::POINT pt, char *f) override;     // 0x4e3570
	void CheckSolved();                       // 0x4e36b0
	void SnapToCell(pbwin::POINT *pt);        // 0x4e3710
	bool ClampHeldPiece(pbwin::POINT *pt);    // 0x4e37a0
	void FlashRegion(bool hl);                // 0x4e3880
};
class StackPanel : public Panel {             // the stack column (vtable 0x58b6dc)
public:
	StackPanel(Panel *parent, const pbwin::RECT *r);   // 0x4e3930
	void Rebuild(int n);                      // 0x4e3960
	void RefreshStack(int n);                 // 0x4e3bb0
	void RotateStack(int idx, bool down);     // 0x4e3c00
	pbwin::POINT GetStackCentre(int n);       // 0x4e3c80
	bool ContainsPoint(pbwin::POINT pt);      // 0x4e3d10
};
class StackButton : public GameButton {       // one stack (vtable 0x58b70c)
public:
	StackButton(Panel *parent, const pbwin::RECT *r);   // 0x4e3d60
	~StackButton() override;                  // 0x4e3e90
	void Draw(Surface *dc, const pbwin::RECT *clip) override;          // 0x4e3f30
	int MouseMsg(pbwin::MSG *m, pbwin::POINT pt, char *f) override;     // 0x4e40a0
	int32_t m_stack = 0;                      // +0x3c
};
class CycleButton : public GameButton {       // a stack's arrow (vtable 0x58b748)
public:
	CycleButton(Panel *parent, const pbwin::RECT *r, int stack, bool down);   // 0x4e4320
	~CycleButton() override;                  // 0x4e4420
	void Draw(Surface *dc, const pbwin::RECT *clip) override;          // 0x4e4490
	bool LoseCapture(Panel *p) override;      // 0x4e4590
	void SetValueAndRefresh(int x, int y, bool down) override;          // 0x4e45b0
	int32_t m_stack = 0;                      // +0x3c
	bool m_down2 = false;                     // +0x40 (0 up, 1 down)
};

class OverlapObject;

// ---------------------------------------------------------------- the type's globals (TU 100 - 103)
struct Globals {
	GameState *state = nullptr;               // g_005d1ba0
	std::unique_ptr<Surface> tile;            // g_005d1ba4 the 75 x 75 scratch tile (made by the first CGameState)
	int states = 0;                           // g_005d1ba8 CGameState instances
	MainPanel *root = nullptr;                // g_005d1b68 (owned by the object)
	StackPanel *stacks = nullptr;             // g_005d1b6c
	GridPanel *grid = nullptr;                // g_005d1b70
	FishPanel *fish = nullptr;                // g_005d1b74
	OverlapObject *live = nullptr;            // g_005d1b78
	bool undoOk = false;                      // g_005d1b7c the last undo snapshot succeeded
	bool hintMode = false;                    // g_005d1b7d
	bool endHandled = false;                  // g_005d1b7e
	double tickAcc = 0.0;                     // g_005d1b80
	int autoKey = -1;                         // g_005b11a4 (never set otherwise)
	int keyStack = 0;                         // g_005d1bc8 the keyboard's stack (.bss)
	std::unique_ptr<Surface> shadows;         // g_005d1bcc shadows.bmp (loaded, never drawn)
	std::unique_ptr<Surface> stackScratch;    // g_005d1bd0 225 x 225 x 16
	std::unique_ptr<Surface> buttons;         // g_005d1bd4 buttons.bmp
	pbwin::POINT cursorPos{-100, -100};       // g_005b1288 the held piece's box (fish coordinates)
	pbwin::POINT lastPt{-100, -100};          // g_005b1290 the last pointer
	int placeX = -1, placeY = -1;             // g_005b1298 / g_005b129c the last placement point
};
Globals &G();
OverlapObject *Live();                        // g_005d1b78

// ---------------------------------------------------------------- COverlapseObject (vtable 0x58b5c0, 28 slots; TU 100)
class OverlapObject : public CBasePuzzle {
public:
	OverlapObject(CRubikNotify *host, Directory *dirPuzzle, Directory *dirType);   // 0x4df450
	~OverlapObject() override;                                                      // 0x4df5d0
	void Teardown() override;
	pbwin::HWND Start(pbwin::HINSTANCE inst, pbwin::HWND parent) override;           // 7: 0x4df6f0
	bool Tick(double dt) override;                                                  // 9: 0x4dfd30
	pbwin::LRESULT HandleMsg(pbwin::HWND h, pbwin::UINT msg, pbwin::WPARAM wp, pbwin::LPARAM lp) override;   // 10: 0x4dfac0
	void OnPause() override;                                                        // 12: 0x4e0040
	void OnResume() override;                                                       // 13: 0x4e0210
	void OnButton(int id) override;                                                 // 20: 0x4dfd00
	void AutoSolve() override;                                                      // 22: 0x4e03d0
	void ShowHint(bool on) override;                                                // 25: 0x4e0590
	bool SaveState(Directory *dir) override;                                        // 26: 0x4e0710
	bool Restart() override;                                                        // 27: 0x4e0730
	bool LoadDocument(const std::string &name);                                     // 0x4e0780
	bool LoadDocumentBytes(const std::vector<uint8_t> &buf);                        // (its search for "SFHP" and the load)
	void AdvanceTutorial(int ev);                                                   // 0x4e0a80
	bool InitDocumentAndScene();                                                    // 0x4e0e70
	void RedrawAll();                                                               // 0x4e0f50
	bool BuildPanels();                                                             // 0x4e0f80
	void DestroyPanels();                                                           // 0x4e1170
	bool RegisterSounds();                                                          // 0x4e11a0
	void UnregisterSounds();                                                        // 0x4e1340
	bool Started() const { return (m_flags & 0x1000) == 0x1000; }

	uint32_t m_flags = 0;                     // +0x158: 0x1000 solved, 0x2000 the flash done, 0x4000 the lesson's tips
	pbwin::HCURSOR m_cursors[2] = {};         // +0x15c
	std::unique_ptr<GameState> m_state;       // +0x16c the document played (= g_005d1ba0)
	pbwin::RECT m_rcView{0, 0, 0x2d5, 0x21c}; // +0x170
	bool m_sceneBuilt = false;                // +0x180
	bool m_autoSolving = false;               // +0x181
	bool m_started = false;                   // +0x182
	bool m_paused = false;                    // +0x183
	int m_blinkDelay = 3, m_blinkCount = 6;   // +0x184 / +0x188
	int m_tutorialStep = 0;                   // +0x18c
	std::unique_ptr<GameState> m_original;    // +0x190 the loaded document (Restart)
	std::unique_ptr<GameState> m_undo;        // +0x194 the undo snapshot
	std::unique_ptr<MainPanel> m_root;        // (g_005d1b68's object)
};
bool BuildScene();                            // 0x4e0bb0
void SnapshotForUndo();                       // 0x4df6d0
void ScreenToPuzzle(pbwin::POINT *pt);        // 0x4e2f90
void PuzzleToScreen(pbwin::POINT *pt);        // 0x4e2fc0
std::vector<uint8_t> SaveBytes();             // SaveStateTo 0x4e0950's file image (the state's stream)

// PORT test hook (M12): when g_trace is set, the type's sounds, window invalidations, pointer moves, capture releases,
// prompts, tips, sent messages and host calls are recorded as text lines; tests/m12_emu.py hooks the same calls of the exe
// and records them the same way, so the two traces compare line by line.
extern std::vector<std::string> *g_trace;
void Trace(const std::string &s);

} // namespace over
} // namespace pb
#endif
