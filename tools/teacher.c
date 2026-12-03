/* Host-only label generator. Link this against the pinned Pocket Tank Q4 engine. */
#include "advisor_core.h"
#include <stdio.h>
#include <stdlib.h>

static void *read_asset(const char *path, size_t *len) {
    FILE *f = fopen(path, "rb");
    if (!f || fseek(f, 0, SEEK_END)) return NULL;
    long end = ftell(f);
    if (end <= 0 || fseek(f, 0, SEEK_SET)) return NULL;
    void *data = malloc((size_t)end);
    if (!data || fread(data, 1, (size_t)end, f) != (size_t)end) return NULL;
    fclose(f);
    *len = (size_t)end;
    return data;
}

int main(int argc, char **argv) {
    if (argc != 3) return 2;
    size_t m = 0, n = 0;
    void *model = read_asset(argv[1], &m), *tok = read_asset(argv[2], &n);
    if (!model || !tok || !advisor_core_init(model, m, tok, n, malloc, 1) ||
        advisor_core_schema() != 4) return 3;
    advisor_core_sample = false;
    char state[400];
    while (fgets(state, sizeof state, stdin)) {
        for (char *p = state; *p; ++p) if (*p == '\n' || *p == '\r') { *p = 0; break; }
        goal_t goal = advisor_core_infer(state, NULL);
        if (goal.id >= GOAL_COUNT || advisor_core_damaged()) return 4;
        const float *prob = advisor_core_last_probs();
        for (int i = 0; i < GOAL_COUNT; ++i) printf("%.7f ", prob[i]);
        printf("%.0f\n", goal.urgency);
    }
    return ferror(stdin) != 0;
}
