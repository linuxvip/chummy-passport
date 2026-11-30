#include "launcher/sleep_timer.h"

#include "app_fonts.h"
#include "bsp_audio.h"
#include "bsp_battery.h"
#include "bsp_display.h"
#include "launcher/app_registry.h"
#include "launcher/power.h"
#include "launcher/system_overlay.h"
#include "ui_pixel.h"
#include "wifi_manager.h"

#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lvgl.h"

#include <algorithm>
#include <atomic>
#include <cstdio>

namespace sleep_timer {
namespace {

constexpr char kTag[] = "sleep_timer";
constexpr uint16_t kDurations[] = {15, 30, 45, 60, 90};
constexpr int kActionCount = 3;
constexpr int kCancelAction = 3;
constexpr int64_t kShutdownSwitchTimeoutUs = 12LL * 1000000LL;
constexpr int64_t kShutdownSwitchRetryUs = 500LL * 1000LL;

esp_timer_handle_t s_timer;
TaskHandle_t s_worker;
std::atomic<bool> s_active{false};
std::atomic<uint32_t> s_generation{0};
std::atomic<uint32_t> s_fired_generation{0};
std::atomic<int64_t> s_deadline_us{0};
std::atomic<uint16_t> s_minutes{0};
std::atomic<sleep_timer_action_t> s_action{SLEEP_TIMER_POWER_OFF};

lv_obj_t *s_ui;
lv_obj_t *s_heading;
lv_obj_t *s_value;
lv_obj_t *s_progress_fill;
lv_obj_t *s_duration_box[5];
lv_obj_t *s_duration_label[5];
lv_obj_t *s_action_box[4];
lv_obj_t *s_action_label[4];
lv_obj_t *s_footer_action;
lv_obj_t *s_footer_nav;
ui_pixel_battery_t s_battery{};
lv_obj_t *s_wifi_bars[3]{};
int s_duration_index = 1;
int s_action_index = 1;
bool s_action_focus;

lv_obj_t *block(lv_obj_t *parent, int x, int y, int w, int h,
                uint32_t color, bool border = false) {
    lv_obj_t *obj = lv_obj_create(parent);
    lv_obj_remove_flag(obj, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_pos(obj, x, y);
    lv_obj_set_size(obj, w, h);
    lv_obj_set_style_radius(obj, 0, 0);
    lv_obj_set_style_pad_all(obj, 0, 0);
    lv_obj_set_style_bg_color(obj, lv_color_hex(color), 0);
    lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(obj, border ? 1 : 0, 0);
    lv_obj_set_style_border_color(obj, lv_color_hex(UI_BORDER), 0);
    return obj;
}

lv_obj_t *label(lv_obj_t *parent, const char *text, int x, int y, int w,
                int h, const lv_font_t *font, uint32_t color,
                lv_text_align_t align = LV_TEXT_ALIGN_LEFT) {
    lv_obj_t *obj = ui_pixel_label(parent, text, font, color);
    lv_obj_set_pos(obj, x, y);
    lv_obj_set_size(obj, w, h);
    lv_obj_set_style_text_align(obj, align, 0);
    lv_label_set_long_mode(obj, LV_LABEL_LONG_MODE_DOTS);
    return obj;
}

const char *action_short(sleep_timer_action_t action) {
    switch (action) {
        case SLEEP_TIMER_SCREEN_OFF: return "熄屏";
        case SLEEP_TIMER_RESTART: return "重启";
        default: return "关机";
    }
}

const char *action_warning(sleep_timer_action_t action) {
    switch (action) {
        case SLEEP_TIMER_SCREEN_OFF: return "熄屏后提醒仍会响";
        case SLEEP_TIMER_RESTART: return "重启后会回到首页";
        default: return "关机后提醒不会响";
    }
}

void timer_callback(void *) {
    s_fired_generation.store(s_generation.load(std::memory_order_acquire),
                             std::memory_order_release);
    if (s_worker) xTaskNotifyGive(s_worker);
}

bool retire_foreground_app() {
    if (!app_registry_switch_pending() &&
        app_registry_get_active() == APP_ID_LAUNCHER) {
        return true;
    }

    const int64_t deadline = esp_timer_get_time() + kShutdownSwitchTimeoutUs;
    while (true) {
        // The input task owns the full-size stack used by stop/start hooks.
        // Retry only the lightweight request; the worker never performs the
        // deep app switch itself.
        app_registry_request_switch(APP_ID_LAUNCHER);
        if (!app_registry_switch_pending() &&
            app_registry_get_active() == APP_ID_LAUNCHER) {
            ESP_LOGI(kTag, "Foreground app retired before shutdown");
            return true;
        }

        const int64_t retry_at = esp_timer_get_time() + kShutdownSwitchRetryUs;
        while (esp_timer_get_time() < retry_at && esp_timer_get_time() < deadline) {
            if (!app_registry_switch_pending() &&
                app_registry_get_active() == APP_ID_LAUNCHER) {
                ESP_LOGI(kTag, "Foreground app retired before shutdown");
                return true;
            }
            vTaskDelay(pdMS_TO_TICKS(50));
        }
        if (esp_timer_get_time() >= deadline) break;
    }
    ESP_LOGW(kTag, "Foreground app teardown timed out; continuing shutdown");
    return false;
}

void worker_task(void *) {
    while (true) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        const uint32_t fired = s_fired_generation.load(std::memory_order_acquire);
        if (!fired || fired != s_generation.load(std::memory_order_acquire) ||
            !s_active.exchange(false, std::memory_order_acq_rel)) {
            continue;
        }
        const sleep_timer_action_t action =
            s_action.load(std::memory_order_acquire);
        s_deadline_us.store(0, std::memory_order_release);
        ESP_LOGI(kTag, "Expired: action=%s", sleep_timer_action_name(action));

        // Silence immediately, then let the foreground app close HTTP, TLS,
        // decoder and audio resources before blanking or restarting the device.
        const uint8_t previous_volume = bsp_audio_get_master_volume();
        bsp_audio_set_master_volume(0);
        const bool retired = retire_foreground_app();

        if (action == SLEEP_TIMER_SCREEN_OFF) {
            // Screen-off keeps the device running. Restore the user's volume
            // only after playback has really closed; a timed-out teardown
            // stays muted so the media cannot wake the room later.
            if (retired) bsp_audio_set_master_volume(previous_volume);
            app_registry_screen_off_now();
        } else if (action == SLEEP_TIMER_RESTART) {
            esp_restart();
        } else {
            power_off(nullptr);
        }
    }
}

void refresh_ui() {
    if (!s_ui) return;
    const uint16_t minutes = kDurations[s_duration_index];
    char number[8];
    std::snprintf(number, sizeof(number), "%u", static_cast<unsigned>(minutes));
    ui_pixel_label_set_text(s_value, number);
    lv_obj_set_width(s_progress_fill, 216 * minutes / 90);

    for (int i = 0; i < 5; ++i) {
        const bool selected = i == s_duration_index;
        ui_pixel_bg_color(s_duration_box[i],
                          selected ? UI_ACCENT : UI_SURFACE);
        ui_pixel_text_color(s_duration_label[i],
                            selected ? UI_ON_ACCENT : UI_TEXT_DIM);
        lv_obj_set_style_border_color(s_duration_box[i],
                                      lv_color_hex(UI_ACCENT), 0);
        lv_obj_set_style_border_width(
            s_duration_box[i],
            selected && s_action_focus ? 2 : 1, 0);
    }

    const int actions = sleep_timer_active() ? 4 : kActionCount;
    for (int i = 0; i < 4; ++i) {
        const bool visible = i < actions;
        lv_obj_set_flag(s_action_box[i], LV_OBJ_FLAG_HIDDEN, !visible);
        if (!visible) continue;
        const bool selected = s_action_focus && i == s_action_index;
        ui_pixel_bg_color(s_action_box[i],
                          selected ? UI_SURFACE_ALT : UI_SURFACE);
        ui_pixel_text_color(s_action_label[i],
                            selected ? UI_TEXT : UI_TEXT_DIM);
        lv_obj_set_style_border_color(s_action_box[i],
                                      lv_color_hex(UI_ACCENT), 0);
        lv_obj_set_style_border_width(s_action_box[i], selected ? 1 : 0, 0);
    }

    if (sleep_timer_active()) {
        const uint32_t remaining = sleep_timer_remaining_seconds();
        char heading[64];
        std::snprintf(heading, sizeof(heading), "当前剩余 %02u:%02u",
                      static_cast<unsigned>(remaining / 60),
                      static_cast<unsigned>(remaining % 60));
        ui_pixel_label_set_text(s_heading, heading);
    } else {
        ui_pixel_label_set_text(s_heading, "本次开机有效");
    }

    if (!s_action_focus) {
        ui_pixel_label_set_text(s_footer_action, "上下调时长 · 确定下一步");
        ui_pixel_label_set_text(s_footer_nav, "长按确定返回");
    } else if (s_action_index == kCancelAction && sleep_timer_active()) {
        ui_pixel_label_set_text(s_footer_action, "取消当前睡前定时");
        ui_pixel_label_set_text(s_footer_nav, "确定取消 · 长按返回");
    } else {
        ui_pixel_label_set_text(
            s_footer_action,
            action_warning(static_cast<sleep_timer_action_t>(s_action_index)));
        ui_pixel_label_set_text(s_footer_nav, "选动作 确定开始 长按返回");
    }
}

void create_ui() {
    s_ui = lv_obj_create(nullptr);
    ui_pixel_background(s_ui);
    lv_obj_t *top = ui_pixel_top_bar(s_ui);
    ui_pixel_wifi_bars_create(top, UI_STATUS_WIFI_X, 18, s_wifi_bars);
    lv_obj_t *title = ui_pixel_label(top, "睡眠定时", &buddy_font_16, UI_TEXT);
    lv_obj_align(title, LV_ALIGN_LEFT_MID, 42, 0);
    s_battery = ui_pixel_battery_create(top, UI_STATUS_BATTERY_X, 6,
                                        UI_TEXT, &lv_font_montserrat_14);

    s_heading = label(s_ui, "", 12, 31, 216, 18,
                      &buddy_font_16, UI_TEXT_DIM);
    lv_obj_t *hero = block(s_ui, 12, 53, 216, 62, UI_SURFACE, true);
    (void)hero;
    s_value = label(s_ui, "30", 20, 58, 90, 48,
                    &ui_digits_32, UI_ACCENT);
    label(s_ui, "分钟后", 142, 79, 76, 24,
          &buddy_font_16, UI_TEXT, LV_TEXT_ALIGN_RIGHT);
    lv_obj_t *rail = block(s_ui, 12, 119, 216, 3, UI_SURFACE_ALT);
    (void)rail;
    s_progress_fill = block(s_ui, 12, 119, 72, 3, UI_ACCENT);

    for (int i = 0; i < 5; ++i) {
        const int x = 12 + i * 44;
        s_duration_box[i] = block(s_ui, x, 128, 40, 27, UI_SURFACE, true);
        char text[8];
        std::snprintf(text, sizeof(text), "%u", kDurations[i]);
        s_duration_label[i] = label(s_duration_box[i], text, 0, 3, 40, 21,
                                    &buddy_font_16, UI_TEXT_DIM,
                                    LV_TEXT_ALIGN_CENTER);
    }

    label(s_ui, "到点后", 12, 163, 216, 16,
          &buddy_font_16, UI_TEXT_DIM);
    static const char *const kActionNames[] = {
        "停止播放并熄屏", "停止播放并关机", "停止播放并重启", "取消当前定时",
    };
    for (int i = 0; i < 4; ++i) {
        s_action_box[i] = block(s_ui, 12, 181 + i * 22, 216, 20,
                                UI_SURFACE, true);
        s_action_label[i] = label(s_action_box[i], kActionNames[i],
                                  8, 0, 200, 18, &buddy_font_16,
                                  UI_TEXT_DIM);
    }

    block(s_ui, 12, 272, 216, 1, UI_BORDER);
    s_footer_action = label(s_ui, "", 12, 276, 216, 20,
                            &buddy_font_16, UI_TEXT, LV_TEXT_ALIGN_CENTER);
    s_footer_nav = label(s_ui, "", 12, 298, 216, 20,
                         &buddy_font_16, UI_TEXT_DIM, LV_TEXT_ALIGN_CENTER);
}

void close_locked() {
    if (s_ui) lv_obj_delete(s_ui);
    s_ui = nullptr;
    s_heading = s_value = s_progress_fill = nullptr;
    s_footer_action = s_footer_nav = nullptr;
    for (auto &box : s_duration_box) box = nullptr;
    for (auto &text : s_duration_label) text = nullptr;
    for (auto &box : s_action_box) box = nullptr;
    for (auto &text : s_action_label) text = nullptr;
    s_wifi_bars[0] = s_wifi_bars[1] = s_wifi_bars[2] = nullptr;
    s_battery = {};
}

void execute_choice(char *notice, size_t notice_size) {
    if (s_action_index == kCancelAction && sleep_timer_active()) {
        sleep_timer_cancel();
        std::snprintf(notice, notice_size, "睡前定时已取消");
        close_locked();
        return;
    }
    const auto action = static_cast<sleep_timer_action_t>(s_action_index);
    const uint16_t minutes = kDurations[s_duration_index];
    if (sleep_timer_set(minutes, action)) {
        std::snprintf(notice, notice_size, "睡眠定时已开启\n%u 分钟后%s",
                      static_cast<unsigned>(minutes), action_short(action));
        close_locked();
    }
}

}  // namespace

bool init() {
    if (s_timer && s_worker) return true;
    if (!s_worker &&
        xTaskCreate(worker_task, "sleep_timer", 3072, nullptr, 7, &s_worker) != pdPASS) {
        s_worker = nullptr;
        return false;
    }
    const esp_timer_create_args_t config = {
        .callback = timer_callback,
        .arg = nullptr,
        .dispatch_method = ESP_TIMER_TASK,
        .name = "sleep_timer",
        .skip_unhandled_events = true,
    };
    if (esp_timer_create(&config, &s_timer) != ESP_OK) {
        vTaskDelete(s_worker);
        s_worker = nullptr;
        s_timer = nullptr;
        return false;
    }
    return true;
}

bool set(uint16_t minutes, sleep_timer_action_t action) {
    if (!s_timer || !s_worker || minutes == 0 || minutes > 180 ||
        static_cast<unsigned>(action) > SLEEP_TIMER_RESTART) return false;
    esp_timer_stop(s_timer);
    const uint32_t generation =
        s_generation.fetch_add(1, std::memory_order_acq_rel) + 1;
    s_minutes.store(minutes, std::memory_order_release);
    s_action.store(action, std::memory_order_release);
    const int64_t deadline =
        esp_timer_get_time() + static_cast<int64_t>(minutes) * 60LL * 1000000LL;
    s_deadline_us.store(deadline, std::memory_order_release);
    s_active.store(true, std::memory_order_release);
    if (esp_timer_start_once(s_timer,
                             static_cast<uint64_t>(minutes) * 60ULL * 1000000ULL) != ESP_OK) {
        s_active.store(false, std::memory_order_release);
        s_deadline_us.store(0, std::memory_order_release);
        s_generation.fetch_add(1, std::memory_order_acq_rel);
        return false;
    }
    ESP_LOGI(kTag, "Armed: %u min, action=%s, generation=%u",
             static_cast<unsigned>(minutes), sleep_timer_action_name(action),
             static_cast<unsigned>(generation));
    return true;
}

void cancel() {
    s_generation.fetch_add(1, std::memory_order_acq_rel);
    s_active.store(false, std::memory_order_release);
    s_deadline_us.store(0, std::memory_order_release);
    if (s_timer) esp_timer_stop(s_timer);
    ESP_LOGI(kTag, "Cancelled");
}

bool active() {
    return s_active.load(std::memory_order_acquire);
}

uint32_t remaining_seconds() {
    if (!active()) return 0;
    const int64_t deadline = s_deadline_us.load(std::memory_order_acquire);
    const int64_t remaining = deadline - esp_timer_get_time();
    if (remaining <= 0) return 0;
    return static_cast<uint32_t>((remaining + 999999LL) / 1000000LL);
}

uint16_t minutes() {
    return s_minutes.load(std::memory_order_acquire);
}

sleep_timer_action_t action() {
    return s_action.load(std::memory_order_acquire);
}

const char *action_name(sleep_timer_action_t value) {
    switch (value) {
        case SLEEP_TIMER_SCREEN_OFF: return "熄屏";
        case SLEEP_TIMER_RESTART: return "重启";
        default: return "关机";
    }
}

void ui_open() {
    if (!bsp_lvgl_lock(500)) return;
    if (s_ui) {
        refresh_ui();
        lv_screen_load(s_ui);
        bsp_lvgl_unlock();
        return;
    }
    const uint16_t current = minutes();
    s_duration_index = 1;
    for (int i = 0; i < 5; ++i)
        if (kDurations[i] == current) s_duration_index = i;
    s_action_index = active() ? static_cast<int>(action()) : 1;
    s_action_focus = false;
    create_ui();
    ui_pixel_battery_set(&s_battery, bsp_battery_soc());
    const bool connected = WifiManager::GetInstance().IsConnected();
    const int rssi = connected ? WifiManager::GetInstance().GetRssi() : -127;
    ui_pixel_wifi_bars_set(s_wifi_bars,
        connected ? (rssi >= -60 ? 3 : rssi >= -75 ? 2 : 1) : 0,
        connected ? UI_TEXT : UI_TEXT_DIM);
    refresh_ui();
    lv_screen_load(s_ui);
    bsp_lvgl_unlock();
}

void ui_close() {
    if (!bsp_lvgl_lock(500)) return;
    close_locked();
    bsp_lvgl_unlock();
}

bool ui_active() {
    return s_ui != nullptr;
}

void ui_on_key(uint8_t button, app_btn_event_t event) {
    if (event != BTN_EVT_CLICK || !bsp_lvgl_lock(500)) return;
    if (!s_ui) {
        bsp_lvgl_unlock();
        return;
    }
    char notice[64]{};
    if (button == BSP_BTN_UP || button == BSP_BTN_DOWN) {
        const int direction = button == BSP_BTN_UP ? -1 : 1;
        if (!s_action_focus) {
            s_duration_index =
                (s_duration_index + 5 + direction) % 5;
        } else {
            const int count = active() ? 4 : kActionCount;
            s_action_index = (s_action_index + count + direction) % count;
        }
        refresh_ui();
    } else if (button == BSP_BTN_OK) {
        if (!s_action_focus) {
            s_action_focus = true;
            refresh_ui();
        } else {
            execute_choice(notice, sizeof(notice));
        }
    }
    bsp_lvgl_unlock();
    if (notice[0]) system_overlay_show(notice, 1600);
}

void ui_back() {
    if (!bsp_lvgl_lock(500)) return;
    if (!s_ui) {
        bsp_lvgl_unlock();
        return;
    }
    if (s_action_focus) {
        s_action_focus = false;
        refresh_ui();
        bsp_lvgl_unlock();
        return;
    }
    close_locked();
    bsp_lvgl_unlock();
}

}  // namespace sleep_timer

extern "C" bool sleep_timer_init(void) {
    return sleep_timer::init();
}
extern "C" bool sleep_timer_set(uint16_t minutes, sleep_timer_action_t action) {
    return sleep_timer::set(minutes, action);
}
extern "C" void sleep_timer_cancel(void) { sleep_timer::cancel(); }
extern "C" bool sleep_timer_active(void) { return sleep_timer::active(); }
extern "C" uint32_t sleep_timer_remaining_seconds(void) {
    return sleep_timer::remaining_seconds();
}
extern "C" uint16_t sleep_timer_minutes(void) { return sleep_timer::minutes(); }
extern "C" sleep_timer_action_t sleep_timer_action(void) {
    return sleep_timer::action();
}
extern "C" const char *sleep_timer_action_name(sleep_timer_action_t action) {
    return sleep_timer::action_name(action);
}
extern "C" void sleep_timer_ui_open(void) { sleep_timer::ui_open(); }
extern "C" void sleep_timer_ui_close(void) { sleep_timer::ui_close(); }
extern "C" bool sleep_timer_ui_active(void) {
    return sleep_timer::ui_active();
}
extern "C" void sleep_timer_ui_on_key(uint8_t button, app_btn_event_t event) {
    sleep_timer::ui_on_key(button, event);
}
extern "C" void sleep_timer_ui_back(void) { sleep_timer::ui_back(); }
