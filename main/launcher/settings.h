#pragma once

#include "apps/app_base.h"
#include "apps/home/home_layout.h"
#include "apps/xiaozhi/xiaozhi_avatar.h"
#include "launcher/launcher_style.h"

#ifdef __cplusplus
extern "C" {
#endif

// NVS 初始化后、Launcher 创建前调用，恢复整机设置并立即应用。
void settings_bootstrap(void);
void settings_tick(void);

typedef struct {
    uint8_t volume;
    uint8_t brightness;
    uint16_t screen_timeout;
    uint8_t theme;
    uint8_t home_layout;
    uint8_t launcher_style;
    uint8_t xiaozhi_avatar;
    bool late_zi;
    bool key_sound;
} settings_snapshot_t;

// Phone settings: read every user-visible system preference at once.
void settings_get_snapshot(settings_snapshot_t *out);
bool settings_snapshot_valid(const settings_snapshot_t *in);
// Persist first; a failed or invalid write leaves all live settings unchanged.
bool settings_save_snapshot(const settings_snapshot_t *in);

// Shared by Settings and app volume keys; applies and persists only volume.
void settings_set_volume(uint8_t percent);
// Input-task APIs: persist first; failure leaves the applied setting unchanged.
bool settings_save_volume(uint8_t percent);
bool settings_save_brightness(uint8_t percent);
uint8_t settings_get_volume(void);
uint8_t settings_get_brightness(void);
bool settings_get_late_zi(void);
home_layout_t settings_get_home_layout(void);
launcher_style_t settings_get_launcher_style(void);
xiaozhi_avatar_t settings_get_xiaozhi_avatar(void);

extern const passport_app_t g_settings_app;

#ifdef __cplusplus
}
#endif
