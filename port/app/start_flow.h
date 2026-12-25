// start_flow.h -- ISO2 (docs/PORT_ISO.md): the first-start window: finds or is given an image of the player's disc, unpacks it, compares the files, and
// asks whether the image may go. The pictures: start_screen.h; the words: start_pages.h; the work, on a thread of its own: first_start.h, image_fetch.h.
#ifndef PB_START_FLOW_H
#define PB_START_FLOW_H
#include "first_start.h"
#include "hd_pack.h"
#include "image_fetch.h"
#include "start_screen.h"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

struct SDL_Window;

namespace pbapp {

struct StartHooks {   // tests: a run without a visible window, driven by SDL events
	std::function<void(StartScreen &, SDL_Window *, uint64_t now)> frame;   // once a round
	std::function<bool(std::filesystem::path &)> pick;   // in place of the system's file window: true when it has an answer ("" : nothing chosen)
	int safeX = 0, safeW = 0;                // a cut-out, in pixels
	CopyHooks copy;
	FetchHooks fetch;
	PackHooks pack;
	int plant = 0;                           // planted errors: 1 files with the right names are believed, 2 Keep deletes
};

struct StartOptions {
	std::vector<std::filesystem::path> targets;   // where the files may go, the first one that can be written to
	std::vector<std::filesystem::path> look;      // folders in which an image may lie
	std::filesystem::path downloads;         // the program's own folder for a download
	std::filesystem::path image;             // unpacked at once ("": the player is asked)
	bool fullscreen = false;
	int w = 1280, h = 720;
	const StartHooks *hooks = nullptr;
};

// true: TARGET holds the game's files, whole and compared. False: the player has quit (or no window could be made: WHY)
bool RunStartWindow(const StartOptions &o, std::filesystem::path &target, std::string *why);

// PACK1 (docs/PORT_HDPACK.md): the same pages for an HD pack, in the window the game has open (its renderer is borrowed). FOLDER: where "hdui" and "hdpics" are.
// FILE: this pack at once, without the first page (the program option --hdpack).
// BUSY: a sentence why nothing can be loaded now (""). True: other pictures are there now
bool RunPackWindow(SDL_Window *window, const std::filesystem::path &folder, const std::string &busy, const StartHooks *hooks = nullptr,
	const std::filesystem::path &file = std::filesystem::path());

} // namespace pbapp
#endif
