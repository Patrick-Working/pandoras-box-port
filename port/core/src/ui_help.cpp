// ui_help.cpp -- pb/ui.h, milestone M7: the help dialog. CScrMediaView (TU 124, src_tu/tu124_scrmediaview.cpp, every row
// matched), CMediaDialog (TU 112, Create 0x4f6510 is a PARTIAL row: what is taken from it is checked against the retail
// pictures by tests/m7_compare.py), CHelpTopic::Show 0x5075d0 (TU 123, partial row: checked against its bytes, below, and
// the pictures). The MediaView engine (vendor) is replaced by pb::help (D-help): the owner's title is read at run time.
#include "pb/ui.h"
#include "pb/evlog.h"
#include "pb/os_files.h"
#include "pb/wide_frames.h"

#include <cmath>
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

// VC6's _ftol (0x535f0c): FISTP of a QWORD in chop mode, the low DWORD returned. A NaN or a value outside the 64-bit range
// gives the integer indefinite 0x8000000000000000, whose low DWORD is 0. (CScrMediaView::Draw divides m_pos by m_scale,
// which is -0.0 or NaN when the topic fits the box: 0 / -0.0 = NaN -> 0.)
int Ftol(double v)
{
	if (std::isnan(v) || v >= 9.2233720368547758e18 || v < -9.2233720368547758e18) return 0;
	return (int)(uint32_t)(uint64_t)(int64_t)v;
}

// The MediaView view's own placement of the topic inside its window (measured on the retail pictures, docs/HELP_FORMAT.md
// 3: the text origin lies 11 / 22 pixels from the box's left / top edge; the wrap width is 431..434 pixels)
const int kViewLeft = 0, kViewTop = 0;
// the engine's reported topic height is one row more than its lines (measured: the last row of an Image Hole box shows
// the text surface's tiled background, not the frame's tile)
const int kViewBottom = 1;

CMediaDialog *g_openHelp = nullptr;   // g_005d425c

} // namespace

// ================================================================ CScrMediaView (TU 124)
CScrMediaView::CScrMediaView(int id)   // 0x5078d0
{
	m_nId = id;
}

CScrMediaView::~CScrMediaView() = default;   // 0x507a60

bool CScrMediaView::Init(int screenId, const Surface &bmp)   // 0x507b00
{
	CScreenObject::Init(screenId, bmp);
	Directory *dir = FW().ScreensDir();
	m_tile.Load("gldt458.bmp", dir, 0, 0, 1);
	m_zoom = 1.0;
	m_hasTitle = false;
	m_pressed = -1;
	m_nHot = -1;
	m_thumbPos = 0;
	m_pos = 0;
	m_up[0].Load("60u.bmp", dir, 0, 0, 1);
	m_up[1].Load("60d.bmp", dir, 0, 0, 1);
	m_down[0].Load("61u.bmp", dir, 0, 0, 1);
	m_down[1].Load("61d.bmp", dir, 0, 0, 1);
	m_hasBar = true;
	// (SetWindowPos of the media window to the object's width x 2000, GetDeviceCaps(LOGPIXELSX): the engine's window)
	m_zoom = 1.0;
	RECT r = m_rc;
	r.right -= m_barW;
	m_text.Create(RcW(r), RcH(r), 16);
	Rect fr{r.left, r.top, r.right, r.bottom};
	m_text.FillRect(&fr, 0x2d85dd);
	return true;
}

bool CScrMediaView::Exit()   // 0x507da0
{
	CloseFile();
	m_text.Destroy();
	m_up[0].Destroy();
	m_up[1].Destroy();
	m_down[0].Destroy();
	m_down[1].Destroy();
	m_tile.Destroy();
	return true;
}

void CScrMediaView::Larger(double textZoom, double tileZoom, int barW, int barH)   // PORT (UIX1)
{
	m_textZoom = textZoom;
	if (m_tile.HasPixels()) {
		m_disc = m_tile;
		const int w = (int)std::ceil(m_disc.Width() * tileZoom), h = (int)std::ceil(m_disc.Height() * tileZoom);
		Surface t;
		m_pieces.clear();
		wideframes::Piece(m_pieces, m_disc, RECT{0, 0, m_disc.Width(), m_disc.Height()}, 0, 0, RECT{0, 0, w, h}, tileZoom);
		if (wideframes::Compose(t, w, h, nullptr, m_pieces)) m_tile = t;
		else m_pieces.clear();
	}
	for (int i = 0; i < 4; i++) m_arrowDisc[i] = i < 2 ? m_up[i] : m_down[i - 2];
	Surface a[4];
	if (!wideframes::LargerArrows(m_arrowDisc, barW, barH, a, m_arrowPieces)) return;
	for (int i = 0; i < 4; i++) (i < 2 ? m_up[i] : m_down[i - 2]) = a[i];
	m_barW = barW;
	m_barH = barH;
}

void CScrMediaView::SetRect(const RECT &r)   // 0x507e00
{
	CScreenObject::SetRect(r);
	m_rcText = r;
	m_rcText.right -= m_barW;
	m_rcWindow = m_rcText;
	m_rcText.right -= m_rcText.left;
	m_rcText.bottom -= m_rcText.top;
	m_rcText.top = 0;
	m_rcText.left = 0;
	m_rcWindow.bottom = 2000;
	RecalcScrollBar();   // (the original: when the media window exists, which it always does after AppInit)
}

void CScrMediaView::OpenFile(const std::string &name)   // 0x507ee0
{
	CloseFile();
	// path = the first disk directory of the mount table + "\" + name (MultiDirectory::FirstDiskDirName)
	std::string path;
	if (MultiDirectory *root = FW().root) path = root->FirstDiskDirName(name);
	path += "\\";
	path += name;
	std::unique_ptr<help::Title> t(new help::Title);
	if (!t->Open(path)) {
		// PORT: the engine opened the title by its host path; a title the first disk directory lacks is looked for in
		// the data root (the CD's DATA folder: help\ is not copied by the installer)
		if (!t->Open("data:\\" + name)) {
			FW().log.push_back("help title not found: " + name + " (" + t->error + ")");
			return;
		}
	}
	m_title = std::move(t);
	m_title->SetZoom(m_textZoom);
	m_hasTitle = true;
	m_rcTopic = RECT{0, 0, 0x32, 0x32};
}

void CScrMediaView::ShowTopic(const std::string &topic)   // 0x507fe0
{
	const bool found = m_title && m_title->FindTopic(topic, m_topic);
	if (m_title && !found) FW().log.push_back("help topic " + topic + ": " + m_title->error);
	Render(found);
}

void CScrMediaView::ShowText(std::vector<help::FontDesc> fonts, help::Topic topic)   // PORT (PUN1)
{
	CloseFile();
	m_title.reset(new help::Title);
	m_title->SetZoom(m_textZoom);
	m_title->SetFonts(std::move(fonts));
	m_hasTitle = true;
	m_topic = std::move(topic);
	m_long = true;
	Render(true);
}

// PORT (PUN1): the original's steps are pixels of the THUMB (10 and 100): right for a topic of a page or two; a text of many pages would jump over
// most of its rows. The position stays the thumb's, as Draw takes it, so it is rounded away from where it was
void CScrMediaView::ScrollText(int rows)
{
	if (!m_hasBar || !(m_scale > 0)) return;
	const double step = (double)rows * m_scale;
	double v = std::floor(m_pos + step + 0.5);
	if (rows && (int)v == m_pos) v += rows < 0 ? -1 : 1;
	m_pos = v < 0 ? 0 : v > m_thumbMax ? m_thumbMax : (int)v;
	m_thumbPos = m_pos;
	InvalidateRect(ScreenWnd(m_nScreenId), &m_rc, 0);
}

void CScrMediaView::Render(bool found)
{
	m_layout = help::Layout();
	int height = 0;
	if (found) {
		int view = (int)(RcW(m_rcText) * m_zoom) - kViewLeft;
		m_layout = help::LayoutTopic(*m_title, m_topic, view);
		height = m_layout.height + kViewTop + kViewBottom + (m_textZoom != 1 ? 14 : 0);   // (UIX1: room under the last line)
	}
	// (an unknown topic: the engine reported no size; the text surface has no rows)
	m_rcTopic = RECT{0, 0, RcW(m_rcWindow), height};
	m_text.Create(RcW(m_rc), height, 16);
	TileBackground();
	if (m_text.HasPixels()) {
		HDC dc = CreateSurfaceDC(m_text);
		help::PaintTopic(dc, *m_title, m_layout, kViewLeft + m_textLeft, kViewTop + m_textTop);
		DeleteDC(dc);
		// PORT14 (PORT: MediaView's MVIMAGE window drew these; vendor code, not ported): the inline pictures, each pixel of the
		// 24-bit baggage BMP written into the 16-bit text surface (Surface::SetPixel 0x47fa10 from a COLORREF)
		for (const help::Line &ln : m_layout.lines)
			for (const help::Pic &pc : ln.pics) {
				int w = 0, h = 0;
				std::vector<uint32_t> rgb;
				if (!m_title->Bitmap(pc.arg, w, h, &rgb)) continue;
				if (m_textZoom != 1) {                               // (UIX1)
					Surface one, big;
					ShownPictures v;
					one.Create(w, h, 24);
					for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) one.SetPixel((uint32_t)x, y, rgb[(size_t)y * (size_t)w + (size_t)x]);
					one.SetBitDepth(16);
					wideframes::Piece(v, one, RECT{0, 0, w, h}, 0, 0, RECT{0, 0, pc.w, pc.h}, m_textZoom);
					if (wideframes::Compose(big, pc.w, pc.h, nullptr, v)) m_text.BitBlt(kViewLeft + m_textLeft + pc.x, kViewTop + m_textTop + ln.baseline - pc.h, pc.w, pc.h, &big, 0, 0, kRopSrcCopy);
					continue;
				}
				int top = kViewTop + ln.baseline - h;
				for (int y = 0; y < h; y++)
					for (int x = 0; x < w; x++) {
						int px = kViewLeft + pc.x + x, py = top + y;
						if (px < 0 || py < 0 || px >= m_text.Width() || py >= m_text.Height()) continue;
						m_text.SetPixel((uint32_t)px, py, rgb[(size_t)y * (size_t)w + (size_t)x]);
					}
			}
	}
	RecalcScrollBar();
}

void CScrMediaView::CentreText()   // PORT (UIX1)
{
	if (m_layout.lines.empty()) return;
	m_textLeft = m_barW / 2;
	m_textTop = std::max(0, (RcH(m_rcTopic) - m_layout.lines.back().top - m_layout.lines.back().height - m_layout.lines.front().top) / 2);
	Render(true);
}

void CScrMediaView::TileBackground()   // 0x5081d0
{
	if (!m_tile.HasPixels() || m_tile.Height() <= 0) return;   // PORT: a missing tile looped for ever
	for (unsigned y = 0; y < (unsigned)m_text.Height(); y += (unsigned)m_tile.Height())
		m_text.BitBlt(0, (int)y, m_tile.Width(), m_tile.Height(), &m_tile, 0, 0, kRopSrcCopy);
}

void CScrMediaView::CloseFile()   // 0x508230
{
	m_title.reset();
	m_hasTitle = false;
}

bool CScrMediaView::ScrollUp()   // 0x508270
{
	int v = m_lineUp + m_pos;
	if (v < 0) v = 0;
	else if (v > m_thumbMax) v = m_thumbMax;
	m_pos = v;
	m_thumbPos = v;
	InvalidateRect(ScreenWnd(m_nScreenId), &m_rc, 0);
	return true;
}

bool CScrMediaView::ScrollDown()   // 0x5082f0
{
	int v = m_lineDown + m_pos;
	if (v < 0) v = 0;
	else if (v > m_thumbMax) v = m_thumbMax;
	m_pos = v;
	m_thumbPos = v;
	InvalidateRect(ScreenWnd(m_nScreenId), &m_rc, 0);
	return true;
}

LRESULT CScrMediaView::HandleMsg(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, bool)   // 0x508370
{
	POINT pt{0, 0};
	CScreen *s = FW().Scr(m_nScreenId);
	auto page = [&](int d) {
		int v = m_pos + d;
		if (v < 0) v = 0;
		else if (v > m_thumbMax) v = m_thumbMax;
		m_pos = v;
		m_thumbPos = v;
		InvalidateRect(ScreenWnd(m_nScreenId), &m_rc, 0);
	};
	switch (msg) {
	case WM_TIMER:
		if (wp != (WPARAM)m_nId) return 1;
		if (m_pressed < -1) {
			GetCursorPos(&pt);
			ScreenToClient(hwnd, &pt);
			int h = HitTestScrollBar(pt);
			if (m_pressed == h) {
				switch (h) {
				case -2: ScrollUp(); return 0;
				case -3: ScrollDown(); return 0;
				case -5: page(m_pageUp); return 0;
				case -6: page(m_pageDown); return 0;
				}
			}
		}
		break;
	case WM_LBUTTONDOWN: {
		pt.x = (int)(lp & 0xffff);
		pt.y = (int)((uint32_t)lp >> 16);
		int h = HitTestScrollBar(pt);
		switch (h) {
		case -1: m_pressed = -1; break;
		case -2: ScrollUp(); m_pressed = -2; break;
		case -3: ScrollDown(); m_pressed = -3; break;
		case -4:
			m_drag.x = pt.x - m_rcThumb.left;
			m_drag.y = pt.y - m_rcThumb.top;
			m_pressed = -4;
			SendMessageA(hwnd, WM_TIMER, (WPARAM)m_nId, 0);
			break;
		case -5:
		case -6:
			m_pressed = h;
			SendMessageA(hwnd, WM_TIMER, (WPARAM)m_nId, 0);
			break;
		default: m_pressed = h;
		}
		if (m_pressed < -1 && s) {
			s->Capture(m_nId);
			SetTimer(s->Hwnd(), (UINT_PTR)m_nId, 0xfa, nullptr);
		}
		InvalidateRect(ScreenWnd(m_nScreenId), &m_rc, 0);
		return 0;
	}
	case WM_MOUSEMOVE:
		if (m_pressed == -4) {
			pt.x = (int)(lp & 0xffff);
			pt.y = (int)((uint32_t)lp >> 16);
			SetThumbPos(pt.x, pt.y);
			if (m_long || m_textZoom != 1) InvalidateRect(ScreenWnd(m_nScreenId), &m_rc, 0);   // (0x5092d0 leaves the drawing to the next message that asks for it)
			return 0;
		}
		break;
	case WM_LBUTTONUP:
		if (m_pressed < -1 && s) {
			s->Capture(0);
			KillTimer(s->Hwnd(), (UINT_PTR)m_nId);
		}
		m_pressed = -1;
		break;
	}
	return 0;
}

int CScrMediaView::LastTopPixel() const { return m_hasBar ? std::max(0, m_textHeight - RcH(m_rc)) : 0; }   // PORT (LST1)
void CScrMediaView::ShowFromPixel(int y)
{
	m_exact = std::min(std::max(0, y), LastTopPixel());
	m_exactAt = m_pos = m_thumbPos = std::min(m_thumbMax, (int)std::floor(m_exact * (double)m_scale + .5));
	InvalidateRect(ScreenWnd(m_nScreenId), &m_rc, 0);
}

int CScrMediaView::ScrolledBy() const { return m_exactAt >= 0 && m_exactAt == m_pos ? m_exact : m_scale > 0 ? Ftol((double)((float)m_pos / m_scale)) : 0; }   // PORT (HDG1), as Draw

void CScrMediaView::Shown(ShownPictures &o) const   // PORT (HDG1): the tiles under the text, as Draw and TileBackground lay them; then the arrows
{
	const int th = m_tile.Height(), off = ScrolledBy(), w = std::min(m_tile.Width(), m_text.Width());
	if (!m_tile.HasPixels() || th <= 0 || off < 0) return;
	const int end = std::min((int)m_rc.bottom, (int)m_rc.top + m_text.Height() - off);
	for (int y = m_rc.top - off % th; y < end; y += th) {
		if (!m_pieces.empty()) wideframes::AddPieces(o, m_pieces, m_tile, m_rc.left, y, false);   // (one piece)
		else AddShown(o, m_tile, m_rc.left, y);
		o.back().ground = m_pieces.size() == 1 && !o.back().flip;
		RECT &c = o.back().clip;
		c = RECT{c.left, std::max(c.top, m_rc.top), m_rc.left + w, std::min((int)c.bottom, end)};
	}
	if (!m_hasBar) return;
	const int u = m_pressed == -2 && m_nHot == -2, d = m_pressed == -3 && m_nHot == -3;
	if (!m_arrowPieces[0].empty()) {
		wideframes::AddPieces(o, m_arrowPieces[u], m_up[u], m_rc.right - m_barW, m_rc.top, false);
		wideframes::AddPieces(o, m_arrowPieces[2 + d], m_down[d], m_rc.right - m_barW, m_rc.bottom - m_barH, false);
		return;
	}
	AddShown(o, m_up[m_pressed == -2 && m_nHot == -2], m_rc.right - m_barW, m_rc.top);
	AddShown(o, m_down[m_pressed == -3 && m_nHot == -3], m_rc.right - m_barW, m_rc.bottom - m_barH);
}

bool CScrMediaView::Draw(const PAINTSTRUCT &ps)   // 0x508930
{
	(void)ps;   // (a zero paint rectangle: the original filled in the media window's size; nothing reads it after)
	int th = m_tile.Height();
	int y = m_rc.bottom - th;
	if (y < m_rc.top) y = m_rc.top;
	else if (y > m_rc.bottom) y = m_rc.bottom;
	int h = RcH(m_rc);
	if (th < 0) h = 0;
	else if (th <= h) h = th;
	m24.BitBlt(m_rc.left, y, m_tile.Width(), h, &m_tile, 0, 0, kRopSrcCopy);
	m24.BitBlt(m_rc.left, m_rc.top, m_text.Width(), RcH(m_rc), &m_text, 0, ScrolledBy(), kRopSrcCopy);
	if (m_hasBar) {
		RECT r{m_rc.right - m_barW, m_rc.top, m_rc.right, m_rc.bottom};
		Rect fr{r.left, r.top, r.right, r.bottom};
		m24.FillRect(&fr, 0xf356f);
		r = RECT{m_rc.right - m_barW, m_rc.top, m_rc.right, m_rc.top + m_barH};
		m24.BitBlt(r.left, r.top, RcW(r), RcH(r), (m_pressed == -2 && m_nHot == -2) ? &m_up[1] : &m_up[0], 0, 0, kRopSrcCopy);
		r = RECT{m_rc.right - m_barW, m_rc.bottom - m_barH, m_rc.right, m_rc.bottom};
		m24.BitBlt(r.left, r.top, RcW(r), RcH(r), (m_pressed == -3 && m_nHot == -3) ? &m_down[1] : &m_down[0], 0, 0, kRopSrcCopy);
		HDC dc = CreateSurfaceDC(m24);
		DrawScrollBar(dc, m_nHot == -4, m_pressed == -4);
		DeleteDC(dc);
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

int CScrMediaView::HitTestScrollBar(const POINT &p)   // 0x508c40
{
	if (m_textZoom != 1 && !m_hasBar) return -1;                // (UIX1: the original presses arrows that are not there)
	RECT r{m_rc.right - m_barW, m_rc.top, m_rc.right, m_rc.top + m_barH};
	if (PtInRect(&r, p)) return -2;
	r = RECT{m_rc.right - m_barW, m_rc.bottom - m_barH, m_rc.right, m_rc.bottom};
	if (PtInRect(&r, p)) return -3;
	if (PtInRect(&m_rcThumb, p)) return -4;
	if (PtInRect(&m_rcAbove, p)) return -5;
	return PtInRect(&m_rcBelow, p) ? -6 : -1;
}

void CScrMediaView::RecalcScrollBar()   // 0x508d30
{
	m_pageDown = 100;
	m_pageUp = -100;
	m_lineDown = 10;
	m_lineUp = -10;
	m_textHeight = m_text.Height();
	m_track = RcH(m_rc) - 2 * m_barH;
	if (m_track + 2 * m_barH < m_textHeight) {
		m_thumbHeight = (int)((double)m_track / (double)m_textHeight * (double)m_track);
		m_hasBar = true;
	} else {
		m_hasBar = false;
		m_thumbHeight = m_track;
	}
	if (m_thumbHeight < 10) m_thumbHeight = 10;
	m_thumbMax = m_track - m_thumbHeight;
	float d = (float)(m_textHeight - RcH(m_rc));
	m_scale = (float)m_thumbMax / d;
	m_thumbPos = 0;
	m_exactAt = -1;
	if ((m_long || m_textZoom != 1) && m_scale > 0) {   // PORT (PUN1): the arrows about three lines, a page the box less a line (see ScrollText)
		m_lineDown = std::max(1, (int)(45 * m_textZoom * m_scale));
		m_pageDown = std::max(1, (int)((RcH(m_rc) - 15 * m_textZoom) * m_scale));
		m_lineUp = -m_lineDown;
		m_pageUp = -m_pageDown;
	}
}

void CScrMediaView::DrawScrollBar(HDC dc, bool hot, bool pressed)   // 0x508e20
{
	RECT rc{m_rc.right - m_barW, m_rc.top + m_barH, m_rc.right - 1, 0};
	if (m_thumbPos < 0) m_thumbPos = 0;
	if (m_thumbPos > m_thumbMax) m_thumbPos = m_thumbMax;
	rc.top += m_thumbPos;
	rc.bottom = m_thumbHeight + rc.top;
	m_rcThumb = rc;
	m_rcBelow.top = rc.bottom;
	m_rcBelow.bottom = m_rc.bottom - m_barH;
	m_rcAbove.bottom = rc.top;
	m_rcBelow.left = rc.left;
	m_rcAbove.left = rc.left;
	m_rcBelow.right = rc.right;
	m_rcAbove.right = rc.right;
	m_rcAbove.top = m_rc.top + m_barH;
	HPEN p0, p1, p2, p3, p4;
	if (pressed) {
		p4 = CreatePen(PS_SOLID, 1, 0x131);
		p3 = CreatePen(PS_SOLID, 1, 0x6faee7);
		p2 = CreatePen(PS_SOLID, 1, 0x5798db);
		p1 = CreatePen(PS_SOLID, 1, 0x3d8e);
		p0 = CreatePen(PS_SOLID, 1, 0x2375);
	} else {
		p0 = CreatePen(PS_SOLID, 1, 0x131);
		p1 = CreatePen(PS_SOLID, 1, 0x6faee7);
		p2 = CreatePen(PS_SOLID, 1, 0x5798db);
		p3 = CreatePen(PS_SOLID, 1, 0x3d8e);
		p4 = CreatePen(PS_SOLID, 1, 0x2375);
	}
	HBRUSH br = CreateSolidBrush(0x2874c4);
	HGDIOBJ old = SelectObject(dc, p0);
	MoveToEx(dc, rc.left, rc.top, nullptr);
	LineTo(dc, rc.right, rc.top);
	LineTo(dc, rc.right, rc.bottom);
	LineTo(dc, rc.left, rc.bottom);
	LineTo(dc, rc.left, rc.top);
	SelectObject(dc, p1);
	MoveToEx(dc, rc.right - 1, rc.top + 1, nullptr);
	LineTo(dc, rc.left + 1, rc.top + 1);
	LineTo(dc, rc.left + 1, rc.bottom - 1);
	SelectObject(dc, p2);
	MoveToEx(dc, rc.right - 2, rc.top + 2, nullptr);
	LineTo(dc, rc.left + 2, rc.top + 2);
	LineTo(dc, rc.left + 2, rc.bottom - 2);
	SelectObject(dc, p3);
	MoveToEx(dc, rc.right - 1, rc.top + 1, nullptr);
	LineTo(dc, rc.right - 1, rc.bottom - 1);
	LineTo(dc, rc.left + 1, rc.bottom - 1);
	SelectObject(dc, p4);
	MoveToEx(dc, rc.right - 2, rc.top + 2, nullptr);
	LineTo(dc, rc.right - 2, rc.bottom - 2);
	LineTo(dc, rc.left + 2, rc.bottom - 2);
	InflateRect(&rc, -3, -3);
	rc.right += 1;
	rc.bottom += 1;
	FillRect(dc, &rc, br);
	SelectObject(dc, old);
	DeleteObject(p0);
	DeleteObject(p1);
	DeleteObject(p2);
	DeleteObject(p3);
	DeleteObject(p4);
	DeleteObject(br);
	rc.bottom -= 1;
	rc.right -= 1;
	InflateRect(&rc, 3, 3);
	if (hot) {
		m24.Bevel(&rc, true);
		InflateRect(&rc, -1, -1);
		m24.Bevel(&rc, true);
		InflateRect(&rc, -1, -1);
		m24.Bevel(&rc, true);
		InflateRect(&rc, -1, -1);
		m24.Bevel(&rc, true);
	}
}

void CScrMediaView::MouseEnter(const POINT &p)   // 0x5091d0
{
	int old = m_nHot;
	int i = HitTestScrollBar(p);
	if (m_pressed != -1 && i != m_pressed && m_pressed < 0) m_nHot = -1;
	else m_nHot = i;
	if (old != m_nHot) {
		Music_PlaySound(0x14);
		InvalidateRect(ScreenWnd(m_nScreenId), &m_rc, 0);
	}
}

void CScrMediaView::MouseLeave(const POINT &)   // 0x509270
{
	m_nHot = -1;
	InvalidateRect(ScreenWnd(m_nScreenId), &m_rc, 0);
}

void CScrMediaView::SetThumbPos(int, int y)   // 0x5092d0
{
	y -= m_drag.y;
	int hi = (m_rcThumb.top - m_rcThumb.bottom) - m_barH + m_rc.bottom;
	int lo = m_rc.top + m_barH;
	if (y < lo) y = lo;
	else if (y > hi) y = hi;
	m_thumbPos = m_pos = y - m_barH - m_rc.top;
}

// ================================================================ CMediaDialog (TU 112)
CMediaDialog::CMediaDialog(int screenId, const std::string &file, const std::string &topic, int type)   // 0x4f63e0
	: CMessageDialog(screenId, 0u, type), m_file(file), m_topic(topic)
{
	// PORT14 (docs/EVENT_LOG.md v5): the box's file and topic at the one point both the city's reward boxes (ShowMedia 0x4f6ec0) and
	// the help window (CHelpTopic::Show 0x5075d0) pass; the hook reads the same constructor's arguments
	if (evlog::On()) evlog::Emit("media", 0x4f63e0, std::to_string(screenId) + " " + evlog::Q(file) + " " + evlog::Q(topic) + " " + std::to_string(type));
}

HWND CMediaDialog::Create(RECT rc)   // 0x4f6510 (partial row)
{
	ScreenFramework &f = FW();
	CScreen *s = f.Scr(m_screenId);
	if (!s) return nullptr;
	s->m_busy = true;
	HWND h = CMessageDialog::Create(rc);
	if (!h) return nullptr;
	s->m_busy = true;
	// the view object 0x4e2, registered in the object registry (f_004fbf00) and added to the dialog's screen
	std::unique_ptr<CScreenObject> &slot = f.objects[0x4e2];
	slot.reset(new CScrMediaView(0x4e2));
	m_view = static_cast<CScrMediaView *>(slot.get());
	if (m_wide.HasPixels()) {                                    // PORT (UIX1): letters, pictures and leather 1.5 times as large; what is too long scrolls
		constexpr int bar = 38, arrow = 46;
		RECT at{kWideSide, kWideTop, kWideW - kWideSide, 2000};
		m_view->SetRect(at);
		s->AddObject(0x4e2);
		m_view->Larger(kWideZoom, kWideZoom, bar, arrow);
		m_view->SetRect(at);
		Fill();
		const int need = RcH(m_view->m_rcTopic), most = kWideMost - kWideTop - kWideFoot;
		if (need <= most) m_view->CentreText();
		if (!WideFrame(std::max(48, std::min(need, most)))) return h;
		m14.Create(m_wide.Width(), m_wide.Height(), 16);
		Resize(RECT{0, 0, m_wide.Width(), m_wide.Height()});
		CenterOnMain();
		LayoutButtons();
		at.bottom = m_wide.Height() - kWideFoot;
		m_view->SetRect(at);
		InvalidateRect(h, nullptr, 0);
		InvalidateRect(f.mainWnd, nullptr, 0);
		s->m_busy = false;
		return h;
	}
	m_view->SetRect(RECT{m_left.Width(), 10, m_top.Width() - m_right.Width(), 2000});
	s->AddObject(0x4e2);
	Fill();
	unsigned n = (unsigned)RcH(m_view->m_rcTopic);
	unsigned lh = (unsigned)std::max(1, m_left.Height());   // PORT: a missing frame bitmap divided by zero
	unsigned rows = n / lh;
	if (lh * rows != n) rows++;
	m_rows = rows;
	if (m_rows > 0x17) m_rows = 0x17;
	int w = m_top.Width();
	int hh = m_left.Height() * (int)m_rows + m_top.Height() + m_bottom.Height();
	m14.Create(w, hh, 16);
	Resize(RECT{0, 0, w, hh});
	CenterOnMain();
	LayoutButtons();
	m_view->SetRect(RECT{m_left.Width(), m_top.Height(), w - m_right.Width(), hh - m_bottom.Height()});
	InvalidateRect(h, nullptr, 0);
	InvalidateRect(f.mainWnd, nullptr, 0);
	s->m_busy = false;
	return h;
}

bool CMediaDialog::Scrolls() const { return m_wide.HasPixels(); }

LRESULT CMediaDialog::WindowProc(HWND h, UINT msg, WPARAM wp, LPARAM lp, bool def)   // PORT
{
	if (Scrolls() && ScrollKeys(msg, wp)) return 0;
	return CMessageDialog::WindowProc(h, msg, wp, lp, def);
}

bool CMediaDialog::ScrollKeys(UINT msg, WPARAM wp)   // PORT (PUN1)
{
	if (!m_view) return false;
	const int line = (int)(15 * m_view->m_textZoom), page = RcH(m_view->m_rc) - line;
	int by = 0;
	if (msg == WM_MOUSEWHEEL) {
		m_view->ScrollText(-(SHORT)(wp >> 16) * 3 * line / WHEEL_DELTA);
		return true;
	}
	if (msg != WM_KEYDOWN) return false;
	switch (wp) {
	case VK_UP: by = -line; break;
	case VK_DOWN: by = line; break;
	case VK_PRIOR: by = -page; break;
	case VK_NEXT: by = page; break;
	case VK_HOME: by = -1000000; break;
	case VK_END: by = 1000000; break;
	}
	if (by) m_view->ScrollText(by);
	return by != 0;
}

void CMediaDialog::Fill()
{
	m_view->OpenFile(m_file);
	m_view->ShowTopic(m_topic);
}

bool CMediaDialog::Destroy()   // 0x4f67d0
{
	ScreenFramework &f = FW();
	if (CScreen *s = f.Scr(m_screenId)) s->RemoveObject(0x4e2);
	f.objects.erase(0x4e2);   // f_004fbe40: unregistered and deleted
	m_view = nullptr;
	return CMessageDialog::Destroy();
}

// ================================================================ CHelpTopic::Show (TU 123)
// 0x5075d0, a PARTIAL row (36 of 365 bytes): its text was checked against the exe's bytes here (disassembly read for
// M7): an empty file name returns false; while a help dialog is open nothing happens (true); else the wait cursor, a
// CMediaDialog(0x386, "help\pandora.m20" (exe literal 0x5b28e4), the file name up to its last '.', 0x40000000) is
// opened (OpenDialog 0x4f9560), the arrow cursor, sound 0x18, RunModal 0x4f9700, the dialog deleted (its scalar
// deleting destructor, slot 3), true.
bool ShowHelpTopic(const std::string &file)
{
	ScreenFramework &f = FW();
	if (file.empty()) return false;
	if (g_openHelp) return true;
	size_t dot = file.rfind('.');
	std::string topic = dot == std::string::npos ? std::string() : file.substr(0, dot);   // Left(ReverseFind('.'))
	SetCursor(f.wait);
	std::unique_ptr<CMediaDialog> d(new CMediaDialog(0x386, "help\\pandora.m20", topic, 0x40000000));
	g_openHelp = d.get();
	try {
		OpenDialog(d.get());
		SetCursor(f.arrow);
		Music_PlaySound(0x18);
		RunModal(d.get());
	} catch (const std::exception &e) {
		f.log.push_back(std::string("help dialog: ") + e.what());
	}
	if (d->m_hWnd) DropDialogWindow(d.get());   // PORT: a loop ended by WM_QUIT left the window (tu123: delete, no CloseDialog)
	g_openHelp = nullptr;
	return true;
}

} // namespace pb
