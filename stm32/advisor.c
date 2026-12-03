#include "aquarium.h"

struct node { uint8_t field, cutoff; uint16_t left, right; };
#include "policy.inc"

static int drive(float v) { return v < 0 ? 0 : v > 9 ? 9 : (int)v; }
static int distance_bin(float d) { return d < 70 ? 0 : d < 180 ? 1 : d < 380 ? 2 : 3; }

goal_t tiny_advisor(const tank_t *t, int idx, bool request) {
    const fish_t *f = &t->fish[idx];
    if (!request) return f->goal;
    float food, friend, rx, ry;
    tank_nearest_food(t, f, &food);
    tank_nearest_friend(t, idx, &friend);
    tank_reef_spot(t, &rx, &ry);
    int col = (int)(f->x / (TANK_W / 3.0f)), row = (int)(f->y / (TANK_BOT / 2.0f));
    /* tools/distill.py FIELDS, with schema-v4 rounding and distance buckets. */
    int features[] = {drive(f->hunger), drive(f->energy), drive(f->stress), drive(f->curiosity),
        drive(f->bold * 9 + 0.5f), drive(f->sociable * 9 + 0.5f), drive(f->trust),
        drive(f->bored), f->stage, distance_bin(food), distance_bin(friend),
        distance_bin(tank_dist(f->x, f->y, t->bubble_x, t->bubble_y)),
        distance_bin(tank_dist(f->x, f->y, rx, ry)), f->goal.id, t->night,
        1 + (row > 1 ? 1 : row) * 3 + (col > 2 ? 2 : col)};
    const struct node *n = nodes;
    while (n->field != 255) n = nodes + (features[n->field] <= n->cutoff ? n->left : n->right);
    const uint8_t *weights = leaves[n->left];
    unsigned sum = 0;
    for (int i = 0; i < GOAL_COUNT; ++i) sum += weights[i];
    uint32_t rng = t->rng ^ ((idx + 1u) * 0x9e3779b9u) ^ (uint32_t)t->advisor_asks;
    rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5;
    unsigned draw = rng % sum;
    int pick = 0;
    while (draw >= weights[pick]) draw -= weights[pick++];
    int runner = pick == 0 ? 1 : 0;
    for (int i = 0; i < GOAL_COUNT; ++i)
        if (i != pick && weights[i] > weights[runner]) runner = i;
    return (goal_t){pick, weights[GOAL_COUNT], (float)weights[pick] / sum, runner};
}
