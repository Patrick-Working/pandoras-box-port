// interlock.cpp -- M33 (PORT-IL): CTrigramsObject, the Interlock puzzle (pb/interlock.h; src_tu/tu129_trigrams.cpp .. tu132_shape.cpp).
// Every function names the exe's address; "PORT:" marks a deviation; "FLOAT:" says how the exe computes (docs/X87.md: the x87 at 53 bits =
// the doubles here; (int) = __ftol 0x535f0c, truncation toward zero).
#include "pb/interlock.h"
#include "pb/disk.h"
#include "pb/evlog.h"
#include "pb/multi.h"
#include "pb/strings.h"
#include "pb/surface_gdi.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>

namespace pb {
namespace il {

using namespace pbwin;

const float kSqrt3f = (float)std::sqrt(3.0);

namespace {
const char *const kFile = "Puzzle.tri";             // the literal of Start / v26 / v27
const uint32_t kTableVa = 0x5b440c;                 // g_005b440c: 84 pointers to the piece arrays (.data of the exe)
const uint32_t kColoursVa = 0x58c7c8;               // g_0058c7c8: the 7 piece colours (M39)
const POINT kPromptPos{0x43, 0xf};                  // the hint prompt (v25, OnMouse, WinSequence)
const POINT kTipPos{0xd, 0x14};                     // the lesson's tips (LessonStage, WinSequence)

uint32_t Le32(const std::vector<uint8_t> &b, size_t o) { return (uint32_t)b[o] | (uint32_t)b[o + 1] << 8 | (uint32_t)b[o + 2] << 16 | (uint32_t)b[o + 3] << 24; }
uint16_t Le16(const std::vector<uint8_t> &b, size_t o) { return (uint16_t)(b[o] | b[o + 1] << 8); }
void Put32(std::vector<uint8_t> &b, uint32_t v) { for (int i = 0; i < 4; i++) b.push_back((uint8_t)(v >> (8 * i))); }
void PutStr(std::vector<uint8_t> &b, const std::string &s) { Put32(b, (uint32_t)s.size()); b.insert(b.end(), s.begin(), s.end()); }   // CStream::WriteStr

PieceTable &TableStore() { static PieceTable t; return t; }
bool g_tableTried = false;

bool LangText(uint32_t id, std::string &out)   // CStr::LoadString(id, m_hStrings): the language module; false when absent
{
	out.clear();
	const StringTables *t = FW().strings;
	return t && t->Get(StringModule::Lang, id, out);
}

bool ExeText(uint32_t id, std::string &out)    // CStr::LoadString(id, m_hInstance): the game's own module (the sound names)
{
	out.clear();
	const StringTables *t = FW().strings;
	return t && t->Get(StringModule::Exe, id, out);
}

CButton *FindButton(unsigned key)   // the registry lookup + dynamic_cast<CButton *> (FindButton of TU 129)
{
	CScreenObject *o = FW().Obj(key);
	return o && o->Type() == 1 ? static_cast<CButton *>(o) : nullptr;
}

void Sound(uint32_t flags, int id)   // f_0043c6b0 Music_PlaySound under the flag word's bit 5
{
	if ((flags & 0x20) == 0x20) Music_PlaySound(id);
}

// floor() of the exe's CRT on a double (the value is an exact integer quotient or a small double: std::floor is the same)
inline double Floor(double v) { return std::floor(v); }
inline int FtoL(double v) { return (int)v; }   // __ftol: truncation toward zero (|v| < 2^31 for every input of the rules)
} // namespace

// ================================================================ the piece table (read from the exe)
bool LoadTableFromImage(const std::vector<uint8_t> &b)
{
	PieceTable &t = TableStore();
	t = PieceTable();
	g_tableTried = true;
	if (b.size() < 0x40) return false;
	uint32_t pe = Le32(b, 0x3c);
	if ((size_t)pe + 24 > b.size()) return false;
	int nsec = Le16(b, pe + 6), opt = Le16(b, pe + 20);
	uint32_t base = Le32(b, pe + 24 + 28);
	struct Sec { uint32_t va, rs, ro; };
	std::vector<Sec> secs;
	for (int i = 0; i < nsec; i++) {
		size_t o = (size_t)pe + 24 + opt + 40 * (size_t)i;
		if (o + 40 > b.size()) return false;
		secs.push_back(Sec{base + Le32(b, o + 12), Le32(b, o + 16), Le32(b, o + 20)});
	}
	auto off = [&](uint32_t va, uint32_t n, size_t &out) {
		for (const Sec &s : secs)
			if (va >= s.va && va + n <= s.va + s.rs && (size_t)s.ro + (va - s.va) + n <= b.size()) { out = s.ro + (va - s.va); return true; }
		return false;
	};
	size_t tp;
	if (!off(kTableVa, 84 * 4, tp)) return false;
	for (int i = 0; i < 84; i++) {
		uint32_t p = Le32(b, tp + 4 * (size_t)i);
		size_t q;
		if (!off(p, 3, q)) return false;
		PieceShape &e = t.e[i];
		e.w = b[q];
		e.h = b[q + 1];
		e.up = b[q + 2] != 0;
		size_t n = (size_t)e.w * (size_t)e.h;
		if (!off(p + 3, (uint32_t)n, q)) return false;
		e.cells.assign(b.begin() + (long)q, b.begin() + (long)q + (long)n);
	}
	size_t cp;   // M39: the piece colours g_0058c7c8 (CTStrip::Draw 0x510fa0 reads g_0058c7c8[GetId()])
	if (!off(kColoursVa, 7 * 4, cp)) return false;
	for (int i = 0; i < 7; i++) t.colours[i] = Le32(b, cp + 4 * (size_t)i);
	t.ok = true;
	return true;
}

bool LoadTableFromFile(const std::string &path)   // a host path (the tests)
{
	std::ifstream f(path, std::ios::binary);
	if (!f) { g_tableTried = true; return false; }
	std::vector<uint8_t> img((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
	return LoadTableFromImage(img);
}

const PieceTable &Table()
{
	if (!g_tableTried) {
		g_tableTried = true;
		const StringTables *st = FW().strings;
		std::string path = st ? st->FoundPath(StringModule::Exe) : std::string();
		DiskFile f;
		if (!path.empty() && f.Open(path, nullptr, true)) {
			std::vector<uint8_t> img(f.Size());
			f.Seek(0, kSeekBegin);
			if (!img.empty() && f.Read(img.data(), (uint32_t)img.size())) LoadTableFromImage(img);
			f.Close();
		}
	}
	return TableStore();
}

// ================================================================ CTStrip (TU 130)
void Strip::SetId(int v)   // 0x511380
{
	if (v < 7 && v > 0) { id = v; return; }
	id = v >= 7 ? 7 : 0;   // (7 indexes past the table: no piece of the disc has it)
}

void Strip::SetAngle(int d)   // 0x5113f0 (the unsigned arithmetic of the exe)
{
	if (d < 0) d = (int)((uint32_t)d + ((0x167u - (uint32_t)d) / 0x168u) * 0x168u);
	if (d > 0x168) d = (int)((uint32_t)d + ((uint32_t)(d - 1) / 0x168u) * (uint32_t)-0x168);
	step = d / 0x3c;   // (360 gives 6: the next id's first row of the table, as the exe)
}

const PieceShape *Strip::TableEntry() const   // GetTriangleTable 0x5114c0: g_005b440c[flip + (step + id * 6) * 2]
{
	const PieceTable &t = Table();
	long i = (IsFlipped() ? 1 : 0) + ((long)step + (long)id * 6) * 2;
	if (!t.ok || i < 0 || i >= 84) return nullptr;   // PORT: the exe read past the table (an id >= 7 or a step < 0 / > 6: never on the disc)
	return &t.e[i];
}

bool Strip::StartsUp() const   // 0x511340
{
	const PieceShape *e = TableEntry();
	return e && e->up;
}

// FLOAT: ds = size, half = ds * 0.5, hs = sqrt(3.0) * half (a double: the exe's fsqrt at 53 bits), every corner (int)(sum) truncated
int Strip::GetTriangles(int ox, int oy, int size, std::vector<Pt> &pts) const   // 0x511170
{
	pts.clear();
	const PieceShape *e = TableEntry();
	if (!e) return 0;
	double ds = size;
	double half = ds * 0.5;
	double hs = std::sqrt(3.0) * half;
	int n = 0;
	int bx = FtoL(x * half + ox);
	int by = FtoL(y * hs + oy);
	const uint8_t *p = e->cells.data();
	unsigned flag = e->up ? 1 : 0;
	for (int row = 0; row < e->h; row++, flag ^= 1) {
		unsigned f = flag;
		for (int col = 0; col < e->w; col++, f ^= 1) {
			if (*p++ != 0) {
				double cx = col * half;
				double ry = row * hs;
				pts.push_back(Pt{FtoL(bx + (f ? 0.0 : half) + cx), FtoL(by + ry)});
				pts.push_back(Pt{FtoL(bx + (f ? half : 0.0) + cx), FtoL(by + ry + hs)});
				pts.push_back(Pt{FtoL(bx + cx + ds), FtoL(by + (f ? 0.0 : hs) + ry)});
				n++;
			}
		}
	}
	return n;
}

// ================================================================ the polygon regions
// MEASURED (not read: the system's code): one triangle's region holds the pixel (x, y) when y lies in [top, bottom) of the triangle and x in
// [round(xl), round(xr)), xl / xr the two edges' exact crossings of the line at height y (edges taken top-inclusive, bottom-exclusive),
// round = floor(v + 1/2). Fitted to the exe's GetRgnBox results (`half` of 38 picks / turns of REF29's logs): all 38 equal; the rule
// with the crossings at y + 1/2 or the X11 rule [ceil(xl), ceil(xr)) fail on 18 / 4 of them.
// GDI1 begin: the rule is the shared one now (pb::gdi::ConvexSpan, surface_gdi.cpp; docs/GDI_M1.md rule 3)
bool TriContains(const Tri &t, int x, int y)
{
	const pb::gdi::IPoint p[3] = {{t.p[0].x, t.p[0].y}, {t.p[1].x, t.p[1].y}, {t.p[2].x, t.p[2].y}};
	int lo, hi;
	return pb::gdi::ConvexSpan(p, 3, y, lo, hi) && x >= lo && x < hi;
}
// GDI1 end

bool PolyRgn::Contains(int x, int y) const
{
	if (null) return false;
	for (const Tri &t : tris)
		if (TriContains(t, x, y)) return true;
	return false;
}

Rect PolyRgn::Box() const   // GetRgnBox (a null region: the caller's zeros stay)
{
	Rect r{0, 0, 0, 0};
	if (null) return r;
	bool any = false;
	for (const Tri &t : tris) {
		int x0 = t.p[0].x, x1 = t.p[0].x, y0 = t.p[0].y, y1 = t.p[0].y;
		for (const Pt &p : t.p) { x0 = std::min(x0, p.x); x1 = std::max(x1, p.x); y0 = std::min(y0, p.y); y1 = std::max(y1, p.y); }
		for (int y = y0; y <= y1; y++)
			for (int x = x0 - 1; x <= x1 + 1; x++) {
				if (!TriContains(t, x, y)) continue;
				if (!any) { r = Rect{x, y, x + 1, y + 1}; any = true; continue; }
				r.left = std::min(r.left, x); r.top = std::min(r.top, y); r.right = std::max(r.right, x + 1); r.bottom = std::max(r.bottom, y + 1);
			}
	}
	return r;
}

PolyRgn StripRegion(const Strip &s, int x, int y, int size)   // CTStrip::ToRegion 0x5110c0
{
	PolyRgn r;
	std::vector<Pt> pts;
	int n = s.GetTriangles(x, y, size, pts);
	for (int i = 0; i < n; i++) {
		r.null = false;   // CreatePolygonRgn gives a region for every triangle (an empty one included)
		r.tris.push_back(Tri{{pts[(size_t)i * 3], pts[(size_t)i * 3 + 1], pts[(size_t)i * 3 + 2]}});
	}
	return r;
}

// ================================================================ CShape (TU 132), CTangram (TU 131)
void Shape::BuildRegion()   // 0x512160 (the region of every shown strip at the origin and cell; a strip without triangles resets it, as the exe)
{
	for (int i = 0; i < 7; i++) {
		if (strips[i].IsHidden()) continue;
		PolyRgn r = StripRegion(strips[i], ox, oy, cell);
		if (!r.null && !rgn.null) rgn.tris.insert(rgn.tris.end(), r.tris.begin(), r.tris.end());
		else rgn = r;
	}
}

int Tangram::Count() const   // 0x511b50
{
	int n = 0;
	for (int i = 0; i < 8; i++)
		if (pc[i]) n++;
	return n;
}

int Tangram::LastIndex() const   // 0x511b70
{
	int r = -1;
	for (int i = 0; i < 8; i++)
		if (pc[i]) r = i;
	return r;
}

void Tangram::RemoveShape(Shape *s)   // 0x511b00
{
	for (int i = 0; i < 8; i++)
		if (pc[i].get() == s) { pc[i].reset(); return; }
}

// ---------------------------------------------------------------- the stream
bool Reader::U32(uint32_t &v) { if (p + 4 > b.size()) return false; v = Le32(b, p); p += 4; return true; }
bool Reader::I32(int &v) { uint32_t u; if (!U32(u)) return false; v = (int)u; return true; }
bool Reader::U8(uint8_t &v) { if (p + 1 > b.size()) return false; v = b[p++]; return true; }
bool Reader::Str(std::string &s)
{
	uint32_t n;
	if (!U32(n) || p + n > b.size()) return false;
	s.assign((const char *)b.data() + p, n);
	p += n;
	return true;
}

bool LoadStrip(Reader &r, Strip &s)   // CTStrip::Load 0x510eb0 (the id raw, TFlags<E>::Load 0x4a0200 one byte, x and y, the step raw)
{
	return r.I32(s.id) && r.U8(s.fl) && r.I32(s.x) && r.I32(s.y) && r.I32(s.step);
}

bool LoadShape(Reader &r, Shape &s)   // CShape::Load 0x511e20
{
	if (!r.Str(s.name) || !r.U32(s.magic)) return false;
	for (int i = 0; i < 7; i++)
		if (!LoadStrip(r, s.strips[i])) return false;
	if (!r.I32(s.gw) || !r.I32(s.gh)) return false;
	long long n = (long long)s.gh * s.gw;
	s.cells.clear();
	if (n > 0) {
		if (r.p + (size_t)n > r.b.size()) return false;
		s.cells.assign(r.b.begin() + (long)r.p, r.b.begin() + (long)(r.p + (size_t)n));
		r.p += (size_t)n;
	}
	if (!r.I32(s.ox) || !r.I32(s.oy) || !r.I32(s.cell)) return false;
	s.rgn = PolyRgn();   // FreeRegion 0x5121f0
	s.BuildRegion();
	return true;
}

void PutStrip(std::vector<uint8_t> &b, const Strip &s)   // CTStrip::Save 0x510f10
{
	Put32(b, (uint32_t)s.id);
	b.push_back(s.fl);
	Put32(b, (uint32_t)s.x);
	Put32(b, (uint32_t)s.y);
	Put32(b, (uint32_t)s.step);
}

void PutShape(std::vector<uint8_t> &b, const Shape &s)   // CShape::Save 0x511f60
{
	PutStr(b, s.name);
	Put32(b, s.magic);
	for (int i = 0; i < 7; i++) PutStrip(b, s.strips[i]);
	Put32(b, (uint32_t)s.gw);
	Put32(b, (uint32_t)s.gh);
	long long n = (long long)s.gh * s.gw;
	if (n > 0) b.insert(b.end(), s.cells.begin(), s.cells.begin() + (long)std::min<long long>(n, (long long)s.cells.size()));
	Put32(b, (uint32_t)s.ox);
	Put32(b, (uint32_t)s.oy);
	Put32(b, (uint32_t)s.cell);
}

// ================================================================ the float steps
// FLOAT (DropPiece 0x50fb20): s = sc * 0.5, t = (double)g_005d42f8 * s at 53 bits; row = (int)((t * 0.5 + dy) / t); the column by floor() of a
// double quotient (x 2, (int)) or, for the other parity, 1 - (int)(floor((double)(dx / sc)) * -2.0) with dx / sc an INTEGER division
Pt DropCell(int px, int py, Pt base, int sc, int hw, int hh, bool up)
{
	if (px < 0) px = 0;
	else if (px > 0x287) px = 0x287 - sc;   // (sic: 647 - size, the exe's clamp)
	if (py < 0) py = 0;
	else if (py > 0x21b) py = 0x21b - sc;
	double s = sc * 0.5;
	double t = (double)kSqrt3f * s;
	int ry = py - hh - base.y;
	int rx = px - hw - base.x;
	Pt c;
	c.y = FtoL((t * 0.5 + ry) / t);
	if (sc == 0) { c.x = 0; return c; }   // PORT: the exe divided by zero (a size 0 never happens: the file's sizes, the shapes' cells)
	if ((up && c.y % 2 == 0) || (!up && c.y % 2 == 1))
		c.x = FtoL(Floor((rx + s) / (double)sc) * 2);
	else
		c.x = 1 - FtoL(Floor((double)(rx / sc)) * -2.0);
	return c;
}

// FLOAT (PieceScreenPos 0x510600): s = size * 0.5 (g_00589780), t = (double)g_005d42f8 * s; (int)(x * s), (int)(y * t)
Pt ScreenPos(const Strip &g, int size, Pt start, int hw, int hh)
{
	double s = size * 0.5;
	double t = (double)kSqrt3f * s;
	Pt a{FtoL(g.x * s), FtoL(g.y * t)};
	a.x += hw + start.x;
	a.y += hh + start.y;
	return a;
}

void AddCentres(std::list<Centre> &l, const std::vector<Pt> &pts, int n)
{
	for (int i = 0; i < n; i++) {
		const Pt *t = &pts[(size_t)i * 3];
		l.push_back(Centre{(t[0].x + t[2].x + t[1].x) / 3, (t[2].y + t[0].y + t[1].y) / 3});
	}
}

void RemoveCentres(std::list<Centre> &l, const std::vector<Pt> &pts, int n)
{
	for (int i = 0; i < n; i++) {
		const Pt *t = &pts[(size_t)i * 3];
		Centre c{(t[0].x + t[2].x + t[1].x) / 3, (t[2].y + t[0].y + t[1].y) / 3};
		for (int dy = -1; dy <= 1; dy++)
			for (int dx = -1; dx <= 1; dx++)
				for (auto it = l.begin(); it != l.end();) {
					if (it->x == c.x + dx && it->y == c.y + dy) it = l.erase(it);   // TgCentre::Equals 0x510c60
					else ++it;
				}
	}
}

// ================================================================ CTrigramsObject
InterlockObject *Live() { return dynamic_cast<InterlockObject *>(PG().puzzle.get()); }

InterlockObject::InterlockObject(CRubikNotify *host, Directory *dirPuzzle, Directory *dirType)   // 0x50d1d0
	: CBasePuzzle(host, dirPuzzle, dirType)
{
	for (int i = 0; i < 7; i++) m_pieces[i].SetId(i);
	m_zorder.clear();
	for (int i = 0; i < 7; i++) m_zorder.push_front(i);
	InitPieceSlots(nullptr);
}

InterlockObject::~InterlockObject()   // 0x50d420
{
	Teardown();
}

void InterlockObject::Teardown()   // the destructor's own work (pb/puzzle.h CBasePuzzle::EndNow)
{
	if (m_tornDown) return;
	m_tangram.reset();
	for (Surface &s : m_art) s.Destroy();   // DeleteArtSurfaces
	UnloadSounds();
	RemoveButtons();
	m_offscreen.Destroy();
	m_dirtyRgn.Clear();
}

HWND InterlockObject::Start(HINSTANCE inst, HWND parent)   // 0x50d540
{
	CBasePuzzle::Start(inst, parent);
	OpenProgress();   // OpenProgress("", "Progress Box", 0, 100) (the texts are not read)
	SetProgress(0);
	m_offscreen.Create(0x288, 0x21c, 0x10);
	m_dirtyRgn.Clear();   // CreateRectRgn(0, 0, 0, 0)
	bool ok = CreateBackBuffer(0, 0, 0);
	if (ok) {
		ok = CreatePuzzleWindow(0, 0);
		if (ok) {
			ok = m_host->Init("");   // Init_00424ad0(0)
			if (ok) {
				ok = CreateButtons();
				SetProgress(0x21);
				if (ok) {
					ok = LoadSounds();
					SetProgress(0x43);
					if (ok) {
						ok = LoadArt();
						SetProgress(100);
					}
				}
			}
		}
	}
	m_won = 0;
	if (ok) {
		m_tangram.reset(new Tangram);
		m_host->Init("Trigrams");   // g_005a9a10
		LoadPuzzleFile(kFile);      // (its result is not read: the exe's)
		for (int i = 0; i < 7; i++) {
			m_snapPos[i] = Pt{m_pieces[i].x, m_pieces[i].y};
			m_snapAngle[i] = m_pieces[i].GetAngle();
			m_snapFlip[i] = m_pieces[i].IsFlipped() ? 1 : 0;
			m_snapSize[i] = m_sizes[i];
		}
		Render(true);
		if (m_host->GetFlag4B1()) m_flags |= 2;
		else m_flags &= ~2u;
		m_flags |= 0x21;
		if (m_lessonMode) m_flags |= 0x40;
		else m_flags &= ~0x40u;
	}
	CloseProgress();
	InvalidateRect(m_hwndPuzzle, nullptr, 0);   // InvalidateRgn(hwnd, 0, 0)
	UpdateWindow(m_hwndPuzzle);
	if (ok) {
		LessonStage(0);
		return m_hwndPuzzle;
	}
	return nullptr;
}

bool InterlockObject::Tick(double)   // v09 0x50d860 (bit 4 is never set: dead, as in the exe)
{
	if ((m_flags & 0x10) == 0x10) {
		m_host->NotifyFinish();
		m_won = 1;
	}
	return false;
}

LRESULT InterlockObject::HandleMsg(HWND h, UINT msg, WPARAM wp, LPARAM lp)   // 0x50d890
{
	uint32_t f = m_flags;
	if ((f & 1) == 1 && (f & 8) == 0) {
		bool c;
		switch (msg) {
		case WM_KEYDOWN: c = OnKeyDown((int)wp, (int)lp); break;
		case WM_PAINT: c = OnPaint(h); break;
		case WM_SETCURSOR: c = OnSetCursor((int)(lp & 0xffff), (int)((uint32_t)lp >> 16)); break;
		case WM_MOUSEMOVE: case WM_LBUTTONDOWN: case WM_LBUTTONUP: case WM_LBUTTONDBLCLK: case WM_RBUTTONDOWN: case WM_MOUSEWHEEL:
			c = OnMouse(msg, (int)(short)(lp & 0xffff), (int)(short)((lp >> 16) & 0xffff), wp);   // MAKEPOINTS(lParam)
			break;
		default:
			return CBasePuzzle::HandleMsg(h, msg, wp, lp);
		}
		if (c) return 0;
	} else if ((f & 1) == 1 && (f & 8) == 8 && msg == WM_PAINT) {
		OnPaint(h);
	}
	return CBasePuzzle::HandleMsg(h, msg, wp, lp);
}

void InterlockObject::OnPause()   // v12 0x50d980
{
	for (unsigned id = 0x2f45; id <= 0x2f46; id++)
		if (CButton *b = FindButton(id)) b->Disable();   // PORT: a missing button is skipped (the exe dereferenced it)
	m_flags |= 8;
	InvalidateRect(m_hwndPuzzle, nullptr, 0);
	UpdateWindow(m_hwndPuzzle);
}

void InterlockObject::OnResume()   // v13 0x50da40
{
	Render(true);
	if (!m_won)
		for (unsigned id = 0x2f45; id <= 0x2f46; id++)
			if (CButton *b = FindButton(id)) b->Enable();
	m_flags &= ~8u;
}

void InterlockObject::RotatePiece(int idx, bool back)   // 0x50dc00
{
	if (idx < 0) return;
	Sound(m_flags, 0x30d9);
	Strip *p = GetPiece(idx);
	if (!p) return;   // PORT: an index past the pieces (the exe's m_selected is an id < 7 here)
	int a = back ? p->GetAngle() - 60 : p->GetAngle() + 60;
	p->SetAngle(a % 360);
	BuildDragImage();
	DropPiece(PieceScreenPos(m_selected), true);
	Render(false);
	CheckSolved();
	LessonStage(2);   // (no code for 2: a no-op, as the exe)
	if ((m_flags & 0x40) == 0x40 && m_tangram && m_tangram->Count() > 0 && IsSelectedPieceInPlace()) LessonStage(1);
}

void InterlockObject::FlipPiece(int idx)   // 0x50dce0
{
	if (idx < 0) return;
	Sound(m_flags, 0x30d6);
	Strip *p = GetPiece(idx);
	if (!p) return;
	p->SetFlipped(!p->IsFlipped());
	BuildDragImage();
	DropPiece(PieceScreenPos(m_selected), true);
	Render(true);
	CheckSolved();
	LessonStage(3);   // (a no-op)
	if ((m_flags & 0x40) == 0x40 && m_tangram && m_tangram->Count() > 0 && IsSelectedPieceInPlace()) LessonStage(1);
}

void InterlockObject::OnButton(int id)   // v20 0x50ddb0 (the button is looked up and not used: the exe's)
{
	switch (id) {
	case 0x2f45:
		if (m_selected >= 0) FlipPiece(m_selected);
		break;
	case 0x2f46:
		if (m_selected >= 0) RotatePiece(m_selected, false);
		break;
	}
}

void InterlockObject::AutoSolve()   // v22 0x50de60 (Free Puzzle)
{
	Tangram *t = m_tangram.get();
	if (!t) return;
	int i = t->LastIndex() + 1;
	while (i--)
		if (t->GetShape(i)) {
			AcceptShape(i);
			if (!m_tangram) return;
		}
}

bool InterlockObject::ApplyHint()   // v23 0x50dea0
{
	if (m_selected < 0) return false;
	Strip *a = GetPiece(m_selected);
	Tangram *t = m_tangram.get();
	Shape *s = nullptr;
	for (int i = 0; t && i < 8 && !s; i++) s = t->GetShape(i);   // PORT: the exe's search has no end test (unreachable while a shape is left)
	if (!a || !s) return false;
	Strip *c = &s->strips[m_selected];
	if (c->IsHidden()) return false;
	if (c->IsFlipped() != a->IsFlipped()) a->SetFlipped(!a->IsFlipped());
	a->SetAngle(c->GetAngle());
	a->SetPosition(Pt{c->x, c->y});
	m_startPos[m_selected] = Pt{s->ox, s->oy};
	m_sizes[m_selected] = s->cell;
	BuildDragImage();
	Render(true);
	UpdateWindow(m_hwndPuzzle);
	CheckSolved();
	return true;
}

void InterlockObject::ShowHint(bool on)   // v25 0x50dfc0
{
	if (on) {
		std::string s;
		if (LangText(0x3296, s)) {
			ShowPrompt(s, kPromptPos, 0x202);
			m_flags |= 0x80;
		}
	} else {
		ShowPrompt("", kPromptPos, 0x202);
		m_flags &= ~0x80u;
	}
}

bool InterlockObject::SaveState(Directory *dir)   // v26 0x50e100
{
	return SavePuzzleFile(kFile, dir);
}

bool InterlockObject::Restart()   // v27 0x50e170 (the z-order, the half extents and the mouse point are NOT reset: the exe's)
{
	ReleaseCapture();
	m_dragging = false;
	m_won = 0;
	m_selected = -1;
	LoadPuzzleFile(kFile);
	for (int i = 0; i < 7; i++) {
		m_snapPos[i] = Pt{m_pieces[i].x, m_pieces[i].y};
		m_snapAngle[i] = m_pieces[i].GetAngle();
		m_snapFlip[i] = m_pieces[i].IsFlipped() ? 1 : 0;
		m_snapSize[i] = m_sizes[i];
	}
	Render(true);
	m_lessonStage = 0;
	LessonStage(0);
	return true;
}

bool LoadTri(Reader &r, Tangram &t, Strip pieces[7], Pt start[7], int sizes[7], const std::function<bool(const std::string &)> &picture)
{
	uint32_t tag, ver;
	if (!r.U32(tag) || tag != 0x6d677274) return false;   // 'trgm'
	bool ok;
	std::string nm;
	int n = 0;
	if (!r.U32(ver) || ver != 1) ok = false;
	else if (!r.Str(nm) || !picture(nm)) ok = false;
	else ok = r.I32(n);
	for (int j = 0; j < 8; j++) t.pc[j].reset();
	for (int i = 0; ok && i < n; i++) {
		if (i >= 8) { ok = false; break; }   // PORT: the exe wrote past pc[8] (no file of the disc holds more than one shape)
		t.pc[i].reset(new Shape);
		ok = LoadShape(r, *t.pc[i]);
	}
	for (int i = 0; ok && i < 7; i++) {   // CTrigramsObject::Load 0x50e270: 7 x (the strip, the start origin 8 bytes, the size 4 bytes)
		ok = LoadStrip(r, pieces[i]);
		if (ok) ok = r.I32(start[i].x) && r.I32(start[i].y);
		if (ok) ok = r.I32(sizes[i]);
	}
	return ok;
}

bool InterlockObject::LoadState(Reader &r)   // Load 0x50e270 over CTangram::Load 0x511750
{
	if (!m_tangram) return false;
	return LoadTri(r, *m_tangram, m_pieces, m_startPos, m_sizes, [this](const std::string &nm) { return LoadPicture(nm); });
}

std::vector<uint8_t> InterlockObject::StateBytes()   // Save 0x50e300 (CTangram::Save 0x5118c0: Count() shapes from slot 0)
{
	std::vector<uint8_t> b;
	Tangram *t = m_tangram.get();
	int n = t ? t->Count() : 0;
	Put32(b, 0x6d677274);
	Put32(b, 1);
	PutStr(b, t ? t->name : std::string());
	Put32(b, (uint32_t)n);
	for (int i = 0; i < n; i++) {
		if (!t->pc[i]) break;   // PORT: the exe dereferenced an empty slot (a removed lower shape: never with the disc's one-shape files)
		PutShape(b, *t->pc[i]);
	}
	for (int i = 0; i < 7; i++) {
		PutStrip(b, m_pieces[i]);
		Put32(b, (uint32_t)m_startPos[i].x);
		Put32(b, (uint32_t)m_startPos[i].y);
		Put32(b, (uint32_t)m_sizes[i]);
	}
	return b;
}

// ================================================================ the drawing (M39, engineer PORT-IL2: docs/PORT_M39.md)
// The type draws through Windows 98's GDI into 16-bit DIB sections: Polygon per triangle (CTStrip::Draw 0x510fa0: a solid pen of width
// 1, a solid brush) and the drag image's outline (BuildDragImage 0x5106a0: MoveToEx + PolylineTo with a pen of width size / 12, at least
// 2, on Windows 9x). The PIXEL RULES are the system's, NOT READ but MEASURED on the exe's pictures (build/LANEIL2/tools/iltri.py over
// REF29's runs, then the picture gate tests/m39_pics.py):
//  * the brush's fill of a triangle = the region rule of TriContains (rows [top, bottom), the crossings at integer y, the span
//    [round(xl), round(xr))), the colour Windows 98's dithered solid brush (pb::gdi::BrushPixel, M5);
//  * the pen of width 1 = the outline's three lines p0 -> p1 -> p2 -> p0, each Bresenham's with its end pixel left out (pbwin::LineTo's
//    rule), the colour a solid pen's (pbwin::SolidPixel);
//  * the pen of width 2 = every segment swept by the axis-aligned SQUARE [-1, 1] x [-1, 1] (the convex hull of the squares at its two
//    ends), filled by the same region rule: MEASURED on 8 drag images of REF29's inputs1 (every pixel equal); a round pen (the capsule of
//    radius 1, the pixel centres at +0 or +0.5, radius 1 .. 1.5) leaves 88 .. 256 px of the first one wrong.
// GDI1 begin: these three rules are the port's shared GDI rules now (pb::gdi ScanConvex / ThinSegment / WideSegment, surface_gdi.cpp:
// docs/GDI_M1.md rules 3, 2, 1). The 1 px pen is the one rule of Find and Fill and Interlock (the nearest pixel walked from the left / top
// end, ties toward -y for x-major lines; PORT-IL2's Bresenham from the left / top end differed only at ties none of this type's stations
// show). The local copies (ConvexRows, PenLine, WideLine's hull) are deleted.
// GDI1 end
namespace {
void PutPixel(Surface &s, int x, int y, uint32_t v)
{
	if (x >= 0 && y >= 0 && x < s.Width() && y < s.Height()) pb::gdi::WritePixel(s, x, y, v);
}

// GDI1 begin
pb::gdi::IPoint P(const Pt &p) { return pb::gdi::IPoint{p.x, p.y}; }
// GDI1 end

void Log(const char *fmt, int n, const int *v)
{
	if (!g_drawLog) return;
	char b[64];
	*g_drawLog += fmt;
	for (int i = 0; i < n; i++) { std::snprintf(b, sizeof b, " %d", v[i]); *g_drawLog += b; }
	*g_drawLog += ";";
}

// GDI's Polygon of one triangle: the brush's fill, then the pen's outline
void PolygonTri(Surface &s, const Pt *t, ColorRef pen, ColorRef brush)
{
	if (g_drawLog) { int v[6] = {t[0].x, t[0].y, t[1].x, t[1].y, t[2].x, t[2].y}; Log("poly", 6, v); }
	if (!s.HasPixels()) return;
	// GDI1 begin (the shared rules: docs/GDI_M1.md)
	const pb::gdi::IPoint q[3] = {P(t[0]), P(t[1]), P(t[2])};
	pb::gdi::ScanConvex(q, 3, [&](int x0, int x1, int y) {
		if (y < 0 || y >= s.Height()) return;
		for (int x = std::max(x0, 0); x < std::min(x1, s.Width()); x++) pb::gdi::WritePixel(s, x, y, pb::gdi::BrushPixel(s, x, y, brush, false));
	});
	uint32_t pv = SolidPixel(s, pen);
	for (int i = 0; i < 3; i++)
		pb::gdi::ThinSegment(t[i].x, t[i].y, t[(i + 1) % 3].x, t[(i + 1) % 3].y, [&](int x, int y) { PutPixel(s, x, y, pv); });
	// GDI1 end
}

// GDI1 begin: a pen of width W (>= 2) from a to b = the shared rule 1 (pb::gdi::WideSegment; MEASURED for W = 2; PORT: a wider pen (a size
// of 36 or more) takes the same sweep with W / 2, NOT MEASURED: no reachable piece is that large)
void WideLine(Surface &s, Pt a, Pt b, int w, uint32_t v)
{
	pb::gdi::WideSegment(a.x, a.y, b.x, b.y, w, [&](int x0, int x1, int y) {
		for (int x = x0; x < x1; x++) PutPixel(s, x, y, v);
	});
}
// GDI1 end
} // namespace

std::string *g_drawLog = nullptr;

void DrawStrip(Surface &s, const Strip &st, int x, int y, int size, bool silhouette)   // CTStrip::Draw 0x510fa0
{
	if (!s.HasPixels() && !g_drawLog) return;
	ColorRef pen = silhouette ? 0xc0c0c0 : 0;   // CreatePen(PS_SOLID, 1, flag ? light grey : black)
	// g_0058c7c8[GetId()] (PORT: an id outside 0 .. 6 (never on the disc) draws black where the exe read past the table)
	const PieceTable &tb = Table();
	ColorRef brush = silhouette ? 0 : (st.GetId() >= 0 && st.GetId() < 7 ? tb.colours[st.GetId()] : 0);
	if (g_drawLog) { int v[3] = {0, 1, (int)pen}; Log("pen", 3, v); v[0] = (int)brush; Log("brush", 1, v); }
	std::vector<Pt> pts;
	int n = st.GetTriangles(x, y, size, pts);
	while (n--) PolygonTri(s, &pts[(size_t)n * 3], pen, brush);
}

// BuildDragImage 0x5106a0's drawing: the region box of the strip at 0,0 (GetRgnBox), Clear(0xff00ff) (fn_0047fcb0), the strip at
// p = -box.lefttop + (w / 2 - box.w / 2, h / 2 - box.h / 2), then a pen CreatePen(PS_INSIDEFRAME, n, PALETTERGB white) with n = size / 12
// (Windows 9x: GetVersionExA's platform; PORT: the 9x branch always, the reference platform; size / 8 on NT), at least 2, and per
// triangle (last to first) MoveToEx(p2) + PolylineTo(p0, p1, p2). (PS_INSIDEFRAME has no frame to keep inside on a polyline: a solid pen.)
void DrawDragImage(Surface &s, const Strip &st, int size)
{
	if (!s.HasPixels() && !g_drawLog) return;
	Rect rc = StripRegion(st, 0, 0, size).Box();
	if (g_drawLog) { int v[4] = {rc.left, rc.top, rc.right, rc.bottom}; Log("box", 4, v); v[0] = 0xff00ff; Log("clear", 1, v); }
	if (s.HasPixels()) s.Clear(0xff00ff);
	int px = -rc.left + (s.Width() / 2 - (rc.right - rc.left) / 2);
	int py = -rc.top + (s.Height() / 2 - (rc.bottom - rc.top) / 2);
	DrawStrip(s, st, px, py, size, false);
	int n = size / 12;
	if (n <= 2) n = 2;
	const ColorRef kPen = 0x2ffffff;   // PALETTERGB(255, 255, 255)
	if (g_drawLog) { int v[3] = {6, n, (int)kPen}; Log("pen", 3, v); }   // PS_INSIDEFRAME
	uint32_t white = SolidPixel(s, kPen & 0xffffff);
	std::vector<Pt> pts;
	int cnt = st.GetTriangles(px, py, size, pts);
	while (cnt--) {
		const Pt *t = &pts[(size_t)cnt * 3];
		if (g_drawLog) {
			int m[2] = {t[2].x, t[2].y}, v[6] = {t[0].x, t[0].y, t[1].x, t[1].y, t[2].x, t[2].y};
			Log("move", 2, m);
			Log("polyto", 6, v);
		}
		if (!s.HasPixels()) continue;
		WideLine(s, t[2], t[0], n, white);
		WideLine(s, t[0], t[1], n, white);
		WideLine(s, t[1], t[2], n, white);
	}
}

void InterlockObject::DrawPicture()   // 0x50f380 (the picture centred in the 648 x 540 window)
{
	if (!m_art[1].HasPixels()) return;
	int w = m_art[1].Width(), h = m_art[1].Height();
	m_work.BitBlt((0x288 - w) / 2, (0x21c - h) / 2, w, h, &m_art[1], 0, 0, kRopSrcCopy);
}

void InterlockObject::DrawPiecesInZOrder()   // 0x50f3f0 (front to back of the list; hidden pieces and the selected one left out)
{
	for (int k : m_zorder) {
		Strip *s = GetPiece(k);
		if (s && !s->IsHidden() && m_selected != k) DrawStrip(m_work, *s, m_startPos[k].x, m_startPos[k].y, m_sizes[k], false);
	}
}

void InterlockObject::DrawSilhouette()   // 0x50f5f0 (the shapes from the last slot down; CShape::Draw 0x512090: its shown strips in order)
{
	if (!m_tangram) return;
	int n = m_tangram->LastIndex() + 1;
	while (n-- != 0) {
		Shape *sh = m_tangram->GetShape(n);
		if (sh) DrawShape(m_work, *sh);
	}
}

void DrawShape(Surface &s, const Shape &sh)   // CShape::Draw 0x512090 (its strips 0 .. 6 not hidden, at the origin and cell, flag 1)
{
	for (int i = 0; i < 7; i++)
		if (!sh.strips[i].IsHidden()) DrawStrip(s, sh.strips[i], sh.ox, sh.oy, sh.cell, true);
}

// Render 0x50e3c0: background.jpg, DrawPicture 0x50f380, DrawSilhouette 0x50f5f0, DrawPiecesInZOrder 0x50f3f0, DrawHeldPiece 0x50f460,
// then InvalidateRgn(window, 0, 0) (the whole window) when asked
void InterlockObject::Render(bool invalidate)
{
	if (m_art[0].HasPixels()) m_work.BitBlt(0, 0, m_art[0].Width(), m_art[0].Height(), &m_art[0], 0, 0, kRopSrcCopy);
	DrawPicture();
	DrawSilhouette();
	DrawPiecesInZOrder();
	DrawHeldPiece();
	if (invalidate) InvalidateRect(m_hwndPuzzle, nullptr, 0);
}

void InterlockObject::InitPieceSlots(Shape *p)   // 0x50e430
{
	int x = p ? p->ox : 0, y = p ? p->oy : 0, size = p ? p->cell : 0x20;
	for (int i = 0; i < 7; i++) {
		m_startPos[i] = Pt{x, y};
		m_sizes[i] = size;
	}
}

bool InterlockObject::LoadPuzzleFile(const std::string &name)   // 0x50e4a0
{
	MultiFile f;
	// PORT: opened read-only (the exe passes access 0; the file is only read); the second try is the exe's: the name without a directory
	bool open = (m_dirPuzzle && f.Open(name, m_dirPuzzle, true)) || f.Open(name, nullptr, true);
	if (!open) return false;
	uint32_t len = f.Size();
	std::vector<uint8_t> buf(len);
	bool r = len == 0 || f.Read(buf.data(), len);
	if (r) {
		Reader rd{buf};
		r = LoadState(rd);
		m_flags &= ~0x80u;
	}
	f.Close();
	return r;
}

bool InterlockObject::SavePuzzleFile(const std::string &name, Directory *dir)   // 0x50e5f0
{
	std::vector<uint8_t> b = StateBytes();
	MultiFile f;
	if (!f.Create(name, dir)) return false;
	bool t = f.Write(b.data(), (uint32_t)b.size());
	f.Close();
	return t;
}

bool InterlockObject::CreateButtons()   // 0x50e710 (Rotate 0x2f46 at 747,365, then Flip 0x2f45 at 747,420; the type's folder)
{
	bool ok = m_host->AddPushButton(0x2f46, {"rotate_u.png", "rotate_d.png", "rotate_uh.png", "rotate_dh.png"}, RECT{0x2eb, 0x16d, 0, 0}, m_dirType);
	if (ok) m_host->AddPushButton(0x2f45, {"flip_u.png", "flip_d.png", "flip_uh.png", "flip_dh.png"}, RECT{0x2eb, 0x1a4, 0, 0}, m_dirType);
	return ok;
}

void InterlockObject::RemoveButtons()   // 0x50ebf0
{
	m_host->RemoveObject(0x2f46);
	m_host->RemoveObject(0x2f45);
}

bool InterlockObject::LoadSounds()   // 0x50ec20 (the names from the game's own module; the result is always true)
{
	bool ok = m_host->IsAudioAvailable();
	for (int id = 0x30d5; ok && id <= 0x30e3; id++) {
		std::string s;
		ok = ExeText((uint32_t)id, s);
		if (ok) ok = Music_LoadSound(id, s, m_dirType);   // f_0043c500(id, s, DirType())
	}
	return true;
}

void InterlockObject::UnloadSounds()   // 0x50ecc0
{
	for (int i = 0x30d5; i <= 0x30e3; i++) Music_FreeSound(i);
}

bool InterlockObject::LoadArt()   // 0x50ece0
{
	if (!m_art[0].Load("background.jpg", m_dirType, 0, 0, 1)) return false;
	if (!m_art[0].SetBitDepth(0x10)) return false;
	return m_art[2].Create(0x96, 0x96, 0x10);
}

bool InterlockObject::OnSetCursor(int, int)   // 0x50ee10 (bit 2, the held cursor 0x2f1f, is never set: dead as in the exe)
{
	POINT pt{0, 0};
	GetCursorPos(&pt);
	ScreenToClient(m_hwndPuzzle, &pt);
	int id = 0;
	bool ok;
	if ((m_flags & 4) == 4) { id = 0x2f1f; ok = true; }
	else if (pt.x < 0 || pt.x >= 0x288 || pt.y < 0 || pt.y >= 0x21c) ok = false;
	else if ((m_flags & 0x80) == 0x80) { id = 0x2f1d; ok = true; }
	else ok = false;
	if (ok) SetCursor(LoadCursorA(m_hInstance, MAKEINTRESOURCEA(id)));
	return ok;
}

bool InterlockObject::OnKeyDown(int key, int)   // 0x50eec0
{
	switch (key) {
	case VK_PRIOR: if (m_selected >= 0) RotatePiece(m_selected, false); return true;
	case VK_NEXT: if (m_selected >= 0) RotatePiece(m_selected, true); return true;
	case VK_HOME: if (m_selected >= 0) FlipPiece(m_selected); return true;
	default: return false;
	}
}

bool InterlockObject::OnMouse(UINT msg, int x, int y, WPARAM wp)   // 0x50ef20 (the point of EVERY message is stored: a screen point for the wheel)
{
	m_mouseX = x;
	m_mouseY = y;
	Pt pt{x, y};
	switch (msg) {
	case WM_LBUTTONDOWN:
		if (PickPiece(pt, false)) {
			if ((m_flags & 0x80) == 0x80) {
				if (IsSelectedPieceInPlace()) {
					std::string s;
					LangText(0xce9, s);
					ShowMessage(s, "Message Box");
				}
				m_host->AfterHintUsed(true);   // (the hint is spent even when the piece was already right: the exe's)
				ApplyHint();
				ShowPrompt("", kPromptPos, 0x202);
				m_flags &= ~0x80u;
			} else {
				SetCapture(m_hwndPuzzle);
				m_dragging = true;
				Render(true);
				return true;
			}
		}
		ReleaseCapture();
		m_dragging = false;
		Render(true);
		return true;
	case WM_LBUTTONDBLCLK:
		if (m_selected >= 0) FlipPiece(m_selected);
		return true;
	case WM_LBUTTONUP:
		if (m_dragging) {
			DragPiece(pt);
			ReleaseCapture();
			m_dragging = false;
			if (DropPiece(pt, false)) Render(true);
			CheckSolved();
		}
		return true;
	case WM_MOUSEMOVE:
		if (m_dragging) DragPiece(pt);
		return true;
	case WM_MOUSEWHEEL: {
		int i = m_selected;
		if (i >= 0) {
			short d = (short)((uint32_t)wp >> 16);
			if (d >= 0x78) RotatePiece(i, false);
			else if (d <= -0x78) RotatePiece(i, true);
		}
		return true;
	}
	case WM_RBUTTONDOWN:
		if (!m_dragging) {
			int old = m_selected;
			PickPiece(pt, true);
			if (m_selected < 0) m_selected = old;
		}
		if (m_selected >= 0) {
			Render(true);
			RotatePiece(m_selected, false);
		}
		return true;
	default:
		return false;
	}
}

// OnPaint 0x50f220: not paused: the paint rectangle of the work surface, then the overlays (the tips, the prompt); in a lesson (flag bit 6,
// M39) both are composed first in the off-screen surface m_offscreen (648 x 540 x 16) and the rectangle copied from there; paused: the
// backdrop
bool InterlockObject::OnPaint(HWND h)
{
	PAINTSTRUCT ps;
	BeginPaint(h, &ps);
	if (m_work.HasPixels()) {
		if ((m_flags & 8) != 8) {
			RECT rc = ps.rcPaint;
			if ((m_flags & 0x40) == 0x40) {
				HDC a = CreateSurfaceDC(m_offscreen);
				HDC b = CreateSurfaceDC(m_work);
				BitBlt(a, rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top, b, rc.left, rc.top, kRopSrcCopy);
				DeleteDC(b);
				PaintOverlays(a);
				BitBlt(ps.hdc, rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top, a, rc.left, rc.top, kRopSrcCopy);
				DeleteDC(a);
			} else {
				HDC src = CreateSurfaceDC(m_work);
				BitBlt(ps.hdc, rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top, src, rc.left, rc.top, kRopSrcCopy);
				DeleteDC(src);
				PaintOverlays(ps.hdc);
			}
		} else {
			PaintBackdropDC(ps.hdc);
		}
	}
	EndPaint(h, &ps);
	return true;
}

void InterlockObject::DrawHeldPiece()   // 0x50f460 (M39: the drag image TransBlt with the key 0xff00ff; the dirty region and InvalidateRgn)
{
	Pt sp{0, 0};
	if (m_selected >= 0 && !m_dragging) sp = PieceScreenPos(m_selected);
	HeldBoxes hb = HeldPieceBoxes(m_selected, m_dragging, m_mouseX, m_mouseY, sp, m_art[2].Width(), m_art[2].Height());
	if (hb.drawn) {
		m_work.TransBlt(hb.d.left, hb.d.top, hb.d.right, hb.d.bottom, &m_art[2], 0, 0, 0xff00ff);   // CDIBSurface::TransBlt 0x480110
		m_dirtyRgn.Add(hb.d);
	}
	InvalidateRegion(m_hwndPuzzle, m_dirtyRgn, 0);
	m_dirtyRgn.Clear();   // SetRectRgn
	if (!RectEmpty(hb.dirty)) m_dirtyRgn.Add(hb.dirty);
}

HeldBoxes HeldPieceBoxes(int selected, bool dragging, int mx, int my, Pt screenPos, int w, int h)   // DrawHeldPiece 0x50f460's arithmetic
{
	HeldBoxes r;
	Pt pos{0, 0}, sz{0, 0};
	if (selected >= 0) {
		sz = Pt{w, h};
		if (dragging) {
			pos = Pt{mx, my};
			if (pos.x < 0) pos.x = 0;
			else if (pos.x > 0x287) pos.x = 0x287;
			if (pos.y < 0) pos.y = 0;
			else if (pos.y > 0x21b) pos.y = 0x21b;
		} else {
			pos = screenPos;
		}
		r.d.top = pos.y - sz.y / 2;
		r.d.left = pos.x - sz.x / 2;
		r.d.right = r.d.left + sz.x;
		r.d.bottom = r.d.top + sz.y;
		r.drawn = true;
	}
	int hh = (sz.y + 1) / 2, ww = (sz.x + 1) / 2;
	r.dirty = Rect{pos.x - ww, pos.y - hh, pos.x + ww, pos.y + hh};
	return r;
}

void InterlockObject::LessonStage(int stage)   // 0x50f630 (only 0 and 1 have code: 2, 3, 4 are no-ops, as in the exe)
{
	if ((m_flags & 0x40) != 0x40) return;
	if (stage == 0) {
		m_lessonStage = 1;
		ShowTip("", kTipPos, 700, 1);
		std::string s;
		LangText(0x3264, s);   // ShowTipById 0x46fe90: LoadString from the language module, then ShowTip
		ShowTip(s, kTipPos, 700, 1);
	} else if (stage == 1) {
		int old = m_lessonStage, save = m_selected;
		if (m_lessonStage == 1) {
			m_selected = 1;
			if (IsSelectedPieceInPlace()) {
				m_selected = 3;
				if (IsSelectedPieceInPlace()) m_lessonStage = 2;
			}
		}
		if (m_lessonStage == 2) {
			m_selected = 0;
			if (IsSelectedPieceInPlace()) {
				m_selected = 6;
				if (IsSelectedPieceInPlace()) m_lessonStage = 3;
			}
		}
		if (m_lessonStage == 3) {
			m_selected = 4;
			if (IsSelectedPieceInPlace()) {
				m_selected = 5;
				if (IsSelectedPieceInPlace()) m_lessonStage = 4;
			}
		}
		m_selected = save;
		if (old == m_lessonStage) return;
		uint32_t id = m_lessonStage == 2 ? 0x3265 : m_lessonStage == 3 ? 0x3266 : m_lessonStage == 4 ? 0x3267 : 0;
		if (id) {
			std::string s;
			LangText(id, s);
			ShowTip(s, kTipPos, 700, 1);
		}
	}
}

bool PieceInPlace(const Tangram &t, const Strip pieces[7], const Pt start[7], const int sizes[7], int sel)   // 0x50f840's body
{
	const Shape *sh = t.GetShape(0);
	if (!sh || sel < 0 || sel > 6) return false;   // PORT: an index past the strips (never: the selection is a piece id 0 .. 6)
	const Strip *st = &sh->strips[sel];
	if (st->IsHidden()) return false;
	std::list<Centre> l;
	std::vector<Pt> pts;
	int n = st->GetTriangles(sh->ox, sh->oy, sh->cell, pts);
	AddCentres(l, pts, n);
	n = pieces[sel].GetTriangles(start[sel].x, start[sel].y, sizes[sel], pts);
	RemoveCentres(l, pts, n);
	return l.empty();
}

int SolvedShape(const Tangram &t, const Strip pieces[7], const Pt start[7], const int sizes[7])   // 0x50fe20's body
{
	int i = t.LastIndex() + 1;
	std::vector<Pt> pts;
	while (i--) {
		const Shape *sh = t.GetShape(i);
		if (!sh) continue;
		std::list<Centre> l;
		for (int k = 0; k < 7; k++) {
			const Strip *st = &sh->strips[k];
			if (st->IsHidden()) continue;
			int n = st->GetTriangles(sh->ox, sh->oy, sh->cell, pts);
			AddCentres(l, pts, n);
		}
		for (int k = 0; k < 7; k++) {
			if (pieces[k].IsHidden()) continue;
			int n = pieces[k].GetTriangles(start[k].x, start[k].y, sizes[k], pts);
			RemoveCentres(l, pts, n);
		}
		if (l.empty()) return i;
	}
	return -1;
}

bool InterlockObject::IsSelectedPieceInPlace()   // 0x50f840 (shape slot 0 only)
{
	return m_tangram && PieceInPlace(*m_tangram, m_pieces, m_startPos, m_sizes, m_selected);
}

bool InterlockObject::DropPiece(Pt pt, bool silent)   // 0x50fb20 (the pointer is the piece's MIDDLE: a click re-drops a piece centred on it)
{
	bool ok = m_selected >= 0;
	if (ok) {
		Strip *g = GetPiece(m_selected);
		if (g) {
			if (!silent) Sound(m_flags, 0x30d8);
			Pt c = DropCell(pt.x, pt.y, m_startPos[m_selected], m_sizes[m_selected], m_halfW, m_halfH, g->StartsUp());
			g->SetPosition(c);
			if ((m_flags & 0x40) == 0x40 && m_tangram && m_tangram->Count() > 0 && IsSelectedPieceInPlace() && FindSolvedShape() < 0) LessonStage(1);
		}
	}
	return ok;
}

bool InterlockObject::DragPiece(Pt pt)   // 0x50fd30 (the shape under the POINTER gives the piece its origin and cell; leaving it keeps them)
{
	bool ok = m_selected >= 0;
	if (ok) {
		Tangram *t = m_tangram.get();
		int n = t ? t->LastIndex() + 1 : 0;
		while (n-- != 0) {
			Shape *sh = t->GetShape(n);
			if (sh && sh->HitTest(pt.x, pt.y)) {
				bool changed = sh->cell != m_sizes[m_selected];
				m_startPos[m_selected] = Pt{sh->ox, sh->oy};
				m_sizes[m_selected] = sh->cell;
				if (changed) BuildDragImage();
				break;
			}
		}
		Render(false);
		UpdateWindow(m_hwndPuzzle);
	}
	return ok;
}

int InterlockObject::FindSolvedShape()   // 0x50fe20 (congruent pieces are interchangeable: centroids, not ids)
{
	return m_tangram ? SolvedShape(*m_tangram, m_pieces, m_startPos, m_sizes) : -1;
}

void InterlockObject::WinSequence()   // 0x510200
{
	if ((m_flags & 0x40) == 0x40) {
		LessonStage(4);   // (a no-op)
		ShowTip("", kTipPos, 700, 1);
	}
	if ((m_flags & 0x80) == 0x80) {
		ShowPrompt("", kPromptPos, 0x202);
		m_host->AfterHintUsed(false);
		m_flags &= ~0x80u;
		ReleaseCapture();
		m_dragging = false;
	}
	if (m_dragging) {
		ReleaseCapture();
		m_dragging = false;
	}
	m_selected = -1;
	for (int i = 0; i < 7; i++) m_pieces[i].SetHidden(true);
	for (unsigned id = 0x2f45; id <= 0x2f46; id++)
		if (CButton *b = FindButton(id)) b->Disable();
	m_won = 1;
	Render(true);
	UpdateWindow(m_hwndPuzzle);
	m_host->SetMode(0);
	m_host->NotifyFinish();
}

void InterlockObject::AcceptShape(int arg)   // 0x510520 (the snapshot restored: size, flip, angle, cell; NOT the start origins nor the z-order)
{
	Tangram *t = m_tangram.get();
	if (!t) return;
	t->RemoveShape(t->GetShape(arg));
	for (int i = 0; i < 7; i++) {
		m_sizes[i] = m_snapSize[i];
		m_pieces[i].SetFlipped(m_snapFlip[i] != 0);
		m_pieces[i].SetAngle(m_snapAngle[i]);
		m_pieces[i].SetPosition(m_snapPos[i]);
	}
	if (t->Count() == 0) {
		WinSequence();
		return;
	}
	Render(true);
	UpdateWindow(m_hwndPuzzle);
}

void InterlockObject::CheckSolved()   // 0x5105e0
{
	int r = FindSolvedShape();
	if (r >= 0) AcceptShape(r);
}

Pt InterlockObject::PieceScreenPos(int i)   // 0x510600
{
	Strip *g = GetPiece(i);
	if (!g) return Pt{m_halfW, m_halfH};   // PORT: no piece (never: the callers pass the selection)
	return ScreenPos(*g, m_sizes[i], m_startPos[i], m_halfW, m_halfH);
}

void InterlockObject::BuildDragImage()   // 0x5106a0
{
	if (m_selected < 0) return;
	Strip *st = GetPiece(m_selected);
	if (!st) return;
	DrawDragImage(m_art[2], *st, m_sizes[m_selected]);   // M39: the drag image (the region box at 0,0, the key, the piece, the outline)
	// the half extent: the box of the piece's region at its slot
	Rect r = StripRegion(*st, m_startPos[m_selected].x, m_startPos[m_selected].y, m_sizes[m_selected]).Box();
	m_halfW = (r.right - r.left) / 2;
	m_halfH = (r.bottom - r.top) / 2;
}

bool InterlockObject::PieceUnder(Pt pt)   // PAN1: PickPiece's test alone
{
	for (int i : m_zorder) {
		Strip *s = GetPiece(i);
		if (!s || s->IsHidden()) continue;
		PolyRgn r = StripRegion(*s, m_startPos[i].x, m_startPos[i].y, m_sizes[i]);
		if (!r.null && r.Contains(pt.x, pt.y)) return true;
	}
	return false;
}

bool InterlockObject::PickPiece(Pt pt, bool quiet)   // 0x510950 (from the TOP of the z-order down; the hit moves to the top)
{
	m_selected = -1;
	Strip *hit = nullptr;
	Rect rc{0, 0, 0, 0};
	if (!m_zorder.empty()) {
		auto it = m_zorder.end();
		--it;
		for (;;) {
			Strip *s = GetPiece(*it);
			if (s && !s->IsHidden()) {
				PolyRgn r = StripRegion(*s, m_startPos[*it].x, m_startPos[*it].y, m_sizes[*it]);
				if (!r.null && r.Contains(pt.x, pt.y)) {
					hit = s;
					rc = r.Box();
					break;
				}
			}
			if (it == m_zorder.begin()) break;
			--it;
		}
	}
	if (hit) {
		if (!quiet && hit->GetId() >= 0 && hit->GetId() <= 6) Sound(m_flags, 0x30dc + hit->GetId());   // the colour sounds 0x30dc .. 0x30e2
		m_selected = hit->GetId();
		BuildDragImage();
		m_halfW = (rc.right - rc.left) / 2;
		m_halfH = (rc.bottom - rc.top) / 2;
		int cur = m_selected;
		m_zorder.remove(cur);
		m_zorder.push_back(cur);
	}
	return m_selected >= 0;
}

bool InterlockObject::LoadPicture(const std::string &path)   // CTangram::LoadPicture 0x5119b0 (by its FILE NAME from the puzzle folder)
{
	Surface &dib = m_art[1];
	size_t k = path.find_last_of("\\/:");
	std::string fname = k == std::string::npos ? path : path.substr(k + 1);   // _splitpath: the name and the extension
	bool l = true;
	if (!path.empty()) l = dib.Load(fname, m_dirPuzzle, 0, 0, 1);
	bool ok = l ? true : dib.LoadFile(path, "", 0, 0);
	if (ok) {
		dib.SetBitDepth(0x10);
		if (m_tangram) m_tangram->name = path;
	}
	return ok;
}

// ================================================================ the hook's texts and points
const Shape *HookFirst(InterlockObject &o, int *slot)   // th_ilfirst
{
	for (int j = 0; o.m_tangram && j < 8; j++)
		if (const Shape *s = o.m_tangram->GetShape(j)) {
			if (slot) *slot = j;
			return s;
		}
	return nullptr;
}

int HookTop(InterlockObject &o, int x, int y)   // th_iltop
{
	std::vector<int> z(o.m_zorder.begin(), o.m_zorder.end());
	if (z.size() > 16) z.resize(16);
	for (int k = (int)z.size() - 1; k >= 0; k--) {
		int i = z[(size_t)k];
		if (i < 0 || i > 6) continue;
		const Strip &s = o.m_pieces[i];
		if (s.IsHidden()) continue;
		PolyRgn r = StripRegion(s, o.m_startPos[i].x, o.m_startPos[i].y, o.m_sizes[i]);
		if (!r.null && r.Contains(x, y)) return i;
	}
	return -1;
}

bool HookPick(InterlockObject &o, int k, Pt &out)   // th_ilpick
{
	const Strip &s = o.m_pieces[k];
	if (s.IsHidden()) return false;
	int sx = o.m_startPos[k].x, sy = o.m_startPos[k].y, sz = o.m_sizes[k];
	std::vector<Pt> pts;
	int n = s.GetTriangles(sx, sy, sz, pts);
	if (n < 0 || n > 5) n = 0;
	Rect bx = StripRegion(s, sx, sy, sz).Box();
	int mx = (bx.left + bx.right) / 2, my = (bx.top + bx.bottom) / 2;
	long best = -1;
	for (int i = 0; i < n; i++) {
		const Pt *t = &pts[(size_t)i * 3];
		int cx = (t[0].x + t[2].x + t[1].x) / 3, cy = (t[2].y + t[0].y + t[1].y) / 3;
		if (HookTop(o, cx, cy) != k) continue;
		long d = (long)(cx - mx) * (cx - mx) + (long)(cy - my) * (cy - my);
		if (best < 0 || d < best) { best = d; out = Pt{cx, cy}; }
	}
	return best >= 0;
}

bool HookInPlace(InterlockObject &o, const Shape &sh, int k, int t)   // th_ilinplace
{
	const Strip &st = sh.strips[t], &s = o.m_pieces[k];
	if (st.IsHidden()) return false;
	std::vector<Pt> a, b;
	int na = st.GetTriangles(sh.ox, sh.oy, sh.cell, a);
	int nb = s.GetTriangles(o.m_startPos[k].x, o.m_startPos[k].y, o.m_sizes[k], b);
	if (na < 0 || na > 5) na = 0;
	if (nb < 0 || nb > 5) nb = 0;
	int left[5] = {}, rest = na;
	for (int i = 0; i < na; i++) left[i] = 1;
	for (int j = 0; j < nb; j++) {
		int cx = (b[(size_t)j * 3].x + b[(size_t)j * 3 + 2].x + b[(size_t)j * 3 + 1].x) / 3, cy = (b[(size_t)j * 3 + 2].y + b[(size_t)j * 3].y + b[(size_t)j * 3 + 1].y) / 3;
		for (int i = 0; i < na; i++) {
			int ax = (a[(size_t)i * 3].x + a[(size_t)i * 3 + 2].x + a[(size_t)i * 3 + 1].x) / 3, ay = (a[(size_t)i * 3 + 2].y + a[(size_t)i * 3].y + a[(size_t)i * 3 + 1].y) / 3;
			if (left[i] && ax - cx >= -1 && ax - cx <= 1 && ay - cy >= -1 && ay - cy <= 1) { left[i] = 0; rest--; }
		}
	}
	return rest == 0;
}

bool HookDrop(InterlockObject &o, const Shape &sh, int k, int t, Pt &out)   // th_ildrop
{
	const Strip &s = o.m_pieces[k], &st = sh.strips[t];
	int ox = sh.ox, oy = sh.oy, c = sh.cell;
	int sz = o.m_sizes[k], bxx = sz == c ? o.m_startPos[k].x : ox, byy = sz == c ? o.m_startPos[k].y : oy;
	Rect bx = StripRegion(s, bxx, byy, c).Box();
	int hw = (bx.right - bx.left) / 2, hh = (bx.bottom - bx.top) / 2;
	bool up = s.StartsUp();
	int tx = st.x, ty = st.y;
	double hs = c * 0.5, ht = (double)kSqrt3f * hs;
	int x0 = ox + hw + FtoL(tx * hs), y0 = oy + hh + FtoL(ty * ht);
	long best = -1;
	for (int y = y0 - c; y <= y0 + c; y++)
		for (int x = x0 - c; x <= x0 + c; x++) {
			if (x < 0 || y < 0 || x > 0x287 || y > 0x21b) continue;
			Pt q = DropCell(x, y, Pt{ox, oy}, c, hw, hh, up);
			if (q.x != tx || q.y != ty) continue;
			if (!sh.HitTest(x, y)) continue;
			long d = (long)(x - x0) * (x - x0) + (long)(y - y0) * (y - y0);
			if (best < 0 || d < best) { best = d; out = Pt{x, y}; }
		}
	return best >= 0;
}

std::string HookStateText(InterlockObject &o, bool full, int wox, int woy)   // th_ilstate
{
	char line[600];
	std::string t;
	int ns = 0;
	for (int j = 0; o.m_tangram && j < 8; j++)
		if (o.m_tangram->GetShape(j)) ns++;
	std::snprintf(line, sizeof line, "interlock: shapes %d selected %d dragging %d flags %lu lesson %d won %d mouse %d,%d half %d,%d zorder", ns, o.m_selected,
	              (int)o.m_dragging, (unsigned long)o.m_flags, o.m_lessonStage, (int)o.m_won, o.m_mouseX, o.m_mouseY, o.m_halfW, o.m_halfH);
	t += line;
	int k = 0;
	for (int z : o.m_zorder) {
		if (k >= 16) break;
		std::snprintf(line, sizeof line, "%s%d", k ? "," : " ", z);
		t += line;
		k++;
	}
	if (full) {
		std::snprintf(line, sizeof line, " window origin %d,%d", wox, woy);
		t += line;
	}
	t += "\n";
	const Shape *first = HookFirst(o, nullptr);
	for (int i = 0; i < 7; i++) {
		const Strip &s = o.m_pieces[i];
		std::snprintf(line, sizeof line, " piece %d id %d flip %d hidden %d pos %d,%d step %d start %d,%d size %d snap %d,%d,%d,%d,%d", i, s.id, s.fl & 1,
		              (s.fl >> 1) & 1, s.x, s.y, s.step, o.m_startPos[i].x, o.m_startPos[i].y, o.m_sizes[i], o.m_snapPos[i].x, o.m_snapPos[i].y,
		              o.m_snapAngle[i], (int)o.m_snapFlip[i], o.m_snapSize[i]);
		t += line;
		if (full) {
			Pt a{-1, -1}, b{-1, -1}, q;
			int in = first ? (HookInPlace(o, *first, i, i) ? 1 : 0) : 0;
			if (HookPick(o, i, q)) a = Pt{q.x + wox, q.y + woy};
			if (first && HookDrop(o, *first, i, i, q)) b = Pt{q.x + wox, q.y + woy};
			std::snprintf(line, sizeof line, " click %d,%d inplace %d drop %d,%d", a.x, a.y, in, b.x, b.y);
			t += line;
		}
		t += "\n";
	}
	for (int j = 0; o.m_tangram && j < 8; j++) {
		const Shape *sh = o.m_tangram->GetShape(j);
		if (!sh) continue;
		std::snprintf(line, sizeof line, " shape %d origin %d,%d cell %d\n", j, sh->ox, sh->oy, sh->cell);
		t += line;
		for (int i = 0; i < 7; i++) {
			const Strip &st = sh->strips[i];
			std::snprintf(line, sizeof line, "  strip %d id %d flip %d hidden %d pos %d,%d step %d\n", i, st.id, st.fl & 1, (st.fl >> 1) & 1, st.x, st.y, st.step);
			t += line;
		}
	}
	std::snprintf(line, sizeof line, "interlock: %d shapes\n", ns);
	t += line;
	return t;
}

} // namespace il
} // namespace pb
