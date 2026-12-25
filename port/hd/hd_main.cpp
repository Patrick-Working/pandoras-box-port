// hd_main.cpp -- HDP1 (docs/PORT_HDPHONE.md): pb_hd, the work without a window, for tests.
// usage: pb_hd DATA_ROOT --out DIR [--models DIR [--cpu] [--tile-slow N] [--tile-fast N] [--threads N]] [--tool EXE] [--recorded DIR]...
//              [--first 12,13] [--only 1612,400] [--dump DIR] [--list] [--look] [--thrift CORES] [--gui] [--stop-after SECONDS] [--room BYTES] [--plant once|black|noise|wrong|size|none|always] [--plant-at N]
// exit: 0 all done, 3 stopped, 4 no room, 1 failed, 2 wrong use
#include "hd_maker.h"
#include "hd_tool.h"
#include "pb/game_files.h"
#include "pb/os_files.h"

#include <algorithm>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sstream>
#include <thread>

using namespace pb;
using namespace pb::hd;

namespace {
Stop g_stop;
void OnSignal(int) { g_stop.now = true; }
std::chrono::steady_clock::time_point g_look;
double g_longest = 0;
void Seen()
{
	const auto t = std::chrono::steady_clock::now();
	g_longest = std::max(g_longest, std::chrono::duration<double>(t - g_look).count());
	g_look = t;
}

// (the time it takes to read a recorded picture is not this program's)
class NotCounted : public Model {
public:
	explicit NotCounted(std::unique_ptr<Model> m) : m_m(std::move(m)) {}
	std::string What() const override { return m_m->What(); }
	bool Careful() override { return m_m->Careful(); }
	bool Run(bool slow, const Rgb8 &in, Rgb8 &out, const Stop &stop, const std::function<void(double)> &step, std::string &why) override
	{
		Check(stop);
		const bool ok = m_m->Run(slow, in, out, stop, step, why);
		g_look = std::chrono::steady_clock::now();
		return ok;
	}
private:
	std::unique_ptr<Model> m_m;
};

// a model that goes wrong at its Nth picture until it is told to be careful ("once": only that one time; "always")
class Planted : public Model {
public:
	Planted(std::unique_ptr<Model> m, std::string how, int at) : m_m(std::move(m)), m_how(std::move(how)), m_at(at) {}
	std::string What() const override { return m_m->What() + (m_told ? ", told to be careful" : ""); }
	bool Careful() override { m_told++; return !m_out++; }       // (one more careful way)
	bool Run(bool slow, const Rgb8 &in, Rgb8 &out, const Stop &stop, const std::function<void(double)> &step, std::string &why) override
	{
		const bool now = m_how == "once" ? ++m_n == m_at : ++m_n >= m_at && (!m_out || m_how == "always");
		if (now && m_how == "none") { why = "planted: no picture"; return false; }
		if (!m_m->Run(slow, in, out, stop, step, why)) return false;
		if (!now) return true;
		unsigned r = 1;
		for (uint8_t &q : out.v) {
			if (m_how == "black" || m_how == "once" || m_how == "always") q = 0;
			else if (m_how == "noise") q = (uint8_t)((r = r * 1103515245 + 12345) >> 16);
		}
		if (m_how == "wrong") std::rotate(out.v.begin(), out.v.begin() + (std::ptrdiff_t)(out.v.size() / 2), out.v.end());
		if (m_how == "size") { out.h--; out.v.resize(out.v.size() - (size_t)out.w * 3); }
		return true;
	}
private:
	std::unique_ptr<Model> m_m;
	std::string m_how;
	int m_at, m_n = 0, m_out = 0, m_told = 0;
};
} // namespace

const std::chrono::steady_clock::time_point g_start = std::chrono::steady_clock::now();
int main(int argc, char **argv)
{
	std::string models, tool, plant;
	std::vector<std::filesystem::path> recorded;
	MakeOptions o;
	NcnnOptions no;
	double stopAfter = 0;
	int plantAt = 1;
	bool list = false, look = false;
	auto split = [](const std::string &s) { std::vector<std::string> v; std::stringstream f(s); for (std::string q; std::getline(f, q, ',');) v.push_back(q); return v; };
	for (int i = 2; i < argc; i++) {
		const std::string a = argv[i];
		auto next = [&] { return i + 1 < argc ? std::string(argv[++i]) : std::string(); };
		if (a == "--out") o.out = next();
		else if (a == "--models") models = next();
		else if (a == "--cpu") no.gpu = false;
		else if (a == "--tile-slow") no.tileSlow = std::atoi(next().c_str());
		else if (a == "--tile-fast") no.tileFast = std::atoi(next().c_str());
		else if (a == "--threads") no.threads = std::atoi(next().c_str());
		else if (a == "--tool") tool = next();
		else if (a == "--recorded") recorded.push_back(next());
		else if (a == "--first") for (const std::string &q : split(next())) o.first.push_back(std::atoi(q.c_str()));
		else if (a == "--only") o.only = split(next());
		else if (a == "--dump") o.dump = next();
		else if (a == "--stop-after") stopAfter = std::atof(next().c_str());
		else if (a == "--room") o.roomTest = std::strtoull(next().c_str(), nullptr, 10);
		else if (a == "--plant") plant = next();
		else if (a == "--plant-at") plantAt = std::atoi(next().c_str());
		else if (a == "--list") list = true;
		else if (a == "--thrift") { g_stop.thrift = std::atof(next().c_str()); g_stop.burst = 1; }
		else if (a == "--warm") g_stop.warm = std::atof(next().c_str());
		else if (a == "--look") look = true;
		else if (a == "--gui") o.gui = true;
		else { std::printf("unknown: %s\n", a.c_str()); return 2; }
	}
	if (argc < 2 || o.out.empty()) { std::printf("usage: pb_hd DATA_ROOT --out DIR ... (hd_main.cpp)\n"); return 2; }
	std::string why;
	std::unique_ptr<Model> m;
	std::error_code ec;
	std::filesystem::create_directories(o.out, ec);
	if (!tool.empty()) m = NewToolModel(tool, o.out / "tool");
	else if (!models.empty()) m = NewNcnnModel(FromFolder(models), no, why);
	if (!recorded.empty()) m = std::make_unique<NotCounted>(NewRecordedModel(recorded, std::move(m)));
	if (!m) { std::printf("no model: %s\n", why.empty() ? "--models, --tool or --recorded" : why.c_str()); return 2; }
	if (!plant.empty()) m = std::make_unique<Planted>(std::move(m), plant, plantAt);
	if (!o.dump.empty()) std::filesystem::create_directories(o.dump, ec);

	GameFiles g;
	std::filesystem::path data = argv[1];
	os::SetRoot("cd", data, true);
	if (!os::Exists("cd:\\PANDORA.EXE") && os::Exists("cd:\\DATA\\PANDORA.EXE")) data = os::Resolve("cd:\\DATA").path;
	os::ClearRoots();
	if (g.Init(RootConfig{o.out, data}) != GameFiles::Status::Ok) { std::printf("the disc cannot be read\n"); return 1; }
	if (look) {
		bool gui = true;
		MakeProgress p;
		const MakeEnd e = LookAt(g, o.out, gui, p, why);
		std::printf("looked: %s, %s, %d of %d there, %.1f %%\n", gui ? "interface" : "everything", e == MakeEnd::Done ? "done" : e == MakeEnd::Stopped ? "not done" : "failed", p.done, p.all, p.share * 100);
		return 0;
	}
	Maker k(g, *m, o);
	k.log = [](const std::string &s) { std::printf("  %s\n", s.c_str()); std::fflush(stdout); };
	const auto began = std::chrono::steady_clock::now();
	auto since = [](std::chrono::steady_clock::time_point t) { return std::chrono::duration<double>(std::chrono::steady_clock::now() - t).count(); };
	if (!k.Plan(why)) { std::printf("%s\n", why.c_str()); return 1; }
	std::printf("planned in %.2f s: %d of %d there, %.1f %%, %d damaged, %.0f MB needed, about %.0f s\n", since(began), k.Now().done, k.Now().all, k.Now().share * 100, k.Damaged(),
		(double)k.BytesNeeded() / 1048576, k.Now().left);
	{
		double slow, fast, rest;
		k.Sent(slow, fast, rest);
		std::printf("pixels: %.0f slow, %.0f fast, %.0f made\n", slow, fast, rest);
	}
	std::fflush(stdout);
	if (list) return 0;
	std::signal(SIGINT, OnSignal);
	std::signal(SIGTERM, OnSignal);
	std::chrono::steady_clock::time_point asked;
	std::atomic<bool> over{false};
	std::thread timer([&] {
		while (!over && !(stopAfter > 0 && since(began) >= stopAfter)) std::this_thread::sleep_for(std::chrono::milliseconds(5));
		asked = std::chrono::steady_clock::now();
		if (!over) g_stop.now = true;
	});
	g_look = std::chrono::steady_clock::now();
	g_stop.seen = Seen;
	int last = -1;
	double share = 0;
	bool back = false;
	const MakeEnd e = k.Run(g_stop, [&](const MakeProgress &p) {
		back = back || p.share < share || p.share > 1;
		share = p.share;
		if (p.done == last) return;
		last = p.done;
		std::printf("%5.1f %%  %d of %d  %-14s %.0f s, about %.0f s left\n", p.share * 100, p.done, p.all, p.name.c_str(), since(began), p.left);
		std::fflush(stdout);
	}, why);
	const double late = since(asked);
	const bool wasAsked = g_stop.now;
	over = true;
	timer.join();
	const char *const names[] = {"done", "stopped", "no room", "failed"};
	std::printf("%s after %.1f s%s%s\n", names[(int)e], since(began), why.empty() ? "" : ": ", why.c_str());
	if (e == MakeEnd::Stopped && wasAsked) std::printf("it stopped %.2f s after it was asked to\n", late);
	if (back) std::printf("ERROR: the percentage went backwards or over 100\n");
	std::printf("the longest time without a look at the stop: %.2f s\n", g_longest);
	std::printf("cores: %.2f s of the processor in %.2f s\n", CoreSeconds(), since(g_start));
	std::printf("model: %s\n", m->What().c_str());
	return e == MakeEnd::Done ? (back ? 1 : 0) : e == MakeEnd::Stopped ? 3 : e == MakeEnd::NoRoom ? 4 : 1;
}
