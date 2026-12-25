// android_calls.h -- ISO2 (docs/PORT_ISO.md): what only Android's Java side can do for the first start (Disc.java). Nothing elsewhere.
#ifndef PB_ANDROID_CALLS_H
#define PB_ANDROID_CALLS_H
#ifdef __ANDROID__
#include <string>
#include <vector>

namespace pbapp {
namespace android {
// a document of the file picker (content://...): its name, whether its provider lets this app delete it, and deleting it
std::string Name(const std::string &uri);
bool CanDelete(const std::string &uri);
bool Delete(const std::string &uri);
// HDP1: HdService.java, in its own process
bool HdStart(const std::string &data, const std::string &out, const std::vector<int> &first, bool gui, bool again);
void HdLook(const std::string &data, const std::string &out);   // pictures came from a pack: counts anew what is there
void HdStop();
} // namespace android
} // namespace pbapp
#endif
#endif
