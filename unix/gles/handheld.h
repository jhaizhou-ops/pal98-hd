#pragma once
#include <SDL3/SDL.h>

#define PAL_RENDERER_UNAVAILABLE 78

static inline bool PAL_HandheldOption(const char *key, const char *value)
{
   const char *setting = SDL_getenv(key);
   return setting && SDL_strcasecmp(setting, value) == 0;
}

static inline bool PAL_UseVulkan(void)
{
   return PAL_HandheldOption("PAL_RENDERER", "vulkan");
}

// SDL joystick events carry raw indices. Leave every other button alone.
static inline unsigned PAL_HandheldButton(unsigned button, bool swapAB, bool swapXY)
{
   if (button < 4 && (button < 2 ? swapAB : swapXY))
      return button ^ 1u;
   return button;
}

// Track event order even when a whole chord arrives in one SDL poll.
static inline bool PAL_ExitChord(unsigned *held, unsigned button, bool down)
{
   unsigned bit = button == SDL_GAMEPAD_BUTTON_BACK ? 1u :
                  button == SDL_GAMEPAD_BUTTON_START ? 2u : 0u;
   if (!bit) return false;
   *held = down ? (*held | bit) : (*held & ~bit);
   return *held == 3;
}
