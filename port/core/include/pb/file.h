// pb/file.h -- the game's file layer: File (CBaseFile), Directory (CBaseDirectory), FindFile (CFindFile).
// Mirrors the interfaces of the original (FILES_AND_SAVES 2, FILES_REMAINDER 2.1-2.2) so that every reader written
// against CBaseFile can be lifted unchanged. Virtual slot numbers and the addresses of the original bodies are given
// on every member. Differences from the original are marked "PORT:".
//
// Packing envelopes (FILES_AND_SAVES 3.2), detected after every Open and unpacked on read:
//   'defT' (zlib): "defT", u32 chunkSize (80000), u32 rawSize, then { u32 clen; clen bytes of a zlib stream } ...
//   'cMpT' (RLE):  "cMpT", u32 method (1 readable), u32 rawSize, then { u16 ctl; literal or repeated byte } ...
#ifndef PB_FILE_H
#define PB_FILE_H
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace pb {

class Directory;

// The packing method field (+0x38 of CBaseFile): 0 plain, 1-4 cMpT method, 5 defT.
enum : int { kPackNone = 0, kPackRle1 = 1, kPackZlib = 5 };

// Seek origins of slot 17 (the Win32 FILE_BEGIN / FILE_CURRENT / FILE_END values).
enum : int { kSeekBegin = 0, kSeekCurrent = 1, kSeekEnd = 2 };

class File {
public:
	File() = default;                                                   // 0x493c10
	virtual ~File() = default;                                          // 0x493cb0
	File(const File &) = delete;
	File &operator=(const File &) = delete;

	// slot 0, 0x494c80: read the first 12 bytes, recognise defT / cMpT, set packing and unpacked size.
	bool DetectPacking();
	// slots 1 / 2: raw bytes of the stored file (packed bytes for a packed file).
	virtual bool ReadRaw(void *buf, uint32_t n) = 0;
	virtual bool WriteRaw(const void *buf, uint32_t n) = 0;
	// slot 13, 0x494800: read unpacked bytes (RLE for methods 1-4, zlib for 5, else -1).
	int ReadPacked(void *dst, int n);
	// slot 14, 0x48b410: packed files are read-only in practice; always false.
	bool WritePacked(const void *, int) { return false; }

	// What every caller uses (the inline dispatch `m_h38 && !m_b4c ? slot 13 : slot 1` of the original).
	// Quirk kept: for a packed file a SHORT read still returns true (`ReadPacked(..) > 0`).
	bool Read(void *buf, uint32_t n);
	bool Write(const void *buf, uint32_t n);   // inline `m_h38 ? slot 14 : slot 2`

	virtual bool Create(const std::string &name, Directory *parent);               // slot 8, base 0x493d20
	virtual bool Open(const std::string &name, Directory *parent, bool readOnly);  // slot 9, base 0x493d60
	virtual bool Close() { return true; }                                          // slot 10, base 0x4724c0
	virtual bool Delete() = 0;                                                     // slot 11
	virtual uint32_t Tell() { return m_pos; }                                      // slot 15, 0x48ebf0
	virtual uint32_t Size();                                                       // slot 16, 0x493da0
	virtual bool Seek(int32_t off, int origin) = 0;                                // slot 17
	virtual bool IsOpen() = 0;                                                     // slot 18
	virtual bool Rename(const std::string &newName) = 0;                           // slot 19
	virtual bool IsReadOnly() { return m_readOnly; }                               // slot 20, 0x48b420
	virtual Directory *Parent() { return m_parent; }                               // slot 21, 0x48ec00
	virtual std::unique_ptr<File> CreateTempSibling() = 0;                         // slot 22
	virtual uint8_t ReadByteAt(int32_t pos);                                       // slot 23, 0x493df0
	virtual std::string Name() { return m_name; }                                  // slot 24, 0x48ec10
	virtual bool ReadLine(std::string &out, int maxLen);                           // slot 25, 0x493e40
	virtual bool WriteString(const std::string &s);                                // slot 26, 0x493f00
	virtual bool IsEof() { return Tell() >= Size(); }                              // slot 27, 0x48b430

	int Packing() const { return m_packing; }
	uint32_t UnpackedSize() const { return m_unpackedSize; }
	// PORT: diagnostics for the tests (a defT chunk bigger than chunkSize overflowed the original's input buffer).
	bool SawOversizedChunk() const { return m_z.oversized; }

protected:
	int ReadZlib(void *dst, int n);        // slot 5, 0x494850
	int ReadRle(uint8_t *dst, int n);      // slot 6, 0x494b40

	Directory *m_parent = nullptr;         // +0x28
	std::string m_name;                    // +0x2c
	uint32_t m_pos = 0;                    // +0x30 raw position (stored bytes)
	bool m_readOnly = true;                // +0x34
	int m_packing = kPackNone;             // +0x38
	uint32_t m_unpackedSize = 0;           // +0x48
	bool m_rawAccess = false;              // +0x4c (no code seen sets it; kept for the dispatch rule)

	// RLE reader state (+0x3c / +0x40 / +0x44)
	int m_rleRun = 0;
	uint16_t m_rleHdr = 0;
	uint8_t m_rleVal = 0;

	// zlib reader state. PORT: per file; the original kept the raw size and ring position in two globals
	// (0x5bb628, 0x5bb62c), so only one packed file could be read at a time (FILES_REMAINDER 7).
	struct ZlibState {
		uint32_t rawFileSize = 0;          // g_005bb628
		int ringPos = 0;                   // g_005bb62c
		int leftover = 0;                  // +0x20 bytes waiting in the ring
		std::vector<uint8_t> ring;         // +0x1c
		std::vector<uint8_t> in;           // +0x24 compressed chunk
		// the block decompressor at +0x04 (S_00494f40)
		int chunkSize = 0;                 // +8
		int total = 0;                     // +4 rawSize
		int produced = 0;                  // +0
		int outLen = 0;                    // +0xc
		std::vector<uint8_t> out;          // +0x14
		bool oversized = false;
	} m_z;
};

// CFindFile (0x5898c0): one entry of a directory search. Destroying it is FindClose (slot 8 of the directory).
class FindFile {
public:
	virtual ~FindFile() = default;
	virtual bool IsDirectory() = 0;        // slot 1
	virtual std::string Name() = 0;        // slot 2
};

using EnumerateFn = std::function<void(FindFile &)>;

// What a directory is; replaces the dynamic_casts of CMultiDirectory / CMultiFile.
enum class DirKind { Base, Plain, Wad, Rof, Multi };

class Directory {
public:
	Directory() = default;                                                         // 0x494d60
	virtual ~Directory() = default;                                                // 0x494dc0
	Directory(const Directory &) = delete;
	Directory &operator=(const Directory &) = delete;

	virtual DirKind Kind() const { return DirKind::Base; }
	virtual bool Create(const std::string &name, Directory *parent);              // slot 0, 0x494e20
	virtual bool Open(const std::string &name, Directory *parent);                // slot 1, 0x494e20
	virtual bool CreateSubdir(const std::string &) { return true; }               // slot 2, 0x424ad0
	virtual bool DeleteSubdirTree(const std::string &) { return true; }           // slot 3, 0x424ad0
	virtual bool DeleteFile(const std::string &) { return true; }                 // slot 4, 0x424ad0
	virtual bool IsOpen() { return !m_name.empty(); }                             // slot 5, 0x48b400
	virtual std::unique_ptr<FindFile> FindFirst(const std::string &) { return nullptr; }   // slot 6, 0x4d5d90
	virtual bool FindNext(FindFile &) { return false; }                           // slot 7, 0x425490
	virtual bool Enumerate(const EnumerateFn &) { return false; }                 // slot 9, 0x4254a0
	virtual bool Rename(const std::string &, const std::string &) { return true; }   // slot 10, 0x4b5d00
	virtual bool Close();                                                          // slot 11, 0x494e70

	// PORT: factories used by MultiDirectory::Open and MultiFile::Open instead of dynamic_cast chains.
	virtual std::unique_ptr<Directory> NewSibling() { return nullptr; }
	virtual std::unique_ptr<File> NewMemberFile() { return nullptr; }

	const std::string &Name() const { return m_name; }
	Directory *Parent() const { return m_parent; }

protected:
	std::string m_name;                    // +4: parent's name + "\" + own name
	Directory *m_parent = nullptr;         // +8
};

} // namespace pb
#endif
