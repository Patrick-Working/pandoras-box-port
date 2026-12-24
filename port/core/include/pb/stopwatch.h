// pb/stopwatch.h -- the game's millisecond stopwatch and game clock (milestone M4, timing; PORT_REQUIREMENTS 2.7 and
// 6.1 "the stopwatch counts run time without pauses ... must count exactly as the original").
//
// Stopwatch = the class of src_tu/include/Stopwatch.h, members 0x514b00-0x514bf0 (src_tu/tu134_strcursor.cpp), 0x1c
// bytes. Instances in the game: g_005ba548 (puzzle time) and g_005ba590 (frame time, IdleTick 0x441910 ticks the
// puzzle when Elapsed() * 0.001 > 1 / 120 and then sets the base to timeGetTime()). Pause nests (depth +8).
// All arithmetic is 32-bit unsigned on timeGetTime() values, as in the original, so it wraps the same way.
// GameClock = 0x514c30: (timeGetTime() - origin) * 0.001 seconds, origin taken by the static initialiser 0x514c20;
// the freeze switch 0x5d43dc / value 0x5d43e0 has no writer in the matched sources (kept for completeness).
#ifndef PB_STOPWATCH_H
#define PB_STOPWATCH_H
#include <cstdint>

namespace pb {

struct Stopwatch {
	uint32_t f0 = 0;      // +0x00 start time
	int32_t f4 = 0;       // +0x04 base (Elapsed counts from here; IdleTick resets it)
	int32_t f8 = 0;       // +0x08 pause depth
	bool fc = false;      // +0x0c running
	int32_t f10 = 0;      // +0x10 paused total
	int32_t f14 = 0;      // +0x14 pause start
	int32_t f18 = 0;      // +0x18 stop time

	Stopwatch() = default;        // 0x514b00
	void Start();                 // 0x514b20 (note: the base f4 is NOT reset)
	void Stop();                  // 0x514b40
	void Pause(bool b);           // 0x514b60
	int32_t Elapsed() const;      // 0x514bc0 time since the base
	uint32_t Running() const;     // 0x514bf0 time since Start minus pauses
	void Rewind(double seconds) { f0 = (uint32_t)((double)f0 - seconds * 1000.0); }   // inline (TU 16 launcher)
	void SetBase(uint32_t now) { f4 = (int32_t)now; }                                // inline (TU 16, IdleTick)
};

// 0x514c30 (with its origin 0x514c20)
class GameClock {
public:
	void Init();                  // the static initialiser 0x514c20: origin = timeGetTime()
	double Seconds() const;       // 0x514c30
	bool frozen = false;          // 0x5d43dc
	uint32_t frozenAt = 0;        // 0x5d43e0
	uint32_t origin = 0;          // 0x5d43d8
};

} // namespace pb
#endif
