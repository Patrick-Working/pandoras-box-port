// game_app.h -- APP1 (docs/PORT_APP.md): the program a person plays (pb_game): folders, window, cursors and the loop of WinMain 0x4199f0
// around pb_core. main.cpp calls it; the test (tests/app_test.cpp) calls the same function with its own back end.
#ifndef PB_GAME_APP_H
#define PB_GAME_APP_H
#include "pb/movie.h"
#include "pb/sdl_backend.h"
#include "pb/sound_module.h"

#include <functional>
#include <memory>
#include <string>

namespace pbapp {

struct StartHooks;                               // start_flow.h

extern const char *const kVersion;

struct AppHooks {   // (tests only; the program passes none)
	// makes the back end, for example one that feeds input when the game waits, or one with a stepped clock
	std::function<std::unique_ptr<pbsdl::Backend>(const pbsdl::Options &)> makeBackend;
	// SND1: the sound module before the game starts. True: the test renders it itself, no sound device is opened
	std::function<bool(pb::SoundModule &)> takeSound;
	// VID1: the decoder library for the movies; empty: the movies are skipped (the program itself takes the one beside it)
	std::string videoLibrary;
	std::function<void(pb::MoviePlayer &)> takeMovies;   // the player before the game starts
	uint32_t wholeScenes = 0;                // SNP1: Options::wholeScenes (the tests look at a picture at once; the program: 700)
	bool viewer = false;                     // SNP3: Options::viewer (the older parts press the magnifier's button; the program: on)
	const StartHooks *pack = nullptr;        // PACK1: the pages of "Load HD Pack" are moved by these
	const StartHooks *start = nullptr;       // ISO2: the first-start window is used on the dummy driver too, and moved by these
};

// exit codes
enum { kOk = 0, kBadArguments = 2, kNoData = 3, kNoUserFolder = 4, kNoVideo = 5, kStartFailed = 6, kCrashed = 7 };

// argv is UTF-8 (SDL_main). Needs SDL_Init not yet called; leaves SDL shut down.
int RunGame(int argc, char **argv, const AppHooks *hooks = nullptr);

} // namespace pbapp
#endif
