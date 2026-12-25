// ui_objects.cpp -- pb/ui.h: the screen objects of screen.dat: CScreenObject (TU 121), CText (TU 115), CHotSpot (TU 117),
// CBitmap (TU 119), CButton (TU 118), CListBox (TU 120), CEditBox (TU 125). Sources: src_tu/ (read only); each member names
// the original's address; "PORT:" marks deviations.
#include "pb/ui.h"
#include "pb/evlog.h"
#include "pb/wide_frames.h"

#include <algorithm>
#include <cstring>

namespace pb {

using namespace pbwin;

namespace {

HWND ScreenWnd(int screenId)
{
	CScreen *s = FW().Scr(screenId);
	return s ? s->Hwnd() : nullptr;
}

int RcW(const RECT &r) { return r.right - r.left; }
int RcH(const RECT &r) { return r.bottom - r.top; }

// a record name field: a file name, or u32 0x80000000 | bitmap object id (that bitmap's file name); "" = none
std::string NameOf(const uint8_t *field, size_t n, bool *skip = nullptr)
{
	uint32_t v = (uint32_t)field[0] | (uint32_t)field[1] << 8 | (uint32_t)field[2] << 16 | (uint32_t)field[3] << 24;
	if (skip) *skip = false;
	if (v & 0x80000000u) {
		CScreenObject *o = FW().Obj(v & 0x7fffffffu);
		if (o && o->Type() == 2) return static_cast<CBitmap *>(o)->m_nameStr;
		return std::string();   // PORT: the original's dynamic_cast result was used unchecked
	}
	return std::string((const char *)field, strnlen((const char *)field, n));
}

// the mask file of a face: an 'a' behind the base name (the first '.'), or appended when there is no dot
std::string MaskName(const std::string &s)
{
	size_t dot = s.find('.');
	if (dot == std::string::npos) return s + "a";
	return s.substr(0, dot) + "a" + s.substr(dot);
}

void ReleaseHBitmap(Surface &s)   // 0x481fe0: a DIB section's pixels become a heap block (the rows keep their order)
{
	if (s.HasPixels()) s.Data().dib = false;
}

} // namespace

// ================================================================ CScreenObject (TU 121)
CScreenObject::CScreenObject(int id, RECT rc, int)   // 0x5070b0
	: m_nId(id), m_rc(rc)
{
}

bool CScreenObject::Load(RecordReader &r)   // 0x507240: id + RECT
{
	uint32_t id = 0;
	if (!r.U32(id)) return false;
	m_nId = (int)id;
	return r.I32(m_rc.left) && r.I32(m_rc.top) && r.I32(m_rc.right) && r.I32(m_rc.bottom);
}

bool CScreenObject::Init(int screenId, const Surface &bmp)   // 0x5071e0
{
	m_nScreenId = screenId;
	m24 = bmp;
	m_bShown = true;
	return true;
}

bool CScreenObject::Exit()   // 0x507200
{
	m_nScreenId = 0;
	m_bShown = false;
	return true;
}

bool CScreenObject::HitTest(const POINT &pt) { return PtInRect(GetRect(), pt); }   // 0x423bc0

LRESULT CScreenObject::HandleMsg(HWND h, UINT msg, WPARAM wp, LPARAM lp, bool def)   // 0x423c00
{
	return def ? DefWindowProcA(h, msg, wp, lp) : 0;
}

void CScreenObject::SetRect(const RECT &r)   // 0x507120
{
	if (m_bShown) InvalidateRect(ScreenWnd(m_nScreenId), &m_rc, 0);
	m_rc = r;
	if (m_bShown) InvalidateRect(ScreenWnd(m_nScreenId), &m_rc, 0);
}

// ================================================================ CText (TU 115)
CText::CText(int id, RECT rc, const TextStyle &st, const std::string &text, int f)   // 0x4fe660
	: CScreenObject(id, rc, f), style(st), s64(text)
{
	style.textId = 0;
}

CText::~CText()
{
	if (f60) DeleteObject(f60);   // PORT: the original kept the font when destroyed while shown
}

bool CText::Load(RecordReader &r)   // 0x4fe7b0
{
	if (!CScreenObject::Load(r)) return false;
	uint32_t a = 0, b = 0, c = 0, d = 0, e = 0;
	if (!(r.U32(a) && r.U32(b) && r.U32(c) && r.U32(d) && r.U32(e) && r.Bytes(style.face, sizeof style.face))) return false;
	style.textId = a;
	style.fontHeight = (int32_t)b;
	style.align = c;
	style.f3c = d;
	style.color = e;
	return true;
}

bool CText::SetText(const std::string &s)   // 0x4fe800
{
	s64 = s;
	if (m_bShown && m_nScreenId != -1) InvalidateRect(ScreenWnd(m_nScreenId), &m_rc, 0);
	return true;
}

bool CText::SetFont(HFONT o)   // 0x4fe870
{
	if (f60) DeleteObject(f60);
	f60 = o;
	if (m_nScreenId != -1) InvalidateRect(ScreenWnd(m_nScreenId), &m_rc, 0);
	return true;
}

void CText::MouseEnter(const POINT &) { StatusBarSetText(s68); }   // 0x4fe8e0

bool CText::Init(int screenId, const Surface &bmp)   // 0x4fe8f0
{
	CScreenObject::Init(screenId, bmp);
	if (style.textId) s64 = LangString(style.textId);
	if (f60) DeleteObject(f60);   // PORT: a second Init without Exit leaked the font
	// ORIGINAL QUIRK kept: the record's face name is ignored; the language's face (string 0x1f) is used
	f60 = MakeFontFromStrings(0x1f, 0x20, 0x23, 0x24, -style.fontHeight);
	if (!m_rc.bottom) Place(const_cast<Surface *>(&bmp), m_rc.left, m_rc.top, false);
	InvalidateRect(ScreenWnd(m_nScreenId), &m_rc, 0);
	s68 = StatusString((uint32_t)m_nId);
	return true;
}

bool CText::Exit()   // 0x4fe9c0
{
	DeleteObject(f60);
	f60 = nullptr;
	InvalidateRect(ScreenWnd(m_nScreenId), &m_rc, 0);
	return true;
}

bool CText::Draw(const PAINTSTRUCT &ps)   // 0x4fea20 (the whole line is drawn when any part of it is in rcPaint)
{
	if (!m_bShown) return true;
	RECT r;
	const RECT all = m_edge ? m_edge->Around(m_rc) : m_rc;
	if (!IntersectRect(&r, &all, &ps.rcPaint)) return true;
	if (m_edge && style.align >= 0 && style.align <= 2)
		m_edge->Draw(m24, f60, s64, style.align == 0 ? 0x18u : style.align == 1 ? 0x1au : 0x1eu, style.align == 0 ? m_rc.left : style.align == 1 ? m_rc.right : RcW(m_rc) / 2 + m_rc.left, m_rc.bottom - 5, ps.rcPaint);
	HDC dc = CreateSurfaceDC(m24);
	int x = 0, y = 0;
	switch (style.align) {
	case 0: SetTextAlign(dc, 0x18); x = m_rc.left; y = m_rc.bottom - 5; break;
	case 1: SetTextAlign(dc, 0x1a); x = m_rc.right; y = m_rc.bottom - 5; break;
	case 2: SetTextAlign(dc, 0x1e); x = RcW(m_rc) / 2 + m_rc.left; y = m_rc.bottom - 5; break;
	default: break;   // ORIGINAL: x / y uninitialised for other alignments (no shipped record has one); PORT: (0, 0)
	}
	SetTextColor(dc, style.color);
	SetBkColor(dc, 0);
	SetBkMode(dc, TRANSPARENT);
	HGDIOBJ old = SelectObject(dc, (HGDIOBJ)f60);
	const size_t cut = m_lineStep ? s64.find('\n') : std::string::npos;   // PORT (UIX4)
	if (cut != std::string::npos) {
		TextOutA(dc, x, y - m_lineStep, s64.data(), (int)cut);
		TextOutA(dc, x, y, s64.data() + cut + 1, (int)(s64.size() - cut - 1));
	} else
	TextOutA(dc, x, y, s64.data(), (int)s64.size());
	SelectObject(dc, old);
	DeleteDC(dc);
	return true;
}

void CText::Place(Surface *surf, int left, int top, bool inval)   // 0x4feb40
{
	m_rc.left = left;
	m_rc.top = top;
	SIZE sz;
	if (surf && surf->HasPixels()) {
		HDC dc = CreateSurfaceDC(*surf);
		HGDIOBJ old = SelectObject(dc, (HGDIOBJ)f60);
		GetTextExtentPoint32A(dc, s64.data(), (int)s64.size(), &sz);
		SelectObject(dc, old);
		DeleteDC(dc);
		switch (style.align) {
		case 0: m_rc.top -= sz.cy; break;
		case 1: m_rc.left -= sz.cx; m_rc.top -= sz.cy; break;
		case 2: m_rc.left -= sz.cx >> 1; m_rc.top -= sz.cy >> 1; break;
		}
		m_rc.right = m_rc.left + sz.cx;
		m_rc.bottom = m_rc.top + sz.cy;
	}
	m_rc.bottom += 5;
	if (inval && m_bShown && m_nScreenId != -1) InvalidateRect(ScreenWnd(m_nScreenId), &m_rc, 0);
}

// ================================================================ CHotSpot (TU 117)
bool CHotSpot::Load(RecordReader &r)   // 0x4ff280
{
	if (!CScreenObject::Load(r)) return false;
	return r.I32(f30) && r.I32(f34);
}

bool CHotSpot::Init(int screenId, const Surface &bmp)   // 0x4ff2d0
{
	CScreenObject::Init(screenId, bmp);
	s38 = StatusString((uint32_t)m_nId);
	return true;
}

void CHotSpot::MouseEnter(const POINT &) { StatusBarSetText(s38); }   // 0x4ff300

// Exit 0x4ff310 calls 0x5074a0(id, 0): the tooltip removal of TU 122 (dead: no tooltip window exists, AS 5.1)
bool CHotSpot::Exit() { return true; }

LRESULT CHotSpot::HandleMsg(HWND h, UINT msg, WPARAM w, LPARAM l, bool d)   // 0x4ff320
{
	POINT pt;
	switch (msg) {
	case WM_KEYDOWN:
		if (w == VK_RETURN || w == VK_SPACE) Fire();
		break;
	case WM_LBUTTONDOWN:
		pt.x = LOWORD(l); pt.y = HIWORD(l);
		if (PtInRect(&m_rc, pt)) f40 = true;
		break;
	case WM_LBUTTONUP:
		if (!f40) {
			if (d) return DefWindowProcA(h, msg, w, l);
		} else {
			pt.x = LOWORD(l); pt.y = HIWORD(l);
			f40 = false;
			if (PtInRect(&m_rc, pt)) Fire();
		}
		return 0;
	}
	return DefWindowProcA(h, msg, w, l);
}

void CHotSpot::Fire()   // 0x4ff3f0 (PORT: a command id without handler is skipped, the original called address 0)
{
	if (evlog::On()) evlog::Emit("fire", 0x4ff3f0, std::to_string(m_nId) + " " + std::to_string(f3c) + " 0");
	if (f3c != 0) RunCommand(f3c, m_nId);
}

// ================================================================ CBitmap (TU 119)
CBitmap::~CBitmap() { FreeResources(); }

bool CBitmap::Load(RecordReader &r)   // 0x5037e0
{
	if (!CScreenObject::Load(r)) return false;
	return r.Bytes(m_name, sizeof m_name);
}

void CBitmap::LoadResources()   // 0x503ad0
{
	if (!m_image.HasPixels()) {
		std::string n(m_name, strnlen(m_name, sizeof m_name));
		m_image.Load(n, f20 ? f20 : FW().ScreensDir(), 0, 0, 0);
		if (m_image.HasPixels()) {
			if (!m_image.LoadMask("mask" + n, FW().ScreensDir(), 0, 0)) {
				m_image.BuildMask(0xff0000);
				// PORT: SaveMaskCache (a "mask<name>.rim" written through the mount table) is skipped: a cache only
			}
		}
		if (m_image.HasPixels()) {
			m_image.SetBitDepth(16);
			ReleaseHBitmap(m_image);
		}
	}
	f2c = true;
}

void CBitmap::FreeResources() { m_image.Destroy(); f2c = false; }   // 0x503c50

bool CBitmap::Init(int screenId, const Surface &bmp)   // 0x503c70
{
	CScreenObject::Init(screenId, bmp);
	m_nameStr.assign(m_name, strnlen(m_name, sizeof m_name));
	if (!f2c) {
		LoadResources();
		f2c = false;
	}
	if (!m_rc.right) m_rc.right = m_image.Width() + m_rc.left;
	if (!m_rc.bottom) m_rc.bottom = m_image.Height() + m_rc.top;
	m_status = StatusString((uint32_t)m_nId);
	InvalidateRect(ScreenWnd(m_nScreenId), &m_rc, 0);
	return true;
}

bool CBitmap::Exit()   // 0x503d30
{
	if (!f2c) FreeResources();
	InvalidateRect(ScreenWnd(m_nScreenId), &m_rc, 0);
	return true;
}

bool CBitmap::Draw(const PAINTSTRUCT &ps)   // 0x503d90 (equivalent row): the part of rcPaint, from the image's offset
{
	if (!m_bShown) return true;
	RECT t;
	if (!IntersectRect(&t, &m_rc, &ps.rcPaint)) return true;
	RECT r = ps.rcPaint;
	m24.BitBlt(r.left, r.top, RcW(r), RcH(r), &m_image, r.left - m_rc.left, r.top - m_rc.top, kRopSrcCopy);
	return true;
}

void AddShown(ShownPictures &o, const Surface &s, const RECT &src, int x, int y, bool button, bool mask)   // PORT (HDG1)
{
	if (!s.HasPixels() || src.left < 0 || src.top < 0 || src.right > s.Width() || src.bottom > s.Height() || src.right <= src.left || src.bottom <= src.top) return;
	ShownPicture p;
	p.s = &s;
	p.src = src;
	p.x = x;
	p.y = y;
	p.clip = RECT{x, y, x + src.right - src.left, y + src.bottom - src.top};
	p.button = button;
	p.mask = mask;
	o.push_back(p);
}
void AddShown(ShownPictures &o, const Surface &s, int x, int y) { AddShown(o, s, RECT{0, 0, s.Width(), s.Height()}, x, y, false, false); }

void CBitmap::Shown(ShownPictures &o) const { if (m_bShown) AddShown(o, m_image, m_rc.left, m_rc.top); }

void CBitmap::MouseEnter(const POINT &) { StatusBarSetText(m_status); }   // 0x503e50

LRESULT CBitmap::HandleMsg(HWND h, UINT msg, WPARAM w, LPARAM l, bool d)   // 0x503e60
{
	POINT pt;
	switch (msg) {
	case WM_KEYDOWN:
		if (w == VK_RETURN || w == VK_SPACE) Fire();
		break;
	case WM_LBUTTONDOWN:
		pt.x = LOWORD(l); pt.y = HIWORD(l);
		if (PtInRect(&m_rc, pt)) m_pressed = true;
		break;
	case WM_LBUTTONUP:
		if (!m_pressed) {
			if (d) return DefWindowProcA(h, msg, w, l);
		} else {
			pt.x = LOWORD(l); pt.y = HIWORD(l);
			m_pressed = false;
			if (PtInRect(&m_rc, pt)) Fire();
		}
		return 0;
	}
	return DefWindowProcA(h, msg, w, l);
}

void CBitmap::Fire()
{
	if (m_command != 0) {
		Music_PlaySound(0x15);
		RunCommand(m_command, m_nId);
	}
}

// ================================================================ CButton (TU 118)
CButton::CButton() = default;   // the inline constructor: font 0, sound 1, caption shown, colour 0x245bcc (record buttons)

CButton::~CButton() { FreeResources(); if (m_font) DeleteObject(m_font); }

bool CButton::Load(RecordReader &r)   // 0x502df0: base record, ButtonDef (0xf0 bytes), mode
{
	if (!CScreenObject::Load(r)) return false;
	bool ok = r.U32(m_def.labelId) && r.U32(m_def.f124) && r.Bytes(m_def.faces, sizeof m_def.faces);
	for (int i = 0; ok && i < 15; i++) ok = r.U32(m_def.group[i]);
	ok = ok && r.U32(m_def.cmd) && r.U32(m_def.arg);
	for (int i = 0; ok && i < 6; i++) ok = r.U32(m_def.extra[i]);
	return ok && r.U32(m_mode);
}

void CButton::LoadResources()   // 0x502330
{
	std::string s2;
	for (int i = 0; i < 5; i++) {
		if (m_face[i].HasPixels()) continue;
		std::string s = NameOf(m_def.faces[i], 0x1c);
		if (!s.empty()) {
			Directory *dir = f20 ? f20 : FW().ScreensDir();
			m_face[i].Load(s, dir, 0, 0, 0);
			s2 = s;
			m_mask[i].Load(MaskName(s), dir, 0, 0, 0);
			if (m_mask[i].HasPixels()) ReleaseHBitmap(m_mask[i]);
		}
		if (m_face[i].HasPixels() && !m_mask[i].HasPixels()) {
			if (!m_face[i].LoadMask("mask" + s2, FW().ScreensDir(), 0, 0)) {
				m_face[i].BuildMask(0xff0000);
				// PORT: SaveMaskCache 0x502c... (mask<name>.rim through the mounts) is skipped: a cache only
			}
		}
		if (m_face[i].HasPixels()) {
			m_face[i].SetBitDepth(16);
			ReleaseHBitmap(m_face[i]);
		}
	}
	f2c = true;
}

void CButton::FreeResources()   // 0x502680
{
	for (int i = 0; i < 5; i++) {
		m_face[i].Destroy();
		m_mask[i].Destroy();
		m_pieces[i].clear();
	}
	m_disc = m_discMask = Surface();
	bmp.Destroy();
	f2c = false;
}

bool CButton::Init(int screenId, const Surface &surf)   // 0x5026c0
{
	ScreenFramework &f = FW();
	CScreenObject::Init(screenId, surf);
	m_bAnimating = false;
	if (!f.labelRef14) f.labelFont14 = MakeFontFromStrings(0x1f, 0x22, 0x23, 0x24, -14);
	f.labelRef14++;
	if (!f.labelRef16) f.labelFont16 = MakeFontFromStrings(0x1f, 0x22, 0x23, 0x24, -16);
	f.labelRef16++;
	m_bHover = false;
	m_bTracking = false;
	m_bPressedLook = false;
	if (m_def.labelId) {
		m_label = LangString(m_def.labelId);
		m_caption.clear();
	} else {
		m_caption = LangString((uint32_t)m_nId);
		m_label.clear();
	}
	m_status = StatusString((uint32_t)m_nId);
	if (!f2c) {
		LoadResources();
		f2c = false;
	}
	if (!m_rc.right) {
		if (!m_face[1].HasPixels()) {
			m_rc.right = (int)((unsigned)m_face[0].Width() >> 2) + m_rc.left;
			m_nStripW = (int)((unsigned)m_face[0].Width() >> 2);
		} else {
			m_rc.right = m_rc.left + m_face[0].Width();
		}
	}
	if (!m_rc.bottom) m_rc.bottom = m_rc.top + m_face[0].Height();
	txt.x = RcW(m_rc) >> 1;
	SIZE sz;
	txt.y = (RcH(m_rc) >> 1) + 1;
	m_pressOff = POINT{1, 1};
	if (!m_caption.empty()) {
		HDC dc = CreateSurfaceDC(surf);
		HGDIOBJ old = SelectObject(dc, (HGDIOBJ)f.labelFont14);
		GetTextExtentPoint32A(dc, m_caption.data(), (int)m_caption.size(), &sz);
		SelectObject(dc, old);
		DeleteDC(dc);
	} else {
		sz.cx = 0;
	}
	m_rcFace = m_rc;
	m_rcFace.bottom += 0x11;
	m_rcHover = RECT{0, 0, sz.cx + 6, sz.cy + 3};
	if (sz.cx > RcW(m_rc)) {
		sz.cx = (sz.cx - RcW(m_rc)) / 2;
		m_rcFace.left += -3 - sz.cx;
		m_rcFace.right += sz.cx + 3;
	}
	m_pos.x = RcW(m_rc) >> 1;
	m_pos.y = m_rc.bottom - m_rc.top + 10;
	Invalidate();
	return true;
}

bool CButton::Exit()   // 0x502bd0
{
	ScreenFramework &f = FW();
	if (m_bHover) StatusBarSetText("");
	if (!f2c) FreeResources();
	Invalidate();
	if (--f.labelRef14 == 0) { DeleteObject(f.labelFont14); f.labelFont14 = nullptr; }
	if (--f.labelRef16 == 0) { DeleteObject(f.labelFont16); f.labelFont16 = nullptr; }
	if (m_font) { DeleteObject(m_font); m_font = nullptr; }
	StopInAnim();
	StopOutAnim();
	m_bShown = false;
	return true;
}

void CButton::Invalidate()   // inline Invalidate / InvalidateB / 0x401cf0
{
	HWND h = ScreenWnd(m_nScreenId);
	InvalidateRect(h, &m_rcFace, 0);
	if (m_bHover2) {
		int w = RcW(m_rcHover), hh = RcH(m_rcHover);
		RECT r{m_rcHover.left + m_off.x - w, m_rcHover.top + m_off.y - hh, m_rcHover.right + m_off.x - w,
			m_rcHover.bottom + m_off.y - hh};
		InvalidateRect(h, &r, 0);
	}
}

void CButton::SetHover(bool h)   // 0x4ff660 (EVT2: with the strips)
{
	if (m_bShown && f2da != h) {
		if (!h) {
			if (m_animOut.img.HasPixels()) {
				m_nAnimDir = -1;
				m_animOut.SetFrame(1);
				m_animOut.SetFrameRate((float)m_outRate);
				m_animOut.ResetClock();
				m_bAnimating = true;
			}
		} else {
			if (m_animIn.img.HasPixels()) {
				m_nAnimDir = 1;
				m_animIn.SetFrame(1);
				m_animIn.SetFrameRate((float)m_inRate);
				m_animIn.ResetClock();
				m_bAnimating = true;
			}
		}
	}
	f2da = h;
	if (m_bShown) Invalidate();
}

void CButton::SetupInAnim(const std::string &name, int frames, int w, double rate, bool key)   // 0x5011b0
{
	m_animIn.LoadStrip(name, frames, w, FW().ScreensDir(), key ? 0xff0000 : 0);
	m_inRate = rate;
	m_nInFrames = frames;
	m_animIn.SetPosition((float)m_rc.left, (float)m_rc.top);
	m_animIn.SetVelocity(0, 0);
	m_animIn.SetFirstFrame(0);
	m_animIn.SetLastFrame(frames - 1);
	m_animIn.loop = false;
}

void CButton::StopInAnim()   // 0x501240
{
	m_animIn.Unload();
	m_bAnimating = false;
}

void CButton::SetupOutAnim(const std::string &name, int frames, int w, double rate, bool key)   // 0x501260
{
	m_animOut.LoadStrip(name, frames, w, FW().ScreensDir(), key ? 0xff0000 : 0);
	m_outRate = rate;
	m_nOutFrames = frames;
	m_animOut.SetPosition((float)m_rc.left, (float)m_rc.top);
	m_animOut.SetVelocity(0, 0);
	m_animOut.SetFirstFrame(0);
	m_animOut.SetLastFrame(frames - 1);
	m_animOut.loop = false;
}

void CButton::StopOutAnim()   // 0x5012f0
{
	m_animOut.Unload();
	m_bAnimating = false;
}

void CButton::SetRect(const RECT &p)   // 0x4ff820
{
	RECT n = p;
	if (!n.right) n.right = RcW(m_rc) + n.left;
	if (!n.bottom) n.bottom = RcH(m_rc) + n.top;
	RECT d{m_rcFace.left - m_rc.left, m_rcFace.top - m_rc.top, m_rcFace.right - m_rc.right, m_rcFace.bottom - m_rc.bottom};
	if (m_bShown) Invalidate();
	m_rc = n;
	m_rcFace = RECT{m_rc.left + d.left, m_rc.top + d.top, m_rc.right + d.right, m_rc.bottom + d.bottom};
	if (m_bShown) Invalidate();
}

void CButton::CreateDisabled()   // 0x4ffe10: an 8-bit alpha map, half strength where the face is opaque
{
	unsigned w = (unsigned)m_face[0].Width(), h = (unsigned)m_face[0].Height();
	for (int i = 1; i < 5; i++)
		if (m_face[i].HasPixels()) {
			w = std::max(w, (unsigned)m_face[i].Width());
			h = std::max(h, (unsigned)m_face[i].Height());
		}
	if (w == 0 || h == 0) return;
	bmp.Create((int)w, (int)h, 8);
	bmp.SetGrayPalette();
	bmp.Clear(0x808080);
	Surface *mask = m_face[0].Mask();
	auto put = [&](unsigned x, unsigned y, unsigned v) {
		if (uint8_t *p = bmp.PixelAddr((int)x, (int)y)) *p = (uint8_t)v;
	};
	if (mask) {
		for (unsigned x = 0; x < (unsigned)m_face[0].Width(); x++)
			for (unsigned y = 0; y < (unsigned)m_face[0].Height(); y++)
				put(x, y, mask->RawPixel(x, (int)y) ? 0 : 0x80);
	} else if (m_mask[0].HasPixels()) {   // PORT: without either map the original read a null surface
		for (unsigned x = 0; x < (unsigned)m_face[0].Width(); x++)
			for (unsigned y = 0; y < (unsigned)m_face[0].Height(); y++)
				put(x, y, (uint8_t)((char)(m_mask[0].RawPixel(x, (int)y) >> 1)));
	}
}

void CButton::Disable()   // inline (RefreshSlots' Disable)
{
	f2dd = true;
	if (m_bShown) {
		if (!bmp.HasPixels()) CreateDisabled();
		Invalidate();
	}
}

void CButton::Enable()
{
	f2dd = false;
	if (m_bShown) Invalidate();
}

void CButton::SetLabelFont(int h)   // SetLabelFont
{
	if (m_font) DeleteObject(m_font);
	m_font = MakeFontFromStrings(0x1f, 0x22, 0x23, 0x24, -h);
}

void CButton::SetStatusTextId(unsigned id) { m_status = StatusString(id); }   // 0x4ff640

void CButton::LoadFaces(const char names[5][0x1c])   // 0x501a50
{
	FreeResources();
	for (int i = 0; i < 5; i++) {
		std::memcpy(m_def.faces[i], names[i], 0x1c);
		std::string s = NameOf((const uint8_t *)names[i], 0x1c), s2;
		Directory *dir = f20 ? f20 : FW().ScreensDir();
		if (!s.empty()) {
			m_face[i].Load(s, dir, 0, 0, 1);
			s2 = s;
			m_mask[i].Load(MaskName(s), dir, 0, 0, 1);
		}
		if (m_face[i].HasPixels() && !m_mask[i].HasPixels()) {
			if (!m_face[i].LoadMask("mask" + s2, FW().ScreensDir(), 0, 0)) m_face[i].BuildMask(0xff0000);
			// PORT: SaveMaskCache (a "mask<name>.rim" written through the mounts) is skipped: a cache only
		}
		if (m_face[i].HasPixels()) m_face[i].SetBitDepth(16);
	}
	if (m_rc.right == 0) {
		if (!m_face[1].HasPixels()) {
			m_rc.right = (int)((unsigned)m_face[0].Width() >> 2) + m_rc.left;
			m_nStripW = (int)((unsigned)m_face[0].Width() >> 2);
		} else {
			m_rc.right = m_rc.left + m_face[0].Width();
		}
	}
	if (m_rc.bottom == 0) m_rc.bottom = m_rc.top + m_face[0].Height();
	m_bMaskOnly = false;
	f2c = true;   // PORT: the faces are loaded (the next LoadResources keeps them)
	if (m_bShown) Invalidate();
}

void CButton::SetImage(const char *name)   // 0x501ee0
{
	std::string s = NameOf((const uint8_t *)name, 0x1c);
	if (s.empty()) return;
	for (int i = 0; i < 5; i++) {
		m_mask[i].Destroy();
		if (m_face[i].HasPixels() && m_face[i].HasMask()) m_face[i].DropMask();
	}
	bmp.Destroy();
	m_mask[0].Load(s, f20 ? f20 : FW().ScreensDir(), 0, 0, 1);
	if (m_mask[0].HasPixels() && m_mask[0].Depth() != 8) {
		Surface t;
		if (t.Create(m_mask[0].Width(), m_mask[0].Height(), 8)) {
			t.SetGrayPalette();
			t.BitBlt(0, 0, m_mask[0].Width(), m_mask[0].Height(), &m_mask[0], 0, 0, kRopSrcCopy);
			m_mask[0] = t;
		}
	}
	m_bMaskOnly = true;
	if (m_bShown) Invalidate();
}

bool CBitmap::SetImage(const std::string &name, Directory *src)   // 0x503970
{
	m_nameStr = name;
	if (src) f20 = src;
	m_image.Load(m_nameStr, f20 ? f20 : FW().ScreensDir(), 0, 0, 1);
	if (!m_image.HasPixels()) return false;
	if (!m_image.LoadMask("mask" + m_nameStr, FW().ScreensDir(), 0, 0)) m_image.BuildMask(0xff0000);   // (the mask cache: PORT, skipped)
	m_image.SetBitDepth(16);
	if (CScreen *s = FW().Scr(m_nScreenId)) InvalidateRect(s->m_hWnd, &m_rc, 0);
	return true;
}

void CBitmap::SetStatusTextId(unsigned id) { m_status = StatusString(id); }   // 0x503830

void CButton::SetText(const std::string &s)   // 0x502e70
{
	SIZE sz;
	m_caption = s;
	m_rcFace = m_rc;
	if (!m_caption.empty()) {
		HDC dc = CreateSurfaceDC(m24);
		HGDIOBJ old = SelectObject(dc, (HGDIOBJ)FW().labelFont14);
		GetTextExtentPoint32A(dc, m_caption.data(), (int)m_caption.size(), &sz);
		SelectObject(dc, old);
		DeleteDC(dc);
		m_rcFace.bottom += m_pos.y + 14;
		if (sz.cx > RcW(m_rc)) {
			sz.cx = (sz.cx - RcW(m_rc)) / 2;
			m_rcFace.left += -3 - sz.cx;
			m_rcFace.right += sz.cx + 3;
		}
	}
	if (m_bShown) Invalidate();
}

void CButton::Fire()   // 0x500150
{
	if (evlog::On()) {   // the arg only for the commands that read it (3, 8, 9, 10, 15); else the exe's can be uninitialised
		uint32_t c = m_def.cmd;
		bool a = c == 3 || c == 8 || c == 9 || c == 10 || c == 15;
		evlog::Emit("fire", 0x500150, std::to_string(m_nId) + " " + std::to_string(c) + " " + (a ? std::to_string(m_def.arg) : std::string("-")));
	}
	if (f2dd) return;
	if (m_bSound) Music_PlaySound(0x15);
	HWND h = ScreenWnd(m_nScreenId);
	switch (m_mode) {
	case 1:
		switch (m_def.cmd) {
		case 3: GotoScreen((int)m_def.arg, true, 0); return;
		case 8:
		case 9: FW().log.push_back("help topic " + std::to_string(m_def.arg)); return;   // PORT: MediaView help (D-help)
		case 2: PostMessageA(h, PB_WM_QUICKHELP, 0, 0); return;
		case 10: RunCommand(m_def.arg, m_nId); return;
		case 12: GoBack(1); return;
		case 1:
			if (!ConfirmQuit()) return;
			PostMessageA(h, WM_CLOSE, 0, 0);
			return;
		case 15: PostMessageA(h, PB_WM_ENDMODAL, m_def.arg, 0); return;
		case 14: PostMessageA(h, PB_WM_PUZZLE_BUTTON, (WPARAM)m_nId, 0); return;
		}
		return;
	case 2:
		f2da = !f2da;
		Invalidate();
		if (m_def.cmd != 10) {
			if (m_def.cmd == 14) PostMessageA(h, PB_WM_PUZZLE_TOGGLE, (WPARAM)m_nId, f2da ? 1 : 0);
		} else {
			RunCommand(m_def.arg, m_nId);
		}
		return;
	case 3:
		if (f2da) return;
		m_bHover = false;
		f2da = true;
		if (m_animIn.img.HasPixels()) {   // EVT2: the in strip (0x500150 case 3)
			m_nAnimDir = 1;
			m_animIn.SetFrame(1);
			m_animIn.SetFrameRate((float)m_inRate);
			m_animIn.ResetClock();
			m_bAnimating = true;
		}
		for (int i = 0; i < 15; i++) {
			unsigned id = m_def.group[i];
			if (id == 0) break;
			if ((int)id != m_nId) {
				CScreenObject *o = FW().Obj(id);
				if (o && o->Type() == 1) static_cast<CButton *>(o)->SetHover(false);
			}
		}
		Invalidate();
		if (m_def.cmd != 10) {
			if (m_def.cmd == 14) PostMessageA(h, PB_WM_PUZZLE_TOGGLE, (WPARAM)m_nId, f2da ? 1 : 0);
		} else {
			RunCommand(m_def.arg, m_nId);
		}
		return;
	}
}

LRESULT CButton::HandleMsg(HWND h, UINT msg, WPARAM wp, LPARAM lp, bool def)   // 0x500880
{
	POINT pt;
	CScreen *s = FW().Scr(m_nScreenId);
	HWND sw = s ? s->Hwnd() : nullptr;
	switch (msg) {
	case WM_LBUTTONDOWN:
		if (!f2dd) {
			pt.x = LOWORD(lp);
			pt.y = HIWORD(lp);
			if (s) s->SetFocusObject(m_nId);
			if (PtInRect(&m_rc, pt)) {
				if (s) s->Capture(m_nId);
				m_bPressedLook = true;
				m_bTracking = true;
				Invalidate();
				UpdateWindow(sw);
			}
		}
		break;
	case WM_LBUTTONUP:
		if (!m_bTracking) return def ? DefWindowProcA(h, msg, wp, lp) : 0;
		pt.x = LOWORD(lp);
		pt.y = HIWORD(lp);
		m_bPressedLook = false;
		m_bTracking = false;
		if (s) s->Capture(0);
		Invalidate();
		if (PtInRect(&m_rc, pt)) Fire();
		UpdateWindow(sw);
		return 0;
	case WM_MOUSEMOVE:
		pt.x = LOWORD(lp);
		pt.y = HIWORD(lp);
		if (!m_bTracking) break;
		if (PtInRect(&m_rc, pt)) {
			if (m_bPressedLook) break;
			m_bPressedLook = true;
		} else {
			if (!m_bPressedLook) break;
			m_bPressedLook = false;
		}
		Invalidate();
		UpdateWindow(sw);
		break;
	case WM_KEYDOWN:
		if ((wp == VK_RETURN || wp == VK_SPACE) && !f2dd) Fire();
		break;
	}
	return DefWindowProcA(h, msg, wp, lp);
}

void CButton::MouseEnter(const POINT &)   // 0x500e70
{
	if (m_mode == 3 && f2da) return;
	if (m_bHover) return;
	CScreen *s = FW().Scr(m_nScreenId);
	if (s && !s->m_busy && m_bSound) Music_PlaySound(0x14);
	// PORT (UIX4): a screen or box that opens gives its first button the focus. In the wide view that says nothing: the pointer is not there, a finger's has gone
	// away, and "Menu items: ..." stayed on the plate until another button was pressed
	StatusBarSetText(g_wideScreens && FW().opening ? std::string() : m_status);
	m_bHover = true;
	Invalidate();
	UpdateWindow(s ? s->Hwnd() : nullptr);
}

void CButton::MouseLeave(const POINT &)   // 0x501060 (equivalent row)
{
	if (!m_bHover) return;
	m_bHover = false;
	Invalidate();
	CScreen *s = FW().Scr(m_nScreenId);
	UpdateWindow(s ? s->Hwnd() : nullptr);
}

bool CButton::HitTest(const POINT &pt)   // 0x503090 (equivalent row): the rectangle, then the first alpha map's pixel
{
	if (!PtInRect(GetRect(), pt)) return false;
	if (!m_mask[0].HasPixels()) return true;
	unsigned x = (unsigned)(pt.x - m_rc.left);
	int y = pt.y - m_rc.top;
	// PORT: a point outside the map (a rectangle larger than the map) read outside the pixels in the original
	if (x >= (unsigned)m_mask[0].Width() || y >= m_mask[0].Height()) return false;
	return m_mask[0].RawPixel(x, y) != 0;
}

bool CButton::Draw(const PAINTSTRUCT &ps)   // 0x501310 (equivalent row)
{
	ScreenFramework &f = FW();
	bool framed = false;
	if (evlog::On()) evlog::StripDraw(this);   // PORT13: the strips' start / end (docs/EVENT_LOG.md v4; the hook reads the same entry)
	if (!m_bShown) return true;
	RECT rc;
	if (!IntersectRect(&rc, &m_rcFace, &ps.rcPaint) && !m_bHover2) return true;
	int st = (m_bSelected || f2da || m_bPressedLook) ? 1 : 0;
	// ORIGINAL: b[st - 3] reads the face array (a[st + 2] = the hover face) through the mask array's base
	if (m_bHover && (FaceOrMask(5 + st - 3)->HasPixels() || !m_face[1].HasPixels()) && !f2dd) {
		st += 2;
		framed = true;
	}
	int x0 = m_rc.left, y0 = m_rc.top, w = RcW(m_rc), h = RcH(m_rc);
	if (f2dd) {
		if (m_face[1].HasPixels()) {
			if (m_face[st].HasPixels()) m24.AlphaBlend(x0, y0, w, h, &m_face[st], &bmp, 0, 0, -1, -1);
		} else if (m_face[0].HasPixels()) {
			m24.AlphaBlend(x0, y0, w, h, &m_face[0], &bmp, m_nStripW * st, 0, -1, -1);
		}
	} else if (m_bAnimating) {
		// EVT2: the strip's frame at the clock, then the button invalidates itself: the window is painted again at once (WM_PAINT
		// comes before the idle), so the strip runs inside one frame until its last frame (16 frames at 12 per second: 14 steps,
		// 1.17 s of the game's clock; docs/EVT2.md 1)
		float t = (float)((double)timeGetTime() * 0.001);
		if (m_nAnimDir == 1) {
			m_animIn.Update(t);
			m_animIn.DrawTo(&m24);
			if (m_animIn.frame == m_nInFrames - 1) m_bAnimating = false;
		} else {
			m_animOut.Update(t);
			m_animOut.DrawTo(&m24);
			if (m_animOut.frame == m_nOutFrames - 1) m_bAnimating = false;
		}
		Invalidate();
	} else if (m_face[1].HasPixels()) {
		if (m_face[st].HasPixels()) {
			if (m_mask[st].HasPixels()) m24.AlphaBlend(x0, y0, w, h, &m_face[st], &m_mask[st], 0, 0, -1, -1);
			else if (m_bMaskOnly && m_mask[0].HasPixels()) m24.AlphaBlend(x0, y0, w, h, &m_face[st], &m_mask[0], 0, 0, -1, -1);
			else m24.BitBlt(x0, y0, w, h, &m_face[st], 0, 0, kRopSrcCopy);
		}
	} else if (m_mask[0].HasPixels() && m_face[0].HasPixels()) {
		if (m_bMaskOnly) m24.AlphaBlend(x0, y0, w, h, &m_face[0], &m_mask[0], m_nStripW * st, 0, 0, 0);
		else m24.AlphaBlend(x0, y0, w, h, &m_face[0], &m_mask[0], m_nStripW * st, 0, -1, -1);
	} else if (m_face[0].HasPixels()) {
		m24.BitBlt(x0, y0, w, h, &m_face[0], m_nStripW * st, 0, kRopSrcCopy);
	}
	if (!m_label.empty()) {
		HDC dc = CreateSurfaceDC(m24);
		int x = txt.x + m_rc.left, y = txt.y + m_rc.top;
		if (m_bSelected || m_bPressedLook) {
			x += m_pressOff.x;
			y += m_pressOff.y;
		}
		HGDIOBJ font = (HGDIOBJ)(m_font ? m_font : f.labelFont16);
		HGDIOBJ old = SelectObject(dc, font);
		SetTextAlign(dc, 0x1e);
		SetBkMode(dc, TRANSPARENT);
		SetBkColor(dc, 0);
		if (!f2dd) {
			SetTextColor(dc, 0x64b0f8);
			TextOutA(dc, x + 1, y + 1, m_label.data(), (int)m_label.size());
		}
		SetTextColor(dc, 0xf3f);
		TextOutA(dc, x, y, m_label.data(), (int)m_label.size());
		SelectObject(dc, old);
		DeleteDC(dc);
	}
	if (m_bHover) {
		if (m_bShowCaption && !m_caption.empty()) {
			HDC dc = CreateSurfaceDC(m24);
			int x, y;
			if (m_bHover2) {
				x = m_off.x;
				y = m_off.y - 5;
			} else {
				x = m_pos.x + m_rc.left;
				y = m_pos.y + m_rc.top + 3;
			}
			HGDIOBJ old = SelectObject(dc, (HGDIOBJ)f.labelFont14);
			SetTextAlign(dc, m_bHover2 ? 0x1a : 0x1e);
			SetBkMode(dc, TRANSPARENT);
			SetTextColor(dc, m_bHover ? m_textColor : 0x64b0f8);
			SetBkColor(dc, 0);
			TextOutA(dc, x, y, m_caption.data(), (int)m_caption.size());
			SelectObject(dc, old);
			DeleteDC(dc);
		}
		if (m_bHover && !framed && !f2dd) {
			RECT r = m_rc;
			m24.Bevel(&r, true);
			InflateRect(&r, -1, -1);
			m24.Bevel(&r, true);
			InflateRect(&r, -1, -1);
			m24.Bevel(&r, true);
			InflateRect(&r, -1, -1);
			m24.Bevel(&r, true);
		}
	}
	return true;
}

void CButton::Shown(ShownPictures &o) const   // PORT (HDG1): the face Draw 0x501310 takes; none while a strip runs or the button is greyed
{
	if (!m_bShown || f2dd || m_bAnimating) return;
	int st = (m_bSelected || f2da || m_bPressedLook) ? 1 : 0;
	if (m_bHover && ((st ? m_face[3] : m_face[2]).HasPixels() || !m_face[1].HasPixels())) st += 2;
	const int w = m_rc.right - m_rc.left, h = m_rc.bottom - m_rc.top;
	const size_t n = o.size();
	if (!m_pieces[st].empty()) { wideframes::AddPieces(o, m_pieces[st], m_face[st], m_rc.left, m_rc.top, true); return; }
	if (m_face[1].HasPixels()) AddShown(o, m_face[st], RECT{0, 0, m_face[st].Width(), m_face[st].Height()}, m_rc.left, m_rc.top, true, m_mask[st].HasPixels() || (m_bMaskOnly && m_mask[0].HasPixels()));
	else AddShown(o, m_face[0], RECT{m_nStripW * st, 0, m_nStripW * st + w, h}, m_rc.left, m_rc.top, true, m_mask[0].HasPixels());
	if (o.size() == n) return;
	o.back().clip.right = std::min(o.back().clip.right, m_rc.left + w);   // (a city's puzzle buttons are a column narrower than their picture)
	o.back().clip.bottom = std::min(o.back().clip.bottom, m_rc.top + h);
}

// ================================================================ CListBox (TU 120)
CListBox::CListBox()   // 0x4fde00
{
	m_nScreenId = 0;
}

CListBox::~CListBox()   // 0x504140
{
	FreeResources();
	if (m_callback) Clear();
	if (m_font) DeleteObject(m_font);
}

bool CListBox::Load(RecordReader &r)   // 0x509490: frame name + inner rectangle (0x2c bytes)
{
	if (!CScreenObject::Load(r)) return false;
	return r.Bytes(m_frameName, sizeof m_frameName) && r.I32(m_rcInner.left) && r.I32(m_rcInner.top) &&
		r.I32(m_rcInner.right) && r.I32(m_rcInner.bottom);
}

void CListBox::LoadResources()   // 0x504290
{
	if (!m_frame.HasPixels()) {
		std::string s = NameOf((const uint8_t *)m_frameName, sizeof m_frameName);
		if (!s.empty()) m_frame.Load(s, f20 ? f20 : FW().ScreensDir(), 0, 0, 1);
		if (m_frame.HasPixels()) {
			m_frame.SetBitDepth(16);
			ReleaseHBitmap(m_frame);
		}
		Directory *d = FW().ScreensDir();
		m_up[0].Load("60u.bmp", d, 0, 0, 0);
		m_up[1].Load("60d.bmp", d, 0, 0, 0);
		m_down[0].Load("61u.bmp", d, 0, 0, 0);
		m_down[1].Load("61d.bmp", d, 0, 0, 0);
		for (Surface *s2 : {&m_up[0], &m_up[1], &m_down[0], &m_down[1]}) {
			s2->SetBitDepth(16);
			ReleaseHBitmap(*s2);
		}
	}
	f2c = true;
}

void CListBox::FreeResources()   // 0x504530
{
	m_frame.Destroy();
	m_disc.Destroy();
	m_pieces.clear();
	for (int i = 0; i < 4; i++) { m_arrowPieces[i].clear(); m_arrowDisc[i] = Surface(); }
	m_up[0].Destroy();
	m_up[1].Destroy();
	m_down[0].Destroy();
	m_down[1].Destroy();
	f2c = false;
}

bool CListBox::Init(int screenId, const Surface &bmp)   // 0x504570
{
	CScreenObject::Init(screenId, bmp);
	m_callback = nullptr;
	m_sound = true;
	if (!f2c) {
		LoadResources();
		f2c = false;
	}
	m_top = 0;
	m_pressed = -1;
	return true;
}

bool CListBox::Exit()   // 0x5045c0
{
	if (m_callback) Clear();   // PORT: RemoveAll called the item callback even when none was set (null call)
	if (!f2c) FreeResources();
	return true;
}

void CListBox::SetItemCallback(ItemProc cb, int itemHeight, uint32_t color)   // 0x5040b0
{
	m_callback = cb;
	if (m_font) {
		DeleteObject(m_font);
		m_font = nullptr;
	}
	m_color = color;
	m_rowHeight = itemHeight;
	m_font = MakeFontFromStrings(0x1f, 0x22, 0x23, 0x24, -itemHeight);
	m_rowHeight += 2;
	m_partial = m_callback(this, 3, m_items.end(), 0, nullptr) != 0;
}

void CListBox::Clear()   // 0x504600
{
	m_nSel = -1;
	m_pressed = -1;
	for (auto it = m_items.begin(); it != m_items.end(); ++it) {
		if (it->second.data && m_callback) m_callback(this, 2, it, 0, nullptr);
		it->second.data = nullptr;
	}
	m_items.clear();
	m_top = 0;
	if (m_nScreenId) InvalidateRect(ScreenWnd(m_nScreenId), &m_rc, 0);
}

void CListBox::SetItem(unsigned key, void *data, bool redraw)   // 0x5046b0
{
	if (!m_callback || !data) return;
	auto it = m_items.find(key);
	if (it != m_items.end() && it->second.data) m_callback(this, 2, it, 0, nullptr);
	m_items[key].data = data;
	m_items[key].h = 0;
	it = m_items.find(key);
	m_items[key].h = m_callback(this, 1, it, 0, &m24);
	m_rowHeight = m_items[key].h;
	if (key < m_top) m_top = key;
	if (redraw) InvalidateRect(ScreenWnd(m_nScreenId), &m_rc, 0);
}

void CListBox::RemoveItem(unsigned key)   // 0x5049b0
{
	auto it = m_items.find(key);
	if (it == m_items.end()) return;
	if (m_nSel == (int)key) m_nSel = -1;
	if (m_pressed == (int)key) m_pressed = -1;
	if (m_top == key) {
		auto nx = std::next(it);
		if (nx == m_items.end()) m_top = it == m_items.begin() ? 0 : std::prev(it)->first;
		else m_top = nx->first;
	}
	if (m_callback) m_callback(this, 2, it, 0, nullptr);
	m_items.erase(it);
	InvalidateRect(ScreenWnd(m_nScreenId), &m_rc, 0);
}

bool CListBox::Draw(const PAINTSTRUCT &ps)   // 0x504ab0
{
	if (!m_bShown || !m_callback) return true;
	RECT t;
	if (!IntersectRect(&t, &m_rc, &ps.rcPaint)) return true;
	m24.BitBlt(m_rc.left, m_rc.top, RcW(m_rc), RcH(m_rc), &m_frame, 0, 0, kRopSrcCopy);
	unsigned y = (unsigned)m_rcInner.top;
	unsigned bottom = (unsigned)RcH(m_rcInner) + y;
	auto it = m_items.find(m_top);
	while (it != m_items.end() && y < bottom) {
		if (it->second.h == 0) it->second.h = m_callback(this, 1, it, 0, &m24);
		if (!m_partial && (unsigned)it->second.h + y > bottom) break;
		m_callback(this, 0, it, (int)y, &m24);
		m_last = it->first;
		y += (unsigned)it->second.h;
		++it;
	}
	if (m_hasBar) {
		if (!m_arrowPieces[0].empty() && m_frame.Width() < RcW(m_rc)) {   // PORT (UIX4): the marble ends before the bar, and the screen's own trough is narrower than the larger bar
			Rect trough{m_rc.right - m_barW, m_rc.top, m_rc.right, m_rc.bottom};
			m24.FillRect(&trough, 0xf356f);
		}
		RECT r{m_rc.right - m_barW, m_rc.top, m_rc.right, m_rc.top + m_barH};
		m24.BitBlt(r.left, r.top, RcW(r), RcH(r), (m_pressed == -2 && m_nHot == -2) ? &m_up[1] : &m_up[0], 0, 0, kRopSrcCopy);
		r = RECT{m_rc.right - m_barW, m_rc.bottom - m_barH, m_rc.right, m_rc.bottom};
		m24.BitBlt(r.left, r.top, RcW(r), RcH(r), (m_pressed == -3 && m_nHot == -3) ? &m_down[1] : &m_down[0], 0, 0, kRopSrcCopy);
		HDC dc2 = CreateSurfaceDC(m24);
		DrawScrollBar(dc2, m_nHot == -4 || m_pressed == -4, m_pressed == -4);
		DeleteDC(dc2);
		switch (m_nHot) {
		case -2: r = RECT{m_rc.right - m_barW, m_rc.top, m_rc.right, m_rc.top + m_barH}; break;
		case -3: r = RECT{m_rc.right - m_barW, m_rc.bottom - m_barH, m_rc.right, m_rc.bottom}; break;
		case -5: r = m_rcAbove; break;
		case -6: r = m_rcBelow; break;
		default: return true;
		}
		m24.Bevel(&r, true);
		InflateRect(&r, -1, -1);
		m24.Bevel(&r, true);
		InflateRect(&r, -1, -1);
		m24.Bevel(&r, true);
		InflateRect(&r, -1, -1);
		m24.Bevel(&r, true);
	}
	return true;
}

void CListBox::Shown(ShownPictures &o) const   // PORT (HDG1)
{
	if (!m_bShown || !m_callback) return;
	if (!m_pieces.empty()) wideframes::AddPieces(o, m_pieces, m_frame, m_rc.left, m_rc.top, false);
	else AddShown(o, m_frame, RECT{0, 0, std::min((int)(m_rc.right - m_rc.left), m_frame.Width()), std::min((int)(m_rc.bottom - m_rc.top), m_frame.Height())}, m_rc.left, m_rc.top, false, false);
	if (!m_hasBar) return;
	const int u = m_pressed == -2 && m_nHot == -2, d = m_pressed == -3 && m_nHot == -3;
	if (!m_arrowPieces[0].empty()) {
		wideframes::AddPieces(o, m_arrowPieces[u], m_up[u], m_rc.right - m_barW, m_rc.top, false);
		wideframes::AddPieces(o, m_arrowPieces[2 + d], m_down[d], m_rc.right - m_barW, m_rc.bottom - m_barH, false);
		return;
	}
	AddShown(o, m_up[u], m_rc.right - m_barW, m_rc.top);
	AddShown(o, m_down[d], m_rc.right - m_barW, m_rc.bottom - m_barH);
}

void CListBox::DrawScrollBar(HDC dc, bool a, bool b)   // 0x504e70 (equivalent row)
{
	RECT r{m_rc.right - m_barW, m_rc.top + m_barH, m_rc.right - 1, m_rc.bottom - m_barH};
	int rows = RcH(m_rcInner) / m_rowHeight;
	int h = r.bottom - r.top;
	unsigned count = (unsigned)m_items.size();
	if ((unsigned)rows < count) {
		float fr = (float)rows;
		float ratio = (float)count / fr;
		if (ratio != 0.0f) {
			h = (int)((float)h / ratio);
			if (h < 10) h = 10;
		} else {
			h = 10;
		}
		int i = 0;
		for (auto it = m_items.begin(); it != m_items.end() && it->first != m_top; ++it) i++;
		float step = (float)(r.bottom - h - r.top);
		if (count - (unsigned)rows == 0) step = 0.0f;
		else step /= (float)(count - (unsigned)rows);
		r.top = (int)((float)i * step + (float)r.top);
	}
	r.bottom = r.top + h;
	m_rcThumb = r;
	m_rcBelow = RECT{r.left, r.bottom, r.right, m_rc.bottom - m_barH};
	m_rcAbove = RECT{r.left, m_rc.top + m_barH, r.right, r.top};
	HPEN p1, p2, p3, p4, p5;
	if (b) {
		p5 = CreatePen(PS_SOLID, 1, 0x131);
		p4 = CreatePen(PS_SOLID, 1, 0x6faee7);
		p3 = CreatePen(PS_SOLID, 1, 0x5798db);
		p2 = CreatePen(PS_SOLID, 1, 0x3d8e);
		p1 = CreatePen(PS_SOLID, 1, 0x2375);
	} else {
		p1 = CreatePen(PS_SOLID, 1, 0x131);
		p2 = CreatePen(PS_SOLID, 1, 0x6faee7);
		p3 = CreatePen(PS_SOLID, 1, 0x5798db);
		p4 = CreatePen(PS_SOLID, 1, 0x3d8e);
		p5 = CreatePen(PS_SOLID, 1, 0x2375);
	}
	HBRUSH hbr = CreateSolidBrush(0x2874c4);
	HGDIOBJ old = SelectObject(dc, p1);
	MoveToEx(dc, r.left, r.top, nullptr);
	LineTo(dc, r.right, r.top);
	LineTo(dc, r.right, r.bottom);
	LineTo(dc, r.left, r.bottom);
	LineTo(dc, r.left, r.top);
	SelectObject(dc, p2);
	MoveToEx(dc, r.right - 1, r.top + 1, nullptr);
	LineTo(dc, r.left + 1, r.top + 1);
	LineTo(dc, r.left + 1, r.bottom - 1);
	SelectObject(dc, p3);
	MoveToEx(dc, r.right - 2, r.top + 2, nullptr);
	LineTo(dc, r.left + 2, r.top + 2);
	LineTo(dc, r.left + 2, r.bottom - 2);
	SelectObject(dc, p4);
	MoveToEx(dc, r.right - 1, r.top + 1, nullptr);
	LineTo(dc, r.right - 1, r.bottom - 1);
	LineTo(dc, r.left + 1, r.bottom - 1);
	SelectObject(dc, p5);
	MoveToEx(dc, r.right - 2, r.top + 2, nullptr);
	LineTo(dc, r.right - 2, r.bottom - 2);
	LineTo(dc, r.left + 2, r.bottom - 2);
	InflateRect(&r, -3, -3);
	r.right += 1;
	r.bottom += 1;
	FillRect(dc, &r, hbr);
	SelectObject(dc, old);
	DeleteObject(p1);
	DeleteObject(p2);
	DeleteObject(p3);
	DeleteObject(p4);
	DeleteObject(p5);
	DeleteObject(hbr);
	r.bottom -= 1;
	r.right -= 1;
	InflateRect(&r, 3, 3);
	if (a) {
		m24.Bevel(&r, true);
		InflateRect(&r, -1, -1);
		m24.Bevel(&r, true);
		InflateRect(&r, -1, -1);
		m24.Bevel(&r, true);
		InflateRect(&r, -1, -1);
		m24.Bevel(&r, true);
	}
}

int CListBox::HitTestPart(const POINT &pt)   // 0x5052f0
{
	RECT r{m_rc.right - m_barW, m_rc.top, m_rc.right, m_rc.top + m_barH};
	if (PtInRect(&r, pt)) return -2;
	r = RECT{m_rc.right - m_barW, m_rc.bottom - m_barH, m_rc.right, m_rc.bottom};
	if (PtInRect(&r, pt)) return -3;
	if (PtInRect(&m_rcThumb, pt)) return -4;
	if (PtInRect(&m_rcAbove, pt)) return -5;
	if (PtInRect(&m_rcBelow, pt)) return -6;
	if (PtInRect(&m_rcInner, pt)) {
		unsigned y = (unsigned)m_rcInner.top;
		unsigned bot = (unsigned)RcH(m_rcInner) + y;
		auto it = m_items.find(m_top);
		for (; it != m_items.end() && y < bot && (m_partial || (unsigned)it->second.h + y <= bot); ++it) {
			y += (unsigned)it->second.h;
			if (y > (unsigned)pt.y) return (int)it->first;
		}
	}
	return -1;
}

void CListBox::ScrollToSelection()   // 0x5054d0
{
	if (m_items.empty()) return;
	auto it = m_items.find((unsigned)m_nSel);
	m_top = it == m_items.end() ? m_items.begin()->first : (unsigned)m_nSel;
	it = m_items.end();
	int n = m_rowHeight ? RcH(m_rcInner) / m_rowHeight : 0;
	bool found = false;
	for (int i = 0; i < n; i++) {
		if (it == m_items.begin()) break;
		--it;
		if (m_top == it->first) found = true;
	}
	if (found) m_top = it->first;
	InvalidateRect(ScreenWnd(m_nScreenId), &m_rc, 0);
}

void CListBox::MouseEnter(const POINT &p)   // 0x5058b0
{
	if (p.x == -1 && p.y == -1) {
		POINT pt;
		GetCursorPos(&pt);
		ScreenToClient(ScreenWnd(m_nScreenId), &pt);
		m_nHot = PtInRect(&m_rc, pt) ? HitTestPart(pt) : m_nSel;
		InvalidateRect(ScreenWnd(m_nScreenId), &m_rc, 0);
		return;
	}
	int old = m_nHot;
	int i = HitTestPart(p);
	if (m_pressed != -1 && i != m_pressed && m_pressed < 0) {
		m_nHot = -1;
		StatusBarSetText("");
	} else {
		m_nHot = i;
	}
	if (old != m_nHot) {
		if (m_nHot != -1 && m_sound) Music_PlaySound(0x14);
		InvalidateRect(ScreenWnd(m_nScreenId), &m_rc, 0);
	}
}

void CListBox::MouseLeave(const POINT &)   // 0x505a90
{
	m_nHot = -1;
	InvalidateRect(ScreenWnd(m_nScreenId), &m_rc, 0);
}

void CListBox::ScrollToHover()   // 0x5055b0: the hot row becomes the top one; near the end the last page is shown instead
{
	if (m_nHot < 0 || m_items.empty()) return;   // PORT: with no items the original read the map's head node
	m_top = m_items.count((unsigned)m_nHot) ? (unsigned)m_nHot : m_items.begin()->first;
	auto it = std::prev(m_items.end());
	bool found = false;
	for (int i = (m_rowHeight ? RcH(m_rcInner) / m_rowHeight : 0) - 1; i > 0; i--) {
		if (m_top == it->first) found = true;
		if (it != m_items.begin()) --it;
	}
	if (found) m_top = it->first;
	InvalidateRect(ScreenWnd(m_nScreenId), &m_rc, 0);
}

void CListBox::DragThumb(const POINT &pt)   // 0x506ae0 (the exe divides with the x87's 53 bits: double)
{
	int lo = m_rc.top + m_barH, hi = m_rcThumb.top - m_rcThumb.bottom + m_rc.bottom - m_barH, v = pt.y - m_drag.y;
	if (v < lo) v = lo;
	else if (v > hi) v = hi;
	int rows = m_rowHeight ? RcH(m_rcInner) / m_rowHeight : 0;
	double d = (double)(uint32_t)((uint32_t)m_items.size() - (uint32_t)rows);
	d = d == 0 ? 1 : (double)(m_rcThumb.top - m_rcThumb.bottom - m_rc.top + m_rc.bottom - 2 * m_barH) / d;
	// PORT: a thumb as long as its track (d = 0) gave a division by zero; the list stays where it is
	if (d != 0) m_top = (unsigned)(int)((double)(v - m_rc.top - m_barH) / d + 0.5);
	InvalidateRect(ScreenWnd(m_nScreenId), &m_rc, 0);
}

// PORT (LST1): a finger's swipe (pb/list_swipe.h)
int CListBox::TopRow() const { return (int)std::distance(m_items.begin(), m_items.lower_bound(m_top)); }
int CListBox::LastTopRow() const { return m_rowHeight ? std::max(0, (int)m_items.size() - RcH(m_rcInner) / m_rowHeight) : 0; }
void CListBox::ShowFromRow(int row)
{
	if (row < 0 || row >= (int)m_items.size()) return;
	m_top = std::next(m_items.begin(), row)->first;
	InvalidateRect(ScreenWnd(m_nScreenId), &m_rc, 0);
}

// HandleMsg 0x505dd0 (equivalent row; src/RDV9_00505dd0.cpp)
LRESULT CListBox::HandleMsg(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, bool def)
{
	POINT pt;
	HWND sw = ScreenWnd(m_nScreenId);
	CScreen *s = FW().Scr(m_nScreenId);
	const int rows = m_rowHeight ? RcH(m_rcInner) / m_rowHeight : 0;
	// the row a page above / below the top one. PORT: the original also stepped past the end of a short list (it then took the last row or
	// its neighbour in the map's tree); ScrollToHover ends at the same top row either way
	auto pageUp = [&]() {
		auto it = m_items.find(m_top);
		for (int i = 0; i < rows && it != m_items.begin(); i++) --it;
		return (int)it->first;
	};
	auto pageDown = [&]() {
		auto it = m_items.find(m_top);
		for (int i = 0; i < rows && it != m_items.end(); i++) ++it;
		if (it == m_items.end()) --it;
		return (int)it->first;
	};
	auto scrollUp = [&]() {
		auto it = m_items.find(m_top);
		if (it != m_items.end() && it != m_items.begin()) {
			m_top = std::prev(it)->first;
			InvalidateRect(sw, &m_rc, 0);
		}
	};
	auto scrollDown = [&]() {   // 0x5057c0
		bool b = false;
		int n = m_rowHeight ? RcH(m_rcInner) / m_rowHeight : 0;
		auto it = m_items.end();
		auto found = m_items.find(m_top);
		if (found != m_items.end()) {
			for (int i = 0; i < n; i++) {
				if (it == m_items.begin()) break;
				--it;
				if (found == it) b = true;
			}
			if (b) found = it;
			else ++found;
			if (found != m_items.end()) m_top = found->first;   // PORT: the original read the end node's key
		}
		InvalidateRect(sw, &m_rc, 0);
	};
	switch (msg) {
	case WM_MOUSEMOVE:
		pt.x = (int)(lp & 0xffff);
		pt.y = (int)((uint32_t)lp >> 16);
		if (m_pressed > 0) {
			int hh = HitTestPart(pt);
			if (hh < 0 || m_nSel == hh) return 0;
			m_nSel = hh;
			PostMessageA(sw, PB_WM_LIST_SELECT, (WPARAM)m_nId, 0);
			InvalidateRect(sw, &m_rc, 0);
		} else if (m_pressed == -4) {
			DragThumb(pt);
		}
		return 0;
	case WM_KEYDOWN:
		if (wp != VK_DELETE && wp != VK_RETURN && wp != VK_SPACE) {
			if (m_items.empty()) break;   // PORT: the original read the map's head node
			switch (wp) {
			case VK_PRIOR:
			case VK_NEXT:
				m_nHot = wp == VK_PRIOR ? pageUp() : pageDown();
				ScrollToHover();
				m_nHot = (int)m_top;
				break;
			case VK_HOME:
				m_nHot = (int)(m_top = m_items.begin()->first);
				ScrollToHover();
				InvalidateRect(sw, &m_rc, 0);
				break;
			case VK_END:
				m_nHot = (int)std::prev(m_items.end())->first;
				ScrollToHover();
				break;
			case VK_UP: {
				if (m_nHot == -1) m_nHot = m_nSel;
				if ((unsigned)m_nHot == m_items.begin()->first) break;
				ItemMap::iterator it;
				if ((unsigned)m_nHot == m_top) {   // from the top row: a page back, the hot row is the one before the old top
					const unsigned top = m_top;
					m_nHot = pageUp();
					ScrollToHover();
					it = m_items.find(top);
				} else {
					it = m_items.find((unsigned)m_nHot);
				}
				if (it != m_items.begin()) --it;
				m_nHot = (int)it->first;
				InvalidateRect(sw, &m_rc, 0);
				break;
			}
			case VK_DOWN:
				if (m_nHot == -1) m_nHot = m_nSel;
				if ((unsigned)m_nHot == m_last) {   // from the last row shown: a page on
					m_nHot = pageDown();
					ScrollToHover();
				} else {
					auto it = m_items.find((unsigned)m_nHot);
					// PORT: with no hot and no selected row the original took the key of the map's head node (never set): no row is hot
					if (it != m_items.end() && std::next(it) != m_items.end()) m_nHot = (int)std::next(it)->first;
				}
				InvalidateRect(sw, &m_rc, 0);
				break;
			}
			break;
		}
		if (wp == VK_DELETE) {
			PostMessageA(sw, PB_WM_LIST_DELETE, (WPARAM)m_nId, 0);
		} else {
			if (m_nHot != -1) {
				if (m_nSel == m_nHot) PostMessageA(sw, PB_WM_LIST_ACTIVATE, (WPARAM)m_nId, 0);
				else {
					m_nSel = m_nHot;
					PostMessageA(sw, PB_WM_LIST_SELECT, (WPARAM)m_nId, 0);
				}
			}
			InvalidateRect(sw, &m_rc, 0);
		}
		break;
	case WM_LBUTTONDOWN: {
		pt.x = (int)(lp & 0xffff);
		pt.y = (int)((uint32_t)lp >> 16);
		int hh = HitTestPart(pt);
		switch (hh) {
		case -1: m_pressed = -1; break;
		case -2: scrollUp(); m_pressed = -2; break;
		case -3: scrollDown(); m_pressed = -3; break;
		case -4:
			if ((unsigned)rows < m_items.size()) {
				m_drag = POINT{pt.x - m_rcThumb.left, pt.y - m_rcThumb.top};
				m_pressed = -4;
			}
			break;
		case -5: case -6:
			m_pressed = hh;
			SendMessageA(hwnd, WM_TIMER, (WPARAM)m_nId, 0);   // the first page at once
			break;
		default:
			m_nSel = hh;
			m_pressed = hh;
			PostMessageA(sw, PB_WM_LIST_SELECT, (WPARAM)m_nId, 0);
		}
		if (s) s->Capture(m_nId);
		// EVT1: the auto-repeat timer of a pressed scroll part (0x505dd0 at 0x201: SetTimer(screen window, id, 250) when f88 < -1;
		// src_tu/tu120_listbox.cpp; found by the event log: the exe's KillTimer on every button-up had no port counterpart)
		if (m_pressed < -1) SetTimer(sw, (UINT_PTR)m_nId, 0xfa, nullptr);
		InvalidateRect(sw, &m_rc, 0);
		return 0;
	}
	case WM_TIMER: {   // 0x505dd0 at 0x113: the pressed scroll part repeats while the pointer stays on it
		if (wp != (WPARAM)m_nId) return 1;
		if (m_pressed >= -1) return 0;
		GetCursorPos(&pt);
		ScreenToClient(hwnd, &pt);
		int hh = HitTestPart(pt);
		if (m_pressed != hh) return 0;
		if (hh == -2) scrollUp();
		else if (hh == -3) scrollDown();
		else if ((hh == -5 || hh == -6) && !m_items.empty()) {   // a page; the hot part stays
			const int old = m_nHot;
			m_nHot = hh == -5 ? pageUp() : pageDown();
			ScrollToHover();
			m_nHot = old;
		}
		return 0;
	}
	case WM_LBUTTONDBLCLK: {
		pt.x = (int)(lp & 0xffff);
		pt.y = (int)((uint32_t)lp >> 16);
		int hh = HitTestPart(pt);
		if (hh == m_nSel && m_nSel >= 0) {
			PostMessageA(sw, PB_WM_LIST_ACTIVATE, (WPARAM)m_nId, 0);
			return 0;
		}
	}
		// fall through (as the original: a double click elsewhere is handled as the wheel case)
	case WM_MOUSEWHEEL: {
		short d = (short)(wp >> 16);
		short a = d < 0 ? (short)-d : d;
		if (a >= 0x78) {
			if (d >= 0x78) scrollUp();
			else scrollDown();
		}
		InvalidateRect(sw, &m_rc, 0);
		return 0;
	}
	case WM_LBUTTONUP:
		KillTimer(sw, (UINT_PTR)m_nId);   // 0x505dd0 at 0x202: always, before the capture is released
		if (s) s->Capture(0);
		m_pressed = -1;
		if (s) s->SetFocusObject(m_nId);
		return 0;
	}
	return def ? DefWindowProcA(hwnd, msg, wp, lp) : 0;
}

int TextItemCallback(CListBox *c, int mode, CListBox::ItemMap::iterator it, int y, Surface *dib)   // 0x505af0
{
	switch (mode) {
	case 0: {
		std::string *s = (std::string *)it->second.data;
		if (s && dib) {
			HDC dc = CreateSurfaceDC(*dib);
			uint32_t col = c->m_color;
			int oldMode = SetBkMode(dc, TRANSPARENT);
			HGDIOBJ oldFont = SelectObject(dc, (HGDIOBJ)c->m_font);   // PORT: Draw selected it into the shared pooled DC
			if (c->m_nSel == (int)it->first) {   // the selection: each channel x 1.4 (double 0x586930), clamped
				auto cl = [](double v) { int i = (int)v; return i < 0 ? 0 : i > 255 ? 255 : i; };
				col = Rgb((uint32_t)cl(RedOf(col) * 1.4), (uint32_t)cl(GreenOf(col) * 1.4), (uint32_t)cl(BlueOf(col) * 1.4));
			}
			uint32_t oldCol = SetTextColor(dc, col);
			if (c->m_nHot == (int)it->first) {
				RECT hl = *c->GetRect();
				hl.top = y + 4;
				hl.bottom = it->second.h + 2 + y;
				hl.right -= 0x17;
				InflateRect(&hl, 2, 2);
				dib->Bevel(&hl, true);
				InflateRect(&hl, 1, 1);
				dib->Bevel(&hl, true);
			}
			SetTextAlign(dc, 0);
			TextOutA(dc, c->m_rcInner.left, y, s->data(), (int)s->size());
			SetTextColor(dc, oldCol);
			SetBkMode(dc, oldMode);
			SelectObject(dc, oldFont);
			DeleteDC(dc);
		}
		return 0;
	}
	case 1: {
		SIZE sz;
		sz.cy = 0x18;
		std::string *s = (std::string *)it->second.data;
		if (s && dib) {
			HDC dc = CreateSurfaceDC(*dib);
			HGDIOBJ oldFont = SelectObject(dc, (HGDIOBJ)c->m_font);
			GetTextExtentPoint32A(dc, s->data(), (int)s->size(), &sz);
			SelectObject(dc, oldFont);
			DeleteDC(dc);
		}
		return sz.cy + 2;
	}
	case 2:   // PORT: the item data belongs to the caller (CMainScreen::m_names); nothing to free here
	case 3:
		return 0;
	}
	return 0;
}

// ================================================================ CEditBox (TU 125)
CEditBox::~CEditBox()
{
	if (m_hEdit) {
		DestroyWindow(m_hEdit);
		m_hEdit = nullptr;
	}
}

bool CEditBox::Load(RecordReader &r)   // 0x509490
{
	if (!CScreenObject::Load(r)) return false;
	return r.Bytes(m_frameName, sizeof m_frameName) && r.I32(m_rcInner.left) && r.I32(m_rcInner.top) &&
		r.I32(m_rcInner.right) && r.I32(m_rcInner.bottom);
}

bool CEditBox::Init(int screenId, const Surface &bmp)   // 0x5094e0
{
	ScreenFramework &f = FW();
	CScreenObject::Init(screenId, bmp);
	f.editChanged = false;
	f.ibeam = LoadCursorA(nullptr, MAKEINTRESOURCEA(0x74));
	if (f.editRef == 0) f.editFont = MakeFontFromStrings(0x1f, 0x22, 0x23, 0x24, -0x10);
	f.editPaint = false;
	f.editRef++;
	m_hEdit = CreateWindowExA(0, "EDIT", "", 0x44000000u, m_rc.left, m_rc.top, RcW(m_rc), RcH(m_rc), ScreenWnd(m_nScreenId),
		nullptr, nullptr, nullptr);
	f.editProc = (WNDPROC)GetWindowLongA(m_hEdit, GWL_WNDPROC);
	SetWindowLongA(m_hEdit, GWL_WNDPROC, (LONG_PTR)&CEditBox::SubclassProc);
	SendMessageA(m_hEdit, WM_SETFONT, (WPARAM)f.editFont, 0);
	PostMessageA(f.mainWnd, PB_WM_SHOW_WINDOW, (WPARAM)m_hEdit, 0);
	pbwin::SetFocus(m_hEdit);
	f.editPaint = true;
	InvalidateRect(m_hEdit, nullptr, 0);
	return true;
}

LRESULT CEditBox::HandleMsg(HWND, UINT msg, WPARAM w, LPARAM l, bool)   // 0x509640
{
	CScreen *s = FW().Scr(m_nScreenId);
	switch (msg) {
	case WM_LBUTTONDOWN:
		if (s) s->SetFocusObject(m_nId);
		return 0;
	case WM_COMMAND:
		if ((HWND)l == m_hEdit && HIWORD(w) == EN_CHANGE && FW().editChanged) {
			FW().editChanged = false;
			switch (FW().editKind) {
			case 1:
				PostMessageA(s ? s->Hwnd() : nullptr, PB_WM_EDIT_CHANGED, (WPARAM)m_nId, 1);
				return 0;
			case 2:
				PostMessageA(s ? s->Hwnd() : nullptr, PB_WM_EDIT_CHANGED, (WPARAM)m_nId, 2);
				break;
			}
		}
		break;
	case WM_KEYDOWN:
		if (w == VK_RETURN) PostMessageA(s ? s->Hwnd() : nullptr, PB_WM_EDIT_ENTER, (WPARAM)m_nId, 0);
		break;
	}
	return 0;
}

bool CEditBox::Exit()   // 0x509850
{
	ScreenFramework &f = FW();
	SendMessageA(m_hEdit, WM_CLOSE, 0, 0);
	UpdateWindow(ScreenWnd(m_nScreenId));
	m_hEdit = nullptr;
	f.editRef--;
	if (f.editRef == 0) {
		DeleteObject(f.editFont);
		f.editFont = nullptr;
	}
	return true;
}

bool CEditBox::SetFocus()   // 0x4fe5d0
{
	pbwin::SetFocus(m_hEdit);
	SetCursor(FW().ibeam);
	return true;
}

bool CEditBox::KillFocus()   // 0x4fe5f0
{
	pbwin::SetFocus(FW().mainWnd);
	SetCursor(FW().arrow);
	return true;
}

void CEditBox::MouseEnter(const POINT &)   // 0x5098f0
{
	if (!m_hover) Music_PlaySound(0x14);
	m_hover = true;
}

void CEditBox::Limit(int n) { SendMessageA(m_hEdit, EM_LIMITTEXT, (WPARAM)n, 0); }
void CEditBox::SetText(const std::string &s) { SetWindowTextA(m_hEdit, s.c_str()); }
std::string CEditBox::GetText()
{
	int n = GetWindowTextA(m_hEdit, m_text, 0x32);
	return std::string(m_text, (size_t)std::max(0, n));
}
void CEditBox::SetSel(int a, int b) { SendMessageA(m_hEdit, EM_SETSEL, (WPARAM)(intptr_t)a, (LPARAM)b); }
void CEditBox::GetSel(int &a, int &b) { SendMessageA(m_hEdit, EM_GETSEL, (WPARAM)&a, (LPARAM)&b); }

// SubclassProc 0x509930 (equivalent row). PORT: the IME calls of WM_SETFOCUS / WM_KILLFOCUS are not reproduced.
LRESULT CEditBox::SubclassProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
	ScreenFramework &f = FW();
	switch (msg) {
	case WM_PAINT:
		if (!f.editPaint) return 0;
		break;
	case WM_ERASEBKGND:
		if (!f.editPaint) return 1;
		break;
	case WM_SETCURSOR:
		SetCursor(f.ibeam);
		return 1;
	case WM_KEYDOWN:
		switch (wp) {
		case VK_TAB:
			return Dispatch(hwnd, WM_KEYDOWN, wp, lp, true);
		case VK_RETURN:
			return Dispatch(hwnd, WM_KEYDOWN, wp, lp, true);
		case VK_BACK:
		case VK_DELETE:
			f.editChanged = true;
			f.editKind = 1;
			Dispatch(hwnd, WM_KEYDOWN, wp, lp, false);
			break;
		case VK_ESCAPE:
			PostMessageA(f.mainWnd, WM_SYSCOMMAND, SC_CLOSE, 0);
			return 0;
		}
		break;
	case WM_CHAR: {
		if (f.editDbcs || IsDBCSLeadByte((BYTE)wp)) {
			f.editDbcs = !f.editDbcs;
			f.editChanged = true;
			f.editKind = 2;
			Dispatch(hwnd, WM_CHAR, wp, lp, false);
			break;
		}
		char c = (char)wp;
		WORD ct = 0;
		GetStringTypeExA(0x800, CT_CTYPE1, &c, 1, &ct);
		if (ct & (C1_ALPHA | C1_DIGIT)) {
			// ORIGINAL QUIRK kept (AS 5.1): the accepted character goes to the framework twice before the control
			Dispatch(hwnd, WM_CHAR, wp, lp, false);
			f.editChanged = true;
			f.editKind = 2;
			Dispatch(hwnd, WM_CHAR, wp, lp, false);
			break;
		}
		if (wp == VK_BACK || wp == VK_SPACE || wp == '-') {
			Dispatch(hwnd, WM_CHAR, wp, lp, false);
			break;
		}
		return 0;
	}
	case WM_SYSKEYDOWN:
	case WM_SYSKEYUP:
	case WM_SYSCOMMAND:
		PostMessageA(f.mainWnd, msg, wp, lp);
		return 0;
	case WM_MOUSEMOVE:
	case WM_LBUTTONDOWN: {
		POINT pt{(int)LOWORD(lp), (int)HIWORD(lp)};
		HWND parent = GetParent(hwnd);
		ClientToScreen(hwnd, &pt);
		ScreenToClient(parent, &pt);
		SetCursor(f.ibeam);
		Dispatch(hwnd, msg, wp, (LPARAM)((pt.y << 16) + pt.x), true);
		break;
	}
	case WM_RBUTTONDOWN:
	case WM_RBUTTONUP:
	case WM_RBUTTONDBLCLK:
		return 0;
	}
	return CallWindowProcA(f.editProc, hwnd, msg, wp, lp);
}

} // namespace pb
