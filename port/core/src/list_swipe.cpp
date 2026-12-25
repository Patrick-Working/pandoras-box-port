// list_swipe.cpp -- LST1: a finger swipes the lists and the long texts. See pb/list_swipe.h.
#include "pb/list_swipe.h"

#include <algorithm>
#include <cmath>

namespace pb {

namespace {
constexpr uint64_t kWayMs = 100, kRestMs = 60;   // the speed is that of the last tenth of a second; a finger that rests before its lift throws nothing
CListBox *List(unsigned id) { return dynamic_cast<CListBox *>(FW().Obj(id)); }
CScrMediaView *Text(unsigned id) { return dynamic_cast<CScrMediaView *>(FW().Obj(id)); }
} // namespace

bool ListSwipe::There() const { return zones::InFrontNow(m_wnd, m_id); }

bool ListSwipe::Read()
{
	int at = 0;
	if (CListBox *l = List(m_id)) {
		if (l->m_rowHeight < 1) return false;
		m_row = l->m_rowHeight;
		m_most = l->LastTopRow() * m_row;
		at = l->TopRow();
	} else if (CScrMediaView *t = Text(m_id)) {
		m_row = 1;
		m_most = t->LastTopPixel();
		at = t->ScrolledBy();
	} else {
		return false;
	}
	if (at != m_shown || m_pos > std::max(m_most, at * m_row)) {                   // (the bar, a key or the game itself has moved it: from there)
		m_shown = at;
		m_pos = at * m_row;
		m_runs = false;
		if (!m_way.empty()) m_y0 = m_way.back().y, m_from = m_pos;
	}
	return true;
}

void ListSwipe::Show(double to)
{
	m_pos = plant == kPast ? std::max(0.0, to) : std::min(std::max(0.0, to), m_most);
	const int at = (int)std::floor(m_pos / m_row + .5);
	if (at == m_shown) return;
	m_shown = at;
	if (CListBox *l = List(m_id)) l->ShowFromRow(at);
	else if (CScrMediaView *t = Text(m_id)) t->ShowFromPixel(at);
}

void ListSwipe::Catch()
{
	m_caught = m_runs && plant != kNoCatch ? m_id : 0;
	Stop();
}

bool ListSwipe::Land(const std::vector<housing::Cover> &covers, double x, double y, const zones::Thing *at, uint64_t ms)
{
	Stop();
	m_stopped = false;
	m_way.clear();
	if (!zones::ScrollsAt(covers, (int)std::floor(x), (int)std::floor(y), at, m_wnd, m_id)) return false;
	m_shown = -1;
	if (!Read()) return false;
	m_stopped = m_caught == m_id;
	m_held = true;
	m_moves = false;
	m_y0 = y;
	m_from = m_pos;
	m_way.push_back(At{ms, y});
	return true;
}

void ListSwipe::Move(double y, uint64_t ms)
{
	if (!m_held || !Read()) return;
	if (!m_way.empty() && ms - m_way.back().ms > kRestMs) m_way.assign(1, At{ms - 16, m_way.back().y});   // (it has rested: its speed counts from now on)
	m_way.push_back(At{ms, y});
	while (m_way.size() > 2 && ms - m_way.front().ms > kWayMs) m_way.erase(m_way.begin());
	if (!m_moves) {
		if (std::fabs(y - m_y0) <= kStart) return;
		m_moves = true;
		if (plant != kJump) m_y0 += y < m_y0 ? -kStart : kStart;   // (it begins to go where it stands)
	}
	const double to = plant == kBack ? m_from + (y - m_y0) : m_from - (y - m_y0);
	Show(to);
	if (to != m_pos) m_y0 = y, m_from = m_pos;                // (at an end: the way back begins at once)
}

void ListSwipe::Lift(uint64_t ms)
{
	if (!m_held) return;
	m_held = false;
	if (!m_moves || m_way.size() < 2 || !Read()) return;
	const At a = m_way.front(), b = m_way.back();
	if (ms - b.ms > kRestMs) return;
	double v = (a.y - b.y) * 1000 / (double)std::max<uint64_t>(ms - a.ms, 16);
	if (std::fabs(v) < kLeast) return;
	v = std::min(std::max(v, -kMost), kMost);
	m_runs = true;
	m_since = ms;
	m_from = m_pos;
	m_far = v * kRunMs / 1000 * (plant == kBack ? -1 : 1);
	if (m_row > 1) m_far = std::floor((m_from + m_far) / m_row + .5) * m_row - m_from;   // (to a whole row: else the last one might come a second after the others)
}

void ListSwipe::Tick(uint64_t ms)
{
	if (!m_runs) return;
	if (!There() || !Read() || !m_runs) { Stop(); return; }
	const double t = (double)(ms - m_since);
	if (plant == kForever) { Show(m_most / 2 + std::sin(t / 200) * m_most / 2); return; }
	const double left = m_far * std::exp(-t / kRunMs), to = m_from + m_far - left;
	Show(to);
	const double end = std::min(std::max(0.0, m_from + m_far), m_most);
	if (to != m_pos || std::fabs(left) < 3 || (m_row > 1 && std::floor(end / m_row + .5) == m_shown)) m_runs = false;   // (nothing more would be seen of it)
}

} // namespace pb
