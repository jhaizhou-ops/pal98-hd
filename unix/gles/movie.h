#pragma once
#include <SDL3/SDL.h>
SDL_Surface *PAL_MovieFrame(const char *path, int frame);
void PAL_CloseMovie(void);
