// pb/interlock.h -- milestone M33 (engineer PORT-IL): THE INTERLOCK PUZZLE (type 10 "Trigrams", frame screen 12000), the exe's
// CTrigramsObject (src_tu/tu129_trigrams.cpp TU 129, vtable 0x58c554) with its board classes CTStrip (tu130_tstrip.cpp, one piece or
// one strip of a solution: 0x1c bytes), CTangram (tu131_tangram.cpp, the shapes of a puzzle) and CShape (tu132_shape.cpp, one
// silhouette: seven strips at an origin and a cell size, its region). src_tu/include/CTrigramsObject.h, CTStrip.h, CShape.h, CTangram.h.
// AS TEXT FIRST (docs/PORT_M33.md): the board, every input, the win, Restart, Pause, Hint, Free Puzzle, SaveState / Load and the lesson are
// ported from the exe's code; the DRAWING (the silhouettes, the pieces, the drag image) is the next milestone's: what stands in is said
// where it is left out (PORT:).
// FLOAT RULE (docs/X87.md; the game's main thread runs the x87 at 53 bits, `fpu: cw 023f` of the dumps): the type's float code is all in
// doubles (the x87 register at 53 bits = an IEEE double here) with __ftol truncations; the one float in memory is g_005d42f8 =
// (float)sqrt(3.0), read as a float and widened. Each function names its rule.
// THE REGIONS (CreatePolygonRgn WINDING per triangle, CombineRgn RGN_OR, PtInRegion, GetRgnBox of Windows 98's GDI): the pixel rule is NOT
// READ (it is the system's) but MEASURED: TriContains below was fitted to the 38 `half` values (GetRgnBox) of REF29's level-2 logs
// (solve1, inputs1): every one equal (build/LANEIL/tools/rgnfit.py; docs/PORT_M33.md "the region rule").
#ifndef PB_INTERLOCK_H
#define PB_INTERLOCK_H

#include "pb/puzzle.h"
#include "pb/region.h"

#include <cstdint>
#include <functional>
#include <list>
#include <memory>
#include <string>
#include <vector>

namespace pb {
namespace il {

struct Pt { int x = 0, y = 0; };

// ---------------------------------------------------------------- the piece table g_005b440c (84 pointers: (id * 6 + step) * 2 + flip)
// Each entry: width, height (in triangles), the start flag (StartsUp: the first triangle of row 0 points up), then w x h cell bytes.
// READ FROM THE EXE at run time (bin/PANDORA.EUL as the string tables find it: never copied into the source).
struct PieceShape { int w = 0, h = 0; bool up = false; std::vector<uint8_t> cells; };
struct PieceTable {
	bool ok = false;
	PieceShape e[84];
	uint32_t colours[7] = {};   // M39 (PORT-IL2): g_0058c7c8, the piece colours (VA 0x58c7c8, .rdata), read with the table
};
const PieceTable &Table();                                     // loaded at the first use (the exe of the string tables)
bool LoadTableFromImage(const std::vector<uint8_t> &image);    // a PE image of the exe (tests)
bool LoadTableFromFile(const std::string &path);               // a host path of the exe (tests)

// ---------------------------------------------------------------- CTStrip (vtable 0x58c7e8, 0x1c bytes)
struct Strip {
	int id = 0;          // +0x04 (SetId clamps; Load reads it raw)
	uint8_t fl = 0;      // +0x0c TFlags<E>: bit 0 flipped, bit 1 hidden
	int x = 0, y = 0;    // +0x10 / +0x14 the lattice cell (x in half sides, y in rows)
	int step = 0;        // +0x18 60-degree steps
	void SetId(int v);                                         // 0x511380
	int GetId() const { return id; }                           // 0x511370
	int GetAngle() const { return step * 60; }                 // 0x5113e0
	void SetAngle(int d);                                      // 0x5113f0
	void SetFlipped(bool c) { if (c) fl |= 1; else fl &= 0xfe; }   // 0x511460
	bool IsFlipped() const { return (fl & 1) == 1; }           // 0x511480
	void SetHidden(bool c) { if (c) fl |= 2; else fl &= 0xfd; }    // 0x511490
	bool IsHidden() const { return (fl & 2) == 2; }            // 0x5114b0
	void SetPosition(Pt p) { x = p.x; y = p.y; }               // 0x5113c0
	const PieceShape *TableEntry() const;                      // GetTriangleTable 0x5114c0 (null: outside the table, PORT)
	bool StartsUp() const;                                     // 0x511340
	int GetTriangles(int ox, int oy, int size, std::vector<Pt> &pts) const;   // 0x511170: n triangles, 3 points each
};

// ---------------------------------------------------------------- the polygon regions (the stand-in for GDI's, see above)
struct Tri { Pt p[3]; };
bool TriContains(const Tri &t, int x, int y);                  // MEASURED rule (CreatePolygonRgn + PtInRegion of one triangle)
struct PolyRgn {
	bool null = true;                                          // HRGN 0
	std::vector<Tri> tris;                                     // the union (RGN_OR)
	bool Contains(int x, int y) const;                         // PtInRegion
	Rect Box() const;                                          // GetRgnBox (zeros when empty or null)
};
PolyRgn StripRegion(const Strip &s, int x, int y, int size);   // CTStrip::ToRegion 0x5110c0

// ---------------------------------------------------------------- the drawing (M39, PORT-IL2; the pixel rules MEASURED: interlock.cpp)
// the piece colours g_0058c7c8 (7 COLORREFs, the data of TU 130 just in front of the CTStrip vtable): READ FROM THE EXE with the piece
// table (PieceTable::colours; a table the exe holds is never copied into the source)
// CTStrip::Draw 0x510fa0: every triangle a GDI Polygon (last to first), a pen of width 1 (light grey 0xc0c0c0 for a silhouette, else
// black) and a solid brush (black for a silhouette, else the piece's colour)
void DrawStrip(Surface &s, const Strip &st, int x, int y, int size, bool silhouette);
struct Shape;
void DrawShape(Surface &s, const Shape &sh);                   // CShape::Draw 0x512090
// BuildDragImage 0x5106a0's picture: the key 0xff00ff, the strip centred by its region box, the white outline (pen width size / 12, at
// least 2: Windows 9x) over every triangle
void DrawDragImage(Surface &s, const Strip &st, int size);
// DrawHeldPiece 0x50f460's rectangles: the drag image's place D (TransBlt; drawn = a piece is selected) at the pointer clamped to the window
// while dragging, else at PieceScreenPos; the next dirty rectangle (SetRectRgn) around the same point
struct HeldBoxes { bool drawn = false; Rect d; Rect dirty; };
HeldBoxes HeldPieceBoxes(int selected, bool dragging, int mx, int my, Pt screenPos, int w, int h);
// the emulator cases' call log (tests/m39_test.cpp): when set, the drawing also writes every GDI call of the exe's drawing code as text
// ("pen STYLE WIDTH COLOUR", "brush COLOUR", "poly x y x y x y", "box L T R B" (GetRgnBox), "clear COLOUR", "move x y", "polyto x y ...")
extern std::string *g_drawLog;

// ---------------------------------------------------------------- CShape (vtable at +0, 0xec bytes) and CTangram (pc[8] at +8)
struct Shape {
	std::string name;                    // +0x04
	uint32_t magic = 0xb50469;           // +0x08 (read, never tested)
	Strip strips[7];                     // +0x0c
	int gw = 0, gh = 0;                  // +0xd0 the grid (read and written, never used by the rules)
	std::vector<uint8_t> cells;
	int ox = 0, oy = 0;                  // +0xdc the origin
	int cell = 0x20;                     // +0xe4
	PolyRgn rgn;                         // +0xe8
	Shape() { for (int i = 0; i < 7; i++) strips[i].SetId(i); }   // 0x511cc0
	void BuildRegion();                  // 0x512160
	bool HitTest(int x, int y) const { return !rgn.null && rgn.Contains(x, y); }   // 0x512120
};
struct Tangram {
	std::string name;                    // the picture's path as the file holds it (Save writes it back)
	std::unique_ptr<Shape> pc[8];
	int Count() const;                   // 0x511b50
	int LastIndex() const;               // 0x511b70
	Shape *GetShape(int i) const { return i >= 0 && i < 8 ? pc[i].get() : nullptr; }   // 0x511b40
	void RemoveShape(Shape *s);          // 0x511b00
};

// the byte reader of the file (CMemStream over the file's bytes; PORT: bounds-checked, a short file fails where the exe read past its end)
struct Reader {
	const std::vector<uint8_t> &b;
	size_t p = 0;
	bool I32(int &v);
	bool U32(uint32_t &v);
	bool U8(uint8_t &v);
	bool Str(std::string &s);            // CStream::ReadStr 0x4dbc20: a u32 length, the bytes
};
bool LoadStrip(Reader &r, Strip &s);     // CTStrip::Load 0x510eb0: id 4, flag 1, x 4, y 4, step 4
bool LoadShape(Reader &r, Shape &s);     // CShape::Load 0x511e20 (non-exact row: the file format read)
// CTrigramsObject::Load 0x50e270 over CTangram::Load 0x511750 (PICTURE = LoadPicture 0x5119b0 of the name the file holds)
bool LoadTri(Reader &r, Tangram &t, Strip pieces[7], Pt start[7], int sizes[7], const std::function<bool(const std::string &)> &picture);
void PutStrip(std::vector<uint8_t> &b, const Strip &s);   // CTStrip::Save 0x510f10
void PutShape(std::vector<uint8_t> &b, const Shape &s);   // CShape::Save 0x511f60

// ---------------------------------------------------------------- the float steps as functions (tests/m33_test.cpp checks them against the exe)
extern const float kSqrt3f;   // g_005d42f8 = (float)sqrt(3.0) (the static initialiser of TU 129)
// DropPiece 0x50fb20's snap: the lattice cell a button-up at (px, py) gives a piece whose slot origin is BASE, size SC, half extent
// (hw, hh), StartsUp UP (the clamp included: > 647 gives 647 - SC, as the exe)
Pt DropCell(int px, int py, Pt base, int sc, int hw, int hh, bool up);
// PieceScreenPos 0x510600: the piece's middle in the window (its lattice cell at its size, plus its slot and the half extent)
Pt ScreenPos(const Strip &s, int size, Pt start, int hw, int hh);
// the centroid rule (IsSelectedPieceInPlace 0x50f840 / FindSolvedShape 0x50fe20): every centroid of LIST A removed by a centroid of
// LIST B within 1 px (x and y); true when none is left
struct Centre { int x, y; };
void AddCentres(std::list<Centre> &l, const std::vector<Pt> &pts, int n);
void RemoveCentres(std::list<Centre> &l, const std::vector<Pt> &pts, int n);
// FindSolvedShape 0x50fe20's body over a board (the shape slot solved, -1 none) and IsSelectedPieceInPlace 0x50f840's (SEL against strip
// SEL of shape slot 0); the object calls these
int SolvedShape(const Tangram &t, const Strip pieces[7], const Pt start[7], const int sizes[7]);
bool PieceInPlace(const Tangram &t, const Strip pieces[7], const Pt start[7], const int sizes[7], int sel);

// ---------------------------------------------------------------- CTrigramsObject (vtable 0x58c554, 0x358 bytes)
class InterlockObject : public CBasePuzzle {
public:
	InterlockObject(CRubikNotify *host, Directory *dirPuzzle, Directory *dirType);   // 0x50d1d0
	~InterlockObject() override;                                                     // 0x50d420
	void Teardown() override;
	pbwin::HWND Start(pbwin::HINSTANCE inst, pbwin::HWND parent) override;           // 7: 0x50d540
	bool Tick(double dt) override;                                                   // 9: 0x50d860
	pbwin::LRESULT HandleMsg(pbwin::HWND h, pbwin::UINT msg, pbwin::WPARAM wp, pbwin::LPARAM lp) override;   // 10: 0x50d890
	void OnPause() override;                                                         // 12: 0x50d980
	void OnResume() override;                                                        // 13: 0x50da40
	void OnButton(int id) override;                                                  // 20: 0x50ddb0
	void AutoSolve() override;                                                       // 22: 0x50de60
	void ShowHint(bool on) override;                                                 // 25: 0x50dfc0
	bool SaveState(Directory *dir) override;                                         // 26: 0x50e100
	bool Restart() override;                                                         // 27: 0x50e170

	bool ApplyHint();                          // v23 0x50dea0
	void RotatePiece(int idx, bool back);      // 0x50dc00
	void FlipPiece(int idx);                   // 0x50dce0
	bool LoadState(Reader &r);                 // Load 0x50e270 (CTangram::Load 0x511750 + the pieces)
	std::vector<uint8_t> StateBytes();         // Save 0x50e300 (CTangram::Save 0x5118c0 + the pieces); its size = Size 0x50e390
	void Render(bool invalidate);              // 0x50e3c0
	void InitPieceSlots(Shape *p);             // 0x50e430
	bool LoadPuzzleFile(const std::string &name);   // 0x50e4a0
	bool SavePuzzleFile(const std::string &name, Directory *dir);   // 0x50e5f0
	Strip *GetPiece(int i) { return i >= 0 && i < 7 ? &m_pieces[i] : nullptr; }   // 0x50e6f0
	bool CreateButtons();                      // 0x50e710
	void RemoveButtons();                      // 0x50ebf0
	bool LoadSounds();                         // 0x50ec20
	void UnloadSounds();                       // 0x50ecc0
	bool LoadArt();                            // 0x50ece0
	bool OnSetCursor(int hit, int msg);        // 0x50ee10
	bool OnKeyDown(int key, int lp);           // 0x50eec0
	bool OnMouse(pbwin::UINT msg, int x, int y, pbwin::WPARAM wp);   // 0x50ef20
	bool OnPaint(pbwin::HWND h);               // 0x50f220
	void DrawPicture();                        // 0x50f380 (M39)
	void DrawPiecesInZOrder();                 // 0x50f3f0 (M39)
	void DrawSilhouette();                     // 0x50f5f0 (M39; CShape::Draw 0x512090)
	void DrawHeldPiece();                      // 0x50f460 (M39: the TransBlt of the drag image; its dirty region and invalidation)
	void LessonStage(int stage);               // 0x50f630
	bool IsSelectedPieceInPlace();             // 0x50f840
	bool DropPiece(Pt pt, bool silent);        // 0x50fb20
	bool DragPiece(Pt pt);                     // 0x50fd30
	int FindSolvedShape();                     // 0x50fe20
	void WinSequence();                        // 0x510200
	void AcceptShape(int i);                   // 0x510520
	void CheckSolved();                        // 0x5105e0
	Pt PieceScreenPos(int i);                  // 0x510600
	void BuildDragImage();                     // 0x5106a0 (M39: the drag image; the half extent)
	bool PickPiece(Pt pt, bool quiet);         // 0x510950
	bool PieceUnder(Pt pt);                    // PAN1: would PickPiece take one here
	bool LoadPicture(const std::string &path); // CTangram::LoadPicture 0x5119b0

	Surface m_art[3];                          // +0x158 background.jpg, the picture, the 150 x 150 drag image
	std::unique_ptr<Tangram> m_tangram;        // +0x164
	Strip m_pieces[7];                         // +0x168
	Pt m_startPos[7];                          // +0x22c
	int m_sizes[7] = {};                       // +0x264
	std::list<int> m_zorder;                   // +0x280 front = drawn first, back = top
	Pt m_snapPos[7];                           // +0x28c
	int m_snapAngle[7] = {};                   // +0x2c4 (degrees)
	uint8_t m_snapFlip[7] = {};                // +0x2e0
	int m_snapSize[7] = {};                    // +0x2e8
	int m_selected = -1;                       // +0x304
	int m_f308 = -1;                           // +0x308 (never read)
	bool m_dragging = false;                   // +0x30c
	int m_mouseX = 0, m_mouseY = 0;            // +0x310
	int m_halfW = 0, m_halfH = 0;              // +0x318
	uint32_t m_flags = 0;                      // +0x324 bit 0 active, 1 debug, 2 never set, 3 paused, 4 never set, 5 sound, 6 lesson, 7 hint
	int m_lessonStage = 0;                     // +0x328
	uint8_t m_won = 0;                         // +0x330
	Surface m_offscreen;                       // +0x334 648 x 540 x 16
	Region m_dirtyRgn;                         // +0x33c
};
InterlockObject *Live();                       // the open puzzle when it is an Interlock puzzle

// ---------------------------------------------------------------- the hook's texts and points (build/REF29/hook/testhook.cpp,
// docs/EVENT_LOG_V9_DRAFT_REF29.md): th_ilstate (full 0: the `pz` text; full 1: the dump, with the window origin (ox, oy) in script
// coordinates, per piece its pick point, `inplace` and its drop point)
std::string HookStateText(InterlockObject &o, bool full, int ox, int oy);
int HookTop(InterlockObject &o, int x, int y);                         // th_iltop
bool HookPick(InterlockObject &o, int k, Pt &out);                     // th_ilpick (puzzle window)
bool HookInPlace(InterlockObject &o, const Shape &sh, int k, int t);   // th_ilinplace
bool HookDrop(InterlockObject &o, const Shape &sh, int k, int t, Pt &out);   // th_ildrop (puzzle window)
const Shape *HookFirst(InterlockObject &o, int *slot);                 // th_ilfirst

} // namespace il
} // namespace pb
#endif
