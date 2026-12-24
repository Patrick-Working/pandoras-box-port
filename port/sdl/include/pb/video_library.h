// pb/video_library.h -- VID1 (docs/PORT_VIDEO.md): loads the movie decoder (port/video/pb_video.h, a library of its own under the LGPL) while the
// program runs. Not there, or not the right one: no movies, the game works.
#ifndef PB_VIDEO_LIBRARY_H
#define PB_VIDEO_LIBRARY_H
#include "pb/movie.h"

#include <string>

namespace pbsdl {

std::string VideoLibraryPath();   // beside the program: pb_video.dll, libpb_video.so, libpb_video.dylib (UTF-8)

class VideoLibrary {
public:
	VideoLibrary() = default;
	~VideoLibrary();
	VideoLibrary(const VideoLibrary &) = delete;
	VideoLibrary &operator=(const VideoLibrary &) = delete;
	bool Load(const std::string &path);          // false: movies are skipped (`Info` says why)
	bool Loaded() const { return m_open != nullptr; }
	const std::string &Info() const { return m_info; }
	pb::DecoderFactory Factory() const;          // its decoders must be gone before this object goes

private:
	void *m_library = nullptr;
	void *(*m_open)(uint32_t, int, int) = nullptr;
	void *m_decode = nullptr;
	void (*m_close)(void *) = nullptr;
	std::string m_info = "none";
};

} // namespace pbsdl
#endif
