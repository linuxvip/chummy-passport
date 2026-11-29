// Colour-icon launcher: a paginated 3x3 board with large icons and a compact
// status bar. Icons are drawn at native resolution with LVGL primitives, so
// no image decode or per-pixel work buffer is required.
#include "launcher/network_launcher.h"

#include "launcher/app_registry.h"
#include "apps/home/home_clock.h"
#include "bsp_battery.h"
#include "ui_pixel.h"
#include "wifi_manager.h"
#include "app_fonts.h"
#include "esp_log.h"
#include "lvgl.h"

#include <cstdio>

namespace {

constexpr const char *TAG = "launcher-icons";
constexpr int kColumns = 3;
constexpr int kRows = 3;
constexpr int kMaxTiles = kColumns * kRows;
constexpr int kPageSize = kMaxTiles;
constexpr int kEntryCount = 13;
constexpr int kPageCount = (kEntryCount + kPageSize - 1) / kPageSize;
constexpr int kTileW = 64;
constexpr int kTileH = 78;
constexpr int kColumnGap = 8;
constexpr int kRowGap = 3;
constexpr int kGridLeft = 16;
constexpr int kGridTop = 36;
constexpr int kIconSize = 56;
constexpr int kIconDesignSize = 44;
constexpr int kLabelY = 62;
constexpr int kPageDotY = 288;

constexpr passport_app_id_t kEntries[kEntryCount] = {
    APP_ID_XIAOZHI,
    APP_ID_NETEASE,
    APP_ID_RADIO,
    APP_ID_REMINDERS,
    APP_ID_LISTS,
    APP_ID_BAZI,
    APP_ID_LIUYAO,
    APP_ID_CALENDAR,
    APP_ID_XINGHAI,
    APP_ID_REMOTE,
    APP_ID_SETTINGS,
    APP_ID_HOME,
    APP_ID_WIFI,
};

struct Palette {
    uint32_t top;
    uint32_t bottom;
    uint32_t ink;
    uint32_t accent;
};

struct Tile {
    lv_obj_t *box = nullptr;
    lv_obj_t *icon = nullptr;
    lv_obj_t *label = nullptr;
    passport_app_id_t id = APP_ID_COUNT;
    bool selected = false;
};

lv_obj_t *s_screen;
lv_obj_t *s_clock;
Tile s_tile[kMaxTiles];
lv_obj_t *s_page_dots[kPageCount];
lv_obj_t *s_wifi_bars[3];
ui_pixel_battery_t s_battery{};
size_t s_selected;
bool s_opening;
passport_app_id_t s_entry_app = APP_ID_COUNT;

Palette palette_for(passport_app_id_t id) {
    switch (id) {
        case APP_ID_XIAOZHI: return {0x22666F, 0x124950, 0xEFFFFF, 0x38E8E1};
        case APP_ID_NETEASE: return {0x8C3449, 0x612031, 0xFFF3F5, 0xFF7887};
        case APP_ID_RADIO: return {0x806019, 0x563A0B, 0xFFF8E7, 0xFFC45A};
        case APP_ID_REMINDERS: return {0x77601B, 0x4E3C0D, 0xFFF9D8, 0xF3D86B};
        case APP_ID_LISTS: return {0x2D714A, 0x19442C, 0xF1FFF6, 0x73DF97};
        case APP_ID_BAZI: return {0x854039, 0x5C2823, 0xFFF1ED, 0xF17D66};
        case APP_ID_LIUYAO: return {0x277172, 0x15494B, 0xEBFFFD, 0x39C7C3};
        case APP_ID_CALENDAR: return {0x316C98, 0x1D405D, 0xF3F9FF, 0x7DBCF6};
        case APP_ID_XINGHAI: return {0x2D714A, 0x123B26, 0xF3FFF7, 0x8CF5A6};
        case APP_ID_REMOTE: return {0x2C7062, 0x194840, 0xEFFFFA, 0x69E5C1};
        case APP_ID_SETTINGS: return {0x536168, 0x313C42, 0xF5F7F5, 0xB0C2CE};
        case APP_ID_HOME: return {0x735A2B, 0x493819, 0xFFF8E9, 0xDDB36C};
        case APP_ID_WIFI: return {0x3C5B7A, 0x253A50, 0xF2F8FF, 0x9ABFE8};
        default: return {0x424C50, 0x272F32, 0xF1EEE6, 0xD9CFB9};
    }
}

uint8_t channel(uint32_t color, int shift) {
    return static_cast<uint8_t>((color >> shift) & 0xff);
}

uint32_t mix_color(uint32_t from, uint32_t to, uint8_t amount) {
    const int keep = 255 - amount;
    const uint8_t r = static_cast<uint8_t>(
        (channel(from, 16) * keep + channel(to, 16) * amount) / 255);
    const uint8_t g = static_cast<uint8_t>(
        (channel(from, 8) * keep + channel(to, 8) * amount) / 255);
    const uint8_t b = static_cast<uint8_t>(
        (channel(from, 0) * keep + channel(to, 0) * amount) / 255);
    return (static_cast<uint32_t>(r) << 16) |
           (static_cast<uint32_t>(g) << 8) |
           static_cast<uint32_t>(b);
}

uint32_t lighten(uint32_t color, uint8_t amount) {
    return mix_color(color, 0xF7FFFC, amount);
}

uint32_t shade(uint32_t color, uint8_t amount) {
    return mix_color(color, 0x071011, amount);
}

class Pen {
public:
    explicit Pen(lv_event_t *event)
        : layer_(lv_event_get_layer(event)) {
        lv_obj_get_coords(
            static_cast<lv_obj_t *>(lv_event_get_target(event)), &origin_);
    }

    void gradient_box(int x, int y, int w, int h, int radius,
                      uint32_t top, uint32_t bottom) {
        lv_draw_rect_dsc_t dsc;
        lv_draw_rect_dsc_init(&dsc);
        dsc.radius = radius_value(radius);
        dsc.bg_opa = LV_OPA_COVER;
        dsc.border_width = measure(1);
        dsc.border_opa = 90;
        dsc.border_color = lv_color_hex(lighten(bottom, 52));
        const lv_color_t colors[] = {
            lv_color_hex(top),
            lv_color_hex(bottom),
        };
        const uint8_t fractions[] = {0, 255};
        lv_grad_vertical_init(&dsc.bg_grad);
        lv_grad_init_stops(&dsc.bg_grad, colors, nullptr, fractions, 2);
        dsc.bg_color = colors[0];
        const lv_area_t area = area_for(x, y, w, h);
        lv_draw_rect(layer_, &dsc, &area);
    }

    void box(int x, int y, int w, int h, uint32_t color,
             int radius = 0, lv_opa_t opa = LV_OPA_COVER) {
        if (w <= 0 || h <= 0) return;
        lv_draw_rect_dsc_t dsc;
        lv_draw_rect_dsc_init(&dsc);
        dsc.bg_color = lv_color_hex(color);
        dsc.bg_opa = opa;
        dsc.radius = radius_value(radius);
        const lv_area_t area = area_for(x, y, w, h);
        lv_draw_rect(layer_, &dsc, &area);
    }

    void ring(int x, int y, int w, int h, int radius, int width,
              uint32_t color, lv_opa_t opa = LV_OPA_COVER) {
        lv_draw_rect_dsc_t dsc;
        lv_draw_rect_dsc_init(&dsc);
        dsc.bg_opa = LV_OPA_TRANSP;
        dsc.border_width = measure(width);
        dsc.border_opa = opa;
        dsc.border_color = lv_color_hex(color);
        dsc.radius = radius_value(radius);
        const lv_area_t area = area_for(x, y, w, h);
        lv_draw_rect(layer_, &dsc, &area);
    }

    void circle(int cx, int cy, int radius, uint32_t color,
                lv_opa_t opa = LV_OPA_COVER) {
        box(cx - radius, cy - radius, radius * 2, radius * 2,
            color, LV_RADIUS_CIRCLE, opa);
    }

    void circle_ring(int cx, int cy, int radius, int width,
                     uint32_t color, lv_opa_t opa = LV_OPA_COVER) {
        ring(cx - radius, cy - radius, radius * 2, radius * 2,
             LV_RADIUS_CIRCLE, width, color, opa);
    }

    void line(int x0, int y0, int x1, int y1, int width,
              uint32_t color, lv_opa_t opa = LV_OPA_COVER) {
        lv_draw_line_dsc_t dsc;
        lv_draw_line_dsc_init(&dsc);
        dsc.p1.x = origin_.x1 + point(x0);
        dsc.p1.y = origin_.y1 + point(y0);
        dsc.p2.x = origin_.x1 + point(x1);
        dsc.p2.y = origin_.y1 + point(y1);
        dsc.width = measure(width);
        dsc.color = lv_color_hex(color);
        dsc.opa = opa;
        dsc.round_start = 1;
        dsc.round_end = 1;
        lv_draw_line(layer_, &dsc);
    }

    void tri(int x0, int y0, int x1, int y1, int x2, int y2,
             uint32_t color) {
        lv_draw_triangle_dsc_t dsc;
        lv_draw_triangle_dsc_init(&dsc);
        dsc.p[0].x = origin_.x1 + point(x0);
        dsc.p[0].y = origin_.y1 + point(y0);
        dsc.p[1].x = origin_.x1 + point(x1);
        dsc.p[1].y = origin_.y1 + point(y1);
        dsc.p[2].x = origin_.x1 + point(x2);
        dsc.p[2].y = origin_.y1 + point(y2);
        dsc.color = lv_color_hex(color);
        dsc.opa = LV_OPA_COVER;
        lv_draw_triangle(layer_, &dsc);
    }

    void arc(int cx, int cy, int radius, int width,
             int start, int end, uint32_t color) {
        lv_draw_arc_dsc_t dsc;
        lv_draw_arc_dsc_init(&dsc);
        dsc.center.x = origin_.x1 + point(cx);
        dsc.center.y = origin_.y1 + point(cy);
        dsc.radius = static_cast<uint16_t>(measure(radius));
        dsc.width = measure(width);
        dsc.start_angle = static_cast<uint16_t>(start);
        dsc.end_angle = static_cast<uint16_t>(end);
        dsc.color = lv_color_hex(color);
        dsc.opa = LV_OPA_COVER;
        dsc.rounded = 1;
        lv_draw_arc(layer_, &dsc);
    }

private:
    int point(int value) const {
        return value * kIconSize / kIconDesignSize;
    }

    int measure(int value) const {
        return (value * kIconSize + kIconDesignSize / 2) /
               kIconDesignSize;
    }

    int radius_value(int radius) const {
        return radius == LV_RADIUS_CIRCLE ? radius : measure(radius);
    }

    lv_area_t area_for(int x, int y, int w, int h) const {
        return {
            origin_.x1 + point(x),
            origin_.y1 + point(y),
            origin_.x1 + point(x) + measure(w) - 1,
            origin_.y1 + point(y) + measure(h) - 1,
        };
    }

    lv_layer_t *layer_;
    lv_area_t origin_{};
};

void draw_symbol(Pen &p, passport_app_id_t id, const Palette &palette) {
    const uint32_t ink = palette.ink;
    const uint32_t accent = palette.accent;
    const uint32_t cut = shade(palette.bottom, 178);

    switch (id) {
        case APP_ID_XIAOZHI:
            p.circle(22, 7, 3, accent);
            p.line(22, 9, 22, 13, 2, accent);
            p.box(9, 13, 26, 22, ink, 8);
            p.box(14, 19, 6, 7, cut, 2);
            p.box(24, 19, 6, 7, cut, 2);
            p.circle(17, 22, 1, accent);
            p.circle(27, 22, 1, accent);
            p.line(18, 30, 26, 30, 2, cut);
            break;
        case APP_ID_NETEASE:
            p.circle_ring(22, 22, 16, 1, accent, 160);
            p.line(18, 31, 18, 13, 2, ink);
            p.line(18, 13, 31, 10, 2, ink);
            p.line(31, 10, 31, 28, 2, ink);
            p.circle(14, 32, 4, ink);
            p.circle(27, 29, 4, ink);
            p.circle(33, 10, 2, accent);
            break;
        case APP_ID_RADIO:
            p.line(15, 16, 10, 7, 2, accent);
            p.box(6, 15, 32, 23, ink, 4);
            p.circle(15, 27, 6, cut);
            p.circle(15, 27, 3, accent);
            p.box(25, 20, 9, 3, cut, 1);
            p.line(25, 28, 34, 28, 2, ink);
            p.circle(34, 33, 1, cut);
            break;
        case APP_ID_REMINDERS:
            p.circle(29, 8, 4, accent);
            p.box(13, 11, 19, 20, ink, 9);
            p.tri(9, 31, 35, 31, 22, 23, ink);
            p.box(9, 31, 26, 2, ink, 1);
            p.circle(22, 37, 3, accent);
            break;
        case APP_ID_LISTS:
            p.box(9, 7, 26, 30, ink, 4);
            p.circle(15, 14, 1, accent);
            p.circle(15, 22, 1, accent);
            p.circle(15, 30, 1, accent);
            p.line(19, 14, 29, 14, 2, cut);
            p.line(19, 22, 29, 22, 2, cut);
            p.line(19, 30, 27, 30, 2, cut);
            break;
        case APP_ID_BAZI:
            p.box(8, 8, 5, 28, ink, 2);
            p.box(15, 8, 5, 28, ink, 2);
            p.box(22, 8, 5, 28, accent, 2);
            p.box(29, 8, 5, 28, ink, 2);
            p.line(9, 14, 12, 14, 1, cut);
            p.line(16, 20, 19, 20, 1, cut);
            p.line(23, 27, 26, 27, 1, cut);
            p.line(30, 33, 33, 33, 1, cut);
            break;
        case APP_ID_LIUYAO:
            p.box(7, 8, 30, 3, ink, 1);
            p.box(7, 14, 13, 3, ink, 1);
            p.box(25, 14, 12, 3, ink, 1);
            p.box(7, 20, 30, 3, accent, 1);
            p.box(7, 26, 13, 3, ink, 1);
            p.box(25, 26, 12, 3, ink, 1);
            p.box(7, 32, 30, 3, ink, 1);
            break;
        case APP_ID_CALENDAR:
            p.box(9, 9, 26, 27, ink, 4);
            p.line(15, 6, 15, 12, 2, ink);
            p.line(29, 6, 29, 12, 2, ink);
            p.box(9, 9, 26, 7, accent, 4);
            p.line(9, 18, 35, 18, 1, cut);
            p.circle(15, 24, 2, cut);
            p.circle(22, 24, 2, cut);
            p.circle(29, 24, 2, cut);
            p.circle(15, 31, 2, cut);
            p.circle(22, 31, 2, cut);
            break;
        case APP_ID_XINGHAI:
            p.box(6, 11, 4, 22, ink, 2);
            p.box(34, 11, 4, 22, ink, 2);
            p.line(17, 22, 27, 22, 2, accent);
            p.line(22, 17, 22, 27, 2, accent);
            p.line(14, 14, 17, 17, 1, accent);
            p.line(30, 14, 27, 17, 1, accent);
            break;
        case APP_ID_REMOTE:
            p.box(14, 5, 16, 34, ink, 6);
            p.box(18, 9, 8, 10, accent, 2);
            p.circle(22, 27, 5, cut);
            p.circle(22, 27, 2, accent);
            p.line(19, 35, 25, 35, 2, cut);
            break;
        case APP_ID_SETTINGS:
            p.line(7, 13, 37, 13, 2, accent);
            p.line(7, 22, 37, 22, 2, accent);
            p.line(7, 31, 37, 31, 2, accent);
            p.circle(15, 13, 4, ink);
            p.circle(29, 22, 4, ink);
            p.circle(19, 31, 4, ink);
            p.circle(15, 13, 1, cut);
            p.circle(29, 22, 1, cut);
            p.circle(19, 31, 1, cut);
            break;
        case APP_ID_HOME:
            p.tri(5, 22, 22, 7, 39, 22, ink);
            p.box(10, 21, 24, 16, ink, 2);
            p.box(19, 28, 6, 9, accent, 1);
            break;
        case APP_ID_WIFI:
            p.arc(22, 35, 17, 2, 205, 335, ink);
            p.arc(22, 35, 11, 2, 205, 335, ink);
            p.arc(22, 35, 5, 2, 205, 335, ink);
            p.circle(22, 34, 2, accent);
            p.line(34, 8, 34, 14, 1, accent);
            p.line(31, 11, 37, 11, 1, accent);
            break;
        default:
            p.box(12, 12, 20, 20, ink, 5);
            break;
    }
}

void draw_tile_icon(lv_event_t *event) {
    const auto *tile = static_cast<const Tile *>(
        lv_event_get_user_data(event));
    if (tile == nullptr) return;
    const Palette palette = palette_for(tile->id);
    Pen pen(event);
    pen.gradient_box(0, 0, kIconDesignSize, kIconDesignSize, 9,
                     palette.top, palette.bottom);
    pen.box(5, 3, 34, 13, palette.ink, 7, LV_OPA_10);
    draw_symbol(pen, tile->id, palette);
    if (tile->selected) {
        pen.ring(1, 1, 42, 42, 10, 2, palette.accent);
    }
}

const char *entry_name(passport_app_id_t id) {
    if (id == APP_ID_HOME) return "首页";
    if (id == APP_ID_WIFI) return "网络";
    const passport_app_t *app = app_registry_get_by_id(id);
    return app != nullptr && app->name != nullptr ? app->name : "";
}

void scale_animation(void *obj, int32_t value) {
    lv_obj_set_style_transform_scale(static_cast<lv_obj_t *>(obj), value, 0);
}

void apply_selection(size_t selected) {
    const size_t page = selected / kPageSize;
    const size_t page_entries = kEntryCount - page * kPageSize < kPageSize
                                    ? kEntryCount - page * kPageSize
                                    : kPageSize;
    const size_t page_rows =
        (page_entries + kColumns - 1) / kColumns;
    const int vertical_offset =
        static_cast<int>(kRows - page_rows) * (kTileH + kRowGap) / 2;
    for (size_t i = 0; i < kMaxTiles; ++i) {
        Tile &tile = s_tile[i];
        if (tile.icon == nullptr) continue;
        const size_t entry_index = page * kPageSize + i;
        const bool visible = entry_index < kEntryCount;
        lv_obj_set_flag(tile.box, LV_OBJ_FLAG_HIDDEN, !visible);
        if (!visible) continue;
        const size_t row = i / kColumns;
        const size_t row_start = row * kColumns;
        const size_t row_entries =
            page_entries - row_start < kColumns
                ? page_entries - row_start
                : kColumns;
        const int row_width =
            static_cast<int>(row_entries) * kTileW +
            static_cast<int>(row_entries - 1) * kColumnGap;
        const int row_left = (240 - row_width) / 2;
        lv_obj_set_pos(
            tile.box,
            row_left + static_cast<int>(i - row_start) *
                           (kTileW + kColumnGap),
            kGridTop + vertical_offset +
                static_cast<int>(row) * (kTileH + kRowGap));
        tile.id = kEntries[entry_index];
        ui_pixel_label_set_text(tile.label, entry_name(tile.id));

        const bool active = entry_index == selected;
        tile.selected = active;
        lv_obj_set_style_outline_width(tile.icon, 0, 0);
        lv_obj_set_style_opa(tile.icon, active ? LV_OPA_COVER : 240, 0);
        ui_pixel_text_color(tile.label, active ? UI_TEXT : UI_TEXT_DIM);
        lv_obj_invalidate(tile.icon);
    }

    int dot_x = 111;
    for (size_t p = 0; p < kPageCount; ++p) {
        lv_obj_t *dot = s_page_dots[p];
        if (dot == nullptr) continue;
        const int width = p == page ? 10 : 4;
        lv_obj_set_pos(dot, dot_x, kPageDotY);
        lv_obj_set_size(dot, width, 3);
        lv_obj_set_style_bg_color(
            dot, lv_color_hex(p == page ? UI_TEXT : UI_TEXT_DIM), 0);
        dot_x += width + 4;
    }
}

void focus_pulse(size_t selected) {
    lv_obj_t *icon = s_tile[selected].icon;
    if (icon == nullptr) return;
    lv_anim_delete(icon, scale_animation);
    lv_anim_t animation;
    lv_anim_init(&animation);
    lv_anim_set_var(&animation, icon);
    lv_anim_set_exec_cb(&animation, scale_animation);
    lv_anim_set_values(&animation, 288, 256);
    lv_anim_set_duration(&animation, 100);
    lv_anim_set_path_cb(&animation, lv_anim_path_ease_out);
    lv_anim_start(&animation);
}

void move_selection(int delta) {
    if (s_opening) return;
    s_selected = static_cast<size_t>(
        (static_cast<int>(s_selected) + delta + kEntryCount) % kEntryCount);
    apply_selection(s_selected);
    focus_pulse(s_selected % kPageSize);
}

void commit_entry(lv_timer_t *timer) {
    lv_timer_delete(timer);
    if (s_entry_app != APP_ID_COUNT) app_registry_switch_to(s_entry_app);
}

void start_entry() {
    if (s_opening) return;
    Tile &tile = s_tile[s_selected % kPageSize];
    if (tile.id == APP_ID_COUNT) return;
    s_opening = true;
    s_entry_app = tile.id;
    lv_anim_delete(tile.icon, scale_animation);
    lv_anim_t animation;
    lv_anim_init(&animation);
    lv_anim_set_var(&animation, tile.icon);
    lv_anim_set_exec_cb(&animation, scale_animation);
    lv_anim_set_values(&animation, 256, 128);
    lv_anim_set_duration(&animation, 140);
    lv_anim_set_path_cb(&animation, lv_anim_path_ease_in_out);
    lv_anim_start(&animation);
    lv_timer_create(commit_entry, 150, nullptr);
}

lv_obj_t *block(lv_obj_t *parent, int x, int y, int w, int h,
                uint32_t color) {
    lv_obj_t *obj = lv_obj_create(parent);
    lv_obj_remove_flag(obj, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_pos(obj, x, y);
    lv_obj_set_size(obj, w, h);
    lv_obj_set_style_radius(obj, 0, 0);
    lv_obj_set_style_border_width(obj, 0, 0);
    lv_obj_set_style_pad_all(obj, 0, 0);
    lv_obj_set_style_bg_color(obj, lv_color_hex(color), 0);
    return obj;
}

void update_clock() {
    if (s_clock == nullptr) return;
    char time[8];
    home_clock_format_time(time, sizeof(time));
    ui_pixel_label_set_text(s_clock, time);
}

}  // namespace

void network_launcher_build(void) {
    if (s_screen != nullptr) return;

    s_screen = lv_obj_create(nullptr);
    lv_obj_remove_flag(s_screen, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(s_screen, lv_color_hex(UI_BG), 0);
    lv_obj_set_style_bg_opa(s_screen, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(s_screen, 0, 0);
    lv_obj_set_style_pad_all(s_screen, 0, 0);

    lv_obj_t *band = block(s_screen, 0, 34, 240, 230, UI_SURFACE);
    lv_obj_set_style_bg_opa(band, 20, 0);

    ui_pixel_top_bar(s_screen);
    ui_pixel_wifi_bars_create(
        s_screen, UI_STATUS_WIFI_X, 18, s_wifi_bars);
    s_battery = ui_pixel_battery_create(
        s_screen, UI_STATUS_BATTERY_X, 6,
        ui_theme_is_multicolor() ? UI_TEXT : UI_ACCENT,
        &lv_font_montserrat_14);

    lv_obj_t *title = ui_pixel_label(
        s_screen, "应用", &launcher_font_12, UI_TEXT);
    ui_pixel_status_text_align(title, 58, 32, LV_TEXT_ALIGN_CENTER);
    s_clock = ui_pixel_label(
        s_screen, "--:--", &launcher_font_12, UI_TEXT_DIM);
    ui_pixel_status_text_align(s_clock, 94, 38, LV_TEXT_ALIGN_LEFT);

    for (size_t i = 0; i < kMaxTiles; ++i) {
        Tile &tile = s_tile[i];
        tile = {};
        tile.id = kEntries[i];
        const int column = static_cast<int>(i) % kColumns;
        const int row = static_cast<int>(i) / kColumns;
        const int x = kGridLeft + column * (kTileW + kColumnGap);
        const int y = kGridTop + row * (kTileH + kRowGap);

        tile.box = lv_obj_create(s_screen);
        lv_obj_remove_flag(tile.box, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_pos(tile.box, x, y);
        lv_obj_set_size(tile.box, kTileW, kTileH);
        lv_obj_set_style_bg_opa(tile.box, LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_width(tile.box, 0, 0);
        lv_obj_set_style_pad_all(tile.box, 0, 0);

        tile.icon = lv_obj_create(tile.box);
        lv_obj_remove_style_all(tile.icon);
        lv_obj_remove_flag(tile.icon, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_pos(tile.icon, (kTileW - kIconSize) / 2, 1);
        lv_obj_set_size(tile.icon, kIconSize, kIconSize);
        lv_obj_set_style_radius(tile.icon, 9, 0);
        lv_obj_set_style_transform_pivot_x(tile.icon, kIconSize / 2, 0);
        lv_obj_set_style_transform_pivot_y(tile.icon, kIconSize / 2, 0);
        lv_obj_add_event_cb(
            tile.icon, draw_tile_icon, LV_EVENT_DRAW_MAIN, &tile);

        tile.label = ui_pixel_label(
            tile.box, entry_name(tile.id), &launcher_font_12, UI_TEXT_DIM);
        lv_obj_set_pos(tile.label, 0, kLabelY);
        lv_obj_set_size(tile.label, kTileW, 15);
        lv_obj_set_style_text_align(tile.label, LV_TEXT_ALIGN_CENTER, 0);
        lv_label_set_long_mode(tile.label, LV_LABEL_LONG_DOT);
    }

    for (size_t page = 0; page < kPageCount; ++page) {
        lv_obj_t *dot = block(
            s_screen, 0, kPageDotY, 4, 3, UI_TEXT_DIM);
        lv_obj_set_style_radius(dot, 1, 0);
        s_page_dots[page] = dot;
    }

    if (s_selected >= kEntryCount) s_selected = 0;
    apply_selection(s_selected);
    update_clock();
    network_launcher_update_status();
    lv_scr_load(s_screen);
    ESP_LOGI(TAG, "Colour icon launcher initialized, %d entries in %d pages",
             kEntryCount, kPageCount);
}

void network_launcher_show(void) {
    if (s_screen == nullptr) network_launcher_build();
    update_clock();
    network_launcher_update_status();
    apply_selection(s_selected);
    lv_scr_load(s_screen);
}

void network_launcher_destroy(void) {
    if (s_screen != nullptr) lv_obj_delete(s_screen);
    s_screen = nullptr;
    s_clock = nullptr;
    s_battery = {};
    s_wifi_bars[0] = s_wifi_bars[1] = s_wifi_bars[2] = nullptr;
    for (lv_obj_t *&dot : s_page_dots) dot = nullptr;
    for (Tile &tile : s_tile) tile = {};
    s_opening = false;
    s_entry_app = APP_ID_COUNT;
}

void network_launcher_on_key(uint8_t btn, app_btn_event_t event) {
    if (s_screen == nullptr) return;
    if (event != BTN_EVT_CLICK && event != BTN_EVT_LONG) return;
    if (btn == BSP_BTN_UP || btn == BSP_BTN_DOWN) {
        const int direction = btn == BSP_BTN_UP ? -1 : 1;
        move_selection(
            direction * (event == BTN_EVT_LONG ? kColumns : 1));
    } else if (btn == BSP_BTN_OK && event == BTN_EVT_CLICK) {
        start_entry();
    }
}

void network_launcher_update_status(void) {
    if (s_screen == nullptr) return;
    update_clock();
    ui_pixel_battery_set(&s_battery, bsp_battery_soc());

    const bool connected = WifiManager::GetInstance().IsConnected();
    int bars = 0;
    uint32_t color = UI_TEXT_DIM;
    if (connected) {
        const int rssi = WifiManager::GetInstance().GetRssi();
        bars = rssi >= -60 ? 3 : (rssi >= -75 ? 2 : 1);
        color = ui_theme_is_multicolor() ? UI_TEXT : UI_ACCENT;
    }
    ui_pixel_wifi_bars_set(s_wifi_bars, bars, color);
}
