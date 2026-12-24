// rotascope.cpp -- M8: CRotoscopeObject, the Rotascope puzzle window (TU 105, src_tu/tu105_rotoscope.cpp; pb/rotascope.h).
#include "pb/rotascope.h"
#include "pb/multi.h"

#include <cstring>

namespace pb {
namespace rota {

using namespace pbwin;

namespace {
RotascopeObject *g_live = nullptr;   // g_005d1c94
const POINT kPromptPos{13, 15};      // g_005d1c88

std::string ExeString(uint32_t id)   // LoadString of the exe's own table (m_hInstance)
{
	std::string s;
	if (const StringTables *t = FW().strings) t->Get(StringModule::Exe, id, s);
	return s;
}

CButton *ToggleBtn(unsigned id)      // FindButton: the screen-object registry lookup + dynamic_cast<CButton *>
{
	CScreenObject *o = FW().Obj(id);
	return o && o->Type() == 1 ? static_cast<CButton *>(o) : nullptr;
}

// the button state change of OnPause / OnResume (RoBtn::EnableB: the disabled flag, the disabled face made once, invalidate)
void EnableB(CButton *b, bool disabled)
{
	if (!b) return;
	b->f2dd = disabled;
	if (b->m_bShown) {
		if (disabled && !b->bmp.HasPixels()) b->CreateDisabled();
		b->Invalidate();
	}
}
} // namespace

char g_winReported = 0;   // g_005d1c90
double g_tickAcc = 0;     // g_005d1c98

RotascopeObject *Live() { return g_live; }

RotascopeObject::RotascopeObject(CRubikNotify *host, Directory *dirPuzzle, Directory *dirType)   // 0x4ed8b0
	: CBasePuzzle(host, dirPuzzle, dirType)
{
	g_live = this;
	g_winReported = 0;
}

RotascopeObject::~RotascopeObject()   // 0x4ed9f0
{
	Teardown();
}

void RotascopeObject::Teardown()   // the destructor's own work (pb/puzzle.h CBasePuzzle::EndNow)
{
	if (m_tornDown) return;
	panel.reset();                    // FreeRootPanel 0x4ef870
	m_surf[0].Destroy();              // FreeSurfaces 0x4ef9f0
	m_surf[1].Destroy();
	UnregisterSounds();
	if (brd) m_host->SetPuzzleSetting(0x1037, ((brd->m_flags & 2) == 2) + 1);
	CButton *g = ToggleBtn(0x1038);
	m_host->SetPuzzleSetting(0x1038, (g && g->f2da ? 1 : 0) + 1);
	m_host->RemoveObject(0x1037);
	m_host->RemoveObject(0x1038);
	brd.reset();
	g_live = nullptr;
}

HWND RotascopeObject::Start(HINSTANCE inst, HWND parent)   // 0x4edb90
{
	bool progOpen = OpenProgress();   // PuzzleProgress: the "Loading..." box (unless the launcher's flag 4 is set)
	CBasePuzzle::Start(inst, parent);
	SetProgress(10);
	if (CreateBackBuffer(0, 0, 0) && CreatePuzzleWindow(0, 0) && m_host->Init("")) {
		SetProgress(0x14);
		if (CreateRootPanel()) {
			SetProgress(0x28);
			if (CreateSurfaces()) {
				SetProgress(0x3c);
				if (RegisterSounds()) {
					SetProgress(0x50);
					m_cursors[0] = LoadCursorA(nullptr, MAKEINTRESOURCEA(0x6d));
					m_cursors[1] = LoadCursorA(nullptr, MAKEINTRESOURCEA(0x6f));
					m_host->Init("Rotoscope");   // g_005a9a84
					m_host->AddToggleButton(0x1037, {"anim_u.BMP", "anim_d.BMP", "anim_uh.BMP", "anim_dh.BMP"},
						RECT{0x2e7, 0x199, 0, 0}, m_dirType);
					m_host->AddToggleButton(0x1038, {"grid_u.BMP", "grid_d.BMP", "grid_uh.BMP", "grid_dh.BMP"},
						RECT{0x2e7, 0x1d3, 0, 0}, m_dirType);
					if (LoadBoard()) {
						SetProgress(100);
						if (progOpen) CloseProgress();
						progOpen = false;
						if (m_lessonMode) m_flags |= 0x20;
						else m_flags &= ~0x20u;
						RedrawBoard();
						int n = m_host->GetPuzzleSetting(0x1037);
						OnToggle(0x1037, (((m_flags & 0x20) == 0x20 || n == 0) ? 1 : n - 1) != 0);
						n = m_host->GetPuzzleSetting(0x1038);
						OnToggle(0x1038, (((m_flags & 0x20) == 0x20 || n == 0) ? 1 : n - 1) != 0);
						m_started = true;
					} else {
						m_hwndPuzzle = nullptr;
					}
				}
			}
		}
	}
	if (progOpen) CloseProgress();
	return m_hwndPuzzle;
}

LRESULT RotascopeObject::HandleMsg(HWND h, UINT msg, WPARAM wp, LPARAM lp)   // 0x4ee0d0
{
	MSG m;
	m.hwnd = h;
	m.message = msg;
	m.wParam = wp;
	m.lParam = lp;
	m.pt.x = (int)(lp & 0xffff);
	m.pt.y = (int)((uint32_t)lp >> 16);
	LRESULT r = 0;
	bool c = false;
	char def = 1;
	if ((!m_started || m_paused) && msg != WM_PAINT) return CBasePuzzle::HandleMsg(h, 0, wp, lp);
	if (m_tipStep == -1) AdvanceTutorial(0);
	switch (msg) {
	case WM_SETCURSOR:
		SetCursor(m_cursors[m_hintWait ? 1 : 0]);
		return 0;
	case WM_KEYDOWN:
		if (m_hintWait || (m_flags & 0x100)) return 0;
		switch (wp) {
		case 'A': case 'a':
			if (GetKeyState(VK_CONTROL) < 0) OnToggle(0x1037, (brd->m_flags & 2) != 2);
			break;
		case 'G': case 'g':
			if (GetKeyState(VK_CONTROL) < 0) OnToggle(0x1038, (brd->m_flags & 1) != 1);
			break;
		}
		panel->HandleMsg(&m, &def);
		c = brd->OnKey((int)wp);
		break;
	case WM_MOUSEMOVE:
		if (!(m_flags & 0x100)) r = panel->HandleMsg(&m, &def);
		return r;
	case WM_LBUTTONDOWN:
	case WM_RBUTTONDOWN:
		if (!(m_flags & 0x100)) {
			int pt[2] = {m.pt.x, m.pt.y};
			if (msg == WM_RBUTTONDOWN || (wp & MK_CONTROL)) {
				if (m_host->GetFlag4B1()) {   // never in the retail game (g_005ba4b1)
					c = brd->SendHome(pt) > 0;
					if (c) m_flags |= 0x200;
				}
			} else if (m_hintWait) {
				int k = brd->SendHome(pt);
				m_hintWait = false;
				if (k == -3) {
					std::string a = LangString(0x10da), b = LangString(0x10db);
					if (!a.empty() && !b.empty()) ShowMessage(b, a);
				}
				c = k == -3 || k > 0;
				m_host->AfterHintUsed(c);
				ShowPrompt("", kPromptPos, 0x270);
			} else {
				c = brd->OnClick(pt);
			}
			if (!c && def) panel->HandleMsg(&m, &def);
		}
		def = 0;
		break;
	case 0x400:
		c = brd->AutoStep();
		if (!c) return 0;
		m_flags |= 0x200;
		break;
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
		return 0;
	}
	default:
		return CBasePuzzle::HandleMsg(h, msg, wp, lp);
	}
	// tail
	if (c) {
		panel->Draw(&m_work, &m_update);
		InvalidateRect(m_hwndPuzzle, &m_update, 0);
		if ((brd->m_flags & 2) != 2) AdvanceTutorial(0);
		if (!(m_flags & 2)) {   // (bit 1 of the flag word is never set: the test always runs)
			if (brd->IsSolved()) {
				m_flags |= 0x1100;
				brd->m_flags &= ~1u;
				PaintPicture(true);
			}
		}
	}
	return r;
}

void RotascopeObject::OnToggle(int id, bool on)   // 0x4ee680
{
	CButton *b = ToggleBtn((unsigned)id);
	if (b && (b->f2da ^ on)) b->SetHover(on);
	if (id == 0x1038) {
		if (on) brd->m_flags |= 1;
		else brd->m_flags &= ~1u;
		PaintPicture(false);
		RedrawBoard();
		return;
	}
	if (id == 0x1037) {
		if (on) brd->m_flags |= 2;
		else brd->m_flags &= ~2u;
	}
}

bool RotascopeObject::Tick(double dt)   // 0x4ee750
{
	if (0.01 < g_tickAcc) {   // g_00589fa0
		if (brd) brd->Tick();
		if ((m_flags & 0x2000) == 0x2000 && !g_winReported) {
			g_winReported = 1;
			if (CButton *b = ToggleBtn(0x1037)) { b->f2dd = true; if (b->m_bShown) { if (!b->bmp.HasPixels()) b->CreateDisabled(); b->Invalidate(); } }
			if (CButton *b = ToggleBtn(0x1038)) { b->f2dd = true; if (b->m_bShown) { if (!b->bmp.HasPixels()) b->CreateDisabled(); b->Invalidate(); } }
			PaintPicture(true);
			InvalidateRect(m_hwndPuzzle, nullptr, 0);
			UpdateWindow(m_hwndPuzzle);
			if (!m_host->NotifyFinish()) return false;
		}
		g_tickAcc = 0;
		return false;
	}
	g_tickAcc += dt;
	return false;
}

void RotascopeObject::OnPause()   // 0x4ee8f0
{
	EnableB(ToggleBtn(0x1037), true);
	EnableB(ToggleBtn(0x1038), true);
	m_paused = true;
}

void RotascopeObject::OnResume()   // 0x4eebe0
{
	m_paused = false;
	RedrawBoard();
	if (!g_winReported) {
		EnableB(ToggleBtn(0x1037), false);
		EnableB(ToggleBtn(0x1038), false);
	}
}

void RotascopeObject::AutoSolve()   // 0x4eeea0
{
	m_flags |= 0x1300;
	ResetBoardToSolved();
	brd->m_flags &= ~1u;
	PaintPicture(true);
	InvalidateRect(m_hwndPuzzle, nullptr, 0);
	UpdateWindow(m_hwndPuzzle);
	m_host->SetMode(0);
}

void RotascopeObject::ShowHint(bool on)   // 0x4eef00
{
	if (on) {
		std::string s = LangString(0x10d9);
		if (!s.empty()) {
			ShowPrompt(s, kPromptPos, 0x270);
			m_hintWait = true;
		}
	} else {
		m_hintWait = false;
		ShowPrompt("", kPromptPos, 0x270);
	}
}

bool RotascopeObject::SaveState(Directory *dir) { return SaveStateTo("Puzzle.rtt", dir); }   // 0x4eeff0

bool RotascopeObject::Restart()   // 0x4ef010
{
	m_flags &= ~0x3100u;
	brd->ResetAnimation();
	RestoreBoard(0);
	m_tipStep = -1;
	g_winReported = 0;
	return true;
}

bool RotascopeObject::LoadBoard()   // 0x4ef050
{
	if (!LoadFile("Puzzle.rtt")) brd.reset(new RingBoard);
	return brd != nullptr;
}

void RotascopeObject::RedrawBoard()   // 0x4ef0d0
{
	brd->DrawAll();
	panel->Draw(&m_work, &m_update);
	InvalidateRect(m_hwndPuzzle, &m_update, 0);
}

void RotascopeObject::PlaySoundId(int id) { Music_PlaySound(id); }   // 0x4ef110

void RotascopeObject::PaintPicture(bool full)   // 0x4ef120
{
	Surface *dst = Background();
	Surface *s = GetSurface(0);
	int h = s->Height(), w = s->Width();
	int hx = w / 2, hy = h / 2;
	RECT rc{0, 0, w, h};
	OffsetRect(&rc, kCX - hx, kCY - hy);
	if (full) {
		dst->BitBlt(rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top, s, 0, 0, kRopSrcCopy);
		return;
	}
	dst->Tint(rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top, s, 0, 0, 0.85f, 0.85f, 0.85f, nullptr);
	HDC hdc = CreateSurfaceDC(*dst);
	int r = (hx >= hy ? hy : hx) - 1;
	HGDIOBJ o1 = SelectObject(hdc, GetStockGdiObject(BLACK_BRUSH));
	HGDIOBJ o2 = SelectObject(hdc, GetStockGdiObject(BLACK_PEN));
	Ellipse(hdc, kCX - r, kCY - r, kCX + 1 + r, kCY + 1 + r);
	SelectObject(hdc, o2);
	SelectObject(hdc, o1);
	DeleteDC(hdc);
}

void RotascopeObject::ResetBoardToSolved()   // 0x4ef290
{
	brd->ResetToSolved();
	m_flags &= ~9u;
}

void RotascopeObject::RestoreBoard(int kind)   // 0x4ef2b0
{
	brd->SetState(State(kind));
	if (kind == 2 || kind == 1) m_flags &= ~8u;
	else if (kind == 0) m_flags &= ~0x109u;
	RedrawBoard();
}

void RotascopeObject::CaptureBoard(int kind)   // 0x4ef310 (records 1 and 2 are never restored: the unfinished undo)
{
	brd->GetState(State(kind));
	if (kind == 1) m_flags |= 1;
	else if (kind == 2) m_flags |= 8;
}

bool RotascopeObject::ParseRecord(const std::vector<uint8_t> &bytes)
{
	long at = FindZeroTag(bytes.data(), bytes.size());
	if (at < 0) return false;
	std::vector<uint8_t> copy(bytes.begin() + at, bytes.end());
	MemStream s(copy.data(), copy.size());
	return puz.Load(s, m_states[0]);
}

bool RotascopeObject::LoadFile(const std::string &name)   // 0x4ef390
{
	MultiFile mf;
	bool r = mf.Open(name, m_dirPuzzle, true) || mf.Open(name, nullptr, true);
	if (!r) return false;
	uint32_t len = mf.Size();
	std::vector<uint8_t> buf(len);
	r = len == 0 || mf.Read(buf.data(), len);
	mf.Close();
	if (r) r = ParseRecord(buf);
	if (r) {
		m_flags &= ~0x3100u;
		r = DecodePicture();
		brd.reset(new RingBoard);
		brd->SetPictureGeometry(GetSurface(0));
		brd->SetSwapMode(false);   // the designer's dialog is never open (DlgHelper::IsOpen 0x4f04c0)
		brd->SetState(State(0));
		brd->m_centre->SetAngle(puz.f134);
	}
	return r;
}

bool RotascopeObject::SaveStateTo(const std::string &name, Directory *dir)   // 0x4ef630
{
	unsigned sz = puz.Size();
	std::vector<uint8_t> buf(sz);
	MemStream s(buf.data(), buf.size());
	brd->GetState(State(0));
	if (!puz.Save(s, m_states[0], brd->m_centre->m_nAngle)) return false;
	MultiFile mf;
	bool t = mf.Create(name, dir);
	if (t) {
		t = mf.Write(buf.data(), sz);
		mf.Close();
	}
	return t;
}

bool RotascopeObject::CreateRootPanel()   // 0x4ef790
{
	panel.reset(new CMainPanel(Wnd(), &m_work, m_update));
	return panel->m_back.Load("312.bmp", m_dirType, 0, 0, 1);
}

bool RotascopeObject::CreateSurfaces()   // 0x4ef890 (equivalent row)
{
	if (!GetSurface(0)->Create(1, 1, 16)) return false;
	Surface *bg = Background();
	Surface *d1 = GetSurface(1);
	if (!d1->Create(0x21c, 0x21c, bg->Depth())) return false;
	d1->BitBlt(0, 0, 0x21c, 0x21c, bg, kCX - 0x10e, kCY - 0x10e, kRopSrcCopy);
	return true;
}

bool RotascopeObject::RegisterSounds()   // 0x4efa30 (the file names are the exe's strings 0x10cd .. 0x10d0)
{
	if (m_host->IsAudioAvailable()) {
		const int ids[4] = {0x1069, 0x106a, 0x106b, 0x106c};
		for (int i = 0; i < 4; i++) {
			std::string s = ExeString(0x10cd + (unsigned)i);
			if (s.empty() || !Music_LoadSound(ids[i], s, m_dirType)) break;
		}
	}
	return true;
}

void RotascopeObject::UnregisterSounds()   // 0x4efb50
{
	Music_FreeSound(0x1069);
	Music_FreeSound(0x106a);
	Music_FreeSound(0x106b);
	Music_FreeSound(0x106c);
}

bool RotascopeObject::DecodePicture()   // 0x4efb80
{
	bool r = true;
	if (puz.hasBlob) r = GetSurface(0)->Decode(puz.f12c.data(), puz.f12c.size(), 1);
	if (r) PaintPicture(false);
	return r;
}

void RotascopeObject::AdvanceTutorial(int n)   // 0x4efbc0
{
	if ((m_flags & 0x20) != 0x20) return;
	std::string s;
	if (n == 0) n = m_tipStep + 1;
	m_tipStep = n;
	if (n >= 0 && n < 4) s = LangString(0x10d4 + (unsigned)n);
	ShowTip(s, POINT{0xd, 0xf}, 0x270, 400);
	InvalidateRect(Wnd(), nullptr, 0);
}

} // namespace rota
} // namespace pb
