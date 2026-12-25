// hd_work.cpp -- HDP1: see hd_work.h
#include "hd_work.h"
#include "../hd/hd_cost.h"
#include "android_calls.h"
#include "pb/game_state.h"
#include "pb/ui.h"

#include <cmath>
#include <ctime>
#include <fstream>
#include <sstream>

namespace fs = std::filesystem;

namespace pbapp {

HdFileWork::HdFileWork(fs::path folder, HdCalls calls) : m_folder(std::move(folder)), m_calls(std::move(calls)) 
{
	std::function<void()> none;
	std::swap(none, m_calls.changed);                           // (what is there now is in use already)
	Tick();
	std::swap(none, m_calls.changed);
}

std::string HdFileWork::TimeText(double s)
{
	const int m = std::max(1, (int)std::floor(s / 60 + .5));
	if (m < 60) return "about " + std::to_string(m) + (m == 1 ? " minute" : " minutes");
	const int h = m / 60, r = m % 60;
	return "about " + std::to_string(h) + (h == 1 ? " hour" : " hours") + (r ? " " + std::to_string(r) + " minutes" : "");
}

bool HdFileWork::AnyPicture(const fs::path &folder)
{
	std::error_code ec;
	for (const auto &e : fs::directory_iterator(folder / "hdpics", ec)) if (e.path().extension() == ".hdp") return true;
	return false;
}

void HdFileWork::Read()
{
	m_read = Clock::now();
	State n;
	m_ended = 0;
	std::ifstream f(m_folder / "hdwork", std::ios::binary);
	std::string head, kind, part;
	double share = 0, left = 0;
	int done = 0, all = 0;
	long long stamp = 0;
	if (std::getline(f, head) && (std::istringstream(head) >> kind >> share >> left >> done >> all >> stamp)) {
		m_stamp = stamp;
		std::getline(f, n.why);
		std::istringstream again(head);
		for (int i = 0; i < 7; i++) again >> part;
		n.gui = part == "interface";
		n.share = std::min(1.0, std::max(0.0, share));
		n.time = all > 0 && left > 0 ? TimeText(left) + " left" : "";
		const bool silent = std::llabs((long long)std::time(nullptr) - stamp) > kSilent;
		m_ended = silent && kind == "work" ? stamp : 0;
		if (kind == "done") n.kind = Finished;
		else if (kind == "work" && !silent) { n.kind = Works; if (!all) n.time = "looking at the disc's pictures"; }
		else if (kind == "wait" && !silent) n.kind = Waits;
		else if (kind == "noroom") { n.kind = Failed; n.why = "There is not enough free space on this device."; }
		else if (kind == "failed") { n.kind = Failed; n.why = "Something went wrong. The finished pictures are kept."; }
		if (n.kind == Idle || n.kind == Finished) n.why.clear();
	}
	// what was just pressed holds until the other process has answered
	if (m_wanted && m_stamp > m_before && (m_wanted == 1 ? n.kind != Idle : n.kind != Works && n.kind != Waits)) m_wanted = 0;
	if (m_wanted && m_read - m_asked > std::chrono::seconds(10)) {
		if (m_wanted == 2 && (kind == "work" || kind == "wait")) {   // Stop was pressed, and there is nobody any more who could write it down: it must not go on by itself
			f.close();
			std::ofstream w(m_folder / "hdwork", std::ios::trunc | std::ios::binary);
			w << "stopped" << head.substr(kind.size()) << "\n\n";
			m_ended = 0;
			n.kind = Idle;
		}
		m_wanted = 0;
	}
	if (m_wanted == 1) { if (n.gui != m_gui) n.share = 0; n.gui = m_gui; n.kind = Works; n.why.clear(); n.time = "starting"; }
	if (m_wanted == 2) { n.kind = Idle; n.why.clear(); }
	// what each choice would take: the work that is left of it, at this device's speed. The interface comes first in both, so EVERYTHING up to its share is the interface
	pb::hd::Cost speed = pb::hd::kPhone, own;
	double stretch = pb::hd::kStretch, s4 = 0;
	std::ifstream g(m_folder / "hdpics" / "speed");
	if (g >> own.slow >> own.fast >> own.rest && own.slow > 1e-9 && own.slow < .1 && own.fast > 1e-9 && own.fast < .1 && own.rest > 1e-10 && own.rest < .01) { speed = own; if (g >> s4 && s4 >= 1 && s4 < 5) stretch = s4; }
	const double inter = pb::hd::Seconds(pb::hd::kInterface, speed) * stretch, every = pb::hd::Seconds(pb::hd::kEverything, speed) * stretch;
	const double part1 = n.kind == Finished ? 1 : n.share, made = n.gui ? part1 * inter : part1 * every;
	if (inter - made > 20) n.timeGui = TimeText(inter - made);
	if (every - made > 20) n.timeAll = TimeText(every - made);
	m_state = n;
}

pb::housing::HdWork::State HdFileWork::Now()
{
	if (Clock::now() - m_read > std::chrono::milliseconds(500)) Read();
	return m_state;
}

void HdFileWork::Start(bool gui) { Begin(gui, false); }
void HdFileWork::Begin(bool gui, bool again)
{
	m_before = m_stamp;
	m_gui = gui;
	m_asked = Clock::now();
	m_wanted = m_calls.start && m_calls.start(m_calls.cities ? m_calls.cities() : std::vector<int>(), gui, again) ? 1 : 0;
	Read();
}

void HdFileWork::Look()
{
	m_wanted = 0;
	if (m_calls.look) m_calls.look();
}

void HdFileWork::Stop()
{
	m_before = m_stamp - 1;
	m_asked = Clock::now();
	m_wanted = 2;
	if (m_calls.stop) m_calls.stop();
	Read();
}

void HdFileWork::Tick()
{
	Now();
	// nobody stopped it, and it is silent for long: the phone ended it for good (OnePlus's guard for the battery; Android itself would have begun it again).
	// Once for each such end; one that fails again and again gives up by itself (HdService.java)
	if (m_ended && m_ended != m_again && !m_wanted && (long long)std::time(nullptr) - m_ended > kGone && m_calls.start) {
		const long long ended = m_ended;
		Begin(m_state.gui, true);
		if (m_wanted == 1) m_again = ended;
	}
	std::error_code ec;
	const auto t = fs::last_write_time(m_folder / "hdui", ec);
	const std::string look = ec ? "" : std::to_string((long long)t.time_since_epoch().count());
	const bool any = m_any || AnyPicture(m_folder);
	const bool news = look != m_look || any != m_any;
	m_look = look;
	m_any = any;
	if (news && m_calls.changed) m_calls.changed();
}

std::shared_ptr<pb::housing::HdWork> MakeHdWork(const fs::path &user, const fs::path &data, std::function<void()> changed)
{
#ifdef __ANDROID__
	HdCalls c;
	c.start = [user, data](const std::vector<int> &first, bool gui, bool again) { return android::HdStart(data.string(), user.string(), first, gui, again); };
	c.look = [user, data] { android::HdLook(data.string(), user.string()); };
	c.stop = [] { android::HdStop(); };
	c.cities = [] {                                             // the city the player is in, then those he has not solved yet
		std::vector<int> v;
		static const int chain[7][5] = {{21, 6, 16, 22, 10}, {27, 24, 14, 25, 13}, {23, 2, 12, 11, 15}, {9, 19, 7, 31, 29}, {18, 5, 32, 3, 30}, {1, 8, 33, 28, 20}, {26, 17, 4, 35, 34}};   // (ui_city.cpp)
		const pb::GameState *g = pb::TheApp().game.get();
		auto solved = [g](uint32_t k) { const auto i = g->m_mapDE8.find(k); return i != g->m_mapDE8.end() && i->second; };
		const int level = g && g->m_nLevel >= 1 && g->m_nLevel <= 7 ? g->m_nLevel : 1;
		if (g && g->m_ed8 >= 1 && g->m_ed8 <= 35) v.push_back(g->m_ed8);
		for (int l = level; l <= 7; l++)
			for (int c : chain[l - 1])
				if (!g || !solved((uint32_t)(l * 10000 + c * 100))) v.push_back(c);
		return v;
	};
	c.changed = std::move(changed);
	return std::make_shared<HdFileWork>(user, std::move(c));
#else
	(void)user; (void)data; (void)changed;                      // (no upscaling of its own there yet)
	return nullptr;
#endif
}

} // namespace pbapp
