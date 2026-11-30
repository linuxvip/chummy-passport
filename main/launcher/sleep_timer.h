#pragma once

#include "apps/app_base.h"

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    SLEEP_TIMER_SCREEN_OFF = 0,
    SLEEP_TIMER_POWER_OFF,
    SLEEP_TIMER_RESTART,
} sleep_timer_action_t;

// Initializes one session-only timer and its shutdown worker.
bool sleep_timer_init(void);
bool sleep_timer_set(uint16_t minutes, sleep_timer_action_t action);
void sleep_timer_cancel(void);
bool sleep_timer_active(void);
uint32_t sleep_timer_remaining_seconds(void);
uint16_t sleep_timer_minutes(void);
sleep_timer_action_t sleep_timer_action(void);
const char *sleep_timer_action_name(sleep_timer_action_t action);

// Internal settings screen. It is not a launcher application.
void sleep_timer_ui_open(void);
void sleep_timer_ui_close(void);
bool sleep_timer_ui_active(void);
void sleep_timer_ui_on_key(uint8_t button, app_btn_event_t event);
// Back while choosing an action returns to duration; otherwise closes the page.
void sleep_timer_ui_back(void);

#ifdef __cplusplus
}
#endif
