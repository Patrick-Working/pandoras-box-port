// hd_tool.cpp -- HDP1 (hd_tool.h)
#include "hd_tool.h"
#include "pb/image_codecs.h"

#include <zlib.h>

#include <cstdlib>
#include <fstream>
#include <map>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace pb {
namespace hd {
namespace fs = std::filesystem;

bool ReadPng(const fs::path &p, Rgb8 &out)
{
	std::ifstream f(p, std::ios::binary);
	const std::vector<uint8_t> b((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
	std::vector<uint8_t> none;
	DibImage d;
	PngInfo info;
	if (b.empty() || !PngLoad(b.data(), b.size(), true, d, none, info) || (d.bpp != 24 && d.bpp != 32)) return false;
	const int n = d.bpp / 8, h = std::abs(d.height);
	const size_t row = ((size_t)d.width * (size_t)n + 3) & ~(size_t)3;
	if (d.bits.size() < row * (size_t)h) return false;
	out.Create(d.width, h);
	for (int y = 0; y < h; y++)
		for (int x = 0; x < d.width; x++) {
			const uint8_t *s = d.bits.data() + row * (size_t)(d.height > 0 ? h - 1 - y : y) + (size_t)(x * n);
			uint8_t *q = out.At(x, y);
			q[0] = s[2]; q[1] = s[1]; q[2] = s[0];
		}
	return true;
}

namespace {
bool WritePng(const fs::path &p, const Rgb8 &a)
{
	std::vector<uint8_t> raw, o = {0x89, 'P', 'N', 'G', 13, 10, 26, 10};
	for (int y = 0; y < a.h; y++) { raw.push_back(0); raw.insert(raw.end(), a.At(0, y), a.At(0, y) + (size_t)a.w * 3); }
	uLongf n = compressBound((uLong)raw.size());
	std::vector<uint8_t> z(n);
	compress2(z.data(), &n, raw.data(), (uLong)raw.size(), 1);
	z.resize(n);
	auto num = [](std::vector<uint8_t> &v, uint32_t q) { for (int i = 24; i >= 0; i -= 8) v.push_back((uint8_t)(q >> i)); };
	auto chunk = [&](const char *t, const std::vector<uint8_t> &d) {
		num(o, (uint32_t)d.size());
		const size_t at = o.size();
		o.insert(o.end(), t, t + 4);
		o.insert(o.end(), d.begin(), d.end());
		num(o, (uint32_t)crc32(crc32(0, nullptr, 0), o.data() + at, (uInt)(o.size() - at)));
	};
	std::vector<uint8_t> head;
	num(head, (uint32_t)a.w);
	num(head, (uint32_t)a.h);
	for (int q : {8, 2, 0, 0, 0}) head.push_back((uint8_t)q);
	chunk("IHDR", head);
	chunk("IDAT", z);
	chunk("IEND", {});
	std::ofstream f(p, std::ios::binary);
	f.write((const char *)o.data(), (std::streamsize)o.size());
	return (bool)f;
}

class ToolModel : public Model {
public:
	ToolModel(fs::path exe, fs::path work) : m_exe(std::move(exe)), m_work(std::move(work)) { std::error_code ec; fs::create_directories(m_work, ec); }
	std::string What() const override { return "realesrgan-ncnn-vulkan (a program of its own)"; }
	bool Run([[maybe_unused]] bool slow, const Rgb8 &in, Rgb8 &out, const Stop &stop, const std::function<void(double)> &step, std::string &why) override
	{
		const fs::path a = m_work / "in.png", b = m_work / "out.png";
		std::error_code ec;
		fs::remove(b, ec);
		if (!WritePng(a, in)) { why = "cannot write " + a.string(); return false; }
#ifdef _WIN32
		std::wstring cmd = L"\"" + m_exe.wstring() + L"\" -i \"" + a.wstring() + L"\" -o \"" + b.wstring() + L"\" -m \"" + (m_exe.parent_path() / "models").wstring() + L"\" -s 4 -t 256 -f png -n "
			+ (slow ? L"realesrgan-x4plus" : L"realesr-animevideov3");
		STARTUPINFOW si{};
		si.cb = sizeof si;
		PROCESS_INFORMATION pi{};
		if (!CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) { why = "the program cannot be started"; return false; }
		bool ended = false;
		while (!(ended = WaitForSingleObject(pi.hProcess, 50) == WAIT_OBJECT_0) && !stop.now) {}
		if (!ended) { TerminateProcess(pi.hProcess, 1); WaitForSingleObject(pi.hProcess, 5000); }
		CloseHandle(pi.hThread);
		CloseHandle(pi.hProcess);
#endif
		Check(stop);
		if (!ReadPng(b, out)) { why = "the program gave no picture"; return false; }
		if (step) step(1);
		return true;
	}
private:
	fs::path m_exe, m_work;
};

class RecordedModel : public Model {
public:
	RecordedModel(const std::vector<fs::path> &folders, std::unique_ptr<Model> other) : m_other(std::move(other))
	{
		std::error_code ec;
		for (const fs::path &f : folders)
			for (const char *n : {"1", "2", "1f", "2f"})
				for (const auto &e : fs::directory_iterator(f / (std::string("in") + n), ec)) {
					Rgb8 a;
					if (ReadPng(e.path(), a)) m_all[Key(std::string(n).size() == 1, a)] = f / (std::string("out") + n) / e.path().filename();
					if (n[0] == '2') m_second.push_back({f / (std::string("out") + n) / e.path().filename(), std::move(a)});
				}
	}
	std::string What() const override { return std::to_string(m_all.size()) + " recorded pictures, " + std::to_string(m_used) + " used, " + std::to_string(m_not) + " not among them"; }
	bool Run(bool slow, const Rgb8 &in, Rgb8 &out, const Stop &stop, const std::function<void(double)> &step, std::string &why) override
	{
		Check(stop);
		auto i = m_all.find(Key(slow, in));
		if (i == m_all.end())                                    // (a second pass: Pillow rounds a few numbers in a thousand the other way when it halves)
			for (const auto &q : m_second) {
				if (q.second.v.size() != in.v.size() || q.second.w != in.w) continue;
				size_t off = 0;
				for (size_t k = 0; k < in.v.size(); k++) off += (size_t)std::abs(in.v[k] - q.second.v[k]);
				if (off * 100 < in.v.size()) i = m_all.find(Key(slow, q.second));
			}
		if (i == m_all.end()) {
			m_not++;
			if (m_other) return m_other->Run(slow, in, out, stop, step, why);
			why = "not recorded: " + std::to_string(in.w) + " x " + std::to_string(in.h) + (slow ? ", slow" : ", fast");
			return false;
		}
		m_used++;
		if (step) step(1);
		return ReadPng(i->second, out);
	}
private:
	static std::string Key(bool slow, const Rgb8 &a)
	{
		return std::to_string(slow) + "_" + std::to_string(a.w) + "_" + std::to_string(crc32(crc32(0, nullptr, 0), a.v.data(), (uInt)a.v.size())) + "_" + std::to_string(adler32(1, a.v.data(), (uInt)a.v.size()));
	}
	std::map<std::string, fs::path> m_all;
	std::vector<std::pair<fs::path, Rgb8>> m_second;
	std::unique_ptr<Model> m_other;
	int m_used = 0, m_not = 0;
};
} // namespace

std::unique_ptr<Model> NewToolModel(const fs::path &exe, const fs::path &work) { return std::make_unique<ToolModel>(exe, work); }
std::unique_ptr<Model> NewRecordedModel(const std::vector<fs::path> &folders, std::unique_ptr<Model> other) { return std::make_unique<RecordedModel>(folders, std::move(other)); }

} // namespace hd
} // namespace pb
