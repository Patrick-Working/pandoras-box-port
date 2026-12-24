// slices_render.cpp -- milestone M18 (PORT18): renderer back end B of the Slices board (src_tu/tu085_slicerendb.cpp, TU 85): the part's
// sprite with its eight views and their masks (0x4c8550), the depth-ordered list of the view (0x4c8f50, 0x4c9190, 0x4c91d0, 0x4c93e0,
// 0x4c9520), the part placed by its matrix (0x4c9d20), the highlight (0x4c9ba0 / 0x4c9cc0), the isometric projection (0x4ca160) and
// Draw (0x4c9fc0), the mask-exact pick (0x4ca350), the background (0x4ca540), the view boxes (0x4ca690); and the pointer's ray to the
// table of the board's mouse functions (0x4c5be0 / 0x4c7210, TU 83).
// FLOAT RULE: the main thread runs the x87 at 53 bits (`fpu: cw 027f`), so one x87 operation equals the same double operation; the
// exe's stores to a float are F() here; values the exe keeps in a register stay double. Read per function in the exe's instructions
// (build/PORT18/tools/dis.py) and noted at each function; proven by tests/m16_emu.py --render (the exe's own code on the same inputs).
#include "pb/slices.h"

#include "pb/file.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <iterator>

namespace pb {
namespace slices {

float g_minGap = 1.0f;   // g_005af660 (initialised 1.0; the exe never resets it between puzzles: kept process-wide)

namespace {
const unsigned kNoAlphaKey = 0x2000000;   // g_005af65c: the mask key of a view without an alpha file (BuildMask 0x480670)
}

pb::Sprite *SpriteB::Image()   // 0x4c8f20
{
	if (highlighted == 0) return img[0][flip][rot].get();
	return img[highlighted][hlFlip][hlRot].get();
}

// ---------------------------------------------------------------- the view (Init 0x4c96f0, Open 0x4c99b0, Clear 0x4c99e0)
void RendererB::Open(int w, int h, pb::Directory *pd, pb::Directory *cd)
{
	width = w;
	height = h;
	// FLOAT RULE 0x4c9778: fild h; fmul 1/480 (double 0x58a7e8); fmul 14.0; fstp: extentY. Then fild w; fild h; fdivp; fmul extentY (a
	// float); fstp: extentX
	extentY = F((double)h * (1.0 / 480) * 14.0);
	extentX = F((double)w / (double)h * extentY);
	eye = Vec3(1000.0f, 500.0f, 1000.0f);
	target = Vec3(0, 0, 0);                  // g_005be808
	viewDir = Vec3(1.0f, 1.0f, 1.0f);
	parts.clear();
	layer.RemoveAllDirty();
	puzzleDir = pd;
	commonDir = cd;
}

bool RendererB::Clear()   // 0x4c99e0
{
	layer.RemoveAllDirty();
	parts.clear();
	store.clear();   // (the exe deletes every part of the list: all of them are in it)
	return background.Unload();
}

// ---------------------------------------------------------------- the part's sprite (the constructor 0x4c8550, read in the exe)
// The images of a part named N: view c = '1' .. '4' (flip 0, rot 0 .. 3) and '5' .. '8' (flip 1): "N_c.png" from the puzzle folder, else
// the common folder (16 bit after the load), else "N_c.bmp" from the puzzle folder, else the common folder (kept at its depth); the
// colour key 0xff00ff makes a first mask; then the mask "N_cA.png" (puzzle, common; then SetBitDepth(1), which FAILS in the exe and
// here: the mask stays as decoded) or "N_cA.bmp", else a mask built from the key 0x2000000. A view whose image is missing shares the first view's picture (for flip 0 only from the second view on:
// the exe tests i != 0 there, not for flip 1). A part whose name is already in the view's list shares all eight pictures of the first.
SpriteB *RendererB::NewSprite(const std::string &name)
{
	std::unique_ptr<SpriteB> up(new SpriteB);
	SpriteB *o = up.get();
	o->name = name;
	SpriteB *same = nullptr;
	for (SpriteB *s : parts)
		if (s->name == name) {
			same = s;
			break;
		}
	if (same) {
		for (int j = 0; j < 2; j++)
			for (int k = 0; k < 4; k++) {
				pb::Surface *src = &same->img[0][j][k]->img;
				o->img[0][j][k].reset(new pb::Sprite);
				if (src->HasPixels()) o->img[0][j][k]->SetSurface(src);
			}
	} else {
		auto load = [&](pb::Sprite *a, char c) {
			char f1[256], f2[256];
			bool ok = false;
			if (puzzleDir || commonDir) {   // PORT: a board without directories (the rule tests) loads nothing
				std::snprintf(f1, sizeof f1, "%s_%c.png", name.c_str(), c);
				ok = puzzleDir && a->Load(f1, puzzleDir, 0xff00ff);
				if (ok)
					a->img.SetBitDepth(16);
				else {
					ok = commonDir && a->Load(f1, commonDir, 0xff00ff);
					if (ok)
						a->img.SetBitDepth(16);
					else {
						std::snprintf(f1, sizeof f1, "%s_%c.bmp", name.c_str(), c);
						ok = puzzleDir && a->Load(f1, puzzleDir, 0xff00ff);
						if (!ok) ok = commonDir && a->Load(f1, commonDir, 0xff00ff);
					}
				}
			}
			if (ok) {   // LoadAlpha
				std::snprintf(f2, sizeof f2, "%s_%cA.png", name.c_str(), c);
				if (puzzleDir && a->img.LoadMask(f2, puzzleDir, 0, 0)) { a->img.Mask()->SetBitDepth(1); return true; }
				if (commonDir && a->img.LoadMask(f2, commonDir, 0, 0)) { a->img.Mask()->SetBitDepth(1); return true; }
				std::snprintf(f2, sizeof f2, "%s_%cA.bmp", name.c_str(), c);
				if (puzzleDir && a->img.LoadMask(f2, puzzleDir, 0, 0)) return true;
				if (commonDir && a->img.LoadMask(f2, commonDir, 0, 0)) return true;
				a->img.BuildMask(kNoAlphaKey);
				return true;
			}
			return false;
		};
		for (int i = 0; i < 4; i++) {
			pb::Sprite *a = new pb::Sprite;
			o->img[0][0][i].reset(a);
			if (!load(a, (char)('1' + i)) && i != 0 && o->img[0][0][0]->img.HasPixels()) a->SetSurface(&o->img[0][0][0]->img);
			pb::Sprite *b = new pb::Sprite;
			o->img[0][1][i].reset(b);
			if (!load(b, (char)('5' + i)) && o->img[0][0][0]->img.HasPixels()) b->SetSurface(&o->img[0][0][0]->img);
		}
	}
	store.push_back(std::move(up));
	return o;
}

SpriteB *RendererB::AddPart(const std::string &name)   // 0x4c9a60
{
	SpriteB *o = NewSprite(name);
	InsertSorted(o);
	layer.AddSprite(o->Image(), -o->depth);
	return o;
}

void RendererB::Hide(SpriteB *s)   // 0x4c9b00
{
	if (s->shown) {
		layer.RemoveSpriteDirty(s->Image());
		s->shown = false;
	}
}

void RendererB::Show(SpriteB *s)   // 0x4c9b30: out of the list and inserted again by its order
{
	if (!s->shown) {
		parts.erase(s->it);
		s->shown = true;
		InsertSorted(s);
		layer.AddSprite(s->Image(), -s->depth);
	}
}

// 0x4c9ba0: the current view's picture copied, made unique, tinted 0.85 and given 0x214 added (Tint 0x4818a0, AddColor 0x481780); the
// part leaves the layer and comes back through Show (so the highlight re-inserts it into the order)
void RendererB::Highlight(SpriteB *x)
{
	if (x->highlighted != 0) return;
	bool locked = x->shown;
	if (locked) Hide(x);
	int a = x->flip, b = x->rot;
	pb::Sprite *n = new pb::Sprite;
	x->img[1][a][b].reset(n);
	*n = *x->img[0][a][b];
	pb::Surface *im = &n->img;
	if (im->HasPixels()) {   // PORT: a sprite without a picture (a board without images) has nothing to tint
		im->MakeUnique();
		im->Tint(0, 0, im->Width(), im->Height(), im, 0, 0, 0.85f, 0.85f, 0.85f, nullptr);
		im->AddColor(0, 0, im->Width(), im->Height(), im, 0, 0, 0x2000214, 1, 1, 1, nullptr);
	}
	x->hlFlip = a;
	x->hlRot = b;
	x->highlighted = 1;
	if (locked) Show(x);
}

void RendererB::Unhighlight(SpriteB *o)   // 0x4c9cc0
{
	if (o->highlighted != 1) return;
	bool c = o->shown;
	if (c) Hide(o);
	o->img[1][o->hlFlip][o->hlRot].reset();
	o->highlighted = 0;
	if (c) Show(o);
}

// 0x4c9d20: the part's position, local axes, view flip (up axis down) and quarter turn (heading); the highlight copy remade for a new
// view; the part re-inserted into the order. FLOAT RULE: a = atan2(-dir.z, dir.x) + pi / 4 stored to a float, the wrap and the division
// in double (the statics s_a = pi / 4, s_b = pi / 2); the transform as Xform's XformPoint / XformVector (TU 98, M16)
void RendererB::SetMatrix(SpriteB *p, const float *m)
{
	bool vis = p->shown;
	if (vis) {
		layer.RemoveSpriteDirty(p->Image());
		p->shown = false;
	}
	Xform x(m);
	x.Transpose();
	float v[3] = {0, 0, 0};
	x.Apply(&p->pos.x, v);
	float d[3] = {1, 0, 0};
	x.ApplyVector(&p->dir.x, d);
	float u[3] = {0, 1, 0};
	x.ApplyVector(&p->up.x, u);
	p->flip = p->up.y > 0.0 ? 0 : 1;
	const double twoPi = 6.283185307179586, sa = 0.125 * twoPi, sb = sa + sa;
	float a = F(std::atan2((double)-p->dir.z, (double)p->dir.x) + sa);
	if (0.0 > a) a = F(a + twoPi);
	else if (twoPi < a) a = F(a - twoPi);
	p->rot = (int)(a / sb);
	if (p->flip == 1) p->rot = (4 - p->rot) % 4;
	if (p->highlighted == 1 && (p->flip != p->hlFlip || p->rot != p->hlRot)) {
		Unhighlight(p);
		Highlight(p);
	}
	parts.erase(p->it);
	if (vis) {
		p->shown = true;
		InsertSorted(p);
		layer.AddSprite(p->Image(), -p->depth);
	} else {
		InsertSorted(p);
	}
}

// 0x4ca690: the eight view boxes: the local box through the view's turn (flip = 180 about Z, then quarter turns about Y), all eight
// corners (V3BBox(box, xform) 0x4c81c0), their bounds
void RendererB::SetBounds(SpriteB *s, Vec3 lo, Vec3 hi)
{
	for (int i = 0; i < 2; i++)
		for (int j = 0; j < 4; j++) {
			static const float id[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
			Xform x = Xform::Raw16(id);
			if (i) x.RotateZ(180.0f);
			switch (j % 4) {
			case 1: x.RotateY(90.0f); break;
			case 2: x.RotateY(180.0f); break;
			case 3: x.RotateY(270.0f); break;
			}
			Vec3 k[8] = {{lo.x, lo.y, lo.z}, {lo.x, lo.y, hi.z}, {lo.x, hi.y, lo.z}, {lo.x, hi.y, hi.z},
			             {hi.x, lo.y, lo.z}, {hi.x, lo.y, hi.z}, {hi.x, hi.y, lo.z}, {hi.x, hi.y, hi.z}};
			Vec3 o[8];
			for (int c = 0; c < 8; c++) x.Apply(&o[c].x, &k[c].x);
			Box w{o[0], o[0]};
			for (int c = 1; c < 8; c++) {
				if (o[c].x < w.lo.x) w.lo.x = o[c].x;
				if (o[c].y < w.lo.y) w.lo.y = o[c].y;
				if (o[c].z < w.lo.z) w.lo.z = o[c].z;
				if (o[c].x > w.hi.x) w.hi.x = o[c].x;
				if (o[c].y > w.hi.y) w.hi.y = o[c].y;
				if (o[c].z > w.hi.z) w.hi.z = o[c].z;
			}
			s->bounds[i * 4 + j] = w;
		}
}

// ---------------------------------------------------------------- the painter's order
// 0x4c9520 FLOAT RULE: (vz * z + vy * y) + vx * x, returned in st0 (53 bits, not stored to a float)
double RendererB::Depth(SpriteB *s) const
{
	double t = (double)viewDir.z * s->pos.z;
	t += (double)viewDir.y * s->pos.y;
	t += (double)viewDir.x * s->pos.x;
	return t;
}

// 0x4c91d0: a lies behind b along the view on one of the axes (the boxes of their current views, shrunk to 99 %). FLOAT RULE: the view
// direction target - eye stored to floats; each face as box * 0.99 (double) + position (one rounding each), compared in double; the y
// test of the negative direction is written -(A - B) >= 0 (the same as A <= B for every finite value)
bool RendererB::Behind(SpriteB *a, SpriteB *b) const
{
	float d[3] = {F((double)target.x - eye.x), F((double)target.y - eye.y), F((double)target.z - eye.z)};
	const Box &ba = a->bounds[a->flip * 4 + a->rot], &bb = b->bounds[b->flip * 4 + b->rot];
	auto face = [](const Box &bx, const Vec3 &pos, int c, bool hi) {
		float v = hi ? (&bx.hi.x)[c] : (&bx.lo.x)[c];
		return (double)v * 0.99 + (double)(&pos.x)[c];
	};
	if (d[0] < 0.0) {
		if (face(ba, a->pos, 0, true) <= face(bb, b->pos, 0, false)) return true;
	} else {
		if (face(bb, b->pos, 0, true) <= face(ba, a->pos, 0, false)) return true;
	}
	if (d[1] < 0.0) {
		if (!(-(face(ba, a->pos, 1, true) - face(bb, b->pos, 1, false)) < 0.0)) return true;
	} else {
		if (face(bb, b->pos, 1, true) <= face(ba, a->pos, 1, false)) return true;
	}
	if (d[2] < 0.0) {
		if (face(ba, a->pos, 2, true) <= face(bb, b->pos, 2, false)) return true;
	} else {
		if (face(bb, b->pos, 2, true) <= face(ba, a->pos, 2, false)) return true;
	}
	return false;
}

bool RendererB::Before(SpriteB *a, SpriteB *b) const   // 0x4c9190: a is drawn before b
{
	return Behind(a, b) && !Behind(b, a);
}

// 0x4c8f50, read in the exe. FLOAT RULE: the re-spacing keys start at 0.125 and add the step 0.75 / n stored to a float, the running sum
// kept in st0 (each key stored to a float); the walk back compares Depth(previous) STORED TO A FLOAT with Depth(p) in st0; the new key
// is (lo + hi) * 0.5 stored to a float, the gap |mid - lo| taken from the unrounded mid and stored to g_005af660 when smaller
void RendererB::InsertSorted(SpriteB *p)
{
	if (g_minGap < 1.52587890625e-05) {   // 2^-16 (a double)
		size_t n = parts.size();
		if (n > 0) {
			double v = 0.125;
			float step = F(0.75 / (double)n);
			for (SpriteB *s : parts) {
				s->depth = F(v);
				v += step;
				s->dirty = true;
			}
			g_minGap = step;
		} else {
			g_minGap = 1.0f;
		}
	}
	int lo = -1;
	auto best = parts.end();
	int bi = (int)parts.size();
	int idx = 0;
	for (auto it = parts.begin(); it != parts.end(); ++it, ++idx) {
		if ((*it)->shown) {
			if (Before(*it, p))
				lo = idx;
			else if ((unsigned)parts.size() <= (unsigned)bi && Before(p, *it)) {
				best = it;
				bi = idx;
			}
		}
	}
	bool done = false;
	while (bi > 0 && lo + 1 < bi && !done) {
		auto q = std::prev(best);
		if ((*q)->shown && (double)F(Depth(*q)) < Depth(p)) {
			done = true;
		} else {
			best = q;
			bi--;
		}
	}
	float hi = 1.0f;
	if (best != parts.end()) hi = (*best)->depth;
	float lw = 0.0f;
	if (bi > 0) lw = (*std::prev(best))->depth;
	double mid = ((double)lw + hi) * 0.5;
	p->depth = F(mid);
	double d = std::fabs(mid - lw);
	if (d < g_minGap) g_minGap = F(d);
	p->it = parts.insert(best, p);
	if (bi < lo) Resort((unsigned)bi, (unsigned)(lo - bi + 2));
}

// 0x4c93e0: in the window [a, a + b) the first part that no other part of the window must precede moves to the window's front (keys
// and list places swapped), then the window shrinks from the front
bool RendererB::Resort(unsigned a, unsigned b)
{
	for (; b > 1; b--, a++) {
		auto it = parts.begin();
		unsigned n = 0;
		while (it != parts.end() && n <= b + a) {
			++it;
			n++;
		}
		if (a + b > n) return false;
		std::list<SpriteB *>::iterator s, e;
		it = parts.begin();
		for (unsigned i = 0;; i++) {
			if (a == i) s = it;
			if (a + b == i) {
				e = it;
				break;
			}
			++it;
		}
		bool flag = !(*s)->shown;
		for (it = s; it != e; ++it) {
			bool hits = false;
			for (auto q = s; q != e; ++q)
				if (it != q && (*it)->shown && Before(*q, *it)) {
					hits = true;
					break;
				}
			if (flag || !hits) {
				if (it != s) {
					std::swap((*s)->depth, (*it)->depth);
					std::swap((*s)->it, (*it)->it);
					std::swap(*s, *it);
					(*s)->dirty = true;
					(*it)->dirty = true;
				}
				break;
			}
		}
	}
	return true;
}

// ---------------------------------------------------------------- the projection, Draw, Pick
// 0x4ca160 FLOAT RULE: the rows are float statics (1/sqrt 2, 0, -1/sqrt 2), (-1/sqrt 18, 4/sqrt 18, -1/sqrt 18), (-2/3, -1/3, -2/3), each
// stored to a float from its double; each coordinate is (rz * z + ry * y) + rx * x in st0, stored to a float
Vec3 RendererB::Iso(const Vec3 &w)
{
	const double a = 1.0 / std::sqrt(2.0), b = 1.0 / std::sqrt(18.0), t = 1.0 / 3;
	const float r0[3] = {F(a), 0.0f, F(-a)};
	const float r1[3] = {F(-b), F(b * 4.0), F(-b)};
	const float r2[3] = {F(t * -2.0), F(-t), F(t * -2.0)};
	auto row = [&](const float *r) {
		double s = (double)r[2] * w.z;
		s += (double)r[1] * w.y;
		s += (double)r[0] * w.x;
		return F(s);
	};
	return Vec3(row(r0), row(r1), row(r2));
}

// 0x4c9fc0 FLOAT RULE: x = ((q.x / extentX + 0.5) * width) kept in st0, minus width * 0.5, stored; y = (0.5 - q.y / extentY) * height
// STORED to a float first, minus height * 0.5, stored
void RendererB::DrawCorner(const Vec3 &pos, unsigned sw, unsigned sh, float &x, float &y) const
{
	Vec3 q = Iso(pos);
	double xt = ((double)q.x / extentX + 0.5) * width;
	float yt = F((0.5 - (double)q.y / extentY) * height);
	x = F(xt - (double)sw * 0.5);
	y = F((double)yt - (double)sh * 0.5);
}

// 0x4ca350 FLOAT RULE: the same terms as Draw; the corner truncated toward zero (_ftol) from the unrounded x term and the stored y term
void RendererB::PickCorner(const Vec3 &pos, unsigned sw, unsigned sh, int &x, int &y) const
{
	Vec3 q = Iso(pos);
	double xt = ((double)q.x / extentX + 0.5) * width;
	float yt = F((0.5 - (double)q.y / extentY) * height);
	x = (int)(xt - (double)sw * 0.5);
	y = (int)((double)yt - (double)sh * 0.5);
}

const std::vector<pb::Rect> *RendererB::Draw(pb::Surface *back)   // 0x4c9fc0
{
	for (SpriteB *s : parts) {
		pb::Sprite *im = s->Image();
		if (s->dirty) {
			s->dirty = false;
			if (s->shown) {
				layer.RemoveSpriteDirty(im);
				layer.AddSprite(im, -s->depth);
			}
		}
		float x, y;
		DrawCorner(s->pos, (unsigned)im->width, (unsigned)im->height, x, y);
		float cx, cy;
		im->GetPosition(&cx, &cy);
		if (x != cx || y != cy) im->SetPosition(x, y);
	}
	if (!back) return nullptr;   // PORT: the positions only (the tests of the projection)
	return layer.Paint(*back, 0.0f);
}

// 0x4ca350: the shown part whose picture covers the window point with an opaque mask pixel (GetPixel 0x47f7f0 == 0); among them the one
// with the highest key. FLOAT RULE: px = trunc(width * fx), py = trunc((1.0 - fy) * height), each clamped to the window
SpriteB *RendererB::Pick(float fx, float fy)
{
	int w = width, h = height;
	int px = (int)((double)w * fx);
	if (px < 0) px = 0;
	if (w <= px) px = w - 1;
	int py = (int)((1.0 - (double)fy) * h);
	if (py < 0) py = 0;
	if (h <= py) py = h - 1;
	SpriteB *best = nullptr;
	float bz = -3.402823466e+38f;
	for (SpriteB *s : parts) {
		if (!s->shown) continue;
		s->hit = 0;
		pb::Sprite *im = s->Image();
		unsigned iw = (unsigned)im->width, ih = (unsigned)im->height;
		int x0, y0;
		PickCorner(s->pos, iw, ih, x0, y0);
		if (x0 <= px && (int)(x0 + iw) > px && y0 <= py && (int)(y0 + ih) > py) {
			pb::Surface *d = im->img.Mask();
			if (d && d->GetPixel((uint32_t)(px - x0), py - y0) == 0) {   // PORT: the exe has no test for a missing mask (every view has one)
				s->hit = 1;
				if (s->depth > bz) {
					bz = s->depth;
					best = s;
				}
			}
		}
	}
	return best;
}

void RendererB::SetBackground(const std::string &name)   // 0x4ca540: "<name>.bmp" (the loader finds the .png of that name)
{
	char buf[256];
	std::snprintf(buf, sizeof buf, "%s.bmp", name.c_str());
	bool ok = puzzleDir && background.Load(buf, puzzleDir, 0xff00ff);
	if (!ok) {
		ok = commonDir && background.Load(buf, commonDir, 0xff00ff);
		if (!ok) return;
	}
	unsigned ty = (unsigned)(height - background.height) >> 1;
	unsigned tx = (unsigned)(width - background.width) >> 1;
	background.SetPosition((float)(int)tx, (float)(int)ty);
	layer.AddSprite(&background, 0.0f);   // g_005be818 (never written: 0)
}

// ---------------------------------------------------------------- the ray (0x4c5be0 / 0x4c7210, TU 83), read in the exe at 0x4c7551 ..
// 0x4c773b (and 0x4c5d72 .. 0x4c5f4a, the same steps). FLOAT RULE: e = 1 / sqrt 2 stored to a float (a function-local static); sy =
// ((y - 0.5) - table / extentY) * extentY KEPT in st0, sx = (x - 0.5) * extentX stored; the direction t = (-(k e), 2k / e, -(k e)) with
// k = 1/3 (a float): t.x and t.y stored, the third product takes the UNROUNDED -(k e); the two scaled vectors and their sum stored per
// component (the second's y written as +0); q = (-2k, -k, -2k) stored; s = -(r.y / q.y) kept; x = q.x s + r.x and z = -(q.z s + r.z)
// stored. On the cells: u = (x / 20 + 0.5) * 10 (kept) in [0, 10) and v (the same of z, stored) in [0, 10).
bool RayToBoard(float fx, float fy, float ex, float ey, float &x, float &z)
{
	const float e = F(1.0 / std::sqrt(2.0));   // g_005be784 / g_005bdbdc
	const float k = 1.0f / 3;                 // g_0058a740 / g_0058a73c (0x3eaaaaab)
	double sy = (((double)fy - 0.5) - (double)kTable / ey) * ey;
	float sx = F(((double)fx - 0.5) * ex);
	double ke = -((double)k * e);
	float tx = F(ke), ty = F(((double)k + k) / e);
	float m1x = F((double)tx * sy), m1y = F((double)ty * sy), m1z = F(ke * sy);
	float m2x = F((double)e * sx), m2y = 0.0f, m2z = F((double)-e * sx);
	float rx = F((double)m1x + m2x), ry = F((double)m1y + m2y), rz = F((double)m1z + m2z);
	float qx = F((double)k * -2.0f), qy = F((double)k * -1.0f), qz = qx;
	double s = -((double)ry / qy);
	x = F((double)qx * s + rx);
	z = F(-((double)qz * s + rz));
	double u = ((double)x / kBoard + 0.5) * 10.0;
	float v = F(((double)z / kBoard + 0.5) * 10.0);
	return 0.0 <= u && 10.0f > u && 0.0f <= v && 10.0f > v;
}

} // namespace slices
} // namespace pb
