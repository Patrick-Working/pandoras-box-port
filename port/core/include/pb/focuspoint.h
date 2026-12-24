// pb/focuspoint.h -- milestone M11: the Focus Point puzzle (type 1 "FPN", the exe's "Focal Point"; frame screen 3000).
// Sources: src_tu/tu070_focalpoint.cpp (TU 70, CFocalPointObject, vtable 0x589f30), tu071_zoomload.cpp (TU 71, the Puzzle.zoo
// parser 0x4a40d0, the backdrop 0x4a4380), tu072_focaledit.cpp (TU 72, the board's free functions: HandleInput 0x4a48a0, the
// swap, the solved test, the hint, the free puzzle, EnterPlayMode, ResetView, Restart's layout), tu073_focalpiece.cpp (TU 73,
// the piece record CFocalPiece and its lookups / frames), tu074_boardwrap.cpp (TU 74, the wrappers 0x4a7280..0x4a7320) and
// tu075_swappc.cpp (TU 75, the swap animation 0x4a7490 / 0x4a7800 and CSwapPc's drawing).
// The exe keeps the board in globals (the 0x120-byte record g_005bd398 that Puzzle.zoo carries, the piece table g_005bbb50,
// the flags g_005bd7xx); they outlive a puzzle object (the next puzzle sees what the last one left, e.g. the solved flag
// until the next load), so the port keeps them in one global block, Globals(), with the exe's names in the comments.
// The board editor (mode 0: rubber band, corner drags, Delete, the right button's diagnostics) is NOT ported: mode 0 is
// never reached by a player (EnterPlayMode 0x4a6000 sets mode 1 whenever a record loads, the only caller of the mode switch
// 0x4a45b0 passes 1; see docs/PORT_M11.md). Its branches log "focus: editor" and do nothing.
// The GDI calls of the board (StretchBlt COLORONCOLOR, PatBlt BLACKNESS, Rectangle with a 1-pixel pen and a null brush, the
// inside-frame pens of the selection / cursor frames with R2_MERGEPEN / R2_NOT) are done on the surfaces directly
// (focuspoint_board.cpp, "the GDI of the board"), with Windows 98's rules measured on the rebuilt exe's reference pictures.
#ifndef PB_FOCUSPOINT_H
#define PB_FOCUSPOINT_H
#include "pb/puzzle.h"

#include <array>
#include <cstdint>
#include <initializer_list>
#include <memory>
#include <string>
#include <vector>

namespace pb {
namespace focus {

// ---------------------------------------------------------------- CFocalPiece (TU 73, 0x24 bytes, nine ints)
struct Piece {
	int32_t x = 0, y = 0, w = 0, h = 0;        // +0x00 the slot it occupies (window coordinates in play)
	int32_t sx = 0, sy = 0, sw = 0, sh = 0;    // +0x10 its home: the part of the picture it shows (picture coordinates)
	int32_t state = 0;                         // +0x20 1 = marked in the editor (handles drawn)
	int CentreX() const { return w / 2 + x; }  // 0x4a6670
	int CentreY() const { return h / 2 + y; }  // 0x4a6680
	static constexpr int kBytes = 0x24;
	void Read(const uint8_t *p);               // the record's nine little-endian ints (CopyFrom 0x4a6ff0 of a file copy)
	void Write(uint8_t *p) const;
};

// the start layout record of a piece (EnterPlayMode 0x4a6000 / RestoreInitialLayout 0x4a6190; 16 bytes)
struct StartRect { int32_t x = 0, y = 0, w = 0, h = 0; };

// ---------------------------------------------------------------- the 0x120-byte record g_005bd398 (Puzzle.zoo's block)
struct Record {
	int32_t count = 0;                         // g_005bd398 pieces
	int32_t x = 0, y = 0, w = 0, h = 0;        // g_005bd39c .. g_005bd3a8 the board
	int32_t mode = 0;                          // g_005bd3ac 0 edit, 1 play
	int32_t grid = 0;                          // g_005bd3b0 Grid toggle
	int16_t animate = 0;                       // g_005bd3b4 Animate toggle
	int16_t gridColour = 0;                    // g_005bd3b6 index into the grid colours g_005addb4
	std::array<uint8_t, 0x100> tail{};         // the rest of the block (kept as read, written back)
	static constexpr int kBytes = 0x120;
	void Read(const uint8_t *p);
	void Write(uint8_t *p) const;
};

// ---------------------------------------------------------------- CSwapPc (TU 75): a swap sprite = a piece + animation state
struct SwapSprite : Piece {
	int32_t cx = 0, cy = 0;                    // +0x24 the centre
	int32_t dx = 0, dy = 0;                    // +0x2c step towards the other piece (8.8)
	int32_t px = 0, py = 0;                    // +0x34 the animated position (8.8)
	int32_t shrinkW = 0, shrinkH = 0;          // +0x3c
	int32_t growW = 0, growH = 0;              // +0x44
	int32_t ox = 0, oy = 0;                    // +0x4c draw origin (8.8)
	int32_t dw = 0, dh = 0;                    // +0x54 drawn size (8.8)
	int32_t otherW = 0, otherH = 0;            // +0x5c
	Surface *small = nullptr;                  // +0x64 hdcSmall (a 30 x 30 sprite)
	Surface *large = nullptr;                  // +0x68 hdcLarge (a 30 x 30 sprite)
	int32_t saveX = 0, saveY = 0, saveW = 0, saveH = 0;   // +0x6c (8.8)
	void AssignPiece(const Piece &o);          // Pc::operator= 0x4a7ce0 (the nine ints)
	void DrawZoomed();                         // 0x4a7d30
	void GrabSmall();                          // 0x4a7e50
	void BlitSmall();                          // 0x4a7eb0
	void SaveUnder();                          // 0x4a7f40
	void RestoreUnder();                       // 0x4a7fb0
	void ClearLarge();                         // 0x4a8050
	void FinalBlit();                          // 0x4a8070
	void Outline();                            // 0x4a8130
};

class FocusPointObject;

// ---------------------------------------------------------------- the board's globals (TU 70 - 75 .bss / .data)
struct Globals {
	Record rec;                                              // g_005bd398 (0x120 bytes)
	std::array<std::unique_ptr<Piece>, 0x90> table;         // g_005bbb50 the piece table
	std::array<StartRect, 0x90> start;                       // g_005bd4e8 the start layout (Restart)
	std::array<bool, 0x90> startSet{};                       // (the exe's pointer is non-zero)
	Piece *selected = nullptr;                               // g_005bd768
	Piece *lastA = nullptr, *lastB = nullptr;                // g_005bd76c / g_005bd770 the last swapped pair
	Piece *cursor = nullptr;                                 // g_005bd774 the keyboard / hover cursor
	int windowGone = 0;                                      // g_005bd7b4 WM_DESTROY seen
	int corner = 0;                                          // g_005bd7b8 (editor)
	int animating = 0;                                       // g_005bd7bc
	int solved = 0;                                          // g_005bd7c0 (-1 once solved)
	int autoSolving = 0;                                     // g_005bd7c4 (Free Puzzle)
	int g728 = 0;                                            // g_005bd728
	int freeUsed = 0;                                        // g_005bd7c8
	int playX = 16, playY = 16;                              // g_005add2c / g_005add30 the board origin in play
	int phaseX = 0, phaseY = 0;                              // g_005bb7fc / g_005bb800 its 16-pixel phase
	int drawX = 0, drawY = 0;                                // g_005bd4e0 / 4e4 the editor's drawing offset (play: the phase)
	int inRect[4] = {0, 0, 0, 0};                            // g_005bd4b8 .. 4c4 the board rectangle the input code sees
	int grabX = 0, grabY = 0;                                // g_005bd7f8 / 7fc the grab offset of the last PieceAt
	int buttonDown = 0;                                      // g_005bd7d8
	pbwin::HCURSOR savedCursor = nullptr, dragCursor = nullptr;   // g_005bd7cc / g_005bd7d0
	int lastExtra = 0;                                       // g_005bd4c8
	int paused = 0;                                          // g_005bb7f8
	bool lesson = false;                                     // g_005bb804
	bool hintMode = false;                                   // g_005bb805
	int tipIndex = -1;                                       // g_005adbb8
	double tickAcc = 0.0;                                    // g_005bb810
	std::unique_ptr<Surface> picture;                        // g_005bd77c
	std::unique_ptr<Surface> compose;                        // g_005bd780 576 x 480 x 16
	std::unique_ptr<Surface> spr[4];                         // g_005bd784 / 788 / 78c / 790 (30 x 30 x 16)
	std::unique_ptr<Surface> border;                         // g_005bd794 border.bmp
	std::unique_ptr<Surface> backdrop;                       // g_005bd7b0 312.bmp
	std::unique_ptr<SwapSprite> swapA, swapB;                // g_005bd4cc / g_005bd4d0
	int animStep = 0, animMove = 0, animPhase = 0;           // g_005bd850 / g_005bd818 / g_005bd81c
	FocusPointObject *boardWnd = nullptr;                    // g_005bb7e8
	FocusPointObject *live = nullptr;                        // g_005bb808
	// the picture's bytes as the file carries them (the object's m_picture / m_pictureSize live in the object)
	int Count() const { return rec.count; }
	Piece *P(int i) const { return table[(size_t)i].get(); }
};
Globals &G();

// ---------------------------------------------------------------- the free functions (TU 71 - 75; names/ FocalPoint_*)
// 0x4a40d0: data = the file after its 0x44-byte container header, total = its length (the board window's m_picture is set)
int ParsePuzzleData(pbwin::HWND hwnd, const uint8_t *data, size_t total);
void LoadBackdrop();                         // 0x4a4380
int AllocBoardObjects(void *owner);          // 0x4a46b0
void SetMode(int mode);                      // 0x4a45b0 (play: 1; edit 0 is never asked for)
// HandleInput 0x4a48a0: 1 = pass the message on, 0 = handled
int HandleInput(pbwin::HWND h, pbwin::UINT msg, pbwin::WPARAM wp, pbwin::LPARAM lp, int extra);
void ClearSelectionMarks();                  // 0x4a5770
void SwapPieceRects(Piece *a, Piece *b);     // 0x4a57b0
void RemoveDegeneratePieces();               // 0x4a5c20
int CheckSolved();                           // 0x4a5ca0 (ORIGINAL QUIRK kept: abs(offset) minus the home offset)
void NoteDestroy();                          // 0x4a5d30
bool ApplyHint(bool hasStrings);             // 0x4a5d40
void AutoSolveStep();                        // 0x4a5e90
void AutoSwapOne();                          // 0x4a5f70
void EnterPlayMode(int w, int h);            // 0x4a6000
void ResetView();                            // 0x4a6160 (through 0x4a2720)
void RestoreInitialLayout();                 // 0x4a6190
Piece *PieceAt(int x, int y);                // 0x4a6380
Piece *PieceInHomeOf(const Piece *p);        // 0x4a6500
Piece *CentrePiece();                        // 0x4a6550
Piece *NeighbourUp(Piece *p);                // 0x4a65e0
Piece *NeighbourDown(Piece *p);              // 0x4a6600
Piece *NeighbourLeft(Piece *p);              // 0x4a6630
Piece *NeighbourRight(Piece *p);             // 0x4a6650
void StartSwapAnimation(Piece *a, Piece *b); // 0x4a7490
void StepSwapAnimation();                    // 0x4a7800
void PickCursorAtPointer();                  // 0x4a7ca0
// CFocalPiece's drawing members (TU 73)
void DrawSelectionFrame(Piece *p);           // 0x4a6790
void DrawFrame(Piece *p);                    // 0x4a6970
void DrawHandles(Piece *p, int state);       // 0x4a6a70
void RememberHome(Piece *p);                 // 0x4a6e90
void Repaint(Piece *p);                      // 0x4a6ee0
void DrawCursorFrame(Piece *p);              // 0x4a7010

// ---------------------------------------------------------------- the GDI of the board (Windows 98's rules; see the .cpp)
namespace gdi98 {
// StretchBlt with SetStretchBltMode(COLORONCOLOR): destination pixel (i, j) shows source (sx + Fx(i, sw, w), sy + Fy(j, sh, h))
// (PORT15: the columns' Fx a truncated 16.16 DDA, the rows' Fy the same walk in exact integers; measured, see the .cpp)
void StretchBlt(Surface &dst, int x, int y, int w, int h, Surface *src, int sx, int sy, int sw, int sh);
void PatBlack(Surface &dst, int x, int y, int w, int h);                       // PatBlt(BLACKNESS)
void Outline(Surface &dst, int l, int t, int r, int b, uint32_t colour);       // Rectangle: 1-pixel PS_SOLID pen, BS_NULL brush
// Rectangle with a PS_INSIDEFRAME pen of `width` and a BS_NULL brush under R2_MERGEPEN (merge = true) or R2_NOT
void InsideFrame(Surface &dst, int l, int t, int r, int b, int width, bool merge, uint32_t colour);
void InvertBox(Surface &dst, int l, int t, int r, int b);                      // Rectangle under R2_NOT with a solid brush
}

// ---------------------------------------------------------------- CFocalPointObject (vtable 0x589f30, 28 slots; TU 70)
class FocusPointObject : public CBasePuzzle {
public:
	FocusPointObject(CRubikNotify *host, Directory *dirPuzzle, Directory *dirType);   // 0x4a0d10
	~FocusPointObject() override;                                                       // 0x4a0dc0 (slot 3 = 0x4a0da0)
	void Teardown() override;
	pbwin::HWND Start(pbwin::HINSTANCE inst, pbwin::HWND parent) override;               // slot 7, 0x4a1090
	bool Tick(double dt) override;                                                      // slot 9, 0x4a1960
	pbwin::LRESULT HandleMsg(pbwin::HWND h, pbwin::UINT msg, pbwin::WPARAM wp, pbwin::LPARAM lp) override;   // slot 10, 0x4a15c0
	void OnPause() override;                                                            // slot 12, 0x4a1bb0
	void OnResume() override;                                                           // slot 13, 0x4a1e80
	void OnToggle(int id, bool on) override;                                            // slot 21, 0x4a1860
	void AutoSolve() override;                                                          // slot 22, 0x4a2180 (Free Puzzle)
	void ShowHint(bool on) override;                                                    // slot 25, 0x4a23e0
	bool SaveState(Directory *dir) override;                                            // slot 26, 0x4a2500
	bool Restart() override;                                                            // slot 27, 0x4a2580
	bool InitBoard();                                                                   // 0x4a26a0
	void ShowNextTip(int id);                                                           // 0x4a2730
	bool LoadSounds();                                                                  // 0x4a2810
	void UnloadSounds();                                                                // 0x4a2980
	bool LoadPuzzleFile(const std::string &name);                                       // 0x4a29c0
	bool SavePuzzleFile(const std::string &name, Directory *dir);                       // 0x4a2b80
	std::vector<uint8_t> BuildSaveBytes();                                              // SavePuzzleFile's file image (test hook)
	void OnSolved(int);                                                                 // 0x4a2e80
	void BlitBoard();                                                                   // 0x4a3160
	void FlashSolved();                                                                 // 0x4a32b0
	void DrawGridDots();                                                                // 0x4a33a0
	void DrawGridOverlay();                                                             // 0x4a3490
	void RefreshBoard();                                                                // 0x4a3750
	void InvalidateBoardRect(const pbwin::RECT *r);                                     // 0x4a3770
	void ClearBoardArea();                                                              // 0x4a3790
	void PaintBackdrop();                                                               // 0x4a3820 (hides CBasePuzzle::PaintBackdrop)
	void PlaySoundId(int id);                                                           // 0x4ef110 (the framework sound)
	void EnableToggle(unsigned key, bool disabled);                                     // the CButton views' state change

	bool m_dragging = false;                 // +0x154 (editor)
	bool m_banding = false;                  // +0x158 (editor)
	bool m_finished = false;                 // +0x15c set by OnSolved
	pbwin::HINSTANCE m_hInst = nullptr;      // +0x164
	std::vector<uint8_t> m_picture;          // +0x168 / +0x16c the JPEG + trailer as read from the file
	bool m_hasPicture = false;               // (m_picture != 0)
	pbwin::HCURSOR m_cursors[2] = {};        // +0x170 0x6d normal, 0x6f hint
	pbwin::RECT m_board{0, 0, 0x28a, 0x21c}; // +0x178
	bool m_ready = false;                    // +0x188
	std::vector<uint8_t> m_fileHeader;       // (test hook: the 0x44 container bytes the loader read; not used by the save)
};
FocusPointObject *Live();                    // g_005bb808

// PORT test hook (M11): when g_trace is set, the board's drawing members, the sounds and the object calls the input and the
// animation make are recorded, the OUTERMOST call only (a call made inside a recorded one is not recorded), as text
// "<what> <args>" with pieces as their table index; tests/m11_emu.py hooks the same exe functions out and records them the
// same way, so the two traces compare line by line.
extern std::vector<std::string> *g_trace;
class TraceScope {
public:
	TraceScope(const char *what, std::initializer_list<int> args);
	~TraceScope();
};
int IndexOf(const Piece *p);                 // the table index of a piece (-1: none)
extern const char kSignature[0x40];          // the 0x40 bytes SavePuzzleFile copies (the text the loader asks for)
// the container's 0x44-byte header 0x589ed0 and 0x18-byte trailer 0x589f14 (the format's constant bytes)
extern const uint8_t kContainerHeader[0x44];
extern const uint8_t kContainerTrailer[0x18];
extern const uint32_t kGridColours[7];       // g_005addb4

} // namespace focus
} // namespace pb
#endif
