// slices_mouse.cpp -- milestone M19 (PORT19): the mouse of the Slices board WHOLE (src_tu/tu083_sliceboard.cpp, TU 83): the button handler
// SliceBoard_OnMouse 0x4c7210 and OnMouseMove 0x4c5be0 with the pick (PickAt 0x4c2680) and the pointer's ray (RayToBoard) wired in, the drag
// start, the footprint squares while dragging, the cursors and the sounds; Redraw 0x4c4320; the animations 0x4c64b0 (a straight slide) and
// 0x4c6200 (a jump: 0x4c61c0 "arc to", 0x4c6450 "hop") with their frames on the board's clock.
// READ IN THE EXE'S INSTRUCTIONS (build/PORT18/tools/d_mouse.txt, d_move.txt; build/PORT19 STATE.md): the stand-in texts of tu083 are partial
// rows; where a float step decides a value the instructions were followed. FLOAT RULE (pb/slices.h: the x87 at 53 bits = double; a store to
// a float = F()), per function at its place below. PROOF: tests/m16_emu.py --mouse / --anim run the exe's own 0x4c7210 / 0x4c5be0 / the
// animations on the same boards and inputs (docs/PORT_M19.md).
// THE ANIMATIONS stay the exe's blocking loops on the board's clock (PORT decision, docs/PORT_M19.md): each frame sets the group's place
// twice (SetPos 0x4c2220, as the exe) and calls Redraw; the loop ends when the clock has run T seconds. The play window gives the clock
// (Board::clock) and its window update (Board::present); with Animate off (Board::animate) only the end place is set (twice) and drawn.
#include "pb/slices.h"

#include <cmath>
#include <cstdio>
#include <cstring>

namespace pb {
namespace slices {

const char *SoundName(uint32_t key)
{
	switch (key) {
	case kSndSel: return "SL_Sel";
	case kSndSelTick: case kSndBlocked: case kSndTick: return "SL_Tick";
	case kSndFlip: return "SL_Flip";
	case kSndMove: return "SL_Move";
	case kSndRight: return "SL_Right";
	case kSndWrong: return "SL_Wrong";
	case kSndRotat: return "SL_Rotat";
	}
	return "?";
}

void Board::PlaySound(uint32_t key)   // QzPlatform::PlaySoundKey 0x4c1a00 (the port is silent: the request is logged)
{
	char b[48];
	std::snprintf(b, sizeof b, "sound %06x %s", (unsigned)key, SoundName(key));
	log.push_back(b);
	if (soundOut) soundOut(key);   // PORT20: the play window's platform (the handle the global holds -> Music_PlaySound 0x43c6b0)
}

void Board::SetCursor(int id)   // QzPlatform::SetCursorHandle 0x4c1a70: a handle 0 is ignored (every board cursor loads)
{
	if (!id) return;
	cursor = id;
	char b[24];
	std::snprintf(b, sizeof b, "cursor %04x", (unsigned)id);
	log.push_back(b);
	if (cursorOut) cursorOut(id);   // PORT20: the play window's platform (m_hCursor and SetCursor)
}

// Qz_FillMouseEvent 0x4c1490 (read in the exe): x = px / w in double, stored; y = 1.0 - py / h with the quotient kept, stored
void Board::WindowFractions(int px, int py, int w, int h, float &fx, float &fy)
{
	fx = F((double)px / (double)w);
	fy = F(1.0 - (double)py / (double)h);
}

void Board::SetPos(Group *g, Vec3 p)   // 0x4c2220: the group's place with its orientation (SetPosOri 0x4c2250)
{
	if (traceFrames) {
		uint32_t u[3];
		std::memcpy(u, &p, 12);
		char b[64];
		std::snprintf(b, sizeof b, "setpos %d %08x %08x %08x", GroupIndex(g), (unsigned)u[0], (unsigned)u[1], (unsigned)u[2]);
		log.push_back(b);
	}
	SetPosOri(g, p, g->ori);
}

// 0x4c4320: the facade's Draw (the renderer's dirty parts re-layered, every sprite placed, the layer painted into the back buffer), then
// InvalidateRgn of the returned region and UpdateWindow (PORT: PRESENT, the play window's)
void Board::Redraw()
{
	lastDirty = rend.Draw(back);
	if (present) present();
	if (traceFrames) log.push_back("redraw");
}

// ---------------------------------------------------------------- the animations (blocking loops on the board's clock, as the exe)
// 0x4c64b0 (read at 0x4c64b0 .. 0x4c6672). FLOAT RULE: inv = F(1 / t); d = F(b - a) per component; v = F(d * inv); then per frame with
// the elapsed time EL in st0 (a double, not rounded): s = F(v * el), p = F(s + a); the loop runs while t > el (el = clock - t0, the first
// frame at el = 0); the end place b set twice and drawn. Animate off: only the end.
void Board::AnimateSlide(Group *g, Vec3 a, Vec3 b, float t)
{
	if (animate) {
		float inv = F(1.0 / (double)t);
		Vec3 d(F((double)b.x - a.x), F((double)b.y - a.y), F((double)b.z - a.z));
		Vec3 v(F((double)d.x * inv), F((double)d.y * inv), F((double)d.z * inv));
		double t0 = Clock();
		double el = 0.0;
		if (t > 0.0) {
			do {
				Vec3 s(F(v.x * el), F(v.y * el), F(v.z * el));
				Vec3 p(F((double)s.x + a.x), F((double)s.y + a.y), F((double)s.z + a.z));
				SetPos(g, p);
				SetPos(g, p);
				Redraw();
				el = Clock() - t0;
			} while (t > el);
		}
	}
	SetPos(g, b);
	SetPos(g, b);
	Redraw();
}

// 0x4c6200 (read at 0x4c6200 .. 0x4c6449): a parabola from a.y through the height h to b.y. FLOAT RULE: hy = h - a.y kept (double);
// v = F(hy * -4); dy = F(b.y - a.y); the discriminant v * v - ((dy * hy) * 4) * 4 in double; r = sqrt(disc) - v when disc > 0, else -v;
// q = F(r * 0.5); dy = F(dy - q); inv = F(1 / t); x and z as the slide (F(F(vel * el) + a), el unrounded); y = F(((dy * f + q) * f) + a.y)
// with f = el / t (a double)
void Board::AnimateJump(Group *g, Vec3 a, Vec3 b, float h, float t)
{
	if (animate) {
		double hy = (double)h - a.y;
		float v = F(hy * -4.0);
		float dy = F((double)b.y - a.y);
		double disc = (double)v * v - ((double)dy * hy * 4.0) * 4.0;
		double r = disc > 0.0 ? std::sqrt(disc) - v : -(double)v;
		float q = F(r * 0.5);
		dy = F((double)dy - q);
		float inv = F(1.0 / (double)t);
		Vec3 d(F((double)b.x - a.x), F((double)b.y - a.y), F((double)b.z - a.z));
		Vec3 vel(F((double)d.x * inv), F((double)d.y * inv), F((double)d.z * inv));
		double t0 = Clock();
		double el = 0.0;
		if (t > 0.0) {
			do {
				Vec3 s(F(vel.x * el), F(vel.y * el), F(vel.z * el));
				Vec3 w(F((double)s.x + a.x), F((double)s.y + a.y), F((double)s.z + a.z));
				double f = el / t;
				w.y = F(((double)dy * f + q) * f + a.y);
				SetPos(g, w);
				SetPos(g, w);
				Redraw();
				el = Clock() - t0;
			} while (t > el);
		}
	}
	SetPos(g, b);
	SetPos(g, b);
	Redraw();
}

// 0x4c6450: the height h = b.y + a.y (one add, stored), at least 4.0
void Board::AnimateHop(Group *g, Vec3 a, Vec3 b, float t)
{
	float h = F((double)b.y + a.y);
	if (h < 4.0) h = 4.0f;
	AnimateJump(g, a, b, h, t);
}

// ---------------------------------------------------------------- the mouse 0x4c7210 (read at 0x4c7210 .. 0x4c7aae)
int Board::OnMouse(int msg, int key, float x, float y)
{
	int ret = 0;
	if (msg == 0x201 || msg == 0x203) {   // the press (a double click alike), 0x4c7a14
		curX = x;
		curY = y;
		downY = y;
		held = true;
		clickedSelected = false;
		downOnBoard = true;
		downX = x;
		downTime = Clock();
		dragging = false;
		Group *p = PickAt(x, y);
		if (selected && p == selected) clickedSelected = true;
		if (p) ret = 2;
		Select(p);
		redraw = true;
		return ret;
	}
	if (msg == 0x202) {   // the release
		curX = x;
		curY = y;
		held = false;
		if (!downOnBoard) {   // (a release without a press on the board: the press point and time are the release's)
			downX = x;
			downY = y;
			downTime = Clock();
		}
		downOnBoard = false;
		if (!dragging) {   // a click: on the selected group it flips it (0x4c790a)
			if (clickedSelected) {
				FlipSelected();
				ret = 6;
			}
			redraw = true;
			return ret;
		}
		capture = false;   // ReleaseCapture
		log.push_back("capture 0");
		if (captureOut) captureOut(false);
		SetCursor(kCurArrow);
		dragging = false;
		HideFootprintSquares();
		if (!selected) {   // 0x4c78e6
			PlaySound(kSndTick);
			redraw = true;
			return ret;
		}
		Group *p = PickAt(x, y);
		if (p && p != selected) {
			if (CanJoin(p, selected)) {   // the join
				JoinSelectedInto(p);
				PlaySound(kSndRight);
				ret = 4;
				if (IsSolved()) ret = 1;
			} else {
				// the bounce (read at 0x4c7335 .. 0x4c74e0): p hops 1.0 up and back, the dragged group h moves 3/4 of the way to it and
				// back, each move a slide of 0.25 s. FLOAT RULE: up.y = F(p.y + 1.0); m.x = F((h.x - up.x) * 0.75 + up.x) in ONE rounding
				// (the difference and the product stay in st0), m.z = F(F(F(h.z - up.z) * 0.75f) + up.z) (stored at each step), m.y = up.y
				Group *h = selected;
				Vec3 pp = p->pos, up = pp;
				up.y = F((double)pp.y + 1.0);
				AnimateSlide(p, pp, up, 0.25f);
				SetPos(p, up);
				Vec3 hp = h->pos;
				Vec3 m = up;
				m.x = F(((double)hp.x - up.x) * 0.75f + up.x);
				float dz = F(F((double)hp.z - up.z) * 0.75f);
				m.z = F((double)dz + up.z);
				AnimateSlide(h, hp, m, 0.25f);
				AnimateSlide(h, m, hp, 0.25f);
				SetPos(h, hp);
				AnimateSlide(p, up, pp, 0.25f);
				SetPos(p, pp);
				PlaySound(kSndWrong);
			}
		} else {
			// nothing else under the pointer: a drop on the free board when the pointer moved more than 0.02 of the window since the press
			// or 0.75 s passed. FLOAT RULE: dx = F(|x - downX|), dy likewise; dt = clock - downTime (a double); compared with the doubles
			// 0.02 / 0.75 (the drop when dx > 0.02 or dy > 0.02 or dt > 0.75)
			float dx = F(std::fabs((double)x - downX)), dy = F(std::fabs((double)y - downY));
			double dt = Clock() - downTime;
			if (dx > 0.02 || dy > 0.02 || 0.75 < dt) {
				float hx, hz;
				if (RayToBoard(x, y, rend.extentX, rend.extentY, hx, hz)) {
					Group *h = selected;
					float qx, qy;
					SnapToGrid(hx, hz, h, qx, qy);
					if (CanPlace(h, qx, qy)) {
						Vec3 cur = h->pos, n(qx, cur.y, -qy);
						if (cur.x != n.x || cur.y != n.y || cur.z != n.z) {
							AnimateHop(h, cur, n, 1.0f);
							SetPos(h, n);
							RebuildOccupancy();
							PlaySound(kSndMove);
							ret = 3;
						}
					} else {
						PlaySound(kSndBlocked);
					}
				} else {
					PlaySound(kSndTick);
				}
			}
		}
		// done (0x4c7897): the selected group's fitting squares at its place
		if (selected) ShowFootprintSquares(selected, selected->pos.x, -selected->pos.z, 1);   // 0x4c6030
		redraw = true;
		return ret;
	}
	if (msg == 0x204 || msg == 0x206) {   // the right button: select the group under the pointer, then turn the selection -1
		curX = x;
		curY = y;
		Group *p = PickAt(x, y);
		if (p) Select(p);
		if (selected) {
			RotateSelectedMinus();
			ret = 5;
		} else {
			PlaySound(kSndTick);
		}
		redraw = true;
		return ret;
	}
	if (msg == 0x102) {
		// a character: Ctrl+S (0x13) calls SliceBoard_SaveState 0x4c3730 on "state.txt" (g_005af588): the designer's writer of the board
		// into the puzzle folder (the platform's m_fileDir: the game's data). PORT: not ported (a designer tool; no shipped run needs it;
		// the port never writes into the game's data); the key returns 0 as the exe's, without a redraw.
		if (key == 0x13) log.push_back("Ctrl+S: the designer's state.txt writer 0x4c3730 (PORT: not ported)");
		return 0;
	}
	if (msg == 0x200) {   // the pointer moved: kept for OnMouseMove (no redraw)
		curX = x;
		curY = y;
		held = (key & 1) != 0;
		return 0;
	}
	return 0;
}

// ---------------------------------------------------------------- OnMouseMove 0x4c5be0 (read at 0x4c5be0 .. 0x4c602b)
// Called at every idle frame of the play window (CLambChopsObject::v09 0x4c0220) and by RefreshBoard 0x4c02b0. With a group selected and the
// press on the board: before a drag, the drag starts when the pointer moved more than 0.02 of the window or 0.75 s passed (FLOAT RULE as the
// release's: dx = F(|curX - downX|), dt = clock - downTime); with the button held (0x200's MK_LBUTTON) it starts (capture), else the release
// is made here (0x4c7210 with 0x202 at the pointer; its time argument is one more read of the clock). While dragging: the squares hidden;
// over another group the selected group's fitting squares at THAT group's place and the cursor 0x277f; else the ray to the table: off the
// cells the cursor 0x2783; on them the snapped point, its fitting (green, mode 1, cursor 0x2782) or blocked (red, mode 2, cursor 0x2783)
// squares. A due redraw is made at the end.
void Board::OnMouseMove(double t)
{
	moveArg = t;
	if (selected && downOnBoard) {
		float cx = curX, cy = curY;
		if (!dragging) {
			float dx = F(std::fabs((double)curX - downX)), dy = F(std::fabs((double)curY - downY));
			double dt = Clock() - downTime;
			if (dx > 0.02 || dy > 0.02 || 0.75 < dt) {
				if (held) {
					dragging = true;
					capture = true;   // SetCapture of the puzzle window
					log.push_back("capture 1");
					if (captureOut) captureOut(true);
				} else {
					(void)Clock();   // (the time argument of the call below, which 0x4c7210 never reads)
					OnMouse(0x202, 0, curX, curY);
				}
			}
		} else {
			redraw = true;
			HideFootprintSquares();
			Group *p = PickAt(cx, cy);
			if (p && selected != p) {
				SetCursor(kCurOver);
				ShowFootprintSquares(selected, p->pos.x, -p->pos.z, 1);   // 0x4c6030 on the selected group at p's place
			} else {
				float hx, hz;
				if (RayToBoard(cx, cy, rend.extentX, rend.extentY, hx, hz)) {
					float qx, qy;
					SnapToGrid(hx, hz, selected, qx, qy);
					bool ok = CanPlace(selected, qx, qy);
					if (ok) {
						ShowFootprintSquares(selected, qx, qy, 1);   // 0x4c6030
						SetCursor(kCurFits);
					} else {
						ShowFootprintSquares(selected, qx, qy, 2);   // 0x4c6190
						SetCursor(kCurBlocked);
					}
				} else {
					SetCursor(kCurBlocked);
				}
			}
		}
	}
	if (redraw) {
		redraw = false;
		Redraw();
	}
}

} // namespace slices
} // namespace pb
