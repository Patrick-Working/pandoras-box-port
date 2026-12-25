// start_screen.h -- ISO2 (docs/PORT_ISO.md): the picture of the first-start window and what is pressed in it. No SDL, no files, no game: it is given
// what to say (View), paints it at the output's own size, and answers which button was pressed. Everything is drawn by this code: wood, copper, the
// carving; the letters are "PB Start Serif" (start_font.inc, SIL Open Font License 1.1, LICENSE-start_font.txt).
#ifndef PB_START_SCREEN_H
#define PB_START_SCREEN_H
#include "pb/housing_art.h"

#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace pbapp {

class StartScreen {
public:
	// what can be pressed
	enum Id { kNone, kFound, kPick, kAddress, kQuit, kField, kPaste, kFetch, kContinue, kBack, kCancel, kOk, kAgain, kKeep, kDelete };
	static const char *NameOf(int id);
	struct Button { int id; std::string text; bool grey; };
	struct View {
		std::string title;
		std::vector<std::string> text;       // paragraphs (Windows-1252)
		std::vector<Button> buttons;         // ROW: side by side, else one below the other
		bool row = false;
		int normal = kNone, back = kNone;    // what Enter and Esc (Android: Back) press when no key has moved the light
		bool marked = false;                 // the normal button is lit from the start (a question)
		bool field = false;                  // the line to type in, with Paste beside it; the board then stands at the top (a keyboard covers the rest)
		std::string address;
		size_t caret = 0;
		bool all = false;                    // everything in the field is selected
		bool typing = false;
		bool bar = false;
		double part = 0;                     // 0 .. 1; below 0: nobody knows how much there is
		std::string under;                   // the numbers below the bar
	};
	struct Place { int id; double x, y, w, h; };   // the body of a button, in pixels of the output
	enum class Key { Enter, Back, Next, Before, Space };

	StartScreen();
	~StartScreen();
	StartScreen(const StartScreen &) = delete;
	StartScreen &operator=(const StartScreen &) = delete;

	// the output and its part without a camera's cut-out, in pixels
	void Resize(int w, int h, int safeX, int safeY, int safeW, int safeH);
	void Show(const View &v, uint64_t now);
	const View &Shown() const { return m_view; }
	// the picture; CHANGED: it is another one than at the last call
	const pb::housing::Picture &Paint(uint64_t now, bool &changed);
	bool Moving() const { return m_view.typing || (m_view.bar && m_view.part < 0); }   // Paint has to be called without any input too

	// pixels of the output. Release gives the button that was pressed: it began and ended there, on the same page
	void Point(double x, double y);
	void Leave();
	bool Press(double x, double y, uint64_t now);
	int Release(double x, double y);
	void Drop() { if (m_down != kNone) { m_down = kNone; m_dirty = true; } }
	int Pressed(Key k, uint64_t now);
	size_t CaretAt(double x) const;          // the place in the address nearest to X

	const std::vector<Place> &Places() const { return m_places; }
	const Place *PlaceOf(int id) const;
	struct Box { double x = 0, y = 0, w = 0, h = 0; };
	Box Board() const { return m_board; }    // (tests) pixels
	bool Fits() const { return m_fits; }     // (tests) everything found room
	double Scale() const { return m_s; }     // pixels a unit (600 units: the height)
	int Plant = 0;                           // (tests) planted errors
	static constexpr uint64_t kDeaf = 350;   // ms after a new page in which nothing can be pressed: the last page's second tap is not for this one

private:
	using Picture = pb::housing::Picture;
	void Lay();
	void Wood();
	const Picture &Plate(int w, int h, const std::string &text, int state, bool grey);
	void DrawField(Picture &p, uint64_t now);
	void DrawBar(Picture &p, uint64_t now);
	uintptr_t m_font = 0;
	int m_w = 0, m_h = 0;
	Box m_safe, m_board, m_field, m_bar;
	double m_s = 1, m_underY = 0;
	bool m_fits = true;
	View m_view;
	std::vector<Place> m_places;
	struct Line { std::string s; double x, y, size; uint32_t rgb; };
	std::vector<Line> m_lines;
	Picture m_wood, m_base, m_out;
	bool m_woodStale = true, m_baseStale = true, m_dirty = true;
	std::map<std::string, Picture> m_plates;
	int m_down = kNone, m_over = kNone, m_light = kNone;
	uint64_t m_since = 0, m_tick = 0;
};

} // namespace pbapp
#endif
