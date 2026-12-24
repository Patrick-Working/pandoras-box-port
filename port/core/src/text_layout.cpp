// text_layout.cpp -- pb/text_layout.h: TextLayout (src_tu/tu113_textlayout.cpp). The StrCursor of the original walks
// characters with CharNextA; in the single-byte code page of the US / French builds a character is a byte, the
// cursor's index is the byte offset, Peek() at the end reads the terminating NUL and ++ stops at the end.
#include "pb/text_layout.h"

namespace pb {

using namespace pbwin;

TextLayout::TextLayout() = default;   // 0x4f7110: fonts null, vectors empty, width and line height 0

int TextLayout::MaxLineHeight() const   // 0x4f72d0
{
	int r = 0;
	for (const TlLine &l : m_lines)
		if (l.height > r) r = l.height;
	return r;
}

void TextLayout::SkipSpaces(size_t &cur) const   // 0x4f72f0
{
	const char *buf = m_text.c_str();
	while (1) {
		if (IsDBCSLeadByte((BYTE)buf[cur])) return;
		char ch = buf[cur];
		WORD ty = 0;
		GetStringTypeExA(0x800, CT_CTYPE1, &ch, 1, &ty);
		if (!((ty >> 3) & 1)) break;   // C1_SPACE
		if (buf[cur] == '\r') return;
		if (buf[cur]) cur++;
	}
}

bool TextLayout::Wrap(HDC dc, int w)   // 0x4f7370
{
	SIZE sz;
	m_lines.clear();
	m_runs.clear();
	HGDIOBJ old = SelectObject(dc, m_font);
	GetTextExtentPoint32A(dc, " ", 1, &sz);
	LPtoDP(dc, (POINT *)&sz, 1);
	int spW = sz.cx;
	int h = sz.cy;
	int boldSpW = 0;
	if (m_boldFont) {
		SelectObject(dc, m_boldFont);
		GetTextExtentPoint32A(dc, " ", 1, &sz);
		LPtoDP(dc, (POINT *)&sz, 1);
		boldSpW = sz.cx;
		h = sz.cy;   // the line height is the bold font's when there is one
		SelectObject(dc, m_font);
	}
	const char *buf = m_text.c_str();
	size_t cur = 0;
	int start = 0, pos = 0;
	bool done = false, bold = false, inWord = false;
	do {
		bool atEnd = buf[cur] == 0;
		if (atEnd) done = true;
		int prev = pos;
		pos = (int)cur;
		bool lead = IsDBCSLeadByte((BYTE)buf[cur]) != 0;
		bool tag = buf[cur] == '%' && (buf[cur + 1] == 'b' || buf[cur + 1] == 'B');
		if (tag || atEnd || buf[cur] == ' ' || buf[cur] == '\r' || lead) {
			if (inWord) {   // the word ends at the previous character, measured with the font selected now
				GetTextExtentPoint32A(dc, buf + start, prev - start + 1, &sz);
				LPtoDP(dc, (POINT *)&sz, 1);
				m_runs.push_back(TlRun{start, prev, (int)sz.cx, false, bold});
				inWord = false;
			}
			if (buf[cur] == '\r') {
				m_runs.push_back(TlRun{pos, pos, 0, true, bold});
			} else if (tag) {
				// PORT: the original read the bold font object without a check (crash on "%b" without a bold font)
				HFONT next = bold ? m_font : (m_boldFont ? m_boldFont : m_font);
				SelectObject(dc, next);
				bold = !bold;
				cur++;
			} else if (lead) {
				GetTextExtentPoint32A(dc, buf + pos, 2, &sz);
				LPtoDP(dc, (POINT *)&sz, 1);
				m_runs.push_back(TlRun{pos, pos + 1, (int)sz.cx, false, bold});
			}
			if (buf[cur]) {
				cur++;
				SkipSpaces(cur);
				start = (int)cur;
			}
		} else {
			inWord = true;
			cur++;
		}
	} while (!done);
	SelectObject(dc, old);

	bold = false;
	int n = (int)m_runs.size();
	int x = 0;
	start = 0;
	// PORT: runs[-1] (a first run wider than the width) read memory before the vector in the original
	auto endOf = [&](int i) { return i >= 0 ? m_runs[i].end : m_runs[0].start - 1; };
	for (int i = 0; i < n; i++) {
		bool sp = i < n - 1 && buf[m_runs[i].end + 1] == ' ';
		int spw = sp ? (bold ? boldSpW : spW) : 0;
		if (m_runs[i].width + spw + x > w) {
			m_lines.push_back(TlLine{m_runs[start].start, endOf(i - 1), x, h, bold, start, i - 1});
			start = i;
			x = 0;
			bold = false;
		}
		if (m_runs[i].bold) bold = true;
		if (m_runs[i].brk) {
			if (i == start) m_lines.push_back(TlLine{m_runs[start].start, m_runs[i].start, 0, h, bold, start, i});
			else m_lines.push_back(TlLine{m_runs[start].start, m_runs[i - 1].end, x, h, bold, start, i - 1});
			start = i + 1;
			x = 0;
			bold = false;
		} else if (i == n - 1) {
			// ORIGINAL QUIRK kept: the last line's width does not include its last run
			m_lines.push_back(TlLine{m_runs[start].start, m_runs[i].end, x, h, bold, start, i});
		} else {
			x += m_runs[i].width;
			if (sp) x += m_runs[i].bold ? boldSpW : spW;
		}
	}
	m_wrapWidth = w;
	m_lineHeight = MaxLineHeight();
	return true;
}

} // namespace pb
