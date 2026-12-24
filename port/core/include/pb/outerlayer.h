// pb/outerlayer.h -- milestone M30 (engineer PORT-OL): THE OUTER LAYER PUZZLE (type 4, folder 3DSKIN, "3D Skin" in the code), the exe's
// C3DSkinObject (src_tu/tu032_3dskin.cpp TU 32, tu033_skinwnd.cpp TU 33; vtable 0x589410; src_tu/include/C3DSkinObject.h), its configuration
// N3DSkinConfig (tu034_3dskincfg.cpp over CConfiguration tu136_configuration.cpp), the manipulator SkinManip / SkinItem (tu137_skinmanip.cpp),
// the camera's warp map WarpMap (tu140_warpmap.cpp: the load and the view pixel -> skin point lookup), the sprite layers' lists (tu128_sprite.cpp
// SpriteLayer) and the screen regions (tu138_vecmath.cpp).
// AS TEXT FIRST (docs/PORT_M30.md): the board (the .ski file, the pieces, the trays, the segments, the camera's u,v map), every rule (select, the
// drag from a tray and from the object, the drop and its snap, the lock, the turns, the nudge keys, the cameras, the tray arrows, the win,
// Restart, Pause, Hint, Free Puzzle, SaveState, the lesson) is ported from the exe's code. M37 (PORT-OL2, docs/PORT_M37.md): THE DRAWING from
// the exe's code: the skin with the pieces (m_view) seen through the camera's warp map with its shading and background colours (Render
// 0x521a20, the MMX span), the pieces' turned pictures and the selection's brackets, the trays (the table, the tops' shadows, the arrow
// buttons), the floating piece, the dirty regions, the flashes of the win.
// FLOAT RULE (docs/X87.md; the x87 at 53 bits): every float expression is computed in double and rounded to float where the exe stores it.
#ifndef PB_OUTERLAYER_H
#define PB_OUTERLAYER_H

#include "pb/puzzle.h"
#include "pb/region.h"
#include "pb/surface.h"

#include <list>
#include <string>
#include <vector>

namespace pb {
namespace ol {

// ---------------------------------------------------------------- the configuration (N3DSkinConfig; the .ski INI text)
struct SpriteCfg {              // C3DSkinSpriteConfiguration 0x54 bytes (defaults: DefineOptions 0x46cad0)
	int hasMask = 0, initialX = 0, initialY = 0, initialAngle = 0, initialTray = -1, initialTrayOrder = 0, initialSegment = 0;
	int finalX = -1, finalY = -1, finalAngle = -1, finalSegment = 0;
};
struct SegmentCfg {             // C3DSkinSegmentConfiguration 0x38 bytes (defaults: DefineOptions 0x46ccf0)
	int minX = 0, maxX = 0x21c, minY = 0, maxY = 0x21c;
};
struct Config {                 // C3DSkinConfiguration (defaults: DefineOptions 0x46cdf0)
	int objectCount = 0, segmentCount = 0, designer = 1;
	float positionSnap = 0.0f;
	int debug = 0, drawManipulators = 0, enableRotation = 1, flashCount = 4, initialCamera = 1;
	SpriteCfg sprites[100];
	SegmentCfg segments[20];
	void Reset() { *this = Config(); }   // Reset 0x46d050 (every option back to its default text, atoi / atof)
};
// LineSource: one line per call as File::ReadLine 0x493e40 returns it (CR LF -> "\n"); false at the end
struct LineSource {
	std::vector<std::string> lines;
	size_t pos = 0;
	bool pending = false;       // LineReader's Unget
	std::string held;
	bool Get(std::string &d);
	void Unget(const std::string &s) { pending = true; held = s; }
};
// C3DSkinConfiguration::LoadStream 0x46d090 over CConfiguration::LoadStream 0x516350 (the main section, then the 20 segment sections and the
// 100 sprite sections IN ORDER, each reading until a section of another name; the ';' cut taken from the PREVIOUS line: the source defect of
// TU 136 kept). False = a malformed line (LoadSki then fails).
bool LoadConfig(LineSource &src, Config &c);
// SaveStream 0x46d0f0 (the main section, SegmentCount segments, ObjectCount sprites; "%s=%s\n", ints by _itoa, the float by _gcvt(x, 10))
std::string SaveConfig(const Config &c);

// ---------------------------------------------------------------- the camera's warp map (WarpMap +0x154)
// M37 (PORT-OL2): THE DRAWING. The shading bytes (add.jpg / mult.jpg as grey, LoadFolder 0x51ecf0), the background colours packed into the
// marker cells (PackColours 0x520c40), the acceleration grid (WarpGrid 0x521140 .. 0x5213f0, BuildIndex 0x51eb20), the render (Render
// 0x521a20 with the exe's MMX span 0x5216a0: the VM's CPU has MMX (the docs/PORT_M37.md note); its C twin 0x521830 is kept for the
// emulator case) and the coverage mask (RenderMask 0x51e9a0, the win's flashes).
struct WarpGrid {               // 0x18 bytes at WarpMap +0x4c
	struct Cell { int16_t x0, y0, x1, y1; };
	int16_t n1x = 0, n1y = 0, n2x = 0, n2y = 0, s1x = 4, s1y = 3, s2x = 4, s2y = 3;   // WarpGrid() 0x521140
	std::vector<Cell> g2, g1;
	bool AllocGrid1(int16_t w, int16_t h, int16_t cw, int16_t ch);           // 0x5211b0
	bool AllocGrid2(int16_t w, int16_t h, int16_t cw, int16_t ch);           // 0x521220
	void ResetGrids();                                                       // 0x521290
	void AddPoint(int16_t a, int16_t b, int16_t c, int16_t d);               // 0x521300
	bool QueryRect(const int *in, int *out) const;                           // 0x5213f0
};
struct Warp {
	int w = 0, h = 0;
	bool hasMask = false;
	std::vector<int16_t> pts;   // per view pixel (u, v); u in -0x3fff .. -0x3ff0 = a marker (0xc001 background, 0xc002 .. arrows)
	std::vector<uint8_t> masks; // M37: per view pixel {add, mult} (+0x38; empty: none)
	int x0 = 0, y0 = 0, cw = 0, ch = 0, offx = 0, offy = 0, dx = 0, dy = 0;   // M37: the render range (+0x10 .. +0x2c)
	Surface *tex = nullptr, *dst = nullptr;                                  // M37: +0 / +4
	WarpGrid grid;                                                           // M37: +0x4c
	long long outside = 0;      // M37 (test counter): cells the MMX span read outside the map (PORT: rendered as the C twin does)
	bool Alloc(int ww, int hh, bool mask);                                   // 0x51e5b0
	bool InitIdentity();                                                     // 0x51e6b0 (u, v) = (x, y)
	bool GetCell(pbwin::POINT in, pbwin::POINT &out) const;                  // 0x51ec20
	bool GetArrow(pbwin::POINT p, unsigned short *id) const;                 // 0x51ec80 (the c argument is 0 at every call of the type)
	bool LoadFolder(Directory *dir, const std::string &name);               // 0x51ecf0 (warper.dat, add / mult, warper.map, back)
	void DecodeHeader(const uint8_t *hd);                                    // its warper.dat part (hd: the first 14 bytes) -> Alloc
	void DecodePlane(const uint8_t *b, int which);                           // its warper.map part: one plane of int16 deltas, summed
	bool LoadFile(Directory *dir, const std::string &name);                 // 0x51fbe0 (a single .rtrt file)
	bool Load(Directory *dir, const std::string &name);                     // 0x51fab0
	// M37 (PORT-OL2)
	bool ShadeFrom(Surface &add, Surface &mult);                             // LoadFolder's mask interleave (add / mult already grey)
	bool PackColours(Surface &src);                                          // 0x520c40
	bool BuildIndex(int iw, int ih, int a, int b);                           // 0x51eb20
	bool QueryRect(const pbwin::RECT &in, pbwin::RECT &out) const;           // 0x51ec00
	void SetRangeX(int a, int b, int c, int d) { x0 = a; y0 = b; cw = c; ch = d; }   // 0x51e640
	void SetRangeA(Surface *t, int ox, int oy) { tex = t; offx = ox; offy = oy; }    // 0x51e670
	void SetRangeB(Surface *t, int ox, int oy) { dst = t; dx = ox; dy = oy; }        // 0x51e690
	void Render(uint16_t key, bool mmx = true);                              // 0x521a20 (mmx: WarpMap_SpanMMX 0x5216a0, else WarpMap_SpanC 0x521830)
	bool RenderMask(Surface &s, bool flag, int bx, int row) const;           // 0x51e9a0
};

// ---------------------------------------------------------------- sprite layers (SpriteLayer +0: a list of {z, sprite}, highest z first)
struct Piece;
struct Layer {
	std::list<std::pair<float, int>> items;   // {z, piece index}; Back = the last = the TOP (lowest z), FrontSecond = the first
	std::vector<Piece> *pieces = nullptr;     // M37: the sprites the indices name (AddSprite sets their flag 4)
	void Add(int p, float z);                 // AddSprite 0x50c250 (before the first entry whose z <= z; the sprite's flags |= 4)
	bool Remove(int p);                       // RemoveSprite 0x50c370
	float GetZ(int p) const;                  // GetSpriteZ 0x50c330 (-1.0f when absent)
	void SetZ(int p, float z) { if (Remove(p)) Add(p, z); }   // SetSpriteZ 0x50c2f0
	int Back() const { return items.empty() ? -1 : items.back().second; }     // IntList::Back 0x50cfc0
	int Front() const { return items.empty() ? -1 : items.front().second; }   // IntPairList::FrontSecond 0x50cfe0
	int IndexFromBack(int p) const;           // IntList::IndexFromBack 0x50d000
	void Clear() { items.clear(); }           // RemoveAll 0x50c3d0
};

// ---------------------------------------------------------------- the manipulator (SkinManip +0x1d4, SkinItem C3DSkinPiece +0x58)
struct Vec { float x = 0, y = 0; };
struct Item {                   // SkinItem 0x64 bytes (only the fields the play reads; the angle is 0 in play: no play path writes it)
	unsigned flags = 0;         // +0 bit 0 selected, bit 1 hidden, bits 4..7 the mode
	bool notify = false;        // +4 the notifier is attached (InitPiece detaches it while it sets the start)
	Vec pos, anchor;            // +8 / +0x10
	float z = 0;                // +0x18
	Vec pivot, size{1.0f, 1.0f};   // +0x1c / +0x24
	float angle = 0;            // +0x2c
	Vec savedPos, savedPivot, savedSize{1.0f, 1.0f};
	float savedZ = 0, savedAngle = 0;
	int posIdx[2] = {0, 0};     // +0x50
	bool Visible() const { return !(flags & 2); }
};

// ---------------------------------------------------------------- a piece (C3DSkinPiece 0xd8 bytes) and a tray (C3DSkinTray 0x38 bytes)
struct Piece {
	// the sprite (+0): its place (CSprite +0x14 / +0x18) and size (+0x10 / +0xc: the turned picture's); M37: its picture is `surf`
	float sx = 0, sy = 0, sxPrev = 0, syPrev = 0;
	bool sVisible = false;      // CZSprite::SetPosition 0x4ccee0's first-call flag (CSprite +8 m_bActive)
	int sw = 0, sh = 0;
	unsigned sflags = 1;        // +4 (CSprite() sets 1; 4 moved, 8 erase, 0x10 hidden (IsPieceCorrect reads it; PaintLayers sets it only
	                            // while it paints), 0x20 skipped: SpriteLayer::UpdateRegion 0x50cd30)
	int imgW = 0, imgH = 0;     // the picture (m_image): its size before the turn
	Surface image;              // M37: +0x50 m_image (LoadImageWithMask 0x46d220, 16 bit)
	Surface surf;               // M37: +0x48 m_surf (the turned picture + the selection's brackets: RenderPieceRotation 0x461d20)
	pbwin::RECT PrevRect() const;         // CSprite::GetPrevRect 0x50bb00
	pbwin::RECT UnionRect() const;        // CSprite::GetUnionRect 0x50bb40
	Item item;                  // +0x58
	bool correct = false;       // +0xc0
	int state = 0;              // +0xc4 0 loose, 1 locked, 2 tray, 3 floating, 4 lifted from the object, 5 lifted from a tray
	int slot = -1;              // +0xc8 the tray
	int segment = 0;            // +0xcc
	float z = 0;                // +0xd0
	int rot = 0;                // +0xd4 0..3
	void SetPosition(float x, float y);   // CZSprite::SetPosition 0x4ccee0 (as CSprite's m_004ccee0)
	pbwin::RECT Rect() const;             // CSprite::GetRect 0x50bac0
};
class OuterLayerObject;
struct Tray {
	bool dirty = false;         // +0
	int id = -1;                // +4 the region id (2..5)
	Layer layer;                // +0xc
	// the arrow buttons (CScrButton 0x19c9 / 0x19ca, TU 38): their rectangles, press state and (M37) pictures
	struct Button {
		pbwin::RECT rc{0, 0, 0, 0};
		bool pressed = false, lit = false, hover = false;
		Surface img[4], mask[4];            // m_img / m_mask (+0x4c / +0x74; the fifth name is empty: no picture)
		bool Load(const char *const names[4], Directory *dir);   // CScrButton::Load 0x4710a0
		void Draw(Surface &work);           // CScrButton::Draw 0x470e70 (into the puzzle's back buffer, which its surface shares)
	} up, down;
};

// ---------------------------------------------------------------- C3DSkinObject (vtable 0x589410, 0x28d8 bytes)
class OuterLayerObject : public CBasePuzzle {
public:
	OuterLayerObject(CRubikNotify *host, Directory *dirPuzzle, Directory *dirType);   // 0x45fb30
	~OuterLayerObject() override;                                                     // 0x45fe10
	void Teardown() override;
	pbwin::HWND Start(pbwin::HINSTANCE inst, pbwin::HWND parent) override;            // 7: 0x460070
	bool Tick(double) override { return true; }                                      // 9: 0x4b5d00 (no per-frame logic)
	pbwin::LRESULT HandleMsg(pbwin::HWND h, pbwin::UINT msg, pbwin::WPARAM wp, pbwin::LPARAM lp) override;   // 10: 0x46c260
	void OnPause() override;                                                         // 12: 0x463170
	void OnResume() override;                                                        // 13: 0x4633d0
	void OnButton(int id) override;                                                  // 20: 0x46c1c0
	void AutoSolve() override;                                                       // 22: 0x46c4a0
	void ShowHint(bool on) override;                                                 // 25: 0x46c7d0
	bool SaveState(Directory *dir) override;                                         // 26: 0x46c4b0
	bool Restart() override;                                                         // 27: 0x46c480

	// TU 32
	bool LoadSki(Directory *dir, const std::string &file);     // 0x460a50
	bool SaveSki(Directory *dir, const std::string &file);     // 0x460c30
	bool InitPiece(int i);                                      // 0x460fb0
	bool LoadLevel(const std::string &name, Directory *dir);   // 0x461440
	void CheckSolved();                                         // 0x4617b0
	void InvalidatePiece(int i);                                // 0x461cc0
	void RenderPieceRotation(int i, bool refresh);              // 0x461d20 (M37: the turned picture and the selection's brackets)
	void InvalidateDraggedPiece();                              // 0x4624e0
	void RefreshTrays(bool force);                              // 0x462560 (M37: the table, the tops' shadows and pictures)
	void PaintLayers(bool full, int st = -1, int lay = -1);     // 0x462720 (M37: the view, its dirty region and the warp render)
	void Redraw(bool full, int st = -1, int lay = -1);          // 0x462d90
	void RedrawSkinRect(pbwin::RECT r);                         // M37: 0x462dc0
	void RedrawWindowRect(const pbwin::RECT &r);                // M37: 0x462e70
	void RedrawUpdateRegion();                                  // M37: 0x462ee0
	void OnPaint(pbwin::PAINTSTRUCT &ps);                       // M37: 0x46c010
	void DrawLayerClipped(const Layer &l, Surface &dst, const Region &clip);   // M37: SpriteLayer::DrawAllToDC 0x50c6a0 under a GDI clip
	Region LayerUpdateRegion(Layer &l);                         // M37: SpriteLayer::UpdateRegion 0x50cd30 (empty `ok` = the NULL region)
	bool m_layerRegionOk = true;                                // (UpdateRegion's result was a region)
	void LiftPiece(int i);                                      // 0x462f20
	void OnDragEnd(int i);                                      // 0x462f80
	void OnDragBegin(int i);                                    // 0x462fb0
	void RestorePieceOrigin(int i);                             // 0x463000
	void OnEscape();                                            // 0x463070
	void OnDragMove(int i, pbwin::POINT pt);                    // 0x4630b0
	void LoadSkinImage(const std::string &name, Directory *dir);   // 0x463510
	void UpdateCaption();                                       // 0x463b90
	void UpdateSnapGrid();                                      // 0x463c40
	void ResetPieceToInitial(int i);                            // 0x463de0
	void PlacePieceAtFinal(int i, bool z);                      // 0x463f30
	bool SelectFirstTrayPiece(bool a);                          // 0x464020
	void RestartLevel();                                        // 0x4640c0 (C3DSkinObject::Restart; the slot-27 Restart is v27 0x46c480)
	void SolveAll();                                            // 0x464170
	void FreeLevel();                                           // 0x4641d0
	void Nudge(int dx, int dy);                                 // 0x464cf0 / 0x464e20 / 0x464f50 / 0x465080
	int PieceIndexInLayer(int i);                               // 0x466b90
	void SelectPiece(int i, bool flag);                         // 0x466d40
	int SegmentAtPoint(pbwin::POINT p) const;                   // 0x466de0
	void RedrawLayer(int i) { Redraw(false, i); }               // 0x466e30
	bool SetPieceOnBoard(int i, int type, int idx);             // 0x466e50
	bool SetPieceInTray(int i, int slot);                       // 0x466f40
	bool SetPieceFloating(int i, int state);                    // 0x467020
	bool MovePieceTo(int i, int type, int val);                 // 0x4670c0
	void BringPieceToFront(int i);                              // 0x467170
	bool SetLiftedState(int i);                                 // 0x4671c0
	bool ClearTransientState(int i);                            // 0x467270
	Layer *ContainerOfPiece(int i);                             // 0x4672e0
	void RotateSelected(bool fwd);                              // 0x467370 (fwd: RotationStepUp 0x467410 = rot - 1; else 0x4673e0 = rot + 1)
	bool SnapPiece(int i, pbwin::POINT pt);                     // 0x467440
	bool IsPieceCorrect(int i) const;                           // 0x4677b0
	int TrayTopPieceAtPoint(int tray, pbwin::POINT pt);         // 0x467860
	int FindPieceAtPoint(pbwin::POINT pt);                      // 0x4678d0
	bool LoadSounds();                                          // 0x467a00
	void UnloadSounds();                                        // 0x467c70
	void PlaySoundId(int which);                                // 0x467cd0
	void OnScroll(int tray, bool up);                           // C3DSkinTray::OnScrollUp 0x467e50 / OnScrollDown 0x467ee0
	int Cur() const { return m_selected >= 0 ? m_selected : 0; }   // inline (TU 36): m_selected, else piece 0
	// the notifier (CSpriteMNotifier, vtable 0x5894c4)
	void NotifyOnSelect(int i);                                 // 0x461170
	void NotifyOnEvent(int i, int code);                        // 0x4611b0
	bool NotifyHitTest(int i, Vec pt);                          // 0x461210 (no mask on the disc: HasMask = 0 in every .ski)
	// the manipulator (TU 137)
	bool ItemSetPos(int i, Vec v);                              // SkinItem::SetPos 0x517c40
	bool ItemSetPosSnapped(int i, Vec off, Vec step);           // SkinItem::SetPosSnapped 0x517ce0
	void ItemSelect(int i, bool on);                            // SkinItem::Select (inline) / 0x51a140
	void ManipInsertByZ(int i, float z);                        // 0x518930
	void ManipSetZ(int i, float z);                             // 0x519d60
	bool ManipBeginTrayDrag(int i, const float d[2]);          // 0x518a10
	bool ManipBeginManipulate(int i, Vec pt);                   // 0x518af0 (mode 1, adding 0: the play's only call)
	bool ManipClickSelect(int x, int y);                        // 0x518f80 (mode 1, adding 0)
	bool ManipHitTest(int x, int y, int *out);                  // 0x519120
	bool ManipEndManipulate();                                  // 0x519280
	bool ManipDrag(int x, int y);                               // 0x519460 (mode 1)
	// TU 33
	void OnLButtonDown(pbwin::WPARAM keys, pbwin::POINT pt);    // 0x46ad70
	void OnLButtonUp(pbwin::WPARAM keys, pbwin::POINT pt);      // 0x46b1b0
	void OnMouseMove(pbwin::WPARAM keys, pbwin::POINT pt);      // 0x46b3c0
	bool OnSetCursor();                                         // 0x46b750
	void OnKeyDown(unsigned key);                               // 0x46b910
	void OnMouseWheel(short d);                                 // 0x46c230
	bool SetLessonStep(int n);                                  // 0x46c550
	void SelectCamera(int n);                                   // 0x46c6b0
	void TrayButtonMouse(int tray, pbwin::UINT msg, pbwin::POINT pt);   // C3DSkinTray::ForwardMouse 0x468310 -> CScrButton::WndProc 0x470bb0
	// the screen regions (SkinRegions +0x2844)
	int RegionHit(pbwin::POINT p) const;                        // 0x51a300 (inclusive edges, first match)
	bool RegionToLocal(pbwin::POINT in, pbwin::POINT &out, int id) const;   // 0x51a3e0
	pbwin::RECT RegionRect(int id) const;

	Warp m_warp;                    // +0x154
	int m_tableW = 0, m_tableH = 0; // +0x285c m_tableImage (302.bmp): its size (RefreshTrays' invalidation)
	int m_imageW = 0, m_imageH = 0; // +0x1b8 the flat skin's size
	int m_viewW = 0, m_viewH = 0;   // +0x1c0 m_view (Create(image w, h))
	Surface m_tableImage;           // M37: +0x285c (302.bmp, 16 bit)
	Surface m_trayImages[4];        // M37: the selection's brackets bracket0..3.bmp (key mask 0xff0000, 16 bit)
	Surface m_image;                // M37: +0x1b8 the flat skin (3DSkin_back, 16 bit)
	Surface m_view;                 // M37: +0x1c0 the skin with the pieces (the warp's texture)
	std::vector<Piece> m_pieces;    // +0x1c8 (new C3DSkinPiece[100] when ObjectCount > 0)
	std::vector<Layer> m_layers;    // +0x1cc (new C3DSkinSegmentLayer[20] when SegmentCount > 0)
	Tray m_trays[4];                // +0x1d0
	// SkinManip +0x1d4 (selMode 0: the constructor's m_manip(1, 0))
	std::list<int> m_manipItems;    // +0x1d4 the items by z (ascending)
	int m_manipMode = 0;            // +0x1e0
	bool m_manipMoved = false;      // +0x1e5
	int m_manipCur = -1;            // +0x1ec
	int m_pressX = 0, m_pressY = 0; // +0x204
	int m_grabX = 0, m_grabY = 0;   // +0x218 m_manip.m_grab
	int m_prevX = 0, m_prevY = 0, m_curX = 0, m_curY = 0;
	Vec m_snap;                     // +0x224
	Layer m_floating;               // +0x244
	bool m_bClip = false;           // +0x268
	pbwin::POINT m_dragGrab{0, 0};  // +0x274 m_grab (LiftPiece: minus the manipulator's)
	bool m_bDragOrigin = false;     // +0x27c
	Vec m_originPos;                // +0x280
	int m_originState = 0, m_originSlot = 0, m_originSegment = 0;
	float m_originZ = 0;
	int m_sel = -1;                 // +0x298 (the dragged piece; -1 none)
	int m_selected = -1;            // +0x29c
	int m_curState = -1;            // +0x2a0
	bool m_bDrag = false, m_bMulti = false, m_bHint = false;   // +0x2b4 .. +0x2b6
	bool m_bSolved = false;         // +0x2b7
	bool m_bSound = false;          // +0x2b8
	bool m_bLocked = false;         // +0x2b9
	bool m_bNoPaint = true;         // +0x2ba
	float m_zNext = 0;              // +0x2bc
	int m_nCamera = 0;              // +0x2c0
	int m_nLessonStep = 0;          // +0x2c4
	Config m_cfg;                   // +0x2c8
	std::vector<std::pair<pbwin::RECT, int>> m_regions;   // +0x2844
};
OuterLayerObject *Live();           // the open puzzle when it is an Outer Layer puzzle
void TurnPicture(Surface &dst, Surface &src, int rot);   // M37: RenderPieceRotation 0x461d20's pixel copies (the emulator case calls it too)

// the hook's texts (build/REF27/hook/testhook.cpp th_olstate / th_dumpouterlayer; docs/EVENT_LOG_V9_DRAFT.md 2.1 / 2.2)
std::string HookStateText(OuterLayerObject &o);
std::string HookDumpText(OuterLayerObject &o, int ox, int oy);   // ox, oy = the puzzle window's origin in the main window's client area
bool HookTarget(OuterLayerObject &o, int i, int &px, int &py);   // th_oltarget (puzzle window coordinates)

} // namespace ol
} // namespace pb
#endif
