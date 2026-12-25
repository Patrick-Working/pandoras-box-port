// hd_tool.h -- HDP1, for tests on a PC only: other ways to come to the models' pictures than ncnn inside the program
#ifndef PB_HD_TOOL_H
#define PB_HD_TOOL_H
#include "hd_model.h"

#include <filesystem>

namespace pb {
namespace hd {

// the program realesrgan-ncnn-vulkan, started once for each picture (Windows). WORK: a folder for its files
std::unique_ptr<Model> NewToolModel(const std::filesystem::path &exe, const std::filesystem::path &work);
// what make_hdui.py --keep has left (in1, out1, in2, out2 of the slow model, in1f ... of the fast one): found by the picture given; one that is not
// there goes to OTHER, if there is one
std::unique_ptr<Model> NewRecordedModel(const std::vector<std::filesystem::path> &folders, std::unique_ptr<Model> other);
bool ReadPng(const std::filesystem::path &p, Rgb8 &out);

} // namespace hd
} // namespace pb
#endif
