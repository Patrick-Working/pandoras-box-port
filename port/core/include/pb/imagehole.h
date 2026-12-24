// pb/imagehole.h -- milestone M27 (engineer PORT27): THE IMAGE HOLE PUZZLE (type 0 "IMG", frame screen 2000), the exe's CImageHoleObject
// (src_tu/tu076_imagehole.cpp TU 76, tu077_imagehole.cpp TU 77; vtable 0x589fdc; src_tu/include/CImageHoleObject.h) and the part of the
// region library CChains (0x570c80 - 0x572f70, src/NA8_00571300.cpp, MW_572a50.cpp, EQ2_00572860.cpp, RDV5_00571830.cpp) that the RULES
// read: the colour runs of the mask image and each region's bounding box (the hole sprite's mask is cut from them).
// AS TEXT FIRST (docs/PORT_M27.md): the board, the motion, select / steer / lock / strike, the speed buttons and the boost, the three
// strikes, Hint, Free Puzzle, Restart, Pause, the lesson, SaveState / Load are ported from the exe's code. M28 (PORT28, docs/PORT_M28.md):
// THE DRAWING: the field's brush, the picture through every hole (BltMaskedXor 0x481990), the region outlines (FBWalk::Trace 0x571a10,
// RunLengthEncode 0x572bd0, DrawOutline 0x570d00 / 0x5710a0 with Windows 98's width-2 Polyline, measured), the selected hole's outline,
// LockHole's steps, the scaled holes' masks (MakeScaledHoleSprite 0x4ae270). Not ported: MakeGhostSprite 0x4ae4d0 (no ghost on the disc).
// FLOAT RULE (docs/X87.md, the dump's `fpu: cw 023f`: the game's main thread runs the x87 at 53 bits): every float expression is computed
// in double (= the x87 register at 53 bits) and rounded to float where the exe STORES it (a float member or local in memory, a float
// argument); each function names what stays in a register. Checked against the exe's own code in the emulator (tests/m27_emu.py).
#ifndef PB_IMAGEHOLE_H
#define PB_IMAGEHOLE_H

#include "pb/puzzle.h"
#include "pb/sprite.h"

#include <map>
#include <memory>
#include <string>
#include <vector>

namespace pb {
namespace ih {

// ---------------------------------------------------------------- CChains (the region library; only what the rules read)
struct Span { double lo = 0, hi = 0; };            // DSpan: one run [lo, hi] of a colour on a row (x, both inclusive)
struct Chains {
	// rows[colour][y] = the runs of that colour on row y (map<int, VA> of map<int, VR>: colour order, row order, run order)
	std::map<int, std::map<int, std::vector<Span>>> rows;
	// m[colour].bb: the region's bounding box as ComputeBounds 0x571830 stores it (left = min x, top = min row, right = max x, bottom =
	// max row: right / bottom INCLUSIVE); an entry is made for every colour of `rows` and by a lookup of a missing key (operator[]: zeros)
	std::map<uint32_t, Rect> bb;
	// M28 (PORT28): the rest of the chain map's value VB (map<unsigned, VB>, its +0x08 pos and +0x28 the step vector): the outline of the
	// region as chain-code steps (len, dir: 0 up, 1 up-right, 2 right, .. 7 up-left, clockwise from the top), run-length encoded, and its
	// start point relative to the box's centre (ComputeBounds: start - (w >> 1, h >> 1) - box top-left)
	struct Outline { double px = 0, py = 0; std::vector<std::pair<int, int>> steps; };
	std::map<uint32_t, Outline> outline;
	void Clear();                                                  // 0x570c80
	int GetKeyAt(int idx) const;                                   // 0x570cb0 the idx-th colour of m (-1 out of range)
	// Build 0x5712a0: ScanRegions 0x571300 (NextColor 0x572a50 over every row), Trace 0x571a10 per colour (the outline from the first run
	// of the colour's first row; M28), ComputeBounds 0x571830 (the boxes and the outlines' start points), RunLengthEncode 0x572bd0 (M28)
	bool Build(const Surface &src, ColorRef background);
	bool Trace(int colour);                                        // FBWalk::Trace 0x571a10 (M28; returns 1 as the exe's)
	void RunLengthEncode();                                        // 0x572bd0 (M28)
	// DrawOutline 0x570d00 with the angle 0 (its only use): the region's outline as one Polyline with a solid pen (WIDTH, COLOUR) into the
	// surface, its centre at (px, py); scale 1 = DrawOutline1 0x5710a0 (whole steps), otherwise the steps scaled in doubles 0x570d00. CLIP:
	// the region selected into the surface's DC by the caller (PaintHoles, LockHole); null = none. M28 (PORT28)
	void DrawOutline(double px, double py, uint32_t key, ColorRef colour, Surface *s, int width, double scale, const std::vector<Rect> *clip);
	// the Polyline's points of DrawOutline (n + 2: the start, one per step, the start again); false = no such region
	bool OutlinePoints(double px, double py, uint32_t key, double scale, std::vector<pbwin::POINT> &pts) const;
	Rect &At(uint32_t key) { return bb[key]; }                     // m.fn_0049e190 / QFX1's AtA / AtB (operator[])
	// DrawFilled 0x572860 with the colour 0 into a 1-bit mask (its one use, MakeHoleSprite 0x4ae120): the runs of KEY moved so that the
	// box's centre lands on (px, py) (doubles), one LineTo per run (the end pixel excluded), clipped to the surface
	void DrawFilled0(double px, double py, uint32_t key, Surface *mask);
};

// ---------------------------------------------------------------- the board (IhHole 0x4c bytes, IhHeader +0x288)
struct Hole {
	uint8_t locked = 0;            // +0x00 0 free, 1 locked (the file's type byte: any value read as it is)
	uint8_t lockedAtLoad = 0;      // +0x01
	uint8_t f2 = 1;                // +0x02
	float scale = 1.0f;            // +0x04
	float ghostScale = 0.0f;       // +0x08
	float speed = 1.0f;            // +0x0c
	uint8_t hasRect = 0;           // +0x10
	Rect rect;                     // +0x14 the region in the picture
	pbwin::POINT target{0, 0};     // +0x24 home
	pbwin::POINT start{0, 0};      // +0x2c
	pbwin::POINT velocity{0, 0};   // +0x34
	uint32_t key = 0;              // +0x3c the region's colour in the mask image (COLORREF)
	std::unique_ptr<Sprite> sprite, scaled, ghost;   // +0x40 / +0x44 / +0x48
};
struct Header {
	uint32_t size = 0, version = 0, count = 0, strikes = 0;   // +0x288
	ColorRef colour = 0, outline = 0;                         // +0x298 / +0x29c
	std::vector<Hole> holes;                                   // +0x2a0
	std::string name1, name2, name3;                           // the puzzle's name, the picture, the mask image
};
// puzzle.imh as LoadPuzzleFile 0x4ace50 reads it (explicit sizes, little endian; no 32-bit layout): false when the bytes end early
bool ParsePuzzleFile(const std::vector<uint8_t> &b, Header &h);
// puzzle.imh as SavePuzzleFile 0x4ad460 writes it (version 2, the 58-byte records, the strikes dword)
std::vector<uint8_t> PuzzleFileBytes(Header &h);

// the float steps of the rules as functions of their inputs (the object calls them; tests/m27_test.cpp and m27_emu.py check them
// against the exe's own functions)
// SetSpeedMode 0x4af2f0's new velocity of one hole: (vx, vy) its sprite's velocity, (ix, iy) the file's velocity, speed, mode
void SpeedModeVelocity(float &vx, float &vy, int ix, int iy, float speed, int mode);
// SteerHoleToward 0x4aae60's new velocity: the sprite's place (x, y) and size, its velocity, the click (px, py); false = velocity 0 (no
// change)
bool SteerVelocity(float x, float y, int w, int h, float vx, float vy, int px, int py, float &nvx, float &nvy);
// HitTestHole 0x4ac100 on a sprite (place, size, the mask of its image)
bool HitTest(const Sprite &s, int x, int y);
// Tick 0x4ab520's step of one free hole after its sprite's Update: the bounce at the field's edges (w, h = the drawn sprite's size)
void Bounce(Sprite &s, unsigned w, unsigned h);

// ---------------------------------------------------------------- CImageHoleObject (vtable 0x589fdc, 0x2e0 bytes)
class ImageHoleObject : public CBasePuzzle {
public:
	ImageHoleObject(CRubikNotify *host, Directory *dirPuzzle, Directory *dirType);   // 0x4a8390
	~ImageHoleObject() override;                                                     // 0x4a8670 (Cleanup 0x4a9fe0)
	void Teardown() override;
	pbwin::HWND Start(pbwin::HINSTANCE inst, pbwin::HWND parent) override;           // 7: 0x4a8980
	bool Tick(double dt) override;                                                  // 9: 0x4ab520
	pbwin::LRESULT HandleMsg(pbwin::HWND h, pbwin::UINT msg, pbwin::WPARAM wp, pbwin::LPARAM lp) override;   // 10: 0x4a8a70
	void OnPause() override;                                                        // 12: 0x4aca30
	void OnResume() override;                                                       // 13: 0x4acca0
	void OnToggle(int id, bool on) override;                                        // 21: 0x4a8a40
	void AutoSolve() override;                                                      // 22: 0x4aea70 (FinishSolved)
	void ShowHint(bool on) override;                                                // 25: 0x4ae970
	bool SaveState(Directory *dir) override;                                        // 26: 0x4aa0f0
	bool Restart() override;                                                        // 27: 0x4aea80
	void SoundFlagOff() { m_soundOk = false; }                                      // 28: 0x4aeac0 (no caller found)
	void SoundFlagOn() { m_soundOk = true; }                                        // 29: 0x4aead0

	bool InitPuzzle();                         // 0x4a91a0
	void Cleanup();                            // 0x4a9fe0
	bool RestartPuzzle(int idx);               // 0x4aa110
	void MarkEnded() { m_ended = true; }       // 0x4aa330
	bool OnLButtonDown(pbwin::LPARAM lp);      // 0x4aa340
	int ClickKind(int x, int y);               // 0x4aa340's test of a click: 0 not on the selected hole, 1 lock, 2 strike
	void ShowStrikeMark(int x, int y);         // 0x4aa560
	bool LockHole();                           // 0x4aa690
	bool SelectHoleAt(int x, int y);           // 0x4aad10
	bool SelectNextHole();                     // 0x4aadd0
	bool SteerHoleToward(int x, int y);        // 0x4aae60
	bool CheatLockSelected();                  // 0x4ab0e0 (only with m_devFlag: never in the retail game)
	void FinishSolved();                       // 0x4ab100
	void OnThreeStrikes();                     // 0x4ab310
	void SelectHole(int idx);                  // 0x4ac300
	void ClearSelection() { m_selected = -1; } // 0x4ac4e0
	void DeselectHole();                       // 0x4ac4f0
	void FreeRecords();                        // 0x4ac560
	void StartSpeedBoost();                    // 0x4ac600
	void EndSpeedBoost();                      // 0x4ac840
	bool LoadPuzzleFile(Directory *dir, const std::string &name);   // 0x4ace50
	bool BuildHoles(bool keep);                // 0x4ad8c0 (the file's call: load 1, keep = 1 from LoadPuzzleFile)
	bool MakeHoleSprite(Sprite *s, Rect rc, uint32_t key);   // 0x4ae120
	bool MakeScaledHoleSprite(Sprite *s, Rect rc, uint32_t key, float scale);   // 0x4ae270 (M28: with its mask)
	bool SetStrikes(unsigned n);               // 0x4ae7b0
	bool PaintHoles(std::vector<Rect> &rgn);   // 0x4aeae0 (M28: the drawing ported)
	void FieldFill(const Rect &r);             // the field's brush on the back buffer (CreateSolidBrush(colour): FillRect / PaintRgn; M28)
	void BlitHole(int x, int y, int w, int h, const Surface *mask, const std::vector<Rect> *clip);   // BltMaskedXor 0x481990 of the picture (M28)
	void DrawSelectedOutline(const std::vector<Rect> *clip);   // PaintHoles' / PaintFieldDev's outline of the selected hole (M28)
	void PaintFieldDev();                      // 0x4abae0 (its non-dev path: the whole field repainted)
	void LessonStep(int ev);                   // 0x4af140
	void SetSpeedMode(int mode);               // 0x4af2f0
	void ResetSpeedToNormal();                 // 0x4af420
	Sprite *DrawnSprite(Hole &h) { return h.scale == 1.0f ? h.sprite.get() : h.scaled.get(); }

	int m_speedMode = 1;                       // +0x154
	bool m_boostActive = false;                // +0x158
	bool m_ended = false;                      // +0x159
	bool m_pingOn = false;                     // +0x15a
	bool m_strikeMarkOn = false;               // +0x15b
	bool m_devFlag = false;                    // +0x15c (CRubikNotify::GetFlag4B1: always 0)
	bool m_paused = false;                     // +0x15d
	bool m_hintMode = false;                   // +0x15e
	unsigned m_pingTime = 0, m_strikeTime = 0; // +0x160 / +0x164
	CompositeSprite m_pingSprite, m_strikeSprite;   // +0x168 / +0x1d0
	Directory *m_dirPuzzle2;                   // +0x238
	Directory *m_dirMedia;                     // +0x23c
	std::string m_title;                       // +0x240 (0x7e5)
	std::string m_text[8];                     // +0x244 .. (0x7d2, 0x7d5, 0x804 .. 0x809)
	bool m_finished = false;                   // +0x264
	bool m_soundOk = false;                    // +0x265
	int m_selected = -1;                       // +0x268 (the index of the selected hole; -1 none)
	CButton *m_btnSlow = nullptr, *m_btnNormal = nullptr, *m_btnFast = nullptr;   // +0x26c
	double m_clock = 0;                        // +0x278
	int m_lessonState = 0;                     // +0x284
	Header m_header;                           // +0x288
	Surface m_picture, m_mask;                 // +0x2b0 / +0x2b8
	Chains m_shapes;                           // +0x2c0
};
ImageHoleObject *Live();                       // the open puzzle when it is an Image Hole puzzle

// the hook's texts (src_test/testhook.cpp): th_ihstate (the event log's `pz` lines, docs/EVENT_LOG.md v8) and th_dumpimagehole (the `dump`
// text; its pointers written as the port's own non-zero values: tests/m27_compare.py compares the fields that are state)
std::string HookStateText(ImageHoleObject &o);
std::string HookDumpText(ImageHoleObject &o);
// the hook's `ihsolve` / `ihlock` points (th_ihpoint, th_ihlockpoint): puzzle-window coordinates; false = none
bool HookPoint(const Sprite &s, int wx, int wy, int &ox, int &oy);
bool HookLockPoint(const Sprite &s, int hx, int hy, int &ox, int &oy, int *count = nullptr);
// CITY1 begin (hook 9.2 `set ihaim drawn`, docs/EVENT_LOG_V92.md D): the same points with DRW = the sprite the game hit-tests (the hole's
// scaled sprite when its scale is not 1.0), placed at S's position: HookPoint uses DRW's size and mask; HookLockPoint scans the field points
// under DRW (its mask opaque) and keeps S's own mask for the second test (S's shape at home), as build/HOOK92/hook/testhook.cpp
// th_ihpoint / th_ihlockpoint with DRW
const Sprite &HookDrawn(const Hole &h, bool aimDrawn);   // th_ihdrawn: the scaled sprite when aimDrawn && scale != 1.0 && it exists
bool HookPoint(const Sprite &s, const Sprite &drw, int wx, int wy, int &ox, int &oy);
bool HookLockPoint(const Sprite &s, const Sprite &drw, int hx, int hy, int &ox, int &oy, int *count = nullptr);
// CITY1 end

} // namespace ih
} // namespace pb
#endif
