// pb/touch_zones.h -- ZON1 (docs/PORT_TOUCH.md 10, docs/PORT_SIZES.md): larger places to press for a FINGER in the WIDE view. Nothing that is drawn
// changes, and the mouse and the ORIGINAL view know nothing of this.
//
// The rule (accepted by the owner, 2026-12-24): a press that lands beside every pressable thing, but inside the zone of one, counts as a press on that one.
// The zone is kWant (67 units, 7.6 mm on the phone) round the middle of the thing. Where something else stands close on one side, what is lost there is added on the
// other. Where zones overlap the nearest thing wins: the distance to its drawn rectangle, then to its middle. What throws away (Things: `harm`) loses
// against everything harmless. A press on a drawn thing is never moved.
//
// The game gets a press at a place inside the thing, so its own code, its hover text and its pressed look work as with the mouse. A puzzle has no
// zones at all while nothing lies over it, neither has a movie nor the open menu (the housing has its own rows for that).
#ifndef PB_TOUCH_ZONES_H
#define PB_TOUCH_ZONES_H
#include "pb/housing.h"
#include "pb/ui.h"

#include <string>
#include <vector>

namespace pb {
namespace zones {

constexpr int kWant = 67, kLeast = 48;   // units: pixels of the 800 x 600 picture

struct Thing {
	unsigned id = 0;                  // the object of the window in front
	int part = kWhole;                // of a list or a help text: 0 .. a row, -2 / -3 the arrows, -4 the thumb, -5 / -6 the bar above and below it
	const char *kind = "";            // "button", "picture", "zone", "list", "edit", "story", "help"
	pbwin::RECT at{};                 // what is drawn of it, in the frame
	pbwin::RECT zone{};               // where a finger may land for it (it may reach beyond the frame, onto bare wood)
	bool harm = false;                // it throws away: Delete, the Yes of a question
	static constexpr int kWhole = -100;
	bool Is(const Thing &o) const { return id == o.id && part == o.part; }
};

// all that can be pressed now in the window in front. COVERS: the small buttons that are not to be seen
void Things(const std::vector<housing::Cover> &covers, std::vector<Thing> &out);
// the thing that is drawn at X, Y and would take the press by itself; false: none. DEAD: something is there that takes the press and does nothing (a disabled
// button): it is left alone
bool Under(const std::vector<Thing> &v, const std::vector<housing::Cover> &covers, int x, int y, Thing &t, bool &dead);
// a finger lands at X, Y (it may be beside the frame): the thing it counts for, and the place inside it. false: the press stays where it is
bool Pick(const std::vector<housing::Cover> &covers, double x, double y, Thing &t, pbwin::POINT &to);
// the place inside T nearest to X, Y where the game finds T
pbwin::POINT Inside(const Thing &t, double x, double y);

// (LST1) the list or the long text whose rows (never its bar) take a finger at X, Y: its window and number. AT: the thing it counts for, null: what lies there
bool ScrollsAt(const std::vector<housing::Cover> &covers, int x, int y, const Thing *at, pbwin::HWND &w, unsigned &id);
bool InFrontNow(pbwin::HWND w, unsigned id);   // that window is still the one in front, and it is in it

// a finger that was drawn to a thing goes on: it stays on it as long as it is in its zone (and kLoose units round it) and on nothing else that is drawn;
// a thumb follows it at the distance it was taken
struct Hold {
	bool on = false;
	int64_t finger = 0;
	Thing t;
	int dx = 0, dy = 0;
	static constexpr int kLoose = 8;
	void Follow(const std::vector<housing::Cover> &covers, double x, double y, int &fx, int &fy) const;   // FX, FY: the place in the frame, changed when it is held
};

// the same for the buttons of the housing: Place::fingerW, fingerH and RowPlace::finger0, finger1, as near kWant as they stand apart
void Grow(housing::Layout &l, double units);

// (tests) planted errors
enum Plant { kNone, kNoZones, kFirst, kWide, kUnderBox, kDisabled, kCovered, kHarmWins, kNoHold, kMouseToo, kPuzzleToo, kNoGrow, kMenuToo, kNarrow, kBarSwipes };
extern int g_plant;

} // namespace zones
} // namespace pb
#endif
