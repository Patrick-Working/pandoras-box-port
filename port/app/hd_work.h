// hd_work.h -- HDP1 (docs/PORT_HDPHONE.md): the game's side of "Process HD Textures Now": starts and stops the work, which runs in a process of its own
// (Android: HdService.java), and reads how it stands from the file "hdwork" beside the file "hdui". Null where this device cannot make the pictures.
#ifndef PB_HD_WORK_H
#define PB_HD_WORK_H
#include "pb/housing.h"

#include <chrono>
#include <filesystem>
#include <functional>
#include <vector>

namespace pbapp {

struct HdCalls {
	std::function<bool(const std::vector<int> &first, bool gui, bool again)> start;   // FIRST: the cities to begin with, 1..35; GUI: the interface only;
	                                                             // AGAIN: not the player began it, but the game, because the phone had ended it
	std::function<void()> stop, look;
	std::function<void()> changed;                               // the file "hdui" is another one, or the first picture of the folder is there
	std::function<std::vector<int>()> cities;
};

class HdFileWork : public pb::housing::HdWork {
public:
	HdFileWork(std::filesystem::path folder, HdCalls calls);
	State Now() override;
	void Start(bool gui) override;
	void Look() override;
	void Stop() override;
	void Tick() override;
	static std::string TimeText(double seconds);                 // "about 50 minutes"
	static constexpr int kSilent = 20;                           // seconds without a word: that process is gone
	static constexpr int kGone = 90;                             // and nobody begins it again
	static bool AnyPicture(const std::filesystem::path &folder);

private:
	using Clock = std::chrono::steady_clock;
	void Read();
	void Begin(bool gui, bool again);
	std::filesystem::path m_folder;
	HdCalls m_calls;
	State m_state;
	Clock::time_point m_read{}, m_asked{};
	bool m_gui = false;                                          // of the start that was asked for
	int m_wanted = 0;                                            // 1 a start, 2 a stop was asked for and is not in the file yet
	long long m_stamp = 0, m_before = 0;
	std::string m_look;
	bool m_any = false;
	long long m_ended = 0;                                       // the last word of a work that was ended from outside, 0: none; and of the one begun again
	long long m_again = 0;
};

std::shared_ptr<pb::housing::HdWork> MakeHdWork(const std::filesystem::path &user, const std::filesystem::path &data, std::function<void()> changed);

} // namespace pbapp
#endif
