// pb/rotascope.h -- milestone M8: the Rotascope puzzle (type 2, frame screen 4000; docs/understanding/PUZZLES_D.md section 4).
// Sources: src_tu/tu105_rotoscope.cpp (TU 105, CRotoscopeObject), tu106_puzzle.cpp (CPuzzle, the "Zero" record of
// Puzzle.rtt), tu108_gridstate.cpp (CGridState), tu109_ringboard.cpp (CRingBoard), tu110_section.cpp (CSection /
// CRingSection / CCenterSection), tu111_rotoedge.cpp (the edge-table rasteriser), the panel root CMainPanel (src/MVC_game_panel.cpp,
// CL_425310.cpp, CL_4380e0.cpp) and the game's 5-slot memory stream CMemStream (exe vtable 0x589c88).
// Every member names the address it mirrors. Virtual slots were read from the exe's vtables (build/PORT8/vtables.txt):
// CRotoscopeObject 0x58b854, CSection 0x58c1a4, CRingSection 0x58c1b4, CCenterSection 0x58c1c4, CPuzzle 0x58b8d8,
// CGridState 0x58b9d4, CMemStream 0x589c88, CMainPanel 0x593080. Data tables (the three ring configurations g_005b2630
// and the arrow-key move tables g_005b263c) are the exe's bytes (0x5b2570..0x5b2630, 0x5b263c's three lists), checked
// by tests/m8_emu.py.
// PORT deviations: the memory stream is bounded by the record (the original read past the buffer of a damaged file);
// the original's read past its two tables at radius 250 (mask row 250 = the first 8 bytes of the edge table, edge row
// 250 = the zero bytes after it) is kept by laying the two tables out in one block, as the exe's .bss has them.
#ifndef PB_ROTASCOPE_H
#define PB_ROTASCOPE_H
#include "pb/puzzle.h"

#include <cstdint>
#include <string>
#include <vector>

namespace pb {
namespace rota {

// ---------------------------------------------------------------- CMemStream (vtable 0x589c88: 0 dtor 0x4979c0, 1 Read 0x4979f0,
// 2 Write 0x497a20, 3 Seek 0x4dbcc0, 4 Tell 0x497a50). PORT: bounded (Read / Write past the end transfer what fits).
class MemStream {
public:
	MemStream(uint8_t *p, size_t n) : m_beg(p), m_cur(p), m_end(p + n) {}
	int Read(void *p, int n);             // 0x4979f0
	int Write(const void *p, int n);      // 0x497a20
	int Tell() const { return (int)(m_cur - m_beg); }   // 0x497a50
	uint8_t *m_beg, *m_cur, *m_end;
};

// ---------------------------------------------------------------- CGridState (vtable 0x58b9d4, 0x90 bytes, 138 stream bytes)
struct GridState {
	struct Cell { uint8_t a = 0, b = 0; };   // (row, col) of the home cell of the piece shown here; 0xff = empty
	Cell cell[64];                           // +0x04 [row * 8 + col]
	uint8_t r = 0, c = 0;                    // +0x84 the centre's piece
	int32_t a = 0, b = 0;                    // +0x88 selRow / selCol (the empty slot; row -1 = the centre)
	bool Load(MemStream &s);                 // 0x4f06f0
	bool Save(MemStream &s);                 // 0x4f07c0
	static unsigned Size() { return 0x8a; }  // 0x4f08c0
};

// ---------------------------------------------------------------- CPuzzle (vtable 0x58b8d8, 0x144 bytes): the "Zero" record
struct PuzzleRecord {
	char name[0x20] = {};                    // +0x04 (ORIGINAL BUG: ReadStr has no limit; PORT: bounded, the rest is dropped)
	char s24[0x100] = {};                    // +0x24 the picture path of the author
	int32_t f124 = 0;
	int32_t f128 = 0;                        // +0x128 picture blob size
	std::vector<uint8_t> f12c;               // +0x12c the picture (JPEG)
	bool hasBlob = false;                    // f12c != 0 (a blob was allocated by Load)
	int32_t f130 = 0;                        // +0x130 ring configuration 0..2
	int32_t f134 = 0xe1;                     // +0x134 centre angle (version > 2; default 225)
	int32_t f138 = 0;                        // +0x138 exact (strict solved test; version > 1)
	int32_t f13c = 0xffffff;                 // +0x13c outline colour (COLORREF)
	int32_t f140 = 0;                        // +0x140 editor key
	int32_t version = 0;                     // (a local of Load; kept for the tests)
	PuzzleRecord();                          // 0x4efde0
	bool Load(MemStream &s, GridState &st0);       // 0x4efea0 (st0 = the puzzle's state record 0)
	bool Save(MemStream &s, GridState &st0, int centreAngle);   // 0x4f0020 (centreAngle = the live board's centre angle)
	unsigned Size() const;                   // 0x4f01b0
};
// LoadFile's tag scan 0x4ef390: the offset of "Zero" (0x6f72655a) in buf, -1 when not found (the last 4 bytes are not looked at)
long FindZeroTag(const uint8_t *buf, size_t len);

// ---------------------------------------------------------------- the board's shared raster state (RotoBoard.h; TU 110 / 111 globals)
struct Edge { int16_t n = 0; int16_t v[4] = {0, 0, 0, 0}; void AddX(int16_t x); };   // 0x4f31c0
struct Raster {
	// the circle mask g_005d1d48 (1000 ints: 500 rows x {lo, hi}) and the edge table g_005d2ce8 (500 rows) as the exe's .bss
	// lays them out: one block (mask row 250 reads the first 8 bytes of the edge table; edge row 500 reads the 10 zero bytes after it)
	uint8_t mem[4000 + 5000 + 16] = {};
	int minRow = 500, maxRow = -500;         // g_005d1d34, g_005d1d28
	double m00 = 1.0, m01 = 0.0, m10 = 0.0, m11 = 1.0;   // g_005b2648, g_005d1d08, g_005d1d10, g_005b2650
	int picX = 250, picY = 250;              // g_005b2658 / g_005b265c: the picture centre
	int bpp = 0;                             // g_005d1d18 bytes per pixel of the picture
	bool invert = false;                     // g_005d1d20 is an inverting copier (DrawDisc of the win flash)
	int MaskLo(int row) const;               // CIRCLE_MASK[row][0]
	int MaskHi(int row) const;
	void SetMask(int row, int lo, int hi);
	Edge GetEdge(int index) const;           // g_005d2ce8[index] (index 500 = the bytes after the table)
	void PutEdge(int index, const Edge &e);
};
Raster &R();
double CosDeg(double deg);                                    // 0x4f3240
double SinDeg(double deg);                                    // 0x4f3260
void PolarToXY(int r, int *out, double ang);                  // 0x4f3280
void XYToPolar(int x, int y, int *rad, int *ang);             // 0x4f32e0
void ClearEdges();                                            // 0x4f3370
void ScanArc(int r, int a0, int a1);                          // 0x4f33a0
void AddPoint(int row, int v);                                // 0x4f3570
void ScanLine(const int *p1, const int *p2);                  // 0x4f35b0 (equivalent row)
void DrawArc(Surface *dc, uint32_t color, int r, int a0, int a1);   // 0x4f37a0
void DrawLine(Surface *dc, uint32_t color, const int *a, const int *b);   // 0x4f39b0 (equivalent row)
void BuildCircleMask(int r);                                  // 0x4f3bb0
void ClipSpan(int row, int *lo, int *hi);                     // 0x4f2450

// ---------------------------------------------------------------- the sections (TU 110)
class RotascopeObject;
class CSection {   // vtable 0x58c1a4 (3 pure slots)
public:
	virtual ~CSection() = default;           // PORT: no destructor slot in the exe (deleted through the derived type)
	virtual bool IsHome() = 0;               // slot 0
	virtual void Fill(Surface *surf) = 0;    // slot 1
	virtual void DrawOutline(Surface *dc) = 0;   // slot 2
	void SetContent(CSection *piece, bool redraw);   // 0x4f2370
	CSection *GetContent() const { return m_pContent; }   // 0x511370
	void CopySpanEmpty(Surface *dst, int row, int x0, int x1);    // 0x4f23b0
	void CopySpanHome(Surface *dst, int row, int x0, int x1);     // 0x4f2480
	void CopySpanRotated(Surface *dst, int row, int x0, int x1);  // 0x4f2530
	CSection *m_pContent = nullptr;          // +4
};
class CRingSection : public CSection {   // vtable 0x58c1b4, 0x38 bytes
public:
	CRingSection(int a0, int a1, int r0, int r1);    // 0x4f2630
	bool IsHome() override { return m_pContent == this; }   // 0x4f2670
	void Fill(Surface *surf) override;       // 0x4f2680
	void DrawOutline(Surface *dc) override;  // 0x4f2970
	void GetStart(int *a0, int *r0) const { *a0 = m_nA0; *r0 = m_nR0; }   // 0x4f2a10
	void GetBounds(int *a0, int *a1, int *r0, int *r1) const { *a0 = m_nA0; *a1 = m_nA1; *r0 = m_nR0; *r1 = m_nR1; }   // 0x4f2a30
	void SetBounds(int a0, int a1, int r0, int r1);   // 0x4f2a60
	void ComputeCorners();                   // 0x4f2a90
	int m_nA0, m_nR0, m_nA1, m_nR1;          // +8 .. +0x14
	int m_pts[4][2] = {};                    // +0x18 polar(r0,a0), polar(r0,a1), polar(r1,a0), polar(r1,a1)
};
class CCenterSection : public CSection {   // vtable 0x58c1c4, 0x10 bytes
public:
	explicit CCenterSection(int r) : m_nRadius(r) {}   // 0x4f2af0
	bool IsHome() override { return m_pContent == nullptr; }   // 0x4f2b30
	void Fill(Surface *surf) override;       // 0x4f2b40
	void DrawOutline(Surface *dc) override;  // 0x4f2e20
	virtual void DrawDisc(Surface *dc, bool invert);   // slot 3, 0x4f2ca0 (equivalent row)
	void SetAngle(int deg) { m_nAngle = deg; }         // 0x4f2b20
	void CopySpanPolarWarp(Surface *dst, int row, int x0, int x1);   // 0x4f2e90
	int m_nRadius;                           // +8
	int m_nAngle = 0;                        // +0xc
};

// ---------------------------------------------------------------- CRingBoard (no vtable, 0x17c bytes; TU 109)
struct RingConfig { int nSectors, nStartAngle, nRadii; double ratio; int r[8]; };   // g_005b2630[3] (r[] written by the board)
struct RingMove { int16_t row, col, key, row2, col2; };                              // g_005b263c[3] (end: col == -1)
RingConfig *Config(int i);
const RingMove *Moves(int i);

class RingBoard {
public:
	RingBoard();                             // 0x4f0a00 (equivalent row)
	~RingBoard();                            // 0x4f0c70
	void ResetAnimation() { m_flashCount = 6; m_flashTick = 0; }   // 0x4f0cc0
	void SetPictureGeometry(Surface *pic);   // 0x4f0ce0
	bool OnClick(int *pt);                   // 0x4f0d30 (pt changed in place to centre-relative)
	bool AutoStep();                         // 0x4f0f00
	int SendHome(int *pt);                   // 0x4f0ff0
	bool OnKey(int vk);                      // 0x4f1140
	void Tick();                             // 0x4f1310
	void DrawCentreFlash(bool invert);       // 0x4f1680
	void DrawAll();                          // 0x4f16d0
	bool IsSolved();                         // 0x4f1780
	void GetState(GridState *s);             // 0x4f18d0
	void SetState(const GridState *s);       // 0x4f1980
	void ResetToSolved();                    // 0x4f1a60
	void MoveCentre();                       // 0x4f1ac0
	void MoveRing(int a, int b);             // 0x4f1b80
	void UpdateCentreAngle(int a, int b);    // 0x4f1d70
	void FindSection(CSection *o, uint8_t *r, uint8_t *c);   // 0x4f1db0
	void SwapPieces(CSection *a, CSection *b);   // 0x4f1e10
	void UpdateSelection();                  // 0x4f1e50
	void StartMoveAnimation(CSection *a, CSection *b);   // 0x4f1ed0
	void SetSwapMode(bool on) { m_pending = nullptr; m_swapMode = on; ResetAnimation(); }   // 0x4f2130
	bool IsPending(const CSection *s) const { return m_pending == s; }   // 0x4f2150
	int PrevSector(int c) const { int t = c - 1; if (t < 0) t = m_cfg->nSectors - 1; return t; }
	// hit test shared by OnClick / SendHome: ring index (0 = centre) and sector of a centre-relative point
	void HitTest(int x, int y, int *ri, int *sec);
	uint32_t m_flags = 3;                    // +4: 1 outlines, 2 animate, 4 a move animation runs
	RingConfig *m_cfg = nullptr;             // +8
	CRingSection *m_cells[64] = {};          // +0xc [row * 8 + col]
	CCenterSection *m_centre = nullptr;      // +0x10c
	int m_selRow = -1, m_selCol = 0;         // +0x110 the empty slot
	CRingSection m_moving{0, 0, 0, 0};       // +0x118
	CRingSection *m_from = nullptr, *m_to = nullptr;   // +0x150 / +0x154 (0 = the centre)
	int m_frames = 0, m_dA = 0, m_dR0 = 0, m_dR1 = 0;  // +0x158 ..
	int m_angle = 0;                         // +0x168
	int m_flashCount = 6, m_flashTick = 0;   // +0x16c / +0x170
	CSection *m_pending = nullptr;           // +0x174
	bool m_swapMode = false;                 // +0x178
};

// ---------------------------------------------------------------- CRotoscopeObject (vtable 0x58b854, 28 slots; TU 105)
class RotascopeObject : public CBasePuzzle {
public:
	RotascopeObject(CRubikNotify *host, Directory *dirPuzzle, Directory *dirType);   // 0x4ed8b0
	~RotascopeObject() override;             // 0x4ed9f0 (slot 3 = 0x4ed9d0)
	void Teardown() override;
	pbwin::HWND Start(pbwin::HINSTANCE inst, pbwin::HWND parent) override;   // slot 7, 0x4edb90
	bool Tick(double dt) override;           // slot 9, 0x4ee750
	pbwin::LRESULT HandleMsg(pbwin::HWND h, pbwin::UINT msg, pbwin::WPARAM wp, pbwin::LPARAM lp) override;   // slot 10, 0x4ee0d0
	void OnPause() override;                 // slot 12, 0x4ee8f0
	void OnResume() override;                // slot 13, 0x4eebe0
	void OnToggle(int id, bool on) override; // slot 21, 0x4ee680
	void AutoSolve() override;               // slot 22, 0x4eeea0
	void ShowHint(bool on) override;         // slot 25, 0x4eef00
	bool SaveState(Directory *dir) override; // slot 26, 0x4eeff0
	bool Restart() override;                 // slot 27, 0x4ef010
	bool LoadBoard();                        // 0x4ef050
	void RedrawBoard();                      // 0x4ef0d0
	void PlaySoundId(int id);                // 0x4ef110
	void PaintPicture(bool full);            // 0x4ef120
	void ResetBoardToSolved();               // 0x4ef290
	void RestoreBoard(int kind);             // 0x4ef2b0
	void CaptureBoard(int kind);             // 0x4ef310
	Surface *GetSurface(int i) { return &m_surf[i]; }     // 0x4ef360
	GridState *State(int i) { return &m_states[i]; }      // 0x4ef370
	bool LoadFile(const std::string &name);  // 0x4ef390
	bool ParseRecord(const std::vector<uint8_t> &bytes);  // LoadFile's part after the file read (tag scan + CPuzzle::Load)
	bool SaveStateTo(const std::string &name, Directory *dir);   // 0x4ef630
	bool CreateRootPanel();                  // 0x4ef790
	bool CreateSurfaces();                   // 0x4ef890 (equivalent row)
	bool RegisterSounds();                   // 0x4efa30
	void UnregisterSounds();                 // 0x4efb50
	bool DecodePicture();                    // 0x4efb80
	void AdvanceTutorial(int n);             // 0x4efbc0
	Surface *Background() { return &panel->m_back; }

	pbwin::HCURSOR m_cursors[2] = {};        // +0x154
	std::unique_ptr<CMainPanel> panel;       // +0x15c
	Surface m_surf[2];                       // +0x160 0 = picture, 1 = 540 x 540 background snapshot
	std::unique_ptr<RingBoard> brd;          // +0x168
	PuzzleRecord puz;                        // +0x16c
	GridState m_states[3];                   // +0x2b0
	pbwin::RECT m_update{0, 0, 0x28a, 0x21c};// +0x460
	uint32_t m_flags = 0;                    // +0x474: 1 / 8 snapshot taken, 0x20 tutorial, 0x100 / 0x1000 solved (flash), 0x200 moved, 0x2000 flash done
	bool m_started = false;                  // +0x478
	bool m_paused = false;                   // +0x479
	bool m_hintWait = false;                 // +0x47a
	int m_tipStep = -1;                      // +0x47c
	// the board centre in the window (g_0058b848 / 4c and the copies of TU 109 / 110 / 111: all (320, 269))
	static constexpr int kCX = 320, kCY = 269;
};
RotascopeObject *Live();                     // g_005d1c94
extern char g_winReported;                   // g_005d1c90
extern double g_tickAcc;                     // g_005d1c98

} // namespace rota
} // namespace pb
#endif
