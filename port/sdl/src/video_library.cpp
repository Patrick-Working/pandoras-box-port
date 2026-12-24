// video_library.cpp -- VID1 (pb/video_library.h)
#include "pb/video_library.h"

#include "../../video/pb_video.h"

#include <SDL3/SDL.h>

namespace pbsdl {

namespace {

using DecodeFn = int (*)(void *, const uint8_t *, size_t, pb_video_picture *);

class Decoder : public pb::MovieDecoder {
public:
	Decoder(void *d, DecodeFn decode, void (*close)(void *)) : m_d(d), m_decode(decode), m_close(close) {}
	~Decoder() override { m_close(m_d); }
	int Decode(const uint8_t *data, size_t size, pb::MoviePicture &out) override
	{
		pb_video_picture p = {};
		int r = m_decode(m_d, data, size, &p);
		if (r > 0) {
			out.w = p.w;
			out.h = p.h;
			for (int i = 0; i < 3; i++) {
				out.plane[i] = p.plane[i];
				out.stride[i] = p.stride[i];
			}
		}
		return r;
	}
private:
	void *m_d;
	DecodeFn m_decode;
	void (*m_close)(void *);
};

} // namespace

std::string VideoLibraryPath()
{
#if defined(SDL_PLATFORM_WINDOWS)
	const char *name = "pb_video.dll";
#elif defined(SDL_PLATFORM_APPLE)
	const char *name = "libpb_video.dylib";
#else
	const char *name = "libpb_video.so";
#endif
	const char *base = SDL_GetBasePath();   // (Android: null or an asset path; the system finds the program's own libraries by name)
#if defined(SDL_PLATFORM_ANDROID)
	base = nullptr;
#endif
	return (base ? std::string(base) : std::string()) + name;
}

VideoLibrary::~VideoLibrary()
{
	if (m_library) SDL_UnloadObject((SDL_SharedObject *)m_library);
}

bool VideoLibrary::Load(const std::string &path)
{
	if (m_library) return Loaded();
	SDL_SharedObject *l = SDL_LoadObject(path.c_str());
	if (!l) {
		m_info = "none (no decoder library: " + path + ")";
		return false;
	}
	auto abi = (int (*)(void))SDL_LoadFunction(l, "pb_video_abi");
	auto info = (const char *(*)(void))SDL_LoadFunction(l, "pb_video_info");
	auto open = (void *(*)(uint32_t, int, int))SDL_LoadFunction(l, "pb_video_open");
	auto decode = (DecodeFn)SDL_LoadFunction(l, "pb_video_decode");
	auto close = (void (*)(void *))SDL_LoadFunction(l, "pb_video_close");
	if (!abi || !info || !open || !decode || !close || abi() != PB_VIDEO_ABI) {
		SDL_UnloadObject(l);
		m_info = "none (another version of the decoder library: " + path + ")";
		return false;
	}
	m_library = l;
	m_open = open;
	m_decode = (void *)decode;
	m_close = close;
	m_info = info();
	return true;
}

pb::DecoderFactory VideoLibrary::Factory() const
{
	if (!Loaded()) return nullptr;
	auto open = m_open;
	auto decode = (DecodeFn)m_decode;
	auto close = m_close;
	return [open, decode, close](uint32_t fourcc, int w, int h) -> std::unique_ptr<pb::MovieDecoder> {
		void *d = open(fourcc, w, h);
		return d ? std::make_unique<Decoder>(d, decode, close) : nullptr;
	};
}

} // namespace pbsdl
