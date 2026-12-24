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
	m_far = std::max(m_far, std::max(std::abs(x - m_downX), std::abs(y - m_downY)));
	m_x = x;
	m_y = y;
	const int full = m_cfg.lift ? m_cfg.lift() : 0;
	if (full <= 0) return;
	const double risen = std::min(1.0, std::max(0, m_far - m_cfg.slop) / (double)std::max(1, m_cfg.ramp));
	const double room = std::min(1.0, std::max(0, m_cfg.floorY - y) / (2.0 * full));   // (the pointer then runs half as fast again as the finger)
	m_y = std::max(0, y - (int)(full * risen * room + .5));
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
		m_park = false;
		m_sink->Move(x, y);
		m_state = m_cfg.aim && m_cfg.aim() ? State::Aim : State::Left;
		if (m_state == State::Left) m_sink->Button(0, true, x, y);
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

void TouchMapper::Move(int64_t finger, int x, int y, uint64_t ms)
{
	if (m_state == State::Idle || finger != m_finger) return;
	if (m_cfg.wide) {
		Follow(x, y);
		if (m_state == State::Aim || m_far > m_cfg.slop) m_sink->Move(m_x, m_y);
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
		Follow(x, y);
		if (m_state == State::Aim) m_sink->Button(0, true, m_x, m_y);
		else if (m_far <= m_cfg.slop) m_x = m_downX, m_y = m_downY;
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
	if (m_cfg.wide && m_state == State::Left && m_cfg.lift && m_cfg.lift() > 0) m_sink->Button(0, false, m_x, m_y);
	else if (m_state == State::Left) m_sink->Button(0, false, m_cfg.neutralX, m_cfg.neutralY);
	if (m_state == State::Right) m_sink->Button(1, false, m_cfg.neutralX, m_cfg.neutralY);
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
	if (m_state != State::Pending || !m_cfg.longPressRight) return;
	if (ms - m_downMs >= m_cfg.longPressMs) {
		m_sink->Button(1, true, m_downX, m_downY);
		m_state = State::Right;
	}
}

uint32_t TouchMapper::NextDeadline(uint64_t ms) const
{
	if (m_state != State::Pending || !m_cfg.longPressRight) return UINT32_MAX;
	uint64_t due = m_downMs + m_cfg.longPressMs;
	return due <= ms ? 0 : (uint32_t)(due - ms);
}

} // namespace pb
