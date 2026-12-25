// ui_eula.cpp -- PUN1 (docs/PORT_PUNCH.md 3): the "EULA" button of the Options dialog (command 0x2cb, 0x427960).
// PORT: the original minimized its window and opened the disc's eula.rtf with the program Windows has for it (WordPad). The port shows the
// text of the player's own file in the box of the quick help: CMediaDialog (screen 0x386) with its scroll bar; also the wheel and the
// keys; Esc or the box's button closes it. No text of the file is part of the port.
#include "pb/help.h"
#include "pb/os_files.h"
#include "pb/rtf.h"
#include "pb/story.h"
#include "pb/ui.h"
#include "pb/wide_frames.h"

#include <algorithm>

namespace pb {

using namespace pbwin;

namespace {

// the paragraphs as a topic of the help engine: the fonts are the eight looks of the titles' small text (bold 1, italic 2, underlined 4)
void ToTopic(const std::vector<RtfPara> &paras, std::vector<help::FontDesc> &fonts, help::Topic &topic)
{
	for (int i = 0; i < 8; i++) {
		help::FontDesc f;
		f.face = "Book Antiqua";
		f.height = -9;
		f.weight = i & 1 ? 700 : 400;
		f.italic = i & 2 ? 1 : 0;
		f.underline = i & 4 ? 1 : 0;
		fonts.push_back(f);
	}
	for (const RtfPara &p : paras) {
		help::Record r;
		r.info.align = p.align;
		const int edge = g_wideScreens ? 160 : 0;                    // (UIX1: not right at the frame)
		r.info.leftIndent = std::max(0, p.left) + edge;
		r.info.rightIndent = std::max(0, p.right) + edge;
		r.info.firstIndent = std::max(-r.info.leftIndent, p.first);
		// (a record's space counts twice in LayoutTopic: once for its closing string)
		r.info.spaceBefore = std::max(0, p.before) / 2 + (g_wideScreens && topic.records.empty() ? 80 : 0);
		r.info.spaceAfter = std::max(0, p.after) / 2;
		if (p.first < 0) r.info.tabs.push_back(p.left + edge);   // the text after a hanging number starts at the indent
		int font = 0;
		auto add = [&](help::Item::Kind k, const std::string &text) {
			help::Item it;
			it.kind = k;
			it.text = text;
			it.font = font;
			r.items.push_back(it);
		};
		for (const RtfRun &run : p.runs) {
			font = (run.bold ? 1 : 0) | (run.italic ? 2 : 0) | (run.underline ? 4 : 0);
			std::string s;
			for (char c : run.text) {
				if (c != '\t' && c != '\n') { s += c; continue; }
				if (!s.empty()) add(help::Item::Text, s);
				s.clear();
				add(c == '\t' ? help::Item::Tab : help::Item::LineBreak, "");
			}
			if (!s.empty()) add(help::Item::Text, s);
		}
		add(help::Item::ParEnd, "");
		topic.records.push_back(std::move(r));
	}
}

class CEulaDialog : public CMediaDialog {
public:
	explicit CEulaDialog(std::vector<RtfPara> paras) : CMediaDialog(0x386, 0x40000000), m_paras(std::move(paras)) {}
	bool OnEscape() override
	{
		PostMessageA(m_hWnd, PB_WM_ENDMODAL, 0, 0);
		return true;
	}
protected:
	void Fill() override
	{
		std::vector<help::FontDesc> fonts;
		help::Topic topic;
		ToTopic(m_paras, fonts, topic);
		m_view->ShowText(std::move(fonts), std::move(topic));
	}
	bool Scrolls() const override { return true; }
private:
	std::vector<RtfPara> m_paras;
};

// ---- PORT (UIX1; the owner, 2026-12-24): "Port Info" in place of "Eula" in the wide view: what this program is, in the same box
const char *const kPortPage = "github.com/Patrick-Working/pandoras-box-port";

struct PageMaker {
	std::vector<help::FontDesc> fonts;
	help::Topic topic;
	enum { kPlain, kBold, kTitle, kLink };
	PageMaker()
	{
		for (int i = 0; i < 4; i++) {
			help::FontDesc f;
			f.face = "Book Antiqua";
			f.height = i == kTitle ? -14 : -9;
			f.weight = i == kBold || i == kTitle ? 700 : 400;
			f.underline = i == kLink;
			if (i == kLink) f.color = 0x00065a;                    // (a dark red, 0xBBGGRR)
			fonts.push_back(f);
		}
	}
	void Line(const std::string &text, int font = kPlain, int before = 0, int align = 0, bool bullet = false)
	{
		help::Record r;
		r.info.align = align;
		r.info.leftIndent = bullet ? 480 : 240;
		r.info.rightIndent = 240;
		r.info.firstIndent = bullet ? -180 : 0;
		r.info.spaceBefore = before / 2;                             // (a record's space counts twice: LayoutTopic)
		if (bullet) r.info.tabs.push_back(480);
		auto add = [&](help::Item::Kind k, const std::string &t) {
			help::Item it;
			it.kind = k;
			it.text = t;
			it.font = font;
			r.items.push_back(it);
		};
		if (bullet) { add(help::Item::Text, "\x95"); add(help::Item::Tab, ""); }
		add(help::Item::Text, text);
		add(help::Item::ParEnd, "");
		topic.records.push_back(std::move(r));
	}
};

class CPortInfoDialog : public CMediaDialog {
public:
	CPortInfoDialog() : CMediaDialog(0x4b0, 4) {}                // (two buttons: their words below)
	HWND Create(RECT rc) override
	{
		HWND h = CMediaDialog::Create(rc);
		const std::pair<unsigned, const char *> words[2] = {{0x4b1, "Microsoft's License"}, {0x4b2, "OK"}};
		for (const auto &w : words)
			if (auto *b = dynamic_cast<CButton *>(FW().Obj(w.first))) {
				b->m_label = w.second;
				b->m_status = w.first == 0x4b1 ? "Click to read the license on your game disc." : "";
			}
		WideButtons({0x4b1, 0x4b2}, 0x4b2);
		return h;
	}
	bool OnEscape() override
	{
		PostMessageA(m_hWnd, PB_WM_ENDMODAL, 7, 0);
		return true;
	}
	// a press on the address: 67 high as every finger's place, let go where it began
	LRESULT WindowProc(HWND h, UINT msg, WPARAM wp, LPARAM lp, bool def) override
	{
		if (msg == WM_LBUTTONDOWN || msg == WM_LBUTTONUP) {
			const POINT p{(int)(SHORT)LOWORD(lp), (int)(SHORT)HIWORD(lp)};
			RECT r;
			const bool on = LinkRect(r) && PtInRect(&r, p);
			const bool open = on && m_onLink && msg == WM_LBUTTONUP && m_view->ScrolledBy() == m_scrolled;   // (not when the text was moved with this press)
			if (g_linkPlant && on && msg == (g_linkPlant == 1 ? WM_LBUTTONDOWN : WM_LBUTTONUP) && g_openAddress) g_openAddress(std::string("https://") + kPortPage);
			m_onLink = on && msg == WM_LBUTTONDOWN;
			if (m_onLink) m_scrolled = m_view->ScrolledBy();
			if (open) {
				FW().log.push_back(std::string("open https://") + kPortPage);
				if (g_openAddress) g_openAddress(std::string("https://") + kPortPage);
				return 0;
			}
		}
		return CMediaDialog::WindowProc(h, msg, wp, lp, def);
	}
	bool LinkRect(RECT &r) const                                    // (false: scrolled out of the box)
	{
		if (!m_view) return false;
		const RECT &v = m_view->m_rc;
		for (const help::Line &l : m_view->m_layout.lines)
			for (const help::Run &q : l.runs) {
				if (q.font != PageMaker::kLink) continue;
				const int y = v.top + m_view->m_textTop + l.top + l.height / 2 - m_view->ScrolledBy(), x = v.left + m_view->m_textLeft + l.x0;
				if (y < v.top || y >= v.bottom) return false;
				r = RECT{x - 12, std::max((LONG)(y - 33), v.top), x + l.width + 12, std::min((LONG)(y + 34), v.bottom)};
				return true;
			}
		return false;
	}
protected:
	void Fill() override
	{
		PageMaker p;
		const PortFacts f = g_portFacts ? g_portFacts() : PortFacts();
		p.Line("Port Info", PageMaker::kTitle, 120, 2);
		p.Line("Pandora's Box, 64-Bit Source Port" + (f.version.empty() ? std::string() : ", version " + f.version), PageMaker::kBold, 160);
		p.Line("View: wide. HD graphics: " + (f.hd.empty() ? std::string("none loaded") : f.hd) + ".");
		p.Line("A port made by fans, so that the game of 1999 plays on today's computers and phones. It is not made or supported by Microsoft. "
			"The game and its art belong to Microsoft; nothing of them comes with this program, which plays your own disc.", PageMaker::kPlain, 160);
		p.Line("On the web", PageMaker::kBold, 200);
		p.Line(kPortPage, PageMaker::kLink);
		p.Line("To report a fault", PageMaker::kBold, 200);
		p.Line("Open that page, choose Issues, then New Issue. Write what you did, what you saw, and the version above.");
		p.Line("Open-source parts and their licenses", PageMaker::kBold, 200);
		// what port/release/make_release.py and port/android/build.py put into the packages (the licence texts lie beside them there)
		for (const char *t : {"SDL 3 (zlib License)", "FreeType (FreeType License)", "libpng (libpng License) and zlib (zlib License)", "libjpeg 6a (Independent JPEG Group)",
			"Ogg and Vorbis (BSD License)", "FFmpeg's Indeo 5 decoder (LGPL 2.1 or later); its source is on the page above, branch ffmpeg-source",
			"The letters of the start window, made from Linux Libertine (SIL Open Font License)",
			"On Windows also what FreeType needs (HarfBuzz, GLib, Graphite, PCRE2, Brotli, bzip2, libiconv, gettext) and the GNU compiler's libraries, each with its own license",
			"On Android also ncnn and Real-ESRGAN (BSD License) and glslang (BSD and other licenses)"})
			p.Line(t, PageMaker::kPlain, 0, 0, true);
		p.Line("Their full texts come with the program: on Windows in the folder \"licenses\", on Android inside the app's package. "
			"This software is based in part on the work of the Independent JPEG Group.", PageMaker::kPlain, 100);
		m_view->ShowText(std::move(p.fonts), std::move(p.topic));
	}
private:
	bool m_onLink = false;
	int m_scrolled = 0;
};

template <class D> void RunBox(D &d, const char *what)
{
	try {
		OpenDialog(&d);
		RunModal(&d);
	} catch (const std::exception &e) {
		FW().log.push_back(std::string(what) + e.what());
	}
	if (d.m_hWnd) DropDialogWindow(&d);   // PORT: WM_QUIT ended the loop
}

} // namespace

std::string FindEulaFile()
{
	// the installed game had it beside the program; on the disc it lies beside the folder DATA (the root "disc"). CLUF.RTF: the French disc's
	for (const char *p : {"data:\\eula.rtf", "disc:\\eula.rtf", "data:\\cluf.rtf", "disc:\\cluf.rtf"})
		if (os::Exists(p)) return p;
	return "";
}

void ShowEulaDialog()   // command 0x2cb
{
	std::vector<uint8_t> file;
	std::vector<RtfPara> paras;
	const std::string name = FindEulaFile();
	if (name.empty() || !os::ReadWhole(name, file) || (ParseRtf(file.data(), file.size(), paras), paras.empty())) {
		ShowMessageText("The license text (EULA.RTF) was not found among the game's files.", 0, -1);
		return;
	}
	CEulaDialog d(std::move(paras));
	RunBox(d, "eula dialog: ");
}

bool PortInfoLink(RECT &r)
{
	auto *d = FW().modal.empty() ? nullptr : dynamic_cast<CPortInfoDialog *>(FW().modal.back());
	return d && d->LinkRect(r);
}

int g_linkPlant = 0;
std::function<PortFacts()> g_portFacts;
std::function<void(const std::string &)> g_openAddress;

void ShowPortInfo()   // PORT (UIX1): the wide view's command 0x2cb; the disc's license is one press further, and closing it leads back here
{
	for (;;) {
		CPortInfoDialog d;
		RunBox(d, "port info: ");
		if (d.fc != 6) return;
		ShowEulaDialog();
	}
}

} // namespace pb
