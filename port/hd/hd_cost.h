// hd_cost.h -- HDP1 (docs/PORT_HDPHONE.md): how much work there is, for a time before anything was made. The game's process does not have the engine, so the
// sums stand here as numbers; hd_suite.py compares them with what the engine counts (Maker::Sent).
#ifndef PB_HD_COST_H
#define PB_HD_COST_H
namespace pb {
namespace hd {
struct Cost { double slow, fast, rest; };                       // pixels for the slow and the fast model, pixels made
constexpr Cost kInterface{3378558, 8374992, 120563296}, kEverything{16247893, 21244327, 307784144};
constexpr Cost kPhone{1 / 4000., 1 / 72600., 1 / 1890000.};     // seconds a pixel, measured on a OnePlus 6T
constexpr double kStretch = 1.4;                                 // the same with the rests for a warm battery, until this device has measured its own (guessed)
inline double Seconds(const Cost &work, const Cost &speed) { return work.slow * speed.slow + work.fast * speed.fast + work.rest * speed.rest; }
} // namespace hd
} // namespace pb
#endif
