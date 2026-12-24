// pb/lensbender.h -- milestone M32 (engineer PORT-LB): THE LENS BENDER PUZZLE (type 9 "BGL", the code's "Bumpy Glass", frame screen 11000):
// the exe's CBumpyGlassObject (src_tu/tu039_bumpyglass.cpp TU 39, tu040_bumpywnd.cpp TU 40; vtable 0x589644), its lens slots
// CBumpyLensSlot (tu042_lensslot.cpp TU 42), its pieces BumpyPiece (tu043_bumpypiece.cpp TU 43), its configuration
// NBumpyGlassConfig (tu041_bumpycfg.cpp TU 41, tu044_bumpylayout.cpp TU 44, over CConfiguration tu136_configuration.cpp TU 136), the
// lens maps WarpMap (tu140_warpmap.cpp TU 140, the part the rules read) and the arrow buttons CScrButton (tu038_scrbutton.cpp TU 38).
// AS TEXT FIRST (docs/PORT_M32.md): the board, the drag between the lenses, the attach rule, the win, Restart, Pause, Hint, Free
// Puzzle, SaveState, the lesson are ported from the exe's code. THE DRAWING (milestone M38, engineer PORT-LB2, docs/PORT_M38.md): the lens
// paint 0x479d90 (the sprite layer into the lens image, its dirty region through the lens map's index into a view rectangle, WarpMap::Render
// 0x521a20 with the {add, mult} shading bytes into the back buffer) and the arrow buttons' faces CScrButton::Draw 0x470e70 (mask, raised
// frame) are ported from the exe's code; M32's stand-in is gone. What the rules read of the pictures IS ported: every piece image's size and its 1-bit mask
// (loaded, turned by BumpyPiece::Rotate 0x47ab90 with the exe's sizing), the sprite layer's hit test, the lens maps' cells.
// FLOAT RULE (docs/X87.md; the game's main thread runs the x87 at 53 bits): every float expression is computed in double and rounded to
// float where the exe STORES it; each function names what stays in a register.
#ifndef PB_LENSBENDER_H
#define PB_LENSBENDER_H

#include "pb/puzzle.h"
#include "pb/sprite.h"
#include "pb/slices.h"

#include <functional>
#include <list>
#include <memory>
#include <string>
#include <vector>

namespace pb {
namespace lb {

// ---------------------------------------------------------------- the configuration (CConfiguration's option tables)
// one option of a CConfiguration section: 0 string, 1 int, 2 float (ConfigOption, CConfiguration.h); `def` = the default as the exe
// keeps it (the text of _itoa / _gcvt(10 digits): read back by atoi / atof in Reset 0x516040, which gives the same value)
struct Option { std::string name; int type; int defI; float defF; std::string defS; void *dst; };
struct Section {
	std::string name;                        // m_section (+0x24)
	std::vector<Option> opts;                // m_maps (ids in registration order: the -1 branch of Add = the next free id)
	void Reset();                            // 0x516040
	void Set(const std::string &key, const std::string &val);   // CConfigOptionMaps::Set (inline in 0x516350)
};
// LineReader (CConfiguration.h): a file's ReadLine 0x493e40 (max 0x100 bytes) plus one pushed-back line
struct LineReader {
	std::function<bool(std::string &)> get;  // s->v25(&d, 0x100)
	bool pending = false;
	std::string line;
	bool Get(std::string &d) { if (pending) { pending = false; d = line; return true; } return get(d); }
	void Unget(const std::string &d) { pending = true; line = d; }
};
bool LoadStream(Section &s, LineReader &r);  // CConfiguration::LoadStream 0x516350 (ORIGINAL DEFECT kept: the ';' is searched in the PREVIOUS line)

struct SpriteConfig {                        // CBumpySpriteConfiguration (0x58 bytes; options 0x478af0)
	int initialStack = 0, initialOrder = 0;  // +0x28 / +0x2c
	int finalX = -1, finalY = -1;            // +0x30 / +0x34
	int finalStack = 0;                      // +0x38
	int visible = 1;                         // +0x3c
	float angle = 0;                         // +0x40
	std::string adjacency;                   // +0x44
	int centerX = -1, centerY = -1;          // +0x48 / +0x4c
	int centroidX = -1, centroidY = -1;      // +0x50 / +0x54
};
struct Config {                              // CBumpyGlassConfiguration (0xab4 bytes at the puzzle's +0x79c; options 0x478d70)
	enum { kMaxSprites = 30 };
	float lensDepth = 0.4f, lensIndex = 1.3f;          // +0x28 / +0x2c
	int objectCount = 0;                               // +0x30
	int designer = 1, designLocked = 0, debug = 0;     // +0x34 / +0x38 / +0x3c
	int flashCount = 3, enableShading = 1;             // +0x40 / +0x44
	float ambientK = 0.8f, diffuseK = 0.4f, specularK = 0.7f, specularPower = 32.0f;   // +0x48 .. +0x54
	int solutionWidth = 0, solutionHeight = 0;         // +0x58 / +0x5c
	int difficulty = 1;                                // +0x60
	SpriteConfig sprites[kMaxSprites];                 // +0x64
	Section glass;                                     // the option tables (bound to the fields above)
	Section spr[kMaxSprites];
	Config();
	Config(const Config &) = delete;
	void Reset();                                      // slot 2 0x479090
	bool Load(LineReader &r);                          // slot 3 0x4790c0
	std::string SaveText() const;                      // slot 5 0x479100 (SaveStream: the sections as text, LF line ends)
};
struct Layout {                              // CBumpyGlassLayout (options 0x47bb50): the lens and arrow button places of one difficulty
	int lensCount = 1;
	int lensX[8] = {}, lensY[8] = {}, buttonX[8] = {}, buttonY[8] = {};
	Section sec;
	Layout();
	Layout(const Layout &) = delete;
};

// ---------------------------------------------------------------- the lens map (WarpMap, the part the rules read)
// M38 (PORT-LB2): the acceleration index WarpGrid (WarpMap +0x4c, TU 140: 0x521140 .. 0x5213f0) the lens paint asks for the view
// rectangle of a dirty part of the lens image. Shorts as the exe's (WarpGridCell, WarpMap.h).
struct WarpGrid {
	struct Cell { int16_t x0, y0, x1, y1; };  // a block's bounding box (empty: 0x7fff, 0x7fff, -0x8000, -0x8000)
	int16_t n1x = 0, n1y = 0, n2x = 0, n2y = 0, s1x = 4, s1y = 3, s2x = 4, s2y = 3;   // 0x521140
	std::vector<Cell> g2, g1;                // +0x10 grid 2 (blocks of the lens image -> boxes of view cells), +0x14 grid 1 (view -> image)
	bool AllocGrid1(int16_t w, int16_t h, int16_t cw, int16_t ch);   // 0x5211b0
	bool AllocGrid2(int16_t w, int16_t h, int16_t cw, int16_t ch);   // 0x521220
	void ResetGrids();                       // 0x521290
	void AddPoint(int16_t a, int16_t b, int16_t c, int16_t d);   // 0x521300 view cell (c, d) <- image point (a, b)
	bool QueryRect(const int *in, int *out) const;   // 0x5213f0
};
struct WarpMap {
	const Surface *tex = nullptr;            // +0x00 (M38: SetRangeA 0x51e670, the lens image)
	Surface *dst = nullptr;                  // +0x04 (M38: SetRangeB 0x51e690, the back buffer)
	int w = 0, h = 0;                        // +8
	int x0 = 0, y0 = 0, cw = 0, ch = 0, offx = 0, offy = 0, dx = 0, dy = 0;   // +0x10 .. +0x2c (the paint's; read by LoadFile)
	bool hasMask = false;                    // +0x30
	std::vector<int16_t> pts;                // +0x34 per view cell (u, v); 0xc001 .. 0xc010 = no cell
	std::vector<uint8_t> masks;              // +0x38 per cell {add, mult} (the shading: drawing only)
	float minx = 0, miny = 0, maxx = 0, maxy = 0;   // +0x3c
	WarpGrid grid;                           // +0x4c (M38)
	// M38 (PORT-LB2): the paint's members
	bool BuildIndex(int iw, int ih, int a, int b);   // 0x51eb20
	bool QueryRect(const int *in, int *out) const { return grid.QueryRect(in, out); }   // 0x51ec00
	void SetRangeX(int nx0, int ny0, int ncw, int nch) { x0 = nx0; y0 = ny0; cw = ncw; ch = nch; }   // 0x51e640
	void SetRangeA(const Surface *t, int ox, int oy) { tex = t; offx = ox; offy = oy; }             // 0x51e670
	void SetRangeB(Surface *d, int ndx, int ndy) { dst = d; dx = ndx; dy = ndy; }                    // 0x51e690
	void Render(uint16_t key);               // 0x521a20 (the rows by WarpMap_SpanC 0x521830 / SpanMMX 0x5216a0, see lensbender.cpp)
	void Alloc(int w, int h, bool c);        // 0x51e5b0
	bool InitIdentity();                     // 0x51e6b0
	bool InitMask();                         // 0x51e7b0
	bool LoadFile(const std::vector<uint8_t> &b);   // 0x51fbe0 (the bytes of a .rtrt file; false when they end early)
	bool Transform(const slices::Xform &m);  // 0x520e70
	bool GetBounds(int *r) const;            // 0x521080 left, top, right + 1, bottom + 1 of the valid cells
	bool GetCell(int x, int y, int &ox, int &oy) const;   // 0x51ec20
	static bool Valid(int16_t u) { return u < -0x3fff || u > -0x3ff0; }
};
// the 2D transforms of the matrix (Matrix4::XformVec2 0x4dc0b0, XformPoint2 0x4dc220) and the callers' inline switch on the kind
void Xform2(const slices::Xform &m, float *out, const float *in);
// Xform::RotateZ 0x4dcb00 over the exe's own degree sine table (lensbender.cpp: pb::slices' SinD differs from it, a PORT-LB finding)
void RotateZ(slices::Xform &m, float deg);

// ---------------------------------------------------------------- the arrow button (CScrButton, TU 38: the part a lens uses)
class LensSlot;
struct ArrowButton {
	pbwin::HWND wnd = nullptr;
	pbwin::RECT rc{0, 0, 0, 0};
	int type = 1;                            // 1 push
	bool hover = false, pressed = false, lit = false, checked = false;   // +0xa8 / +0xa9 / +0xab / +0xaa
	bool down = false;                       // +0xac (M38: Load clears it; nothing of the lens sets it)
	LensSlot *slot = nullptr;                // the callback's argument (OnAttachButton 0x4767d0)
	std::string names[4];                    // (the fifth name of BtnText is empty for a lens's button)
	Surface img[4];                          // +0x4c the faces u, d, uh, dh
	Surface mask[4];                         // +0x74 (M38) "<name>a.<ext>" (none on the disc: the faces get BuildMask(0xff0000) instead)
	bool Load(Directory *dir);               // 0x4710a0 (the size from face 0)
	pbwin::LRESULT WndProc(pbwin::HWND h, pbwin::UINT msg, pbwin::WPARAM wp, pbwin::LPARAM lp);   // 0x470bb0
	void Draw(Surface &dst);                 // 0x470e70 (M38: as the exe's: the face, its mask, the raised frame)
};

// ---------------------------------------------------------------- a piece (BumpyPiece, 0x68 bytes) and a lens (CBumpyLensSlot, 0xd8)
class Piece {
public:
	int state = 0;                           // +0x00 0 normal, 1 attached (the large = unturned image), 2 flashing
	bool resting = true;                     // +0x04
	Sprite sprite;                           // +0x08
	Surface imgShown, imgRot, imgSrc;        // +0x50 / +0x58 / +0x60
	bool IsLarge() const { return state == 1 || state == 2; }
	void Rotate(float a);                    // 0x47ab90
	void RebuildSurface();                   // 0x47acf0
	bool LoadImages(Directory *dir, const std::string &name, int n);   // 0x47ad60
	void SetShown(bool v) { if (v) sprite.flags &= ~kSprHidden; else sprite.flags |= kSprHidden; }   // 0x47af70
	void SetUpdateFlag(bool v) { if (v) sprite.flags |= kSprDirty; else sprite.flags &= ~kSprDirty; }   // 0x47af90
	bool Shown() const { return !(sprite.flags & kSprHidden); }
};
// RotAny16 0x47b430 / RotAny1 0x47b6e0: dst sampled from src through Translate(-dst/2) RotateZ(a) Translate(src/2), out of range = bg
void RotAny16(Surface &dst, const Surface &src, float a, uint32_t bg);
void RotAny1(Surface &dst, const Surface &src, float a, int bg);
// the size BumpyPiece::Rotate gives the turned image of a w x h image (ORIGINAL QUIRK: sin / cos of the angle in DEGREES taken as radians)
void RotatedSize(float a, unsigned w, unsigned h, int &nw, int &nh);

class LensBenderObject;
class LensSlot {
public:
	LensBenderObject *owner = nullptr;       // +0x00
	int index = -1;                          // +0x04
	bool dirty = false, fullRedraw = false;  // +0x08 / +0x09
	pbwin::POINT pos{0, 0};                  // +0x0c the lens centre in the puzzle window
	Surface background, image;               // +0x14 / +0x1c (drawing)
	WarpMap lensMap;                         // +0x24
	std::list<Piece *> pieces;               // +0x88 front = top piece
	SpriteLayer layer;                       // +0x94
	int width = 0, height = 0;               // +0xb8 the turned lens map's size (lens space)
	float angle = 0;                         // +0xd0
	std::unique_ptr<ArrowButton> button;     // +0xd4
	pbwin::RECT lastRect{0, 0, 0, 0};        // +0xc0

	bool Setup(int index, LensBenderObject *owner, Directory *dir, const std::string &lensFile, pbwin::POINT pos, bool hasButton, pbwin::POINT buttonPos);   // 0x479380
	bool LoadLens(Directory *dir, const std::string &file, float angle);   // 0x479b30
	bool LoadLensBytes(const std::vector<uint8_t> *bytes, float angle);    // 0x479b30's body after WarpMap::Load (nullptr = the file was not found)
	void ShowAll();                          // 0x479ff0
	void ShowOnlyTop();                      // 0x47a020
	void BringToFront(Piece *p);             // 0x47a070
	int IndexOf(Piece *p) const;             // 0x47a160
	bool Reinsert(Piece *p, int pos);        // 0x47a190
	bool Insert(Piece *p, int pos);          // 0x47a1e0
	bool Remove(Piece *p);                   // 0x47a310
	void Clear();                            // 0x47a3c0
	void CenterPiece(Piece *p);              // 0x47a420
	Piece *TopPiece() const { return pieces.empty() ? nullptr : pieces.front(); }   // 0x47a500
	bool Lift(Piece *p);                     // 0x47a520
	bool Drop(Piece *p);                     // 0x47a550
	Piece *PieceFromSprite(const Sprite *s) const;   // 0x47a5a0
	Piece *HitTest(pbwin::POINT pt) const;   // 0x47a5d0
	pbwin::RECT GetScreenRect() const;       // 0x47a680
	bool ContainsPoint(pbwin::POINT pt) const;   // 0x47a6c0
	void ScreenToLens(pbwin::POINT pt, pbwin::POINT *out) const;   // 0x47a750
	void MovePiece(Piece *p, pbwin::POINT pt);   // 0x47a7a0
	void PlaceOnBoard(Piece *p);             // 0x47a7d0
	void RefreshPieces();                    // 0x47a8e0
	void UpdateVisibility(Piece *p);         // 0x47a910
	Piece *PieceAt(int n) const;             // 0x47a9f0
	void Invalidate() { dirty = true; if (!fullRedraw) fullRedraw = true; }
	pbwin::POINT TopLeft() const { return pbwin::POINT{pos.x - lensMap.w / 2, pos.y - lensMap.h / 2}; }
	bool Paint(Surface &dst, bool full, pbwin::RECT &out);   // 0x479d90 (M38: the exe's paint through the lens map with its shading)
};

// the global z counter g_005ad524 (float, 1,000,000 in the exe's data; BringToFront 0x47a070 subtracts g_00586028 = 1.0f): never reset in a
// game session (REF28 oddity 4). The emulator test sets it back for each folder.
float &ZCounter();

// ---------------------------------------------------------------- CBumpyGlassObject (vtable 0x589644, 0x1250 bytes)
struct Drag {                                // +0x774 (BumpyDrag)
	bool dragging = false;                   // +0x774
	int fromSlot = 0;                        // +0x778 (PORT: the exe's heap holds 0 here before the first drag: REF28's runs)
	Piece *held = nullptr;                   // +0x77c
	pbwin::POINT startPt{0, 0};              // +0x780
	int hoverSlot = 0;                       // +0x788 (as fromSlot)
	bool fromMiddle = false;                 // +0x78c
	bool overNothing = false;                // +0x78d
	pbwin::POINT dragOffset{0, 0};           // +0x790
};
class LensBenderObject : public CBasePuzzle {
public:
	LensBenderObject(CRubikNotify *host, Directory *dirPuzzle, Directory *dirType);   // 0x471380
	~LensBenderObject() override;                                                    // 0x4715e0
	void Teardown() override;
	pbwin::HWND Start(pbwin::HINSTANCE inst, pbwin::HWND parent) override;           // 7: 0x4716c0
	bool Tick(double) override { return true; }                                     // 9: 0x4b5d00 (the folded `return true`)
	pbwin::LRESULT HandleMsg(pbwin::HWND h, pbwin::UINT msg, pbwin::WPARAM wp, pbwin::LPARAM lp) override;   // 10: 0x477590
	void OnPause() override;                                                        // 12: 0x4777c0
	void OnResume() override;                                                       // 13: 0x4777c0
	void AutoSolve() override;                                                      // 22: 0x478790
	void ShowHint(bool on) override;                                                // 25: 0x4787e0
	bool SaveState(Directory *dir) override;                                        // 26: 0x4789f0
	bool Restart() override;                                                        // 27: 0x478770

	bool LoadSounds();                       // 0x471920
	void UnloadSounds();                     // 0x471b20
	bool LoadPuzzle(Directory *dir, const std::string &file);   // 0x471b70
	bool LoadPieceImages(Directory *dir, const std::string &name);   // 0x472080
	bool LoadForDifficulty();                // 0x472150
	void SolutionSizeFromPieces();           // 0x472080's tail (SolutionWidth / Height 0: from the pieces)
	void CenterFixup();                      // 0x471b70's tail: CenterX / Y from the centroid, CenterPiece
	bool MovePieceToSlot(Piece *p, int to, bool silent);   // 0x472450
	void CheckSolved();                      // 0x4724d0
	void RepaintLenses(bool full);           // 0x472560
	void RefreshAllSlots();                  // 0x472ba0
	void PlaceInitialPieces();               // 0x472bc0
	void FreeLevel();                        // 0x472cf0
	void RotateAllPieces();                  // 0x473fa0
	void RefreshPiece(Piece *p, bool repaint);   // 0x474030
	bool TryAttach(Piece *p);                // 0x474070
	void AttachAndFlash(Piece *p, bool animate);   // 0x474170
	int FindSlotOfPiece(Piece *p) const;     // 0x474300
	int HitTestSlot(pbwin::POINT pt) const;  // 0x474340
	bool HasNeighbourInSlot(Piece *p, int slot) const;   // 0x474410 / 0x474380
	void PaintSlots(pbwin::HDC hdc, const pbwin::RECT &rc);   // 0x476800
	bool OnSetCursor();                      // 0x4768e0
	void OnLButtonDown(pbwin::UINT keys, pbwin::POINT pt);   // 0x4769a0
	void OnLButtonUp(pbwin::UINT keys, pbwin::POINT pt);     // 0x476c50
	void OnRButtonDown(pbwin::UINT keys, pbwin::POINT pt);   // 0x476e00
	void OnMouseMove(pbwin::UINT keys, pbwin::POINT pt);     // 0x476e50
	void OnKeyDown(pbwin::UINT vk, int x, int y);            // 0x477130
	static void OnAttachButton(LensSlot *s);                 // 0x4767d0
	bool SaveBgl(Directory *dir, const std::string &name);   // 0x478530
	bool SetHintStep(int n);                 // 0x4788c0
	bool AnyPieceMoved() const;              // 0x478a60
	int PieceIndex(const Piece *p) const { return (int)(p - m_pieces.data()); }
	void ForwardMouse(pbwin::UINT msg, pbwin::WPARAM keys, pbwin::POINT pt);   // the seven slots' ForwardMouse 0x479d60

	Surface m_tile, m_back;                  // +0x15c 'tile.bmp' / +0x164 'BGback.bmp'
	LensSlot m_slots[7];                     // +0x16c 0 .. 5 the lenses, 6 the middle
	bool m_hintMode = false;                 // +0x764
	bool m_solved = false;                   // +0x765
	int m_hintStep = 0;                      // +0x768
	bool m_busy = true;                      // +0x76c
	std::vector<Piece> m_pieces;             // +0x770 ObjectCount pieces (PORT: a vector; it never grows while the slots point into it)
	Drag m_drag;                             // +0x774
	bool m_soundOk = false;                  // +0x798
	Config m_config;                         // +0x79c
	Layout m_layout;                         // LoadForDifficulty's local (kept for the dump's tools)
};
LensBenderObject *Live();                    // the open puzzle when it is a Lens Bender puzzle

// the hook's texts (REF28's private hook build/REF28/hook/testhook.cpp th_lbtext; docs/EVENT_LOG_V9_DRAFT_REF28.md): the level-2 `lens:` lines
// and, with dump = true, the `dump` text (window origin, slot centres / sizes / angles / click points, piece configuration)
std::string HookStateText(LensBenderObject &o, bool dump);
// th_lbpoint: the puzzle-window point nearest lens SLOT's centre in square rings (2 px steps) where HitTest gives piece WANT (want < 0: where
// ContainsPoint is true); false = none. Window coordinates (the caller converts them to script coordinates).
bool HookPoint(const LensBenderObject &o, int slot, int want, pbwin::POINT &out);

// the hook's commands (th_lbcmd / th_lbhome), resolved from the port's live board; Push queues one input event of the runner (msg, x, y in
// script coordinates); Log writes one line to the runner's console; ToScript converts a puzzle-window point to script coordinates
struct HookIo {
	std::function<void(pbwin::UINT msg, int x, int y)> push;
	std::function<void(const std::string &)> log;
	std::function<pbwin::POINT(pbwin::POINT)> toScript;
};
bool HookIsCommand(const std::string &c);    // lbdrag / lbattach / lbhome (and `set lbwait N` through HookSetWait)
void HookCommand(const std::string &c, const std::vector<std::string> &t, const HookIo &io);   // th_lbcmd
bool HookIdle(const HookIo &io);             // th_lbhome's step in th_idle: true = this frame is taken
void HookSetWait(long frames);               // `set lbwait N` (1 .. 1000)
void HookReset();                            // a new run

} // namespace lb
} // namespace pb
#endif
