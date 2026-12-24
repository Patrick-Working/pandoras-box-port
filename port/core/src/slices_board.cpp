// slices_board.cpp -- milestone M16 (PORT16): the Slices board of TU 83 (src_tu/tu083_sliceboard.cpp) as text: the parts and groups of
// the object, their neighbours, state.txt, the merge of a record's parts, the placement on the table, the turns, the join rule, the
// footprint and the snap; the renderer's view of a part from its matrix (TU 85 SetMatrix 0x4c9d20, SetBounds 0x4ca690).
// FLOAT RULE (pb/slices.h): read per function in the exe's instructions; noted at each function.
#include "pb/slices.h"

#include <algorithm>
#include <cctype>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <sstream>

namespace pb {
namespace slices {

const float kBoard = 20.0f;   // g_005af550
const float kTable = -0.48f;  // g_005af554

namespace {
// CBaseFile::ReadLine 0x493e40 on a string: CR dropped, LF ends the line only right after a CR (the line keeps its "\n"), at most MAX bytes
struct Lines {
	const std::string &s;
	size_t pos = 0;
	explicit Lines(const std::string &t) : s(t) {}
	bool Read(std::string &out, int max)
	{
		out.clear();
		if (pos >= s.size()) return false;
		bool cr = false;
		for (int i = 0; i < max && pos < s.size(); i++) {
			unsigned char c = (unsigned char)s[pos++];
			if (c == 13) {
				cr = true;
			} else {
				if (c == 10 && cr) {
					out += "\n";
					return true;
				}
				cr = false;
				out += (char)c;
			}
		}
		return true;
	}
};

// strtok over "\t,; " (the separators of 0x4c32d0)
std::vector<std::string> Tokens(const std::string &line)
{
	std::vector<std::string> r;
	std::string cur;
	for (char c : line) {
		if (c == '\t' || c == ',' || c == ';' || c == ' ') {
			if (!cur.empty()) r.push_back(cur);
			cur.clear();
		} else {
			cur += c;
		}
	}
	if (!cur.empty()) r.push_back(cur);
	return r;
}

// sscanf(tok, "%s", buf) == 1: the first word of the token (leading white space skipped)
bool FirstWord(const std::string &tok, std::string &w)
{
	size_t i = 0;
	while (i < tok.size() && std::isspace((unsigned char)tok[i])) i++;
	size_t j = i;
	while (j < tok.size() && !std::isspace((unsigned char)tok[j])) j++;
	w = tok.substr(i, j - i);
	return !w.empty();
}

int Round1000(float f) { return (int)(f < 0 ? (double)f - 0.5 : (double)f + 0.5); }   // the hook's th_f2i(f * 1000) (x87: no float store)
} // namespace

// ---------------------------------------------------------------- the neighbour tests (0x4c3c00 / 0x4c3e30)
// The 12 sums of position and box are stored to floats; the centres c and the moved faces as the source writes them (the faces'
// float stores of the exe kept: [esp+..] fstp after each); the 1% shrink / grow makes the tests insensitive to the last bit: the
// results are checked on every shipped object against build/UND8/parts/B_state.py's neighbour lists (pb_m16_test --slc).
namespace {
struct Faces { float lx, ly, lz, hx, hy, hz; };
Faces Sum(const Vec3 &p, const Box &b)
{
	return Faces{F((double)p.x + b.lo.x), F((double)p.y + b.lo.y), F((double)p.z + b.lo.z), F((double)p.x + b.hi.x), F((double)p.y + b.hi.y),
	             F((double)p.z + b.hi.z)};
}
void Move(float &h, float &l, double k)   // c = (h + l) * 0.5; h += (h - c) * k; l += (l - c) * k (k = +-0.01)
{
	float c = F(((double)h + l) * 0.5);
	h = F((double)h + ((double)h - c) * k);
	l = F((double)l + ((double)l - c) * k);
}
bool Overlap(const Faces &a, const Faces &b)
{
	return a.hx >= b.lx && a.hy >= b.ly && b.lz <= a.hz && b.hx >= a.lx && b.hy >= a.ly && b.hz >= a.lz;
}
} // namespace

bool BoxesTouchVertically(const Vec3 &pa, const Box &ba, const Vec3 &pb, const Box &bb)   // 0x4c3c00: y grown 1 %, x and z shrunk 1 %
{
	Faces a = Sum(pa, ba), b = Sum(pb, bb);
	Move(a.hy, a.ly, 0.01);
	Move(b.hy, b.ly, 0.01);
	Move(a.hx, a.lx, -0.01);
	Move(b.hx, b.lx, -0.01);
	Move(a.hz, a.lz, -0.01);
	Move(b.hz, b.lz, -0.01);
	return Overlap(a, b);
}

bool BoxesTouchSideways(const Vec3 &pa, const Box &ba, const Vec3 &pb, const Box &bb)   // 0x4c3e30: y shrunk 1 %, x and z grown 1 %
{
	Faces a = Sum(pa, ba), b = Sum(pb, bb);
	Move(a.hy, a.ly, -0.01);
	Move(b.hy, b.ly, -0.01);
	Move(a.hx, a.lx, 0.01);
	Move(b.hx, b.lx, 0.01);
	Move(a.hz, a.lz, 0.01);
	Move(b.hz, b.lz, 0.01);
	return Overlap(a, b);
}

// ---------------------------------------------------------------- loading
void Board::AddPart(Node *node, const std::string &name)   // 0x4c3950
{
	std::unique_ptr<Part> p(new Part);
	p->name = name;
	p->node = node;
	p->xform = Scene::TransformOf(node);
	p->sprite = rend.AddPart(name);   // the facade's AddPart 0x4c7f00 (its transform handle 0x4c7ff0 is the sprite itself)
	if (p->xform) p->home = Vec3(p->xform->matrix[12], p->xform->matrix[13], p->xform->matrix[14]);   // GetTranslation 0x4c3ba0
	p->box.lo = node->boxMin;   // SliceScene::GetBounds 0x4cf1a0
	p->box.hi = node->boxMax;
	rend.SetBounds(p->sprite, p->box.lo, p->box.hi);   // the facade's SetBounds 0x4c80d0: the eight view boxes
	parts.push_back(p.get());
	partStore.push_back(std::move(p));
}

// PORT18: the facade's Open 0x4c7ea0 (back end B's Open 0x4c99b0) and SetBackground("background") of SliceBoard_Init 0x4c4050, which
// come before the object is read
void Board::OpenView(int w, int h, pb::Directory *puzzleDir, pb::Directory *commonDir)
{
	rend.Open(w, h, puzzleDir, commonDir);
	rend.SetBackground("background");
}

// 0x4c4fe0 (the end of Build): for every cell (i, j) a "hi_square" part (the footprint fits) and a "hi2_square" part (blocked), each
// with the box +-s, 0, +-s (s = 20 * 0.05 stored to a float), placed at the cell's centre on the table and hidden. FLOAT RULE (read at
// 0x4c501b ..): x = 20f * (((i + 0.5) * 0.1 - 0.5) stored to a DOUBLE), z = -(((j + 0.5) * 0.1 - 0.5) * 20f), each stored to a float
void Board::MakeMarkers()
{
	const float s = F((double)kBoard * 0.05);   // g_005be78c (the function-local static)
	for (int i = 0; i < 10; i++)
		for (int j = 0; j < 10; j++) {
			double a = ((double)i + 0.5) * 0.1 - 0.5;
			float m[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
			m[12] = F((double)kBoard * a);
			m[13] = kTable;
			m[14] = F(-((((double)j + 0.5) * 0.1 - 0.5) * kBoard));
			Marker *mk[2] = {&okSquares[i][j], &badSquares[i][j]};
			const char *nm[2] = {"hi_square", "hi2_square"};
			for (int k = 0; k < 2; k++) {
				mk[k]->sprite = rend.AddPart(nm[k]);
				rend.SetBounds(mk[k]->sprite, Vec3(-s, 0, -s), Vec3(s, 0, s));
				rend.SetMatrix(mk[k]->sprite, m);
				rend.Hide(mk[k]->sprite);
				mk[k]->shown = false;
			}
		}
}

void Board::HideFootprintSquares()   // 0x4c2870
{
	for (int row = 0; row < 10; row++)
		for (int col = 0; col < 10; col++) {
			if (okSquares[row][col].sprite) rend.Hide(okSquares[row][col].sprite);
			okSquares[row][col].shown = false;
			if (badSquares[row][col].sprite) rend.Hide(badSquares[row][col].sprite);
			badSquares[row][col].shown = false;
		}
}

void Board::ShowFootprintSquares(const Group *g, float px, float py, int mode)   // 0x4c6060
{
	int x0, y0, n;
	FootprintCells(px, py, FootprintRadius(g), x0, y0, n);
	int x1 = x0 + n;
	if (x0 < 0) x0 = 0;
	if (x1 > 10) x1 = 10;
	int y1 = y0 + n;
	if (y0 < 0) y0 = 0;
	if (y1 > 10) y1 = 10;
	for (int x = x0; x < x1; x++)
		for (int y = y0; y < y1; y++) {
			if (!CellInPlayArea(x, y)) continue;
			if (mode == 1) {
				rend.Show(okSquares[x][y].sprite);
				okSquares[x][y].shown = true;
			} else if (mode == 2) {
				rend.Show(badSquares[x][y].sprite);
				badSquares[x][y].shown = true;
			}
		}
}

Group *Board::PickAt(float fx, float fy)   // 0x4c2680
{
	SpriteB *h = rend.Pick(fx, fy);
	if (h)
		for (Group *g : groups)
			for (Part *p : g->parts)
				if (p->sprite == h) return g;
	return nullptr;
}

bool Board::Load(const std::string &wrl, const std::string *stateTxt, const std::string *initStateTxt, bool adjacencyExists)
{
	// SliceBoard_Init 0x4c4050 (the object) and Build 0x4c4370
	parts.clear();
	groups.clear();
	partStore.clear();
	groupStore.clear();
	selected = nullptr;
	stateResult = -1;
	hasState = stateTxt != nullptr;
	hasInitState = initStateTxt != nullptr;
	stateText = stateTxt ? *stateTxt : std::string();
	initStateText = initStateTxt ? *initStateTxt : std::string();
	if (!scene.Read(wrl)) return false;
	char buf[32];
	int k = 1;
	for (;; k++) {
		std::snprintf(buf, sizeof buf, "%dobj", k);
		Node *n = scene.FindPart(buf);
		if (!n) break;
		AddPart(n, buf);   // (the progress bar's steps: 100 / count each, not ported)
	}
	for (Part *p : parts) {   // one group per part: centre = position = the part's home, orientation = its home orientation
		std::unique_ptr<Group> g(new Group);
		g->parts.push_back(p);
		g->centre = p->home;
		g->pos = g->centre;
		g->homeOri = p->homeOri;
		g->ori = g->homeOri;
		g->box = p->box;
		groups.push_back(g.get());
		groupStore.push_back(std::move(g));
	}
	adjacency = adjacencyExists ? 1 : 0;   // adjacency.txt: only its existence (0x4c1bc0)
	for (Group *a : groups)
		for (Group *b : groups) {
			if (b == a) continue;
			bool v = BoxesTouchVertically(a->centre, a->box, b->centre, b->box);
			bool s = BoxesTouchSideways(a->centre, a->box, b->centre, b->box);
			if (adjacency == 1 ? (v || s) : (v && !s)) a->nbrs.push_back(b);
		}
	ClearOccupancy();
	stateResult = stateTxt ? LoadState(*stateTxt) : 1;
	if (stateResult != 0) {
		int r2 = initStateTxt ? LoadState(*initStateTxt) : 1;
		if (r2 != 0) {
			// PORT: the random scramble (srand(timeGetTime-based), FindFreeSpot, rand() % 4 turns) is not ported: every shipped
			// puzzle has a state.txt (build/UND8/parts/B_state.py: 29 of 29; pb_m16_test --slc checks it on every data set)
			log.push_back("no state file: the scramble is not ported");
			return false;
		}
	}
	RebuildOccupancy();
	MakeMarkers();   // 0x4c4fe0
	return true;
}

Group *Board::FindGroupByPartName(const std::string &name)   // 0x4c36b0
{
	for (Group *g : groups)
		for (Part *p : g->parts)
			if (name == p->name) return g;
	return nullptr;
}

int Board::LoadState(const std::string &text)   // 0x4c32d0
{
	Lines f(text);
	std::string line, line2;
	for (;;) {
		if (!f.Read(line, 1000)) break;
		float x = 0, z = 0;
		int flip = 0, rot = 0;
		if (std::sscanf(line.c_str(), "%f %f %d %d", &x, &z, &flip, &rot) != 4) break;
		if (!f.Read(line2, 1000)) return 2;
		std::list<Group *> pieces;
		std::string w;
		for (const std::string &tok : Tokens(line2)) {
			if (!FirstWord(tok, w)) break;
			Group *g = FindGroupByPartName(w);
			if (!g) return 4;   // the records before stay applied (SCENE3D.md 10.13)
			pieces.push_back(g);
		}
		if (pieces.empty()) continue;   // PORT: the exe's sscanf on a missing token would read a null pointer
		stateRecords++;
		if (pieces.size() > 1) stateMerged++;
		Group *o = MergeCompatible(pieces, nullptr);
		o->ori.flip = flip != 0;
		o->ori.rot = rot % 4;
		o->pos = Vec3(x, 0.0f, z);
		PlaceOnTable(o, kTable);
	}
	return 0;
}

Group *Board::MergeCompatible(std::list<Group *> &l, Group *p)   // 0x4c28c0
{
	if (l.empty()) return p;
	auto it = l.begin();
	if (!p) {
		p = *it;
		l.erase(it);
		it = l.begin();
	}
	while (!l.empty() && it != l.end()) {
		Group *v = *it;
		if (CanJoin(p, v)) {
			l.erase(it);
			Group *r = MergeCompatible(l, v);
			it = l.begin();
			Join(p, r);
		} else {
			++it;
		}
	}
	return p;
}

// 0x4c2970 SliceGroup_Join(a, b): b's parts into a; FLOAT RULE read at 0x4c29d3 .. 0x4c2c7c: every product, sum and difference is
// stored to a float (the Vec3 constructor 0x4747d0 takes them through `fstp dword`), the weights by fild / fdiv / fstp
void Board::Join(Group *a, Group *b)
{
	if (a == b) return;
	Ori r = OriAdd(a->ori, OriSub(b->homeOri, a->homeOri));
	float t[3] = {F((double)b->centre.x - a->centre.x), F((double)b->centre.y - a->centre.y), F((double)b->centre.z - a->centre.z)};
	Xform rx(Vec3(0, 0, 0), OriSub(a->ori, a->homeOri));
	float out[3];
	rx.ApplyVector(out, t);
	Vec3 c(F((double)out[0] + a->pos.x), F((double)out[1] + a->pos.y), F((double)out[2] + a->pos.z));
	SetPosOri(b, c, r);
	int na = (int)a->parts.size(), nb = (int)b->parts.size();
	int n = nb + na;
	float wa = F((double)na / n), wb = F((double)nb / n);
	Vec3 pa(F((double)wa * a->centre.x), F((double)wa * a->centre.y), F((double)wa * a->centre.z));
	Vec3 pb(F((double)wb * b->centre.x), F((double)wb * b->centre.y), F((double)wb * b->centre.z));
	Vec3 P(F((double)pa.x + pb.x), F((double)pa.y + pb.y), F((double)pa.z + pb.z));
	Vec3 qa(F((double)wa * a->pos.x), F((double)wa * a->pos.y), F((double)wa * a->pos.z));
	Vec3 qb(F((double)wb * b->pos.x), F((double)wb * b->pos.y), F((double)wb * b->pos.z));
	Vec3 Q(F((double)qa.x + qb.x), F((double)qa.y + qb.y), F((double)qa.z + qb.z));
	Box box{Vec3(0, 0, 0), Vec3(0, 0, 0)};   // Box2(0, 0): the origin stays inside the new box (kept)
	auto extend = [&](const Vec3 &cent, const Vec3 &corner) {   // Extend 0x4c8140 of (-P + centre) + corner
		Vec3 d(F((double)-P.x + cent.x), F((double)-P.y + cent.y), F((double)-P.z + cent.z));
		Vec3 e(F((double)d.x + corner.x), F((double)d.y + corner.y), F((double)d.z + corner.z));
		if (e.x < box.lo.x) box.lo.x = e.x;
		if (e.y < box.lo.y) box.lo.y = e.y;
		if (e.z < box.lo.z) box.lo.z = e.z;
		if (e.x > box.hi.x) box.hi.x = e.x;
		if (e.y > box.hi.y) box.hi.y = e.y;
		if (e.z > box.hi.z) box.hi.z = e.z;
	};
	extend(a->centre, a->box.lo);
	extend(a->centre, a->box.hi);
	extend(b->centre, b->box.lo);
	extend(b->centre, b->box.hi);
	a->centre = P;
	a->pos = Q;
	a->box = box;
	for (Part *p : b->parts) a->parts.push_back(p);
	for (Part *p : a->parts) {
		p->off = Vec3(F((double)p->home.x - a->centre.x), F((double)p->home.y - a->centre.y), F((double)p->home.z - a->centre.z));
		p->rel = OriSub(p->homeOri, a->homeOri);
	}
	a->nbrs.remove(b);   // (the exe erases the first match; a group is in a list at most once)
	b->nbrs.remove(a);
	for (Group *g : b->nbrs)
		if (std::find(a->nbrs.begin(), a->nbrs.end(), g) == a->nbrs.end()) a->nbrs.push_back(g);
	for (Group *g : b->nbrs) {
		auto f = std::find(g->nbrs.begin(), g->nbrs.end(), b);
		if (f != g->nbrs.end()) {
			g->nbrs.erase(f);
			if (std::find(g->nbrs.begin(), g->nbrs.end(), a) == g->nbrs.end()) g->nbrs.push_back(a);
		}
	}
	auto f = std::find(groups.begin(), groups.end(), b);
	if (f != groups.end()) {
		groups.erase(f);
		for (auto &u : groupStore)
			if (u.get() == b) { u.reset(); break; }   // delete b
	}
}

// ---------------------------------------------------------------- the group's members
void Board::SetPosOri(Group *g, Vec3 p, Ori o)   // 0x4c2250: each part at T(p, o) * T(off, rel)
{
	g->pos = p;
	g->ori = o;
	Xform m(p, o);
	for (Part *part : g->parts) {
		Xform cm(part->off, part->rel);
		Xform t;
		t.Assign(m);
		t.PostMultiply(cm);
		PushPartMatrix(part, t);
	}
}

// 0x4c2480 PushPartMatrix: the scene's matrix (SliceScene::SetMatrix 0x4cf220) and the renderer's (the facade's SetMatrix 0x4c8020 ->
// back end B's 0x4c9d20: the view, the highlight copy, the painter's order; slices_render.cpp)
void Board::PushPartMatrix(Part *part, const Xform &m0)
{
	Xform m = m0;
	m.Transpose();
	if (m.kind == 0) m.SetIdentity();
	float t[16];
	std::memcpy(t, m.m.v, sizeof t);
	if (part->xform) std::memcpy(part->xform->matrix, t, sizeof t);   // SliceScene::SetMatrix 0x4cf220
	if (part->sprite) rend.SetMatrix(part->sprite, t);
	if (traceFrames) {   // PORT19 test hook: every matrix the renderer is given (the facade's SetMatrix 0x4c8020), as the CRC-32 of its 64 bytes
		uint32_t c = 0xffffffffu;
		const unsigned char *b = (const unsigned char *)t;
		for (size_t i = 0; i < sizeof t; i++) {
			c ^= b[i];
			for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xedb88320u & (0u - (c & 1)));
		}
		char line[64];
		std::snprintf(line, sizeof line, "mat %s %08x", part->name.c_str(), (unsigned)~c);
		log.push_back(line);
	}
}

float Board::BottomOffset(const Group *g)   // 0x4c2560: the face that lies on the table (flip relative to home)
{
	if ((g->ori.flip ^ g->homeOri.flip) != 0) return g->box.hi.y;
	return -g->box.lo.y;
}

void Board::PlaceOnTable(Group *g, float dy)   // 0x4c25a0: y = bottom + dy (one x87 add, stored)
{
	float h = BottomOffset(g);
	Vec3 p = g->pos;
	p.y = F((double)h + dy);
	SetPos(g, p);
}

float Board::FootprintRadius(const Group *g)   // 0x4c4be0: max(|hi.x|, |lo.x|, |hi.z|, |lo.z|) (exact)
{
	double x = std::fabs(g->box.hi.x), y = std::fabs(g->box.lo.x);
	float a = x > y ? (float)x : (float)y;
	double b = std::fabs(g->box.hi.z) > std::fabs(g->box.lo.z) ? std::fabs(g->box.hi.z) : std::fabs(g->box.lo.z);
	return (float)(a > b ? a : b);
}

bool Board::IsNeighbour(const Group *g, const Group *v)   // 0x4c6720
{
	return std::find(g->nbrs.begin(), g->nbrs.end(), v) != g->nbrs.end();
}

// 0x4c6680: a neighbour, with the same orientation relative to home (flip, and rot WITHOUT % 4: SCENE3D.md 10.12; home is 0,0)
bool Board::CanJoin(const Group *a, const Group *b)
{
	if (!IsNeighbour(a, b)) return false;
	Ori rb = OriSub(b->ori, b->homeOri), ra = OriSub(a->ori, a->homeOri);
	return rb.flip == ra.flip && rb.rot == ra.rot;
}

void Board::ClearOccupancy() { std::memset(occupancy, 0, sizeof occupancy); }   // 0x4c2850 (its empty 100-step loop: dropped)

void Board::RebuildOccupancy()   // 0x4c4aa0
{
	ClearOccupancy();
	for (Group *g : groups) FillFootprint(g, g->pos.x, -g->pos.z, g);
}

// 0x4c4c50 FLOAT RULE (read in the exe): a = ((x - r) / 20 + 0.5) * 10 in double; floor takes the DOUBLE, the second term adds the
// FLOAT a: ceil(r * 2 / 20 * 10 + (float)a)
void Board::FootprintCells(float px, float py, float r, int &x0, int &y0, int &size)
{
	double ad = (((double)px - r) / kBoard + 0.5) * 10.0;
	float af = F(ad);
	int xa = (int)std::floor(ad);
	double r2 = (double)r + r;
	int xb = (int)std::ceil(r2 / kBoard * 10.0 + af);
	int dx = xb - xa;
	double bd = (((double)py - r) / kBoard + 0.5) * 10.0;
	float bf = F(bd);
	int ya = (int)std::floor(bd);
	int yb = (int)std::ceil(r2 / kBoard * 10.0 + bf);
	if (dx <= yb - ya) dx = yb - ya;
	x0 = xa;
	y0 = ya;
	size = dx;
}

void Board::FillFootprint(Group *g, float px, float py, Group *val)   // 0x4c4b40
{
	int x0, y0, n;
	FootprintCells(px, py, FootprintRadius(g), x0, y0, n);
	int x1 = x0 + n, y1 = y0 + n;
	if (x0 < 0) x0 = 0;
	if (x1 > 10) x1 = 10;
	if (y0 < 0) y0 = 0;
	if (y1 > 10) y1 = 10;
	for (int x = x0; x < x1; x++)
		for (int y = y0; y < y1; y++) occupancy[x][y] = val;
}

bool Board::CanPlace(const Group *g, float px, float py) const   // 0x4c4e00
{
	int x0, y0, n;
	FootprintCells(px, py, FootprintRadius(g), x0, y0, n);
	if (!(x0 >= 0 && x0 + n <= 10 && y0 >= 0 && y0 + n <= 10)) return false;
	for (int x = x0; x < x0 + n; x++)
		for (int y = y0; y < y0 + n; y++) {
			if (occupancy[x][y] && occupancy[x][y] != g) return false;
			if (!CellInPlayArea(x, y)) return false;
		}
	return true;
}

// 0x4c4ef0 FLOAT RULE (read in the exe): n = ceil(2 r / 20 * 10f) in double; x / 20 * 10f kept in double, y stored to a float; the
// odd branch floor(v) + 0.5, the even floor(v + 0.5); x stored to a float, y kept; out = 20f * x * 0.1f and y * 20f * 0.1f, each rounded once
void Board::SnapToGrid(float px, float py, const Group *g, float &ox, float &oy)
{
	double s = (double)FootprintRadius(g) / kBoard * 10.0;
	int n = (int)std::ceil(s + s);
	double rx = (double)px / kBoard * 10.0;
	float ry = F((double)py / kBoard * 10.0);
	float x;
	double y;
	if (n % 2 == 1) {
		x = F(std::floor(rx) + 0.5);
		y = std::floor((double)ry) + 0.5;
	} else {
		x = F(std::floor(rx + 0.5));
		y = std::floor((double)ry + 0.5);
	}
	const double tenth = 0.1f;   // g_0058a760 (a float)
	ox = F((double)kBoard * x * tenth);
	oy = F(y * kBoard * tenth);
}

// the turns of the selected group (0x4c7010 / 0x4c70a0 / 0x4c7110): the position copied, the orientation changed, the parts placed
void Board::FlipSelected()
{
	Group *s = selected;
	if (!s) return;
	Ori n = s->ori;
	n.flip = n.flip == 0;
	SetPosOri(s, s->pos, n);
	PlaceOnTable(s, kTable);
	PlaySound(kSndFlip);
	redraw = true;   // g_005be108 (PORT19: read at 0x4c708c, and in the two turns)
}

void Board::RotateSelectedPlus()
{
	Group *s = selected;
	if (!s) return;
	Ori n = s->ori;
	n.rot = (n.rot + 1) % 4;
	SetPosOri(s, s->pos, n);
	PlaySound(kSndRotat);
	redraw = true;
}

void Board::RotateSelectedMinus()
{
	Group *s = selected;
	if (!s) return;
	Ori n = s->ori;
	n.rot = (n.rot + 3) % 4;
	SetPosOri(s, s->pos, n);
	PlaySound(kSndRotat);
	redraw = true;
}

// ---------------------------------------------------------------- selection and the mouse (0x4c7180, 0x4c7210)
void Board::Select(Group *p)   // 0x4c7180
{
	if (selected) {
		if (p != selected) {
			for (Part *q : selected->parts) rend.Unhighlight(q->sprite);   // UnhighlightParts 0x4c2620
			HideFootprintSquares();
			selected = nullptr;
		}
		PlaySound(kSndSelTick);
	}
	if (p) {
		for (Part *q : p->parts) rend.Highlight(q->sprite);   // HighlightParts 0x4c25f0
		ShowFootprintSquares(p, p->pos.x, -p->pos.z, 1);       // ShowOkSquares 0x4c6030 at (pos.x, -pos.z)
		PlaySound(kSndSel);
		selected = p;
	}
}

// (the mouse 0x4c7210 and OnMouseMove 0x4c5be0: slices_mouse.cpp)

void Board::AnimateJoin(Group *a, Group *b)   // 0x4c6d30: a (the target) lifted by a slide, b to its joined place above it by a jump
{
	float t[3] = {F((double)b->centre.x - a->centre.x), F((double)b->centre.y - a->centre.y), F((double)b->centre.z - a->centre.z)};
	Xform rx(Vec3(0, 0, 0), OriSub(a->ori, a->homeOri));
	float out[3];
	rx.ApplyVector(out, t);
	Vec3 c(F((double)out[0] + a->pos.x), F((double)out[1] + a->pos.y), F((double)out[2] + a->pos.z));
	float f = F((double)kTable - ((double)c.y - BottomOffset(b)) + 4.0);
	if (f < 4.0) f = 4.0f;
	c.y = F((double)c.y + f);
	Vec3 p = a->pos;
	Vec3 q = p;
	q.y = F((double)q.y + f);
	AnimateSlide(a, p, q, 1.0f);   // 0x4c64b0
	SetPos(a, q);
	AnimateArcTo(b, b->pos, c, 1.0f);   // 0x4c61c0 (from b's place, 0x4c6ff0)
	SetPos(b, c);
}

void Board::JoinSelectedInto(Group *o)   // 0x4c6c10: the snap on (x, z), not (x, -z), and no CanPlace (SCENE3D.md 10.11: kept)
{
	for (Part *q : selected->parts) rend.Unhighlight(q->sprite);   // UnhighlightParts 0x4c2620
	AnimateJoin(o, selected);
	Join(o, selected);
	selected = nullptr;
	Vec3 q = o->pos;
	float h = BottomOffset(o);
	float ry = F((double)kTable + h);
	float sx, sy;
	SnapToGrid(q.x, q.z, o, sx, sy);
	Vec3 w(sx, ry, sy);
	AnimateSlide(o, q, w, 1.0f);   // 0x4c64b0
	SetPos(o, w);
	RebuildOccupancy();
}

int Board::HintStep()   // 0x4c6b40: the selected (else the first) group joins its first neighbour, turned to fit
{
	int r = 0;
	if (!selected) selected = groups.front();
	HideFootprintSquares();
	Group *o = selected;
	if (!o->nbrs.empty()) {
		Group *c = o->nbrs.front();
		o->ori = OriAdd(c->ori, OriSub(o->homeOri, c->homeOri));
		JoinSelectedInto(c);
	}
	if (IsSolved()) r = 1;
	redraw = true;   // g_005be108 (read at 0x4c6be0 / 0x4c6beb: set on both paths)
	return r;
}

void Board::PlayWinSequence()   // 0x4c6740: the object hops to the board's corner; the whole object's part (wobj) takes its place
{
	Group *o = groups.front();
	o->ori = o->homeOri;
	float t = BottomOffset(o);
	Vec3 b = o->pos;
	b.y = F((double)kTable + t);
	SetPos(o, b);
	float h = FootprintRadius(o);
	float p = F((double)kBoard * 0.5 - h);
	Vec3 c(p, F((double)kTable + t), p);
	AnimateHop(o, b, c, 1.0f);   // 0x4c6450
	SetPos(o, c);
	Redraw();   // 0x4c4320 (0x4c6851)
	Node *node = scene.FindPart("wobj");
	if (node) {
		AddPart(node, "wobj");
		Part *last = parts.back();
		std::unique_ptr<Group> ent(new Group);
		ent->parts.push_back(last);
		ent->centre = last->home;
		ent->pos = ent->centre;
		ent->homeOri = last->homeOri;
		ent->ori = ent->homeOri;
		ent->box = last->box;
		Group *e = ent.get();
		groups.push_back(e);
		groupStore.push_back(std::move(ent));
		PlaceOnTable(e, kTable);
		for (Part *q : o->parts) rend.Hide(q->sprite);   // HideParts 0x4c2650
		Vec3 a = o->pos;
		Vec3 corner(F((double)a.x + o->box.hi.x), F((double)a.y + o->box.hi.y), F((double)a.z + o->box.hi.z));
		Vec3 g(F((double)corner.x - e->box.hi.x), F((double)corner.y - e->box.hi.y), F((double)corner.z - e->box.hi.z));
		SetPos(e, g);
		SetPos(o, Vec3(1000.0f, 1000.0f, 1000.0f));
		RebuildOccupancy();
	}
	redraw = true;   // g_005be108, then Redraw 0x4c4320 (0x4c6b03 / 0x4c6b0a, also when no wobj is found)
	Redraw();
}

void Board::Restart()   // 0x4c5590: every part (the win's wobj too) its own group again, the neighbours anew, state.txt again
{
	if (selected) {
		for (Part *q : selected->parts) rend.Unhighlight(q->sprite);   // UnhighlightParts 0x4c2620
		HideFootprintSquares();
		selected = nullptr;
	}
	downOnBoard = false;
	dragging = false;
	groups.clear();
	groupStore.clear();
	for (Part *p : parts) {
		p->rel = Ori();
		p->off = Vec3(0, 0, 0);
		std::unique_ptr<Group> g(new Group);
		g->parts.push_back(p);
		g->centre = p->home;
		g->pos = g->centre;
		g->homeOri = p->homeOri;
		g->ori = g->homeOri;
		g->box = p->box;
		groups.push_back(g.get());
		groupStore.push_back(std::move(g));
	}
	for (Group *a : groups)
		for (Group *b : groups) {
			if (b == a) continue;
			bool v = BoxesTouchVertically(a->centre, a->box, b->centre, b->box);
			bool s = BoxesTouchSideways(a->centre, a->box, b->centre, b->box);
			if (adjacency == 1 ? (v || s) : (v && !s)) a->nbrs.push_back(b);
		}
	ClearOccupancy();
	if ((hasState ? LoadState(stateText) : 1) != 0 && (hasInitState ? LoadState(initStateText) : 1) != 0)
		log.push_back("restart: no state file: the scramble is not ported");
	RebuildOccupancy();
	redraw = true;   // g_005be108, then Redraw 0x4c4320 (0x4c5bc0 / 0x4c5bc7)
	Redraw();
}

int Board::GroupIndex(const Group *g) const
{
	int i = 0;
	for (const Group *x : groups) {
		if (x == g) return i;
		i++;
	}
	return -1;
}

// the hook's th_dumpslices text (src_test/testhook.cpp) without the window origin and the click points: floats x 1000 rounded as the
// hook's th_f2i
std::string Board::Text() const
{
	std::ostringstream o;
	o << "slices: parts " << parts.size() << " groups " << groups.size() << " selected " << GroupIndex(selected) << "\n";
	int i = 0;
	for (const Group *g : groups) {
		o << " group " << i++ << " ori " << (int)g->ori.flip << "," << g->ori.rot << " pos " << Round1000(F((double)g->pos.x * 1000)) << ","
		  << Round1000(F((double)g->pos.y * 1000)) << "," << Round1000(F((double)g->pos.z * 1000)) << " parts";
		for (const Part *p : g->parts) o << " " << p->name;
		o << " nbrs";
		for (const Group *n : g->nbrs) o << " " << GroupIndex(n);
		o << "\n";
	}
	for (const Part *p : parts) {
		int gi = -1, k = 0;
		for (const Group *g : groups) {
			for (const Part *q : g->parts)
				if (q == p) gi = k;
			k++;
		}
		const SpriteB *s = p->sprite;
		o << " part " << p->name << " group " << gi << " view " << (s ? s->flip : -1) << "," << (s ? s->rot : -1) << " pos "
		  << (s ? Round1000(F((double)s->pos.x * 1000)) : 0) << "," << (s ? Round1000(F((double)s->pos.y * 1000)) : 0) << ","
		  << (s ? Round1000(F((double)s->pos.z * 1000)) : 0) << " rel " << (int)p->rel.flip << "," << p->rel.rot << "\n";
	}
	o << "slices: " << groups.size() << " groups\n";
	return o.str();
}

} // namespace slices
} // namespace pb
