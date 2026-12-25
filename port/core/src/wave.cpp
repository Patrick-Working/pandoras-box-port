// wave.cpp -- SND1 (pb/wave.h, docs/PORT_SOUND.md)
#include "pb/wave.h"
#include "pb/os_files.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vorbis/vorbisfile.h>

namespace pb {
namespace audio {
namespace {

uint32_t U16(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8; }
uint32_t U32(const uint8_t *p) { return U16(p) | U16(p + 2) << 16; }

const int kStep[89] = {7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130,
	143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707,
	1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289,
	16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767};
const int kIndex[8] = {-1, -1, -1, -1, 2, 4, 6, 8};

struct Ima {
	int sample = 0, index = 0;
	int16_t Next(int code)
	{
		int step = kStep[index], d = step >> 3;
		if (code & 4) d += step;
		if (code & 2) d += step >> 1;
		if (code & 1) d += step >> 2;
		sample = std::clamp(code & 8 ? sample - d : sample + d, -32768, 32767);
		index = std::clamp(index + kIndex[code & 7], 0, 88);
		return (int16_t)sample;
	}
};

// blocks of `align` bytes: per channel a head (sample, index, 0), then groups of 4 bytes per channel, low nibble first
void DecodeIma(const uint8_t *p, size_t n, int ch, size_t align, std::vector<int16_t> &out)
{
	size_t head = (size_t)ch * 4;
	for (; n >= head; p += std::min(n, align), n -= std::min(n, align)) {
		size_t len = std::min(n, align);
		Ima s[2];
		for (int c = 0; c < ch; c++) {
			s[c].sample = (int16_t)U16(p + c * 4);
			s[c].index = std::min<int>(p[c * 4 + 2], 88);
			out.push_back((int16_t)s[c].sample);
		}
		for (size_t g = head; g + head <= len; g += head) {
			size_t at = out.size();
			out.resize(at + (size_t)ch * 8);
			for (int c = 0; c < ch; c++)
				for (int k = 0; k < 8; k++) {
					int b = p[g + (size_t)c * 4 + (size_t)k / 2];
					out[at + (size_t)(k * ch + c)] = s[c].Next(k & 1 ? b >> 4 : b & 15);
				}
		}
	}
}

// OGG1 (pb/wave_pack.h): a file the port has packed itself
struct Bytes { const uint8_t *p; size_t n, at; };
size_t OggRead(void *to, size_t size, size_t count, void *h)
{
	Bytes &b = *(Bytes *)h;
	const size_t k = size ? std::min(count, (b.n - b.at) / size) : 0;
	if (k) std::memcpy(to, b.p + b.at, k * size);
	b.at += k * size;
	return k;
}
int OggSeek(void *h, ogg_int64_t off, int from)
{
	Bytes &b = *(Bytes *)h;
	const int64_t to = off + (from == SEEK_SET ? 0 : from == SEEK_CUR ? (int64_t)b.at : (int64_t)b.n);
	if (to < 0 || to > (int64_t)b.n) return -1;
	b.at = (size_t)to;
	return 0;
}
long OggTell(void *h) { return (long)((Bytes *)h)->at; }

const char *DecodeOgg(const uint8_t *data, size_t size, Wave &out)
{
	Bytes b{data, size, 0};
	OggVorbis_File f;
	if (ov_open_callbacks(&b, &f, nullptr, 0, ov_callbacks{OggRead, OggSeek, nullptr, OggTell})) return "a damaged packed file";
	const vorbis_info *vi = ov_info(&f, -1);
	const int64_t total = ov_pcm_total(&f, -1);
	const char *bad = nullptr;
	if (!vi || ov_streams(&f) != 1 || vi->channels < 1 || vi->channels > 2 || vi->rate < 1000 || vi->rate > 192000 || total < 1 || total > 1 << 28) bad = "a damaged packed file";
	else {
		out.channels = vi->channels;
		out.rate = (int)vi->rate;
		const size_t ch = (size_t)out.channels;
		float **x;
		int part;
		for (long n; !bad && (n = ov_read_float(&f, &x, 4096, &part)) != 0;) {
			if (n < 0 || (int64_t)(out.pcm.size() / ch) + n > total) { bad = "a damaged packed file"; break; }   // (a hole: no sound of the disc has one)
			const size_t at = out.pcm.size();
			out.pcm.resize(at + (size_t)n * ch);
			for (size_t c = 0; c < ch; c++)
				for (size_t i = 0; i < (size_t)n; i++) out.pcm[at + i * ch + c] = (int16_t)std::clamp<long>(std::lrint(x[c][i] * 32768.f), -32768, 32767);
		}
		if (!bad && (int64_t)(out.pcm.size() / ch) != total) bad = "a damaged packed file";
	}
	ov_clear(&f);
	return bad;
}

} // namespace

bool DecodeWave(const uint8_t *data, size_t size, Wave &out, std::string *why)
{
	auto no = [&](const char *t) {
		if (why) *why = t;
		out = Wave();
		return false;
	};
	out = Wave();
	if (size >= 4 && !std::memcmp(data, "OggS", 4)) {
		if (const char *t = DecodeOgg(data, size, out)) return no(t);
		out.frames = (uint32_t)(out.pcm.size() / (size_t)out.channels);
		return true;
	}
	if (size < 12 || std::memcmp(data, "RIFF", 4) || std::memcmp(data + 8, "WAVE", 4)) return no("no RIFF WAVE file");
	const uint8_t *fmt = nullptr, *pcm = nullptr;
	size_t fmtLen = 0, pcmLen = 0;
	uint32_t fact = 0;
	bool hasFact = false;
	for (size_t p = 12; p + 8 <= size;) {
		size_t len = std::min<size_t>(U32(data + p + 4), size - p - 8);
		const uint8_t *body = data + p + 8;
		if (!std::memcmp(data + p, "fmt ", 4) && !fmt) { fmt = body; fmtLen = len; }
		else if (!std::memcmp(data + p, "data", 4) && !pcm) { pcm = body; pcmLen = len; }
		else if (!std::memcmp(data + p, "fact", 4) && len >= 4) { fact = U32(body); hasFact = true; }
		p += 8 + len + (len & 1);
	}
	if (!fmt || fmtLen < 16) return no("no fmt chunk");
	if (!pcm) return no("no data chunk");
	uint32_t tag = U16(fmt), ch = U16(fmt + 2), rate = U32(fmt + 4), align = U16(fmt + 12), bits = U16(fmt + 14);
	if (ch < 1 || ch > 2 || rate < 1000 || rate > 192000) return no("channels or rate out of range");
	out.channels = (int)ch;
	out.rate = (int)rate;
	if (tag == 1 && bits == 16 && align == ch * 2) {
		size_t n = pcmLen / align * ch;
		out.pcm.resize(n);
		for (size_t i = 0; i < n; i++) out.pcm[i] = (int16_t)U16(pcm + i * 2);
	} else if (tag == 1 && bits == 8 && align == ch) {
		out.pcm.resize(pcmLen / align * ch);
		for (size_t i = 0; i < out.pcm.size(); i++) out.pcm[i] = (int16_t)(((int)pcm[i] - 0x80) * 256);
	} else if (tag == 0x11 && bits == 4 && align > ch * 4) {
		DecodeIma(pcm, pcmLen, (int)ch, align, out.pcm);
		if (hasFact && fact < out.pcm.size() / ch) out.pcm.resize((size_t)fact * ch);
	} else {
		return no("format not known");
	}
	out.frames = (uint32_t)(out.pcm.size() / ch);
	if (!out.frames) return no("no samples");
	return true;
}

WavePtr LoadWave(const std::string &gamePath, std::string *why)
{
	std::vector<uint8_t> bytes;
	if (!os::ReadWhole(gamePath, bytes)) {
		if (why) *why = "not readable";
		return nullptr;
	}
	auto w = std::make_shared<Wave>();
	if (!DecodeWave(bytes.data(), bytes.size(), *w, why)) return nullptr;
	return w;
}

} // namespace audio
} // namespace pb
