// pb/housing.h -- WID1 (docs/PORT_WIDE.md, docs/PORT_WIDE_TOUCH.md): the housing of the WIDE view, version 2: which buttons stand
// beside the 4:3 game picture at this moment, where they stand, what a finger or the mouse does on them, the note plate's text.
//
// What a button does: it sends input the ORIGINAL already takes (a click on the game's own button, or the key the game has for the
// action), as steps: one step each time the game has read the one before (Pump). Nothing in a puzzle is changed from here, no game
// function is called that changes anything. WID2 (the owner, 2026-12-24): what is large here is not to be seen small in the game's picture
// (Covers), what this puzzle never uses is in neither place, what is only impossible at the moment keeps its place, grey.
//
// The parts can be used alone (tests/housing_test.cpp): ReadGame (the game's state -> State), Arrange (State + room -> places),
// StepsOf (a command -> steps); Housing joins them with the pointer and the pictures. Everything runs on the game's thread.
#ifndef PB_HOUSING_H
#define PB_HOUSING_H
#include "pb/housing_art.h"
#include <algorithm>
#include <array>
#include <deque>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace pb {
namespace housing {

enum class Cmd {
	None, Menu, Back, Help, Magnifier, Rotate, RotateBack, Flip, ViewLeft, ViewRight, Grid, Slow, Normal, Fast, Blue, Yellow, Red, Green, Eraser, ClearAll, Animate, Remove, Pause, Hint, Restart, Free,
	Labels,          // the housing's own row under the menu's: the names under the buttons on or off
	Hd,              // and the sharper pictures on or off (only when there are any)
	HdWork,          // HDP1: the row that opens the box "HD Textures", and that box's own buttons
	HdGui, HdAll, HdStart, HdStop, HdClose,   // Interface Only, Everything, Go On, Stop, Back
	HdPack,          // PACK1: the row "Load HD Pack"
	Row0 = 100   // Row0 + i: the i-th row of the open drop menu
};
const char *NameOf(Cmd c);           // "menu", "rotate-back", "row0" ... (tests, logs)
Cmd CmdOf(const std::string &name);   // Cmd::None when there is no such name

// one input the game gets
struct Step {
	enum Kind { Move, Down, Up, Park, KeyDown, KeyUp } kind = Move;
	int x = 0, y = 0;                 // frame coordinates (Move, Down, Up, Park)
	unsigned vk = 0;                  // KeyDown, KeyUp
};

struct Item {
	Item(Cmd c = Cmd::None, Sign s = Sign::Help, const std::string &name = "", const std::string &text = "", bool on = false) : cmd(c), sign(s), label(name), hint(text), lit(on) {}
	Cmd cmd = Cmd::None;
	Sign sign = Sign::Help;
	std::string label;                // under the button
	std::string hint;                 // for the note plate while the button is held: the game's own text where its button has one
	bool lit = false;                 // the tool in use, the switch that is on: the game's picture for it is the one pressed down
	bool grey = false;                // this puzzle uses it, but it can do nothing now
	unsigned id = 0;                  // the game's own small button for it (0: none)
	int face = 0;                     // its picture (Art::Face's key; 0, or a missing one: drawn, SIGN)
	bool mirror = false;
	std::string number;               // how many are left, on the button as the game has it; NX, NY: the middle of its base line in the button's picture
	int nx = 0, ny = 0;
	double px = 0, py = 0, pw = 40, ph = 40;   // the picture's box (Art::FaceBox)
	double bx = 0, by = 0, bw = 0, bh = 0;     // in it the part that is lined up (Art::FaceBody; bw 0: all of it)
	double crown = 0;                          // how much of that stands above the button proper (the watch's crown): beside others the rest is lined up
};

struct State {
	std::vector<Item> nav, play;      // left side, right side
	std::vector<Item> rows;           // the drop menu's rows that can be chosen (only while it is open)
	bool page = false;                // HDP1: ROWS are the buttons of the box "HD Textures", at its foot
	std::string title, foot;          // the plate's first and last field
	std::string status;               // the game's status line as it stands now ("" = empty)
	int rails = 0;                    // what the game's picture has at its edges (Art::Panel)
	int screen = -1;                  // the screen or box in front (the drop menu does not count: it belongs to the screen under it)
	bool box = false;                 // a box or the menu is in front: the buttons stand where they are, none can be pressed
	std::vector<unsigned> never;      // the game's small buttons that can do nothing in this puzzle, whatever happens (docs/PORT_WIDE.md has the proof)
	bool movie = false;               // WID2: a movie runs: no buttons, a press anywhere is the game's (it ends the movie)
};
// HDP1 (docs/PORT_HDPHONE.md): what makes the sharper pictures on this device, as the menu's box "HD Textures" shows it. It works on its own, in another process
class HdWork {
public:
	virtual ~HdWork() = default;
	enum Kind { Idle, Works, Waits, Finished, Failed };          // Idle: never begun, or stopped
	struct State {
		Kind kind = Idle;
		bool gui = false;                                        // what was chosen last: the interface only. All the rest is about that part
		double share = 0;                                        // 0..1
		std::string time;                                        // "about 50 minutes left"
		std::string timeGui, timeAll;                            // "about 17 minutes": what each choice would take now; empty: nothing is left of it
		std::string why;                                         // Waits, Failed: one sentence
		bool operator==(const State &o) const { return kind == o.kind && gui == o.gui && timeGui == o.timeGui && timeAll == o.timeAll && (int)(share * 1000) == (int)(o.share * 1000) && time == o.time && why == o.why; }
	};
	virtual State Now() = 0;                                     // cheap: asked with each look at the game's state
	virtual void Start(bool gui) = 0;                            // GUI: Interface Only; else Everything
	virtual void Look() {}                                       // pictures came from somewhere else: count anew what is there
	virtual void Stop() = 0;
	virtual void Tick() {}                                       // a few times a second, from the back end
};
void ReadGame(State &s, bool magnifierOn);
bool MoviePlaying();
bool Listens();                       // (TCH3) the open puzzle hears the mouse now: no pause, no box (true also when there is none)
bool LiftDeaf();                      // Slices, before it has taken the pointer: it hears a lift only over its own window, and waits for it for ever
// TCH2: how far above a finger the piece it drags is to stand, in frame pixels (0: no piece is being dragged at this moment). Focus Point has none: its
// piece stays where it is until the exchange
int DragLift(double zoom = 1);         // (TCH3: ZOOM times enlarged the finger hides so much less of the picture)
const void *ZoomHere();               // TCH3: which puzzle: a puzzle stands on the screen, nothing in front of it, no film: two fingers may enlarge its picture
bool AimsFirst();                     // Find and Fill: a press fills at once, so with the magnifier on the finger points and the lift presses
// TCH3: Overlap with nothing in the hand: the stack whose top piece Rotate turns (-1: none), the one the player used last, else the first with a piece; and
// its place in the frame, for the thin gold frame round it (false: none now)
int TurnStack();
bool TurnMark(int &left, int &top, int &width, int &height);
extern int g_turnPlant;               // tests only: 1 = always the first stack
bool PressOpen();                      // (TCH3) Jesse's Strips: a press on one of several chosen strips waits for a move or the lift, without the capture: a lift
                                      // beside the puzzle would not be heard, and the strips would hang on the pointer from its next move on
bool PieceInHand();                   // Overlap: a piece hangs on the pointer: it must not be parked outside the picture
// a place in the game's picture where a small button is not to be seen, nor reached by the person's own pointer. The wood that is under it
// comes from the screen's own background picture
struct Cover {
	Cmd cmd = Cmd::None;              // the large one there is for it (None: a button this puzzle never uses)
	unsigned id = 0;
	bool caption = false;             // the name the game writes under its button while the housing's own click is on it
	int left = 0, top = 0, right = 0, bottom = 0;
	bool Has(int x, int y) const { return x >= left && x < right && y >= top && y < bottom; }
	bool operator==(const Cover &o) const { return id == o.id && caption == o.caption && left == o.left && top == o.top && right == o.right && bottom == o.bottom; }
};
void CoversOf(const State &s, std::vector<Cover> &out);
void ClockCover(std::vector<Cover> &out);   // ALN1: the game's own time in its top rail, while the note plate shows it
constexpr unsigned kClockId = 0x19;
bool CoverPixels(const Cover &c, std::vector<uint16_t> &px);   // X1R5G5B5; the top bit set: leave this pixel as it is (a box or the menu lies over it)
bool BoxOver(int x, int y);           // a box (not the small menu: that is never seen here) lies over this point of the frame
bool LoadFacesOf(Art &a, const Item &i);   // the pictures of the game's button, once
// ALN1: the little arrows beside the trays (Overlap, Outer Layer, Find and Fill), which those puzzles paint themselves: shown larger over the small ones, and
// a press near one goes to it. The puzzle and its picture stay as they are
struct Arrow {
	int key = 0, state = 0;           // its picture (Art::Face)
	double x = 0, y = 0, w = 0, h = 0;   // centre and size of the large one in the frame
	int toX = 0, toY = 0;             // the middle of the small one: a press goes there
	int left = 0, top = 0, right = 0, bottom = 0;   // from here
	int bareX = 0, bareY = 0, bareW = 0, bareH = 0;   // the small one's place, and the wood under it (X1R5G5B5): the small one is not to be seen
	std::vector<uint16_t> bare;
	bool Has(int px, int py) const { return px >= left && px < right && py >= top && py < bottom; }
	bool operator==(const Arrow &o) const { return key == o.key && state == o.state && x == o.x && y == o.y && w == o.w && toX == o.toX && toY == o.toY && bareX == o.bareX && bareY == o.bareY && bare == o.bare; }
};
void ArrowsOf(Art &a, const Surface &screen, std::vector<Arrow> &out);
constexpr double kArrow = 1.6;        // times the game's size
constexpr double kArrowGap = 24;      // between the bodies of a pair (the owner, 2026-12-24: more room between them)
// the input that does C now; empty = the game would not take it at this moment
std::vector<Step> StepsOf(Cmd c);

struct Place {
	Item item;
	double x = 0, y = 0, w = 0, h = 0;   // centre and size of the button's body (Item::bw, bh) in units; x from the side's left edge
	double k = 1;                        // units a pixel of its picture
	double PicX() const { return x + (item.pw / 2 - item.bx - Bw(item) / 2) * k; }   // centre of the whole picture, its shadow with it
	double PicY() const { return y + (item.ph / 2 - item.by - Bh(item) / 2) * k; }
	static double Bw(const Item &i) { return i.bw > 0 ? i.bw : i.pw; }
	static double Bh(const Item &i) { return i.bw > 0 ? i.bh : i.ph; }
	double hitW = 0, hitH = 0;           // what a finger can press, where it is more than the body
	double Name(double &width, double &size) const;           // the name under it: the middle's height (returned), its width and letter size
	double Low() const { return PicY() + item.ph * k / 2; }    // the lowest edge of all that is seen of the button, its side and shadow too
	double HitW() const { return std::max(hitW, std::max(w, kLeast)); }   // never smaller than 48 x 48
	double HitH() const { return std::max(hitH, std::max(h, kLeast)); }
	static constexpr double kLeast = 48;
	double labelW = 0;                // room for the label (0 = none)
	double labelY = 10;               // its middle, below the body
};
struct RowPlace {                    // in the units of the game's picture
	Item item;
	double x0 = 0, y0 = 0, x1 = 0, y1 = 0;
};
struct Layout {
	std::vector<Place> left, right;
	std::vector<RowPlace> rows;       // the open menu's, on its box over the game's picture
	bool plate = false;
};
constexpr double kMinSide = 400 / 3.0;   // the side at 16:9; a side is never narrower (the owner, 2026-12-24): bars above and below instead
// the menu (the owner, 2026-12-24: "a pop up selection dialog in the widescreen mode"): the game's large box in the middle of its picture, the same at
// every size; the game's small drop-down is open under it and not to be seen
constexpr int kMenuX = 159, kMenuY = 66, kMenuW = 482, kMenuH = 468;
constexpr double kFullSide = 210;    // from here on: the plate and three buttons in a row
Layout Arrange(const State &s, double units);
bool Leaves(Cmd c);                  // leaves, stops or throws away: only above kHotZone, away from the thumbs (PORT_WIDE_TOUCH.md 3.1)
constexpr double kHotZone = 200;
constexpr double kPauseY = 526;      // the watch: always here, in the middle of the left side's wood (the owner, 2026-12-24: "always in the same place, bottom left")

class Housing {
public:
	struct Box { int x = 0, y = 0, w = 0, h = 0; };
	Housing();
	// the disc's pictures (once; may be called again). The number returned = the pictures that are missing (0 = all there)
	unsigned LoadArt(Directory *screens);
	// the output's size in pixels: the game's picture in the middle, the panels beside it, 133 (16:9) to 266 units (20:9) each; a picture less
	// wide than 16:9 leaves bars above and below, one wider than 20:9 bars at the sides
	void SetSize(int outW, int outH);
	// the same on a screen with a cut-out (camera): all of it inside FREE, and still in the middle of the screen where that is possible
	void SetSize(int outW, int outH, const Box &free);
	int OutW() const { return m_w; }
	int OutH() const { return m_h; }
	double Scale() const { return m_s; }                      // output pixels per unit
	double Units() const { return m_units; }                  // each side's width
	Box Frame() const { return m_frame; }                      // the game's picture
	Box Side(bool left) const { return left ? m_left : m_right; }   // the panels (w = 0: none)

	// reads the game's state; true when a side looks different now (Revision grew)
	bool Update();
	uint32_t Revision(bool left) const { return m_rev[left ? 0 : 1]; }
	// a side as it looks now: Side(left).w x .h pixels, opaque (empty when there is no side)
	Picture Paint(bool left);
	bool MenuOpen() const { return !m_layout.rows.empty(); }
	Box MenuPlace() const;                                    // the menu's box in output pixels
	Picture PaintMenu();                                      // that box with its rows as it looks now
	uint32_t MenuRevision() const { return m_rev[2]; }

	// the pointer in output pixels. true = it is the housing's (the game must not get it): from a press on a panel until its lift
	bool PointerDown(double x, double y);
	bool PointerMove(double x, double y);
	bool PointerUp(double x, double y);
	// TCH3: a second finger while the first one carries a piece: a press on a button that turns it works at once. true = it was one
	bool PressTurn(double x, double y);
	void PointerCancel();                                     // the system took the pointer: nothing is done
	void Hover(double x, double y);                           // the mouse, no button held: the button under it lights up as the game's own do
	Cmd Hovered() const { return m_hover; }
	Cmd HitTest(double x, double y) const;                    // the button under a point (Cmd::None: none)
	Cmd Held() const { return m_held; }
	bool HeldInside() const { return m_inside; }

	// the steps waiting for the game
	bool NextStep(Step &s);                                   // takes the next one
	bool Pending() const { return !m_steps.empty(); }
	// sends the next step to pbwin when the game has read everything before it; true = something was sent. Call it once a round of the
	// game's loop, inside modal loops too
	bool Pump();
	static void Send(const Step &s);

	// WID2: the small buttons that are not to be seen, nor reached by the person's own pointer, at this moment: those the housing shows large
	// and those the puzzle never uses.
	// Looked up in the game each time: when a box or the menu opens they are back in the same drawing
	std::vector<Cover> Covers() const;
	// ALN1: the tray arrows large, for SCREEN as it stands now (none that something lies over)
	void Arrows(const Surface &screen, std::vector<Arrow> &out) { ArrowsOf(m_art, screen, out); }
	enum class Plant { None, Both, Neither, Never, Lost, Number, Clock } m_plant = Plant::None;   // tests only: errors (both seen; Help nowhere; a
	                                                          // button the puzzle never uses is seen; Rotate nowhere; an old number; the time twice)
	bool LabelsOn() const { return m_labels; }                // the names under the buttons (off: only under the one pressed or pointed at)
	void SetLabels(bool on) { m_labels = on; }
	bool HdOn() const { return m_art.SharpShown(); }          // the sharper pictures are there and shown
	void SetHd(bool on);
	void NewSharp(std::shared_ptr<const HdUi> hd, Directory *screens);   // the file hdui was made or has grown: all drawn from it is drawn again
	void OfferPack(bool on) { m_packRow = on; }               // PACK1: "Load HD Pack", a row of the menu, or a button in the box of UseWork (its pages are the program's, not the housing's)
	bool TakePack();                                          // it was pressed, and the menu is closed: once

	void UseWork(std::shared_ptr<HdWork> w) { m_work = std::move(w); }   // null: this device cannot make them, no row
	HdWork *Work() const { return m_work.get(); }
	bool WorkPage() const { return m_page && MenuOpen(); }
	std::vector<std::string> PageWords() const;                // (tests) every line the box shows

	bool MagnifierOn() const { return m_magnifier; }
	bool Magnifies() const;                                   // it is on, and this puzzle has its button now
	Box Loupe() const;                                        // where the enlarged part is shown, output pixels: over the plate, else over the left side's top
	static constexpr double kLoupe = 2.5;                     // times the size it has in the picture
	const std::string &Note() const { return m_note; }
	bool m_plantNote = false;                                 // tests only (tests/wide_suite.py): the note then survives its screen, an error
	const State &Now() const { return m_state; }
	const Layout &Places() const { return m_layout; }
	bool Centre(Cmd c, double &x, double &y) const;            // of a button, in output pixels
	Art &Pictures() { return m_art; }

private:
	void Fire(Cmd c);
	void Tell(Cmd c);
	bool CanPress(Cmd c) const;
	const Picture &ButtonPicture(const Item &i, int w, int h, bool down, bool hover);
	void Dress(std::vector<Item> &v);
	Art m_art;
	State m_state;
	Layout m_layout;
	std::string m_note, m_look[3];
	std::string m_old;                // the status text taken last (or of the screen before, as long as the game still shows it)
	int m_screen = -1;
	bool m_menuOpen = false;           // the drop menu was open at the last Update
	void TakeNote();
	uint32_t m_rev[3] = {0, 0, 0};
	Picture m_menuBox;
	int m_w = 0, m_h = 0;
	double m_s = 1, m_units = 0;
	Box m_free, m_frame, m_left, m_right;                      // (m_free: the output without a cut-out)
	Cmd m_held = Cmd::None, m_hover = Cmd::None, m_over = Cmd::None;
	bool m_labels = false;
	std::shared_ptr<HdWork> m_work;
	HdWork::State m_now;
	bool m_page = false;
	void PaintPage(Picture &o) const;
	bool m_packRow = false, m_packAsked = false;
	bool m_down = false, m_inside = false, m_magnifier = false;
	std::deque<Step> m_steps;
	std::map<int, Picture> m_panel;                           // by side and plate
	std::map<std::array<int, 6>, Picture> m_buttons;
};

} // namespace housing
} // namespace pb
#endif
