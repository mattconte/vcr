// Checks for the VCR rewind look, sound and on-screen display, run headless.
//
//   vcr_test                    run the checks
//   vcr_test --write <prefix>   also write <prefix>.ppm (color bars and a
//                               checkerboard after 40 frames, with the
//                               display) and <prefix>.wav (a tune before and
//                               after), to judge by eye and ear

#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "vcr.h"
#include "vcr_sdl.h"

#define WIDTH       602     // like the NES's NTSC filter output
#define HEIGHT      480
#define LINES       240
#define RATE        44100
#define FRAME_SAMPLES 735   // a 60 Hz frame
#define PI          3.14159265358979

static int failures;

static void check(bool ok, const char* what) {
    printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) {
        failures++;
    }
}

// Color bars over a blue and orange checkerboard
static void test_picture(uint32_t* p) {
    static const uint32_t bars[8] = {
        0xC0C0C0, 0xC0C000, 0x00C0C0, 0x00C000, 0xC000C0, 0xC00000, 0x0000C0, 0x101010
    };
    for (int y = 0; y < HEIGHT; y++) {
        for (int x = 0; x < WIDTH; x++) {
            uint32_t c = y < HEIGHT / 2 ? bars[x * 8 / WIDTH]
                       : ((x / 40 + y / 40) & 1) ? 0x2060FF : 0xFFA020;
            p[y * WIDTH + x] = 0xFF000000u | c;
        }
    }
}

// Mean of each pixel's max - min channel
static double saturation(const uint32_t* p, int count) {
    double sum = 0.0;
    for (int i = 0; i < count; i++) {
        int r = (p[i] >> 16) & 0xFF, g = (p[i] >> 8) & 0xFF, b = p[i] & 0xFF;
        int hi = r > g ? (r > b ? r : b) : (g > b ? g : b);
        int lo = r < g ? (r < b ? r : b) : (g < b ? g : b);
        sum += hi - lo;
    }
    return sum / count;
}

static void write_ppm(const char* path, const uint32_t* p) {
    FILE* f = fopen(path, "wb");
    if (!f) {
        return;
    }
    fprintf(f, "P6\n%d %d\n255\n", WIDTH, HEIGHT);
    for (int i = 0; i < WIDTH * HEIGHT; i++) {
        uint8_t rgb[3] = { (uint8_t)(p[i] >> 16), (uint8_t)(p[i] >> 8), (uint8_t)p[i] };
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
}

static void write_wav(const char* path, const int16_t* s, int count) {
    FILE* f = fopen(path, "wb");
    if (!f) {
        return;
    }
    uint32_t data = (uint32_t)count * 2, riff = 36 + data, fmt = 16, rate = RATE, bytes = RATE * 2;
    uint16_t pcm = 1, channels = 1, align = 2, bits = 16;
    fwrite("RIFF", 1, 4, f);
    fwrite(&riff, 4, 1, f);
    fwrite("WAVEfmt ", 1, 8, f);
    fwrite(&fmt, 4, 1, f);
    fwrite(&pcm, 2, 1, f);
    fwrite(&channels, 2, 1, f);
    fwrite(&rate, 4, 1, f);
    fwrite(&bytes, 4, 1, f);
    fwrite(&align, 2, 1, f);
    fwrite(&bits, 2, 1, f);
    fwrite("data", 1, 4, f);
    fwrite(&data, 4, 1, f);
    fwrite(s, 2, (size_t)count, f);
    fclose(f);
}

// Magnitude of a frequency in a window of samples
static double dft(const int16_t* s, int count, double freq) {
    double re = 0.0, im = 0.0;
    for (int i = 0; i < count; i++) {
        re += s[i] * cos(2 * PI * freq * i / RATE);
        im += s[i] * sin(2 * PI * freq * i / RATE);
    }
    return hypot(re, im);
}

// Run frames of sound through, a frame at a time
static void rewind_sound(int16_t* s, int count) {
    vcr_rewind_begin();
    for (int i = 0; i < count; i += FRAME_SAMPLES) {
        int n = count - i < FRAME_SAMPLES ? count - i : FRAME_SAMPLES;
        vcr_rewind_audio(s + i, n, RATE);
    }
}

int main(int argc, char* argv[]) {
    const char* prefix = NULL;
    if (argc == 3 && !strcmp(argv[1], "--write")) {
        prefix = argv[2];
    } else if (argc != 1) {
        fprintf(stderr, "Usage: %s [--write <prefix>]\n", argv[0]);
        return 1;
    }

    // Picture: washed out, the same each rewind, and odd sizes survive
    uint32_t* a = malloc(sizeof(uint32_t) * WIDTH * HEIGHT);
    uint32_t* b = malloc(sizeof(uint32_t) * WIDTH * HEIGHT);
    test_picture(a);
    double sat_in = saturation(a, WIDTH * HEIGHT);
    vcr_rewind_begin();
    for (int f = 0; f < 40; f++) {
        test_picture(a);
        vcr_rewind_effect(a, WIDTH * 4, WIDTH, HEIGHT, LINES);
    }
    double sat_out = saturation(a, WIDTH * HEIGHT);
    printf("      saturation %.0f -> %.0f\n", sat_in, sat_out);
    check(sat_out < sat_in * 0.5, "picture: color washed out");
    check(sat_out > 5.0, "picture: some color left");

    vcr_rewind_begin();
    for (int f = 0; f < 40; f++) {
        test_picture(b);
        vcr_rewind_effect(b, WIDTH * 4, WIDTH, HEIGHT, LINES);
    }
    check(!memcmp(a, b, sizeof(uint32_t) * WIDTH * HEIGHT), "picture: same after vcr_rewind_begin");

    uint32_t tiny[4 * 3];
    memset(tiny, 0xFF, sizeof(tiny));
    vcr_rewind_effect(tiny, 4 * 4, 1, 1, 1);
    vcr_rewind_effect(tiny, 4 * 4, 4, 3, 240);   // more lines than rows
    vcr_rewind_effect(tiny, 4 * 4, 3, 3, 1);
    check(true, "picture: tiny sizes");

    // Display: drawn over the picture with SDL's software renderer
    SDL_Surface* surface = SDL_CreateRGBSurfaceWithFormatFrom(
        a, WIDTH, HEIGHT, 32, WIDTH * 4, SDL_PIXELFORMAT_ARGB8888);
    SDL_Renderer* renderer = surface ? SDL_CreateSoftwareRenderer(surface) : NULL;
    if (renderer) {
        memcpy(b, a, sizeof(uint32_t) * WIDTH * HEIGHT);
        vcr_draw_osd(renderer, WIDTH, HEIGHT);
        SDL_RenderPresent(renderer);
        int white = 0, changed = 0;
        for (int i = 0; i < WIDTH * HEIGHT; i++) {
            changed += a[i] != b[i];
            white += (a[i] & 0xFFFFFF) == 0xFFFFFF;
        }
        check(white > 500 && changed < WIDTH * HEIGHT / 10, "display: drawn");
        vcr_osd_free();
        SDL_DestroyRenderer(renderer);
    } else {
        check(false, "display: software renderer");
    }
    SDL_FreeSurface(surface);
    if (prefix) {
        char path[1024];
        snprintf(path, sizeof(path), "%s.ppm", prefix);
        write_ppm(path, a);
    }
    free(a);
    free(b);
    vcr_free();

    // Sound: a 440 Hz tone comes out around 1.6 times higher, starting
    // from where it was, unclipped
    int count = RATE * 2;
    int16_t* s = malloc(sizeof(int16_t) * (size_t)count);
    for (int i = 0; i < count; i++) {
        s[i] = (int16_t)(8000 * sin(2 * PI * 440 * i / RATE));
    }
    s[0] = 3000;   // a level to start from
    rewind_sound(s, count);
    check(abs(s[0] - 3000) < 1000, "sound: starts at the input's level");
    int peak = 0;
    for (int i = 0; i < count; i++) {
        peak = abs(s[i]) > peak ? abs(s[i]) : peak;
    }
    check(peak < 20000, "sound: not clipped");
    double best = 0.0, best_freq = 0.0;
    for (double freq = 300.0; freq <= 1200.0; freq += 10.0) {
        double m = dft(s + RATE, 8192, freq);
        if (m > best) {
            best = m;
            best_freq = freq;
        }
    }
    printf("      440 Hz -> %.0f Hz\n", best_freq);
    check(best_freq >= 600.0 && best_freq <= 820.0, "sound: pitched up");
    free(s);

    // Rewinding at VCR_REWIND_SPEED: the frames stepped back, added a speed's
    // worth at a time from the end, come out a frame each, the 440 Hz tone
    // as many times higher (the shifter adding nothing more at 2x)
    check(vcr_rewind_take_audio(NULL, 0, RATE) == 0, "fast sound: nothing added, nothing out");
    int in_count = RATE * 4;
    int16_t* in = malloc(sizeof(int16_t) * (size_t)in_count);
    for (int i = 0; i < in_count; i++) {
        in[i] = (int16_t)(8000 * sin(2 * PI * 440 * i / RATE));
    }
    int frames = in_count / FRAME_SAMPLES;
    int16_t* out = malloc(sizeof(int16_t) * (size_t)in_count);
    int out_count = 0;
    bool frame_long = true;
    vcr_rewind_begin();
    for (int f = frames; f >= VCR_REWIND_SPEED; f -= VCR_REWIND_SPEED) {
        for (int k = 1; k <= VCR_REWIND_SPEED; k++) {
            vcr_rewind_add_frame(in + (f - k) * FRAME_SAMPLES, FRAME_SAMPLES);
        }
        int n = vcr_rewind_take_audio(out + out_count, FRAME_SAMPLES, RATE);
        frame_long = frame_long && n == FRAME_SAMPLES;
        out_count += n;
    }
    check(frame_long, "fast sound: a frame long");
    best = 0.0;
    best_freq = 0.0;
    for (double freq = 300.0 * VCR_REWIND_SPEED; freq <= 1200.0 * VCR_REWIND_SPEED; freq += 10.0) {
        double m = dft(out + out_count / 2, 4096, freq);
        if (m > best) {
            best = m;
            best_freq = freq;
        }
    }
    double expect = 440.0 * (VCR_REWIND_SPEED > 1.6 ? VCR_REWIND_SPEED : 1.6);
    printf("      at %dx, 440 Hz -> %.0f Hz\n", VCR_REWIND_SPEED, best_freq);
    check(fabs(best_freq - expect) < expect * 0.12, "fast sound: pitched up by the speed");
    free(in);
    free(out);
    vcr_free();

    if (prefix) {
        // A square wave arpeggio, as is, then as rewound
        int half = RATE * 3;
        int16_t* tune = malloc(sizeof(int16_t) * (size_t)half * 2);
        static const double notes[4] = { 261.63, 329.63, 392.00, 523.25 };
        for (int i = 0; i < half; i++) {
            double freq = notes[(i / (RATE / 8)) % 4];
            tune[i] = (fmod(i * freq / RATE, 1.0) < 0.5) ? 6000 : -6000;
        }
        memcpy(tune + half, tune, sizeof(int16_t) * (size_t)half);
        rewind_sound(tune + half, half);
        char path[1024];
        snprintf(path, sizeof(path), "%s.wav", prefix);
        write_wav(path, tune, half * 2);
        free(tune);
        printf("wrote %s.ppm and %s.wav\n", prefix, prefix);
    }

    printf("%s\n", failures ? "FAILED" : "all passed");
    return failures ? 1 : 0;
}
