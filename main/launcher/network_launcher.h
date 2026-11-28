#pragma once

#include <stdint.h>

#include "apps/app_base.h"

#ifdef __cplusplus
extern "C" {
#endif

// The caller holds the LVGL lock for every function in this module.
void network_launcher_build(void);
void network_launcher_show(void);
void network_launcher_destroy(void);
void network_launcher_on_key(uint8_t btn, app_btn_event_t event);
void network_launcher_update_status(void);

#ifdef __cplusplus
}
#endif
