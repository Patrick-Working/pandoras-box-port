// focuspoint.cpp -- M11: CFocalPointObject, the Focus Point puzzle window (TU 70, src_tu/tu070_focalpoint.cpp; pb/focuspoint.h),
// with the board wrappers of TU 74 folded in (0x4a7280 BlitBoard .. 0x4a72e0 PaintBackdrop call the members directly).
#include "pb/focuspoint.h"
#include "pb/multi.h"

#include <cstdlib>
#include <cstring>

namespace pb {
namespace focus {

using namespace pbwin;

// the format's constant bytes (the exe's .rdata; Puzzle.zoo's container): the 0x40-byte signature block that LoadPuzzleFile
// asks for and SavePuzzleFile writes (0x5adc90: the text and three zero bytes), the 0x44-byte container header 0x589ed0
// (its two counts at 0x35 / 0x39 are written by the save) and the 0x18-byte trailer 0x589f14
const char kSignature[0x40] = "Zoommess Ver.04, Microsoft (C)  1997, written by Kirill Ageev";
const uint8_t kContainerHeader[0x44] = {
	0x4d, 0x41, 0x50, 0x01, 0xa5, 0xf0, 0xa8, 0x5e, 0x32, 0x8b, 0xd0, 0x11, 0x89, 0xaa, 0x00, 0xa0, 0xc9, 0x05, 0x41, 0x29,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x0b, 0x00, 0x00, 0x00, 0x50, 0x75, 0x7a,
	0x7a, 0x6c, 0x65, 0x20, 0x44, 0x65, 0x73, 0x63, 0x79, 0x44, 0x00, 0x00, 0x00, 0x3c, 0x08, 0x00, 0x00, 0x80, 0x08, 0x00,
	0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
};
const uint8_t kContainerTrailer[0x18] = {0xfd};

namespace {
std::string ExeString(uint32_t id)   // LoadString of the exe's own table (m_hInstance)
{
	std::string s;
	if (const StringTables *t = FW().strings) t->Get(StringModule::Exe, id, s);
	return s;
}

CButton *ToggleBtn(unsigned id)      // FpButton: the screen-object registry lookup + dynamic_cast<CButton *>
{
	CScreenObject *o = FW().Obj(id);
	return o && o->Type() == 1 ? static_cast<CButton *>(o) : nullptr;
}

// FlashSolved's five colour steps g_005adbc0 (value, add red, add green, add blue)
struct Flash { uint32_t v; uint8_t r, g, b; };
const Flash kFlash[5] = {{0x060606, 0, 0, 0}, {0x0c060c, 1, 0, 0}, {0x060406, 0, 1, 0}, {0x040606, 0, 0, 1}, {0x060606, 1, 0, 1}};
const int kHostButtons[4] = {0x12f, 0x130, 0x132, 0x133};   // g_005adbe8 (303 Pause, 304 Restart, 306 Free Puzzle, 307 Hint)
} // namespace

FocusPointObject *Live() { return G().live; }

FocusPointObject::FocusPointObject(CRubikNotify *host, Directory *dirPuzzle, Directory *dirType)   // 0x4a0d10
	: CBasePuzzle(host, dirPuzzle, dirType)
{
	G().live = this;
}

FocusPointObject::~FocusPointObject()   // 0x4a0dc0
{
	Teardown();
}

void FocusPointObject::Teardown()   // the destructor's own work (pb/puzzle.h CBasePuzzle::EndNow)
{
	if (m_tornDown) return;
	Globals &g = G();
	m_cursors[0] = nullptr;
	m_cursors[1] = nullptr;
	m_host->SetPuzzleSetting(0xc81, g.rec.animate + 1);
	m_host->SetPuzzleSetting(0xc82, g.rec.grid + 1);
	g.cursor = nullptr;
	g.selected = nullptr;
	g.lastA = nullptr;
	g.lastB = nullptr;
	m_host->RemoveObject(0xc81);
	m_host->RemoveObject(0xc82);
	g.backdrop.reset();
	g.border.reset();
	g.picture.reset();
	g.compose.reset();
	for (auto &s : g.spr) s.reset();
	g.swapA.reset();
	g.swapB.reset();
	for (int i = 0; i < g.rec.count && i < 0x90; i++) g.table[(size_t)i].reset();
	for (int i = 0; i < g.rec.count && i < 0x90; i++) g.startSet[(size_t)i] = false;
	g.rec.count = 0;
	m_picture.clear();
	m_hasPicture = false;
	UnloadSounds();
	// PORT: the two object pointers are cleared (the exe left g_005bb808 / g_005bb7e8 pointing at the freed object)
	if (g.live == this) g.live = nullptr;
	if (g.boardWnd == this) g.boardWnd = nullptr;
}

HWND FocusPointObject::Start(HINSTANCE inst, HWND parent)   // 0x4a1090
{
	Globals &g = G();
	bool progOpen = OpenProgress();   // the ProgressGuard: the "Loading..." box (unless the launcher's flag 4 is set)
	CBasePuzzle::Start(inst, parent);
	SetProgress(10);
	if (CreateBackBuffer(0, 0, 0) && CreatePuzzleWindow(0, 0) && m_host->Init("")) {
		SetProgress(0x14);
		if (LoadSounds()) {
			SetProgress(0x1e);
			m_cursors[0] = LoadCursorA(nullptr, MAKEINTRESOURCEA(0x6d));
			m_cursors[1] = LoadCursorA(nullptr, MAKEINTRESOURCEA(0x6f));
			m_hInst = m_hInstance;
			m_host->Init("Focal Point");   // g_005a9a94
			m_host->AddToggleButton(0xc81, {"anim_u.BMP", "anim_d.BMP", "anim_uh.BMP", "anim_dh.BMP"}, RECT{0x2e7, 0x199, 0, 0},
				m_dirType);
			m_host->AddToggleButton(0xc82, {"grid_u.BMP", "grid_d.BMP", "grid_uh.BMP", "grid_dh.BMP"}, RECT{0x2e7, 0x1d3, 0, 0},
				m_dirType);
			SetProgress(0x32);
			if (InitBoard()) {
				SetProgress(100);
				if (progOpen) CloseProgress();
				progOpen = false;
				g.lesson = m_lessonMode;
				g.tipIndex = -1;
				ResetView();
				int n = m_host->GetPuzzleSetting(0xc81);
				OnToggle(0xc81, ((g.lesson || n == 0) ? 1 : n - 1) != 0);
				n = m_host->GetPuzzleSetting(0xc82);
				OnToggle(0xc82, ((g.lesson || n == 0) ? 1 : n - 1) != 0);
				m_ready = true;
			} else {
				m_hwndPuzzle = nullptr;
			}
		}
	}
	if (progOpen) CloseProgress();
	return m_hwndPuzzle;
}

LRESULT FocusPointObject::HandleMsg(HWND h, UINT msg, WPARAM wp, LPARAM lp)   // 0x4a15c0
{
	Globals &g = G();
	g.inRect[0] = m_board.left;
	g.inRect[1] = m_board.top;
	g.inRect[2] = m_board.right;
	g.inRect[3] = m_board.bottom;
	LRESULT r = 0;
	bool hit = m_ready && !g.paused && !g.animating && HandleInput(h, msg, wp, lp, 0);
	if (!Live()) return 0;   // PORT: the input ended the puzzle (the success box's Continue); the exe returned through freed memory
	if (!hit) {
		if (msg != WM_PAINT) return r;
	} else {
		switch (msg) {
		case WM_SETCURSOR:
			if (g.rec.mode == 1) SetCursor(m_cursors[g.hintMode ? 1 : 0]);
			return r;
		case WM_KEYDOWN:
			switch (wp) {
			case 'A': case 'a':
				if (GetKeyState(VK_CONTROL) < 0) OnToggle(0xc81, g.rec.animate == 0);
				break;
			case 'G': case 'g':
				if (GetKeyState(VK_CONTROL) < 0) OnToggle(0xc82, g.rec.grid == 0);
				break;
			default:
				r = CBasePuzzle::HandleMsg(h, WM_KEYDOWN, wp, lp);
				break;
			}
			return r;
		case WM_PAINT:
			break;
		default:
			return CBasePuzzle::HandleMsg(h, msg, wp, lp);
		}
	}
	PAINTSTRUCT ps;
	BeginPaint(h, &ps);
	HDC src = CreateSurfaceDC(m_work);
	if (g.paused) {
		CBasePuzzle::PaintBackdrop(&m_work);
		RECT rc = ps.rcPaint;
		BitBlt(ps.hdc, rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top, src, rc.left, rc.top, kRopSrcCopy);
	} else if (m_work.HasPixels()) {
		RECT rc = ps.rcPaint;
		BitBlt(ps.hdc, rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top, src, rc.left, rc.top, kRopSrcCopy);
	}
	DeleteDC(src);
	PaintOverlays(ps.hdc);
	EndPaint(h, &ps);
	return r;
}

void FocusPointObject::OnToggle(int id, bool on)   // 0x4a1860
{
	Globals &g = G();
	CButton *b = ToggleBtn((unsigned)id);
	if (b && (b->f2da ^ on)) b->SetHover(on);
	if (id == 0xc82) {
		if (!g.animating) {
			g.rec.grid = on;
			if (!g.rec.mode) ClearBoardArea();
			PaintBackdrop();
			BlitBoard();
			DrawGridDots();
			DrawGridOverlay();
			if (g.selected && g.rec.mode == 1) DrawSelectionFrame(g.selected);
		}
	} else if (id == 0xc81) {
		g.rec.animate = on;
	}
	if (g.lesson && g.tipIndex == 2) ShowNextTip(0);
}

void FocusPointObject::EnableToggle(unsigned key, bool disabled)   // the CButton views' EnableA / EnableB / EnableO
{
	CButton *b = ToggleBtn(key);
	if (!b) return;   // PORT: the exe dereferenced a missing button (its Start failed before AddToggleButton)
	b->f2dd = disabled;
	if (b->m_bShown) {
		if (disabled && !b->bmp.HasPixels()) b->CreateDisabled();
		b->Invalidate();
	}
}

bool FocusPointObject::Tick(double dt)   // 0x4a1960
{
	Globals &g = G();
	if (0.01 < g.tickAcc) {   // g_00589fa0
		g.inRect[0] = m_board.left;
		g.inRect[1] = m_board.top;
		g.inRect[2] = m_board.right;
		g.inRect[3] = m_board.bottom;
		StepSwapAnimation();
		if (!Live()) return false;   // PORT: the solve's success box ended the puzzle
		g.tickAcc = 0.0;
	} else {
		g.tickAcc += dt;
	}
	if (!m_finished) EnableToggle(0xc82, g.animating != 0);
	return false;
}

void FocusPointObject::OnPause()   // 0x4a1bb0
{
	EnableToggle(0xc81, true);
	EnableToggle(0xc82, true);
	G().paused = 1;
}

void FocusPointObject::OnResume()   // 0x4a1e80
{
	Globals &g = G();
	g.paused = 0;
	ResetView();
	if (m_finished) return;
	EnableToggle(0xc81, g.animating != 0);
	EnableToggle(0xc82, g.animating != 0);
}

void FocusPointObject::AutoSolve()   // 0x4a2180 (Free Puzzle)
{
	for (int id : kHostButtons) EnableToggle((unsigned)id, true);
	EnableToggle(0xc81, true);
	EnableToggle(0xc82, true);
	AutoSolveStep();
}

void FocusPointObject::ShowHint(bool on)   // 0x4a23e0
{
	Globals &g = G();
	if (on) {
		std::string a = LangString(0xcf5), b = LangString(0xcf6);
		if (!a.empty() && !b.empty()) {
			ShowPrompt(b, POINT{13, 15}, 0x270);   // g_005bb7f0
			g.hintMode = true;
			if (g.selected) {
				Repaint(g.selected);
				g.selected = nullptr;
			}
		}
	} else {
		g.hintMode = false;
		ShowPrompt("", POINT{13, 15}, 0x270);
	}
}

bool FocusPointObject::SaveState(Directory *dir)   // 0x4a2500
{
	Globals &g = G();
	for (int i = 0; i < g.rec.count; i++) {
		Piece *p = g.P(i);
		if (std::abs(p->x - p->sx - g.rec.x) < 3 && std::abs(p->y - p->sy - g.rec.y) < 3) RememberHome(p);
	}
	return SavePuzzleFile("Puzzle.zoo", dir);   // g_005adc78
}

bool FocusPointObject::Restart()   // 0x4a2580
{
	Globals &g = G();
	g.tipIndex = -1;
	m_finished = false;
	if (!g.compose) g.compose.reset(new Surface(0x240, 0x1e0, 0x10));
	if (!g.border) {
		g.border.reset(new Surface);
		g.border->Load("border.bmp", m_dirType, 0, 0, 1);
	}
	LoadBackdrop();
	RestoreInitialLayout();
	ClearBoardArea();
	PaintBackdrop();
	BlitBoard();
	DrawGridDots();
	DrawGridOverlay();
	return true;
}

bool FocusPointObject::InitBoard()   // 0x4a26a0
{
	Globals &g = G();
	g.boardWnd = this;
	g.windowGone = 0;   // (the instance handle g_005bd738 and the window g_005bbb4c: the port reads them from the object)
	AllocBoardObjects(nullptr);
	g.inRect[0] = m_board.left;
	g.inRect[1] = m_board.top;
	g.inRect[2] = m_board.right;
	g.inRect[3] = m_board.bottom;
	LoadPuzzleFile("Puzzle.zoo");
	m_finished = false;
	g.paused = 0;
	g.g728 = 0;
	g.freeUsed = 0;
	return true;
}

void FocusPointObject::ShowNextTip(int id)   // 0x4a2730
{
	TraceScope ts("tip", {id});
	Globals &g = G();
	if (g.lesson && g.solved == 0) {
		std::string s;
		if (id == 0) id = g.tipIndex + 1;
		g.tipIndex = id;
		if (id >= 0 && id < 4) s = LangString(0xcf1 + (unsigned)id);
		ShowTip(s, POINT{0xd, 0xf}, 0x270, 400);
		InvalidateRect(Wnd(), nullptr, 0);
	}
}

bool FocusPointObject::LoadSounds()   // 0x4a2810 (the file names are the exe's strings 0xcec .. 0xcf0)
{
	bool c = m_host->IsAudioAvailable();
	if (c) {
		c = true;
		for (unsigned id = 0xcec; id <= 0xcf0 && c; id++) {
			std::string s = ExeString(id);
			c = !s.empty() && Music_LoadSound((int)id, s, m_dirType);
		}
	}
	return c;
}

void FocusPointObject::UnloadSounds()   // 0x4a2980
{
	for (int id = 0xcec; id <= 0xcf0; id++) Music_FreeSound(id);
}

bool FocusPointObject::LoadPuzzleFile(const std::string &name)   // 0x4a29c0
{
	Globals &g = G();
	MultiFile f;
	bool r = f.Open(name, m_dirPuzzle, true) || f.Open(name, nullptr, true);
	if (r) {
		uint32_t n = f.Size();
		std::vector<uint8_t> buf(n);
		r = n == 0 || f.Read(buf.data(), n);
		if (r) {
			m_fileHeader.assign(buf.begin(), buf.begin() + std::min<size_t>(0x44, buf.size()));
			// PORT: a file shorter than its container header is refused (the exe passed a negative length on)
			if (n >= 0x44 && ParsePuzzleData(m_hwndPuzzle, buf.data() + 0x44, n - 0x44) == 1) {
				int w = m_board.right - m_board.left;
				int h = m_board.bottom - m_board.top;
				EnterPlayMode(w, h);
			}
			g.selected = nullptr;
			g.lastA = nullptr;
			g.lastB = nullptr;
			g.windowGone = 0;
			g.corner = 0;
			g.animating = 0;
			g.solved = 0;
			g.autoSolving = 0;
			g.g728 = 0;
			g.paused = 0;
			g.freeUsed = 0;
		}
		f.Close();
	}
	return r;
}

std::vector<uint8_t> FocusPointObject::BuildSaveBytes()   // SavePuzzleFile 0x4a2b80's file image
{
	Globals &g = G();
	int32_t n = g.rec.count * 0x24 + 0x160;
	std::vector<uint8_t> p((size_t)n, 0);
	std::memcpy(p.data(), kSignature, 0x40);
	g.rec.Write(p.data() + 0x40);
	for (int i = 0; i < g.rec.count; i++) {
		Piece r = *g.P(i);   // CopyTo 0x4a6fd0
		r.x += 0x10 - g.rec.x;
		r.y += 0x10 - g.rec.y;
		r.Write(p.data() + 0x160 + (size_t)i * 0x24);
	}
	std::vector<uint8_t> f;
	f.insert(f.end(), kContainerHeader, kContainerHeader + 0x44);
	uint8_t nb[4] = {(uint8_t)n, (uint8_t)(n >> 8), (uint8_t)(n >> 16), (uint8_t)(n >> 24)};
	f.insert(f.end(), nb, nb + 4);
	f.insert(f.end(), p.begin(), p.end());
	f.insert(f.end(), m_picture.begin(), m_picture.end());
	uint32_t t = (uint32_t)f.size();   // f.v15(): the position after the picture
	f.insert(f.end(), kContainerTrailer, kContainerTrailer + 0x18);
	uint32_t m = t - 0x44;
	for (int k = 0; k < 4; k++) {
		f[0x35 + (size_t)k] = (uint8_t)(m >> (8 * k));
		f[0x39 + (size_t)k] = (uint8_t)(t >> (8 * k));
	}
	return f;
}

bool FocusPointObject::SavePuzzleFile(const std::string &name, Directory *dir)   // 0x4a2b80
{
	// PORT: the image is built in memory and written once (the exe wrote the header with the constant counts, the blocks, then
	// sought back to 0x35 and wrote the two counts: the same bytes)
	std::vector<uint8_t> img = BuildSaveBytes();
	MultiFile f;
	bool ok = f.Create(name, dir);
	if (ok) {
		ok = f.Write(img.data(), (uint32_t)img.size());
		f.Close();
	}
	return ok;
}

void FocusPointObject::OnSolved(int)   // 0x4a2e80
{
	TraceScope ts("solved", {});
	m_finished = true;
	EnableToggle(0xc81, true);
	EnableToggle(0xc82, true);
	m_host->NotifyFinish();
}

void FocusPointObject::BlitBoard()   // 0x4a3160
{
	TraceScope ts("blit", {});
	Globals &g = G();
	if (g.rec.count == 0) return;
	RECT rc{0, 0, 0, 0};
	if (g.rec.mode == 0) {
		m_work.BitBlt(g.rec.x, g.rec.y, g.rec.w, g.rec.h, g.picture.get(), 0, 0, kRopSrcCopy);   // (the editor's view)
		rc = m_board;
	} else if (g.rec.mode == 1) {
		for (int i = 0; i < g.rec.count; i++) {
			Piece *r = g.P(i);
			gdi98::StretchBlt(m_work, r->x, r->y, r->w, r->h, g.picture.get(), r->sx, r->sy, r->sw, r->sh);
		}
		rc = RECT{g.rec.x, g.rec.y, g.rec.x + g.rec.w, g.rec.y + g.rec.h};
	}
	InvalidateBoardRect(&rc);
}

void FocusPointObject::FlashSolved()   // 0x4a32b0
{
	Globals &g = G();
	if (g.rec.count == 0) return;
	g.picture->SetBitDepth(0x10);
	for (const Flash &e : kFlash) {
		for (int i = 0; i < g.rec.count; i++) {
			Piece *r = g.P(i);
			m_work.AddColor(r->x, r->y, r->sw, r->sh, g.picture.get(), r->sx, r->sy, e.v, e.r, e.g, e.b, nullptr);
		}
		RECT rc{g.rec.x, g.rec.y, g.rec.w + g.rec.x, g.rec.h + g.rec.y};
		InvalidateBoardRect(&rc);
		UpdateWindow(m_hwndPuzzle);
		pbwin::Sleep(0x14d);
	}
}

void FocusPointObject::DrawGridDots()   // 0x4a33a0 (the editor's dot grid: mode 1 never draws)
{
	TraceScope ts("dots", {});
	Globals &g = G();
	if (g.rec.mode == 1 || g.rec.grid == 0) return;
	int cols = g.inRect[2] / 16 + 1, rows = g.inRect[3] / 16 + 1;
	int y = g.drawY;
	for (int j = rows; j > 0; j--, y += 16) {
		int x = g.drawX;
		for (int i = cols; i > 0; i--, x += 16)
			if (x >= 0 && y >= 0 && x < m_work.Width() && y < m_work.Height()) m_work.SetPixel((uint32_t)x, y, 0xffffff);
	}
	InvalidateBoardRect(&m_board);
}

void FocusPointObject::DrawGridOverlay()   // 0x4a3490
{
	TraceScope ts("overlay", {});
	Globals &g = G();
	if (g.rec.count == 0) return;
	if (g.rec.grid != 0 && g.solved == 0) {
		int ci = g.rec.gridColour;
		uint32_t c = kGridColours[(ci >= 0 && ci < 7) ? ci : 0];   // PORT: bounded (as GridColour)
		for (int i = 0; i < g.rec.count; i++) {
			Piece *r = g.P(i);
			gdi98::Outline(m_work, r->x, r->y, r->w + r->x, r->h + r->y, c);
		}
	}
	RECT rc{0, 0, 0, 0};
	if (g.rec.mode == 0) rc = m_board;
	else if (g.rec.mode == 1) rc = RECT{g.rec.x, g.rec.y, g.rec.w + g.rec.x, g.rec.h + g.rec.y};
	InvalidateBoardRect(&rc);
	if (g.solved == 0) {
		for (int j = 0; j < g.rec.count; j++)
			if (g.P(j)->state == 1) DrawHandles(g.P(j), 1);
	}
}

void FocusPointObject::RefreshBoard()   // 0x4a3750
{
	TraceScope ts("refresh", {});
	FlashSolved();
	BlitBoard();
	UpdateWindow(m_hwndPuzzle);
}

void FocusPointObject::InvalidateBoardRect(const RECT *r) { InvalidateRect(m_hwndPuzzle, r, 0); }   // 0x4a3770

void FocusPointObject::ClearBoardArea()   // 0x4a3790
{
	TraceScope ts("clearboard", {});
	gdi98::PatBlack(m_work, m_board.left, m_board.top, m_board.right - m_board.left, m_board.bottom - m_board.top);
	RECT r = m_board;
	InvalidateBoardRect(&r);
}

void FocusPointObject::PaintBackdrop()   // 0x4a3820
{
	TraceScope ts("backdrop", {});
	Globals &g = G();
	m_work.BitBlt(0, 0, m_board.right - m_board.left, m_board.bottom - m_board.top, g.backdrop.get(), 0, 0, kRopSrcCopy);
	if (g.rec.mode != 0 && g.rec.count != 0) {
		Surface *b = g.border.get();
		int bx = g.rec.x, by = g.rec.y, bw = g.rec.w, bh = g.rec.h;
		m_work.BitBlt(bx - 8, by - 8, 8, 8, b, 0, 0, kRopSrcCopy);
		m_work.BitBlt(bw + bx, by - 8, 8, 8, b, 0x10, 0, kRopSrcCopy);
		m_work.BitBlt(bw + bx, bh + by, 8, 8, b, 0x10, 0x10, kRopSrcCopy);
		m_work.BitBlt(bx - 8, bh + by, 8, 8, b, 0, 0x10, kRopSrcCopy);
		int n = bw / 8, i, x, y;
		for (i = 0, x = bx, y = by - 8; i < n; i++, x += 8) m_work.BitBlt(x, y, 8, 8, b, 8, 0, kRopSrcCopy);
		for (i = 0, x = bx, y = bh + by; i < n; i++, x += 8) m_work.BitBlt(x, y, 8, 8, b, 8, 0x10, kRopSrcCopy);
		n = bh / 8;
		for (i = 0, x = bx - 8, y = by; i < n; i++, y += 8) m_work.BitBlt(x, y, 8, 8, b, 0, 8, kRopSrcCopy);
		for (i = 0, x = bw + bx, y = by; i < n; i++, y += 8) m_work.BitBlt(x, y, 8, 8, b, 0x10, 8, kRopSrcCopy);
	}
	InvalidateBoardRect(&m_board);
}

void FocusPointObject::PlaySoundId(int id)   // 0x4ef110
{
	TraceScope ts("sound", {id});
	Music_PlaySound(id);
}

} // namespace focus
} // namespace pb
