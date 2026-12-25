// pb/jessestrips.h -- milestone M31 (engineer PORT-JS): THE JESSE'S STRIPS PUZZLE (type 6 "JES", frame screen 8000), the exe's
// CJesseStripsObject (src_tu/tu078_jessestrips.cpp TU 78, tu079_jessestrips2.cpp TU 79; vtable 0x58a09c; src_tu/include/CJesseStripsObject.h).
// AS TEXT FIRST (docs/PORT_M31.md): the board (puzzle.jes, the picture's size in cells, CenterBoard, the five trays, the cell stacks) and
// every rule (select / add / deselect / the pending single click, the drag in whole cells and its clamp, the drop on a tab, the tab-hover
// window timer 8999, the rubber band, turning, the automatic placing, the win, Restart, Pause, Hint, Free Puzzle, the lesson, SaveState)
// are ported from the exe's code with every address named. THE DRAWING (milestone M35, engineer PORT-JS2, docs/PORT_M35.md) is the
// exe's too: the trays' tints, Grey / AddColor, the turned cells (RotBlt), the shadow tiles, the selection's and the hover's frames, the
// grid overlay, the rubber band's frame, the drag's offscreen copy and dirty region, the win's five tinted pictures (M31's stand-ins gone).
// FLOAT RULE (docs/X87.md): the type has ONE float expression, RotatePiece 0x4b5d10's (int)(0.5 - (unsigned)len * 0.5) (the double
// g_00589780, x87 fild / fmul / fsubr at 53 bits, __ftol truncation toward zero): computed in double here; every value is exact (a half
// of an integer below 2^32), so the result is -((len - 1) >> 1) for len >= 1. Checked against the exe's own RotatePiece in the emulator.
#ifndef PB_JESSESTRIPS_H
#define PB_JESSESTRIPS_H

#include "pb/puzzle.h"
#include "pb/region.h"

#include <cstdint>
#include <set>
#include <string>
#include <vector>

namespace pb {
namespace js {

struct Cell { int x = 0, y = 0; };            // JsCell (column, row); s_noCell = -1,-1
struct Piece {                                // JsPiece (0x3c bytes in the exe; here by fields)
	Cell pos;                                 // +0x00 the cell of its first square
	int kind = 0;                             // +0x08 0 / 2 horizontal, 1 / 3 vertical
	Cell savePos;                             // +0x0c
	int saveKind = 0;                         // +0x14
	Cell targetPos;                           // +0x18
	int targetDir = 0;                        // +0x20
	uint8_t placed = 0;                       // +0x24
	int length = 0;                           // +0x28 cells
	int src[4] = {0, 0, 0, 0};                // +0x2c the source rectangle in the picture (l, t, r, b)
};

// puzzle.jes as LoadPuzzleFile 0x4b6e30 reads it (explicit sizes, little endian): the header's two dwords (the file's size and its
// format version: 1 = the positions are picture cells, CenterBoard(1) shifts them by half the margins), the cell size and three unused
// ints, cols, rows, the piece count, the tray shown, the grid-overlay byte, two zero-ended names (read from a 0x202-byte window), the
// five tray counts and ids, the pieces (57 bytes each), the picture's cells (count, then x, y pairs)
struct FileData {
	uint32_t size = 0, version = 0;
	int cell = 0, v44 = 0, v48 = 0, v4c = 0, cols = 0, rows = 0, count = 0, tray = 0;
	uint8_t grid = 0;
	std::string fileName, pictureName;
	std::vector<uint32_t> trays[5];
	std::vector<Piece> pieces;
	std::vector<Cell> cells;
};
// false when the bytes end early (PORT: the exe read past the end)
bool ParsePuzzleFile(const std::vector<uint8_t> &b, FileData &d);

// the exe's tables the rules read, READ FROM bin/PANDORA.EUL's .data at run time (nothing copied into the port): g_005ae010 (the next
// kind per turn direction, RotatePiece) and g_005ae030 (the lesson's next state per state and event, CoachEvent). false = not readable
struct ExeTables {
	bool ok = false;
	int nextKind[2][4] = {};                  // g_005ae010
	int lesson[10][10] = {};                  // g_005ae030
	// M35 (PORT-JS2): the drawing's tables, read the same way (JsTint = {int v; uchar r, g, b, pad}: AddColor's value and its three
	// add / subtract flags)
	struct Tint { uint32_t v = 0; uint8_t r = 0, g = 0, b = 0; };
	Tint pieceTint[5];                        // g_005adf80 (DrawPiece, DrawFinishedPicture, DrawRotatedPiece, WinSequence; per tray)
	Tint backTint[5];                         // g_005adfa8 (RedrawBackground: the unplaced pieces' places on the background, per tray)
	int rotDeg[16] = {};                      // g_005adfd0 (RotationDegrees 0x4b48c0: [dir + kind * 4])
};
const ExeTables &Tables();                     // read once (the string tables' PANDORA.EUL)
void SetTablesForTest(const ExeTables &t);     // the test program's own copy (read from the exe file it is given)
bool ReadExeTables(const std::vector<uint8_t> &image, ExeTables &t);   // from a PE image of the exe

extern bool g_solved;                          // g_005ae1c0 (TU 79): WinSequence sets it, InitPuzzle / Restart clear it

// ---------------------------------------------------------------- CJesseStripsObject (vtable 0x58a09c, 0x283c4 bytes)
class JesseStripsObject : public CBasePuzzle {
public:
	JesseStripsObject(CRubikNotify *host, Directory *dirPuzzle, Directory *dirType);   // 0x4af7e0
	~JesseStripsObject() override;                                                     // 0x4afbe0 (Cleanup 0x4b2ec0)
	void Teardown() override;
	pbwin::HWND Start(pbwin::HINSTANCE inst, pbwin::HWND parent) override;             // 7: 0x4b0370
	bool Tick(double dt) override;                                                    // 9: 0x4b33a0
	pbwin::LRESULT HandleMsg(pbwin::HWND h, pbwin::UINT msg, pbwin::WPARAM wp, pbwin::LPARAM lp) override;   // 10: 0x4b04a0
	void OnPause() override;                                                          // 12: 0x4afe90
	void OnResume() override;                                                         // 13: 0x4b0060
	void OnButton(int id) override;                                                   // 20: 0x4b0330 (the Rotate button 0x231f)
	void AutoSolve() override;                                                        // 22: 0x4b0290
	void ShowHint(bool on) override;                                                  // 25: 0x4b8080
	bool SaveState(Directory *dir) override;                                          // 26: 0x4b7600 SavePuzzleFile
	bool Restart() override;                                                          // 27: 0x4b3000

	bool InitPuzzle();                         // 0x4b1bd0
	void Cleanup();                            // 0x4b2ec0
	bool SelectTray(int idx, int arg);         // 0x4b3090
	bool UpdateTabHover(int x, int y);         // 0x4b3540
	bool UpdatePieceHover(pbwin::POINT pt);    // 0x4b35b0
	int TabAtPoint(int x, int y);              // 0x4b3830
	void DrawTabNormal(int tab);               // 0x4b3b40 (drawing)
	void CenterBoard(bool shift);              // 0x4b3df0
	void RedrawBackground(int tray);           // 0x4b3f40 (drawing: M35 the trays' tints)
	void DrawFinishedPicture();                // 0x4b4070 (drawing: M35 Grey / AddColor)
	void RedrawTray(int tray, int keep);       // 0x4b4330 (drawing)
	void DrawShadowsAndPieces();               // 0x4b4410 (M35)
	void DrawPieceShadow(int idx);             // 0x4b45a0 (M35)
	void DrawSelection();                      // 0x4b4670 (M35)
	void DrawPiece(unsigned idx);              // 0x4b47a0 (drawing: M35 tinted, turned through DrawRotatedPiece)
	int RotationDegrees(int kind, int dir) const;   // 0x4b48c0 (M35)
	void DrawGridOverlay();                    // 0x4b48e0 (M35)
	void ToggleGridOverlay();                  // 0x4b4a50
	void BlitFinishedPicture(bool flag);       // 0x4b4a70 (drawing)
	void DrawPieceFrame(pbwin::HDC dc, int idx);   // 0x4b4b70 (M35)
	void HighlightPiece(int idx, bool on);     // 0x4b4c30 (M35: the 1 px green frame)
	void RedrawDragRegion();                   // 0x4b4da0 (M35)
	void PieceRect(int idx, pbwin::RECT *r) const;   // 0x4b5490 (M35)
	bool DrawRotatedPiece(int idx, int rot);   // 0x4b6200 (M35)
	void InvalidatePieceCells(int idx, bool big);   // 0x4b53d0
	bool OnLButtonDown(int px, int py, bool add);   // 0x4b4ec0
	bool SelectPiece(int idx, bool add);       // 0x4b51e0
	bool DeselectPiece(unsigned id);           // 0x4b52b0
	void CommitPositions();                    // 0x4b5360
	Cell CellFromPoint(int px, int py) const;  // 0x4b5550
	Cell CellOrigin(int cx, int cy) const;     // 0x4b55e0
	Cell CellFromPointClamped(int px, int py) const;   // 0x4b5620
	void RegisterSelectionInGrid(bool add, int tray);  // 0x4b56a0
	bool UpdateGrid(int tray, int idx, bool add);      // 0x4b5700
	bool OnRButtonDown(int x, int y);          // 0x4b58c0
	void LockCorrectPieces();                  // 0x4b5960
	bool IsPieceInPlace(int idx) const;        // 0x4b5a20
	bool PlacePiece(int tray, unsigned id);    // 0x4b5a60
	void RotateSelected(bool cw);              // 0x4b5bc0
	bool RotatePiece(int idx, bool cw);        // 0x4b5d10 (cw = no Shift: kind -> nextKind[0][kind])
	void WinSequence();                        // 0x4b5ee0
	void MovePieceTo(int idx, Cell pos);       // 0x4b6180
	void DragBeginOrEnd(bool down, Cell pt);   // 0x4b64e0 (down: pt a cell; up: pt a puzzle-window point)
	bool DragUpdate(int px, int py);           // 0x4b6710
	bool MoveSelection(int dx, int dy);        // 0x4b67a0
	Cell ClampMove(int idx, Cell d) const;     // 0x4b69a0
	void RubberBand(bool down, Cell c);        // 0x4b6aa0
	void DrawRubberBandFrame(Cell c);          // 0x4b6bd0 (M35: the green frame)
	void ClearSelection() { m_selection.clear(); }   // 0x4b6cf0
	void StartTabHoverTimer();                 // 0x4b6d10
	void StopTabHoverTimer();                  // 0x4b6d40
	void MoveSelectionToTray(int from, int to);   // 0x4b6d60
	unsigned NextTray() const;                 // 0x4b6e20
	bool LoadPuzzleFile(Directory *dir, const std::string &name);   // 0x4b6e30
	// 0x4b6e30's reads after ResetState, into the object; PICTURE = an already decoded picture (the test program's), else LoadPicture
	bool ApplyFile(const FileData &d, Surface *picture = nullptr);
	void ResetState(bool clearCells);          // 0x4b7b90
	bool LoadPicture(const std::string &name); // 0x4b7cc0
	bool UsePicture(Surface &s, const std::string &name);   // 0x4b7cc0 after its Load
	void PictureGeometry(unsigned w, unsigned h);   // 0x4b7cc0's arithmetic on the picture's size (origin, cols / rows, the rectangle)
	void PlayNoSound();                        // 0x4b8070
	bool IsOverTab(pbwin::POINT p) const;      // 0x4b8160
	void CoachEvent(int ev);                   // 0x4b81d0
	void CancelPendingSingle();                // HandleMsg's inline helper (TU 78)
	void RedrawAfterTrayChange();              // HandleMsg's inline helper (TU 78)
	std::vector<uint8_t> PuzzleFileBytes() const;   // what SavePuzzleFile 0x4b7600 writes
	std::vector<int> &Stack(int t, int x, int y) { return m_grid[((size_t)t * 45 + (size_t)x) * 45 + (size_t)y]; }   // m_grid[t][x][y]
	const std::vector<int> &Stack(int t, int x, int y) const { return m_grid[((size_t)t * 45 + (size_t)x) * 45 + (size_t)y]; }

	pbwin::HCURSOR m_tabCursor = nullptr;      // +0x154
	Directory *m_artDir;                       // +0x158
	Directory *m_puzzleDir;                    // +0x15c
	Surface m_background, m_tabs[10], m_screws, m_offscreen;   // +0x160 .. +0x1c0 (the art)
	Surface *m_target = nullptr;               // +0x1c8
	pb::Region m_dirtyRgn;                     // +0x1cc (M35: the HRGN of the drag; CreateRectRgn(0, 0, 0, 0) = empty)
	std::string m_hintPrompt, m_s1d4, m_lesson[9];   // +0x1d0 .. (0x1f46, "", 0x1f47 .. 0x1f4f)
	bool m_paused = false;                     // +0x1fc
	bool m_pictureFromFile = false;            // +0x1fd
	bool m_soundOk = false;                    // +0x1fe
	bool m_winPending = false;                 // +0x1ff
	bool m_hintMode = false;                   // +0x200
	bool m_tabCursorOn = false;                // +0x201
	bool m_dragging = false;                   // +0x202
	bool m_banding = false;                    // +0x203
	bool m_rotateEnabled = false;              // +0x204
	bool m_pendingSingle = false;              // +0x205
	Cell m_pendingCell{-1, -1};                // +0x208
	Cell m_anchor{0, 0};                       // +0x210 (zero from the constructor)
	int m_grabbed = -1;                        // +0x218 (heap contents in the exe until the first drag: written `-` then, docs/PORT_M31.md)
	int m_hoverPiece = -1;                     // +0x21c
	Rect m_boardRect{0, 0, 0, 0};              // +0x220
	CButton *m_rotateButton = nullptr;         // +0x230
	int m_hoverTab = -1;                       // +0x234
	Surface m_tile16, m_tile8;                 // +0x238 / +0x23c (M35: the shadow tile and its alpha; LoadPicture makes them)
	bool m_haveTiles = false;                  // (the exe's m_tile16 != 0)
	Rect m_rect240{0, 0, 0, 0};                // +0x240 (0, 0, cell, cell: the alpha tile's fill)
	int m_originX = 0, m_originY = 0;          // +0x250
	int m_marginCols = 0, m_marginRows = 0;    // +0x258
	pbwin::HBRUSH m_frameBrush = nullptr;      // +0x260 (M35: the rubber band's green brush)
	int m_coachState = 10;                     // +0x264
	Surface m_picture;                         // +0x268 (clipped to whole cells)
	bool m_havePicture = false;                // (the exe's m_picture != 0)
	uint8_t m_cellMask[45][45] = {};           // +0x26c
	std::set<unsigned> m_selection;            // +0xa58
	std::vector<std::vector<int>> m_grid;      // +0xa68 m_grid[5][45][45]
	std::string m_fileName, m_pictureName;     // +0x28338 / +0x2833c
	int m_cell = 0;                            // +0x28340
	int m_v44 = 0, m_v48 = 0, m_v4c = 0;       // +0x28344
	int m_cols = 0, m_rows = 0;                // +0x28350
	int m_pieceCount = 0;                      // +0x28358
	int m_tray = 0;                            // +0x2835c
	uint8_t m_gridOverlay = 0;                 // +0x28360
	std::set<unsigned> m_trays[5];             // +0x28364
	std::vector<Piece> m_pieces;               // +0x283b4
};
constexpr int kTabsBottom = 0x2a;               // PAN1: the lower edge of the tabs (kTabStrip): the board begins below it
JesseStripsObject *Live();                     // the open puzzle when it is a Jesse's Strips puzzle

// the hook's texts (build/REF28/hook/testhook.cpp th_jstext; docs/EVENT_LOG_V9_DRAFT_REF28.md): dump = 0 the event log's `pz` lines, 1 the
// `dump` text (window origin, v44 .. v4c, src and click per piece); wx / wy = the puzzle window's client origin in script coordinates
std::string HookText(const JesseStripsObject &o, bool dump, int wx, int wy);
// th_jspoint: the middle of the first cell of piece i (from pos along its kind) that is the top of TRAY's stack, in puzzle-window
// coordinates; *cellk = its index along the piece; false = covered everywhere
bool HookPoint(const JesseStripsObject &o, int i, int tray, int &x, int &y, int *cellk = nullptr);
// th_jstrays: the tray set that holds piece id (-1 none)
int HookTrayOf(const JesseStripsObject &o, int id);

} // namespace js
} // namespace pb
#endif
