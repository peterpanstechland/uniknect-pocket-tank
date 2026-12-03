#pragma once
#include "tank.h"

enum { LCD_W = 128, LCD_H = 160 };
enum tool_action { FEED, VISIT, WIPE, TRIM, LIGHT, ACTION_COUNT };
typedef struct {
    int fish;
    enum tool_action action;
    float sweep, sweep_y;
    bool sweeping;
} keeper_t;

goal_t tiny_advisor(const tank_t *t, int idx, bool request);
void scene_draw(uint16_t *pixels, const tank_t *t, const keeper_t *k, bool storage_ok);
bool storage_available(void);
