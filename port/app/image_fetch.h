// image_fetch.h -- ISO2 (docs/PORT_ISO.md): an image of the player's disc from an address the PLAYER has typed or pasted. This program names, suggests
// and searches no address. What comes goes into the program's own folder; what is no disc image of the game is refused and removed.
#ifndef PB_IMAGE_FETCH_H
#define PB_IMAGE_FETCH_H
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>

namespace pbapp {

// ---- one request (image_fetch_http.cpp: WinHTTP; android_calls.cpp: HttpURLConnection)
struct HttpHead {
	int status = 0;
	int64_t length = -1;                     // of the body; -1: not said
	std::string type, tag, date, range;      // Content-Type, ETag, Last-Modified, Content-Range
};
enum class Http { Whole, Stopped, Broken };      // Whole: the body came to its end, or a function below said no
struct HttpCalls {
	std::function<bool()> stop;              // asked about twenty times a second, whatever the connection does
	std::function<bool(const HttpHead &)> head;   // false: the body is not wanted
	std::function<bool(const uint8_t *, size_t)> take;
};
// GET; FROM > 0: "Range: bytes=FROM-" with "If-Range: SAME". Follows redirections, never from https to http. WHY: a short reason for Broken
Http HttpGet(const std::string &url, uint64_t from, const std::string &same, const HttpCalls &c, std::string *why);
bool CanFetch();                                 // this system has such a way

// ---- the address
// blanks and quotation marks round it go away, letters outside ASCII are written as %XX; "" and WHY when it is no http or https address
std::string CleanAddress(const std::string &typed, std::string *why = nullptr);

// ---- the download
enum class Fetched { Done, Stopped, Broken, Refused, NoRoom, CannotWrite };   // Stopped, Broken: what came is kept and the next call goes on from there
struct FetchHooks {   // tests
	uint64_t room = ~0ull;                   // the drive's free space in place of the real one
	double hurry = 1;                        // the waits between two tries are divided by this
	int plant = 0;                           // planted errors, image_fetch.cpp
};
// what is fetched, and what it has to be at the end. The default: an image of the disc. PACK1 has its own for an HD pack
struct FetchKind {
	std::string part = "image.part";         // its name while it grows, in FOLDER (a note beside it: .txt)
	std::string thing = "a disc image", largest = "any disc of the game", name = "disc image";
	uint64_t most = 2000000000;              // no image of a CD is larger, raw ones included
	bool zip = false;                        // it begins as a ZIP does, and is named .zip
	std::function<bool(const std::filesystem::path &, std::string *why)> holds;   // the last word; none: the game's disc is in it
};
struct FetchNews { uint64_t have = 0, total = 0; bool again = false; };   // TOTAL 0: not known
// FOLDER/image.part grows (image.part.txt beside it says of what), at the end it becomes FILE, checked: it holds the game's disc
Fetched FetchImage(const std::string &url, const std::filesystem::path &folder, const std::function<bool(const FetchNews &)> &news, std::filesystem::path &file, std::string *why,
	const FetchHooks &hooks = FetchHooks(), const FetchKind &kind = FetchKind());
struct Unfinished { std::string url; uint64_t have = 0, total = 0; };
bool FindUnfinished(const std::filesystem::path &folder, Unfinished &u, const FetchKind &kind = FetchKind());
void DropUnfinished(const std::filesystem::path &folder, const FetchKind &kind = FetchKind());

} // namespace pbapp
#endif
