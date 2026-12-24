// pb/rtf.h -- PUN1 (docs/PORT_PUNCH.md 3): the text of a rich-text file with what a reader needs of its look: paragraphs, bold, italic,
// underline, alignment, indents and the space above. For the licence text of the disc (EULA.RTF), which the original opened in WordPad.
// Pictures, colours, sizes, tables' borders, headers and footers are left out.
#ifndef PB_RTF_H
#define PB_RTF_H
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace pb {

struct RtfRun { std::string text; bool bold = false, italic = false, underline = false; };   // Windows-1252; '\t' a tab, '\n' a line break
struct RtfPara {
	int align = 0;                                      // 0 left, 1 right, 2 centre (justified text: left)
	int left = 0, first = 0, right = 0, before = 0, after = 0;   // twips (1/1440 inch); first: added to left on the first line
	std::vector<RtfRun> runs;
	std::string Text() const;
};

// false: not a rich-text file, or one that ends in the middle (what was read until there is in `out`)
bool ParseRtf(const uint8_t *data, size_t size, std::vector<RtfPara> &out);

} // namespace pb
#endif
