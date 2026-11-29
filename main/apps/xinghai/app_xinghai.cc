#include "apps/app_base.h"
#include "apps/xinghai/xinghai_core.h"

#include "app_fonts.h"
#include "bsp_battery.h"
#include "bsp_display.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "launcher/app_registry.h"
#include "ui_pixel.h"
#include "wifi_manager.h"

#include <cstdio>
#include <cstring>

#include "nvs.h"

namespace xinghai {
namespace {

constexpr char kTag[] = "xinghai";
constexpr int kTimerPlayingMs = 40;
constexpr int kTimerIdleMs = 250;
constexpr int kCourtX = 12;
constexpr int kCourtY = 82;
constexpr int kCourtW = 216;
constexpr int kCourtH = 170;
constexpr int kPaddleW = 7;
constexpr int kPlayerPaddleH = 38;
constexpr int kRivalPaddleH = 34;
constexpr int kBallSize = 12;
constexpr int kStatusMs = 5000;

lv_obj_t *s_screen;
lv_obj_t *s_court;
lv_obj_t *s_player_paddle;
lv_obj_t *s_rival_paddle;
lv_obj_t *s_star;
lv_obj_t *s_trail[2];
lv_obj_t *s_player_score;
lv_obj_t *s_rival_score;
lv_obj_t *s_player_name;
lv_obj_t *s_rival_name;
lv_obj_t *s_goal;
lv_obj_t *s_rally;
lv_obj_t *s_speed;
lv_obj_t *s_action;
lv_obj_t *s_exit_hint;
lv_obj_t *s_overlay;
lv_obj_t *s_overlay_title;
lv_obj_t *s_overlay_detail;
lv_obj_t *s_overlay_action;
lv_obj_t *s_wifi_bars[3];
ui_pixel_battery_t s_battery{};
lv_timer_t *s_timer;
xh_game_t s_game{};
xh_phase_t s_shown_phase = XH_PHASE_READY;
uint16_t s_best_rally;
int s_player_score_cache = -1;
int s_rival_score_cache = -1;
int s_rally_cache = -1;
int s_speed_cache = -1;
int s_timer_period;
int64_t s_last_tick_us;
int64_t s_last_status_us;
bool s_player_pressed;

lv_obj_t *block(lv_obj_t *parent, int x, int y, int w, int h,
                uint32_t color) {
    lv_obj_t *obj = lv_obj_create(parent);
    if (!obj) return nullptr;
    lv_obj_remove_flag(obj, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_pos(obj, x, y);
    lv_obj_set_size(obj, w, h);
    lv_obj_set_style_radius(obj, 0, 0);
    lv_obj_set_style_border_width(obj, 0, 0);
    lv_obj_set_style_pad_all(obj, 0, 0);
    lv_obj_set_style_bg_color(obj, lv_color_hex(color), 0);
    lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, 0);
    return obj;
}

lv_obj_t *text(lv_obj_t *parent, const char *value, int x, int y, int w,
               int h, const lv_font_t *font, uint32_t color,
               lv_text_align_t align = LV_TEXT_ALIGN_LEFT) {
    lv_obj_t *label = ui_pixel_label(parent, value, font, color);
    if (!label) return nullptr;
    lv_obj_set_pos(label, x, y);
    lv_obj_set_size(label, w, h);
    lv_obj_set_style_text_align(label, align, 0);
    lv_label_set_long_mode(label, LV_LABEL_LONG_MODE_DOTS);
    return label;
}

void draw_court(lv_event_t *event) {
    lv_obj_t *court = static_cast<lv_obj_t *>(lv_event_get_target(event));
    lv_layer_t *layer = lv_event_get_layer(event);
    lv_area_t area;
    lv_obj_get_coords(court, &area);

    lv_draw_line_dsc_t line;
    lv_draw_line_dsc_init(&line);
    line.color = lv_color_hex(UI_BORDER);
    line.opa = LV_OPA_50;
    line.width = 1;

    const int center_x = area.x1 + kCourtW / 2;
    for (int y = area.y1 + 7; y < area.y2 - 6; y += 14) {
        line.p1.x = center_x;
        line.p1.y = y;
        line.p2.x = center_x;
        line.p2.y = y + 6;
        lv_draw_line(layer, &line);
    }
}

void draw_star(lv_event_t *event) {
    lv_obj_t *star = static_cast<lv_obj_t *>(lv_event_get_target(event));
    lv_layer_t *layer = lv_event_get_layer(event);
    lv_area_t area;
    lv_obj_get_coords(star, &area);
    const int cx = (area.x1 + area.x2) / 2;
    const int cy = (area.y1 + area.y2) / 2;

    lv_draw_line_dsc_t line;
    lv_draw_line_dsc_init(&line);
    line.color = lv_color_hex(UI_TEXT);
    line.opa = LV_OPA_COVER;
    line.width = 2;
    line.p1.x = cx - 5;
    line.p1.y = cy;
    line.p2.x = cx + 5;
    line.p2.y = cy;
    lv_draw_line(layer, &line);
    line.p1.x = cx;
    line.p1.y = cy - 5;
    line.p2.x = cx;
    line.p2.y = cy + 5;
    lv_draw_line(layer, &line);
}

int rounded(float value) {
    return static_cast<int>(value + 0.5f);
}

void position_object(lv_obj_t *obj, float x, float y) {
    if (obj) lv_obj_set_pos(obj, rounded(x), rounded(y));
}

void update_wifi() {
    const bool connected = WifiManager::GetInstance().IsConnected();
    int bars = 0;
    uint32_t color = UI_TEXT_DIM;
    if (connected) {
        const int rssi = WifiManager::GetInstance().GetRssi();
        bars = rssi >= -60 ? 3 : rssi >= -75 ? 2 : 1;
        color = UI_TEXT;
    }
    ui_pixel_wifi_bars_set(s_wifi_bars, bars, color);
}

void set_cached_text(lv_obj_t *label, int *cache, int value,
                     const char *prefix = nullptr,
                     const char *suffix = nullptr) {
    if (!label || *cache == value) return;
    *cache = value;
    char text_value[24];
    if (prefix || suffix) {
        std::snprintf(text_value, sizeof(text_value), "%s%d%s",
                      prefix ? prefix : "", value, suffix ? suffix : "");
        ui_pixel_label_set_text(label, text_value);
    } else {
        std::snprintf(text_value, sizeof(text_value), "%d", value);
        ui_pixel_label_set_text(label, text_value);
    }
}

void format_time(uint32_t total_ms, char out[16]) {
    const uint32_t seconds = total_ms / 1000;
    std::snprintf(out, 16, "%02u:%02u",
                  static_cast<unsigned>(seconds / 60),
                  static_cast<unsigned>(seconds % 60));
}

void set_overlay_text(const char *title, const char *detail,
                      const char *action, uint32_t border) {
    ui_pixel_label_set_text(s_overlay_title, title);
    ui_pixel_label_set_text(s_overlay_detail, detail);
    ui_pixel_label_set_text(s_overlay_action, action);
    lv_obj_set_style_border_color(s_overlay, lv_color_hex(border), 0);
}

void apply_phase() {
    const bool overlay = s_game.phase != XH_PHASE_PLAYING;
    lv_obj_set_flag(s_overlay, LV_OBJ_FLAG_HIDDEN, !overlay);
    lv_obj_set_flag(s_rally, LV_OBJ_FLAG_HIDDEN, overlay);
    lv_obj_set_flag(s_speed, LV_OBJ_FLAG_HIDDEN, overlay);
    const lv_opa_t score_opa = overlay ? LV_OPA_50 : LV_OPA_COVER;
    for (lv_obj_t *label : {s_player_score, s_rival_score,
                            s_player_name, s_rival_name, s_goal}) {
        lv_obj_set_style_opa(label, score_opa, 0);
    }

    if (s_game.phase == XH_PHASE_READY) {
        set_overlay_text("星海回击",
                         "先得 5 分\n上/下移动",
                         "确定开始", UI_ACCENT);
        ui_pixel_label_set_text(s_action, "确定开始");
    } else if (s_game.phase == XH_PHASE_PAUSED) {
        char detail[64];
        std::snprintf(detail, sizeof(detail), "比分 %u : %u\n连续回击 %u",
                      static_cast<unsigned>(s_game.player_score),
                      static_cast<unsigned>(s_game.rival_score),
                      static_cast<unsigned>(s_game.rally));
        set_overlay_text("暂停", detail, "确定继续", UI_ACCENT);
        ui_pixel_label_set_text(s_action, "确定继续");
    } else if (s_game.phase == XH_PHASE_GAME_OVER) {
        char detail[64];
        char time[16];
        format_time(s_game.elapsed_ms, time);
        std::snprintf(detail, sizeof(detail), "本局 %s\n最长回击 %u",
                      time, static_cast<unsigned>(s_game.longest_rally));
        set_overlay_text(
            s_game.player_score >= XH_WIN_SCORE ? "你赢了" : "潮汐赢了",
            detail, "确定再来", UI_WARNING);
        ui_pixel_label_set_text(s_action, "确定再来");
    } else {
        ui_pixel_label_set_text(s_action, "上/下移动　确定暂停");
    }
    s_shown_phase = s_game.phase;
}

void save_best_if_needed() {
    if (s_game.longest_rally <= s_best_rally) return;
    s_best_rally = s_game.longest_rally;
    nvs_handle_t handle;
    if (nvs_open("xinghai", NVS_READWRITE, &handle) != ESP_OK) return;
    if (nvs_set_u16(handle, "best", s_best_rally) == ESP_OK) nvs_commit(handle);
    nvs_close(handle);
}

void load_best() {
    s_best_rally = 0;
    nvs_handle_t handle;
    if (nvs_open("xinghai", NVS_READONLY, &handle) != ESP_OK) return;
    uint16_t value = 0;
    if (nvs_get_u16(handle, "best", &value) == ESP_OK) s_best_rally = value;
    nvs_close(handle);
}

void refresh_visuals() {
    if (!s_screen) return;
    position_object(s_player_paddle, XH_PLAYER_X, s_game.player_y);
    position_object(s_rival_paddle, XH_RIVAL_X, s_game.rival_y);
    position_object(s_star, s_game.ball_x, s_game.ball_y);
    const float trail_dx = s_game.vx >= 0 ? -10.0f : 10.0f;
    const float trail_dy = s_game.vy >= 0 ? -5.0f : 5.0f;
    position_object(s_trail[0], s_game.ball_x + trail_dx,
                    s_game.ball_y + trail_dy);
    position_object(s_trail[1], s_game.ball_x + trail_dx * 1.8f,
                    s_game.ball_y + trail_dy * 1.7f);

    set_cached_text(s_player_score, &s_player_score_cache,
                    s_game.player_score);
    set_cached_text(s_rival_score, &s_rival_score_cache,
                    s_game.rival_score);
    set_cached_text(s_rally, &s_rally_cache, s_game.rally,
                    "连续回击 ", nullptr);
    const int speed_tenths = rounded(s_game.speed_scale * 10.0f);
    if (speed_tenths != s_speed_cache) {
        s_speed_cache = speed_tenths;
        char speed[32];
        std::snprintf(speed, sizeof(speed), "航速 %d.%d×",
                      speed_tenths / 10, speed_tenths % 10);
        ui_pixel_label_set_text(s_speed, speed);
    }
    if (s_shown_phase != s_game.phase) {
        apply_phase();
        if (s_game.phase == XH_PHASE_GAME_OVER) save_best_if_needed();
    }
    if (s_timer) {
        const int period = s_game.phase == XH_PHASE_PLAYING
            ? kTimerPlayingMs : kTimerIdleMs;
        if (period != s_timer_period) {
            s_timer_period = period;
            lv_timer_set_period(s_timer, period);
        }
    }
}

void build_ui() {
    s_screen = lv_obj_create(nullptr);
    ui_pixel_background(s_screen);

    lv_obj_t *top = ui_pixel_top_bar(s_screen);
    ui_pixel_wifi_bars_create(top, UI_STATUS_WIFI_X, 18, s_wifi_bars);
    lv_obj_t *title = ui_pixel_label(top, "星海回击", &buddy_font_16, UI_TEXT);
    lv_obj_align(title, LV_ALIGN_LEFT_MID, 42, 0);
    s_battery = ui_pixel_battery_create(top, UI_STATUS_BATTERY_X, 6,
                                        UI_TEXT, &lv_font_montserrat_14);

    s_player_name = text(s_screen, "你", 12, 55, 26, 20,
                         &buddy_font_16, UI_TEXT_DIM);
    s_player_score = text(s_screen, "0", 42, 35, 46, 36,
                          &ui_digits_32, UI_TEXT, LV_TEXT_ALIGN_CENTER);
    s_goal = text(s_screen, "先到5", 98, 49, 44, 20,
                  &buddy_font_16, UI_ACCENT, LV_TEXT_ALIGN_CENTER);
    s_rival_score = text(s_screen, "0", 152, 35, 46, 36,
                         &ui_digits_32, UI_TEXT, LV_TEXT_ALIGN_CENTER);
    s_rival_name = text(s_screen, "潮汐", 194, 55, 34, 20,
                        &buddy_font_16, UI_WARNING, LV_TEXT_ALIGN_RIGHT);

    s_court = block(s_screen, kCourtX, kCourtY, kCourtW, kCourtH, UI_SURFACE);
    lv_obj_set_style_border_width(s_court, 1, 0);
    lv_obj_set_style_border_color(s_court, lv_color_hex(UI_BORDER), 0);
    lv_obj_add_event_cb(s_court, draw_court, LV_EVENT_DRAW_MAIN, nullptr);

    s_player_paddle = block(s_court, 10, 64, kPaddleW, kPlayerPaddleH,
                            UI_SUCCESS);
    s_rival_paddle = block(s_court, 197, 68, kPaddleW, kRivalPaddleH,
                           UI_WARNING);
    for (lv_obj_t *&trail : s_trail) {
        trail = block(s_court, 100, 70, 4, 4, UI_TEXT_DIM);
        lv_obj_set_style_bg_opa(trail, trail == s_trail[0] ? 170 : 80, 0);
    }
    s_star = lv_obj_create(s_court);
    lv_obj_remove_style_all(s_star);
    lv_obj_remove_flag(s_star, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_pos(s_star, 100, 64);
    lv_obj_set_size(s_star, kBallSize, kBallSize);
    lv_obj_add_event_cb(s_star, draw_star, LV_EVENT_DRAW_MAIN, nullptr);

    s_rally = text(s_screen, "连续回击 0", 12, 256, 112, 20,
                   &buddy_font_16, UI_TEXT_DIM);
    s_speed = text(s_screen, "航速 1.0×", 126, 256, 102, 20,
                   &buddy_font_16, UI_TEXT, LV_TEXT_ALIGN_RIGHT);

    block(s_screen, 12, 272, 216, 1, UI_BORDER);
    s_action = text(s_screen, "", 12, 276, 216, 20,
                    &buddy_font_16, UI_TEXT, LV_TEXT_ALIGN_CENTER);
    s_exit_hint = text(s_screen, "长按确定返回", 12, 298, 216, 20,
                       &buddy_font_16, UI_TEXT_DIM, LV_TEXT_ALIGN_CENTER);

    s_overlay = block(s_screen, 28, 94, 184, 126, UI_SURFACE);
    lv_obj_set_style_border_width(s_overlay, 1, 0);
    lv_obj_set_style_border_color(s_overlay, lv_color_hex(UI_ACCENT), 0);
    s_overlay_title = text(s_overlay, "", 10, 10, 164, 24,
                           &launcher_title_20, UI_TEXT, LV_TEXT_ALIGN_CENTER);
    s_overlay_detail = text(s_overlay, "", 10, 43, 164, 42,
                            &buddy_font_16, UI_TEXT_DIM, LV_TEXT_ALIGN_CENTER);
    lv_label_set_long_mode(s_overlay_detail, LV_LABEL_LONG_MODE_WRAP);
    s_overlay_action = text(s_overlay, "", 10, 94, 164, 20,
                            &buddy_font_16, UI_ACCENT, LV_TEXT_ALIGN_CENTER);

    ui_pixel_battery_set(&s_battery, bsp_battery_soc());
    update_wifi();
    refresh_visuals();
    apply_phase();
    lv_screen_load(s_screen);
}

void tick(lv_timer_t *timer) {
    (void)timer;
    if (!s_screen) return;
    const int64_t now = esp_timer_get_time();
    if (!app_registry_screen_is_on()) {
        if (s_game.phase == XH_PHASE_PLAYING) {
            xh_pause(&s_game);
            refresh_visuals();
        }
        s_last_tick_us = now;
        return;
    }

    if (s_game.phase == XH_PHASE_PLAYING) {
        app_registry_keep_awake();
        const int64_t delta_us = now - s_last_tick_us;
        const uint32_t delta_ms = delta_us <= 0 ? 0
            : delta_us > 100000 ? 100
            : static_cast<uint32_t>(delta_us / 1000);
        xh_tick(&s_game, delta_ms);
    }
    s_last_tick_us = now;

    if (now - s_last_status_us >= (int64_t)kStatusMs * 1000) {
        s_last_status_us = now;
        ui_pixel_battery_set(&s_battery, bsp_battery_soc());
        update_wifi();
    }
    refresh_visuals();
}

void start() {
    if (!bsp_lvgl_lock(1000)) return;
    if (s_screen) {
        refresh_visuals();
        bsp_lvgl_unlock();
        return;
    }
    load_best();
    xh_reset(&s_game, static_cast<uint32_t>(esp_timer_get_time()));
    s_shown_phase = XH_PHASE_READY;
    s_player_score_cache = s_rival_score_cache = -1;
    s_rally_cache = s_speed_cache = -1;
    s_player_pressed = false;
    s_timer_period = kTimerIdleMs;
    s_last_tick_us = s_last_status_us = esp_timer_get_time();
    build_ui();
    s_timer = lv_timer_create(tick, kTimerIdleMs, nullptr);
    ESP_LOGI(kTag, "started; free=%u largest=%u best=%u",
             static_cast<unsigned>(esp_get_free_heap_size()),
             static_cast<unsigned>(heap_caps_get_largest_free_block(
                 MALLOC_CAP_INTERNAL)),
             static_cast<unsigned>(s_best_rally));
    bsp_lvgl_unlock();
}

void stop() {
    if (!bsp_lvgl_lock(-1)) return;
    if (s_timer) {
        lv_timer_delete(s_timer);
        s_timer = nullptr;
    }
    if (s_screen) {
        lv_obj_delete(s_screen);
        s_screen = nullptr;
    }
    s_court = s_player_paddle = s_rival_paddle = s_star = nullptr;
    s_player_score = s_rival_score = s_player_name = s_rival_name = s_goal = nullptr;
    s_rally = s_speed = s_action = s_exit_hint = nullptr;
    s_overlay = s_overlay_title = s_overlay_detail = s_overlay_action = nullptr;
    s_wifi_bars[0] = s_wifi_bars[1] = s_wifi_bars[2] = nullptr;
    s_trail[0] = s_trail[1] = nullptr;
    s_battery = {};
    s_player_pressed = false;
    ESP_LOGI(kTag, "stopped; free=%u largest=%u",
             static_cast<unsigned>(esp_get_free_heap_size()),
             static_cast<unsigned>(heap_caps_get_largest_free_block(
                 MALLOC_CAP_INTERNAL)));
    bsp_lvgl_unlock();
}

void on_key(uint8_t button, app_btn_event_t event, uint16_t) {
    if (!bsp_lvgl_lock(500)) return;
    if (!s_screen) {
        bsp_lvgl_unlock();
        return;
    }

    if (event == BTN_EVT_PRESS && (button == BSP_BTN_UP || button == BSP_BTN_DOWN)) {
        s_player_pressed = true;
        xh_set_player_direction(&s_game, button == BSP_BTN_UP ? -1 : 1);
    } else if (event == BTN_EVT_RELEASE &&
               (button == BSP_BTN_UP || button == BSP_BTN_DOWN)) {
        s_player_pressed = false;
        xh_set_player_direction(&s_game, 0);
    } else if (event == BTN_EVT_CLICK) {
        if (button == BSP_BTN_UP || button == BSP_BTN_DOWN) {
            if (!s_player_pressed) {
                xh_nudge_player(&s_game, button == BSP_BTN_UP ? -1 : 1);
            }
        } else if (button == BSP_BTN_OK) {
            if (s_game.phase == XH_PHASE_READY ||
                s_game.phase == XH_PHASE_GAME_OVER) {
                xh_start_match(&s_game,
                    static_cast<uint32_t>(esp_timer_get_time()));
                s_last_tick_us = esp_timer_get_time();
            } else {
                xh_toggle_pause(&s_game);
                xh_set_player_direction(&s_game, 0);
                s_player_pressed = false;
            }
        }
    }
    refresh_visuals();
    bsp_lvgl_unlock();
}

bool prepare_stop() {
    xh_set_player_direction(&s_game, 0);
    return true;
}

}  // namespace
}  // namespace xinghai

extern const passport_app_t g_xinghai_app = {
    .id = APP_ID_XINGHAI,
    .name = "星海回击",
    .en_name = "STAR RALLY",
    .desc = "上下移动挡板\n把星点打回潮汐",
    .tag = "离线小游戏",
    .theme_color = 0x8CF5A6,
    .init = nullptr,
    .start = xinghai::start,
    .stop = xinghai::stop,
    .on_key = xinghai::on_key,
    .prepare_stop = xinghai::prepare_stop,
};
