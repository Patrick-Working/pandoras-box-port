// pb/list_swipe.h -- LST1 (docs/PORT_TOUCH.md 11): a FINGER swipes the lists (CListBox) and the long texts (CScrMediaView) in the WIDE view. The mouse, the
// wheel, the keys, the bar and the ORIGINAL view know nothing of this.
//
// A finger that lands on the rows or on the text presses nothing yet: once it has gone kStart units up or down the list goes with it, without a jump, and the
// lift picks nothing; a finger that stays is a tap, and its press comes with the lift (pb/touch.h, `slide`). A text goes by single pixels, a list by whole
// rows, as the game draws it: the row that was taken stays under the finger to within one row. After a quick swipe it runs on, slower and slower, and ends by
// itself; it stops at the first and the last row and when a finger lands. The time is the caller's.
#ifndef PB_LIST_SWIPE_H
#define PB_LIST_SWIPE_H
#include "pb/touch_zones.h"

#include <cstdint>
#include <vector>

namespace pb {

class ListSwipe {
public:
	static constexpr int kStart = 12;                 // units (1.4 mm on the phone) up or down before it scrolls
	static constexpr int kAside = 12;                 // and so much more sideways before it is no tap
	static constexpr double kRunMs = 250;             // the run-on: its speed falls to 1/e in this time, so it goes on by a quarter of a second's way
	static constexpr double kLeast = 150, kMost = 3000;   // units a second: slower ones do not run on; none is faster

	// a finger anywhere: what runs stands still. Then, if it landed on a list or text (AT: the thing it counts for, null: what lies at X, Y): it is this one's
	void Catch();
	bool Land(const std::vector<housing::Cover> &covers, double x, double y, const zones::Thing *at, uint64_t ms);
	void Move(double y, uint64_t ms);                 // the finger, wherever it is
	void Lift(uint64_t ms);
	void Stop() { m_held = m_runs = false; }
	void Tick(uint64_t ms);
	bool Held() const { return m_held; }              // a finger has it
	bool Runs() const { return m_runs; }
	bool Caught() const { return m_stopped; }         // the finger that has it stopped it: its tap picks nothing
	bool There() const;                               // the window it is in is still the one in front
	unsigned Id() const { return m_id; }

	// (tests) planted errors
	enum Planted { kNone, kBack, kPast, kForever, kJump, kNoCatch };
	int plant = kNone;
private:
	bool Read();                                      // where it stands, how far it goes; false: it is gone
	void Show(double to);
	unsigned m_id = 0, m_caught = 0;
	pbwin::HWND m_wnd = nullptr;
	bool m_held = false, m_runs = false, m_moves = false, m_stopped = false;
	double m_row = 1, m_most = 0;                     // units a step (a row, a pixel of the text); how far it goes
	double m_pos = 0;                                 // units above the first line that is seen
	int m_shown = 0;                                  // the step that was shown last
	double m_y0 = 0, m_from = 0;                      // the finger and the place at the start of the way
	struct At { uint64_t ms; double y; };
	std::vector<At> m_way;                            // the last tenth of a second
	uint64_t m_since = 0;
	double m_far = 0;                                 // the run-on: from M_FROM since M_SINCE, so far without the ends
};

} // namespace pb
#endif
