// pb/slices.h -- milestone M16 (engineer PORT16), FIRST PART: the Slices puzzle (type 8 "SLICE", the exe's CLambChopsObject / "Lamb
// Chops") as TEXT: the puzzle folder's object (OBJECT.WRL, VRML 1.0) read and prepared, its parts, the groups and their neighbours,
// state.txt, the merge of a record's parts, the placement on the table, the turns and the join rule. docs/understanding/SCENE3D.md.
// Sources: src_tu/tu083_sliceboard.cpp (TU 83, the board: globals g_005be0d8 parts, g_005be110 groups, g_005be798 the selected group),
// tu089_slicescene.cpp (the scene API), tu090_qvlib.cpp .. tu095 (the VRML reader and its prepare pass), tu098_xformmath.cpp (Xform),
// tu099_trigtables.cpp (the degree sine table), tu085_slicerendb.cpp (renderer back end B: the part's view from its matrix, the
// eight view boxes).
// The exe keeps the board in globals of TU 83; the port keeps them in one block, Board, with the exe's names in the comments.
// FLOAT RULE (docs/PORT_M16.md): the exe runs the x87 at 53 bits (`fpu: cw 027f/023f`); every float operation of these functions is
// one x87 operation on float (or int) operands whose result VC stores to a float (read in the exe's code: e.g. 0x4c2970 stores every
// product and sum through `fstp dword`). A single operation on two floats rounded once to 53 bits and then to 24 equals the float
// operation (the exact product / sum of two floats fits 53 bits); the port therefore computes in double and rounds to float at every
// store the exe makes (F() below), and an int / int quotient as (float)((double)a / b) as the exe's fild / fdiv / fstp.
// PORTED AS TEXT (PORT16): the board's rules, the end positions of the animations, the win sequence 0x4c6740, HintStep 0x4c6b40,
// Restart 0x4c5590.
// PORTED BY PORT18 (docs/PORT_M18.md, slices_render.cpp): renderer back end B (the sprites with their images and masks 0x4c8550, the
// painter's order 0x4c8f50 .. 0x4c9520, SetMatrix 0x4c9d20, the highlight 0x4c9ba0 / 0x4c9cc0, the projection 0x4ca160 and Draw
// 0x4c9fc0, the mask-exact pick 0x4ca350, the background 0x4ca540, the view boxes 0x4ca690), the markers 0x4c4fe0 / 0x4c6060 /
// 0x4c2870, PickAt 0x4c2680 and the pointer's ray to the table (RayToBoard: the steps of 0x4c5be0 / 0x4c7210).
// PORTED BY PORT19 (docs/PORT_M19.md, slices_mouse.cpp): the mouse 0x4c7210 and OnMouseMove 0x4c5be0 whole (the pick and the ray wired
// in, the drag start, the squares while dragging, the cursors, the sounds), Redraw 0x4c4320 and the animations 0x4c64b0 / 0x4c6200 /
// 0x4c61c0 / 0x4c6450 with their frames on the board's clock. The by-effect entries Press / Release / RightPress of PORT16 are gone: the
// replay presses by pixels.
// PORTED BY PORT20 (docs/PORT_M20.md, pb/lambchops.h, slices_window.cpp): the play window CLambChopsObject 0x4bf4e0 .. 0x4c0f10 and the
// Qz platform layer it drives; LaunchPuzzle's type 8 starts it. The board gives the platform its sounds, cursors and capture through
// soundOut / cursorOut / captureOut, and its drawn region through lastDirty (Redraw's InvalidateRgn).
#ifndef PB_SLICES_H
#define PB_SLICES_H

#include "pb/sprite.h"
#include "pb/test_log.h"

#include <cstdint>
#include <functional>
#include <list>
#include <memory>
#include <string>
#include <vector>

namespace pb {
class Directory;
namespace slices {

inline float F(double v) { return (float)v; }   // a store to a float (the FLOAT RULE above)

struct Vec3 {
	float x = 0, y = 0, z = 0;
	Vec3() = default;
	Vec3(float a, float b, float c) : x(a), y(b), z(c) {}
};

// SliceOri (8 bytes): flip (+0, 180 degrees about Z) and quarter turns about Y (+4, not reduced mod 4)
struct Ori {
	uint8_t flip = 0;
	int32_t rot = 0;
	Ori() = default;
	Ori(uint8_t f, int32_t r) : flip(f), rot(r) {}
};
inline Ori OriNeg(const Ori &a) { return Ori(a.flip, -a.rot % 4); }                      // 0x4c6fc0 (C remainder)
inline Ori OriAdd(const Ori &a, const Ori &b) { return Ori((uint8_t)(a.flip ^ b.flip), a.rot + b.rot); }   // += 0x4c31b0
inline Ori OriSub(const Ori &a, const Ori &b) { return OriAdd(a, OriNeg(b)); }           // -= 0x4c31d0

struct Box { Vec3 lo, hi; };                                                              // V3BBox

// ---------------------------------------------------------------- the transform (Xform, 0x8c bytes in the exe; TU 98)
struct Mat4 {
	float v[16];
	void XformVector(float *out, const float *in) const;   // 0x4dc0f0  out = M(3x3) * v
	void XformPoint(float *out, const float *in) const;    // 0x4dc180  out = M(3x4) * (v, 1)
	void Identity();
};
struct Xform {
	int kind = 0;                      // 0 unset = identity, 1 identity, 2 linear 3x3, 3 affine, 4 general
	bool invValid = true, singular = false;
	Mat4 m{}, inv{};
	bool dirty = true, ortho = true;
	Xform() = default;
	explicit Xform(const float *src) { dirty = false; SetFromArray(src); }   // inline load (0x4dc320)
	Xform(Vec3 pos, Ori ori);                       // 0x4c23b0: flip (180 about Z), quarter turns about Y, then the translation
	static Xform Raw16(const float *v);             // 0x4dc260 called as a constructor (kind 4, classified)
	void Reset();                                   // 0x47ba30 / the inline reset
	void Assign(const Xform &s);                    // 0x4dc370
	void SetFromArray(const float *src);            // 0x4dc320
	void SetIdentity();                             // 0x4dc400
	void PostMultiply(const Xform &o);              // 0x4dc450  this = this * o
	void Translate(const float *v);                 // 0x4dc650
	void RotateY(float deg);                        // 0x4dc870
	void RotateZ(float deg);                        // 0x4dcb00
	bool DropTranslation();                         // 0x4dd810
	void Transpose();                               // 0x4dd870
	void Classify();                                // 0x4dd960
	void Apply(float *out, const float *in) const;  // the inline point transform of the callers (kind 0/1 copy, 2 vector, else point)
	void ApplyVector(float *out, const float *in) const;   // the inline direction transform (kind 0/1 copy, else vector)
};
float SinD(float deg);                              // the degree sine table g_005c3aa8 (TU 99) and its Lookup 0x4dbf90
const float *SinDTable();                           // PORT36: the table's 2052 floats in g_005c3aa8's layout (lo, hi, step, scale, t[2048])

// ---------------------------------------------------------------- the VRML scene (the parts of QvLib the game's files need)
// What is read (tu090 reader rules, SCENE3D.md 3.1): `#` comments, the header line, Separator / Group (children), DEF names, the
// fields of MatrixTransform, Coordinate3, Normal, NormalBinding, IndexedFaceSet, SpotLight, PointLight, DirectionalLight; any other
// node class fails the load (PORT: the exe has 14 classes; Texture2 / Transform / Label / LightModel are in no shipped file:
// docs/PORT_M16.md job 4 proves it on every OBJECT.WRL of the data).
struct Node {
	enum Kind { Group, Separator, MatrixTransform, Coordinate3, Normal, NormalBinding, IndexedFaceSet, Light } kind = Group;
	std::string def;                                // the DEF name as written (the exe prefixes a leading digit with `_`; FindPart too)
	std::vector<std::unique_ptr<Node>> children;
	float matrix[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};   // MatrixTransform (file order: row vectors)
	std::vector<Vec3> points;                       // Coordinate3
	std::vector<int32_t> coordIndex;                // IndexedFaceSet
	bool hasBox = false;                            // +0x18
	Vec3 worldMin, worldMax, boxMin, boxMax;        // +0x1c / +0x28 / +0x34 / +0x40
};
struct Scene {
	std::unique_ptr<Node> root;                     // the wrapping Separator of SliceScene::Load 0x4cef10
	std::string error;                              // why the reader stopped (empty: read)
	bool Read(const std::string &text);             // LoadVrmlFile 0x4d9b70 + SliceScene::Load 0x4cef10 (wrap, one prepare pass)
	Node *FindPart(const std::string &name) const;  // SliceScene::FindPart 0x4cf020 (Partfinding: a Separator by its DEF name)
	static Node *TransformOf(Node *part);           // SliceScene::GetTransformNode 0x4cf120 (Gettransform: the first MatrixTransform)
};

// ---------------------------------------------------------------- the board (TU 83)
struct Group;
struct SpriteB;
struct Part {                                       // SlicePart, 0x60 bytes in the exe
	std::string name;                               // +0x00 "%dobj"
	Node *node = nullptr;                           // +0x10
	Node *xform = nullptr;                          // +0x14 its MatrixTransform
	SpriteB *sprite = nullptr;                      // +0x18 the renderer's part (+0x1c its transform handle: the same, 0x4cbd00)
	Vec3 home;                                      // +0x20 the solved position (the VRML translation)
	Ori homeOri;                                    // +0x2c
	Vec3 off;                                       // +0x34 offset from its group's centre
	Ori rel;                                        // +0x40 orientation relative to its group
	Box box;                                        // +0x48 local bounds
};
struct Group {                                      // SliceGroup, 0x58 bytes
	std::list<Part *> parts;                        // +0x00
	std::list<Group *> nbrs;                        // +0x0c groups it may join
	Vec3 centre;                                    // +0x18 part-count weighted centre (solved frame)
	Vec3 pos;                                       // +0x24 position on the board
	Ori homeOri;                                    // +0x30
	Ori ori;                                        // +0x38 current orientation
	Box box;                                        // +0x40 bounds about the centre
};
// ---------------------------------------------------------------- renderer back end B (TU 85, src_tu/tu085_slicerendb.cpp; PORT18)
// The board draws through the facade g_005be788 (TU 84) whose kind 0 is back end B (back end A, TU 86, is never created: the facade's
// constructor gets kind 0 from the static initializer of g_005be788). A part of the board is a SpriteB: eight pre-rendered views (two
// flips x four quarter turns), each a CSprite with a 1-bit mask, a highlighted (tinted) copy of the current view while its group is
// selected, and eight view boxes for the painter's order. The view keeps the shown parts in a depth-ordered list (painter's insertion
// 0x4c8f50 with the order test 0x4c9190 / 0x4c91d0 and the re-sort window 0x4c93e0) and draws them through a SpriteLayer at
// z = -depth; the pick 0x4ca350 is mask-exact.
// FLOAT RULE (read per function in the exe's instructions, docs/PORT_M18.md): noted at each function in slices_render.cpp.
struct SpriteB {                                    // SliceSpriteB, 0x15c bytes
	std::list<SpriteB *>::iterator it;              // +0x00 its node in the view's depth-ordered list
	Vec3 pos{0, 0, 0}, dir{1, 0, 0}, up{0, 1, 0};   // +0x04 / +0x10 / +0x1c world position, local x axis, local y axis (SetMatrix)
	int flip = 0, rot = 0;                          // +0x28 / +0x2c the view
	int highlighted = 0, hlFlip = 0, hlRot = 0;     // +0x30 / +0x34 / +0x38 the highlighted copy and the view it was made for
	float depth = -3.402823466e+38f;                // +0x3c the painter's key (-FLT_MAX until inserted)
	bool dirty = true;                              // +0x40 re-layer on the next Draw
	std::unique_ptr<pb::Sprite> img[2][2][4];       // +0x44 [highlighted][flip][rot] (the exe news each CSprite; PORT: owned here)
	Box bounds[8];                                  // +0x84 [flip * 4 + rot] the local box of each view (SetBounds 0x4ca690)
	int hit = 0;                                    // +0x144 set by Pick
	bool shown = true;                              // +0x148 in the sprite layer
	std::string name;                               // +0x14c
	pb::Sprite *Image();                            // 0x4c8f20 the current image
};

class RendererB {                                   // SliceRendererB (0x4c9540) and its SliceViewB (0xc0 bytes)
public:
	// Open 0x4c99b0 = Init 0x4c96f0 (the client size of the engine's window, the extents, eye / target / direction, the list and the
	// layer emptied) + the directory pair. PORT: W and H are given (the exe asks GetClientRect of the puzzle window: 648 x 540); the
	// directories may be null (a board without images: the tests of the rules; every image load then fails, the sprites have none).
	void Open(int w, int h, pb::Directory *puzzleDir, pb::Directory *commonDir);
	bool Clear();                                   // 0x4c99e0
	SpriteB *AddPart(const std::string &name);      // 0x4c9a60 (the sprite's constructor 0x4c8550)
	void Hide(SpriteB *s);                          // 0x4c9b00
	void Show(SpriteB *s);                          // 0x4c9b30
	void Highlight(SpriteB *s);                     // 0x4c9ba0
	void Unhighlight(SpriteB *s);                   // 0x4c9cc0
	void SetMatrix(SpriteB *s, const float *m);     // 0x4c9d20
	void SetBounds(SpriteB *s, Vec3 lo, Vec3 hi);   // 0x4ca690
	// 0x4c9fc0: dirty parts re-layered, every sprite moved to the projection of its part, the layer painted into BACK (PORT: null
	// = the positions only, nothing painted). Returns the layer's dirty region (the exe's HRGN).
	const std::vector<pb::Rect> *Draw(pb::Surface *back);
	SpriteB *Pick(float fx, float fy);              // 0x4ca350 (fractions of the window, y from the bottom)
	void SetBackground(const std::string &name);    // 0x4ca540
	// the projection of 0x4ca160 and the sprite's top-left corner as Draw (float) and Pick (int, truncated) compute it
	static Vec3 Iso(const Vec3 &w);                 // SliceIsoB 0x4ca160
	void DrawCorner(const Vec3 &pos, unsigned sw, unsigned sh, float &x, float &y) const;   // Draw's float corner
	void PickCorner(const Vec3 &pos, unsigned sw, unsigned sh, int &x, int &y) const;       // Pick's int corner

	float extentX = 0, extentY = 0;                 // +0x00 / +0x04 world size of the window
	std::list<SpriteB *> parts;                     // +0x08 the painter's order
	pb::SpriteLayer layer;                          // +0x14
	pb::Sprite background;                          // +0x38
	int width = 0, height = 0;                      // +0x80 / +0x84 client size
	Vec3 eye, target, viewDir;                      // +0x88 / +0x94 / +0xa0
	pb::Directory *puzzleDir = nullptr, *commonDir = nullptr;   // +0xbc the directory pair (SliceDirs)
	std::list<std::unique_ptr<SpriteB>> store;      // PORT: the owner of the sprites (the exe news and deletes them)

private:
	void InsertSorted(SpriteB *p);                  // 0x4c8f50
	bool Before(SpriteB *a, SpriteB *b) const;      // 0x4c9190
	bool Behind(SpriteB *a, SpriteB *b) const;      // 0x4c91d0
	bool Resort(unsigned a, unsigned b);            // 0x4c93e0
	double Depth(SpriteB *s) const;                 // 0x4c9520 (returned in st0: not rounded to a float)
	SpriteB *NewSprite(const std::string &name);    // the constructor 0x4c8550
};
extern float g_minGap;                              // g_005af660: the smallest key gap seen (process-wide in the exe, never reset)

// the pointer's ray to the table (the same steps in OnMouseMove 0x4c5be0 and in the mouse's button up 0x4c7210): the window point
// (fractions, y from the bottom) unprojected along the view onto the table; X, Z = the table point (x, -z of the board); the result
// says whether the point lies on the 10 x 10 cells (the exe's test before its snap). EX / EY = the view's extents (g_005be820 / 824).
bool RayToBoard(float fx, float fy, float ex, float ey, float &x, float &z);

struct Board {
	Scene scene;                                    // g_005be780 / g_005be7a8
	std::vector<std::unique_ptr<Part>> partStore;   // (the exe news each)
	std::vector<std::unique_ptr<Group>> groupStore;
	std::list<Part *> parts;                        // g_005be0d8
	std::list<Group *> groups;                      // g_005be110
	RendererB rend;                                 // g_005be788 (the facade's back end B)
	struct Marker { SpriteB *sprite = nullptr; bool shown = false; };   // E12: the renderer's part, its transform handle (the same), shown
	Marker okSquares[10][10], badSquares[10][10];   // g_005be2d0 (hi_square: the footprint fits) / g_005bdc28 (hi2_square: blocked)
	Group *selected = nullptr;                      // g_005be798
	int adjacency = 0;                              // g_005be0e4 adjacency.txt exists
	int stateResult = -1;                           // LoadState's result for state.txt (0 read; 1 no file; 2 / 4 bad record)
	int stateRecords = 0, stateMerged = 0;          // PORT test counters: records read, records naming more than one part
	std::string stateText, initStateText;           // PORT: the files' text (the exe re-opens them at Restart)
	bool hasState = false, hasInitState = false;
	Group *occupancy[10][10] = {};                  // g_005be128 (the exe stores the group pointer as an int)
	pb::TestLog<std::string> log;                   // PORT test hook: sounds and what the board did

	// loading (SliceBoard_Init 0x4c4050 / Build 0x4c4370 / LoadState 0x4c32d0). PORT18: the renderer is opened first by OpenView (the
	// facade's Open with the window size and the directory pair, then SetBackground "background", as Init does before the object);
	// a board loaded without OpenView has a renderer without images (the rule tests)
	void OpenView(int w, int h, pb::Directory *puzzleDir, pb::Directory *commonDir);
	bool Load(const std::string &wrl, const std::string *stateTxt, const std::string *initStateTxt, bool adjacencyExists);
	void MakeMarkers();                             // 0x4c4fe0 (the end of Build): the 2 x 100 footprint squares
	void ShowFootprintSquares(const Group *g, float px, float py, int mode);   // 0x4c6060 (mode 1 ok 0x4c6030, 2 blocked 0x4c6190)
	void AddPart(Node *node, const std::string &name);   // 0x4c3950
	int LoadState(const std::string &text);         // 0x4c32d0
	Group *FindGroupByPartName(const std::string &name);   // 0x4c36b0
	Group *MergeCompatible(std::list<Group *> &l, Group *p);   // 0x4c28c0
	void Join(Group *a, Group *b);                  // 0x4c2970 SliceGroup_Join: b into a
	// the group's members
	void SetPos(Group *g, Vec3 p);                  // 0x4c2220 (slices_mouse.cpp: the frames' trace)
	void SetPosOri(Group *g, Vec3 p, Ori o);        // 0x4c2250
	void PushPartMatrix(Part *p, const Xform &m);   // 0x4c2480 (+ the renderer's SetMatrix 0x4c9d20)
	static float BottomOffset(const Group *g);      // 0x4c2560
	void PlaceOnTable(Group *g, float dy);          // 0x4c25a0
	static float FootprintRadius(const Group *g);   // 0x4c4be0
	// rules
	static bool IsNeighbour(const Group *g, const Group *v);   // 0x4c6720
	static bool CanJoin(const Group *a, const Group *b);       // 0x4c6680
	bool IsSolved() const { return groups.size() <= 1; }       // 0x4c6c00
	void ClearOccupancy();                          // 0x4c2850
	void RebuildOccupancy();                        // 0x4c4aa0
	void FillFootprint(Group *g, float px, float py, Group *val);   // 0x4c4b40
	bool CanPlace(const Group *g, float px, float py) const;   // 0x4c4e00
	static bool CellInPlayArea(int i, int j) { int s = i + j; return s >= 4 && s <= 14; }   // 0x4c4ed0
	static void FootprintCells(float px, float py, float r, int &x0, int &y0, int &size);   // 0x4c4c50
	static void SnapToGrid(float px, float py, const Group *g, float &ox, float &oy);       // 0x4c4ef0
	void FlipSelected();                            // 0x4c7010
	void RotateSelectedPlus();                      // 0x4c70a0
	void RotateSelectedMinus();                     // 0x4c7110
	void Select(Group *p);                          // 0x4c7180
	void HideFootprintSquares();                    // 0x4c2870
	void JoinSelectedInto(Group *o);                // 0x4c6c10 (AnimateJoin 0x4c6d30, Join, the snap, the slide 0x4c64b0)
	void AnimateJoin(Group *a, Group *b);           // 0x4c6d30 (a lifted by the slide 0x4c64b0, b to its joined place by 0x4c61c0)
	void PlayWinSequence();                         // 0x4c6740
	int HintStep();                                 // 0x4c6b40
	void Restart();                                 // 0x4c5590
	Group *PickAt(float fx, float fy);              // 0x4c2680: the group of the part the renderer's Pick returns
	int GroupIndex(const Group *g) const;

	// ---------------------------------------------------------------- PORT19: the mouse 0x4c7210 / 0x4c5be0 and the animations, whole
	// (slices_mouse.cpp). The window point is given as the exe's event carries it (Qz_FillMouseEvent 0x4c1490: fractions of the puzzle
	// window, y from the bottom: WindowFractions below); the board finds the group under the pointer (PickAt) and the table point (the
	// ray) itself. Return codes as the exe: 1 solved, 2 picked, 3 moved, 4 joined, 5 rotated, 6 flipped, 0 nothing.
	// msg: 0x201 / 0x203 left down (double click alike), 0x202 left up, 0x204 / 0x206 right down, 0x200 move (key & 1 = the left button
	// held), 0x102 a character (0x13 = Ctrl+S: the designer's state.txt writer 0x4c3730, PORT: not ported, below). The exe's event time
	// (its third argument) is never read by 0x4c7210: not taken.
	int OnMouse(int msg, int key, float x, float y);   // 0x4c7210
	void OnMouseMove(double t = 0);                 // 0x4c5be0 (every idle frame of the play window, and RefreshBoard 0x4c02b0)
	static void WindowFractions(int px, int py, int w, int h, float &fx, float &fy);   // Qz_FillMouseEvent 0x4c1490
	void Redraw();                                  // 0x4c4320: the renderer's Draw (into BACK), then the window's update (PRESENT)
	void AnimateSlide(Group *g, Vec3 a, Vec3 b, float t);           // 0x4c64b0: straight from a to b in t seconds
	void AnimateJump(Group *g, Vec3 a, Vec3 b, float h, float t);   // 0x4c6200: a parabola through the height h
	void AnimateArcTo(Group *g, Vec3 a, Vec3 b, float t) { AnimateJump(g, a, b, b.y, t); }   // 0x4c61c0
	void AnimateHop(Group *g, Vec3 a, Vec3 b, float t);             // 0x4c6450: the height a.y + b.y, at least 4
	void PlaySound(uint32_t key);                   // QzPlatform::PlaySoundKey 0x4c1a00 (KEY = the exe's global that holds the sound)
	void SetCursor(int id);                         // QzPlatform::SetCursorHandle 0x4c1a70 (ID = the cursor's resource)
	double Clock() const { return clock ? clock() : 0.0; }   // QzDevice::GetTimeSeconds 0x4c13c0 = timeGetTime() * 0.001

	// the platform (QzPlatform g_005be7a4, QzDevice g_005be79c). PORT: the play window gives its clock and its window update; the tests
	// serve the clock with chosen values. The animations are the exe's blocking loops on this clock (docs/PORT_M19.md: why not frames
	// spread over idle ticks): each frame = SetPos twice, then Redraw.
	bool animate = false;                           // g_005be7a4 +0xc m_animate (the Animate toggle 0x2777; off: no frames)
	std::function<double()> clock;                  // GetTimeSeconds 0x4c13c0 (none: 0.0)
	std::function<void()> present;                  // the end of Redraw 0x4c4320: InvalidateRgn + UpdateWindow of the puzzle window
	pb::Surface *back = nullptr;                    // the back buffer Draw paints into (null: the places only)
	const std::vector<pb::Rect> *lastDirty = nullptr;   // PORT20: the region the last Draw returned (Redraw's InvalidateRgn: PRESENT reads it)
	std::function<void(uint32_t)> soundOut;         // PORT20: the platform's PlaySoundKey 0x4c1a00 (KEY = the board's global, as PlaySound)
	std::function<void(int)> cursorOut;             // PORT20: the platform's SetCursorHandle 0x4c1a70 (the cursor's resource id)
	std::function<void(bool)> captureOut;           // PORT20: SetCapture / ReleaseCapture of the puzzle window
	int cursor = 0x2780;                            // the platform's m_hCursor as its resource id (Init 0x4c4050 sets 0x2780)
	bool capture = false;                           // SetCapture / ReleaseCapture of the puzzle window
	// the mouse state (TU 83 globals)
	float curX = 0, curY = 0;                       // g_005bdc20 / g_005bdc0c the pointer (window fractions)
	float downX = 0, downY = 0;                     // g_005bdc10 / g_005bdc14 the press point
	double downTime = 0;                            // g_005bdc18 the press time (s)
	bool held = false;                              // g_005be2c8 the left button is held (set by the press, 0x200's MK_LBUTTON)
	bool clickedSelected = false;                   // g_005be7ac the press was on the selected group
	bool downOnBoard = false;                       // g_005be0fc
	bool dragging = false;                          // g_005bdc08
	bool redraw = false;                            // g_005be108 a redraw is due (OnMouseMove's end)
	double moveArg = 0;                             // g_005be790 / 794: OnMouseMove's argument (stored, read nowhere)
	bool traceFrames = false;                       // PORT test hook: `setpos` lines in LOG for every SetPos (the animations' frames),
	                                                // `mat` for every matrix the renderer is given, `redraw` for every Redraw
	// the board as the hook's dump writes it (src_test/testhook.cpp th_dumpslices) without the window origin and the click points
	std::string Text() const;
};
// the board's sounds, named by the exe's global that holds each (SliceBoard_Init 0x4c4050 loads them; three globals hold SL_Tick.wav)
enum : uint32_t {
	kSndSel = 0x5be2c4, kSndSelTick = 0x5be11c, kSndFlip = 0x5be104, kSndMove = 0x5be2bc, kSndBlocked = 0x5be120, kSndRight = 0x5be124,
	kSndWrong = 0x5be2cc, kSndRotat = 0x5be2b8, kSndTick = 0x5be2c0
};
const char *SoundName(uint32_t key);
// the board's cursors (resource ids; Init 0x4c4050: g_005be10c arrow 0x2780, g_005bdbf0 fits 0x2782, g_005be0e8 blocked 0x2783,
// g_005be100 over another group 0x277f)
enum { kCurArrow = 0x2780, kCurFits = 0x2782, kCurBlocked = 0x2783, kCurOver = 0x277f };
bool BoxesTouchVertically(const Vec3 &pa, const Box &ba, const Vec3 &pb, const Box &bb);   // 0x4c3c00
bool BoxesTouchSideways(const Vec3 &pa, const Box &ba, const Vec3 &pb, const Box &bb);     // 0x4c3e30

extern const float kBoard;                         // g_005af550 20.0 (board size in world units)
extern const float kTable;                         // g_005af554 -0.48 (table height)

} // namespace slices
} // namespace pb
#endif
