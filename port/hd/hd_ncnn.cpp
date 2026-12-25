// hd_ncnn.cpp -- HDP1 (hd_model.h): the models run by ncnn, on the graphics processor (Vulkan) or, slowly, on the processor. Only ncnn's C interface is
// used: it is the same for every compiler. The tiles are cut as realesrgan-ncnn-vulkan cuts them: ten pixels more on every side, the picture's edge repeated.
#include "hd_model.h"

#ifdef PB_HD_NCNN
#include "ncnn/c_api.h"
#endif

#include <algorithm>
#include <chrono>
#include <cmath>
#include <fstream>
#include <iterator>

namespace pb {
namespace hd {

#ifdef PB_HD_NCNN
namespace {
class NcnnModel : public Model {
public:
	NcnnModel(Loader load, const NcnnOptions &o) : m_load(std::move(load)), m_o(o), m_way(o.gpu ? 0 : 2) {}
	~NcnnModel() override { Drop(); }
	std::string What() const override
	{
		static const char *const way[] = {"graphics processor", "graphics processor, 32 bit", "processor"};
		return std::string("ncnn ") + ncnn_version() + ", " + (m_way < 2 && m_seen && !m_gpu ? "processor (no Vulkan here)" : way[m_way]);
	}
	bool Careful() override
	{
		Drop();
		if (m_way >= 2 || (m_seen && !m_gpu)) return false;
		m_way++;
		return true;
	}
	bool Run(bool slow, const Rgb8 &in, Rgb8 &out, const Stop &stop, const std::function<void(double)> &step, std::string &why) override
	{
		ncnn_net_t net = Net(slow, why);
		if (!net) return false;
		constexpr int B = 10, z = 4;
		const int T = std::max(32, slow ? m_o.tileSlow : m_o.tileFast);
		out.Create(in.w * z, in.h * z);
		std::vector<float> px;
		double all = 0, done = 0;
		for (int y = 0; y < in.h; y += T) for (int x = 0; x < in.w; x += T) all += (std::min(T, in.w - x) + 2. * B) * (std::min(T, in.h - y) + 2. * B);
		for (int y = 0; y < in.h; y += T)
			for (int x = 0; x < in.w; x += T) {
				Check(stop);
				const auto began = std::chrono::steady_clock::now();
				const int w = std::min(T, in.w - x), h = std::min(T, in.h - y), W = w + 2 * B, H = h + 2 * B;
				ncnn_mat_t m = ncnn_mat_create_3d(W, H, 3, nullptr);
				for (int c = 0; c < 3; c++) {
					float *d = (float *)ncnn_mat_get_channel_data(m, c);
					for (int j = 0; j < H; j++)
						for (int i = 0; i < W; i++) *d++ = in.At(std::clamp(x + i - B, 0, in.w - 1), std::clamp(y + j - B, 0, in.h - 1))[c] / 255.f;
				}
				ncnn_extractor_t e = ncnn_extractor_create(net);
				ncnn_mat_t o = nullptr;
				int rc = ncnn_extractor_input(e, "data", m);
				if (!rc) rc = ncnn_extractor_extract(e, "output", &o);
				bool ok = !rc && o && ncnn_mat_get_w(o) == W * z && ncnn_mat_get_h(o) == H * z && ncnn_mat_get_c(o) == 3 && ncnn_mat_get_elemsize(o) == 4;
				for (int c = 0; c < 3 && ok; c++) {
					const float *s = (const float *)ncnn_mat_get_channel_data(o, c);
					for (int j = 0; j < h * z; j++) {
						const float *r = s + (size_t)(j + B * z) * (size_t)(W * z) + B * z;
						uint8_t *d = out.At(x * z, y * z + j) + c;
						for (int i = 0; i < w * z; i++, d += 3) {
							const float q = r[i] * 255.f + .5f;
							if (!(q > -1e6f && q < 1e6f)) { ok = false; break; }   // (not a number)
							*d = (uint8_t)std::clamp(q, 0.f, 255.f);
						}
					}
				}
				if (o) ncnn_mat_destroy(o);
				ncnn_extractor_destroy(e);
				ncnn_mat_destroy(m);
				if (!ok) { why = "the model gave no picture (" + std::to_string(rc) + ", " + What() + ")"; return false; }
				done += (double)W * H;
				if (step) step(done / all);
				Ease(stop, std::chrono::duration<double>(std::chrono::steady_clock::now() - began).count());
			}
		return true;
	}

private:
	void Drop()
	{
		for (ncnn_net_t &n : m_net) { if (n) ncnn_net_destroy(n); n = nullptr; }
	}
	ncnn_net_t Net(bool slow, std::string &why)
	{
		ncnn_net_t &n = m_net[slow];
		if (n) return n;
		n = ncnn_net_create();
		ncnn_option_t o = ncnn_option_create();
		ncnn_option_set_num_threads(o, m_o.threads);
		ncnn_option_set_use_vulkan_compute(o, m_way < 2);
		ncnn_option_set_use_fp16_packed(o, m_way == 0);
		ncnn_option_set_use_fp16_storage(o, m_way == 0);
		ncnn_option_set_use_fp16_arithmetic(o, m_way == 0);
		ncnn_net_set_option(n, o);
		ncnn_option_destroy(o);
		const std::string f = slow ? "realesrgan-x4plus" : "realesr-animevideov3-x4";
		std::vector<uint8_t> text;
		bool ok = m_load(f + ".param", text) && m_load(f + ".bin", m_weights[slow]);   // (ncnn may go on using the weights where they lie)
		text.push_back(0);
		ok = ok && !ncnn_net_load_param_memory(n, (const char *)text.data()) && ncnn_net_load_model_memory(n, m_weights[slow].data()) == m_weights[slow].size();
		if (!ok) {
			why = "the model cannot be read: " + f;
			ncnn_net_destroy(n);
			n = nullptr;
			return nullptr;
		}
		m_seen = true;
		m_gpu = ncnn_option_get_use_vulkan_compute(ncnn_net_get_option(n)) != 0;   // (ncnn takes the wish back when there is no Vulkan)
		return n;
	}
	Loader m_load;
	std::vector<uint8_t> m_weights[2];
	NcnnOptions m_o;
	int m_way;                                                   // 0 graphics, 1 graphics with whole numbers, 2 the processor
	bool m_seen = false, m_gpu = false;
	ncnn_net_t m_net[2] = {nullptr, nullptr};
};
} // namespace

std::unique_ptr<Model> NewNcnnModel(Loader load, const NcnnOptions &o, std::string &) { return std::make_unique<NcnnModel>(std::move(load), o); }
#else
std::unique_ptr<Model> NewNcnnModel(Loader, const NcnnOptions &, std::string &why) { why = "this program was built without ncnn"; return nullptr; }
#endif

Loader FromFolder(const std::string &folder)
{
	return [folder](const std::string &name, std::vector<uint8_t> &out) {
		std::ifstream f(folder + "/" + name, std::ios::binary);
		out.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
		return !out.empty();
	};
}

} // namespace hd
} // namespace pb
