#include "aquarium.h"
#include "progression.h"
#include "voice.h"
#include "FreeRTOS.h"
#include "task.h"
#include "stm32f413xx.h"
#include <stdio.h>
#include <string.h>

void lcd_board_start(void);
void lcd_board_write(int x, int y, int w, int h, const uint16_t *rgb);
static tank_t tank;
static keeper_t keeper;
static uint16_t pixels[LCD_W * LCD_H];
static uint16_t displayed[LCD_W * LCD_H];

/* Pack adjacent changed tiles into one SPI window. The background usually stays still. */
static void refresh(bool first) {
    enum { TW = 16, TH = 8 };
    uint16_t strip[LCD_W * TH];
    for (int y = 0; y < LCD_H; y += TH) {
        int start = -1;
        for (int x = 0; x <= LCD_W; x += TW) {
            bool dirty = false;
            if (x < LCD_W) {
                dirty = first;
                for (int j = 0; !dirty && j < TH; ++j) {
                    int pos = (y+j)*LCD_W+x;
                    dirty = memcmp(pixels+pos, displayed+pos, TW*sizeof(uint16_t)) != 0;
                }
            }
            if (dirty && start < 0) start = x;
            if (!dirty && start >= 0) {
                int width = x-start;
                for (int j = 0; j < TH; ++j) {
                    int pos = (y+j)*LCD_W+start;
                    memcpy(strip+j*width, pixels+pos, width*sizeof(uint16_t));
                    memcpy(displayed+pos, pixels+pos, width*sizeof(uint16_t));
                }
                lcd_board_write(start, y, width, TH, strip);
                start = -1;
            }
        }
    }
}

enum key { RELEASED, CENTER, UP, DOWN, OTHER };
static enum key read_key(void) {
    ADC1->CR2 |= ADC_CR2_SWSTART;
    while (!(ADC1->SR & ADC_SR_EOC)) {}
    unsigned adc = ADC1->DR;
    if (adc > 3720) return RELEASED;
    if (adc >= 1060 && adc <= 1600) return CENTER;
    if (adc >= 2900 && adc <= 3620) return UP;
    if (adc >= 450 && adc <= 1000) return DOWN;
    return OTHER;
}

static void press(enum key key) {
    if (key == UP) keeper.action = (keeper.action + 1) % ACTION_COUNT;
    if (key == DOWN) keeper.fish = (keeper.fish + 1) % tank.n_fish;
    if (key != CENTER) return;
    float x = tank.fish[keeper.fish].x;
    switch (keeper.action) {
        case FEED: tank_feed(&tank, x, 3); break;
        case VISIT: break;
        case WIPE:
        case TRIM:
            keeper.sweep = 1;
            keeper.sweep_y = keeper.action == TRIM ? TANK_BOT * 0.77f : tank.fish[keeper.fish].y;
            keeper.sweeping = true;
            tank_set_tool(&tank, keeper.action == TRIM ? TOOL_SCISSORS : TOOL_SPONGE);
            break;
        case LIGHT: tank_toggle_light(&tank); break;
        default: break;
    }
}

static void console_input(unsigned *visit_ms) {
    static char command[12];
    static unsigned count;
    int c;
    while ((c = console_byte()) >= 0) {
        if (c != '\r' && c != '\n') {
            if (count < sizeof command) command[count++] = (char)c;
            continue;
        }
        if (count && count < sizeof command) {
            command[count] = 0;
            enum key key = !strcmp(command, "UP") ? UP : !strcmp(command, "DOWN") ? DOWN :
                           !strcmp(command, "PRESS") ? CENTER : OTHER;
            if (key != OTHER) {
                tank_handled(&tank);
                press(key);
                if (key == CENTER && keeper.action == VISIT) *visit_ms = 4500;
                char msg[72];
                int pellets = 0;
                for (int i = 0; i < MAX_FOOD; ++i) pellets += tank.food[i].alive;
                snprintf(msg, sizeof msg, "INPUT %s mode=%d fish=%d pellets=%d", command,
                         (int)keeper.action, keeper.fish, pellets);
                log_line(msg);
            } else if (!strcmp(command, "SAVE")) {
                if (!progression_save(&tank)) log_line("TANK SAVE UNAVAILABLE");
            }
        }
        count = 0;
    }
}

static void aquarium(void *arg) {
    (void)arg;
    lcd_board_start();
    tank_init(&tank, random_word());
    progression_boot(&tank);
    if (progression_setup_pending()) progression_setup_done(&tank);
    log_line(storage_available() ? "POCKET TANK READY / UFS" : "POCKET TANK READY / RAM");
    uint32_t last = now_ms(), report = last, frames = 0, changed_at = last;
    enum key candidate = RELEASED, stable = RELEASED;
    bool armed = true, first = true;
    unsigned visit_ms = 0;
    for (;;) {
        uint32_t now = now_ms(), elapsed = now - last;
        last = now;
        float dt = (elapsed > 200 ? 200 : elapsed) / 1000.0f;
        enum key key = read_key();
        if (key != candidate) { candidate = key; changed_at = now; }
        if (candidate != stable && now-changed_at >= 30) {
            stable = candidate;
            if (stable == RELEASED) armed = true;
            else if (armed) { tank_handled(&tank); press(stable); armed = false; }
        }
        visit_ms = visit_ms > elapsed ? visit_ms-elapsed : 0;
        console_input(&visit_ms);
        if ((stable == CENTER || visit_ms) && keeper.action == VISIT)
            tank_touch_hold(&tank, TANK_W*0.5f, TANK_BOT*0.42f);
        if (keeper.sweeping) {
            tank_touch_drag(&tank, keeper.sweep, keeper.sweep_y);
            keeper.sweep += dt*260;
            if (keeper.sweep >= TANK_W) {
                keeper.sweeping = false;
                tank_set_tool(&tank, TOOL_HAND);
            }
        }
        tank_tick(&tank, dt, tiny_advisor);
        progression_tick(&tank, dt);
        if (progression_newborn() >= 0) progression_newborn_done(&tank);
        scene_draw(pixels, &tank, &keeper, storage_available());
        refresh(first);
        first = false;
        ++frames;
        if (now-report >= 5000) {
            char msg[112];
            snprintf(msg, sizeof msg, "TANK fish=%d frames=%lu ms=%lu decisions=%lu goal=%s meals=%d",
                     tank.n_fish, (unsigned long)frames, (unsigned long)(now-report),
                     (unsigned long)tank.advisor_asks, GOAL_NAMES[tank.fish[keeper.fish].goal.id], tank.player_feedings);
            log_line(msg);
            report = now;
            frames = 0;
        }
        unsigned used = now_ms() - now;
        pause_ms(used < 40 ? 40-used : 1);
    }
}

int main(void) {
    hw_init();
    configASSERT(xTaskCreate(aquarium, "tank", 2304, NULL, 2, NULL) == pdPASS);
    vTaskStartScheduler();
    for (;;) {}
}
