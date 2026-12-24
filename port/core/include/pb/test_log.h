// pb/test_log.h -- APP1 (docs/REVIEW_2026-12-23.md finding 2.3): the logs the test programs read (SoundLog, FW().log, PG().log, the
// city, video and menu logs, the screens' `requests`, the Slices board's log). They grow with every step, so the program a person
// plays switches them off (port/app: SetTestLogs(false)); every test program keeps them (the default). No game code reads them back.
#ifndef PB_TEST_LOG_H
#define PB_TEST_LOG_H
#include <utility>
#include <vector>

namespace pb {

inline bool &TestLogsFlag()
{
	static bool on = true;
	return on;
}
inline bool TestLogsOn() { return TestLogsFlag(); }
inline void SetTestLogs(bool on) { TestLogsFlag() = on; }

template <class T>
class TestLog : public std::vector<T> {
public:
	void push_back(T v)
	{
		if (TestLogsOn()) std::vector<T>::push_back(std::move(v));
	}
};

} // namespace pb
#endif
