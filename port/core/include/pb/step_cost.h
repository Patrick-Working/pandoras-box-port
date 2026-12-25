// pb/step_cost.h -- LST2 (docs/PORT_TEXT.md, "Cost"): what one picture of the WIDE view costs, part by part: for the tests (part swipecost) and for whoever
// looks for what makes a picture slow. Nothing is decided by it.
#ifndef PB_STEP_COST_H
#define PB_STEP_COST_H
#include <chrono>
#include <cstdint>

namespace pb {
namespace cost {

struct Parts {
	double read = 0, letters = 0, sharp = 0, strip = 0, window = 0;   // ms: looking for the texts; painting letters; the HD layer; a scrolled text's strip; the renderer
	uint64_t bytes = 0;                                       // sent to textures
	int puts = 0, made = 0;                                   // in so many pieces; textures made anew
	int pictures = 0;
};
extern Parts now;

class Span {
public:
	explicit Span(double &to) : m_to(to), m_from(std::chrono::steady_clock::now()) {}
	~Span() { m_to += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - m_from).count(); }
	Span(const Span &) = delete;
	Span &operator=(const Span &) = delete;
private:
	double &m_to;
	std::chrono::steady_clock::time_point m_from;
};

} // namespace cost
} // namespace pb
#endif
