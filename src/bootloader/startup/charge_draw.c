#include "charge_draw.h"
#include <string.h>
#include "miniz_tinfl.h"
struct sprite { int x, y, w, h; const uint16_t *pixels; };
struct label { const struct sprite *glyphs; int count; };
#include "charge_assets.h"

static uint16_t rgb(int r, int g, int b) {
    return (uint16_t)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
}
static void sprite(uint16_t *pixels, const struct sprite *s) {
    for (int y = 0; y < s->h; y++)
        memcpy(pixels + (s->y + y) * 480 + s->x, s->pixels + y * s->w, s->w * sizeof(*pixels));
}
bool charge_draw(uint16_t *pixels, int level) {
    static bool ready;
    if (!ready) {
        if (tinfl_decompress_mem_to_mem(charge_asset_data, CHARGE_ASSET_BYTES,
                charge_asset_packed, sizeof(charge_asset_packed), TINFL_FLAG_PARSE_ZLIB_HEADER)
                != CHARGE_ASSET_BYTES) return false;
        ready = true;
    }
    if (level < 0) level = 0;
    if (level > 100) level = 100;
    for (int i = 0; i < 480 * 800; i++) pixels[i] = rgb(20, 22, 24);
    int r = level > 50 ? 76 : 224;
    int g = level > 50 ? 175 : level > 20 ? 160 : 90;
    int b = level > 50 ? 80 : level > 20 ? 48 : 78;
    int height = FILL_HEIGHT * level / 100;
    int remainder = FILL_HEIGHT * level % 100;
    if (remainder > 50 || (remainder == 50 && (height & 1))) height++;
    int top = FILL_BOTTOM - height;
    for (int y = 0; y < FILL_H; y++) {
        if (y + FILL_Y < top) continue;
        for (int x = 0; x < FILL_W; x++) {
            int a = interior[y * FILL_W + x];
            pixels[(y + FILL_Y) * 480 + x + FILL_X] =
                rgb((20 * (255-a) + r*a + 127)/255,
                    (22 * (255-a) + g*a + 127)/255,
                    (24 * (255-a) + b*a + 127)/255);
        }
    }
    for (int y = 0; y < outline_sprite.h; y++) {
        for (int x = 0; x < outline_sprite.w; x++) {
            uint16_t color = outline[y * outline_sprite.w + x];
            if (color != rgb(20, 22, 24))
                pixels[(y + outline_sprite.y) * 480 + x + outline_sprite.x] = color;
        }
    }
    for (int y = 0; y < bolt_sprite.h; y++) {
        for (int x = 0; x < bolt_sprite.w; x++) {
            int i = y * bolt_sprite.w + x;
            int pos = (y + bolt_sprite.y) * 480 + x + bolt_sprite.x;
            unsigned under = pixels[pos], over = bolt[i];
            int a = bolt_alpha[i];
            int red = (int)((over >> 11) * 255 / 31) + ((int)((under >> 11) * 255 / 31) - 16) * (255-a)/255;
            int green = (int)(((over >> 5) & 63) * 255 / 63) + ((int)(((under >> 5) & 63) * 255 / 63) - 20) * (255-a)/255;
            int blue = (int)((over & 31) * 255 / 31) + ((int)((under & 31) * 255 / 31) - 24) * (255-a)/255;
            if (red > 255) red = 255;
            if (green > 255) green = 255;
            if (blue > 255) blue = 255;
            pixels[pos] = rgb(red, green, blue);
        }
    }
    for (int i = 0; i < labels[level].count; i++) sprite(pixels, &labels[level].glyphs[i]);
    return true;
}
