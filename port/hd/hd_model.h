// hd_model.h -- HDP1 (docs/PORT_HDPHONE.md): the two models that make a picture four times larger, behind one door
#ifndef PB_HD_MODEL_H
#define PB_HD_MODEL_H
#include "hd_image.h"

#include <functional>
#include <memory>
#include <string>

namespace pb {
namespace hd {

class Model {
public:
	virtual ~Model() = default;
	virtual std::string What() const = 0;                        // for the log
	// IN four times larger. STEP: called with the share done of this picture (0..1). Throws Stopped. False: WHY
	virtual bool Run(bool slow, const Rgb8 &in, Rgb8 &out, const Stop &stop, const std::function<void(double)> &step, std::string &why) = 0;
	// after a false or a picture that cannot be right: the next, more careful way. False: there is none
	virtual bool Careful() { return false; }
};

struct NcnnOptions {
	int tileSlow = 256, tileFast = 256;                          // old pixels; one tile is the longest step that cannot be stopped
	int threads = 4;                                             // on the processor
	bool gpu = true;
};
// LOAD gives a file by its name: realesrgan-x4plus and realesr-animevideov3-x4, each .param and .bin. Null when the program is built without ncnn
using Loader = std::function<bool(const std::string &name, std::vector<uint8_t> &out)>;
Loader FromFolder(const std::string &folder);
std::unique_ptr<Model> NewNcnnModel(Loader load, const NcnnOptions &o, std::string &why);

} // namespace hd
} // namespace pb
#endif
