// pb/wide_frames.h -- UIX1 (docs/PORT_SIZES.md "Larger in the wide view"): the game's own screens with larger pieces, for the WIDE view only.
// The ORIGINAL view never sets g_wideScreens: there nothing here is used and every screen is the disc's, bit for bit.
//
// A larger box, list or button is put together from the disc's own pictures: pieces of them moved, turned upside down (so that marble goes on without a
// step) or enlarged. A list of such pieces is both what the new picture is made of (Compose) and what the sharper pictures are laid over (AddPieces,
// pb/sharp_view.h), so that the two can never disagree about a place.
#ifndef PB_WIDE_FRAMES_H
#define PB_WIDE_FRAMES_H
#include "pb/ui.h"

namespace pb {
extern bool g_wideScreens;                                   // set once by the back end, before the first screen is built

namespace wideframes {
// one more piece of S (all of it; SRC a part of it that is one picture): its upper left corner at X, Y, ZOOM times enlarged, only what lies in CLIP
void Piece(ShownPictures &v, const Surface &s, const pbwin::RECT &src, int x, int y, const pbwin::RECT &clip, double zoom = 1, bool flip = false);
void Piece(ShownPictures &v, const Surface &s, int x, int y, const pbwin::RECT &clip, bool flip = false);
// W x H, 16 bit, from BASE (none: the pure blue, which is clear) and the pieces over it
bool Compose(Surface &out, int w, int h, const Surface *base, const ShownPictures &v);
// the pieces of AS, which lies at X, Y now
void AddPieces(ShownPictures &o, const ShownPictures &v, const Surface &as, int x, int y, bool button);
// a list (or any box with one) W x H: its marble longer, its bar BARW wide with arrows BARH high; its rectangles are the caller's. May be called again
bool LargerList(CListBox &l, int h, int barW, int barH);
// S as W x H from its upper and its lower end, between them the same rows there and back (H up to three times as high)
void Longer(ShownPictures &v, const Surface &s, int h, int edge);
// the disc's bare copper plate (704B.RIM) as W x H in the four states of a button: its two ends as they are, ZOOM times, the middle cut
bool PlateFaces(CButton &b, int w, int h, double zoom);
// the arrows of a scroll bar (up, up pressed, down, down pressed) BARW wide, BARH high, from the disc's
bool LargerArrows(const Surface disc[4], int barW, int barH, Surface out[4], ShownPictures pieces[4]);
// S, ZOOM times enlarged, its upper left corner at X, Y: down to its row AT, BACK rows up again, and down to its end (all in rows of the new picture):
// 2 BACK rows longer without a step. Only what lies in CLIP
void Folded(ShownPictures &v, const Surface &s, int x, int y, double zoom, int at, int back, const pbwin::RECT &clip);
// the background of S, a box of the disc 510 high, longer: at each row AT, from above, MORE rows by those next to it, there and back (even numbers)
struct Fold { int at, more; };
void LongerScreen(CScreen &s, const std::vector<Fold> &folds);
void LongerScreen(CScreen &s, int at, int more);
constexpr int kBoxMore = 34;
// ---- buttons and texts of the boxes (docs/PORT_SIZES.md): kButtonH high, their word in letters of kButtonEm
constexpr int kButtonH = 48, kButtonEm = 25;
constexpr double kCapital = .689;                            // a capital's height, em (Book Antiqua)
// B as one plate that fills R, its word centred by its capitals; its states, keys and what it does are the game's
bool LargerButton(CButton &b, const pbwin::RECT &r, int em = kButtonEm);
int ButtonWidth(const CButton &b, int least, int em = kButtonEm);   // what its word needs: 14 units free on each side between the handles
// a button of one picture with its four states side by side (the switches of OPTIONS), ZOOM times enlarged, its middle at CX, CY
bool LargerStrip(CButton &b, int cx, int cy, double zoom);
int BaseLine(int middle, int em);                            // the line on which capitals stand when their middle is at MIDDLE
int TextWidth(const std::string &s, int em, unsigned face = 0x20);
// ---- lists of names (players, saves) and the field one is typed into
constexpr int kNameMost = 28, kNameLeast = 18;               // the letters: em; at 18 a line is 22 units high
// a row, l.m_wideRow high, letters of l.m_wideEm: the middle of its capitals in the middle of the row; one that is too long even in the smallest ends in dots
int NameItem(CListBox *c, int mode, CListBox::ItemMap::iterator it, int y, Surface *dib);
// one size for the field and the list: what the longest name allows. FONT: the field's, the caller's to delete; LEFT: the text's distance from its left edge
void NameLetters(CListBox &l, const std::vector<std::unique_ptr<std::string>> &names, CEditBox *field, pbwin::HFONT &font, int left);
// ---- UIX4: the rest of the screens
constexpr int kTextEm = 18;                                  // the smallest letters: a line of 22 units
constexpr int kListBar = 38, kListArrow = 46;                // a list's scroll bar: its width; its arrows' height (a finger has 48)
// TEXT with its middle at MIDDLE, from X on, at most ROOM wide: on one line, or on two of STEP; what is too long even for two ends in dots. The font is in DC,
// EM high. ROOM at least a word. How far to the right it reaches
int RowText(pbwin::HDC dc, const std::string &text, int x, int middle, int room, int em, int step = 22);
// the name of the puzzle type over the list of Puzzles Only (on the leaf) and over the buttons of the Gallery: the owner chooses (docs/PORT_SIZES.md)
enum LabelLook { kAsItWas, kOneLine, kTwoLines };            // the disc's; A: a tenth larger and brighter; B: 22 units a line, a long name on two lines
constexpr LabelLook kLabelLook = kTwoLines;                 // (the owner, 2026-12-25)
extern LabelLook g_labelLook;                                // (kLabelLook; the tests make pictures of the others)
void TypeLabel(CText *t, CText *shadow, const std::string &name, const pbwin::RECT &r);   // R: the disc's place of T
// the city's (and the tutorial's) three counters: their frame as large as the leather it lies on allows, the numbers in letters of 20
constexpr double kCounters = 1.12;
void Reletter(CText *t, int middle, int em);                 // a word on the wood: letters of EM, the middle of its capitals at MIDDLE
bool LargerCounters(CScreen &s);                             // also their texts and the places they are pointed at
pbwin::POINT CounterAt(const CScreen &s, int k);             // the upper left corner of counter K (0 solved, 1 hint, 2 free): the disc's place, or the larger one
// stage 4 (docs/PORT_SIZES.md "To be read"): what lies round light letters on a picture is darkened, softly, as much as it takes; the letters keep their colour.
// Drawn BEFORE the text, only inside PAINT, where the picture has just been laid down again
struct SoftEdge {
	int reach = 0;                                           // how far it goes, in units; 0: none
	int depth = 0;                                           // how dark right beside the letters, of 255
	void Draw(Surface &to, pbwin::HFONT font, const std::string &text, unsigned align, int x, int y, const pbwin::RECT &paint);
	pbwin::RECT Around(const pbwin::RECT &r) const { return pbwin::RECT{r.left - reach, r.top - reach, r.right + reach, r.bottom + 2 * reach}; }   // (what hangs under the line too)
private:
	Surface m_black, m_mask;
	std::string m_of;
	pbwin::HFONT m_font = nullptr;
	int m_reach = 0, m_depth = 0;
};
constexpr int kTitleReach = 9, kTitleDepth = 200, kNameReach = 5, kNameDepth = 150;   // the city's name (letters of 55); names on wood and map (18)
constexpr pbwin::COLORREF kTipEdge = 0x0a1830;               // a tip's letters have a thin line of this round them (drawn as text: the puzzles paint tips in parts)
constexpr pbwin::COLORREF kCreditsHead = 0x2c4cd0;           // the headings of the credits: the disc's red (#752408), lighter
extern int g_plantEdge;                                         // (tests) 1: as without stage 4
void EdgedText(pbwin::HDC dc, int x, int y, const char *s, int n, pbwin::COLORREF color);
void Enlarge(Surface &s, int w, int h);                      // an alpha map (8 bit) to that size
void Enlarge(Surface &s, double zoom);                       // a picture, or an alpha map (8 bit)
constexpr int kPlateW = 142, kPlateH = 25;                   // the plate in its picture, the two handles with it, without the shadow
} // namespace wideframes
} // namespace pb
#endif
