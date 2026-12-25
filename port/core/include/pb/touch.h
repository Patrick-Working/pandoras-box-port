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
//  * (PAN1) `slide`: the finger moves the enlarged picture; only a tap is a click, and it comes with the lift, where the finger landed;
//  * (TCH3) `wait`: a click of the housing's own is still on its way to the game: the press comes after it, not into the midst of it;
//  * (TCH3) Enter: a finger that landed elsewhere has come into the picture while nothing else is there: it looks and never presses (with `aim` it aims).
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
	std::function<bool()> scan;   // (wide) and the player sees where to, enlarged: the lift counts where the finger is then; otherwise a tap counts where it landed
	std::function<bool()> wait;   // (wide) the press has to wait a moment
	bool slide = false;           // (wide, PAN1) the next landing takes nothing and the picture is enlarged: a finger that moves slides it and presses nothing
	                              // from landing to lift; the press of one that does not move comes with its lift
	int aside = 0;                // (wide, LST1: `slide` in a list) so far sideways a finger may go and has not moved
	std::function<bool()> open;   // (wide) the game still waits what becomes of this press: it is let go where it was, whatever ends it
	uint32_t hold = 0;            // (wide) the press is held back so long, or until the lift: a second finger may follow (two fingers enlarge the picture)
	uint32_t settle = 0;          // (wide) a lift that is not a tap comes at least so long after the first move the game was told: it takes the pointer to
	                              // itself (capture) between two messages, and without that never hears a lift beside the puzzle's window (Slices)
	std::function<bool()> taken;  // (wide) the game has taken the pointer to itself
	std::function<bool()> deaf;   // (wide) it would not hear a lift elsewhere: it is let go where the press was, whatever ends it
	int topY = 0;                 // (wide) no lift above this line: the top of what is seen of the picture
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
	bool Aiming() const { return m_state == State::Aim || m_state == State::Look || (m_state == State::Wait && m_cfg.aim && m_cfg.aim()); }   // no button is down
	bool Looking() const { return m_state == State::Look; }
	bool Unpressed() const { return Active() && (m_state == State::Wait || m_state == State::Slide || Aiming()); }   // the game has heard of no press yet
	bool Waiting() const { return m_state == State::Wait; }
	void Hurry(uint64_t ms);                                 // (wide) another finger lands: a lift that only settles comes now, where the game hears it
	void Enter(int64_t finger, int x, int y, uint64_t ms);   // (wide)
	bool Resting(uint64_t ms) const { return Active() && m_far <= m_cfg.slop && ms - m_downMs >= kRestMs; }   // it has not moved for so long
	static constexpr uint32_t kRestMs = 500;
	void Again() { m_late = m_state == State::Left; }        // (wide) the pointer was elsewhere for a moment: it goes back to the finger once nothing has to wait
	int DownX() const { return m_downX; }
	int DownY() const { return m_downY; }
	bool Sliding() const { return m_state == State::Slide && m_far > m_cfg.slop; }   // (wide) its moves go to the picture, not to the game
	bool Slides() const { return m_state == State::Slide; }                          // (wide) ... or will, as soon as it moves
	bool ParkDue() const { return m_park && !Active(); }     // (wide)
	void Parked() { m_park = false; }

private:
	enum class State { Idle, Pending, Left, Right, Aim, Look, Wait, Slide };
	bool Waits(uint64_t ms) const { return (m_cfg.wait && m_cfg.wait()) || (m_hold && ms - m_downMs < m_cfg.hold); }
	void Told(uint64_t ms) { if (!m_farMs) m_farMs = ms ? ms : 1; }
	bool Settles(uint64_t ms) const { return m_farMs && ms - m_farMs < m_cfg.settle; }
	void Press();                     // (wide) the finger counts from now on
	void Finish();
	void Follow(int x, int y);        // (wide) m_x, m_y = the game's pointer for a finger at X, Y
	PointerSink *m_sink;
	TouchConfig m_cfg;
	State m_state = State::Idle;
	int64_t m_finger = 0;
	int m_downX = 0, m_downY = 0, m_x = 0, m_y = 0;
	uint64_t m_downMs = 0;
	int m_far = 0;                    // (wide) the furthest the finger has been from its first point
	bool m_hold = false;              // (wide) the press may still turn out to be one of two fingers
	uint64_t m_farMs = 0;             // (wide) when the game was first told that the finger moved away; 0: not yet
	bool m_park = false;
	int m_fx = 0, m_fy = 0;           // (wide) the finger itself
	bool m_late = false;              // (wide) its last move is still to be told
	bool m_upDue = false;             // (wide) lifted while the press had to wait
};

} // namespace pb
#endif
