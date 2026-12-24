// pb/iso.h -- ISO1 (docs/PORT_RELEASE.md): reads a disc image (ISO 9660, 2048-byte sectors, or raw 2352-byte sectors of a .bin), read-only.
// Every number of the image is checked against the image's size: a damaged one gives an error, never a crash. No SDL, no Windows.
#ifndef PB_ISO_H
#define PB_ISO_H
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <string>
#include <vector>

namespace pb {

class IsoImage {
public:
	struct File {
		std::vector<std::string> path;   // folders and name, as in the image, without ";1"; only harmless characters
		uint32_t sector = 0, size = 0;
	};
	bool Open(const std::filesystem::path &image, std::string *why = nullptr);
	// AND1: an image that is no file with a path (Android's file picker): `read` gives n bytes from `at` on, `bytes` is its size
	using ReadAt = std::function<bool(uint64_t at, uint8_t *to, size_t n)>;
	bool Open(ReadAt read, uint64_t bytes, std::string *why = nullptr);
	const std::vector<File> &Files() const { return m_files; }
	// the file in pieces of at most 1 MB; `take` returns false to stop. False: stopped, or the image cannot be read
	bool Read(const File &f, const std::function<bool(const uint8_t *, size_t)> &take);
private:
	bool Sectors(uint32_t first, uint32_t count, uint8_t *to);
	bool Folder(uint32_t sector, uint32_t size, std::vector<std::string> &path, std::string &why);
	ReadAt m_read;
	uint64_t m_bytes = 0;
	uint32_t m_step = 2048, m_skip = 0, m_count = 0;   // bytes from sector to sector, bytes before its 2048, how many
	std::vector<File> m_files;
	size_t m_folders = 0;
};

} // namespace pb
#endif
