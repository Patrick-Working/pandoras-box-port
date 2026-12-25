// pb/findfill.h -- milestone M29 (engineer PORT-FF): THE FIND AND FILL PUZZLE (type 11 "F&F"), the exe's CFindNFillObject
// (src_tu/tu058_findnfill.cpp TU 58; vtable 0x589bd4) with its collage CCollage (tu060 TU 60), the reveal CSolution (tu061 TU 61), the
// region map CVennMap (tu062 TU 62, GetRegionMask tu059), the target outline CContour (tu063 TU 63; the part of CChains its HitTest reads),
// CTray (tu064 TU 64), CTarget (tu065 / tu066 TU 65 / 66).
// AS TEXT FIRST (docs/PORT_M29.md): the file, the grid and its rules (fill, the tiny regions, the win test, the reveal and RemoveTarget),
// every input, the view clock, Restart, Pause, Hint, Free Puzzle, SaveState / Load, the lesson are ported from the exe's code; M34
// (engineer PORT-FF2, docs/PORT_M34.md): THE DRAWING too (Redraw, the trays, the canvas in its three views, the outlines, the reveal,
// the photo, the tray scroll arrows CScrButton), with the measured Windows 98 line rule (findfill.cpp PolylineInto).
// FLOAT RULE (docs/X87.md; the dump's `fpu: cw 023f`: the main thread runs the x87 at 53 bits): every float expression of the type is
// in double (the members are doubles); x87 at 53 bits = IEEE double for these sums and products (no fused multiply-add: none of these
// files is built with FMA); every (int) of the exe is __ftol 0x535f0c = a 64-bit truncation whose low dword is the int (NaN: 0) (FtoL).
// sin / cos / sqrt / acos are the exe's inline fsin / fcos / fsqrt and the CRT's acos: here the C library's (named per function).
#ifndef PB_FINDFILL_H
#define PB_FINDFILL_H

#include "pb/puzzle.h"

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace pb {
namespace ff {

int FtoL(double v);                                  // __ftol 0x535f0c (64-bit truncation, its low dword; NaN: 0)

// the exe's data the rules read (read from bin/PANDORA.EUL's .data at run time, never copied: LoadExeData)
struct ExeData {
	bool ok = false;
	uint32_t hintColours[12] = {};                   // g_00589d18 the outline colours a hint gives (CFindNFillObject::OnMouse)
	uint8_t specialOn = 0;                           // g_005adb20 (RemoveTarget: a removed cell's tiny flag cleared when set)
	uint16_t special = 0;                            // g_005adb22 (CVennMap::Render only)
	// M34 (PORT-FF2, the drawing): read the same way
	uint8_t drawOutlines = 0;                        // g_005adadc (CCollage::Render 0x49a8e0: the targets' outlines drawn into the canvas)
	uint32_t flyColour = 0;                          // g_00589e48 (CSolution::Draw 0x49b9b0: the turning outline's colour)
	int32_t flyPen = 0;                              // g_00589e18 (its pen width)
};
const ExeData &Data();
bool LoadExeData(const std::string &exePath);       // PE sections of the file; false when unreadable (Data().ok stays false)

// ---------------------------------------------------------------- CVennMap (the region / fill map; cells: bits 4-15 the targets,
// 0-2 the fill (1..4 the colours; 6 / 7 only inside FlagSmallRegions), 3 tiny)
constexpr unsigned kFill = 7, kTiny = 8, kRegion = 0xfffffff0u;   // g_00589de8 / g_00589dec / g_00589df0 (cell masks: format constants)
struct Seg { size_t p; int x, y; uint16_t z; };      // VennSeg (12 bytes in the exe): the cell index instead of the pointer
struct VennMap {
	std::vector<uint16_t> cells;                     // +0x0c (w * h)
	int w = 0, h = 0;                                // +0x10 / +0x14
	std::vector<Seg> stack;                          // +0x04 m_stack (PORT: grows; the exe's block holds 4096 entries: maxDepth says how deep)
	size_t maxDepth = 0;
	int Count() const { return w * h; }
	unsigned RegionAt(int x, int y) const { return (y < h && x < w) ? (cells[(size_t)(w * y + x)] & kRegion) : 0; }   // VennGrid::RegionAt
	bool Resize(int nw, int nh);                     // 0x49cf10
	int ClearFills();                                // 0x49c680
	int FloodFill(int x, int y, unsigned val);       // 0x49c6b0 (WITH the original's row-0 defect)
	bool RemoveTarget(unsigned n);                   // 0x49cb40 (WITH the w - 1 quirk)
	int GetSolvedMask();                             // 0x49cec0
	void CollectFillMasks(unsigned *andA, unsigned *orA);   // 0x49cf50
	void FlagSmallRegions();                         // 0x49cff0
	unsigned GetRegionMask(int x, int y) const;      // 0x497ba0 (signed compares only, as the exe)
	void Push(size_t p, int x, int y, uint16_t z = 0) { stack.push_back(Seg{p, x, y, z}); if (stack.size() > maxDepth) maxDepth = stack.size(); }
	// M34: 0x49c500 (the six 128-line pattern rows of patterns.jpg at 16 bit: the constructor 0x49c2f0's m_rows) into dst (16 bit)
	void Render(Surface &dst, bool flag, const Surface &patterns) const;
};

// ---------------------------------------------------------------- CContour (+ the CChains part its HitTest reads)
struct Span { double lo = 0, hi = 0; };              // DSpan
struct Chain {                                       // VB (tree B): one chain record
	int n = 0;
	double px = 0, py = 0;
	Rect bb;
	std::vector<std::pair<int, int>> steps;          // ChainStep {len, dir}
};
struct Contour {
	std::map<uint32_t, std::map<int, std::vector<Span>>> a;   // MA (tree A): the rows of each region (keyed by the region key)
	std::map<uint32_t, Chain> b;                     // MB (tree B)
	int originX = 0, originY = 0;                    // +0x24 PbPoint
	double scale = 1.0, angle = 0.0;                 // +0x30 / +0x38
	int GetKeyAt(int idx) const;                     // 0x570cb0 (CChains::GetKeyAt over tree B)
	int ChainsHitTest(const double *pos);            // 0x572720 (CChains::HitTest; its row lookup 0x572790 inserts a missing region like operator[])
	bool HitTest(int x, int y);                      // 0x49d5c0
	// M34: CContour::DrawOutline 0x49d540 (pos = origin x sc + pt, the scale x sc, the angle) -> COutline::DrawOutline 0x570d00
	void DrawOutline(Surface &dst, int ptx, int pty, double sc, uint32_t colour, std::vector<std::pair<int, int>> *points = nullptr) const;
};
// M34: COutline / CChains::DrawOutline 0x570d00 (rotated and scaled; with scale 1.0 and angle 0.0 the plain walk 0x5710a0): chain `key`'s
// steps from pos as one Polyline (pen PS_SOLID width `pen`, colour) into dst. `points` (when not null) receives the Polyline's points.
void ChainOutline(const Contour &c, double posx, double posy, uint32_t key, uint32_t colour, Surface &dst, int pen, double scale,
	double angle, std::vector<std::pair<int, int>> *points = nullptr);

struct Tray;
struct Target {                                      // CTarget 0x68
	Tray *owner = nullptr;                           // +4
	Surface pic;                                     // +8 CStreamableDIB (its pixels: only the drawing reads them)
	Contour contour;                                 // +0x18
	std::string name = "Unnamed Object";             // +0x58
	uint8_t found = 0;                               // +0x60 TFlags<uchar> (bit 0: found)
	uint32_t colour = 0xffffff;                      // +0x64 (not in the file)
	void DrawOutline(Surface &dst, int ptx, int pty, double sc, uint32_t colour,
		std::vector<std::pair<int, int>> *points = nullptr) const;   // M34: 0x4a0080 (nothing for a found target)
};
struct Tray {                                        // CTray 0x34
	uint8_t hot = 0;                                 // +4
	Surface strip;                                   // +8
	int posX = 0, posY = 0;                          // +0x14
	std::vector<std::unique_ptr<Target>> targets;    // +0x1c
	std::string photo, mask;                         // +0x2c / +0x30
	bool HasUnfoundTarget() const;                   // 0x49faa0
	void Draw(Surface &dst, Surface &frame);         // M34: 0x49f740 (frame = the puzzle's m_art[2], tray2.bmp)
	bool DrawOriginalPhoto(Surface &dst, Directory *dir);   // M34: 0x49faf0
};

// M34: CScrButton (src_tu/tu038_scrbutton.cpp TU 38; vtable 0x5895f8): the bitmap push button drawn into the puzzle's back buffer; here
// only the two tray arrows of CCollage::Load 0x499ff0 use it (type 1, no caption, no group)
struct ScrButton {
	pbwin::HWND hwnd = nullptr;                      // +0x04
	Surface surf;                                    // +0x08 (shares the back buffer's pixels)
	pbwin::RECT rc{};                                // +0x18
	Directory *dir = nullptr;                        // +0x28
	std::string names[5];                            // +0x2c BtnText's image names
	int type = 1;                                    // +0x48
	Surface img[5], mask[5];                         // +0x4c / +0x74
	void (*cb)(void *) = nullptr;                    // +0xa0
	void *cbArg = nullptr;                           // +0xa4
	uint8_t hover = 0, pressed = 0, checked = 0, lit = 0, down = 0;   // +0xa8 .. +0xac
	bool Load();                                     // 0x4710a0
	void Draw();                                     // 0x470e70 (its argument is unused)
	pbwin::LRESULT WndProc(pbwin::HWND h, pbwin::UINT msg, pbwin::WPARAM wp, pbwin::LPARAM lp);   // 0x470bb0
	void OnEnter();                                  // 0x470e30
	void OnLeave();                                  // 0x470e50
	void OnClick() { if (cb) cb(cbArg); }            // 0x470b90
};

class FindFillObject;
struct Collage;

// ---------------------------------------------------------------- CSolution (the reveal, 0x60 bytes)
struct Solution {
	Solution(Collage *c, VennMap *grid, unsigned mask, FindFillObject *owner);   // 0x49b8b0
	Target *target = nullptr;                        // +0x08
	Tray *tray = nullptr;                            // +0x0c
	Collage *collage;                                // +0x10
	VennMap *grid;                                   // +0x14
	unsigned mask;                                   // +0x18
	const void *flyContour = nullptr;                // +0x20 m_fly.m_contour (CITY1: zeroed by 0x49b8b0, set by NextTarget 0x49c010 at 0x49c0eb)
	int index = 0, state = 0;                        // +0x24 / +0x28
	int curX = 0, curY = 0, fromX = 0, fromY = 0, toX = 0, toY = 0;   // +0x2c / +0x34 / +0x3c
	// +0x48 / +0x50 / +0x58: NEVER SET by the constructor (0x49b8b0 zeroes +0x1c .. +0x40 only): the exe's operator new block as the
	// heap hands it out (the `pz` lines show them: MEASURED in ff_solve1 the scale of a new reveal reads 0, 0, 0.25, 0.26 for the four
	// reveals: heap leftovers, not state). PORT: 0. The rules never read them before state 0 / NextTarget writes them.
	double angle = 0, scale = 0, timer = 0;
	FindFillObject *owner;
	bool Tick(double dt);                            // 0x49bc00
	bool NextTarget();                               // 0x49c010
	void Draw(Surface &dst);                         // M34: 0x49b9b0
};

// ---------------------------------------------------------------- CCollage (0x68 bytes)
struct Collage {
	std::vector<std::unique_ptr<Tray>> trays;        // +0x34
	VennMap grid;                                    // +0x14
	int workW = 500, workH = 500;                    // +0x0c m_work's size (Create 0x47df70 of the grid's size, 16 bit; 0 when it failed)
	Surface work;                                    // M34: +0x0c m_work itself (the rendered grid; its size is workW x workH)
	std::unique_ptr<ScrButton> scrollUp, scrollDown; // M34: +0x04 / +0x08 the tray arrows (only with more than four trays)
	void Render(Surface &dst, FindFillObject *o);    // M34: 0x49a8e0 (o: the puzzle, g_005bb648: its flags and patterns)
	void RenderFlat(Surface &dst, int x, int y, int w, int h);   // M34: 0x49b120
	void RenderBall(Surface &dst, int x, int y);     // M34: 0x49b150
	void RenderCylinder(Surface &dst, int x, int y); // M34: 0x49afb0
	void DrawScrollButtons();                        // M34: 0x49b2e0 (g_005bb6d0 clear: both arrows' Draw)
	void ShowScrollButtons(bool hide);               // M34: 0x49b690 (only `false` acts: the arrows loaded again)
	double viewSpeed = 0, viewAngle = 0;             // +0x48 / +0x50
	int mode = 0, size = 500;                        // +0x58 / +0x5c
	int firstTray = 0;                               // +0x60
	bool dirty = false;                              // +0x64
	bool Load(const std::vector<uint8_t> &b, size_t &at, FindFillObject *owner);   // 0x499ff0 (the bytes: the exe's CMemStream)
	std::vector<uint8_t> SaveBytes() const;          // 0x49a760 (+ Size 0x49a880)
	int CountTargets() const;                        // 0x49ad00
	void GetViewRect(pbwin::RECT *r) const;          // 0x49ad50
	bool ScreenToGrid(int &x, int &y) const;         // 0x49adc0 (the point is changed as the exe changes it, also when false)
	void ScrollTrays(int d);                         // 0x49b2a0
	void FillRegion(int x, int y, int tool);         // 0x49b6e0
	Target *TargetAt(int k, Tray **tray = nullptr);  // target k counted over the trays in order (the cells' bit 4 + k)
};

// the view's mapping of the hook (th_ffunproj / th_ffproj, docs/EVENT_LOG_V9_DRAFT.md 1.3): puzzle-window point <-> grid cell
bool HookUnproj(const Collage &c, int px, int py, int &gx, int &gy);
bool HookProj(const Collage &c, int gx, int gy, int &px, int &py);
// th_ffdepth (chamfer 3-4 inside each region) and th_ffpick (the deepest non-tiny cell of target t whose fill is not avoid; -1 any)
std::vector<uint16_t> HookDepth(const VennMap &g);
bool HookPick(const VennMap &g, int t, int avoid, int &gx, int &gy, int &depth);

// ---------------------------------------------------------------- CFindNFillObject (vtable 0x589bd4, 0x1b8 bytes)
class FindFillObject : public CBasePuzzle {
public:
	FindFillObject(CRubikNotify *host, Directory *dirPuzzle, Directory *dirType);   // 0x495200
	~FindFillObject() override;                                                     // 0x4952f0
	void Teardown() override;
	pbwin::HWND Start(pbwin::HINSTANCE inst, pbwin::HWND parent) override;          // 7: 0x4953f0
	bool Tick(double dt) override;                                                 // 9: 0x495620
	pbwin::LRESULT HandleMsg(pbwin::HWND h, pbwin::UINT msg, pbwin::WPARAM wp, pbwin::LPARAM lp) override;   // 10: 0x495820
	void OnPause() override;                                                       // 12: 0x495960
	void OnResume() override;                                                      // 13: 0x495a60
	void OnToggle(int id, bool on) override;                                       // 21: 0x495c10
	void AutoSolve() override;                                                     // 22: 0x495e40
	void ShowHint(bool on) override;                                               // 25: 0x495e90
	bool SaveState(Directory *dir) override;                                       // 26: 0x495fd0
	bool Restart() override;                                                       // 27: 0x496040

	void Redraw(int mode);                     // 0x4960d0
	bool LoadPuzzleFile(const std::string &name);   // 0x496230
	bool CreateToolButtons();                  // 0x496490
	void DestroyToolButtons();                 // 0x4966e0
	bool LoadSounds();                         // 0x496710
	void UnloadSounds();                       // 0x4967b0
	bool LoadArt();                            // 0x4967d0
	bool UpdateCursor(int hit, int msg);       // 0x4969a0
	bool OnKeyDown(int key, int flags);        // 0x496b10
	bool OnMouse(pbwin::UINT msg, int x, int y, int flags);   // 0x496bc0
	bool OnPaint(pbwin::HWND h);               // 0x497140
	void DrawTrays(Surface &dst);              // M34: 0x497220
	void AdvanceLesson(int ev);                // 0x497290
	bool AllTargetsFound();                    // 0x497370
	void OnSolved();                           // 0x497710
	int CollageOnMouse(pbwin::UINT msg, pbwin::WPARAM wp, pbwin::LPARAM lp);   // CCollage::OnMouse 0x49b330 (M34: with the scroll arrows)
	void ReplaceSolution(Solution *n);         // `if (n != m_solution) { delete m_solution; m_solution = n; UpdateCursor(0, 0); }`

	// PAN1, the port's own (the WIDE view's button Undo; the exe has nothing of it): what each fill, erase and Clear All of this puzzle has changed in
	// the grid. A found picture, Restart and a load begin anew, so no step ever meets other regions than its own. Nothing is kept unless g_keepUndo
	struct Before { std::vector<std::pair<uint32_t, uint32_t>> runs; std::vector<uint16_t> was; };   // {first cell, how many}
	std::vector<Before> m_before;
	std::vector<uint16_t> BeforeFill() const;  // the grid as it is (empty: nothing is kept)
	void Remember(const std::vector<uint16_t> &was);
	bool CanTakeBack() const { return !m_before.empty() && m_collage && !m_solution && !m_finished && !(m_flags & 0x18); }
	bool TakeBack();                           // one step; the tool, the clock, the lesson's step and the hint stay as they are

	bool m_finished = false;                   // +0x154
	Surface m_art[3];                          // +0x158 patterns.jpg, 301.bmp / 301f.bmp, tray2.bmp (only the drawing reads them)
	std::unique_ptr<Solution> m_solution;      // +0x164
	std::unique_ptr<Collage> m_collage;        // +0x168
	uint32_t m_flags = 0;                      // +0x170 bit 0 started, 1 debug (0), 3 paused, 4 all found, 5 sound, 6 lesson, 7 hint armed
	int m_tool = 0;                            // +0x174
	int m_lessonStep = 0;                      // +0x178
	int m_cursorId = 0;                        // +0x17c
};
constexpr int kTraysWidth = 0xb9;               // PAN1: the pictures to look for stand left of it, the picture begins there
FindFillObject *Live();                        // the open puzzle when it is a Find and Fill puzzle (g_005bb648)
extern bool g_keepUndo;                        // PAN1: set by the WIDE view's housing, never in ORIGINAL
extern int g_undoPlant;                        // tests only: 1 a found picture can be undone, 2 Restart keeps the steps, 3 Clear All is no step, 4 the tool changes
// TU 58's globals: g_005bb650 the view clock, g_005bb658 the next hint colour index (no Restart, no new puzzle resets it)
double &ViewClock();
int &HintColour();

// the hook's texts (build/REF27/hook/testhook.cpp th_ffstate / th_dumpfindfill; docs/EVENT_LOG_V9_DRAFT.md 1.1 / 1.2)
std::string HookStateText(FindFillObject &o, bool withOrigin = false);
std::string HookDumpText(FindFillObject &o);

} // namespace ff
} // namespace pb
#endif
