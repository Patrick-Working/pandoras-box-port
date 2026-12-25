// hd_ncnn_hash.cpp -- HDP1: ncnn's prebuilt static library for Android was compiled with a newer NDK than ours (27.2). Its C++ library keeps the hash of
// std::string in the library itself, ours in the header; so that one function is missing at the link. Any good hash will do: it is only used inside.
#if defined(__ANDROID__)
#include <cstddef>
#include <version>
#if defined(_LIBCPP_VERSION) && _LIBCPP_VERSION < 210000
namespace std {
inline namespace __ndk1 {
__attribute__((visibility("hidden"))) size_t __hash_memory(const void *p, size_t n) noexcept;
size_t __hash_memory(const void *p, size_t n) noexcept
{
	size_t h = 14695981039346656037ull;                           // FNV-1a
	for (size_t i = 0; i < n; i++) h = (h ^ ((const unsigned char *)p)[i]) * 1099511628211ull;
	return h;
}
}
}
#endif
#endif
