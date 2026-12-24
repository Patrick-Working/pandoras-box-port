// stopwatch.cpp -- Stopwatch 0x514b00-0x514bf0 and GameClock 0x514c30 (pb/stopwatch.h; src_tu/tu134_strcursor.cpp).
// The clock is pbwin::timeGetTime (the original's WINMM timeGetTime).
#include "pb/stopwatch.h"

#include "pb/win.h"

namespace pb {

void Stopwatch::Start()   // 0x514b20
{
	fc = true;
	f8 = 0;
	f18 = 0;
	f10 = 0;
	f14 = 0;
	f0 = pbwin::timeGetTime();
}

void Stopwatch::Stop()   // 0x514b40
{
	if (fc) {
		f18 = (int32_t)pbwin::timeGetTime();
		fc = false;
	}
}

void Stopwatch::Pause(bool b)   // 0x514b60
{
	if (!fc) return;
	if (b) {
		if (f8 == 0) f14 = (int32_t)pbwin::timeGetTime();
		f8++;
	} else {
		// ORIGINAL BEHAVIOUR kept: an unpaired resume drives the depth negative; the time is only added when the
		// depth returns to exactly 0
		f8--;
		if (f8 == 0) {
			int32_t d = (int32_t)(pbwin::timeGetTime() - (uint32_t)f14);
			f10 = (int32_t)((uint32_t)f10 + (uint32_t)d);
			f4 = (int32_t)((uint32_t)f4 + (uint32_t)d);
		}
	}
}

int32_t Stopwatch::Elapsed() const   // 0x514bc0
{
	if (fc) return (int32_t)(pbwin::timeGetTime() - (uint32_t)f4);
	return (int32_t)((uint32_t)f18 - (uint32_t)f4);
}

uint32_t Stopwatch::Running() const   // 0x514bf0
{
	if (fc) return pbwin::timeGetTime() - (uint32_t)f10 - f0;
	return (uint32_t)f18 - (uint32_t)f10 - f0;
}

void GameClock::Init() { origin = pbwin::timeGetTime(); }   // 0x514c20

double GameClock::Seconds() const   // 0x514c30: (t - origin) * 0.001 (the double at 0x5860e8 is 0.001)
{
	uint32_t t = frozen ? frozenAt : pbwin::timeGetTime();
	return (double)(uint32_t)(t - origin) * 0.001;
}

} // namespace pb
