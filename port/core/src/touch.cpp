// touch.cpp -- the touch front end (pb/touch.h; milestone M4).
#include "pb/touch.h"

#include "pb/win.h"

#include <algorithm>
#include <cstdlib>

namespace pb {

namespace {
class PbwinSink : public PointerSink {
public:
	void Move(int x, int y) override { pbwin::InputMouseMove(x, y, pbwin::Source::Touch); }
	void Button(int b, bool down, int x, int y) override { pbwin::InputMouseButton(b, down, x, y, pbwin::Source::Touch); }
	void Neutral(int x, int y) override { pbwin::InputNeutralMove(x, y); }
};
} // namespace

PointerSink &PbwinPointerSink()
{
	static PbwinSink s;
	return s;
}

void TouchMapper::Follow(int x, int y)
{
	m_fx = x;
	m_fy = y;
	m_far = std::max(m_far, std::max(std::abs(x - m_downX) - (m_cfg.slide ? m_cfg.aside : 0), std::abs(y - m_downY)));
	m_x = x;
	m_y = y;
	const int full = m_cfg.lift ? m_cfg.lift() : 0;
	if (full <= 0) return;
	const double risen = std::min(1.0, std::max(0, m_far - m_cfg.slop) / (double)std::max(1, m_cfg.ramp));
	const double room = std::min(1.0, std::max(0, m_cfg.floorY - y) / (2.0 * full));   // (the pointer then runs half as fast again as the finger)
	m_y = std::max(std::min(m_cfg.topY, y), y - (int)(full * risen * room + .5));
}

void TouchMapper::Down(int64_t finger, int x, int y, uint64_t ms)
{
	if (m_state != State::Idle) return;   // a second finger is ignored
	m_finger = finger;
	m_downX = m_x = x;
	m_downY = m_y = y;
	m_downMs = ms;
	if (m_cfg.wide) {
		m_far = 0;
		m_farMs = 0, m_park = m_upDue = m_late = false;
		m_hold = m_cfg.hold > 0 && !(m_cfg.aim && m_cfg.aim());   // (one that aims presses nothing before its lift)
		if (m_cfg.slide) m_state = State::Slide, m_hold = false;
		else if (Waits(ms)) m_state = State::Wait;
		else Press();
		return;
	}
	if (m_cfg.hoverOnDown || !m_cfg.longPressRight) m_sink->Move(x, y);
	if (!m_cfg.longPressRight) {
		m_sink->Button(0, true, x, y);
		m_state = State::Left;
		return;
	}
	m_state = State::Pending;
}

void TouchMapper::Press()
{
	m_state = m_cfg.aim && m_cfg.aim() ? State::Aim : State::Left;
	m_sink->Move(m_downX, m_downY);
	if (m_state == State::Left) m_sink->Button(0, true, m_downX, m_downY);
}

void TouchMapper::Enter(int64_t finger, int x, int y, uint64_t ms)
{
	if (m_state != State::Idle || !m_cfg.wide) return;
	m_finger = finger;
	m_downX = m_x = x;
	m_downY = m_y = y;
	m_downMs = ms;
	m_far = 0;
	m_farMs = 0, m_park = m_upDue = m_late = false;
	m_state = m_cfg.aim && m_cfg.aim() ? State::Aim : State::Look;
	m_sink->Move(x, y);
}

void TouchMapper::Move(int64_t finger, int x, int y, uint64_t ms)
{
	if (m_state == State::Idle || finger != m_finger) return;
	if (m_cfg.wide) {
		Tick(ms);
		Follow(x, y);
		if (m_state == State::Wait || m_state == State::Slide) return;
		if (m_state == State::Left && m_cfg.wait && m_cfg.wait()) { m_late = true; return; }   // (a turn of the piece it carries is on its way)
		if (m_state == State::Aim || m_state == State::Look || m_far > m_cfg.slop) m_sink->Move(m_x, m_y);
		if (m_state == State::Left && m_far > m_cfg.slop) Told(ms);
		return;
	}
	Tick(ms);
	if (m_state == State::Pending) {
		if (std::abs(x - m_downX) <= m_cfg.slop && std::abs(y - m_downY) <= m_cfg.slop) return;
		// a drag: the button goes down where the finger landed, then the finger's moves follow
		m_sink->Button(0, true, m_downX, m_downY);
		m_state = State::Left;
	}
	m_x = x;
	m_y = y;
	m_sink->Move(x, y);
}

void TouchMapper::Up(int64_t finger, int x, int y, uint64_t ms)
{
	if (m_state == State::Idle || finger != m_finger) return;
	if (m_cfg.wide) {
		Tick(ms);
		Follow(x, y);
		m_hold = false;                                        // (a tap: no second finger comes any more)
		if (m_state == State::Slide) {
			if (m_far > m_cfg.slop) { Finish(); return; }
			m_state = State::Wait;                                // (a click, as soon as nothing is in its way)
		}
		if (m_state == State::Wait && !Waits(ms)) { m_upDue = true; Tick(ms); return; }
		if (m_state == State::Wait || (m_state == State::Left && m_cfg.wait && m_cfg.wait())) { m_upDue = true; return; }
		if (m_state == State::Look) { Finish(); return; }
		if (m_state == State::Left && m_cfg.settle && m_far > m_cfg.slop && !(m_cfg.open && m_cfg.open())) {
			if (!m_farMs) m_sink->Move(m_x, m_y);
			Told(ms);
			if (Settles(ms)) { m_upDue = true; return; }
		}
		if (m_state == State::Aim) {
			if (m_far <= m_cfg.slop && !(m_cfg.scan && m_cfg.scan())) m_x = m_downX, m_y = m_downY;
			m_sink->Button(0, true, m_x, m_y);
		}
		else if (m_far <= m_cfg.slop || (m_cfg.open && m_cfg.open()) || (m_cfg.deaf && m_cfg.deaf())) m_x = m_downX, m_y = m_downY;
		m_sink->Button(0, false, m_x, m_y);
		Finish();
		return;
	}
	Tick(ms);
	switch (m_state) {
	case State::Pending:   // a tap
		m_sink->Button(0, true, m_downX, m_downY);
		m_sink->Button(0, false, x, y);
		break;
	case State::Left:
		m_sink->Button(0, false, x, y);
		break;
	case State::Right:
		m_sink->Button(1, false, x, y);
		break;
	default:
		break;
	}
	Finish();
}

void TouchMapper::Cancel(int64_t finger, uint64_t)
{
	if (m_state == State::Idle || finger != m_finger) return;
	if (m_cfg.wide && m_state == State::Left && ((m_cfg.open && m_cfg.open()) || (m_cfg.deaf && m_cfg.deaf()))) m_sink->Button(0, false, m_downX, m_downY);
	else if (m_cfg.wide && m_state == State::Left && m_cfg.lift && m_cfg.lift() > 0) m_sink->Button(0, false, m_x, m_y);
	else if (m_state == State::Left) m_sink->Button(0, false, m_cfg.neutralX, m_cfg.neutralY);
	if (m_state == State::Right) m_sink->Button(1, false, m_cfg.neutralX, m_cfg.neutralY);
	Finish();
}

void TouchMapper::Hurry(uint64_t ms)
{
	if (m_state != State::Left || !m_upDue || !Settles(ms) || (m_cfg.wait && m_cfg.wait())) return;
	Follow(m_fx, m_fy);
	if (!m_cfg.taken || !m_cfg.taken()) m_x = m_downX, m_y = m_downY;
	m_sink->Button(0, false, m_x, m_y);
	Finish();
}

void TouchMapper::Finish()
{
	m_state = State::Idle;
	if (m_cfg.wide) m_park = true;
	else if (m_cfg.neutralAfterUp) m_sink->Neutral(m_cfg.neutralX, m_cfg.neutralY);
}

void TouchMapper::Tick(uint64_t ms)
{
	if (m_state == State::Wait && !Waits(ms)) {
		m_hold = false;
		const int x = m_x, y = m_y;
		Press();
		if (m_far > m_cfg.slop && !m_upDue) { m_sink->Move(x, y); if (m_state == State::Left) Told(ms); }
		if (m_upDue) { m_upDue = false; Up(m_finger, m_fx, m_fy, ms); }
		return;
	}
	if (m_state == State::Left && (m_late || m_upDue) && !(m_cfg.wait && m_cfg.wait()) && !(m_upDue && Settles(ms))) {
		m_late = false;
		Follow(m_fx, m_fy);
		if (m_far > m_cfg.slop) { m_sink->Move(m_x, m_y); Told(ms); }
		if (m_upDue) { m_upDue = false; Up(m_finger, m_fx, m_fy, ms); }
		return;
	}
	if (m_state != State::Pending || !m_cfg.longPressRight) return;
	if (ms - m_downMs >= m_cfg.longPressMs) {
		m_sink->Button(1, true, m_downX, m_downY);
		m_state = State::Right;
	}
}

uint32_t TouchMapper::NextDeadline(uint64_t ms) const
{
	if (m_state == State::Wait || (m_state == State::Left && m_upDue)) return 2;
	if (m_state != State::Pending || !m_cfg.longPressRight) return UINT32_MAX;
	uint64_t due = m_downMs + m_cfg.longPressMs;
	return due <= ms ? 0 : (uint32_t)(due - ms);
}

} // namespace pb
