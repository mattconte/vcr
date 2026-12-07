// VCR rewind on-screen display: see vcr_sdl.h.

#include "vcr_sdl.h"

#include <stdbool.h>
#include <stdint.h>

// The text, "<< REWIND", in a blocky font of its own like a VCR's character
// generator: each glyph's 12 rows, 8 wide, drawn in a 9x16 cell from row 2
#define GLYPH_W     9
#define GLYPH_H     16
#define GLYPH_ROWS  12
#define GLYPH_TOP   2

static const char* const glyph_rewind[] = { // left-pointing triangle
    ".......#", ".....###", "....####", "..######", ".#######", "########",
    "########", ".#######", "..######", "....####", ".....###", ".......#",
};
static const char* const glyph_space[] = {
    "........", "........", "........", "........", "........", "........",
    "........", "........", "........", "........", "........", "........",
};
static const char* const glyph_r[] = {
    "######..", "#######.", "##...##.", "##...##.", "##...##.", "#######.",
    "######..", "##.##...", "##..##..", "##..##..", "##...##.", "##...##.",
};
static const char* const glyph_e[] = {
    "#######.", "#######.", "##......", "##......", "##......", "######..",
    "######..", "##......", "##......", "##......", "#######.", "#######.",
};
static const char* const glyph_w[] = {
    "##...##.", "##...##.", "##...##.", "##...##.", "##...##.", "##.#.##.",
    "##.#.##.", "#######.", "#######.", "###.###.", "##...##.", "#.....#.",
};
static const char* const glyph_i[] = {
    "######..", "######..", "..##....", "..##....", "..##....", "..##....",
    "..##....", "..##....", "..##....", "..##....", "######..", "######..",
};
static const char* const glyph_n[] = {
    "##...##.", "###..##.", "###..##.", "####.##.", "##.#.##.", "##.#.##.",
    "##.#.##.", "##.#.##.", "##.####.", "##..###.", "##..###.", "##...##.",
};
static const char* const glyph_d[] = {
    "#####...", "######..", "##..###.", "##...##.", "##...##.", "##...##.",
    "##...##.", "##...##.", "##...##.", "##..###.", "######..", "#####...",
};

static const char* const* const osd_text[] = {
    glyph_rewind, glyph_rewind, glyph_space,
    glyph_r, glyph_e, glyph_w, glyph_i, glyph_n, glyph_d,
};
#define OSD_GLYPHS  (int)(sizeof(osd_text) / sizeof(osd_text[0]))
#define OSD_W       (OSD_GLYPHS * GLYPH_W)

static SDL_Texture* text_texture;

// The text, white on transparent, as a texture of OSD_W x GLYPH_H
static bool create_text(SDL_Renderer* renderer) {
    static uint32_t pixels[GLYPH_H][OSD_W];
    for (int g = 0; g < OSD_GLYPHS; g++) {
        for (int y = 0; y < GLYPH_ROWS; y++) {
            for (int x = 0; x < GLYPH_W - 1; x++) {
                pixels[GLYPH_TOP + y][g * GLYPH_W + x] =
                    osd_text[g][y][x] == '#' ? 0xFFFFFFFF : 0x00000000;
            }
        }
    }
    text_texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC,
                                     OSD_W, GLYPH_H);
    if (!text_texture) {
        return false;
    }
    SDL_UpdateTexture(text_texture, NULL, pixels, OSD_W * sizeof(uint32_t));
    SDL_SetTextureBlendMode(text_texture, SDL_BLENDMODE_BLEND);
    SDL_SetTextureScaleMode(text_texture, SDL_ScaleModeNearest);
    return true;
}

static void draw_osd_text(SDL_Renderer* renderer, int x, int y, int cw, int ch, uint8_t shade) {
    SDL_SetTextureColorMod(text_texture, shade, shade, shade);
    SDL_Rect dst = { x, y, cw * OSD_GLYPHS, ch };
    SDL_RenderCopy(renderer, text_texture, NULL, &dst);
}

// Big blocky white text near the top left, with a drop shadow, like a VCR's
// character generator over the tape picture
void vcr_draw_osd(SDL_Renderer* renderer, int w, int h) {
    if (!text_texture && !create_text(renderer)) {
        return;
    }
    int ch = h / 12;
    ch = ch < GLYPH_H ? GLYPH_H : ch;
    int cw = ch * GLYPH_W / GLYPH_H;
    int x = w / 12;
    int y = h / 10;
    int shadow = ch / 16 > 0 ? ch / 16 : 1;
    draw_osd_text(renderer, x + shadow, y + shadow, cw, ch, 0);
    draw_osd_text(renderer, x, y, cw, ch, 255);
}

void vcr_osd_free(void) {
    if (text_texture) {
        SDL_DestroyTexture(text_texture);
        text_texture = NULL;
    }
}
