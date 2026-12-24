// pb/touch.h -- the touch front end: fingers mapped to the mouse messages the game expects (milestone M4,
// docs/PORT_M4.md; PORT_PLAN 4.2 "tap = click, drag = drag, long press = right button"; APP_AND_SCREENS 5.5;
// UI_TOOLKIT 6).
//
// What the unchanged game code needs from a "mouse" (APP_AND_SCREENS 5.5):
//  * a WM_MOUSEMOVE to the point before a button goes down there (hover: MouseEnter, focus, mo.wav, status text);
//  * button down and up at the finger's points; the up reaches the object that saw the down through the game's own
//    capture (CScreen::Capture 0x4fae10), also when the finger leaves the object or the frame;
//  * after the finger lifts, a move to a neutral point outside every object, so hover, highlight and status text
//    are cleared (the game expects a mouse that stays somewhere); it must differ from the previous move because
//    CScreen::HandleMsg 0x4fa190 drops moves with an unchanged lParam;
//  * a double tap becomes WM_LBUTTONDBLCLK through the queue's own double-click rule (pbwin Config::doubleClickTouch).
//
// The gesture rules below are DEFAULTS FOR THE OWNER (PORT_REQUIREMENTS 5.3, decision D-touch):
//  * long press = right button (5.3 item 2): with `longPressRight` the left button is held back until the finger
//    moves more than `slop` frame pixels (drag: left down at the first point, then the moves) or lifts (tap: down and
//    up together) or stays `longPressMs` (right down; right up when the finger lifts). The cost: the pressed look of a
//    button appears only when the finger lifts or moves. With `longPressRight` off the left button goes down at once.
//    Note 5.3 item 6: Slices' own 0.75 s hold-to-drag and Jesse's 500 ms tab hover compete with this timing.
//  * hover on touch-down (5.3 item 1): `hoverOnDown` sends the move when the finger lands (status text and hover
//    sound appear while the finger is down). Off: the move is sent together with the button.
//  * neutral point (-1, -1): outside the frame, so it hits no object (CScreen reads lParam & 0xffff = 65535).
//  * a second finger is ignored while the first one is down (two-finger gestures: not decided, 5.3 items 2-3).
//  * a cancelled touch (the system took the gesture) releases the button at the neutral point: the object sees the
//    up outside itself and does not fire.
//
// THE WIDE VIEW (TCH2, docs/PORT_WIDE.md, the owner 2026-12-23) has rules of its own (`wide`; ORIGINAL keeps those above):
//  * the press counts at once; there is no long press;
//  * a finger that stays within `slop` is a tap: the button goes up where it went down;
//  * a finger that carries a piece (`lift` > 0) has the game's pointer above it, up to that many frame pixels: the more the further it has gone from
//    its first point, never less again, and less near the picture's lower edge, else the lowest rows could not be reached. The release is at the
//    same place as the last move;
//  * `aim` (the magnifier in Find and Fill): the finger only points, the click comes with the lift;
//  * the pointer is not sent away by Finish: ParkDue says that it should be, the caller does it when the game has read the lift (Overlap may hold a
//    piece by then, which hangs on the pointer);
//  * a touch the system takes away puts a carried piece down where it is.
#ifndef PB_TOUCH_H
#define PB_TOUCH_H
#include <cstdint>
#include <functional>

namespace pb {

struct TouchConfig {
	bool longPressRight = true;
	uint32_t longPressMs = 500;
	int slop = 8;                 // frame pixels a finger may wander before a press becomes a drag
	bool hoverOnDown = true;
	bool neutralAfterUp = true;
	int neutralX = -1, neutralY = -1;
	bool wide = false;
	std::function<int()> lift;    // (wide) how far above the finger what it carries now is to stand; 0: it carries nothing
	std::function<bool()> aim;    // (wide) this press only points
	int floorY = 582;             // (wide) no lift from here down: the top of the game's bottom rail
	int ramp = 40;                // (wide) the way in which the piece rises to its full lift
};

// Where the mapped mouse goes (frame coordinates). The default sends to pbwin (InputMouseMove / InputMouseButton /
// InputNeutralMove with Source::Touch); tests can record instead.
class PointerSink {
public:
	virtual ~PointerSink() = default;
	virtual void Move(int x, int y) = 0;
	virtual void Button(int button, bool down, int x, int y) = 0;   // 0 left, 1 right
	virtual void Neutral(int x, int y) = 0;
};
PointerSink &PbwinPointerSink();

class TouchMapper {
public:
	explicit TouchMapper(PointerSink &sink = PbwinPointerSink(), const TouchConfig &cfg = TouchConfig()) : m_sink(&sink), m_cfg(cfg) {}
	void SetConfig(const TouchConfig &c) { m_cfg = c; }
	const TouchConfig &Config() const { return m_cfg; }

	// frame coordinates (already clamped by the caller), `ms` a monotonic millisecond time
	void Down(int64_t finger, int x, int y, uint64_t ms);
	void Move(int64_t finger, int x, int y, uint64_t ms);
	void Up(int64_t finger, int x, int y, uint64_t ms);
	void Cancel(int64_t finger, uint64_t ms);
	void Tick(uint64_t ms);                 // fires the long press when due
	// ms until the long press is due (UINT32_MAX = nothing pending)
	uint32_t NextDeadline(uint64_t ms) const;
	bool Active() const { return m_state != State::Idle; }
	int64_t Finger() const { return m_finger; }              // (while Active)
	bool Aiming() const { return m_state == State::Aim; }
	bool ParkDue() const { return m_park && !Active(); }     // (wide)
	void Parked() { m_park = false; }

private:
	enum class State { Idle, Pending, Left, Right, Aim };
	void Finish();
	void Follow(int x, int y);        // (wide) m_x, m_y = the game's pointer for a finger at X, Y
	PointerSink *m_sink;
	TouchConfig m_cfg;
	State m_state = State::Idle;
	int64_t m_finger = 0;
	int m_downX = 0, m_downY = 0, m_x = 0, m_y = 0;
	uint64_t m_downMs = 0;
	int m_far = 0;                    // (wide) the furthest the finger has been from its first point
	bool m_park = false;
};

} // namespace pb
#endif
