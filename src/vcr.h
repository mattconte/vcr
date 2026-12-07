// VCR rewind look and sound, for emulators' rewind: while rewinding, the
// picture is made to look like a 1980s VCR scanning backwards (soft, jittery,
// washed-out and smeared color with a drifting tint, noise bars rolling up
// it, head-switching tear at the bottom) and the sound like its tape running
// fast past the audio head. Plain C; the "<< REWIND" on-screen display for
// SDL front ends is in vcr_sdl.h.
//
// Each rewound frame: render the picture, then vcr_rewind_effect it; reverse
// the frame's sound, then vcr_rewind_audio it. Call vcr_rewind_begin when a
// rewind starts.
//
// Front ends rewind at VCR_REWIND_SPEED: that many frames stepped back for
// each frame shown (the last of them shown). Hand each one's sound to
// vcr_rewind_add_frame as it's stepped back, then take the frame's sound to
// play from vcr_rewind_take_audio.

#ifndef VCR_H
#define VCR_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// A rewind is starting: the effect's animation and the sound start afresh
void vcr_rewind_begin(void);

// Turn a rendered 0xAARRGGBB picture, width x height pixels (rows pitch
// bytes apart) and made from lines scanlines (height may be a multiple: NTSC
// filters double lines), into a rewinding tape's. Each call is the next frame
// of the effect's animation.
void vcr_rewind_effect(uint32_t* pixels, int pitch, int width, int height, int lines);

// Make a frame's (already reversed) sound, count mono samples at
// sample_rate, sound like a tape on fast scan: pitched up with wow and
// flutter, thin, with hiss. Its length is unchanged.
void vcr_rewind_audio(int16_t* samples, int count, int sample_rate);

// Frames rewound for each frame shown
#define VCR_REWIND_SPEED 2

// A frame stepped back: its sound, count mono samples as the emulator made
// them (forward). Copied, so the frame's buffer may be reused at once.
void vcr_rewind_add_frame(const int16_t* samples, int count);

// The sound of the frames added since the last call, backwards and played as
// many times as fast as there were frames, so it lasts about one frame, and
// sounding like vcr_rewind_audio's tape. Writes up to max samples to out
// (one frame's worth is enough) and returns how many; 0 if none were added.
int vcr_rewind_take_audio(int16_t* out, int max, int sample_rate);

// Free the picture effect's buffer
void vcr_free(void);

#ifdef __cplusplus
}
#endif

#endif
