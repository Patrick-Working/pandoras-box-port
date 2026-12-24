// pb/le.h -- explicit little-endian field readers.
// The original code copies file structures straight into memory (it ran on 32-bit x86 only). The port never does
// that: every on-disk field is read through these helpers, so the same code is correct on any target, with any
// alignment and any pointer size.
#ifndef PB_LE_H
#define PB_LE_H
#include <cstddef>
#include <cstdint>

namespace pb {

inline uint16_t LeU16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }
inline uint32_t LeU32(const uint8_t *p)
{
	return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
inline int32_t LeI32(const uint8_t *p) { return (int32_t)LeU32(p); }

inline void PutLeU16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
inline void PutLeU32(uint8_t *p, uint32_t v)
{
	p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
}

// Bounds-checked reader over a byte range (used for PE resources and archive headers).
class ByteReader {
public:
	ByteReader(const uint8_t *data, size_t size) : m_data(data), m_size(size) {}
	bool Has(size_t off, size_t n) const { return off <= m_size && n <= m_size - off; }
	bool U16(size_t off, uint16_t &out) const { if (!Has(off, 2)) return false; out = LeU16(m_data + off); return true; }
	bool U32(size_t off, uint32_t &out) const { if (!Has(off, 4)) return false; out = LeU32(m_data + off); return true; }
	const uint8_t *Ptr(size_t off) const { return m_data + off; }
	size_t Size() const { return m_size; }
private:
	const uint8_t *m_data;
	size_t m_size;
};

} // namespace pb
#endif
