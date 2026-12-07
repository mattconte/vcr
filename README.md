# vcr — VCR rewind look and sound

While an emulator rewinds, this library makes the picture look like a 1980s VCR scanning backwards, and the sound like its tape running fast past the audio head. It also draws a "◄◄ REWIND" on-screen display.

It was written for emulators of Centipede, the NES and the Atari 2600, which show it while the player holds a key to rewind.

## The libraries

- **`vcr`** (`src/vcr.h`, `src/vcr.c`): the picture and the sound. Plain C99 and libm, usable from C++. It works on any 0xAARRGGBB buffer and 16-bit mono samples, so it suits SDL and raylib front ends alike.
- **`vcr_sdl`** (`src/vcr_sdl.h`, `src/vcr_sdl.c`): the on-screen display, drawn with an `SDL_Renderer`. The text is a blocky bitmap in `vcr_sdl.c`, in the style of a VCR's character generator, so it needs no font library.

## Building

```sh
make            # build/libvcr.a, build/libvcr_sdl.a and vcr_test
make test       # build and run the checks
make libvcr     # just build/libvcr.a, which needs no SDL2
make clean
```

It needs a C compiler and SDL2, found with `sdl2-config` (Homebrew's `brew install sdl2`, or a Linux distribution's `libsdl2-dev`) or, on macOS, `/Library/Frameworks/SDL2.framework`.

To use the libraries in a program, add `src/` to its include path and link `build/libvcr_sdl.a` and `build/libvcr.a` (or just `libvcr.a`, without SDL) and libm. Or compile `src/vcr.c` and `src/vcr_sdl.c` along with the program.

## Using it

```c
if (rewinding && !was_rewinding) {
    vcr_rewind_begin();                          // animation and sound start afresh
}
if (rewinding) {
    // step back VCR_REWIND_SPEED (2) frames, showing the last, and hand over
    // each one's sound as the emulator made it (forward)
    for (int s = 0; s < VCR_REWIND_SPEED; s++) {
        frame_t* f = step_back();
        if (!f) break;
        vcr_rewind_add_frame(f->samples, f->count);
    }
    // their sound backwards, sped up, as the tape: about a frame long
    count = vcr_rewind_take_audio(samples, max_samples, sample_rate);
    // after rendering the frame (lines: its scanlines, height may be a multiple)
    vcr_rewind_effect(pixels, pitch, width, height, lines);
    // after copying the picture to the screen
    vcr_draw_osd(renderer, w, h);
}
...
vcr_osd_free();                                  // before destroying the renderer
vcr_free();
```

## The picture

- **Soft and jittery:** a [1 2 1] blur across, and each scanline wobbles and jitters sideways. Rows from a doubled line move together.
- **Washed-out color:** about a third of the color survives. It's smeared, lags to the right of the picture (as the color-under signal does), and takes on a tint whose hue drifts. Brightness flickers a little.
- **Noise bars:** two thin bands of streaky snow roll up the picture. Lines in them tear sideways, and their color drops out.
- **Head switching:** the bottom 6% of lines are pulled sideways, with some noise.
- **Dropouts:** now and then a short white streak across a line.

## The sound

- **Played fast:** `vcr_rewind_take_audio` plays the frames added since it was last called (`VCR_REWIND_SPEED` of them as the front ends use it) that many times as fast, averaging each group of samples into one, so a frame shown gets a frame's sound and the emulator's audio pacing is unaffected.
- **Pitched up** to at least 1.6, by a two-tap delay pitch shifter (40 ms grain), which keeps the length: by 1.6 at 1x (`vcr_rewind_audio` is just this, a frame at a time); at 2x the speed-up is already an octave, so it adds nothing (it never lowers the pitch).
- **Wow and flutter:** the pitch drifts ±8% at 0.8 Hz and ±3% at 7 Hz.
- **Band:** 300 Hz to 3.5 kHz, like a linear audio track.
- **Hiss** under it.
- **No click when a rewind starts:** after `vcr_rewind_begin` it starts at the input's level. The input's DC is tracked and put back, so unipolar sound like the 2600's keeps its level.

All the strengths are `#define`s at the top of `src/vcr.c`.

## Tests

`vcr_test` runs headless. It checks the following:

- The picture: the color is washed out but some is left, and the same frames come out after `vcr_rewind_begin`.
- Tiny pictures don't break it.
- The display draws, using SDL's software renderer.
- The sound: a 440 Hz tone comes out pitched up, without clipping, starting at the input's level.
- The sound at `VCR_REWIND_SPEED`: frames added that many at a time come out a frame long each, the tone pitched up by the speed.

`vcr_test --write <prefix>` also writes two files to judge by eye and ear:

- `<prefix>.ppm`: color bars and a checkerboard after 40 frames, with the display.
- `<prefix>.wav`: a square wave arpeggio, then the same arpeggio through the sound effect.

## License

MIT; see [LICENSE](LICENSE).
