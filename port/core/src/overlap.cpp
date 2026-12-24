// overlap.cpp -- M12: COverlapseObject, the Overlap puzzle window (TU 100, src_tu/tu100_overlapse.cpp; pb/overlap.h).
#include "pb/overlap.h"
#include "pb/multi.h"

#include <cstring>

namespace pb {
namespace over {

using namespace pbwin;

std::vector<std::string> *g_trace = nullptr;
void Trace(const std::string &s)
{
	if (g_trace) g_trace->push_back(s);
}

// InvalidateRect of the type (the panels' Invalidate, the flash, the redraws), recorded for the emulator's comparison
void InvalidateWnd(HWND h, const RECT *r, bool erase)
{
	if (g_trace) {
		if (r) Trace("inval " + std::to_string(r->left) + " " + std::to_string(r->top) + " " + std::to_string(r->right) + " " +
			std::to_string(r->bottom) + " " + (erase ? "1" : "0"));
		else Trace(std::string("inval all ") + (erase ? "1" : "0"));
	}
	InvalidateRect(h, r, erase ? 1 : 0);
}

Globals &G()
{
	static Globals g;
	return g;
}

OverlapObject *Live() { return G().live; }

namespace {
std::string ExeString(uint32_t id)   // LoadString of the exe's own table (m_hInstance)
{
	std::string s;
	if (const StringTables *t = FW().strings) t->Get(StringModule::Exe, id, s);
	return s;
}

CButton *FindButton(unsigned id)     // the screen-object registry lookup + dynamic_cast<CButton *>
{
	CScreenObject *o = FW().Obj(id);
	return o && o->Type() == 1 ? static_cast<CButton *>(o) : nullptr;
}

// OvBtn::InvA / InvC (the inline CButton::Invalidate over the registry) with the disabled flag: DisableA / EnableA / DisableC
void SetDisabledView(CButton *b, bool disabled)
{
	if (!b) return;   // PORT: the exe dereferenced a missing button
	b->f2dd = disabled;
	if (b->m_bShown) {
		if (disabled && !b->bmp.HasPixels()) b->CreateDisabled();
		b->Invalidate();
	}
}

const int kHostButtons[4] = {0x12f, 0x130, 0x132, 0x133};   // g_005b11a8 (Pause, Restart, Free Puzzle, Hint)
const POINT kPromptPos{200, 15};                            // g_005d1b60
} // namespace

void SnapshotForUndo()   // 0x4df6d0
{
	Globals &g = G();
	OverlapObject *o = Live();
	if (o && o->m_undo && g.state) g.undoOk = o->m_undo->Assign(*g.state);
}

void ScreenToPuzzle(POINT *pt)   // 0x4e2f90
{
	OverlapObject *o = Live();
	HWND h = o ? o->Wnd() : nullptr;
	HWND p = GetParent(h);
	ScreenToClient(p, pt);
	// MapWindowPoints(p, h, pt, 1): the parent's client point into the window's (PORT: as screen and back)
	ClientToScreen(p, pt);
	ScreenToClient(h, pt);
}

void PuzzleToScreen(POINT *pt)   // 0x4e2fc0
{
	OverlapObject *o = Live();
	HWND h = o ? o->Wnd() : nullptr;
	HWND p = GetParent(h);
	// MapWindowPoints(h, p, pt, 1)
	ClientToScreen(h, pt);
	ScreenToClient(p, pt);
	ClientToScreen(p, pt);
}

// ================================================================ COverlapseObject
OverlapObject::OverlapObject(CRubikNotify *host, Directory *dirPuzzle, Directory *dirType)   // 0x4df450
	: CBasePuzzle(host, dirPuzzle, dirType)
{
	G().live = this;
	m_original.reset(new GameState);
	m_undo.reset(new GameState);
}

OverlapObject::~OverlapObject()   // 0x4df5d0
{
	Teardown();
}

void OverlapObject::Teardown()   // the destructor's own work (pb/puzzle.h CBasePuzzle::EndNow)
{
	if (m_tornDown) return;
	Globals &g = G();
	m_host->RemoveObject(0x1519);
	DestroyPanels();
	UnregisterSounds();
	m_state.reset();
	m_original.reset();
	m_undo.reset();
	m_cursors[0] = nullptr;
	m_cursors[1] = nullptr;
	g.hintMode = false;
	if (g.live == this) g.live = nullptr;   // PORT: g_005d1b78 no longer points at the freed object
}

HWND OverlapObject::Start(HINSTANCE inst, HWND parent)   // 0x4df6f0
{
	Globals &g = G();
	bool progOpen = OpenProgress();   // PuzzleProgress: the "Loading..." box (unless the launcher's flag 4 is set)
	CBasePuzzle::Start(inst, parent);
	SetProgress(10);
	m_state.reset(new GameState);
	if (m_state && CreateBackBuffer(0x2d5, 0, 0) && CreatePuzzleWindow(0x2d5, 0)) {
		SetProgress(0x14);
		if (m_host->Init("") && BuildPanels()) {
			SetProgress(0x28);
			if (RegisterSounds()) {
				SetProgress(0x32);
				m_cursors[0] = LoadCursorA(nullptr, MAKEINTRESOURCEA(0x6d));
				m_cursors[1] = LoadCursorA(nullptr, MAKEINTRESOURCEA(0x6f));
				m_host->Init("Overlapse");   // g_005a9a74
				g.state = m_state.get();
				g.endHandled = false;
				m_host->AddPushButton(0x1519, {"rotate_u.BMP", "rotate_d.BMP", "rotate_uh.BMP", "rotate_dh.BMP"}, RECT{0x2ed, 0x1b1, 0, 0},
					m_dirType);
				SetProgress(0x3c);
				if (InitDocumentAndScene()) {
					SetProgress(100);
					if (progOpen) CloseProgress();
					progOpen = false;
					if (m_lessonMode) m_flags |= 0x4000;
					else m_flags &= ~0x4000u;
					RedrawAll();
					g.root->SetFocusPanel(g.fish);
					m_started = true;
				} else {
					m_hwndPuzzle = nullptr;
				}
			}
		}
	}
	if (progOpen) CloseProgress();
	return m_hwndPuzzle;
}

LRESULT OverlapObject::HandleMsg(HWND h, UINT msg, WPARAM wp, LPARAM lp)   // 0x4dfac0
{
	Globals &g = G();
	LRESULT r = 0;
	char def = 1;
	if (msg < 0x200 || msg > 0x209) {
		switch (msg) {
		case WM_PAINT: {
			PAINTSTRUCT ps;
			BeginPaint(h, &ps);
			HDC src = CreateSurfaceDC(m_work);
			if (m_paused) {
				PaintBackdrop(&m_work);
				RECT rc = ps.rcPaint;
				BitBlt(ps.hdc, rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top, src, rc.left, rc.top, kRopSrcCopy);
			} else if (m_work.HasPixels()) {
				RECT rc = ps.rcPaint;
				BitBlt(ps.hdc, rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top, src, rc.left, rc.top, kRopSrcCopy);
			}
			DeleteDC(src);
			PaintOverlays(ps.hdc);
			EndPaint(h, &ps);
			break;
		}
		case WM_SETCURSOR:
			SetCursor(m_cursors[g.hintMode ? 1 : 0]);
			def = 0;
			break;
		}
	}
	if (m_started && !m_paused && g.root && g.autoKey < 0 && !m_autoSolving) {
		if (!def) return r;
		if ((m_flags & 0x4000) == 0x4000 && !m_tutorialStep) {
			InvalidateWnd(m_hwndPuzzle, nullptr, false);
			AdvanceTutorial(0);
		}
		MSG m;
		m.hwnd = h;
		m.message = msg;
		m.wParam = wp;
		m.lParam = lp;
		m.time = 0;
		m.pt.x = (int)(lp & 0xffff);
		m.pt.y = (int)((uint32_t)lp >> 16);
		r = g.root->HandleMsg(&m, &def);
	}
	if (def) return CBasePuzzle::HandleMsg(h, msg, wp, lp);
	return r;
}

void OverlapObject::OnButton(int id)   // 0x4dfd00 (the rotate button 0x1519: Page Down to the puzzle)
{
	if (id == 0x1519) {
		Trace("send keydown 34");
		SendMessageA(m_hwndPuzzle, WM_KEYDOWN, VK_NEXT, 0);
	}
}

bool OverlapObject::Tick(double dt)   // 0x4dfd30
{
	Globals &g = G();
	if (0.01 < g.tickAcc) {   // g_00589fa0
		if (Started()) {
			if (!(m_flags & 0x2000)) {
				if (--m_blinkDelay <= 0) {
					m_blinkDelay = 3;
					if (--m_blinkCount <= 0) m_flags |= 0x2000;
					if (g.grid) g.grid->FlashRegion((m_blinkCount & 1) != 0);
				}
			} else if (!g.endHandled) {
				g.endHandled = true;
				Trace("host notifyfinish");
				if (!m_host->NotifyFinish()) return false;
				if (Live() != this) return false;   // PORT: the box's Continue ended the puzzle (not seen: Continue posts)
				if (CButton *b = FindButton(0x1519)) b->Disable();
				g.autoKey = -1;
				m_autoSolving = false;
			}
		} else if (m_autoSolving) {
			if (g.state && !g.state->AutoPlaceNext()) m_flags |= 0x1000;
		}
		g.tickAcc = 0.0;
	} else {
		g.tickAcc += dt;
	}
	CButton *b = FindButton(0x1519);
	if (b && g.state) {   // PORT: the exe dereferenced the button and the state unchecked
		if (g.state->HeldPiece()) {
			if (b->f2dd) b->Enable();
		} else if (!b->f2dd) {
			SetDisabledView(b, true);   // SetDisabled 0x42faf0
		}
	}
	return false;
}

void OverlapObject::OnPause()   // 0x4e0040
{
	SetDisabledView(FindButton(0x1519), true);   // DisableA
	m_paused = true;
}

void OverlapObject::OnResume()   // 0x4e0210
{
	m_paused = false;
	RedrawAll();
	if (G().endHandled) return;
	SetDisabledView(FindButton(0x1519), false);  // EnableA
}

void OverlapObject::AutoSolve()   // 0x4e03d0 (Free Puzzle)
{
	for (int id : kHostButtons) SetDisabledView(FindButton((unsigned)id), true);   // DisableC
	m_autoSolving = true;
	Trace("host setmode 0");
	m_host->SetMode(0);
}

void OverlapObject::ShowHint(bool on)   // 0x4e0590
{
	Globals &g = G();
	if (on) {
		std::string s = LangString(0x152d);
		if (!s.empty()) {
			Trace("prompt");
			ShowPrompt(s, kPromptPos, 0x270);
			InvalidateWnd(Wnd(), nullptr, false);
			UpdateWindow(Wnd());
			g.hintMode = true;
			if (Piece *e = g.state ? g.state->HeldPiece() : nullptr) {
				e->ReturnToStack(e->stack, false);
				g.state->SelectPiece(-1);
			}
		}
	} else {
		Trace("prompt");
		ShowPrompt("", kPromptPos, 0x270);   // g_005ba3c8 (an empty text)
		RedrawAll();
		InvalidateWnd(m_hwndPuzzle, nullptr, false);
		UpdateWindow(m_hwndPuzzle);
		g.hintMode = false;
	}
}

std::vector<uint8_t> SaveBytes()   // SaveStateTo 0x4e0950: the state's stream
{
	Writer w;
	if (G().state) G().state->Save(w);
	return w.b;
}

bool OverlapObject::SaveState(Directory *dir)   // 0x4e0710 + SaveStateTo 0x4e0950 ("Puzzle.fsh")
{
	if (!G().state) return false;
	std::vector<uint8_t> buf = SaveBytes();
	MultiFile mf;
	bool t = mf.Create("Puzzle.fsh", dir);
	if (t) {
		// (the exe wrote through its multi-file's own write when it had one, else the base file's: the same bytes)
		t = mf.Write(buf.data(), (uint32_t)buf.size());
		mf.Close();
	}
	return t;
}

bool OverlapObject::Restart()   // 0x4e0730
{
	Globals &g = G();
	if (g.state && m_original && g.state->Assign(*m_original)) {
		m_tutorialStep = 0;
		g.autoKey = -1;
		m_autoSolving = false;
		g.endHandled = false;
		g.hintMode = false;
		BuildScene();
		RedrawAll();
	}
	return true;
}

bool OverlapObject::LoadDocumentBytes(const std::vector<uint8_t> &buf)   // the body of LoadDocument 0x4e0780
{
	if (buf.size() < 4) return false;   // (the exe's search found nothing in a file of fewer than 4 bytes)
	size_t n = buf.size(), at = 0;
	long i = (long)n - 4;
	while (i-- != 0) {
		uint32_t v = (uint32_t)buf[at] | (uint32_t)buf[at + 1] << 8 | (uint32_t)buf[at + 2] << 16 | (uint32_t)buf[at + 3] << 24;
		if (v == 0x50484653) break;
		at++;
	}
	if (i < 0) return false;
	Reader s;
	s.p = buf.data() + at;
	s.n = n - at;
	return m_state->Load(s);
}

bool OverlapObject::LoadDocument(const std::string &name)   // 0x4e0780
{
	MultiFile f;
	bool ok = f.Open(name, m_dirPuzzle, true) || f.Open(name, nullptr, true);
	if (ok) {
		uint32_t n = f.Size();
		std::vector<uint8_t> buf(n);
		ok = n == 0 || f.Read(buf.data(), n);
		if (ok) ok = LoadDocumentBytes(buf);
		f.Close();
	}
	if (ok) m_original->Assign(*m_state);
	return ok;
}

void OverlapObject::AdvanceTutorial(int p)   // 0x4e0a80
{
	if ((m_flags & 0x4000) != 0x4000) return;
	std::string s;
	int i = m_tutorialStep;
	bool load = true;
	switch (i) {
	case 0: i = 0; m_tutorialStep = 1; break;
	case 1: case 2: case 3: case 4: if (p != 1) return; m_tutorialStep = i + 1; break;
	case 5: if (p != 2) return; i = 5; m_tutorialStep = 6; break;
	default: load = false; break;
	}
	if (load && i >= 0 && i < 6) s = LangString(0x1526 + (unsigned)i);
	Trace("tip");
	ShowTip(s, POINT{0xc6, 0xf}, 0x202, 0);
	InvalidateWnd(Wnd(), nullptr, false);
	UpdateWindow(Wnd());
}

bool BuildScene()   // 0x4e0bb0
{
	Globals &g = G();
	OverlapObject *o = Live();
	if (!o || !g.root || !g.state) return false;
	Surface pic;
	Surface *dst = g.root->GetBackground();
	if (o->m_noProgress) dst->Load("backgroundf.bmp", o->m_dirType, 0, 0, 1);   // g_005d1b48 (the workshop)
	else dst->Load("background.bmp", o->m_dirType, 0, 0, 1);                    // g_005d1b5c
	bool bad = !pic.Load(g.state->BackgroundName(), o->m_dirType, 0, 0, 1);
	if (bad) {
		// _splitpath / _makepath: the file name and extension alone
		std::string b = g.state->BackgroundName();
		size_t k = b.find_last_of("\\/:");
		if (k != std::string::npos) b = b.substr(k + 1);
		pic.Load(b, o->m_dirType, 0, 0, 1);
	}
	int h = pic.Height(), w = pic.Width();
	dst->Tint(0xb9, 0, w, h, &pic, 0, 0, 0.92f, 0.92f, 0.92f, nullptr);
	g.stacks->Rebuild(g.state->nStacks);
	int cw = g.state->cols * g.state->cell;
	int ch = g.state->rows * g.state->cell;
	RECT rc;
	rc.left = 0x1c7 - cw / 2;
	rc.top = 0x10e - ch / 2;
	rc.right = rc.left + cw;
	rc.bottom = rc.top + ch;
	g.grid->m_rc = rc;
	int sx = (w - cw) / 2, sy = (h - ch) / 2;
	dst->BitBlt(rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top, &pic, sx, sy, kRopSrcCopy);
	g.state->SelectPiece(g.state->selected);
	g.undoOk = false;
	g.fish->SetShowCursor(true);
	return true;
}

bool OverlapObject::InitDocumentAndScene()   // 0x4e0e70
{
	Globals &g = G();
	if (!LoadDocument("Puzzle.fsh")) {
		// the editor's default document (no shipped puzzle lacks its file)
		m_state->cols = 10;
		m_state->rows = 8;
		m_state->cell = 0x32;
		m_state->nPieces = m_state->rows * m_state->cols;
		m_state->nStacks = 4;
		m_state->f18 = 3000;
		m_state->f20 = 0x21;
		m_state->f24 = 0x14;
		std::memset(m_state->picture, 0, sizeof m_state->picture);
		std::strcpy(m_state->picture, "default.jpg");
		std::memset(m_state->background, 0, sizeof m_state->background);
		std::strcpy(m_state->background, "bg_blue.bmp");
		m_state->Init(true);
	}
	g.state = m_state.get();
	m_sceneBuilt = true;
	g.endHandled = false;
	return BuildScene();
}

void OverlapObject::RedrawAll()   // 0x4e0f50
{
	Globals &g = G();
	RECT *r = &m_rcView;
	if (g.root) g.root->Draw(&m_work, r);
	InvalidateWnd(Wnd(), r, true);
}

bool OverlapObject::BuildPanels()   // 0x4e0f80 (partial row; the A/B of BLD11 ran it equal to the exe's bytes)
{
	Globals &g = G();
	m_root.reset(new MainPanel(m_hwndPuzzle, &m_work, &m_rcView));
	g.root = m_root.get();
	RECT rc{0, 0, 0xb9, m_rcView.bottom};
	// (the exe loaded g_005d1ba0's background into the root here when a state was set: a stale state of an earlier Overlap
	// puzzle, overwritten by BuildScene's own loads before anything is drawn. PORT: g_005d1ba0 is cleared with its state, so
	// the port never loads here)
	if (g.state) g.root->GetBackground()->Load(g.state->BackgroundName(), m_dirType, 0, 0, 1);
	g.stacks = new StackPanel(g.root, &rc);
	g.root->AddChild(g.stacks);
	g.grid = new GridPanel(g.root, nullptr);
	g.root->AddChild(g.grid);
	g.fish = new FishPanel(g.root, &m_rcView);
	g.root->AddChild(g.fish);
	return true;
}

void OverlapObject::DestroyPanels()   // 0x4e1170
{
	Globals &g = G();
	m_root.reset();
	g.root = nullptr;
	g.stacks = nullptr;
	g.grid = nullptr;
	g.fish = nullptr;
}

bool OverlapObject::RegisterSounds()   // 0x4e11a0 (the file names are the exe's strings 0x151a .. 0x151f)
{
	bool r = m_host->IsAudioAvailable();
	if (r) {
		const int keys[6] = {0x14b9, 0x14bb, 0x14bc, 0x14bd, 0x14be, 0x14bf};
		for (int i = 0; i < 6 && r; i++) {
			std::string s = ExeString(0x151a + (unsigned)i);
			r = !s.empty() && Music_LoadSound(keys[i], s, m_dirType);
		}
	}
	return r;
}

void OverlapObject::UnregisterSounds()   // 0x4e1340
{
	for (int id : {0x14b9, 0x14bb, 0x14bc, 0x14bd, 0x14be, 0x14bf}) Music_FreeSound(id);
}

} // namespace over
} // namespace pb
