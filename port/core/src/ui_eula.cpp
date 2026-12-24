// ui_eula.cpp -- PUN1 (docs/PORT_PUNCH.md 3): the "EULA" button of the Options dialog (command 0x2cb, 0x427960).
// PORT: the original minimized its window and opened the disc's eula.rtf with the program Windows has for it (WordPad). The port shows the
// text of the player's own file in the box of the quick help: CMediaDialog (screen 0x386) with its scroll bar; also the wheel and the
// keys; Esc or the box's button closes it. No text of the file is part of the port.
#include "pb/help.h"
#include "pb/os_files.h"
#include "pb/rtf.h"
#include "pb/story.h"
#include "pb/ui.h"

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
		r.info.leftIndent = std::max(0, p.left);
		r.info.rightIndent = std::max(0, p.right);
		r.info.firstIndent = std::max(-r.info.leftIndent, p.first);
		// (a record's space counts twice in LayoutTopic: once for its closing string)
		r.info.spaceBefore = std::max(0, p.before) / 2;
		r.info.spaceAfter = std::max(0, p.after) / 2;
		if (p.first < 0) r.info.tabs.push_back(p.left);   // the text after a hanging number starts at the indent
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
	LRESULT WindowProc(HWND h, UINT msg, WPARAM wp, LPARAM lp, bool def) override
	{
		if (m_view && msg == WM_MOUSEWHEEL) {
			m_view->ScrollText(-(SHORT)(wp >> 16) * 3 * kLine / WHEEL_DELTA);
			return 0;
		}
		if (m_view && msg == WM_KEYDOWN) {
			const int page = m_view->m_rc.bottom - m_view->m_rc.top - kLine;
			int by = 0;
			switch (wp) {
			case VK_UP: by = -kLine; break;
			case VK_DOWN: by = kLine; break;
			case VK_PRIOR: by = -page; break;
			case VK_NEXT: by = page; break;
			case VK_HOME: by = -1000000; break;
			case VK_END: by = 1000000; break;
			}
			if (by) {
				m_view->ScrollText(by);
				return 0;
			}
		}
		return CMediaDialog::WindowProc(h, msg, wp, lp, def);
	}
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
private:
	static constexpr int kLine = 15;
	std::vector<RtfPara> m_paras;
};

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
	try {
		OpenDialog(&d);
		RunModal(&d);
	} catch (const std::exception &e) {
		FW().log.push_back(std::string("eula dialog: ") + e.what());
	}
	if (d.m_hWnd) DropDialogWindow(&d);   // PORT: WM_QUIT ended the loop
}

} // namespace pb
