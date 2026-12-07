// VCR rewind look and sound: see vcr.h.
//
// A VCR scanning a tape backwards shows a soft picture with lines wobbling
// sideways, and washed-out color (the color-under signal barely survives the
// speed change): smeared, lagging to the right of the picture, and tinted
// with a hue that drifts. Where the heads cross between tracks there are
// bands of streaky noise in which lines tear and the color drops out, and
// they roll through the picture; at the bottom the head switch pulls the
// last lines sideways.
//
// Its sound is a tape running fast past the audio head: pitched up (a
// two-tap delay pitch shifter, so the length stays a frame's), wobbling with
// wow and flutter, narrowed to a cheap linear track's band, with hiss.

#include "vcr.h"

#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

// Noise bars: where each starts (fraction of the picture height) and how fast
// it rolls up, in picture heights a frame; how much of a bar's middle is
// snow, and how far its lines tear (fraction of the width)
#define BAR_COUNT  2
#define BAR_HALF   0.03f                // half a bar's height
#define BAR_SNOW   0.35f
#define BAR_TEAR   0.012f
static const float bar_phase[BAR_COUNT] = { 0.15f, 0.70f };
static const float bar_speed[BAR_COUNT] = { 0.009f, 0.013f };

#define HEAD_SWITCH   0.06f             // fraction of the picture it tears
#define DROPOUT_RATE  0.02f             // chance a scanline has a white streak
#define SNOW_CELLS    96                // snow streaks across the width

// Color: how much survives (of 256), how far it lags the picture (a fraction
// of the width), how widely it's smeared (each side, a fraction of the
// width), and the drifting tint's strength (in 0-255 levels)
#define SATURATION    90
#define CHROMA_DELAY  0.012f
#define CHROMA_SMEAR  0.008f
#define TINT          14.0f

// Sound: the pitch shift and its grain (the delay the taps sweep), wow and
// flutter (rate, and depth as a fraction of the pitch), the band, hiss (in
// sample levels)
#define PITCH_RATIO   1.6f
#define GRAIN_MS      40.0f
#define WOW_HZ        0.8f
#define WOW_DEPTH     0.08f
#define FLUTTER_HZ    7.0f
#define FLUTTER_DEPTH 0.03f
#define BAND_LOW_HZ   300.0f
#define BAND_HIGH_HZ  3500.0f
#define HISS          600.0f
#define RING_SIZE     8192              // a grain at up to ~190 kHz

static struct {
    float ring[RING_SIZE];      // input, less its DC
    int write;
    float phase;                // the pitch shifter's, 0 to 1
    float wow, flutter;         // LFO phases, radians
    float dc;                   // the input's DC, put back on the output
    float hp_in, hp_out;        // high pass
    float lp1, lp2;             // two pole low pass
    uint32_t noise;
    bool running;               // false: start afresh on the next call
} audio;

static uint32_t frame_no;
static int32_t* row_buf;
static int row_capacity;

static uint32_t hash3(uint32_t a, uint32_t b, uint32_t c) {
    uint32_t h = a * 0x9E3779B1u ^ b * 0x85EBCA77u ^ c * 0xC2B2AE3Du;
    h ^= h >> 15;
    h *= 0x2C1B3C6Du;
    h ^= h >> 12;
    h *= 0x297A2D39u;
    h ^= h >> 15;
    return h;
}

// 0 to 1
static float rnd(uint32_t a, uint32_t b, uint32_t c) {
    return (hash3(a, b, c) >> 8) * (1.0f / 16777216.0f);
}

void vcr_rewind_begin(void) {
    frame_no = 0;
    audio.running = false;
}

void vcr_rewind_effect(uint32_t* pixels, int pitch, int width, int height, int lines) {
    if (!pixels || width <= 0 || height <= 0 || lines <= 0) {
        return;
    }
    // A row's luma, then running sums of its color differences (B-Y, R-Y)
    int need = 3 * width + 2;
    if (need > row_capacity) {
        int32_t* grown = realloc(row_buf, (size_t)need * sizeof(int32_t));
        if (!grown) {
            return;
        }
        row_buf = grown;
        row_capacity = need;
    }
    int32_t* luma = row_buf;
    int32_t* sum_u = luma + width;
    int32_t* sum_v = sum_u + width + 1;

    uint32_t t = frame_no++;

    // Brightness flickers a little frame to frame; the tint's hue wanders
    int gain = (int)(205.0f * (1.0f + 0.06f * (rnd(t, 0, 1) - 0.5f)));
    float hue = t * 0.02f + 0.8f * sinf(t * 0.13f);
    int tint_u = (int)lroundf(TINT * cosf(hue));
    int tint_v = (int)lroundf(TINT * sinf(hue));

    int delay = (int)lroundf(CHROMA_DELAY * width);
    int smear = (int)lroundf(CHROMA_SMEAR * width);
    smear = smear < 1 ? 1 : smear;

    // Bar centers, rolling up and wrapping round, just off the picture
    float span = 1.0f + 2.0f * BAR_HALF;
    float bar_pos[BAR_COUNT];
    for (int k = 0; k < BAR_COUNT; k++) {
        float p = bar_phase[k] - (float)t * bar_speed[k];
        p -= floorf(p / span) * span;
        bar_pos[k] = p - BAR_HALF;
    }

    int snow_run = width / SNOW_CELLS > 0 ? width / SNOW_CELLS : 1;
    int prev_line = -1;
    int offset = 0;
    int sat = SATURATION;
    uint32_t snow_threshold = 0;
    int drop_x = 0, drop_end = 0;

    for (int y = 0; y < height; y++) {
        uint32_t* row = (uint32_t*)((uint8_t*)pixels + (size_t)y * pitch);

        // Per scanline (rows of a doubled line move together)
        int line = (int)((int64_t)y * lines / height);
        if (line != prev_line) {
            prev_line = line;
            float pos = (line + 0.5f) / lines;
            float shift = 0.004f * sinf(line * 0.07f + t * 0.6f)
                        + 0.003f * (rnd(line, t, 2) - 0.5f);
            float noise = 0.0f;
            for (int k = 0; k < BAR_COUNT; k++) {
                float d = (pos - bar_pos[k]) / BAR_HALF;
                if (d > -1.0f && d < 1.0f) {
                    float s = 1.0f - d * d;
                    noise = s > noise ? s : noise;
                    shift += s * BAR_TEAR * (0.3f + 0.7f * rnd(line, t, 3 + k));
                }
            }
            float hs = (pos - (1.0f - HEAD_SWITCH)) / HEAD_SWITCH;
            if (hs > 0.0f) {
                shift += 0.07f * hs + 0.01f * rnd(line, t, 6);
                noise = 0.4f * hs > noise ? 0.4f * hs : noise;
            }
            offset = (int)lroundf(shift * width);
            sat = (int)(SATURATION * (1.0f - noise));
            snow_threshold = (uint32_t)(noise * noise * BAR_SNOW * 65536.0f);

            drop_end = 0;
            if (rnd(line, t, 7) < DROPOUT_RATE) {
                drop_x = (int)(rnd(line, t, 8) * width);
                drop_end = drop_x + (int)((0.03f + 0.15f * rnd(line, t, 9)) * width);
            }
        }

        sum_u[0] = sum_v[0] = 0;
        for (int x = 0; x < width; x++) {
            uint32_t c = row[x];
            int r = (c >> 16) & 0xFF, g = (c >> 8) & 0xFF, b = c & 0xFF;
            int l = (r * 77 + g * 150 + b * 29) >> 8;
            luma[x] = l;
            sum_u[x + 1] = sum_u[x] + b - l;
            sum_v[x + 1] = sum_v[x] + r - l;
        }

        for (int x = 0; x < width; x++) {
            int l = 0, u = tint_u, v = tint_v;   // black where the line has torn away
            int sx = x - offset;
            if (sx >= 0 && sx < width) {
                // Soft: [1 2 1] across
                int a = luma[sx > 0 ? sx - 1 : sx];
                int b = luma[sx < width - 1 ? sx + 1 : sx];
                l = (a + 2 * luma[sx] + b) >> 2;
                l = 16 + ((l * gain) >> 8);

                // Color: averaged over the smear, from delay pixels back
                int c0 = sx - delay - smear, c1 = sx - delay + smear + 1;
                c0 = c0 < 0 ? 0 : c0 > width ? width : c0;
                c1 = c1 < 0 ? 0 : c1 > width ? width : c1;
                if (c1 > c0) {
                    int n = c1 - c0;
                    u += (sum_u[c1] - sum_u[c0]) * sat / (n * 256);
                    v += (sum_v[c1] - sum_v[c0]) * sat / (n * 256);
                }
            }
            uint32_t h = hash3((uint32_t)x, (uint32_t)line, t);
            l += (int)(h & 15) - 8;   // grain

            if (snow_threshold) {
                uint32_t s = hash3((uint32_t)(x / snow_run), (uint32_t)line, t ^ 0x5EED);
                if ((s >> 16) < snow_threshold) {
                    l = (s & 1) ? 150 + (int)((s >> 1) & 47) : 30 + (int)((s >> 1) & 31);
                    u = v = 0;
                }
            }
            if (x >= drop_x && x < drop_end) {
                l = 225 + (int)(h >> 28);
                u = v = 0;
            }

            int r = l + v;
            int b = l + u;
            int g = l - (v * 77 + u * 29) / 150;
            r = r < 0 ? 0 : r > 255 ? 255 : r;
            g = g < 0 ? 0 : g > 255 ? 255 : g;
            b = b < 0 ? 0 : b > 255 ? 255 : b;
            row[x] = 0xFF000000u | (uint32_t)r << 16 | (uint32_t)g << 8 | (uint32_t)b;
        }
    }
}

// Read the ring delay samples back from the write position, between samples
static float ring_read(float delay) {
    float pos = (float)audio.write - delay;
    pos -= floorf(pos / RING_SIZE) * RING_SIZE;
    int i = (int)pos;
    float f = pos - (float)i;
    float a = audio.ring[i & (RING_SIZE - 1)];
    float b = audio.ring[(i + 1) & (RING_SIZE - 1)];
    return a + (b - a) * f;
}

// The tape sound on count samples, its pitch shifted by pitch
static void tape_audio(int16_t* samples, int count, int sample_rate, float pitch) {

    // Afresh: from the input's level, so there's no click
    if (!audio.running) {
        memset(&audio, 0, sizeof(audio));
        audio.dc = samples[0];
        audio.noise = 0x2545F491u;
        audio.running = true;
    }

    float rate = (float)sample_rate;
    float grain = GRAIN_MS * 0.001f * rate;
    if (grain > RING_SIZE - 2) {
        grain = RING_SIZE - 2;
    }
    float two_pi = 6.2831853f;
    float wow_step = two_pi * WOW_HZ / rate;
    float flutter_step = two_pi * FLUTTER_HZ / rate;
    float dc_coef = two_pi * 3.0f / rate;
    float hp_rc = 1.0f / (two_pi * BAND_LOW_HZ);
    float hp_coef = hp_rc / (hp_rc + 1.0f / rate);
    float lp_rc = 1.0f / (two_pi * BAND_HIGH_HZ);
    float lp_coef = (1.0f / rate) / (lp_rc + 1.0f / rate);

    for (int i = 0; i < count; i++) {
        float x = samples[i];
        audio.dc += (x - audio.dc) * dc_coef;
        audio.ring[audio.write] = x - audio.dc;

        // Pitch shift: two taps sweeping the grain's delay down, half a grain
        // apart, each faded out (sin^2, summing to 1) where it jumps back
        float ratio = pitch * (1.0f + WOW_DEPTH * sinf(audio.wow)
                                          + FLUTTER_DEPTH * sinf(audio.flutter));
        audio.wow += wow_step;
        audio.flutter += flutter_step;
        if (audio.wow > two_pi) audio.wow -= two_pi;
        if (audio.flutter > two_pi) audio.flutter -= two_pi;
        audio.phase += (ratio - 1.0f) / grain;
        audio.phase -= floorf(audio.phase);

        float y = 0.0f;
        for (int tap = 0; tap < 2; tap++) {
            float q = audio.phase + 0.5f * tap;
            q -= floorf(q);
            float g = sinf(3.14159265f * q);
            y += g * g * ring_read(1.0f + (1.0f - q) * grain);
        }
        audio.write = (audio.write + 1) & (RING_SIZE - 1);

        // Hiss, then the band
        audio.noise ^= audio.noise << 13;
        audio.noise ^= audio.noise >> 17;
        audio.noise ^= audio.noise << 5;
        y += HISS * ((float)(audio.noise >> 8) * (2.0f / 16777216.0f) - 1.0f);

        float hp = hp_coef * (audio.hp_out + y - audio.hp_in);
        audio.hp_in = y;
        audio.hp_out = hp;
        audio.lp1 += (hp - audio.lp1) * lp_coef;
        audio.lp2 += (audio.lp1 - audio.lp2) * lp_coef;

        float out = audio.lp2 + audio.dc;
        samples[i] = (int16_t)(out < -32768.0f ? -32768 : out > 32767.0f ? 32767 : (int)out);
    }
}

void vcr_rewind_audio(int16_t* samples, int count, int sample_rate) {
    if (!samples || count <= 0 || sample_rate <= 0) {
        return;
    }
    tape_audio(samples, count, sample_rate, PITCH_RATIO);
}

// Sound of the frames stepped back since the last vcr_rewind_take_audio, each
// reversed, in the order added
static struct {
    int16_t* samples;
    int count, capacity;
    int frames;
} rewound;

void vcr_rewind_add_frame(const int16_t* samples, int count) {
    if (count > 0 && rewound.count + count > rewound.capacity) {
        int capacity = (rewound.count + count) * 2;
        int16_t* grown = realloc(rewound.samples, sizeof(int16_t) * (size_t)capacity);
        if (!grown) {
            return;
        }
        rewound.samples = grown;
        rewound.capacity = capacity;
    }
    for (int i = 0; i < count; i++) {
        rewound.samples[rewound.count + i] = samples[count - 1 - i];
    }
    if (count > 0) {
        rewound.count += count;
    }
    rewound.frames++;
}

int vcr_rewind_take_audio(int16_t* out, int max, int sample_rate) {
    int speed = rewound.frames;
    int count = rewound.count;
    rewound.frames = rewound.count = 0;
    if (!out || speed <= 0 || count <= 0 || sample_rate <= 0) {
        return 0;
    }

    // Played speed times as fast: each speed samples averaged into one (the
    // last group may be short), which raises the pitch speed times
    int n = 0;
    for (int i = 0; i < count && n < max; i += speed) {
        int end = i + speed < count ? i + speed : count;
        int sum = 0;
        for (int j = i; j < end; j++) {
            sum += rewound.samples[j];
        }
        out[n++] = (int16_t)(sum / (end - i));
    }

    // The shifter makes up the rest of the tape's pitch, never lowering it
    float pitch = PITCH_RATIO / (float)speed;
    tape_audio(out, n, sample_rate, pitch > 1.0f ? pitch : 1.0f);
    return n;
}

void vcr_free(void) {
    free(row_buf);
    row_buf = NULL;
    row_capacity = 0;
    free(rewound.samples);
    memset(&rewound, 0, sizeof(rewound));
}
