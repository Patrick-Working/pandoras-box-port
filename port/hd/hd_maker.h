// hd_maker.h -- HDP1 (docs/PORT_HDPHONE.md): the work itself: which pictures are still to be made, in which order, how far it is, and the files.
// Every finished picture is a whole file at once (written under another name, then renamed): the program may be ended at any moment and goes on where it was.
#ifndef PB_HD_MAKER_H
#define PB_HD_MAKER_H
#include "hd_cost.h"
#include "hd_model.h"
#include "hd_shape.h"

#include <filesystem>
#include <string>

namespace pb {
namespace hd {

struct MakeOptions {
	std::filesystem::path out;                                   // the folder of the file "hdui" and the folder "hdpics"
	std::vector<int> first;                                      // the cities to begin with, 1..35
	bool gui = false;                                            // "Interface Only": Pictures::Gui, nothing else
	std::vector<std::string> only;                               // names of the list; empty: all
	std::filesystem::path dump;                                  // test: every picture as it goes into the JPEG (raw RGB, then the outline)
	uint64_t roomTest = 0;                                       // test: as if only so many bytes were free
};

struct MakeProgress {
	double share = 0;                                            // 0..1, by the measured cost of the pictures, never backwards
	double left = 0;                                             // seconds, at the speed measured here
	int done = 0, all = 0;                                       // pictures
	std::string name;                                            // what is being made
};

enum class MakeEnd { Done, Stopped, NoRoom, Failed };

class Maker {
public:
	Maker(GameFiles &g, Model &m, MakeOptions o);
	~Maker();
	// looks at the disc and at what is there already. False: WHY (the disc's archives cannot be read)
	bool Plan(std::string &why);
	MakeProgress Now() const { return m_now; }
	void Sent(double &slow, double &fast, double &rest) const;   // all pixels of the chosen part, done or not (hd_cost.h)
	uint64_t BytesNeeded() const;                                // about, for what is still missing
	int Damaged() const { return m_damaged; }                    // files that were there but not whole: made again
	MakeEnd Run(const Stop &stop, const std::function<void(const MakeProgress &)> &tell, std::string &why);

	using Log = std::function<void(const std::string &)>;
	Log log;

private:
	struct Task {
		int entry = 0;                                           // of Disc::All()
		int state[2] = {0, -1};                                  // the picture; the pressed one that is the same, moved
		std::string file[2];                                     // its name in the folder, or of the part of "hdui"
		double slow = 0, fast = 0, rest = 0, old = 0;            // pixels sent to the models; pixels made; old pixels
		bool done = false;
	};
	using Speed = Cost;                                          // seconds a pixel
	double Cost(const Task &t, const Speed &s) const { return t.slow * s.slow + t.fast * s.fast + t.rest * s.rest; }
	void One(Task &t, const Stop &stop);
	Rgb8 Large(bool slow, const Rgb8 &in, const Stop &stop);
	bool Save(const std::filesystem::path &p, const std::vector<uint8_t> &v);
	bool WholePic(const std::filesystem::path &p, const std::string &name) const;
	bool WholePart(const std::filesystem::path &p) const;
	bool Pack();
	void ReadSpeed();
	void SaveSpeed();
	void Count(const Task *t, double extra);

	GameFiles &m_g;
	Model &m_model;
	MakeOptions m_o;
	Disc m_disc;
	std::filesystem::path m_pics, m_parts, m_file;
	std::vector<Task> m_tasks;
	std::vector<std::string> m_order;                            // the parts of "hdui", in the list's order
	double m_stretch = kStretch;                                 // time in all by time worked: the rests of a warm phone, over the last ten minutes or so
	Speed m_fixed = kPhone, m_speed = kPhone;                                      // for the share; for the time
	bool m_known = false;
	MakeProgress m_now;
	std::function<void(const MakeProgress &)> m_tell;
	Task *m_at = nullptr;
	double m_took[2] = {0, 0}, m_sent[2] = {0, 0};               // of this picture: seconds and pixels of the fast and the slow model
	int m_damaged = 0;
	std::string m_outline;                                       // whose shape this is (Watch)
	Rgb8 m_outlinePic;
};

// a look only, nothing is made: which part stands how. The interface when it is not whole (GUI: true), else everything. Done or Stopped, or Failed with WHY
MakeEnd LookAt(GameFiles &g, const std::filesystem::path &out, bool &gui, MakeProgress &now, std::string &why);

} // namespace hd
} // namespace pb
#endif
