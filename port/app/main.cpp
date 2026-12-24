// main.cpp -- APP1: pb_game (docs/PORT_APP.md). SDL_main.h gives the entry point of each system and the arguments in UTF-8.
#include "game_app.h"

#include <SDL3/SDL_main.h>

int main(int argc, char **argv)
{
	return pbapp::RunGame(argc, argv);
}
