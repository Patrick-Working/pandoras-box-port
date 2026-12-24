// avi.cpp -- VID1 (pb/avi.h, docs/PORT_VIDEO.md)
#include "pb/avi.h"

#include <algorithm>

namespace pb {
namespace {

constexpr uint32_t Cc(const char (&s)[5])
{
	return (uint32_t)(uint8_t)s[0] | (uint32_t)(uint8_t)s[1] << 8 | (uint32_t)(uint8_t)s[2] << 16 | (uint32_t)(uint8_t)s[3] << 24;
}

struct Chunk { uint32_t id; size_t at, size; bool whole; };   // `size` is what the file really holds of it

// the bytes [at, end) of one list, chunk after chunk
class Walk {
public:
	Walk(const std::vector<uint8_t> &b, size_t at, size_t end) : m_b(b), m_at(at), m_end(std::min(end, b.size())) {}
	bool Next(Chunk &c)
	{
		if (m_at > m_end || m_end - m_at < 8) return false;
		c.id = U32(m_at);
		size_t want = U32(m_at + 4);
		c.at = m_at + 8;
		c.size = std::min(want, m_end - c.at);
		c.whole = c.size == want;
		m_at = c.at + c.size + (c.size & 1);
		return true;
	}
	uint32_t U32(size_t p) const { return (uint32_t)m_b[p] | (uint32_t)m_b[p + 1] << 8 | (uint32_t)m_b[p + 2] << 16 | (uint32_t)m_b[p + 3] << 24; }
	uint32_t U16(size_t p) const { return (uint32_t)m_b[p] | (uint32_t)m_b[p + 1] << 8; }
private:
	const std::vector<uint8_t> &m_b;
	size_t m_at, m_end;
};

struct Pcm { uint32_t channels = 0, rate = 0, bits = 0; };

int StreamOf(uint32_t id)   // "01wb": the stream's number, or -1
{
	int a = (int)(id & 255) - '0', b = (int)(id >> 8 & 255) - '0';
	return a < 0 || a > 9 || b < 0 || b > 9 ? -1 : a * 10 + b;
}

} // namespace

bool ParseAvi(std::vector<uint8_t> bytes, AviFile &out, std::string *why)
{
	auto no = [&](const char *t) {
		if (why) *why = t;
		return false;
	};
	out = AviFile();
	out.bytes = std::move(bytes);
	const std::vector<uint8_t> &b = out.bytes;
	if (b.size() > 0x7fffffff) return no("too large");
	Walk file(b, 0, b.size());
	Chunk riff, c;
	if (!file.Next(riff) || riff.id != Cc("RIFF") || riff.size < 4 || file.U32(riff.at) != Cc("AVI ")) return no("not an AVI file");

	int video = -1, sound = -1, streams = 0;
	Pcm pcm;
	std::vector<uint8_t> samples;
	bool movi = false;
	Walk top(b, riff.at + 4, riff.at + riff.size);
	while (top.Next(c)) {
		if (c.id != Cc("LIST") || c.size < 4) continue;
		uint32_t list = file.U32(c.at);
		if (list == Cc("hdrl")) {
			Walk hdrl(b, c.at + 4, c.at + c.size);
			for (Chunk s; hdrl.Next(s);) {
				if (s.id != Cc("LIST") || s.size < 4 || file.U32(s.at) != Cc("strl")) continue;
				int number = streams++;
				size_t strh = 0, strf = 0, strfSize = 0;
				Walk strl(b, s.at + 4, s.at + s.size);
				for (Chunk h; strl.Next(h);) {
					if (h.id == Cc("strh") && h.size >= 48) strh = h.at;
					if (h.id == Cc("strf")) { strf = h.at; strfSize = h.size; }
				}
				if (!strh || !strf) continue;
				if (file.U32(strh) == Cc("vids") && video < 0 && strfSize >= 40) {
					video = number;
					out.width = (int)file.U32(strf + 4);
					out.height = (int)file.U32(strf + 8);
					out.fourcc = file.U32(strf + 16);
					out.scale = file.U32(strh + 20);
					out.rate = file.U32(strh + 24);
				}
				if (file.U32(strh) == Cc("auds") && sound < 0 && strfSize >= 16) {
					uint32_t tag = file.U16(strf), ch = file.U16(strf + 2), rate = file.U32(strf + 4), align = file.U16(strf + 12), bits = file.U16(strf + 14);
					if (tag == 1 && (ch == 1 || ch == 2) && (bits == 8 || bits == 16) && align == ch * bits / 8 && rate >= 1000 && rate <= 192000) {
						sound = number;
						pcm.channels = ch;
						pcm.rate = rate;
						pcm.bits = bits;
					}
				}
			}
		} else if (list == Cc("movi") && !movi) {
			movi = true;
			auto take = [&](const Chunk &k) {
				int n = StreamOf(k.id);
				uint32_t kind = k.id >> 16;
				if (n < 0) return;
				if (n == video && (kind == ('d' | 'c' << 8) || kind == ('d' | 'b' << 8))) {
					if (k.whole) out.frames.push_back({(uint32_t)k.at, (uint32_t)k.size});   // (a frame that is cut off is not shown)
				} else if (n == sound && kind == ('w' | 'b' << 8)) {
					samples.insert(samples.end(), b.begin() + (ptrdiff_t)k.at, b.begin() + (ptrdiff_t)(k.at + k.size));
				}
			};
			Walk data(b, c.at + 4, c.at + c.size);
			for (Chunk k; data.Next(k);) {
				if (k.id == Cc("LIST") && k.size >= 4 && file.U32(k.at) == Cc("rec ")) {
					Walk rec(b, k.at + 4, k.at + k.size);
					for (Chunk r; rec.Next(r);) take(r);
				} else {
					take(k);
				}
			}
		}
	}
	if (video < 0) return no("no picture stream");
	if (out.width < 1 || out.width > 4096 || out.height < 1 || out.height > 4096) return no("size out of range");
	if (!out.scale || !out.rate || (uint64_t)out.rate > (uint64_t)out.scale * 240 || (uint64_t)out.scale > (uint64_t)out.rate * 10) return no("pictures per second out of range");
	if (out.frames.empty()) return no("no pictures");
	if (sound >= 0 && !samples.empty()) {
		auto w = std::make_shared<audio::Wave>();
		w->channels = (int)pcm.channels;
		w->rate = (int)pcm.rate;
		size_t width = pcm.bits / 8, n = samples.size() / (width * pcm.channels) * pcm.channels;
		w->pcm.resize(n);
		for (size_t i = 0; i < n; i++)
			w->pcm[i] = width == 2 ? (int16_t)(uint16_t)(samples[i * 2] | samples[i * 2 + 1] << 8) : (int16_t)(((int)samples[i] - 0x80) * 256);
		w->frames = (uint32_t)(n / pcm.channels);
		if (w->frames) out.sound = std::move(w);
	}
	return true;
}

} // namespace pb
