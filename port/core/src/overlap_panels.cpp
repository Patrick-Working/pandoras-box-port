// overlap_panels.cpp -- M12: the panel tree of the Overlap puzzle (pb/overlap.h): the exe's CPanel / CMainPanel / CGameButton band
// (0x5738f0 - 0x574590, read from the exe's instructions; docs/PORT_M12.md) and the type's panels of TU 102
// (src_tu/tu102_overlapsepanels.cpp: CFishPanel, CGridPanel, CStackPanel, CStackButton, CCycleButton).
// Coordinates: a panel's rectangle is in its parent's coordinates; the root's is the puzzle window's client area.
#include "pb/overlap.h"

namespace pb {
namespace over {

using namespace pbwin;

void InvalidateWnd(HWND h, const RECT *r, bool erase);   // overlap.cpp (the traced InvalidateRect)

namespace {
void ReleaseCaptureTraced()   // USER32 ReleaseCapture (0x573d3a)
{
	Trace("releasecapture");
	ReleaseCapture();
}
} // namespace

// ================================================================ CPanel (vtable 0x593040)
Panel::Panel(Panel *parent, const RECT *r)   // 0x5738f0
	: m_parent(parent)
{
	m_fl = 0x81;
	if (r) m_rc = *r;
	else SetRectEmpty(&m_rc);
}

Panel::~Panel()   // 0x573980: the children deleted head first
{
	while (!m_kids.empty()) {
		std::unique_ptr<Panel> p = std::move(m_kids.front());
		m_kids.erase(m_kids.begin());
		p.reset();
	}
}

void Panel::Draw(Surface *dc, const RECT *clip)   // 0x573ac0
{
	for (size_t i = 0; i < m_kids.size(); i++) {
		Panel *c = m_kids[i].get();
		if ((c->m_fl & 0x80) != 0x80) continue;
		RECT rc = c->m_rc;
		ToScreenRect(&rc);
		RECT o;
		if (IntersectRect(&o, &rc, clip)) c->Draw(dc, &o);
	}
}

void Panel::Invalidate(const RECT *r)   // 0x573b60
{
	RECT rc{0, 0, m_rc.right - m_rc.left, m_rc.bottom - m_rc.top};
	if (r) rc = *r;
	if (m_parent) ToScreenRect(&rc);
	MainPanel *root = GetRoot();
	root->Draw(root->m_work, &rc);   // (slot 1 of the root with g_005d60f0)
	InvalidateWnd(root->m_wnd, &rc, false);
}

void Panel::InvalidateTwo(const RECT *a, const RECT *b)   // 0x573c00
{
	RECT t;
	if (IntersectRect(&t, a, b)) {
		RECT u;
		UnionRect(&u, a, b);
		Invalidate(&u);
	} else {
		Invalidate(a);
		Invalidate(b);
	}
}

int Panel::HandleMsg(MSG *, char *f)   // 0x573c60
{
	if ((m_fl & 1) == 1) {
		*f = 0;
		m_down = 1;
	}
	return 0;
}

int Panel::MouseMsg(MSG *m, POINT pt, char *f)   // 0x573c80
{
	m_down = 0;
	*f = 1;
	int r = 0;
	if (!PtInRect(&m_rc, pt) && GetRoot()->Capture() != this) return r;
	POINT lp{pt.x - m_rc.left, pt.y - m_rc.top};
	for (size_t i = 0; i < m_kids.size(); i++) {
		Panel *c = m_kids[i].get();
		if ((c->m_fl & 0x81) == 0x81) r = c->MouseMsg(m, lp, f);
		if (*f == 0) {
			if (GetRoot()->Capture() == this) ReleaseCaptureTraced();
			SetFlag8(false);
			return r;
		}
	}
	if (GetRoot()->Capture() == this) {
		if (!PtInRect(&m_rc, pt)) {
			GetRoot()->SetCapturePanel(nullptr);
			SetFlag8(false);
			return GetRoot()->HandleMsg(m, f);
		}
	} else if ((m_fl & 0x10) == 0) {
		GetRoot()->SetCapturePanel(this);
		SetFlag8(true);
	}
	*f = (m_fl & 0x10) == 0x10;
	m_down = 1;
	return r;
}

void Panel::SetFlag8(bool on)   // 0x573e10
{
	if (on) m_fl |= 8;
	else m_fl &= ~8u;
	Invalidate(nullptr);
}

void Panel::SetFlag4(Panel *)   // 0x573e40
{
	m_fl |= 4;
	Invalidate(nullptr);
}

bool Panel::ClearFlag4(Panel *)   // 0x573e60
{
	m_fl &= ~4u;
	Invalidate(nullptr);
	return true;
}

void Panel::SetFlag2(Panel *) { m_fl |= 2; }   // 0x573e80

bool Panel::LoseCapture(Panel *)   // 0x573e90
{
	m_fl &= ~2u;
	return true;
}

void Panel::AddChild(Panel *c)   // 0x573eb0
{
	m_kids.emplace_back(c);
}

void Panel::ToScreenRect(RECT *r) const   // 0x573ee0
{
	if (m_parent) m_parent->ToScreenRect(r);
	OffsetRect(r, m_rc.left, m_rc.top);
}

void Panel::ToScreenPoint(POINT *p) const   // 0x573f10
{
	if (m_parent) m_parent->ToScreenPoint(p);
	p->x += m_rc.left;
	p->y += m_rc.top;
}

void Panel::ToLocalRect(RECT *r) const   // 0x573f40
{
	for (const Panel *p = this; p; p = p->m_parent) OffsetRect(r, -p->m_rc.left, -p->m_rc.top);
}

void Panel::ToLocalPoint(POINT *p) const   // 0x573f90
{
	for (const Panel *q = this; q; q = q->m_parent) {
		p->x -= q->m_rc.left;
		p->y -= q->m_rc.top;
	}
}

MainPanel *Panel::GetRoot()   // 0x573fd0
{
	Panel *p = this;
	while (p->m_parent) p = p->m_parent;
	return static_cast<MainPanel *>(p);
}

// ================================================================ CMainPanel (vtable 0x593080)
MainPanel::MainPanel(HWND wnd, Surface *work, const RECT *r)   // 0x573fe0
	: Panel(nullptr, r), m_wnd(wnd), m_work(work)
{
	m_name = "root";
}

void MainPanel::Draw(Surface *dc, const RECT *clip)   // 0x5740d0
{
	RECT r = *clip;
	if (dc) dc->BitBlt(r.left, r.top, r.right - r.left, r.bottom - r.top, &m_back, clip->left, clip->top, kRopSrcCopy);
	Panel::Draw(dc, clip);
}

int MainPanel::HandleMsg(MSG *m, char *f)   // 0x574130
{
	UINT msg = m->message;
	int x = (int)(m->lParam & 0xffff), y = (int)((uint32_t)m->lParam >> 16);
	if (msg >= 0x200 && msg <= 0x209) return MouseMsg(m, POINT{x, y}, f);
	bool ok = m_focus && (m_focus->m_fl & 0x81) == 0x81;
	int r = 0;
	if (msg == WM_SETFOCUS) {
		if (m_focus) m_focus->SetFlag4(m_focus);
	} else if (msg == WM_KILLFOCUS) {
		if (m_focus) m_focus->ClearFlag4(m_focus);
	} else if (msg == WM_KEYDOWN) {
		// 0x425490 (a `return false` slot of the stubs, called with the key) never stops the key
		if (ok) r = m_focus->HandleMsg(m, f);
	}
	return r;
}

int MainPanel::MouseMsg(MSG *m, POINT pt, char *f)   // 0x5741f0
{
	Panel *cap = m_capture;
	m_down = 0;
	if (cap && cap != this && (cap->m_fl & 0x81) == 0x81) {
		cap->GetParent()->ToLocalPoint(&pt);
		return cap->MouseMsg(m, pt, f);
	}
	return Panel::MouseMsg(m, pt, f);
}

void MainPanel::SetFlag8(bool on)   // 0x574270
{
	if (on) m_fl |= 8;
	else m_fl &= ~8u;
}

bool MainPanel::SetFocusPanel(Panel *p)   // 0x574290
{
	bool ok = true;
	if (m_focus == p) return ok;
	if (m_focus) {
		ok = m_focus->ClearFlag4(p);
		if (!ok) return ok;
	}
	if (p) p->SetFlag4(m_focus);
	if (ok) m_focus = p;
	return ok;
}

bool MainPanel::SetCapturePanel(Panel *p)   // 0x5742e0
{
	bool ok = true;
	if (m_capture == p) return ok;
	if (m_capture) {
		ok = m_capture->LoseCapture(p);
		if (!ok) return ok;
	}
	if (p) p->SetFlag2(m_capture);
	if (ok) m_capture = p;
	return ok;
}

// ================================================================ CGameButton (vtable 0x5930b0)
int GameButton::HandleMsg(MSG *m, char *)   // 0x574370
{
	if (m->message == WM_KEYUP) {
		if (m->wParam == VK_RETURN || m->wParam == VK_SPACE) SetValueAndRefresh(m->pt.x, m->pt.y, false);
	} else if (m->message == WM_KEYDOWN) {
		if (!(m->lParam & 0x40000000) && (m->wParam == VK_RETURN || m->wParam == VK_SPACE)) SetValueAndRefresh(m->pt.x, m->pt.y, true);
	}
	return 0;
}

int GameButton::MouseMsg(MSG *m, POINT pt, char *f)   // 0x5743d0
{
	int r = Panel::MouseMsg(m, pt, f);
	if (m_down) {
		if (m->message == WM_LBUTTONDOWN) {
			r = 1;
			SetValueAndRefresh(pt.x, pt.y, true);
		} else if (m->message == WM_LBUTTONUP) {
			SetValueAndRefresh(pt.x, pt.y, false);
		}
	}
	return r;
}

void GameButton::SetValueAndRefresh(int, int, bool down)   // 0x574440
{
	m_pressed = down ? 1 : 0;
	Invalidate(nullptr);
}

// ================================================================ CFishPanel (TU 102)
FishPanel::FishPanel(Panel *parent, const RECT *r)   // 0x4e2b90
	: Panel(parent, r)
{
	m_fl |= 0x10;
	m_name = "fish";
}

void FishPanel::Draw(Surface *dc, const RECT *clip)   // 0x4e2bf0
{
	Globals &g = G();
	Panel::Draw(dc, clip);
	if (m_showCursor && g.state && g.state->HeldPiece()) {
		RECT rc;
		rc.left = g.cursorPos.x;
		rc.top = g.cursorPos.y;
		rc.right = rc.left + g.state->cell * 2;   // (the cursor surface's two cells: an L's box; ORIGINAL kept)
		rc.bottom = rc.top + g.state->cell * 2;
		dc->TransBlt(rc.left, rc.top, rc.right, rc.bottom, &g.state->cursor, 0, 0, 0xff00ff);
	}
}

int FishPanel::HandleMsg(MSG *m, char *f)   // 0x4e2c90 (the keyboard)
{
	Globals &g = G();
	Panel::HandleMsg(m, f);
	if (!(m_down && m->message == WM_KEYDOWN) || !g.state) return 0;
	POINT pt;
	GetCursorPos(&pt);
	ScreenToPuzzle(&pt);
	int vk = (int)m->wParam;
	switch (vk) {
	case VK_LEFT:
	case VK_UP:
	case VK_RIGHT:
	case VK_DOWN:
		if (g.stacks->ContainsPoint(pt)) {
			int old = g.keyStack;
			if (vk == VK_DOWN) {
				if (g.keyStack + 1 > 3) g.keyStack = 3;
				else g.keyStack = g.keyStack + 1;
			} else if (vk == VK_UP) {
				int n = g.keyStack - 1;
				g.keyStack = n < 0 ? 0 : n;
			} else if (g.state->HeldPiece() == nullptr) {
				g.stacks->RotateStack(g.keyStack, vk == VK_RIGHT);
			}
			if (old == g.keyStack) return 0;
			POINT p = g.stacks->GetStackCentre(g.keyStack);
			m->message = WM_MOUSEMOVE;
			m->lParam = MAKELPARAM(p.x, p.y);
			PuzzleToScreen(&p);
			Trace("setcursorpos " + std::to_string(p.x) + " " + std::to_string(p.y));
			SetCursorPos(p.x, p.y);
			GetRoot()->HandleMsg(m, f);
		} else {
			if (vk == VK_UP) pt.y -= g.state->cell;
			else if (vk == VK_DOWN) pt.y += g.state->cell;
			else if (vk == VK_LEFT) pt.x -= g.state->cell;
			else pt.x += g.state->cell;
			g.grid->SnapToCell(&pt);
			m->message = WM_MOUSEMOVE;
			m->lParam = MAKELPARAM(pt.x, pt.y);
			PuzzleToScreen(&pt);
			Trace("setcursorpos " + std::to_string(pt.x) + " " + std::to_string(pt.y));
			SetCursorPos(pt.x, pt.y);
			GetRoot()->HandleMsg(m, f);
		}
		break;
	case VK_PRIOR:
	case VK_NEXT:
		if (g.stacks->ContainsPoint(pt)) {
			m->message = WM_RBUTTONDOWN;
			m->wParam = vk != VK_NEXT ? 4 : 0;
			m->lParam = MAKELPARAM(pt.x, pt.y);
			GetRoot()->HandleMsg(m, f);
		} else {
			Piece *s = g.state->HeldPiece();
			if (!s) return 0;
			s->Rotate(vk != VK_NEXT ? -1 : 1);
			g.state->SelectPiece(s->id);
			g.state->PlaySoundId(0x14be);
			return 0;
		}
		break;
	case VK_RETURN:
	case VK_SPACE:
		m->message = WM_LBUTTONDOWN;
		m->lParam = MAKELPARAM(pt.x, pt.y);
		GetRoot()->HandleMsg(m, f);
		break;
	default:
		return 0;
	}
	return 0;
}

int FishPanel::MouseMsg(MSG *m, POINT pt, char *f)   // 0x4e2ff0
{
	Globals &g = G();
	Panel::MouseMsg(m, pt, f);
	g.lastPt = pt;
	if (!g.state) return 0;
	if (g.state->HeldPiece()) {
		int x = g.state->cell * g.state->held.w;
		pt.x += -(x / 2);
		pt.y += -(g.state->cell * g.state->held.h / 2);
	}
	POINT p = pt;
	ToLocalPoint(&p);
	if (m->message == WM_MOUSEMOVE) {
		if (g.state->HeldPiece()) {
			if (PtInRect(&g.grid->m_rc, g.lastPt) && g.grid->ClampHeldPiece(&pt)) {
				p = pt;
				ToLocalPoint(&p);
			}
			if (p.x != g.cursorPos.x || p.y != g.cursorPos.y) {
				MoveCursor(&pt, false);
				return 0;
			}
		} else {
			g.cursorPos = pt;
			return 0;
		}
	} else if (m->message == WM_RBUTTONDOWN) {
		if (Piece *s = g.state->HeldPiece()) {
			s->Rotate(m->wParam & 4 ? -1 : 1);
			g.state->SelectPiece(s->id);
			g.state->PlaySoundId(0x14be);
		}
	}
	return 0;
}

void FishPanel::MoveCursor(POINT *pos, bool center)   // 0x4e31d0
{
	Globals &g = G();
	GameState *s = g.state;
	if (!s) return;
	int w = s->held.w, h = s->held.h;
	RECT a, b, u;
	if (center) {
		g.cursorPos.x = g.lastPt.x - (s->cell * w) / 2;
		g.cursorPos.y = g.lastPt.y - (s->cell * h) / 2;
	}
	if (g.cursorPos.x < 0) g.cursorPos.x = 0;
	else if (0x2d5 < s->cell * w + g.cursorPos.x) g.cursorPos.x = 0x2d5 - s->cell * w;
	if (g.cursorPos.y < 0) g.cursorPos.y = 0;
	else if (0x21c < s->cell * h + g.cursorPos.y) g.cursorPos.y = 0x21c - s->cell * h;
	a.left = g.cursorPos.x;
	a.top = g.cursorPos.y;
	a.right = g.cursorPos.x + s->cell * 3;
	a.bottom = g.cursorPos.y + s->cell * 3;
	if (pos) {
		if (pos->x < 0) pos->x = 0;
		else {
			int t = s->cell * w;
			if (0x2d5 < pos->x + t) pos->x = 0x2d5 - t;
		}
		if (pos->y < 0) pos->y = 0;
		else {
			int t = s->cell * h;
			if (0x21c < pos->y + t) pos->y = 0x21c - t;
		}
		b.left = pos->x;
		b.top = pos->y;
		b.right = s->cell + b.left + s->cell * 2;
		b.bottom = s->cell + b.top + s->cell * 2;
		g.cursorPos.x = b.left;
		g.cursorPos.y = pos->y;
		if (IntersectRect(&u, &a, &b)) {
			UnionRect(&u, &a, &b);
			Invalidate(&u);
		} else {
			Invalidate(&a);
			Invalidate(&b);
		}
	} else {
		Invalidate(&a);
	}
}

void FishPanel::ResetPlacePoint()   // 0x4e33d0
{
	G().placeX = -100;
	G().placeY = -100;
}

// ================================================================ CGridPanel (TU 102)
GridPanel::GridPanel(Panel *parent, const RECT *r)   // 0x4e33e0
	: Panel(parent, r)
{
	m_fl |= 0x10;
	m_name = "grid";
}

void GridPanel::Draw(Surface *dc, const RECT *clip)   // 0x4e3410
{
	Globals &g = G();
	GameState *s = g.state;
	if (!s || s->cell == 0) return;   // PORT: no state / a zero cell (the exe divided by it)
	Surface *src = &s->pictureSurf;
	RECT r = *clip;
	ToLocalRect(&r);
	r.left /= s->cell;
	r.right /= s->cell;
	r.top /= s->cell;
	r.bottom /= s->cell;
	int y = s->cell * r.top;
	CellSize p;
	for (p.h = r.top; p.h <= r.bottom; p.h++, y += s->cell) {
		int x = s->cell * r.left;
		for (p.w = r.left; p.w <= r.right; p.w++, x += s->cell) {
			if (s->IsCellFilled(p)) {
				RECT c{x, y, s->cell + x, s->cell + y};
				ToScreenRect(&c);
				dc->BitBlt(c.left, c.top, c.right - c.left, c.bottom - c.top, src, x, y, kRopSrcCopy);
			}
		}
	}
}

int GridPanel::MouseMsg(MSG *m, POINT pt, char *f)   // 0x4e3570
{
	Globals &g = G();
	Panel::MouseMsg(m, pt, f);
	if (m_down && (m->message == WM_LBUTTONDOWN || m->message == WM_LBUTTONUP) && g.state) {
		Piece *pc = g.state->HeldPiece();
		POINT q = g.cursorPos;
		g.fish->ToScreenPoint(&q);
		ToLocalPoint(&q);
		if (g.state->cell) {   // PORT: a zero cell (the exe divided by it)
			q.x = q.x / g.state->cell;
			q.y = q.y / g.state->cell;
		}
		if (pc) {
			if (!g.state->TryPlacePiece(q.x, q.y, false)) {
				g.state->PlaySoundId(0x14bb);
				pc->ReturnToStack(pc->stack, false);
				g.state->SelectPiece(-1);
			} else {
				g.state->PlaySoundId(0x14bd);
				if (Live()) Live()->AdvanceTutorial(1);
				CheckSolved();
				g.placeY = pt.y;
				g.placeX = pt.x;
			}
		}
		GetRoot()->Invalidate(nullptr);
	}
	return 0;
}

void GridPanel::CheckSolved()   // 0x4e36b0
{
	Globals &g = G();
	bool ok = true;
	for (int i = 0; ok && i < g.state->nStacks; i++) {
		IDeque *e = g.state->GetStack(i);
		ok = e->cur == e->cnt;
	}
	if (ok && Live()) {
		Live()->m_flags |= 0x1000;
		Trace("host setmode 0");
		Live()->m_host->SetMode(0);
	}
}

void GridPanel::SnapToCell(POINT *pt)   // 0x4e3710
{
	Globals &g = G();
	int cell = g.state->cell;
	ToLocalPoint(pt);
	int maxx = (g.state->cols - 1) * cell;
	int maxy = (g.state->rows - 1) * cell;
	int x = pt->x;
	if (cell > x) pt->x = cell;
	else if (maxx < x) pt->x = maxx;
	else pt->x = cell ? (x / cell) * cell : x;
	int y = pt->y;
	if (cell > y) pt->y = cell;
	else if (maxy < y) pt->y = maxy;
	else pt->y = cell ? (y / cell) * cell : y;
	ToScreenPoint(pt);
}

bool GridPanel::ClampHeldPiece(POINT *pt)   // 0x4e37a0 (partial row; read from the exe's instructions, as the source)
{
	Globals &g = G();
	POINT loc = *pt;
	int cell = g.state->cell;
	int mx = (g.state->cols - 2) * cell;
	int my = (g.state->rows - 2) * cell;
	ToLocalPoint(&loc);
	int ax = loc.x - cell / 2;
	int ay = loc.y - cell / 2;
	if (ax < 0) loc.x = 0;
	else if (mx < ax) loc.x = mx;
	else loc.x = cell ? (ax / cell + 1) * cell : ax;
	if (ay < 0) loc.y = 0;
	else if (my < ay) loc.y = my;
	else loc.y = cell ? (ay / cell + 1) * cell : ay;
	ToScreenPoint(&loc);
	bool ch = false;
	if (loc.x != pt->x) { pt->x = loc.x; ch = true; }
	if (loc.y != pt->y) { pt->y = loc.y; ch = true; }
	return ch;
}

void GridPanel::FlashRegion(bool hl)   // 0x4e3880
{
	Globals &g = G();
	OverlapObject *o = Live();
	if (!o || !g.state) return;
	RECT t = m_rc;
	m_parent->ToScreenRect(&t);
	Trace(std::string("flash ") + (hl ? "1" : "0"));
	o->m_work.BitBlt(t.left, t.top, t.right - t.left, t.bottom - t.top, &g.state->pictureSurf, 0, 0, hl ? kRopNotSrcCopy : kRopSrcCopy);
	InvalidateWnd(o->Wnd(), &t, false);
}

// ================================================================ CStackPanel (TU 102)
StackPanel::StackPanel(Panel *parent, const RECT *r)   // 0x4e3930
	: Panel(parent, r)
{
	m_fl |= 0x10;
	m_name = "stacks";
}

void StackPanel::Rebuild(int n)   // 0x4e3960
{
	std::unique_ptr<Panel> p;
	if (!m_kids.empty()) { p = std::move(m_kids.front()); m_kids.erase(m_kids.begin()); }
	GetRoot()->ReleaseCapturePanel();
	while (p) {
		p.reset();
		if (!m_kids.empty()) { p = std::move(m_kids.front()); m_kids.erase(m_kids.begin()); }
	}
	RECT rc;
	for (int i = 0; i < n; i++) {
		int y = i * 0x88 + 0xf;
		rc = RECT{0x38, y, 0xa0, y + 0x68};
		StackButton *w = new StackButton(this, &rc);
		AddChild(w);
		w->m_stack = i;
		w->m_name = "stack" + std::to_string(i);
	}
	for (int i = 0; i < n; i++) {
		int y = i * 0x88 + 0x27;
		rc = RECT{5, y, 0x21, y + 0x1c};
		AddChild(new CycleButton(this, &rc, i, false));
		m_kids.back()->m_name = "up" + std::to_string(i);
	}
	for (int i = 0; i < n; i++) {
		int y = i * 0x88 + 0x43;
		rc = RECT{5, y, 0x21, y + 0x1c};
		AddChild(new CycleButton(this, &rc, i, true));
		m_kids.back()->m_name = "down" + std::to_string(i);
	}
}

void StackPanel::RefreshStack(int n)   // 0x4e3bb0 (the n-th child: a stack button for n < the stack count)
{
	// (the exe walks n nodes; a walk that reaches the list's tail sentinel, n outside [0, count), invalidates nothing)
	if (n >= 0 && (size_t)n < m_kids.size()) m_kids[(size_t)n]->Invalidate(nullptr);
}

void StackPanel::RotateStack(int idx, bool down)   // 0x4e3c00
{
	Globals &g = G();
	IDeque *e = g.state ? g.state->GetStack(idx) : nullptr;
	if (e) {
		int d = e->cur - e->cnt;
		if (d < 0) d += e->size;
		if (d > 1) {
			SnapshotForUndo();
			if (down) e->PushBack(e->Pop());
			else e->Push(e->PopFront());
			g.state->AutoRemoveFromStack(idx);
			RefreshStack(idx);
		}
	}
	if (g.state) g.state->PlaySoundId(0x14b9);
}

POINT StackPanel::GetStackCentre(int n)   // 0x4e3c80
{
	POINT pt{0, 0};
	if (n < 0 || (size_t)n >= m_kids.size()) return pt;   // (the walk reached the list's tail: (0, 0))
	Panel *o = m_kids[(size_t)n].get();
	pt.x = (o->m_rc.right + o->m_rc.left) / 2;
	pt.y = (o->m_rc.bottom + o->m_rc.top) / 2;
	ToScreenPoint(&pt);
	return pt;
}

bool StackPanel::ContainsPoint(POINT pt)   // 0x4e3d10
{
	RECT t = m_rc;
	m_parent->ToScreenRect(&t);
	return PtInRect(&t, pt) != 0;
}

// ================================================================ CStackButton (TU 102)
StackButton::StackButton(Panel *parent, const RECT *r)   // 0x4e3d60
	: GameButton(parent, r)
{
	Globals &g = G();
	m_stack = 0;
	if (!g.shadows) {
		g.shadows.reset(new Surface);
		g.shadows->Load("shadows.bmp", Live() ? Live()->m_dirType : nullptr, 0, 0, 1);
	}
	if (!g.stackScratch) {
		g.stackScratch.reset(new Surface);
		g.stackScratch->Create(0xe1, 0xe1, 0x10);
	}
	m_fl |= 0x10;
}

StackButton::~StackButton()   // 0x4e3e90
{
	Globals &g = G();
	g.shadows.reset();
	g.stackScratch.reset();
}

void StackButton::Draw(Surface *dc, const RECT *clip)   // 0x4e3f30
{
	Globals &g = G();
	RECT r = *clip;
	ToLocalRect(&r);
	IDeque *q = g.state ? g.state->GetStack(m_stack) : nullptr;
	if (q && q->Count() != 0 && g.stackScratch) {
		RECT d{0, 0, 0x68, 0x68};
		CellSize sz = g.state->RenderPiece(g.stackScratch.get(), q->Top());
		int w = g.state->cell * sz.w;
		int h = g.state->cell * sz.h;
		d.left = (m_rc.right - m_rc.left - w) / 2;
		d.top = (m_rc.bottom - m_rc.top - h) / 2;
		d.right = w + d.left;
		d.bottom = h + d.top;
		RECT o;
		if (IntersectRect(&o, &d, &r)) {
			int sx = o.left - d.left;
			int sy = o.top - d.top;
			ToScreenRect(&o);
			dc->TransBlt(o.left, o.top, o.right, o.bottom, g.stackScratch.get(), sx, sy, 0xff00ff);
		}
	}
}

int StackButton::MouseMsg(MSG *m, POINT pt, char *f)   // 0x4e40a0
{
	Globals &g = G();
	GameButton::MouseMsg(m, pt, f);
	if (!m_down || !g.state) return 0;
	if (m->message == WM_LBUTTONDOWN) {
		Piece *s = g.state->HeldPiece();
		IDeque *q = g.state->GetStack(m_stack);
		if (s) {
			s->stack = m_stack;
			if (q) q->Push(s->id);
			g.state->SelectPiece(-1);
			g.state->PlaySoundId(0x14bf);
			if (Live()) Live()->AdvanceTutorial(2);
		} else if (q && q->Count()) {
			if (g.hintMode) {
				g.state->SelectPiece(q->Pop());
				g.state->AutoRemoveFromStack(m_stack);
				bool used = g.state->TryPlacePiece(1, 1, true);
				Trace(std::string("host afterhint ") + (used ? "1" : "0"));
				if (Live()) Live()->m_host->AfterHintUsed(used);
				g.hintMode = false;
				if (OverlapObject *o = Live()) {
					Trace("prompt");
					o->ShowPrompt("", POINT{200, 15}, 0x270);   // g_005ba3c8 (an empty text), g_005d1bc0
					o->RedrawAll();
					InvalidateWnd(o->m_hwndPuzzle, nullptr, false);
					UpdateWindow(o->m_hwndPuzzle);
				}
				g.grid->CheckSolved();
			} else {
				SnapshotForUndo();
				g.state->PlaySoundId(0x14bc);
				g.state->SelectPiece(q->Pop());
				g.state->AutoRemoveFromStack(m_stack);
			}
		}
		*f = 0;
		Invalidate(nullptr);
	} else if (m->message == WM_RBUTTONDOWN) {
		if (!g.state->HeldPiece()) {
			IDeque *q = g.state->GetStack(m_stack);
			if (q && q->Count()) {
				if (Piece *p = g.state->GetPiece(q->Top())) p->Rotate(m->wParam & 4 ? -1 : 1);
				g.state->PlaySoundId(0x14be);
				Invalidate(nullptr);
			}
		}
	}
	return 0;
}

// ================================================================ CCycleButton (TU 102)
CycleButton::CycleButton(Panel *parent, const RECT *r, int stack, bool down)   // 0x4e4320
	: GameButton(parent, r), m_stack(stack), m_down2(down)
{
	Globals &g = G();
	if (!g.buttons) {
		g.buttons.reset(new Surface);
		g.buttons->Load("buttons.bmp", Live() ? Live()->m_dirType : nullptr, 0, 0, 1);
		g.buttons->SetBitDepth(0x10);
	}
}

CycleButton::~CycleButton()   // 0x4e4420
{
	G().buttons.reset();
}

void CycleButton::Draw(Surface *dc, const RECT *clip)   // 0x4e4490
{
	Globals &g = G();
	int sx = m_down2 ? 0x1c : 0;
	if ((m_fl & 8) == 8) sx += IsPressed() ? 0x70 : 0x38;
	RECT d{0, 0, 0x1c, 0x1c};
	RECT r = *clip;
	ToLocalRect(&r);
	RECT o;
	if (IntersectRect(&o, &d, &r) && g.buttons) {
		d.left = o.left;
		d.top = o.top;
		ToScreenRect(&o);
		dc->TransBlt(o.left, o.top, o.right, o.bottom, g.buttons.get(), d.left + sx, d.top, 0xff0000);
	}
}

bool CycleButton::LoseCapture(Panel *p)   // 0x4e4590
{
	if (p != this) m_pressed = 0;
	return Panel::LoseCapture(p);
}

void CycleButton::SetValueAndRefresh(int x, int y, bool down)   // 0x4e45b0
{
	GameButton::SetValueAndRefresh(x, y, down);
	if (down && G().stacks) G().stacks->RotateStack(m_stack, m_down2);
}

} // namespace over
} // namespace pb
