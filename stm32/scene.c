#include "aquarium.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "font.inc"

enum { SURFACE = 14, SAND = 117, FLOOR = 121 };
static const char *const verbs[] = {"FEED", "HOLD TO VISIT", "WIPE GLASS", "TRIM GRASS", "LIGHT"};
static const char *const goals[] = {"FORAGING", "FLEEING", "BUBBLES", "FOLLOWING",
                                    "EXPLORING", "RESTING", "PLAYING", "REEF"};
static uint16_t rgb(unsigned c) { return ((c >> 8) & 0xf800) | ((c >> 5) & 0x07e0) | ((c >> 3) & 31); }
static uint16_t water_color(unsigned c, bool night) { return rgb(night ? (c >> 1) & 0x7f7f7f : c); }
static int sx(float x) { return (int)(x * (LCD_W - 1) / TANK_W); }
static int sy(float y) { return SURFACE + (int)(y * (FLOOR - SURFACE) / TANK_H); }
static void dot(uint16_t *p, int x, int y, uint16_t c) {
    if ((unsigned)x < LCD_W && (unsigned)y < LCD_H) p[y * LCD_W + x] = c;
}
static void text(uint16_t *p, int x, int y, const char *s, unsigned color) {
    uint16_t c = rgb(color);
    for (; *s; s++, x += 6) {
        const uint8_t *g = glyph(*s);
        if (!g) continue;
        for (int i = 0; i < 7; ++i)
            for (int j = 0; j < 5; ++j)
                if (g[i] & (16 >> j)) dot(p, x + j, y + i, c);
    }
}

static void fish(uint16_t *p, const fish_t *f, float clock, bool night, bool selected) {
    int x = sx(f->x), y = sy(f->y), dir = f->yaw < 0 ? -1 : 1;
    int length = 3 + (int)(3 * f->size + 2 * fabsf(f->yaw));
    int height = length / 2 + 1, wave = sinf(clock * 8 + f->x * 0.02f) > 0 ? 1 : -1;
    uint16_t body = water_color(f->color, night), fin = water_color(f->fin, night);
    uint16_t stripe = water_color(f->accent, night);
    for (int i = 0; i < 4; ++i)
        for (int j = -i; j <= i; ++j) dot(p, x - dir * (length + i), y + wave + j, fin);
    for (int dx = -length; dx <= length; ++dx)
        for (int dy = -height; dy <= height; ++dy) {
            if (dx*dx*height*height + dy*dy*length*length > length*length*height*height) continue;
            dot(p, x + dir*dx, y + dy, (dx == -2 || dx == -3) && dy <= 1 ? stripe : body);
        }
    dot(p, x + dir*(length-2), y-1, rgb(0xffffff));
    dot(p, x + dir*(length-1), y-1, rgb(0x091722));
    if (selected) {
        dot(p, x-1, y-height-4, rgb(0xf8d77c));
        dot(p, x+1, y-height-4, rgb(0xf8d77c));
        dot(p, x, y-height-3, rgb(0xf8d77c));
    }
}

void scene_draw(uint16_t *p, const tank_t *t, const keeper_t *k, bool storage_ok) {
    for (int y = 0; y < LCD_H; ++y) {
        for (int x = 0; x < LCD_W; ++x) {
            unsigned c = 0x09202b;
            if (y >= SURFACE && y < SAND) {
                unsigned depth = SAND - y;
                unsigned ray = ((x + y/3) % 43 < 8) ? depth/12 : 0;
                c = ((19 + depth/2 + ray) << 8) | (41 + depth/2 + ray);
            } else if (y >= SAND && y <= FLOOR) {
                c = (x*17 + y*13) % 21 < 3 ? 0xb79c76 : 0x776756;
            }
            p[y*LCD_W+x] = water_color(c, t->night && y >= SURFACE && y <= FLOOR);
        }
    }
    for (int b = 0; b < tank_veg_beds(t); ++b) {
        int count; float left, right, top;
        tank_veg_bed(t, b, &left, &right, &top, &count);
        for (int i = 0; i < count; ++i) {
            float root;
            int height = tank_veg_frond(t, b, i, &root) * VEG_SEG_PX * (FLOOR-SURFACE) / TANK_H;
            float sway = sinf(t->clock * 1.6f + i);
            uint16_t c = water_color(i % 2 ? 0x338563 : 0x54af78, t->night);
            for (int h = 0; h < height; ++h) {
                int x = sx(root) + (int)(h * sway / 9);
                dot(p, x, SAND - h, c);
                if (h < height / 2) dot(p, x+1, SAND-h, c);
            }
        }
    }
    uint16_t glint = water_color(0x8ecbc9, t->night);
    for (int i = 0; i < MAX_BUBBLE; ++i) {
        int x = sx(t->bubble[i].x), y = sy(t->bubble[i].y);
        if (y < SURFACE+2 || y >= SAND) continue;
        dot(p, x-1, y, glint); dot(p, x, y-1, glint); dot(p, x+1, y, glint);
    }
    for (int i = 0; i < MAX_FOOD; ++i) if (t->food[i].alive) {
        int x = sx(t->food[i].x), y = sy(t->food[i].y);
        dot(p, x, y, rgb(0xffc25e)); dot(p, x+1, y, rgb(0xca8047));
    }
    for (int i = 0; i < t->n_fish; ++i) fish(p, &t->fish[i], t->clock, t->night, i == k->fish);
    for (int i = 0; i < ALGAE_CELLS; ++i)
        if (t->algae[i]) dot(p, sx((i % ALGAE_COLS)*ALGAE_CELL+6),
                              sy((i / ALGAE_COLS)*ALGAE_CELL+6), water_color(0x84a059, t->night));
    if (k->sweeping) {
        for (int j = -3; j <= 3; ++j) dot(p, sx(k->sweep), sy(k->sweep_y)+j, rgb(0xffe49b));
    }
    const fish_t *f = &t->fish[k->fish];
    text(p, 3, 3, "POCKET TANK", 0xa5e7d6);
    text(p, 91, 3, storage_ok ? (t->night ? "NIGHT" : "DAY") : "RAM", 0xe9c57e);
    text(p, 3, 125, f->name, f->color);
    text(p, 57, 125, goals[f->goal.id], 0xb3d1d4);
    char stats[24];
    snprintf(stats, sizeof stats, "HUNGER %d  TRUST %d", (int)f->hunger, (int)f->trust);
    text(p, 3, 137, stats, 0x93acb1);
    text(p, 3, 150, verbs[k->action], 0xffdb8e);
}
