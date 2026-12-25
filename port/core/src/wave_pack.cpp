// wave_pack.cpp -- OGG1 (pb/wave_pack.h, docs/PORT_AUDIO_SPACE.md)
#include "pb/wave_pack.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <vorbis/vorbisenc.h>

namespace fs = std::filesystem;

namespace pb {
namespace audio {

bool EncodeOgg(const Wave &w, std::vector<uint8_t> &out, const std::atomic<bool> *stop)
{
	out.clear();
	if (!w.frames || w.channels < 1 || w.channels > 2 || w.pcm.size() != (size_t)w.frames * (size_t)w.channels) return false;
	vorbis_info vi;
	vorbis_info_init(&vi);
	if (vorbis_encode_init_vbr(&vi, w.channels, w.rate, kPackQuality)) {
		vorbis_info_clear(&vi);
		return false;
	}
	vorbis_comment vc;
	vorbis_dsp_state vd;
	vorbis_block vb;
	ogg_stream_state os;
	vorbis_comment_init(&vc);
	vorbis_analysis_init(&vd, &vi);
	vorbis_block_init(&vd, &vb);
	ogg_stream_init(&os, 1);
	auto add = [&](const ogg_page &g) {
		out.insert(out.end(), g.header, g.header + g.header_len);
		out.insert(out.end(), g.body, g.body + g.body_len);
	};
	ogg_page g;
	ogg_packet head[3];
	vorbis_analysis_headerout(&vd, &vc, &head[0], &head[1], &head[2]);
	for (ogg_packet &p : head) ogg_stream_packetin(&os, &p);
	while (ogg_stream_flush(&os, &g)) add(g);
	const uint32_t step = 4096;
	bool stopped = false;
	for (uint32_t at = 0;; at += step) {
		const uint32_t n = at < w.frames ? std::min(step, w.frames - at) : 0;
		if (stop && *stop) { stopped = true; break; }
		if (n) {
			float **b = vorbis_analysis_buffer(&vd, (int)n);
			for (int c = 0; c < w.channels; c++)
				for (uint32_t i = 0; i < n; i++) b[c][i] = (float)w.pcm[((size_t)at + i) * (size_t)w.channels + (size_t)c] / 32768.f;
		}
		vorbis_analysis_wrote(&vd, (int)n);
		while (vorbis_analysis_blockout(&vd, &vb) == 1) {
			vorbis_analysis(&vb, nullptr);
			vorbis_bitrate_addblock(&vb);
			ogg_packet p;
			while (vorbis_bitrate_flushpacket(&vd, &p)) {
				ogg_stream_packetin(&os, &p);
				while (ogg_stream_pageout(&os, &g)) add(g);
			}
		}
		if (!n) break;
	}
	while (ogg_stream_flush(&os, &g)) add(g);
	ogg_stream_clear(&os);
	vorbis_block_clear(&vb);
	vorbis_dsp_clear(&vd);
	vorbis_comment_clear(&vc);
	vorbis_info_clear(&vi);
	return !stopped;
}

bool SameSound(const Wave &a, const Wave &b)
{
	if (a.rate != b.rate || a.channels != b.channels || a.frames != b.frames || a.pcm.size() != b.pcm.size()) return false;
	double all = 0, off = 0;
	for (size_t i = 0; i < a.pcm.size(); i++) {
		const double x = a.pcm[i], d = x - b.pcm[i];
		all += x * x;
		off += d * d;
	}
	return off <= all * 0.1 + (double)a.pcm.size() * 100;   // (10 dB; a nearly silent file: 10 of 32768)
}

Pack PackWaveFile(const fs::path &file, const std::atomic<bool> *stop, const PackHooks *hooks)
{
	std::error_code ec;
	const uint64_t bytes = fs::file_size(file, ec);
	if (ec) return Pack::Failed;
	if (bytes < kPackLeast || bytes > (256u << 20)) return Pack::Kept;
	std::vector<uint8_t> old((size_t)bytes);
	{
		std::ifstream in(file, std::ios::binary);
		if (!in.read((char *)old.data(), 4)) return Pack::Failed;
		if (std::string(old.begin(), old.begin() + 4) != "RIFF") return Pack::Kept;
		if (!in.read((char *)old.data() + 4, (std::streamsize)bytes - 4)) return Pack::Failed;
	}
	Wave w, again;
	if (!DecodeWave(old.data(), old.size(), w)) return Pack::Kept;
	std::vector<uint8_t> packed;
	if (!EncodeOgg(w, packed, stop)) return stop && *stop ? Pack::Stopped : Pack::Kept;
	if (packed.size() > bytes / 10 * 7) return Pack::Kept;
	if (hooks && hooks->damage) hooks->damage(packed);
	fs::path as = file;
	as += ".new";
	auto no = [&] { fs::remove(as, ec); return Pack::Failed; };
	{
		std::ofstream out(as, std::ios::binary | std::ios::trunc);
		if (!out.write((const char *)packed.data(), (std::streamsize)packed.size()) || !out.flush()) { out.close(); return no(); }
	}
	std::vector<uint8_t> back;                          // what the drive kept, played once
	{
		std::ifstream in(as, std::ios::binary);
		back.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
	}
	if (!(hooks && hooks->blind) && (!DecodeWave(back.data(), back.size(), again) || !SameSound(w, again))) return no();
	fs::rename(as, file, ec);                           // (in one step: there is always a whole file of this name)
	if (ec) return no();
	return Pack::Done;
}

PackCount PackFolder(const fs::path &folder, const std::atomic<bool> &stop)
{
	PackCount c;
	std::error_code ec;
	std::vector<std::pair<uint64_t, fs::path>> all;
	for (fs::recursive_directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
		std::string e = it->path().extension().u8string();
		for (char &q : e) q = (char)(q >= 'A' && q <= 'Z' ? q + 32 : q);
		std::error_code e2;
		if (e == ".wav" && fs::is_regular_file(it->symlink_status(e2))) all.push_back({it->file_size(e2), it->path()});
	}
	std::sort(all.begin(), all.end(), [](const auto &a, const auto &b) { return a.first != b.first ? a.first > b.first : a.second < b.second; });
	for (const auto &f : all) {
		if (stop) break;
		const Pack p = PackWaveFile(f.second, &stop);
		if (p == Pack::Stopped) break;
		(p == Pack::Done ? c.done : p == Pack::Kept ? c.kept : c.failed)++;
		if (p == Pack::Done) {
			c.before += f.first;
			c.after += fs::file_size(f.second, ec);
		}
	}
	return c;
}

} // namespace audio
} // namespace pb
