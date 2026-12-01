#include "apps/baidu/baidu_ui.h"

#include "app_fonts.h"
#include "apps/baidu/baidu_model.h"
#include "apps/baidu/baidu_player.h"
#include "audio_workspace.h"
#include "bsp_battery.h"
#include "bsp_display.h"
#include "launcher/app_registry.h"
#include "display_text.h"
#include "ssid_text.h"
#include "ui_pixel.h"
#include "wifi_manager.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>

namespace baidu {
namespace {

constexpr int kRowY = 75;
constexpr int kRowH = 27;
constexpr int kRowStep = 29;
constexpr int kTitleY = 31;
constexpr int kTitleH = 16;
constexpr int kSubtitleY = 50;
constexpr int kSubtitleH = 16;
static_assert(kTitleY + kTitleH <= kSubtitleY);
static_assert(kSubtitleY + kSubtitleH <= kRowY);
static_assert(kRowY + (kVisibleRows - 1) * kRowStep + kRowH < 272);

lv_obj_t *s_screen;
lv_timer_t *s_timer;
lv_obj_t *s_message_group;
lv_obj_t *s_root_group;
lv_obj_t *s_list_group;
lv_obj_t *s_player_group;
lv_obj_t *s_wifi[3];
ui_pixel_battery_t s_battery;
uint32_t s_status_at;
lv_obj_t *s_footer[2];

lv_obj_t *s_message;
lv_obj_t *s_message_kicker;
lv_obj_t *s_message_card;
lv_obj_t *s_message_mark;
lv_obj_t *s_qr_frame;
lv_obj_t *s_qr;
uint32_t s_qr_hash;
lv_obj_t *s_login_status;
lv_obj_t *s_root_fixed;
lv_obj_t *s_root_fixed_name;
lv_obj_t *s_root_all;
lv_obj_t *s_root_browse;
lv_obj_t *s_root_account;
lv_obj_t *s_root_account_action;
lv_obj_t *s_list_path;
lv_obj_t *s_list_title;
lv_obj_t *s_list_sub;
lv_obj_t *s_rows[kVisibleRows];
lv_obj_t *s_row_icon[kVisibleRows];
lv_obj_t *s_row_badge_box[kVisibleRows];
lv_obj_t *s_row_badge[kVisibleRows];
lv_obj_t *s_row_text[kVisibleRows];
lv_obj_t *s_now_name;
lv_obj_t *s_now_folder;
lv_obj_t *s_now_state_box;
lv_obj_t *s_now_state;
lv_obj_t *s_now_time;
lv_obj_t *s_wave;
lv_obj_t *s_control_main_glyph;
lv_obj_t *s_control_main_label;
lv_obj_t *s_now_note;
uint32_t s_text_hash[32];
uint32_t s_seen_revision = UINT32_MAX;
Page s_seen_page = Page::Message;
uint32_t s_wave_elapsed;

struct Snapshot {
    Page page = Page::Message;
    bool loading = false;
    bool can_retry = false;
    bool can_pin = false;
    bool can_recover = false;
    char message[128] = {};
    char qr_url[kPathBytes] = {};
    char status[64] = {};
    char breadcrumb[96] = {};
    char fixed_name[40] = {};
    char title[80] = {};
    char subtitle[64] = {};
    char rows[kVisibleRows][128] = {};
    uint8_t row_kind[kVisibleRows] = {};
    bool row_directory[kVisibleRows] = {};
    bool row_playable[kVisibleRows] = {};
    uint8_t row_count = 0;
    uint8_t selected = 0;
    int8_t playing = -1;
    char now_name[kNameBytes] = {};
    char now_folder[kFolderBytes] = {};
    char note[96] = {};
    uint32_t elapsed = 0;
};
static_assert(sizeof(Snapshot) <= 2200, "Baidu UI snapshot must stay off the LVGL heap");

std::string shown(const char *text) {
    return passport::ssid_display(passport::fold_display_text(text), &buddy_font_16);
}

void set_shown(lv_obj_t *label, const char *text, size_t slot) {
    uint32_t hash = 2166136261u;
    for (const char *p = text; p && *p; ++p)
        hash = (hash ^ static_cast<uint8_t>(*p)) * 16777619u;
    if (s_text_hash[slot] == hash) return;
    s_text_hash[slot] = hash;
    ui_pixel_label_set_text(label, shown(text ? text : "").c_str());
}

lv_obj_t *group(lv_obj_t *parent) {
    lv_obj_t *result = lv_obj_create(parent);
    lv_obj_remove_style_all(result);
    lv_obj_set_pos(result, 0, 27);
    lv_obj_set_size(result, 240, 244);
    lv_obj_remove_flag(result, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(result, LV_OBJ_FLAG_HIDDEN);
    return result;
}

lv_obj_t *text(lv_obj_t *parent, int x, int y, int width, int height,
               uint32_t color, lv_text_align_t align,
               lv_label_long_mode_t mode = LV_LABEL_LONG_MODE_DOTS) {
    lv_obj_t *label = ui_pixel_label(parent, "", &buddy_font_16, color);
    lv_obj_set_pos(label, x, y - 27);
    lv_obj_set_size(label, width, height);
    lv_label_set_long_mode(label, mode);
    lv_obj_set_style_text_align(label, align, 0);
    return label;
}

lv_obj_t *box(lv_obj_t *parent, int x, int y, int width, int height,
              uint32_t color) {
    lv_obj_t *result = lv_obj_create(parent);
    lv_obj_remove_style_all(result);
    lv_obj_set_pos(result, x, y - 27);
    lv_obj_set_size(result, width, height);
    lv_obj_set_style_bg_color(result, lv_color_hex(color), 0);
    lv_obj_set_style_bg_opa(result, LV_OPA_COVER, 0);
    lv_obj_remove_flag(result, LV_OBJ_FLAG_SCROLLABLE);
    return result;
}

lv_obj_t *panel(lv_obj_t *parent, int x, int y, int width, int height,
                uint32_t color, int radius) {
    lv_obj_t *result = box(parent, x, y, width, height, color);
    lv_obj_set_style_radius(result, radius, 0);
    return result;
}

lv_obj_t *child_box(lv_obj_t *parent, int x, int y, int width, int height,
                    uint32_t color, int radius) {
    lv_obj_t *result = lv_obj_create(parent);
    lv_obj_remove_style_all(result);
    lv_obj_set_pos(result, x, y);
    lv_obj_set_size(result, width, height);
    lv_obj_set_style_bg_color(result, lv_color_hex(color), 0);
    lv_obj_set_style_bg_opa(result, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(result, radius, 0);
    lv_obj_remove_flag(result, LV_OBJ_FLAG_SCROLLABLE);
    return result;
}

lv_obj_t *child_label(lv_obj_t *parent, const char *value, int x, int y,
                      int width, int height, const lv_font_t *font,
                      uint32_t color, lv_text_align_t align) {
    lv_obj_t *label = ui_pixel_label(parent, value, font, color);
    lv_obj_set_pos(label, x, y);
    lv_obj_set_size(label, width, height);
    lv_obj_set_style_text_align(label, align, 0);
    lv_label_set_long_mode(label, LV_LABEL_LONG_MODE_DOTS);
    return label;
}

enum class MiniIcon : uintptr_t {
    Wave = 1,
    Folder,
    Pin,
    Up,
    Down,
    Retry,
    Play,
};

void draw_mini_icon(lv_event_t *event) {
    lv_obj_t *object = lv_event_get_target_obj(event);
    lv_area_t area;
    lv_obj_get_coords(object, &area);
    const uintptr_t encoded =
        reinterpret_cast<uintptr_t>(lv_obj_get_user_data(object));
    const MiniIcon kind = static_cast<MiniIcon>(encoded);
    const lv_color_t color =
        lv_obj_get_style_text_color(object, LV_PART_MAIN);
    const int width = area.x2 - area.x1 + 1;
    const int height = area.y2 - area.y1 + 1;
    const int center_x = area.x1 + width / 2;
    const int center_y = area.y1 + height / 2;

    lv_draw_rect_dsc_t ink;
    lv_draw_rect_dsc_init(&ink);
    ink.bg_opa = LV_OPA_COVER;
    ink.bg_color = color;
    ink.radius = 1;
    lv_draw_line_dsc_t line;
    lv_draw_line_dsc_init(&line);
    line.color = color;
    line.width = 2;
    line.round_start = 1;
    line.round_end = 1;

    if (kind == MiniIcon::Folder) {
        lv_area_t tab = {area.x1 + 4, area.y1 + 5,
                         center_x, area.y1 + 9};
        lv_area_t body = {area.x1 + 3, area.y1 + 8,
                          area.x2 - 3, area.y2 - 3};
        ink.radius = 2;
        lv_draw_rect(lv_event_get_layer(event), &ink, &tab);
        lv_draw_rect(lv_event_get_layer(event), &ink, &body);
    } else if (kind == MiniIcon::Pin) {
        const int radius = std::max(3, width / 5);
        lv_area_t head = {center_x - radius, area.y1 + 3,
                          center_x + radius, area.y1 + 3 + radius * 2};
        ink.radius = LV_RADIUS_CIRCLE;
        lv_draw_rect(lv_event_get_layer(event), &ink, &head);
        line.p1.x = center_x;
        line.p1.y = area.y1 + 4 + radius * 2;
        line.p2.x = center_x;
        line.p2.y = area.y2 - 3;
        lv_draw_line(lv_event_get_layer(event), &line);
    } else if (kind == MiniIcon::Up || kind == MiniIcon::Down) {
        const bool up = kind == MiniIcon::Up;
        line.p1.x = center_x;
        line.p1.y = up ? area.y2 - 4 : area.y1 + 4;
        line.p2.x = center_x;
        line.p2.y = up ? area.y1 + 4 : area.y2 - 4;
        lv_draw_line(lv_event_get_layer(event), &line);
        line.p1.x = center_x - 4;
        line.p1.y = (up ? area.y1 : area.y2) + (up ? 4 : -4);
        line.p2.x = center_x;
        line.p2.y = up ? area.y1 + 3 : area.y2 - 3;
        lv_draw_line(lv_event_get_layer(event), &line);
        line.p1.x = center_x + 4;
        line.p1.y = (up ? area.y1 : area.y2) + (up ? 4 : -4);
        lv_draw_line(lv_event_get_layer(event), &line);
    } else if (kind == MiniIcon::Retry) {
        lv_draw_arc_dsc_t arc;
        lv_draw_arc_dsc_init(&arc);
        arc.color = color;
        arc.width = 2;
        arc.start_angle = 35;
        arc.end_angle = 315;
        arc.center.x = center_x;
        arc.center.y = center_y;
        arc.radius = static_cast<uint16_t>(std::max(4, width / 3));
        arc.opa = LV_OPA_COVER;
        arc.rounded = 1;
        lv_draw_arc(lv_event_get_layer(event), &arc);
    } else if (kind == MiniIcon::Play) {
        lv_draw_triangle_dsc_t triangle;
        lv_draw_triangle_dsc_init(&triangle);
        triangle.p[0].x = center_x - 4;
        triangle.p[0].y = center_y - 6;
        triangle.p[1].x = center_x + 6;
        triangle.p[1].y = center_y;
        triangle.p[2].x = center_x - 4;
        triangle.p[2].y = center_y + 6;
        triangle.color = color;
        triangle.opa = LV_OPA_COVER;
        lv_draw_triangle(lv_event_get_layer(event), &triangle);
    } else {
        static constexpr uint8_t pattern[4] = {5, 10, 7, 12};
        for (int i = 0; i < 4; ++i) {
            const int bar_height =
                std::min(height - 6, static_cast<int>(pattern[i]) * height / 24);
            const int x = area.x1 + width / 2 - 7 + i * 4;
            const lv_area_t bar = {
                x, area.y2 - 3 - bar_height, x + 2, area.y2 - 3,
            };
            lv_draw_rect(lv_event_get_layer(event), &ink, &bar);
        }
    }
}

lv_obj_t *icon_box(lv_obj_t *parent, int x, int y, int width, int height,
                   uint32_t background, int radius, MiniIcon kind,
                   uint32_t color) {
    lv_obj_t *icon = child_box(parent, x, y, width, height, background, radius);
    lv_obj_set_style_text_color(icon, lv_color_hex(color), 0);
    lv_obj_set_user_data(
        icon, reinterpret_cast<void *>(static_cast<uintptr_t>(kind)));
    lv_obj_add_event_cb(icon, draw_mini_icon, LV_EVENT_DRAW_MAIN, nullptr);
    return icon;
}

void footer(const char *first, const char *second) {
    ui_pixel_label_set_text(s_footer[0], first);
    ui_pixel_label_set_text(s_footer[1], second);
}

void show_only(lv_obj_t *visible) {
    for (lv_obj_t *item : {s_message_group, s_root_group, s_list_group,
                           s_player_group}) {
        if (item == visible) lv_obj_remove_flag(item, LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(item, LV_OBJ_FLAG_HIDDEN);
    }
    if (visible) lv_obj_move_foreground(visible);
}

void status_bar(uint32_t now) {
    if (s_status_at && now - s_status_at < 5000) return;
    s_status_at = now;
    ui_pixel_battery_set(&s_battery, bsp_battery_soc());
    auto &wifi = WifiManager::GetInstance();
    const bool connected = wifi.IsConnected();
    const int rssi = connected ? wifi.GetRssi() : -127;
    ui_pixel_wifi_bars_set(
        s_wifi, !connected ? 0 : rssi >= -60 ? 3 : rssi >= -75 ? 2 : 1,
        connected ? UI_TEXT : UI_TEXT_DIM);
}

void draw_atmosphere(lv_event_t *event) {
    lv_draw_rect_dsc_t glow;
    lv_draw_rect_dsc_init(&glow);
    glow.radius = LV_RADIUS_CIRCLE;
    glow.bg_color = lv_color_hex(UI_SECONDARY);
    glow.bg_opa = LV_OPA_10;
    lv_area_t cool = {-44, 186, 72, 302};
    lv_draw_rect(lv_event_get_layer(event), &glow, &cool);
    glow.bg_color = lv_color_hex(UI_ACCENT);
    glow.bg_opa = LV_OPA_10;
    lv_area_t warm = {160, 34, 282, 156};
    lv_draw_rect(lv_event_get_layer(event), &glow, &warm);
}

const char *base_dir(const char *dir) {
    if (!dir || !dir[0] || !std::strcmp(dir, "/")) return "我的网盘";
    const char *slash = std::strrchr(dir, '/');
    return slash && slash[1] ? slash + 1 : "我的网盘";
}

void snapshot(Model &model, Snapshot &snapshot) {
    snapshot.page = model.page_id;
    snapshot.loading = model.loading;
    snapshot.can_retry = model.can_retry;
    snapshot.can_pin = list_can_pin(model);
    snapshot.can_recover = model.page_id == Page::Message && model.fixed_dir[0];
    std::snprintf(snapshot.message, sizeof(snapshot.message), "%s", model.message);
    std::snprintf(snapshot.qr_url, sizeof(snapshot.qr_url), "%s", model.qr_url);
    std::snprintf(snapshot.status, sizeof(snapshot.status), "%s", model.login_status);
    std::snprintf(snapshot.now_name, sizeof(snapshot.now_name), "%s", model.now_name);
    std::snprintf(snapshot.now_folder, sizeof(snapshot.now_folder), "%s", model.now_folder);
    std::snprintf(snapshot.note, sizeof(snapshot.note), "%s", model.player_note);
    snapshot.elapsed = player_elapsed_ms();

    if (snapshot.page == Page::Root) {
        std::snprintf(snapshot.title, sizeof(snapshot.title), "百度网盘");
        std::snprintf(snapshot.subtitle, sizeof(snapshot.subtitle), "%.63s",
                      model.message[0] ? model.message : "选择播放来源");
        snapshot.row_count = static_cast<uint8_t>(root_row_count(model));
        snapshot.selected = model.root_selected;
        int row = 0;
        if (model.fixed_dir[0]) {
            std::snprintf(snapshot.fixed_name, sizeof(snapshot.fixed_name), "%s",
                          base_dir(model.fixed_dir));
        } else {
            std::snprintf(snapshot.fixed_name, sizeof(snapshot.fixed_name),
                          "未设置，点按选择");
        }
        std::snprintf(snapshot.rows[row++], sizeof(snapshot.rows[0]), "%s",
                      snapshot.fixed_name);
        std::snprintf(snapshot.rows[row++], sizeof(snapshot.rows[0]), "全部音频");
        std::snprintf(snapshot.rows[row++], sizeof(snapshot.rows[0]), "浏览网盘");
        std::snprintf(snapshot.rows[row++], sizeof(snapshot.rows[0]), "退出网盘账号");
        return;
    }
    if (snapshot.page != Page::List) return;

    if (model.list.source == Source::AllAudio) {
        std::snprintf(snapshot.breadcrumb, sizeof(snapshot.breadcrumb), "我的网盘");
        std::snprintf(snapshot.title, sizeof(snapshot.title), "全部音频");
    } else {
        const char *path = model.list.dir;
        const char *slash = std::strrchr(path, '/');
        if (!path[0] || !std::strcmp(path, "/") || !slash || slash == path) {
            std::snprintf(snapshot.breadcrumb, sizeof(snapshot.breadcrumb), "我的网盘");
        } else {
            char parent[kPathBytes];
            const size_t parent_size =
                static_cast<size_t>(slash - path);
            std::snprintf(parent, sizeof(parent), "%.*s",
                          static_cast<int>(std::min(parent_size, sizeof(parent) - 1)),
                          path);
            std::snprintf(snapshot.breadcrumb, sizeof(snapshot.breadcrumb),
                          "我的网盘 / %.70s", parent[0] == '/' ? parent + 1 : parent);
        }
        std::snprintf(snapshot.title, sizeof(snapshot.title), "%s",
                      !path[0] || !std::strcmp(path, "/") ? "文件夹"
                                                          : base_dir(path));
    }
    if (model.list.page > 0) {
        std::snprintf(snapshot.subtitle, sizeof(snapshot.subtitle), "第 %d 页",
                      model.list.page + 1);
    }
    snapshot.playing = -1;
    const int total = list_row_count(model);
    const int selected = model.list_selected;
    const int first = total <= kVisibleRows ? 0
        : std::min(std::max(0, selected - kVisibleRows / 2), total - kVisibleRows);
    snapshot.row_count = static_cast<uint8_t>(
        std::max(0, std::min(kVisibleRows, total - first)));
    snapshot.selected = static_cast<uint8_t>(std::max(0, selected - first));
    for (int row = 0; row < snapshot.row_count; ++row) {
        int file_index = -1;
        const RowKind kind = list_row(model, first + row, &file_index);
        if (kind == RowKind::Prev) {
            std::snprintf(snapshot.rows[row], sizeof(snapshot.rows[row]), "上一页");
        } else if (kind == RowKind::Pin) {
            const bool remove = !std::strcmp(model.fixed_dir, model.list.dir);
            std::snprintf(snapshot.rows[row], sizeof(snapshot.rows[row]), "%s",
                          remove ? "取消固定目录" : "固定当前目录");
        } else if (kind == RowKind::Next) {
            std::snprintf(snapshot.rows[row], sizeof(snapshot.rows[row]), "下一页");
        } else if (kind == RowKind::Retry) {
            std::snprintf(snapshot.rows[row], sizeof(snapshot.rows[row]), "重新读取");
        } else if (kind == RowKind::File &&
                   file_index >= 0 && file_index < model.list.count) {
            const File &file = model.list.files[file_index];
            if (file_index == model.playing_row && player_active())
                snapshot.playing = row;
            std::snprintf(snapshot.rows[row], sizeof(snapshot.rows[row]), "%s",
                          file.name);
            snapshot.row_directory[row] = file.is_dir;
            snapshot.row_playable[row] = file.playable;
        }
        snapshot.row_kind[row] = static_cast<uint8_t>(kind);
    }
}

void focus_card(lv_obj_t *object, bool selected) {
    ui_pixel_bg_color(object, selected ? UI_SURFACE_ALT : UI_SURFACE);
    lv_obj_set_style_bg_grad_color(
        object, lv_color_hex(selected ? UI_SURFACE : UI_BG), 0);
    lv_obj_set_style_bg_grad_dir(object, LV_GRAD_DIR_HOR, 0);
    lv_obj_set_style_border_width(object, selected ? 1 : 0, 0);
    lv_obj_set_style_border_color(object, lv_color_hex(UI_AMBER), 0);
}

void render_message(const Snapshot &value) {
    const bool login = value.page == Page::Login;
    ui_pixel_label_set_text(s_message_kicker, login ? "扫码登录" : "操作未完成");
    if (login) {
        lv_obj_add_flag(s_message_card, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(s_message_mark, LV_OBJ_FLAG_HIDDEN);
        lv_obj_remove_flag(s_qr_frame, LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_pos(s_message, 12, 222 - 27);
        lv_obj_set_size(s_message, 216, 18);
        uint32_t hash = 2166136261u;
        for (const char *p = value.qr_url; *p; ++p)
            hash = (hash ^ static_cast<uint8_t>(*p)) * 16777619u;
        if (value.qr_url[0] && hash != s_qr_hash) {
            if (!s_qr) {
                s_qr = lv_qrcode_create(s_message_group);
                lv_qrcode_set_size(s_qr, 136);
                lv_qrcode_set_dark_color(s_qr, lv_color_hex(0x000000));
                lv_qrcode_set_light_color(s_qr, lv_color_hex(0xFFFFFF));
                lv_qrcode_set_quiet_zone(s_qr, true);
                lv_obj_set_pos(s_qr, 52, 72 - 27);
            }
            if (lv_qrcode_update(s_qr, value.qr_url, std::strlen(value.qr_url)) ==
                LV_RESULT_OK) s_qr_hash = hash;
        }
        if (s_qr) {
            if (value.qr_url[0]) lv_obj_remove_flag(s_qr, LV_OBJ_FLAG_HIDDEN);
            else lv_obj_add_flag(s_qr, LV_OBJ_FLAG_HIDDEN);
        }
        ui_pixel_label_set_text(
            s_message, value.qr_url[0] ? "使用百度网盘 App 扫码"
                                       : "正在获取授权二维码");
        ui_pixel_text_color(s_message, UI_TEXT_DIM);
        set_shown(s_login_status, value.status, 24);
        footer("扫码后在手机上确认", "凭据与令牌仅保存在本机");
    } else {
        lv_obj_remove_flag(s_message_card, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(s_message_mark, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(s_qr_frame, LV_OBJ_FLAG_HIDDEN);
        if (s_qr) lv_obj_add_flag(s_qr, LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_pos(s_message, 24, 112 - 27);
        lv_obj_set_size(s_message, 192, 56);
        set_shown(s_message, value.message, 0);
        ui_pixel_text_color(s_message, UI_TEXT);
        ui_pixel_label_set_text(s_login_status, "");
        lv_obj_set_style_border_color(
            s_message_card,
            lv_color_hex(value.can_retry ? UI_WARNING : UI_BORDER), 0);
        footer(value.can_retry ? "确定重试" : "",
               value.can_recover ? "长按确定返回目录" : "长按确定返回");
    }
}

void render_root(const Snapshot &value) {
    lv_obj_remove_flag(s_root_fixed, LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_pos(s_root_fixed, 12, 72 - 27);
    lv_obj_set_size(s_root_fixed, 216, 48);
    lv_obj_set_pos(s_root_all, 12, 127 - 27);
    lv_obj_set_size(s_root_all, 216, 40);
    lv_obj_set_pos(s_root_browse, 12, 173 - 27);
    lv_obj_set_size(s_root_browse, 216, 40);
    set_shown(s_root_fixed_name, value.fixed_name, 11);

    focus_card(s_root_fixed, value.selected == 0);
    focus_card(s_root_all, value.selected == 1);
    focus_card(s_root_browse, value.selected == 2);
    ui_pixel_bg_color(s_root_account,
                      value.selected == 3 ? UI_SURFACE_ALT : UI_SURFACE);
    ui_pixel_text_color(s_root_account_action,
                        value.selected == 3 ? UI_AMBER : UI_TEXT_DIM);
    lv_obj_set_style_border_width(s_root_account, value.selected == 3 ? 1 : 0, 0);
    lv_obj_set_style_border_color(s_root_account, lv_color_hex(UI_AMBER), 0);
    footer("上下选择 · 确定打开", "长按确定返回");
}

MiniIcon row_icon(RowKind kind, bool directory) {
    if (directory) return MiniIcon::Folder;
    switch (kind) {
        case RowKind::Pin: return MiniIcon::Pin;
        case RowKind::Prev: return MiniIcon::Up;
        case RowKind::Next: return MiniIcon::Down;
        case RowKind::Retry: return MiniIcon::Retry;
        default: return MiniIcon::Wave;
    }
}

void render_rows(const Snapshot &value) {
    set_shown(s_list_path, value.breadcrumb, 1);
    set_shown(s_list_title, value.title[0] ? value.title : "百度网盘", 2);
    set_shown(s_list_sub, value.loading ? "正在读取网盘…" : value.subtitle, 3);
    for (int row = 0; row < kVisibleRows; ++row) {
        if (row >= value.row_count) {
            lv_obj_add_flag(s_rows[row], LV_OBJ_FLAG_HIDDEN);
            continue;
        }
        lv_obj_remove_flag(s_rows[row], LV_OBJ_FLAG_HIDDEN);
        const bool selected = row == value.selected;
        const bool playing = row == value.playing;
        const RowKind kind = static_cast<RowKind>(value.row_kind[row]);
        const bool action = kind == RowKind::Pin || kind == RowKind::Prev ||
                            kind == RowKind::Next || kind == RowKind::Retry;
        const bool directory =
            kind == RowKind::File && value.row_directory[row];
        lv_obj_set_style_bg_opa(
            s_rows[row], selected ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
        ui_pixel_bg_color(s_rows[row], selected ? UI_SURFACE_ALT : UI_BG);
        lv_obj_set_style_bg_grad_color(s_rows[row], lv_color_hex(UI_BG), 0);
        lv_obj_set_style_border_width(s_rows[row], selected ? 1 : 0, 0);
        lv_obj_set_style_border_color(
            s_rows[row], lv_color_hex(UI_AMBER), 0);
        ui_pixel_bg_color(s_row_icon[row],
                          action ? UI_ACCENT
                                 : directory ? UI_SURFACE_ALT : UI_BG);
        ui_pixel_text_color(
            s_row_icon[row],
            directory ? UI_SECONDARY : action ? UI_ON_ACCENT : UI_ACCENT);
        lv_obj_set_user_data(
            s_row_icon[row],
            reinterpret_cast<void *>(
                static_cast<uintptr_t>(row_icon(kind, directory))));
        lv_obj_invalidate(s_row_icon[row]);
        if (playing) {
            lv_obj_remove_flag(s_row_badge_box[row], LV_OBJ_FLAG_HIDDEN);
            set_shown(s_row_badge[row], "当前", 4 + row);
            ui_pixel_bg_color(s_row_badge_box[row], UI_SUCCESS);
            ui_pixel_text_color(s_row_badge[row], UI_ON_ACCENT);
        } else {
            lv_obj_add_flag(s_row_badge_box[row], LV_OBJ_FLAG_HIDDEN);
        }
        set_shown(s_row_text[row], value.rows[row], 12 + row);
        lv_obj_set_width(s_row_text[row], playing ? 136 : 180);
        ui_pixel_text_color(s_row_text[row],
                            playing ? UI_ACCENT : selected ? UI_TEXT : UI_TEXT_DIM);
        lv_label_set_long_mode(
            s_row_text[row],
            selected ? LV_LABEL_LONG_MODE_SCROLL_CIRCULAR
                     : LV_LABEL_LONG_MODE_DOTS);
    }
    if (value.row_count == 0) {
        footer("", "长按确定返回");
        return;
    }
    const RowKind selected_kind =
        static_cast<RowKind>(value.row_kind[value.selected]);
    const char *selected = value.rows[value.selected];
    if (selected_kind == RowKind::Pin) {
        footer(std::strstr(selected, "取消") ? "确定取消固定" : "确定固定目录",
               "长按确定返回");
    } else if (selected_kind == RowKind::Prev ||
               selected_kind == RowKind::Next) {
        footer("确定翻页", "长按确定返回");
    } else if (selected_kind == RowKind::Retry) {
        footer("确定重试", "长按确定返回");
    } else if (selected_kind == RowKind::File &&
               value.row_directory[value.selected]) {
        footer("确定打开文件夹", "长按确定返回");
    } else if (selected_kind == RowKind::File &&
               value.row_playable[value.selected]) {
        footer("确定播放", "长按确定返回");
    } else {
        footer("确定打开", "长按确定返回");
    }
}

void draw_wave(lv_event_t *event) {
    lv_area_t area;
    lv_obj_get_coords(s_wave, &area);
    lv_draw_rect_dsc_t ink;
    lv_draw_rect_dsc_init(&ink);
    ink.bg_opa = LV_OPA_COVER;
    static constexpr uint8_t pattern[16] = {
        3, 7, 12, 5, 10, 15, 8, 13, 4, 9, 14, 6, 11, 5, 13, 8,
    };
    const bool active = player_active() && !player_buffering();
    const uint32_t phase = active ? (s_wave_elapsed / 160u) % 16u : 0;
    for (int i = 0; i < 16; ++i) {
        const int height = active ? pattern[(i + phase) % 16] : 3;
        const int x = area.x1 + 3 + i * 13;
        const lv_area_t bar = {x, area.y2 - height + 1, x + 4, area.y2};
        ink.bg_color = lv_color_hex(i % 4 == 0 ? UI_SECONDARY : UI_ACCENT);
        lv_draw_rect(lv_event_get_layer(event), &ink, &bar);
    }
}

void render_player(const Snapshot &value) {
    set_shown(s_now_name, value.now_name[0] ? value.now_name : "正在准备", 21);
    if (value.now_folder[0]) {
        lv_obj_remove_flag(s_now_folder, LV_OBJ_FLAG_HIDDEN);
        set_shown(s_now_folder, value.now_folder, 22);
    } else {
        lv_obj_add_flag(s_now_folder, LV_OBJ_FLAG_HIDDEN);
    }
    const uint32_t seconds = value.elapsed / 1000;
    char time[24];
    std::snprintf(time, sizeof(time), "已播放  %02lu:%02lu",
                  static_cast<unsigned long>(seconds / 60),
                  static_cast<unsigned long>(seconds % 60));
    ui_pixel_label_set_text(s_now_time, time);
    const bool active = player_active();
    const bool buffering = player_buffering();
    const bool paused = value.note[0] && std::strstr(value.note, "暂停");
    const bool preparing =
        value.note[0] && std::strstr(value.note, "获取下载地址");
    const bool fault = value.note[0] && !paused && !preparing;
    const char *state = buffering ? "缓冲中"
                        : active ? "播放中"
                        : paused ? "已暂停"
                        : preparing ? "准备中"
                        : fault ? "已中断"
                                : "已停止";
    ui_pixel_label_set_text(s_now_state, state);
    ui_pixel_bg_color(s_now_state_box,
                      buffering || fault ? UI_SURFACE_ALT
                                         : active ? UI_ACCENT : UI_SURFACE);
    ui_pixel_text_color(s_now_state,
                        active && !buffering ? UI_ON_ACCENT
                                             : fault ? UI_WARNING
                                                     : UI_TEXT);
    ui_pixel_label_set_text(s_control_main_glyph, active ? "II" : ">");
    ui_pixel_label_set_text(s_control_main_label,
                            active ? "暂停" : fault ? "重试" : "继续");
    if (fault) {
        lv_obj_remove_flag(s_now_note, LV_OBJ_FLAG_HIDDEN);
        set_shown(s_now_note, value.note, 23);
    } else {
        lv_obj_add_flag(s_now_note, LV_OBJ_FLAG_HIDDEN);
    }
    s_wave_elapsed = value.elapsed;
    lv_obj_invalidate(s_wave);
    footer("上下切歌 · 长按调音量", "长按确定返回");
}

void render() {
    if (!s_screen || !app_registry_screen_is_on()) return;
    const uint32_t now = lv_tick_get();
    status_bar(now);
    if (!model_lock(5)) return;
    Model &model = *reinterpret_cast<Model *>(audio_workspace::aux() +
        audio_workspace::radio::kCompressedBytes);
    if (model.revision == s_seen_revision &&
        model.page_id == s_seen_page && model.page_id != Page::Player) {
        model_unlock();
        return;
    }
    s_seen_revision = model.revision;
    s_seen_page = model.page_id;
    Snapshot value;
    snapshot(model, value);
    model_unlock();

    if (value.page == Page::Player) {
        show_only(s_player_group);
        render_player(value);
    } else if (value.page == Page::Root) {
        show_only(s_root_group);
        render_root(value);
    } else if (value.page == Page::List) {
        show_only(s_list_group);
        render_rows(value);
    } else {
        show_only(s_message_group);
        render_message(value);
    }
}

void timer_callback(lv_timer_t *timer) {
    lv_timer_set_period(timer, app_registry_screen_is_on() ? 100 : 1000);
    render();
}

void build_common() {
    s_screen = lv_obj_create(nullptr);
    ui_pixel_background(s_screen);
    lv_obj_set_style_bg_grad_color(s_screen, lv_color_hex(UI_SURFACE), 0);
    lv_obj_set_style_bg_grad_dir(s_screen, LV_GRAD_DIR_VER, 0);
    lv_obj_add_event_cb(s_screen, draw_atmosphere, LV_EVENT_DRAW_MAIN, nullptr);
    lv_obj_remove_flag(s_screen, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_t *top = ui_pixel_top_bar(s_screen);
    ui_pixel_wifi_bars_create(top, UI_STATUS_WIFI_X, 18, s_wifi);
    lv_obj_t *name = ui_pixel_label(top, "网盘音乐", &buddy_font_16, UI_TEXT);
    lv_obj_align(name, LV_ALIGN_LEFT_MID, 42, 0);
    s_battery = ui_pixel_battery_create(
        top, UI_STATUS_BATTERY_X, 6, UI_TEXT, &lv_font_montserrat_14);
    s_footer[0] = ui_pixel_footer(s_screen, "", "长按确定返回", &buddy_font_16);
    s_footer[1] = lv_obj_get_child(
        s_screen, lv_obj_get_index(s_footer[0]) + 1);
}

}  // namespace

void ui_create() {
    if (!bsp_lvgl_lock(1000)) return;
    build_common();

    s_message_group = group(s_screen);
    s_message_kicker = text(s_message_group, 12, 34, 216, 18, UI_ACCENT,
                            LV_TEXT_ALIGN_CENTER);
    s_message_card = panel(s_message_group, 12, 68, 216, 96, UI_SURFACE, 14);
    lv_obj_set_style_border_width(s_message_card, 1, 0);
    lv_obj_set_style_border_color(s_message_card, lv_color_hex(UI_BORDER), 0);
    lv_obj_set_style_bg_grad_color(
        s_message_card, lv_color_hex(UI_SURFACE_ALT), 0);
    lv_obj_set_style_bg_grad_dir(s_message_card, LV_GRAD_DIR_VER, 0);
    s_message_mark = panel(s_message_group, 108, 80, 24, 24, UI_ACCENT,
                           LV_RADIUS_CIRCLE);
    child_label(s_message_mark, "!", 0, 1, 24, 18, &launcher_font_12,
                UI_ON_ACCENT, LV_TEXT_ALIGN_CENTER);
    s_message = text(s_message_group, 24, 116, 192, 40, UI_TEXT,
                     LV_TEXT_ALIGN_CENTER, LV_LABEL_LONG_MODE_WRAP);
    s_login_status = text(s_message_group, 12, 240, 216, 18, UI_TEXT_DIM,
                          LV_TEXT_ALIGN_CENTER);
    s_qr_frame = panel(s_message_group, 48, 68, 144, 144,
                       ui_theme_color(UI_COLOR_PHOTO_TEXT), 14);
    lv_obj_add_flag(s_qr_frame, LV_OBJ_FLAG_HIDDEN);

    s_root_group = group(s_screen);
    lv_obj_t *root_title = text(s_root_group, 12, 40, 216, 22, UI_TEXT,
                                LV_TEXT_ALIGN_LEFT);
    lv_obj_set_style_text_font(root_title, &ui_font_20, 0);
    lv_obj_set_style_text_letter_space(root_title, UI_LS_TITLE, 0);
    ui_pixel_label_set_text(root_title, "今天听点什么？");

    s_root_fixed = panel(s_root_group, 12, 72, 216, 48, UI_SURFACE, 12);
    lv_obj_set_style_border_width(s_root_fixed, 1, 0);
    icon_box(s_root_fixed, 7, 7, 34, 34, UI_ACCENT, 10,
             MiniIcon::Pin, UI_ON_ACCENT);
    child_label(s_root_fixed, "固定目录", 49, 4, 150, 20,
                &buddy_font_16, UI_TEXT, LV_TEXT_ALIGN_LEFT);
    s_root_fixed_name = child_label(s_root_fixed, "", 49, 23, 146, 18,
                                    &buddy_font_16, UI_TEXT_DIM,
                                    LV_TEXT_ALIGN_LEFT);

    s_root_all = panel(s_root_group, 12, 127, 216, 40, UI_SURFACE, 10);
    lv_obj_set_style_border_width(s_root_all, 1, 0);
    icon_box(s_root_all, 7, 5, 30, 30, UI_ACCENT, 15,
             MiniIcon::Wave, UI_ON_ACCENT);
    child_label(s_root_all, "全部音频", 48, 10, 150, 20, &buddy_font_16,
                UI_TEXT, LV_TEXT_ALIGN_LEFT);

    s_root_browse = panel(s_root_group, 12, 173, 216, 40, UI_SURFACE, 10);
    lv_obj_set_style_border_width(s_root_browse, 1, 0);
    icon_box(s_root_browse, 7, 5, 30, 30, UI_SURFACE_ALT, 15,
             MiniIcon::Folder, UI_SECONDARY);
    child_label(s_root_browse, "浏览文件夹", 48, 10, 150, 20,
                &buddy_font_16, UI_TEXT, LV_TEXT_ALIGN_LEFT);

    s_root_account = panel(s_root_group, 12, 236, 216, 20, UI_SURFACE, 6);
    lv_obj_set_style_border_width(s_root_account, 0, 0);
    child_label(s_root_account, "账号已连接", 7, 1, 100, 18,
                &buddy_font_16, UI_TEXT_DIM, LV_TEXT_ALIGN_LEFT);
    s_root_account_action = child_label(s_root_account, "退出",
                                        170, 1, 38, 18, &buddy_font_16,
                                        UI_TEXT_DIM, LV_TEXT_ALIGN_RIGHT);

    s_list_group = group(s_screen);
    s_list_path = text(s_list_group, 12, 30, 216, 16, UI_ACCENT,
                       LV_TEXT_ALIGN_LEFT);
    s_list_title = text(s_list_group, 12, 49, 138, 20, UI_TEXT,
                        LV_TEXT_ALIGN_LEFT);
    s_list_sub = text(s_list_group, 150, 49, 78, 20, UI_TEXT_DIM,
                      LV_TEXT_ALIGN_RIGHT);
    for (int row = 0; row < kVisibleRows; ++row) {
        s_rows[row] = box(s_list_group, 12, kRowY + row * kRowStep,
                          216, kRowH, UI_SURFACE);
        lv_obj_set_style_radius(s_rows[row], 7, 0);
        lv_obj_set_style_border_width(s_rows[row], 1, 0);
        lv_obj_set_style_bg_grad_color(s_rows[row], lv_color_hex(UI_BG), 0);
        lv_obj_set_style_bg_grad_dir(s_rows[row], LV_GRAD_DIR_HOR, 0);
        s_row_icon[row] = icon_box(s_rows[row], 5, 2, 20, 20, UI_BG, 6,
                                   MiniIcon::Wave, UI_ACCENT);
        s_row_text[row] = ui_pixel_label(s_rows[row], "", &buddy_font_16,
                                         UI_TEXT_DIM);
        lv_obj_set_pos(s_row_text[row], 31, 2);
        lv_obj_set_size(s_row_text[row], 140, 20);
        lv_label_set_long_mode(s_row_text[row], LV_LABEL_LONG_MODE_DOTS);
        s_row_badge_box[row] = child_box(s_rows[row], 172, 4, 34, 18,
                                         UI_BG, 5);
        lv_obj_set_style_border_width(s_row_badge_box[row], 0, 0);
        s_row_badge[row] = child_label(s_row_badge_box[row], "", 0, 1, 34,
                                       14, &launcher_font_12, UI_TEXT_DIM,
                                       LV_TEXT_ALIGN_CENTER);
    }

    s_player_group = group(s_screen);
    lv_obj_t *art = panel(s_player_group, 76, 35, 88, 88,
                          UI_SURFACE_ALT, 22);
    lv_obj_set_style_border_width(art, 1, 0);
    lv_obj_set_style_border_color(art, lv_color_hex(UI_ACCENT), 0);
    lv_obj_set_style_bg_grad_color(art, lv_color_hex(UI_SURFACE), 0);
    lv_obj_set_style_bg_grad_dir(art, LV_GRAD_DIR_VER, 0);
    lv_obj_t *record =
        child_box(art, 14, 14, 60, 60, UI_BG, LV_RADIUS_CIRCLE);
    lv_obj_set_style_border_width(record, 1, 0);
    lv_obj_set_style_border_color(record, lv_color_hex(UI_ACCENT), 0);
    icon_box(record, 17, 17, 26, 26, UI_ACCENT, LV_RADIUS_CIRCLE,
             MiniIcon::Wave, UI_ON_ACCENT);
    s_now_name = text(s_player_group, 12, 127, 216, 20, UI_TEXT,
                      LV_TEXT_ALIGN_CENTER, LV_LABEL_LONG_MODE_SCROLL_CIRCULAR);
    s_now_folder = text(s_player_group, 12, 149, 216, 16, UI_TEXT_DIM,
                        LV_TEXT_ALIGN_CENTER);
    s_now_state_box = panel(s_player_group, 12, 171, 66, 18, UI_SURFACE, 9);
    s_now_state = text(s_player_group, 12, 171, 66, 18, UI_TEXT,
                       LV_TEXT_ALIGN_CENTER);
    s_now_time = text(s_player_group, 84, 171, 144, 18, UI_TEXT_DIM,
                      LV_TEXT_ALIGN_RIGHT);
    s_wave = panel(s_player_group, 12, 195, 216, 14, UI_BG, 0);
    lv_obj_add_event_cb(s_wave, draw_wave, LV_EVENT_DRAW_MAIN, nullptr);
    const uint32_t control_colors[3] = {UI_SURFACE_ALT, UI_ACCENT, UI_SURFACE_ALT};
    const char *control_glyphs[3] = {"|<", ">", ">|"};
    const char *control_texts[3] = {"上一首", "继续", "下一首"};
    for (int i = 0; i < 3; ++i) {
        const int x = 12 + i * 75;
        lv_obj_t *control = panel(s_player_group, x, 216, 66, 34,
                                  control_colors[i], 10);
        if (i != 1) lv_obj_set_style_border_width(control, 1, 0);
        lv_obj_t *control_glyph =
            child_label(control, control_glyphs[i], 0, 2, 66, 14,
                        &launcher_font_12,
                        i == 1 ? UI_ON_ACCENT : UI_TEXT,
                        LV_TEXT_ALIGN_CENTER);
        lv_obj_t *control_label =
            child_label(control, control_texts[i], 0, 16, 66, 17,
                        &buddy_font_16,
                        i == 1 ? UI_ON_ACCENT : UI_TEXT_DIM,
                        LV_TEXT_ALIGN_CENTER);
        if (i == 1) {
            s_control_main_glyph = control_glyph;
            s_control_main_label = control_label;
        }
    }
    s_now_note = text(s_player_group, 12, 252, 216, 16, UI_WARNING,
                       LV_TEXT_ALIGN_CENTER);

    std::memset(s_text_hash, 0, sizeof(s_text_hash));
    s_seen_revision = UINT32_MAX;
    s_seen_page = Page::Message;
    render();
    lv_screen_load(s_screen);
    s_timer = lv_timer_create(timer_callback, 100, nullptr);
    bsp_lvgl_unlock();
}

void ui_destroy() {
    if (!bsp_lvgl_lock(1000)) return;
    if (s_timer) {
        lv_timer_delete(s_timer);
        s_timer = nullptr;
    }
    if (s_screen) {
        lv_obj_delete(s_screen);
        s_screen = nullptr;
    }
    s_message_group = s_root_group = s_list_group = s_player_group = nullptr;
    s_qr = nullptr;
    s_qr_frame = nullptr;
    s_qr_hash = 0;
    s_message = s_message_kicker = s_message_card = s_message_mark = nullptr;
    s_login_status = nullptr;
    s_root_fixed = s_root_fixed_name = nullptr;
    s_root_all = s_root_browse = nullptr;
    s_root_account = s_root_account_action = nullptr;
    s_list_path = s_list_title = s_list_sub = nullptr;
    for (auto &item : s_rows) item = nullptr;
    for (auto &item : s_row_icon) item = nullptr;
    for (auto &item : s_row_badge_box) item = nullptr;
    for (auto &item : s_row_badge) item = nullptr;
    for (auto &item : s_row_text) item = nullptr;
    s_now_name = s_now_folder = s_now_state_box = s_now_state = s_now_time =
        s_wave = s_now_note = nullptr;
    s_control_main_glyph = s_control_main_label = nullptr;
    s_wave_elapsed = 0;
    s_seen_revision = UINT32_MAX;
    bsp_lvgl_unlock();
}

void ui_show_unavailable(const char *message) {
    if (!bsp_lvgl_lock(1000)) return;
    lv_obj_t *screen = lv_obj_create(nullptr);
    ui_pixel_background(screen);
    lv_obj_t *label = ui_pixel_label(screen, message, &buddy_font_16, UI_DANGER);
    lv_obj_set_width(label, 216);
    lv_label_set_long_mode(label, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(label, LV_ALIGN_CENTER, 0, 0);
    lv_screen_load(screen);
    bsp_lvgl_unlock();
}

}  // namespace baidu
