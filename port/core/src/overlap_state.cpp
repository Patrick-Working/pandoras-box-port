// overlap_state.cpp -- M12: the Overlap play state (pb/overlap.h): CGameState (TU 101, src_tu/tu101_gamestate.cpp), CPiece and the
// shape table (TU 103, src_tu/tu103_piece.cpp), and the two containers of the exe's panel band, CBitField (0x574610 - 0x574720)
// and CIDeque (0x574810 - 0x574a40), read from the exe's instructions. Records are read and written field by field.
#include "pb/overlap.h"

#include <algorithm>
#include <cstring>

namespace pb {
namespace over {

using namespace pbwin;

// ================================================================ the streams
void Reader::Read(void *dst, size_t k)
{
	uint8_t *d = (uint8_t *)dst;
	for (size_t i = 0; i < k; i++) {
		if (at < n) d[i] = p[at++];
		else { d[i] = 0; short_ = true; }   // PORT: the exe's CMemStream read on past the buffer
	}
}

// ================================================================ CBitField
bool BitField::Allocate(int count)   // 0x574660
{
	bits.clear();
	n = count;
	if (count != 0 && count > 0) bits.assign((size_t)((count + 7) >> 3), 0);   // PORT: a negative count allocates nothing
	return !bits.empty();
}

bool BitField::Load(Reader &s)   // 0x5746d0
{
	int32_t k = s.I4();
	if (Allocate(k)) s.Read(bits.data(), bits.size());
	return !bits.empty();
}

void BitField::Save(Writer &s) const   // 0x574720
{
	s.I4(n);
	size_t k = n > 0 ? (size_t)((n + 7) >> 3) : 0;
	for (size_t i = 0; i < k; i++) {
		uint8_t b = i < bits.size() ? bits[i] : 0;
		s.Put(&b, 1);
	}
}

void BitField::Set(int i, bool v)   // the inline Set (TryPlacePiece, SetCell 0x4e21f0)
{
	if (n > i && i >= 0 && (size_t)(i >> 3) < bits.size()) {   // PORT: i >= 0 (the exe wrote below the buffer)
		if (v) bits[(size_t)(i >> 3)] |= (uint8_t)(1 << (i & 7));
		else bits[(size_t)(i >> 3)] &= (uint8_t)~(1 << (i & 7));
	}
}

// ================================================================ CIDeque
bool IDeque::Init(int k)   // 0x574810
{
	buf.clear();
	size = k + 1;
	if (size > 0) buf.assign((size_t)size, 0);   // PORT: a negative size allocates nothing
	cur = 0;
	cnt = 0;
	return !buf.empty();
}

bool IDeque::Load(Reader &s)   // 0x574870
{
	size = s.I4();
	if (Init(size - 1)) {
		for (size_t i = 0; i < buf.size(); i++) buf[i] = s.I4();
		cur = s.I4();
		cnt = s.I4();
	}
	return !buf.empty();
}

void IDeque::Save(Writer &s) const   // 0x5748d0
{
	s.I4(size);
	for (int i = 0; i < size; i++) s.I4(At(i));
	s.I4(cur);
	s.I4(cnt);
}

bool IDeque::Assign(const IDeque &o)   // 0x574a40
{
	if (!Init(o.size - 1)) return false;
	cur = o.cur;
	cnt = o.cnt;
	for (size_t i = 0; i < buf.size() && i < o.buf.size(); i++) buf[i] = o.buf[i];
	return true;
}

void IDeque::Push(int v)   // 0x574950
{
	cur++;
	if (size <= cur) cur = 0;
	Put(cur, v);
}

int IDeque::Pop()   // 0x574980
{
	int v = At(cur);
	cur--;
	if (cur < 0) cur = size - 1;
	return v;
}

void IDeque::PushBack(int v)   // 0x5749a0
{
	Put(cnt, v);
	cnt--;
	if (cnt < 0) cnt = size - 1;
}

int IDeque::PeekFront() const   // 0x5749f0
{
	int i = cnt + 1;
	if (size <= i) return At(0);
	return At(i);
}

int IDeque::PopFront()   // 0x5749d0
{
	int v = PeekFront();
	cnt++;
	if (size <= cnt) cnt = 0;
	return v;
}

bool IDeque::Contains(int x) const   // 0x574a10
{
	int i = cur;
	bool found = false;
	int guard = 0;
	while (i != cnt && !found) {
		found = At(i) == x;
		i--;
		if (i < 0) i = size - 1;
		if (++guard > 0x100000) break;   // PORT: a ring whose bottom index lies outside it never ends in the exe
	}
	return found;
}

// ================================================================ the shape table (TU 103) and CPiece
const ShapeRow kShapes[8] = {   // g_005d1bd8, ShapeTableInit: Set(x1, y1, x2, y2) = {dx {x1, x2}, dy {y1, y2}}
	{{0, 0}, {1, 1}}, {{-1, -1}, {0, 0}}, {{0, 0}, {-1, -1}}, {{1, 1}, {0, 0}},
	{{0, -1}, {1, 0}}, {{-1, 0}, {0, -1}}, {{0, 1}, {-1, 0}}, {{1, 0}, {0, 1}},
};
const int32_t kOrigins[8][2] = {{0, 0}, {2, 0}, {0, 2}, {0, 0}, {1, 0}, {1, 1}, {0, 1}, {0, 0}};   // g_005b1388

namespace {
int RowIndex(int i)   // PORT: an index outside the 8 rows (bad data) reads row 0 (the exe read past the table)
{
	return i >= 0 && i < 8 ? i : 0;
}
} // namespace

bool Piece::Load(Reader &s)   // 0x4e4960
{
	x = s.I4();
	y = s.I4();
	shape = s.I4();
	orient = s.I4();
	rot = s.I4();
	hole = s.I4();
	stack = s.I4();
	id = s.I4();
	return true;
}

void Piece::Save(Writer &s) const   // 0x4e49e0
{
	s.I4(x); s.I4(y); s.I4(shape); s.I4(orient); s.I4(rot); s.I4(hole); s.I4(stack); s.I4(id);
}

const ShapeRow &Piece::Row() const { return kShapes[RowIndex(orient + shape * 4)]; }   // 0x4e4ab0

const ShapeRow &Piece::CurrentRowAndExtent(CellSize *extent, CellSize *shift) const   // 0x4e4ad0
{
	const ShapeRow &row = kShapes[RowIndex((rot + orient) % 4 + shape * 4)];
	int sx = row.dx[0] + row.dx[1], sy = row.dy[0] + row.dy[1];
	if (sx < 0) { sx = -sx; shift->w = sx; } else shift->w = 0;
	if (sy < 0) { sy = -sy; shift->h = sy; } else shift->h = 0;
	extent->w = sx + 1;
	extent->h = sy + 1;
	return row;
}

POINT Piece::CurrentOrigin() const   // 0x4e4b60
{
	int i = RowIndex((rot + orient) % 4 + shape * 4);
	return POINT{kOrigins[i][0], kOrigins[i][1]};
}

CellSize Piece::Cell(int k) const   // 0x4e4ba0
{
	const ShapeRow &r = Row();
	CellSize c{x, y};
	for (int i = 0; i < k && i < 2; i++) {
		c.w += r.dx[i];
		c.h += r.dy[i];
	}
	return c;
}

void Piece::ReturnToStack(int idx, bool back)   // 0x4e4be0
{
	Globals &g = G();
	IDeque *q = g.state ? g.state->GetStack(idx) : nullptr;
	stack = idx;
	if (q) {
		if (back) q->PushBack(id);
		else q->Push(id);
	}
	if (g.stacks) g.stacks->RefreshStack(stack);
}

void Piece::BringToTop()   // 0x4e4c40
{
	Globals &g = G();
	IDeque *q = g.state ? g.state->GetStack(stack) : nullptr;
	if (q && q->Contains(id)) {
		IDeque tmp(q->Count());
		int v;
		while (id != (v = q->Pop())) tmp.Push(v);
		while (tmp.Count() != 0) q->Push(tmp.Pop());
		if (g.stacks) g.stacks->RefreshStack(stack);
	}
}

void Piece::Rotate(int d)   // 0x4e4d40
{
	rot += d;
	if (rot < 0) rot = 3;
	else if (rot > 3) rot = 0;
}

// ================================================================ CGameState
GameState::GameState()   // 0x4e14e0
{
	Globals &g = G();
	if (!g.tile) {
		g.tile.reset(new Surface);
		g.tile->Create(0x4b, 0x4b, 0x10);
	}
	g.states++;
}

GameState::~GameState()   // 0x4e15f0
{
	Free();
	Globals &g = G();
	if (--g.states == 0) g.tile.reset();
	if (g.state == this) g.state = nullptr;   // PORT: g_005d1ba0 no longer points at a freed state
}

bool GameState::Init(bool reset)   // 0x4e1690
{
	Free();
	if (reset) {
		// ReadPictureFile 0x4e29a0 (a document without its picture: the editor's new document "default.jpg"). PORT: not ported;
		// no shipped Puzzle.fsh is of version 0 and the default document of InitDocumentAndScene is never made for a shipped
		// puzzle (every one has its file): the picture size stays 0
		int w = 0, h = 0;
		if (cell != 0) {   // PORT: the exe divided by a zero cell
			marginX = w % cell;
			marginY = h % cell;
			cols = (cell - 1 + w) / cell;
			rows = (cell - 1 + h) / cell;
		}
	}
	cursor.Create(0xe1, 0xe1, 0x10);
	// PORT: negative or absurd counts from a damaged file refuse the document (the exe allocated what they said)
	if (rows < 0 || cols < 0 || nStacks < 0 || nPieces < 0 || nStacks > 0x1000 || nPieces > 0x10000 ||
		(int64_t)rows * cols > 0x1000000)
		return false;
	filled.reset(new BitField(rows * cols));
	stacks.clear();
	for (int i = 0; i < nStacks; i++) {
		stacks.emplace_back(0x30);
		stacks.back().Init(nPieces);
	}
	pieces.assign((size_t)nPieces, Piece());
	return true;
}

void GameState::Free()   // 0x4e1950
{
	if (cursor.HasPixels()) cursor.Destroy();
	if (pictureSurf.HasPixels()) pictureSurf.Destroy();
	filled.reset();
	stacks.clear();
	pieces.clear();
	blob.clear();
	hasBlob = false;
}

bool GameState::Assign(const GameState &o)   // 0x4e19e0 (equivalent row)
{
	cols = o.cols;
	rows = o.rows;
	cell = o.cell;
	nPieces = o.nPieces;
	nStacks = o.nStacks;
	f18 = o.f18;
	selected = o.selected;
	f20 = o.f20;
	f24 = o.f24;
	std::memcpy(picture, o.picture, sizeof picture);
	std::memcpy(background, o.background, sizeof background);
	if (!o.filled) return false;   // PORT: the exe copied from a state that was never loaded (its null bit field)
	filled.reset(new BitField(*o.filled));
	stacks.assign((size_t)(nStacks > 0 ? nStacks : 0), IDeque(0x30));
	pieces.assign((size_t)(nPieces > 0 ? nPieces : 0), Piece());
	placed = o.placed;
	bool r = true;
	for (int i = 0; r && i < nStacks; i++) r = (size_t)i < o.stacks.size() && stacks[(size_t)i].Assign(o.stacks[(size_t)i]);
	for (int i = 0; r && i < nPieces; i++) {
		if ((size_t)i < o.pieces.size()) pieces[(size_t)i] = o.pieces[(size_t)i];   // CopyFrom 0x4e4d70
		else r = false;
	}
	f254 = o.f254;
	return r;
}

bool GameState::Load(Reader &s)   // 0x4e1c30
{
	int32_t ver = 0;
	size_t pos = s.at;
	int32_t magic = s.I4();
	if (magic == 0x50484653) ver = s.I4();   // "SFHP"
	else s.at = pos;
	cols = s.I4();
	rows = s.I4();
	cell = s.I4();
	nPieces = s.I4();
	nStacks = s.I4();
	f18 = s.I4();
	selected = s.I4();
	f20 = s.I4();
	f24 = s.I4();
	s.Read(picture, 0x104);
	if (ver > 2) s.Read(background, 0x104);
	else {
		std::memset(background, 0, sizeof background);
		std::strcpy(background, "bg_blue.bmp");
	}
	// (the two fields are kept byte for byte, the save writes them back; their users read them bounded: BackgroundName)
	bool ok = Init(ver == 0);
	if (ok) {
		filled->Load(s);
		for (int i = 0; i < nStacks; i++) stacks[(size_t)i].Load(s);
		for (int i = 0; i < nPieces; i++) pieces[(size_t)i].Load(s);
		placed = 0;
		autoCount = 0;
		RefreshHoles();
		for (int i = 0; i < nStacks; i++) AutoRemoveFromStack(i);
		if (ver > 0) {
			int32_t len = s.I4();
			// PORT: a length past the stream is cut to what is there (the exe allocated and read what it said)
			size_t k = len > 0 ? (size_t)len : 0;
			if (k > s.n - std::min(s.at, s.n)) k = s.n - std::min(s.at, s.n);
			blob.assign(k, 0);
			s.Read(blob.data(), k);
			hasBlob = true;
			if (ver > 1) blobFormat = s.I4();
			else blobFormat = 0;
			pictureSurf.Decode(blob.data(), blob.size(), 1);
		}
		// g_005d1b74->ResetPlacePoint 0x4e33d0 (the member writes only the two globals; the exe calls it also before the fish
		// panel exists)
		G().placeX = -100;
		G().placeY = -100;
	}
	return ok;
}

bool GameState::Save(Writer &s) const   // 0x4e1e60
{
	s.I4(0x50484653);
	s.I4(3);
	s.I4(cols);
	s.I4(rows);
	s.I4(cell);
	s.I4(nPieces);
	s.I4(nStacks);
	s.I4(f18);
	s.I4(selected);
	s.I4(f20);
	s.I4(f24);
	s.Put(picture, 0x104);
	s.Put(background, 0x104);
	if (filled) filled->Save(s);
	for (int i = 0; i < nStacks && (size_t)i < stacks.size(); i++) stacks[(size_t)i].Save(s);
	for (int i = 0; i < nPieces && (size_t)i < pieces.size(); i++) pieces[(size_t)i].Save(s);
	s.I4((int32_t)blob.size());
	s.Put(blob.data(), blob.size());
	s.I4(blobFormat);
	return true;
}

int GameState::StreamSize() const   // 0x4e2020
{
	int n = (filled ? filled->StreamSize() : 0) + 0x238;
	for (const IDeque &q : stacks) n += q.StreamSize();
	n += (int)pieces.size() * Piece::kBytes;
	return (int)blob.size() + 4 + n;
}

bool GameState::TryPlacePiece(int x, int y, bool hint)   // 0x4e20a0
{
	Globals &g = G();
	Piece *e = HeldPiece();
	bool r = false;
	if (e) {
		if (hint) {
			x = e->x;
			y = e->y;
			e->rot = 0;
			placed++;
		} else {
			POINT d = e->CurrentOrigin();
			x += d.x;
			y += d.y;
		}
		if (e->x == x && e->y == y && e->rot == 0) {
			for (int j = 0; j < 3; j++) {
				if (e->hole != j) {
					CellSize pt = e->Cell(j);
					RECT rc;
					rc.left = cell * pt.w;
					rc.top = cell * pt.h;
					rc.right = rc.left + cell;
					rc.bottom = rc.top + cell;
					if (filled) filled->Set(cols * pt.h + pt.w, true);
					if (g.grid) g.grid->Invalidate(&rc);
				}
			}
			r = RefreshHoles();
			for (int i = 0; i < nStacks; i++) {
				if (AutoRemoveFromStack(i) || r) {
					if (g.stacks) g.stacks->RefreshStack(i);
				}
			}
			SelectPiece(-1);
			r = true;
		}
	}
	return r;
}

void GameState::SetCell(CellSize p, bool v)   // 0x4e21f0
{
	if (filled) filled->Set(cols * p.h + p.w, v);
}

bool GameState::IsCellFilled(CellSize p) const   // 0x4e2250
{
	bool r = false;
	if (cols > p.w && p.w >= 0 && rows > p.h && p.h >= 0 && filled) {
		int idx = cols * p.h + p.w;
		int c = filled->Byte(idx >> 3);
		c >>= (idx & 7);
		r = (c & 1) != 0;
	}
	return r;
}

void GameState::SelectPiece(int idx)   // 0x4e22a0
{
	Globals &g = G();
	if (selected != -1) {
		selected = -1;
		if (g.fish) g.fish->MoveCursor(nullptr, false);
	}
	selected = idx;
	if (idx != -1) {
		held = RenderPiece(&cursor, idx);
		if (Piece *p = GetPiece(selected)) p->BringToTop();
		if (g.fish) g.fish->MoveCursor(nullptr, true);
	}
}

Piece *GameState::HeldPiece()   // 0x4e2320
{
	if (selected == -1) return nullptr;
	return GetPiece(selected);
}

Piece *GameState::GetPiece(int i)   // 0x4e2340
{
	return i >= 0 && (size_t)i < pieces.size() ? &pieces[(size_t)i] : nullptr;   // PORT: bounded
}

IDeque *GameState::GetStack(int i)   // 0x4e2360
{
	return i >= 0 && (size_t)i < stacks.size() ? &stacks[(size_t)i] : nullptr;   // PORT: bounded
}

CellSize GameState::RenderPiece(Surface *dst, int idx)   // 0x4e2380
{
	Globals &g = G();
	CellSize size, B[3];
	Piece *p = GetPiece(idx);
	if (!p) return size;   // PORT: an id outside the table (the exe read past it)
	const ShapeRow &o = p->Row();
	const ShapeRow &t = p->CurrentRowAndExtent(&size, &B[0]);
	dst->Clear(0xff00ff);
	CellSize A[3];
	A[0].w = p->x;
	A[0].h = p->y;
	for (int k = 0; k < 2; k++) {
		A[k + 1].w = A[k].w + o.dx[k];
		A[k + 1].h = A[k].h + o.dy[k];
		B[k + 1].w = B[k].w + t.dx[k];
		B[k + 1].h = B[k].h + t.dy[k];
	}
	int ox = g.grid ? g.grid->m_rc.left : 0, oy = g.grid ? g.grid->m_rc.top : 0;
	for (int i = 0; i < 3; i++) {
		RECT r;
		r.left = B[i].w * cell;
		r.top = cell * B[i].h;
		r.right = r.left + cell;
		r.bottom = r.top + cell;
		int ax = A[i].w * cell, ay = A[i].h * cell;
		if (g.tile && g.root) g.tile->BitBlt(0, 0, cell, cell, g.root->GetBackground(), ax + ox, ay + oy, kRopSrcCopy);   // GrabBackground
		dst->RotBlt(r.left, r.top, r.right, r.bottom, g.tile.get(), 0, 0, p->rot * 90);
		if (p->hole != i) {
			if (g.tile) g.tile->BitBlt(0, 0, cell, cell, &pictureSurf, ax, ay, kRopSrcCopy);
			dst->RotBlt(r.left, r.top, r.right, r.bottom, g.tile.get(), 0, 0, p->rot * 90);
		}
	}
	return size;
}

bool GameState::RefreshHoles()   // 0x4e2630
{
	bool r = false;
	for (int i = 0; i < nPieces; i++) {
		Piece *e = GetPiece(i);
		if (!e) break;
		for (int j = 0; j < 3; j++) {
			if (e->hole == j && IsCellFilled(e->Cell(j))) {
				e->hole = -1;
				r = true;
			}
		}
	}
	return r;
}

bool GameState::AutoRemoveFromStack(int idx)   // 0x4e26b0
{
	IDeque *q = GetStack(idx);
	bool r = false;
	if (!q) return r;
	int guard = 0;
	while (q->Count() != 0) {
		Piece *e = GetPiece(q->Top());
		if (!e) return r;   // PORT: an id outside the table
		int j;
		for (j = 0; j < 3; j++) {
			if (e->hole != j && !IsCellFilled(e->Cell(j))) break;
		}
		if (j != 3) return r;
		q->Pop();
		r = true;
		autoCount++;
		if (++guard > 0x10000) break;
	}
	return r;
}

bool GameState::AutoPlaceNext()   // 0x4e2750
{
	Globals &g = G();
	IDeque *q = nullptr;
	if (selected != -1) {
		if (Piece *s = HeldPiece()) s->ReturnToStack(s->stack, false);
		SelectPiece(-1);
	}
	int i;
	for (i = 0; q == nullptr && i < nStacks; i++) {
		if (GetStack(i)->Count() != 0) q = GetStack(i);
	}
	if (q) {
		Piece *p = GetPiece(q->Pop());
		if (g.stacks) g.stacks->RefreshStack(i - 1);
		placed++;
		for (int j = 0; p && j < 3; j++) {
			CellSize pt = p->Cell(j);
			SetCell(pt, true);
			RECT r;
			r.left = cell * pt.w;
			r.top = cell * pt.h;
			r.right = r.left + cell;
			r.bottom = r.top + cell;
			if (g.grid) g.grid->Invalidate(&r);
		}
	}
	return q != nullptr;
}

void GameState::PlaySoundId(int id)   // 0x4ef110
{
	Trace("sound " + std::to_string(id));
	Music_PlaySound(id);
}

} // namespace over
} // namespace pb
