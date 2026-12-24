// slices_window.cpp -- milestone M20 (PORT20): THE SLICES PLAY WINDOW (pb/lambchops.h): CLambChopsObject (src_tu/tu080a_lambchops.cpp,
// TU 80 object 2), the Qz platform layer it drives (tu081_qzdevice.cpp, tu082_qzplatform.cpp, tu084_slicerender.cpp's RenderFrame) and
// the hook's view of the board for the scripts' Slices commands (src_test/testhook.cpp th_slpoint / th_slpart / th_dumpslices, BLD14).
// Every function names the exe's address; "PORT:" marks a deviation. READ IN THE EXE'S INSTRUCTIONS where the source row is partial or
// a float step matters: HandleMsg 0x4c0970 (build/PORT20/d_handlemsg.txt), Qz_FillMouseEvent 0x4c1490, Qz_MessageToEvent 0x4c1530.
#include "pb/lambchops.h"
#include "pb/multi.h"

#include <cstdio>
#include <cstring>
#include <sstream>

namespace pb {

using namespace pbwin;

namespace slices {

// ================================================================ the two message helpers (TU 81)
WinOps PbwinOps()
{
	WinOps w;
	w.clientToScreen = [](HWND h, POINT &p) { ClientToScreen(h, &p); };
	w.screenToClient = [](HWND h, POINT &p) { ScreenToClient(h, &p); };
	w.clientRect = [](HWND h, RECT &r) { GetClientRect(h, &r); };
	w.cursorPos = [](POINT &p) { GetCursorPos(&p); };
	return w;
}

POINT MessagePoint(const WinOps &w, HWND h, UINT msg, LPARAM lp)   // HandleMsg 0x4c0970 at 0x4c09d6 .. 0x4c0a48
{
	POINT p{0, 0};
	switch (msg) {
	case 0x201: case 0x202: case 0x204: case 0x205: case 0x207: case 0x208: case 0x203: case 0x206: case 0x200: {
		uint32_t v = (uint32_t)lp;   // (the MSG's 32-bit lParam)
		p.x = (int)(v & 0xffff);     // `and edx, 0xffff`: not sign-extended
		p.y = (int)(v >> 16);        // `shr edi, 0x10`: not sign-extended
		w.clientToScreen(h, p);      // [0x5d8c54]
		break;
	}
	default:
		w.cursorPos(p);              // [0x5d8d7c]
		break;
	}
	return p;
}

void FillMouseEvent(const WinOps &w, HWND puzzle, QzEvent *ev, const MSG &m)   // Qz_FillMouseEvent 0x4c1490
{
	if (!ev) return;
	POINT p = m.pt;
	w.screenToClient(puzzle, p);     // [0x5d8c94]
	RECT rc{0, 0, 0, 0};
	w.clientRect(puzzle, rc);        // [0x5d8d94]
	int wd = rc.right - rc.left;
	if (wd < 0) wd = -wd;
	int ht = rc.top - rc.bottom;
	if (ht < 0) ht = -ht;
	Board::WindowFractions(p.x, p.y, wd, ht, ev->x, ev->y);   // x = F(px / w); y = F(1.0 - py / h), the quotient kept
	ev->time = (double)(uint32_t)m.time * 0.001;             // fild qword (time, 0) * 0.001 (0x5860e8), stored as a double
}

unsigned MessageToEvent(const WinOps &w, HWND puzzle, QzEvent *ev, const MSG &m)   // Qz_MessageToEvent 0x4c1530
{
	unsigned r = 0;
	bool wp = false;
	switch (m.message) {
	case 0x2: case 0x10: case 0x12: r = 0x12; wp = true; break;   // WM_DESTROY, WM_CLOSE, WM_QUIT
	case 0x102: r = 0x102; wp = true; break;                       // WM_CHAR
	case 0x200: r = 0x200; wp = true; break;                       // WM_MOUSEMOVE
	case 0x201: case 0x202: case 0x203: case 0x204: case 0x205: case 0x206: case 0x207: case 0x208: r = m.message; break;
	default: return 0;
	}
	if (!ev) return r;
	FillMouseEvent(w, puzzle, ev, m);
	if (wp) ev->wparam = (uint32_t)m.wParam;
	return r;
}

// ================================================================ the hook's view of the board (src_test/testhook.cpp, BLD14)
namespace {
int F2i(float f) { return (int)(f < 0 ? (double)f - 0.5f : (double)f + 0.5f); }   // th_f2i (x87 at 53 bits: the sum not stored)
bool IEq(const std::string &a, const std::string &b)
{
	if (a.size() != b.size()) return false;
	for (size_t i = 0; i < a.size(); i++)
		if (std::tolower((unsigned char)a[i]) != std::tolower((unsigned char)b[i])) return false;
	return true;
}
} // namespace

// th_slpoint: the box centre of the part's current view (float sums), X = (cx - cz) * 0.70710678f, Y = (-cx + 4 cy - cz) * 0.23570226f,
// the client point (CW * 0.5 + X * 480 / 14, CH * 0.5 - Y * 480 / 14) rounded by th_f2i. FLOAT RULE: the hook is built by VC6 /O2 with the
// x87 at 53 bits (the main thread's control word): each float expression is evaluated in double and stored to a float where the code
// stores it (pb_m16_test's 692 click points equal the exe's dumps with this rule, docs/PORT_M19.md)
bool HookClickPoint(const Part *p, int cw, int ch, int &cx, int &cy)
{
	if (!p || !p->sprite) return false;
	const SpriteB *s = p->sprite;
	if (s->flip < 0 || s->flip > 1 || s->rot < 0 || s->rot > 3) return false;
	const Box &bx = s->bounds[s->flip * 4 + s->rot];
	float x = F((double)s->pos.x + F(((double)bx.lo.x + bx.hi.x) * 0.5f)), y = F((double)s->pos.y + F(((double)bx.lo.y + bx.hi.y) * 0.5f)),
	      z = F((double)s->pos.z + F(((double)bx.lo.z + bx.hi.z) * 0.5f));
	float X = F(((double)x - z) * 0.70710678f), Y = F(((double)-x + 4.0 * y - z) * 0.23570226f);
	cx = F2i(F(cw * 0.5f + (double)X * (480.0f / 14.0f)));
	cy = F2i(F(ch * 0.5f - (double)Y * (480.0f / 14.0f)));
	return true;
}

Part *HookFindPart(const Board &b, const std::string &name)   // th_slpart
{
	std::string want = name.substr(0, 16);
	if (!want.empty() && want.size() < 4 && want.back() != 'j') want += "obj";
	int i = 0;
	for (Part *p : b.parts) {
		if (i++ >= 64) break;
		if (IEq(p->name, want)) return p;
	}
	return nullptr;
}

Group *HookGroupOf(const Board &b, const Part *p, int *index)   // th_slgroupof
{
	int i = 0;
	for (Group *g : b.groups) {
		if (i >= 64) break;
		for (const Part *q : g->parts)
			if (q == p) {
				if (index) *index = i;
				return g;
			}
		i++;
	}
	return nullptr;
}

std::string HookDumpText(const Board &b, int ox, int oy, int cw, int ch)   // th_dumpslices
{
	std::ostringstream o;
	o << "slices: parts " << b.parts.size() << " groups " << b.groups.size() << " selected " << (b.selected ? b.GroupIndex(b.selected) : -1)
	  << " window origin " << ox << "," << oy << "\n";
	int i = 0;
	for (const Group *g : b.groups) {
		o << " group " << i++ << " ori " << (int)g->ori.flip << "," << g->ori.rot << " pos " << F2i(F((double)g->pos.x * 1000)) << ","
		  << F2i(F((double)g->pos.y * 1000)) << "," << F2i(F((double)g->pos.z * 1000)) << " parts";
		for (const Part *p : g->parts) o << " " << p->name;
		o << " nbrs";
		for (const Group *n : g->nbrs) o << " " << b.GroupIndex(n);
		o << "\n";
	}
	for (const Part *p : b.parts) {
		int gi = -1;
		HookGroupOf(b, p, &gi);
		int cx = -1, cy = -1;
		if (HookClickPoint(p, cw, ch, cx, cy)) {
			cx += ox;
			cy += oy;
		}
		const SpriteB *s = p->sprite;
		o << " part " << p->name << " group " << gi << " view " << (s ? s->flip : -1) << "," << (s ? s->rot : -1) << " pos "
		  << (s ? F2i(F((double)s->pos.x * 1000)) : 0) << "," << (s ? F2i(F((double)s->pos.y * 1000)) : 0) << ","
		  << (s ? F2i(F((double)s->pos.z * 1000)) : 0) << " rel " << (int)p->rel.flip << "," << p->rel.rot << " click " << cx << "," << cy
		  << "\n";
	}
	o << "slices: " << b.groups.size() << " groups\n";
	return o.str();
}

std::string HookStateText(const Board &b)   // th_slstate (PORT21)
{
	std::ostringstream o;
	o << "slices: parts " << b.parts.size() << " groups " << b.groups.size() << " selected " << (b.selected ? b.GroupIndex(b.selected) : -1)
	  << " animate " << (b.animate ? 1 : 0) << "\n";
	int i = 0;
	for (const Group *g : b.groups) {
		o << " group " << i++ << " ori " << (int)g->ori.flip << "," << g->ori.rot << " pos " << F2i(F((double)g->pos.x * 1000)) << ","
		  << F2i(F((double)g->pos.y * 1000)) << "," << F2i(F((double)g->pos.z * 1000)) << " parts";
		for (const Part *p : g->parts) o << " " << p->name;
		o << " nbrs";
		for (const Group *n : g->nbrs) o << " " << b.GroupIndex(n);
		o << "\n";
	}
	for (const Part *p : b.parts) {
		int gi = -1;
		HookGroupOf(b, p, &gi);
		const SpriteB *s = p->sprite;
		o << " part " << p->name << " group " << gi << " view " << (s ? s->flip : -1) << "," << (s ? s->rot : -1) << " pos "
		  << (s ? F2i(F((double)s->pos.x * 1000)) : 0) << "," << (s ? F2i(F((double)s->pos.y * 1000)) : 0) << ","
		  << (s ? F2i(F((double)s->pos.z * 1000)) : 0) << " rel " << (int)p->rel.flip << "," << p->rel.rot << "\n";
	}
	o << "slices: " << b.groups.size() << " groups\n";
	return o.str();
}

HookDrag HookPlanDrag(const Board &b, const std::string &a, const std::string &t, int cw, int ch)   // th_runscript's sldrag (BLD14 v2)
{
	HookDrag d;
	Part *p1 = HookFindPart(b, a), *p2 = HookFindPart(b, t);
	if (!p1 || !HookClickPoint(p1, cw, ch, d.ax, d.ay) || !p2 || !HookClickPoint(p2, cw, ch, d.bx, d.by)) return d;
	d.ok = true;
	HookGroupOf(b, p1, &d.g1);
	HookGroupOf(b, p2, &d.g2);
	if (d.g1 == d.g2) {
		d.skipped = true;
		return d;
	}
	d.drop = p2->name;
	if (Group *tg = HookGroupOf(b, p2)) {
		long best = -1;
		int k = 0;
		for (const Part *q : tg->parts) {
			if (k++ >= 64) break;
			int qx, qy;
			if (!HookClickPoint(q, cw, ch, qx, qy)) continue;
			long dd = (long)(qx - d.ax) * (qx - d.ax) + (long)(qy - d.ay) * (qy - d.ay);
			if (dd > best) {
				best = dd;
				d.bx = qx;
				d.by = qy;
				d.drop = q->name;
			}
		}
	}
	return d;
}

int HookHomeStep(const Board &b, const std::string &name, int flip, int rot, int cw, int ch, int &cx, int &cy)   // th_slhome
{
	Part *p = HookFindPart(b, name);
	Group *g = p ? HookGroupOf(b, p) : nullptr;
	if (!g || !HookClickPoint(p, cw, ch, cx, cy)) return 0;
	int f = g->ori.flip ? 1 : 0, r = ((g->ori.rot % 4) + 4) % 4;
	if (f == flip && r == rot) return 0;
	return b.selected == g && f == flip ? 2 : 1;
}

PlatformState &Platform()   // g_005bdb78 (QzPlatform 0x4c18c0: m_animate 1, the handles from 100)
{
	static PlatformState p;
	return p;
}

} // namespace slices

// ================================================================ CLambChopsObject (TU 80)
namespace {
using namespace slices;
// the eleven sound globals in SliceBoard_Init 0x4c4050's load order, and their files (the board's PlaySound names the global)
const uint32_t kSoundGlobals[11] = {kSndSel, kSndSelTick, kSndFlip, kSndMove, kSndBlocked, kSndRight, kSndWrong, kSndRotat, 0x5bdbec, kSndTick, 0x5be0ec};
const char *const kSoundFiles[11] = {"SL_Sel.wav", "SL_Tick.wav", "SL_Flip.wav", "SL_Move.wav", "SL_Tick.wav", "SL_Right.wav", "SL_Wrong.wav",
                                     "SL_Rotat.wav", "SL_Move.wav", "SL_Tick.wav", "SL_Right.wav"};
double s_frameAvg = 0, s_handleAvg = 0, s_lastTime = 0;   // 0x5bdba8 / 0x5bdbb0 / 0x5bdbb8 (HandleMsg's smoothed times; read nowhere)

CButton *FindButton(unsigned key)   // the registry lookup + dynamic_cast<CButton *> (Pause / Resume / OnToggle)
{
	CScreenObject *o = FW().Obj(key);
	return o && o->Type() == 1 ? static_cast<CButton *>(o) : nullptr;
}

bool ReadText(const std::string &name, Directory *dir, std::string &out)   // a CMultiFile read of the whole file
{
	MultiFile f;
	if (!dir || !f.Open(name, dir, true)) return false;
	uint32_t n = f.Size();
	out.assign(n, '\0');
	bool ok = n == 0 || f.Read(&out[0], n);
	f.Close();
	return ok;
}
} // namespace

LambChopsObject *LiveLambChops() { return dynamic_cast<LambChopsObject *>(PG().puzzle.get()); }

LambChopsObject::LambChopsObject(CRubikNotify *host, Directory *dirPuzzle, Directory *dirType)   // 0x4bf4e0
	: CBasePuzzle(host, dirPuzzle, dirType)
{
}

LambChopsObject::~LambChopsObject()   // 0x4bf6b0
{
	Teardown();
}

void LambChopsObject::Teardown()   // the destructor's own work (pb/puzzle.h CBasePuzzle::EndNow)
{
	if (m_tornDown) return;
	if (!m_started) return;
	m_host->SetPuzzleSetting(0x2777, Platform().animate ? 1 : 0);
	m_inputOn = false;
	m_started = false;
	m_host->RemoveObject(0x2777);
	m_host->RemoveObject(0x2776);
	m_host->RemoveObject(0x2775);
	m_host->RemoveObject(0x2774);
	m_hintCursor = nullptr;   // DestroyCursorHandle (PORT: the port's cursors are shared stand-ins, never destroyed)
	ShutdownBoard();          // SliceBoard_Shutdown 0x4c5380
	m_qzBack.Destroy();       // g_005bda38.Reset(); g_005bdba0.Close() (the device's surface deleted)
}

HWND LambChopsObject::Start(HINSTANCE inst, HWND parent)   // 0x4bf7c0
{
	if (m_started) return m_hwndPuzzle;
	CBasePuzzle::Start(inst, parent);
	if (!CreateBackBuffer(0, 0, 0)) return nullptr;
	if (!CreatePuzzleWindow(0, 0)) return nullptr;
	m_host->Init("LambChops");
	PlatformState &pl = Platform();
	pl.base = pl.next = 10000 + 200;   // SetHandleBase(10000) 0x4c1910
	bool progress = OpenProgress();    // BeginProgress 0x4c1a90 -> CBasePuzzle::OpenProgress (the "Loading..." box)
	// QzDevice::Open 0x4c1250: the client size (QueryWindow 0x4c16d0), the screen's depth clamped to 16 .. 24 (the port's screen: 16)
	RECT rc{0, 0, 0, 0};
	GetClientRect(m_hwndPuzzle, &rc);
	m_qzBack.Create(rc.right, rc.bottom, 16);
	InitBoard();                       // SliceBoard_Init 0x4c4050
	m_hintCursor = LoadCursorA(nullptr, MAKEINTRESOURCEA(0x2781));   // LoadCursorResource 0x4c1a10 (PORT: a stand-in cursor of that id)
	{
		if (!m_host->GetPuzzleSetting(0x2710)) {
			m_host->SetPuzzleSetting(0x2710, 1);
			m_host->SetPuzzleSetting(0x2777, 1);
		}
		m_host->AddToggleButton(0x2777, {"anim_u.png", "anim_d.png", "anim_uh.png", "anim_dh.png"}, RECT{0x2e7, 0x163, 0, 0}, m_dirType);
		if (CButton *bt = FindButton(0x2777)) {
			bool on = m_host->GetPuzzleSetting(0x2777) != 0;
			bt->SetHover(on);
			pl.animate = on;
		}
	}
	m_host->AddPushButton(0x2774, {"flipp_u.png", "flipp_d.png", "flipp_uh.png", "flipp_dh.png"}, RECT{0x2ed, 0x198, 0, 0}, m_dirType);
	m_host->AddPushButton(0x2775, {"revrt_u.png", "revrt_d.png", "revrt_uh.png", "revrt_dh.png"}, RECT{0x2ed, 0x1cf, 0, 0}, m_dirType);
	m_host->AddPushButton(0x2776, {"revlf_u.png", "revlf_d.png", "revlf_uh.png", "revlf_dh.png"}, RECT{0x2ed, 0x206, 0, 0}, m_dirType);
	if (progress) CloseProgress();     // EndProgress 0x4c1bb0
	m_dragging = false;
	m_lessonBits = 1;
	InvalidateRect(Wnd(), nullptr, 0);
	UpdateWindow(Wnd());
	m_started = true;
	m_inputOn = true;
	if (m_board) m_board->animate = pl.animate;
	if (m_lessonMode) {
		ShowTip("", POINT{0xd, 0x14}, 0x270, 1);
		ShowTipById(0x2a94, POINT{0xd, 0x14}, 0x270, 1);
	}
	return m_hwndPuzzle;
}

// SliceBoard_Init 0x4c4050: the renderer opened at the window's client size with the directory pair (the facade's Open, SetBackground
// "background"), object.wrl read and Build (the parts, the groups, the neighbours, adjacency.txt, state.txt / init_state.txt, the
// markers), the four cursors and the arrow set, the eleven sounds, a redraw
bool LambChopsObject::InitBoard()
{
	m_board.reset(new Board);
	Board &b = *m_board;
	RECT rc{0, 0, 0, 0};
	GetClientRect(m_hwndPuzzle, &rc);
	b.back = &m_qzBack;
	b.clock = []() { return (double)timeGetTime() * 0.001; };   // QzDevice::GetTimeSeconds 0x4c13c0
	b.present = [this]() {   // the end of Redraw 0x4c4320: InvalidateRgn of the drawn region, UpdateWindow (InvalidateRegion 0x4c4340)
		if (!m_board) return;
		if (const std::vector<Rect> *r = m_board->lastDirty) {
			for (const Rect &q : *r) {
				RECT x{q.left, q.top, q.right, q.bottom};
				InvalidateRect(m_hwndPuzzle, &x, 0);
			}
		} else {
			InvalidateRect(m_hwndPuzzle, nullptr, 0);   // a null region: the whole window
		}
		UpdateWindow(m_hwndPuzzle);
	};
	b.soundOut = [this](uint32_t key) {   // QzPlatform::PlaySoundKey 0x4c1a00: the handle the global holds; 0 = not loaded: nothing
		for (int i = 0; i < 11; i++)
			if (kSoundGlobals[i] == key) {
				if (m_sound[i]) Music_PlaySound(m_sound[i]);
				return;
			}
	};
	b.cursorOut = [this](int id) { SetPlatformCursor(id); };
	b.captureOut = [this](bool on) {
		if (on) SetCapture(m_hwndPuzzle);
		else ReleaseCapture();
	};
	b.OpenView(rc.right - rc.left, rc.bottom - rc.top, m_dirPuzzle, m_dirType);
	std::string wrl, st, ist, adj;
	// object.wrl through OpenFileAsStdio 0x4c1c60 = MGOpenPipe16 0x4c1ca0 (the puzzle's folder, then the type's)
	bool ok = ReadText("object.wrl", m_dirPuzzle, wrl) || ReadText("object.wrl", m_dirType, wrl);
	bool hasSt = ReadText("state.txt", m_dirPuzzle, st);                // LoadState 0x4c32d0 (g_005af588) in m_fileDir
	bool hasIst = ReadText("init_state.txt", m_dirPuzzle, ist);         // (g_005af600)
	bool hasAdj = ReadText("adjacency.txt", m_dirPuzzle, adj);          // Build's test of adjacency.txt
	if (!ok || !b.Load(wrl, hasSt ? &st : nullptr, hasIst ? &ist : nullptr, hasAdj)) {
		PG().log.push_back("slices: the puzzle's object did not load: " + b.scene.error);   // PORT: the exe's reader threw (an unknown class)
	}
	b.selected = nullptr;
	b.downOnBoard = false;
	b.dragging = false;
	b.curX = 0;
	b.curY = 0;
	b.held = false;
	b.SetCursor(kCurArrow);   // SetCursorHandle(g_005be10c) (the four cursors: LoadCursorResource 0x2780 / 0x2782 / 0x2783 / 0x277f)
	PlatformState &pl = Platform();
	for (int i = 0; i < 11; i++) {   // QzPlatform::LoadSound 0x4c1930: Music_LoadSound(next, name) in the type's folder
		m_sound[i] = 0;
		if (Music_LoadSound(pl.next, kSoundFiles[i], m_dirType)) {
			pl.next++;
			pl.count++;
			m_sound[i] = pl.next - 1;
		}
	}
	b.redraw = true;
	b.Redraw();
	return ok;
}

void LambChopsObject::ShutdownBoard()   // SliceBoard_Shutdown 0x4c5380
{
	PlatformState &pl = Platform();
	for (int i = 0; i < 11; i++) {   // QzPlatform::UnloadSound 0x4c19d0
		if (!m_sound[i]) continue;
		Music_FreeSound(m_sound[i]);
		if (--pl.count == 0) pl.next = pl.base;
		m_sound[i] = 0;
	}
	if (m_board) m_board->rend.Clear();   // the facade's Clear 0x4c99e0, the parts and groups freed (FreeObjects 0x4c54b0)
	m_board.reset();
}

void LambChopsObject::SetPlatformCursor(int id)   // QzPlatform::SetCursorHandle 0x4c1a70 (a null handle is ignored)
{
	if (!id) return;
	Platform().cursor = id;
	SetCursor(LoadCursorA(nullptr, MAKEINTRESOURCEA((unsigned)id)));   // PORT: a stand-in cursor of the resource's id
}

void LambChopsObject::ShowTipById(unsigned id, POINT p, int width, int delay)   // 0x46fe90
{
	ShowTip(LangString(id), p, width, delay);
}

bool LambChopsObject::Tick(double dt)   // v09 0x4c0220: every idle frame
{
	if (!m_inputOn || !m_board) return false;
	m_board->OnMouseMove(dt);
	if (m_solveRequested) {
		bool anim = Platform().animate;
		int done;
		do {
			done = m_board->HintStep();
		} while (done == 0);
		RefreshBoard(0);
		m_solveRequested = false;
		m_host->SetMode(0);
		m_board->PlayWinSequence();
		m_host->NotifyFinish();
		m_won = true;
		Platform().animate = anim;
		if (LambChopsObject *l = LiveLambChops())   // PORT: the box's Continue may have ended the puzzle (the exe wrote into freed memory)
			if (l == this && m_board) m_board->animate = anim;
	}
	return false;
}

void LambChopsObject::RefreshBoard(double t)   // 0x4c02b0
{
	if (m_board) m_board->OnMouseMove(t);
}

bool LambChopsObject::Restart()   // v27 0x4c02d0
{
	if (m_inputOn && m_board) {
		m_won = false;
		m_board->Restart();
		if (m_lessonMode) {
			if (m_lessonBits == 1) ShowTip("", POINT{0xd, 0x14}, 0x270, 0);
			ShowTipById(0x2a94, POINT{0xd, 0x14}, 0x270, 0);
			InvalidateRect(m_hwndPuzzle, nullptr, 0);
			UpdateWindow(m_hwndPuzzle);
		}
		m_lessonBits = 1;
		InvalidateRect(m_hwndPuzzle, nullptr, 0);   // InvalidateRgn(m_hwndPuzzle, 0, 0): the whole window
	}
	return false;
}

// v26 0x4c03e0 -> SliceBoard_SaveStateTo 0x4c3930 -> SliceBoard_SaveState 0x4c3730 ("state.txt" in DIR; an old one deleted first): per
// group "%f %f %d %d\n" (its x, its z, the flip, the turns), then "%s " per part, then " \n". Returns the exe's `r != 0` of a result
// that is 0 on success: true when the file could NOT be made (kept as the exe)
bool LambChopsObject::SaveState(Directory *dir)
{
	if (!m_started || !m_board) return false;
	int r = 0;
	{
		MultiFile old;
		if (old.Open("state.txt", dir, false)) old.Delete();
	}
	MultiFile f;
	if (f.Create("state.txt", dir)) {
		for (const Group *g : m_board->groups) {
			char line[128];
			std::snprintf(line, sizeof line, "%f %f %d %d\n", (double)g->pos.x, (double)g->pos.z, (int)g->ori.flip, g->ori.rot);
			f.WriteString(line);
			for (const Part *p : g->parts) f.WriteString(p->name + " ");
			f.WriteString(" \n");
		}
		f.Close();
	} else {
		r = 1;
	}
	return r != 0;
}

bool LambChopsObject::HintStep()   // v23 0x4c0420
{
	if (!m_started || !m_board) return false;
	int r = m_board->HintStep();
	RefreshBoard(0);
	if (r) {
		m_host->SetMode(0);
		m_board->PlayWinSequence();
		m_host->NotifyFinish();
		m_won = true;
	}
	return true;
}

bool LambChopsObject::HasSelection()   // v24 0x4c0480 (SliceBoard_HasSelection 0x4c6b30)
{
	if (!m_started || !m_board) return false;
	return m_board->selected != nullptr;
}

void LambChopsObject::AutoSolve()   // v22 0x4c04b0 (the Free Puzzle: solved at the next idle frame)
{
	if (m_started) m_solveRequested = true;
}

void LambChopsObject::OnToggle(int id, bool on)   // v21 0x4c04d0
{
	if (!m_inputOn) return;
	if (id == 0x2777) {
		Platform().animate = on;
		if (m_board) m_board->animate = on;
		CButton *bt = FindButton(0x2777);
		if (bt && (bt->f2da ^ on)) bt->SetHover(on);
	}
	RefreshBoard(0);
}

void LambChopsObject::OnButton(int id)   // v20 0x4c0570
{
	if (!m_inputOn || !m_board) return;
	switch (id) {
	case 0x2774: m_board->FlipSelected(); break;
	case 0x2775: m_board->RotateSelectedPlus(); break;
	case 0x2776: m_board->RotateSelectedMinus(); break;
	}
	RefreshBoard(0);
}

void LambChopsObject::OnPause()   // v12 0x4c05c0
{
	if (!m_started || !m_inputOn) return;
	m_inputOn = false;
	for (unsigned id : {0x2776u, 0x2775u, 0x2774u, 0x2777u})
		if (CButton *b = FindButton(id)) b->Disable();   // SetDisabled(true)
	InvalidateRect(m_hwndPuzzle, nullptr, 0);
}

void LambChopsObject::OnResume()   // v13 0x4c07d0
{
	if (!m_started || m_inputOn) return;
	m_inputOn = true;
	for (unsigned id : {0x2776u, 0x2775u, 0x2774u, 0x2777u})
		if (CButton *b = FindButton(id)) b->Enable();   // SetDisabled(false)
	InvalidateRect(m_hwndPuzzle, nullptr, 0);
}

void LambChopsObject::ShowHint(bool on)   // v25 0x4c0f10
{
	if (!m_started || !m_inputOn) return;
	if (on) {
		ShowPrompt(LangString(0x2a9e), POINT{0xd, 0x14}, 0x270);
		InvalidateRect(Wnd(), nullptr, 0);
		UpdateWindow(Wnd());
		m_hintMode = 1;
		SetCursor(m_hintCursor);
	} else {
		ShowPrompt("", POINT{0xd, 0x14}, 0x270);
		m_host->AfterHintUsed(false);
		m_hintMode = 0;
		SetCursor(LoadCursorA(nullptr, MAKEINTRESOURCEA((unsigned)Platform().cursor)));
	}
}

// QzBox::Tick 0x4c18b0 -> QzEngine::RenderFrame 0x4c7c00: the clock read twice (the smoothed frame interval and render time, read nowhere
// else), the scene holder's Update (0x40a130: an empty function), QzDevice::Present 0x4c13f0 (the device's surface BitBlt into a DC of the
// window got by GetDC, at the client size; the surface has the client size: no StretchBlt)
void LambChopsObject::RenderFrame()
{
	double d = (double)timeGetTime() * 0.001;
	if (0.0 == m_engineT0) m_engineT0 = d;
	if (1.0 > d - m_engineT0) m_engineFrame = 0.95 * m_engineFrame + (d - m_engineT0) * 0.05;
	if (m_qzBack.HasPixels()) {
		HDC dst = GetDC(m_hwndPuzzle);
		HDC src = CreateSurfaceDC(m_qzBack);
		BitBlt(dst, 0, 0, m_qzBack.Width(), m_qzBack.Height(), src, 0, 0, kRopSrcCopy);
		DeleteDC(src);
		ReleaseDC(m_hwndPuzzle, dst);
	}
	double e = (double)timeGetTime() * 0.001;
	if (1.0 > e - d) m_engineRender = (e - d) * 0.05 + m_engineRender * 0.95;
}

void LambChopsObject::PaintWindow(HWND h)   // HandleMsg's WM_PAINT: the board (input on) or the backdrop (paused), then the overlays
{
	PAINTSTRUCT ps;
	BeginPaint(h, &ps);
	if (m_inputOn) RenderFrame();
	else PaintBackdropDC(ps.hdc);
	PaintOverlays(ps.hdc);
	EndPaint(h, &ps);
}

LRESULT LambChopsObject::HandleMsg(HWND h, UINT msg, WPARAM wp, LPARAM lp)   // 0x4c0970
{
	bool handled = false;
	if (m_started) {
		static const WinOps ops = PbwinOps();
		MSG m;
		m.hwnd = h;
		m.message = msg;
		m.wParam = wp;
		m.lParam = lp;
		m.time = timeGetTime();
		m.pt = MessagePoint(ops, h, msg, lp);
		double t0 = (double)timeGetTime() * 0.001;   // g_005bdba0.GetTimeSeconds()
		if (0.0 == s_lastTime) s_lastTime = t0;
		if (1.0 > t0 - s_lastTime) s_frameAvg = s_frameAvg * 0.95 + (t0 - s_lastTime) * 0.05;
		if (m_inputOn) {
			QzEvent ev;
			unsigned r = MessageToEvent(ops, m_hwndPuzzle, &ev, m);
			int k = 0;
			if (r && m_board) {
				k = m_board->OnMouse((int)r, (int)ev.wparam, ev.x, ev.y);
				m_dragging = k == 2;
				if (m_lessonMode && !m_won && k > 1) {   // the tutorial: the next tip once a new kind of action was made
					unsigned fl = m_lessonBits;
					int a = 1;
					while (a < 31 && (fl & (1u << a))) a++;
					m_lessonBits = fl | (1u << (k - 1));
					int b = 1;
					while (b < 31 && (m_lessonBits & (1u << b))) b++;
					if (b > a) {
						m_board->OnMouseMove(0);
						ShowTipById((unsigned)b + 0x2a93, POINT{0xd, 0x14}, 0x270, 1);
					}
				}
			}
			if (k == 1) {   // solved: the win, then the host (the success box runs modally inside NotifyFinish)
				if (m_lessonMode) ShowTip("", POINT{0xd, 0x14}, 0x270, 0);
				m_board->PlayWinSequence();
				m_won = true;
				m_host->SetMode(0);
				m_host->NotifyFinish();
				// PORT16 (pb/ui.h KeepShutdownLeftovers): a quit inside the box ran App::Shutdown; this object was kept, not deleted, so the
				// lines below run on live memory as the exe's ran on its freed heap block
			}
			switch (msg) {
			case WM_SETCURSOR:
				handled = true;
				if (m_hintMode) SetCursor(m_hintCursor);
				else SetCursor(LoadCursorA(nullptr, MAKEINTRESOURCEA((unsigned)Platform().cursor)));
				break;
			case WM_KEYDOWN:
				switch ((char)wp) {
				case VK_PRIOR: if (m_inputOn && m_board) m_board->RotateSelectedPlus(); break;
				case VK_NEXT: if (m_inputOn && m_board) m_board->RotateSelectedMinus(); break;
				case VK_HOME: if (m_inputOn && m_board) m_board->FlipSelected(); break;
				}
				break;
			case WM_LBUTTONDOWN:
				if (m_hintMode && HasSelection()) {
					m_host->AfterHintUsed(true);
					HintStep();
					ShowPrompt("", POINT{0xd, 0x14}, 0x270);
					m_hintMode = 0;
					SetCursor(LoadCursorA(nullptr, MAKEINTRESOURCEA((unsigned)Platform().cursor)));
				}
				break;
			case WM_MOUSEWHEEL: {
				short d = (short)(uint16_t)((uint32_t)wp >> 16);
				if (m_board) {
					if (d >= 0x78) m_board->RotateSelectedPlus();
					else if (d <= -0x78) m_board->RotateSelectedMinus();
				}
				break;
			}
			case WM_PAINT:
				handled = true;
				PaintWindow(h);
				break;
			}
		} else if (msg == WM_PAINT) {
			PaintWindow(h);   // (not `handled`: the base's HandleMsg follows, as the exe)
		}
		double d = (double)timeGetTime() * 0.001 - t0;
		if (1.0 > d) s_handleAvg = s_handleAvg * 0.95 + d * 0.05;
		if (handled) return 0;
	}
	return CBasePuzzle::HandleMsg(h, msg, wp, lp);
}

} // namespace pb
