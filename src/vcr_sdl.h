// The VCR's "<< REWIND" on-screen display, for SDL2 front ends (see vcr.h).

#ifndef VCR_SDL_H
#define VCR_SDL_H

#include <SDL.h>

#ifdef __cplusplus
extern "C" {
#endif

// Draw the display over a picture filling the renderer's w x h (logical or
// window) coordinates
void vcr_draw_osd(SDL_Renderer* renderer, int w, int h);

// Free the display's texture (before destroying the renderer)
void vcr_osd_free(void);

#ifdef __cplusplus
}
#endif

#endif
