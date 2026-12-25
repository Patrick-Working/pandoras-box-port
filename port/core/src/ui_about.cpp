// ui_about.cpp -- APP1: the two text boxes of the options dialog: the credits (CCreditsDialog 0x411d80, vtable 0x5861dc, screen 0x4b1,
// src_tu/tu003_credits.cpp) and About (CAboutDialog 0x401030, vtable 0x58600c, screen 0x4b2, src_tu/tu000_about.cpp).
// PORT: the About box of the original also showed the product ID it read from the registry (string 0x41c with the value PID).
// The port has no product ID: the line is left out, nothing is read and nothing is stored.
#include "pb/story.h"
#include "pb/multi.h"
#include "pb/surface_gdi.h"
#include "pb/text_layout.h"
#include "pb/wide_frames.h"

#include <stdexcept>

namespace pb {

using namespace pbwin;

namespace {

const RECT kCreditsRect{0x1a, 0x24, 0x1cc, 0x14a};   // g_005ba3b8
const RECT kAboutRect{0x1a, 0x24, 0x23f, 0x14a};     // g_005b9d90

void MoveLabel(unsigned id)   // both Creates: the OK button's label two pixels down
{
	CScreenObject *o = FW().Obj(id);
	if (!o || o->Type() != 1) return;
	CButton *b = static_cast<CButton *>(o);
	b->txt.y += 2;
	if (b->m_bShown) b->Invalidate();
}

// PORT (UIX1, docs/PORT_SIZES.md): the wide view's box is as high as OPTIONS under it, its button 48 high
void WideOk(unsigned id)
{
	if (auto *b = dynamic_cast<CButton *>(FW().Obj(id))) wideframes::LargerButton(*b, RECT{26, 462, 206, 462 + wideframes::kButtonH});
}

class CCreditsDialog : public CScrDialog {
public:
	explicit CCreditsDialog(int id) : CScrDialog(id) {}   // 0x411d80
	HWND Create(RECT rc) override                          // 0x411f40
	{
		m_fontText = MakeFontFromStrings(0x1f, 0x20, 0x23, 0x24, -18);
		m_fontHead = MakeFontFromStrings(0x1f, 0x26, 0x23, 0x24, -18);
		HWND h = CScrDialog::Create(rc);
		if (!h) return nullptr;
		MoveLabel(0x4b9);
		if (g_wideScreens) WideOk(0x4b9);
		std::string text;
		MultiFile f;
		if (TheApp().root && f.Open("credits.dat", TheApp().root, false)) {
			text.resize(f.Size());
			if (!text.empty() && !f.Read(&text[0], (uint32_t)text.size())) text.clear();
			f.Close();
		}
		text = text.substr(0, text.find('\0'));
		Render(text);
		if (g_wideScreens) m_rc.bottom += wideframes::kBoxMore;
		m_y = m_rc.top - m_rc.bottom + 0x15;
		SetTimer(h, (UINT_PTR)m_screenId, 100, nullptr);
		return h;
	}
	// one line per 21 pixels, centred; a line "%x...%x" is a heading (its first two and last two characters are marks)
	void Render(const std::string &t)
	{
		int lines = 3;
		for (char c : t)
			if (c == '\r') lines++;
		const int w = kCreditsRect.right - kCreditsRect.left;
		m_surf.Create(w, lines * 0x15, 16);
		m_surf.Clear(0);
		HDC dc = CreateSurfaceDC(m_surf);
		HGDIOBJ old = SelectObject(dc, (HGDIOBJ)m_fontHead);
		SetTextAlign(dc, TA_BASELINE | TA_CENTER);
		SetBkColor(dc, 0);
		SetBkMode(dc, TRANSPARENT);
		int y = 0x15;
		for (size_t p = 0; p <= t.size();) {
			size_t e = t.find('\r', p);
			if (e == std::string::npos) e = t.size();
			bool head = p < t.size() && t[p] == '%';
			size_t s = head ? p + 2 : p;
			int n = (int)e - (int)s - (head ? 2 : 0);
			SelectObject(dc, (HGDIOBJ)(head ? m_fontHead : m_fontText));
			// PORT: the text before the first line end is a heading in the shipped file; without one the original drew it in the heading's look
			SetTextColor(dc, head ? (g_wideScreens && !wideframes::g_plantEdge == 1 ? wideframes::kCreditsHead : 0x82475) : 0x51b5fb);
			if (n > 0) TextOutA(dc, w >> 1, y, t.data() + s, n);
			y += 0x15;
			p = e + 2;   // "\r\n"
		}
		SelectObject(dc, old);
		DeleteDC(dc);
	}
	LRESULT WindowProc(HWND h, UINT msg, WPARAM wp, LPARAM lp, bool def) override   // 0x411e60
	{
		if (msg == WM_TIMER) {
			if (wp != (WPARAM)m_screenId) return 1;
			m_y++;
			if (m_y > m_surf.Height()) m_y = m_rc.top - m_rc.bottom;
			InvalidateRect(h, &m_rc, 0);
		}
		return CScrDialog::WindowProc(h, msg, wp, lp, def);
	}
	bool PaintDlg(const PAINTSTRUCT &ps) override   // 0x411ee0
	{
		CScrDialog::PaintDlg(ps);
		// the visible part of the credits: rows above the first and below the last one leave the picture as it is (BitBlt clips them)
		const int h = m_rc.bottom - m_rc.top, w = m_rc.right - m_rc.left;
		int from = m_y < 0 ? -m_y : 0, to = m_surf.Height() - m_y < h ? m_surf.Height() - m_y : h;
		if (to > from) m14.BitBlt(m_rc.left, m_rc.top + from, w, to - from, &m_surf, 0, m_y + from, kRopSrcCopy);
		return true;
	}
	bool Destroy() override
	{
		if (m_hWnd) KillTimer(m_hWnd, (UINT_PTR)m_screenId);
		if (m_fontText) DeleteObject(m_fontText);
		if (m_fontHead) DeleteObject(m_fontHead);
		m_fontText = m_fontHead = nullptr;
		return CScrDialog::Destroy();
	}
	void Wider(CScreen &content) override { wideframes::LongerScreen(content, 200, wideframes::kBoxMore); }
private:
	Surface m_surf;
	RECT m_rc = kCreditsRect;
	int m_y = 0;
	HFONT m_fontText = nullptr, m_fontHead = nullptr;
};

int AboutEm() { return g_wideScreens ? -18 : -14; }
int AboutFirst() { return g_wideScreens ? 0x30 : 0x28; }

class CAboutDialog : public CScrDialog {
public:
	explicit CAboutDialog(int id) : CScrDialog(id) {}   // 0x401030
	HWND Create(RECT rc) override                        // 0x401270
	{
		m_font = MakeFontFromStrings(0x1f, 0x20, 0x23, 0x24, AboutEm());   // (the second font of the original is the same and never used)
		HWND h = CScrDialog::Create(rc);
		if (!h) return nullptr;
		MoveLabel(0x4ba);
		if (g_wideScreens) WideOk(0x4ba);
		m_text = g_aboutStandIn.empty() ? AboutText() : g_aboutStandIn;
		m_layout.SetFonts(m_font, nullptr);
		m_layout.SetText(m_text);
		HDC dc = CreateSurfaceDC(m14);
		m_layout.Wrap(dc, kAboutRect.right - kAboutRect.left);
		DeleteDC(dc);
		return h;
	}
	bool PaintDlg(const PAINTSTRUCT &ps) override   // 0x401140
	{
		bool r = CScrDialog::PaintDlg(ps);
		HDC dc = CreateSurfaceDC(m14);
		SetTextAlign(dc, TA_CENTER | TA_BASELINE);
		SetTextColor(dc, 0x51b5fb);
		SetBkColor(dc, 0);
		SetBkMode(dc, TRANSPARENT);
		HGDIOBJ old = SelectObject(dc, (HGDIOBJ)m_font);
		int y = AboutFirst();
		for (const TlLine &l : m_layout.Lines()) {
			if (l.Len() != 1) TextOutA(dc, m14.Width() >> 1, y, m_text.data() + l.first, l.Len());   // a one-byte line (a CR) is not drawn
			y += m_layout.LineHeight() + 3;
		}
		SelectObject(dc, old);
		DeleteDC(dc);
		return r;
	}
	bool Destroy() override
	{
		if (m_font) DeleteObject(m_font);
		m_font = nullptr;
		return CScrDialog::Destroy();
	}
	void Wider(CScreen &content) override { wideframes::LongerScreen(content, 200, wideframes::kBoxMore); }
private:
	std::string m_text;
	TextLayout m_layout;
	HFONT m_font = nullptr;
};

void Run(CScrDialog *d, const char *what)
{
	try {
		OpenDialog(d);
		RunModal(d);
	} catch (const std::exception &e) {
		FW().log.push_back(std::string(what) + ": " + e.what());
	}
	if (d->m_hWnd) DropDialogWindow(d);   // PORT: WM_QUIT ended the loop
}

} // namespace

std::string AboutText()
{
	std::string t;
	for (uint32_t id : {0x41au, 0x41bu, 0x41du, 0x41eu, 0x41fu, 0x420u, 0x421u, 0x42fu})   // PORT: not 0x41c, the product ID
		t += LangString(id) + "\r";
	return t;
}

std::string g_aboutStandIn;

AboutSize MeasureAbout()
{
	static Surface one(1, 1, 16);
	const std::string t = AboutText();
	TextLayout l;
	HFONT f = MakeFontFromStrings(0x1f, 0x20, 0x23, 0x24, AboutEm());
	HDC dc = CreateSurfaceDC(one);
	l.SetFonts(f, nullptr);
	l.SetText(t);
	l.Wrap(dc, kAboutRect.right - kAboutRect.left);
	AboutSize z{(int)l.Lines().size(), 0, AboutFirst(), 0};
	int y = z.first;
	HGDIOBJ old = SelectObject(dc, (HGDIOBJ)f);
	for (const TlLine &n : l.Lines()) {
		SIZE s{0, 0};
		if (n.Len() != 1) { GetTextExtentPoint32A(dc, t.data() + n.first, n.Len(), &s); z.last = y; }
		z.width = std::max(z.width, (int)s.cx);
		y += l.LineHeight() + 3;
	}
	SelectObject(dc, old);
	DeleteDC(dc);
	DeleteObject(f);
	return z;
}

void ShowCreditsDialog()   // 0x4279b0 (command 0x2cc)
{
	CCreditsDialog d(0x4b1);
	Run(&d, "credits dialog");
}

void ShowAboutDialog()   // 0x427a30 (command 0x2cd)
{
	CAboutDialog d(0x4b2);
	Run(&d, "about dialog");
}

} // namespace pb
