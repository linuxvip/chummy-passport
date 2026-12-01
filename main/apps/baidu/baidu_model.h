#pragma once

#include "apps/baidu/baidu_api.h"
#include "apps/baidu/baidu_player.h"

#include <cstddef>
#include <cstdint>

namespace baidu {

enum class Page : uint8_t { Message, Login, Root, List, Player };

constexpr int kVisibleRows = 6;

struct Model {
    PlayerTasks tasks;
    ListPage list;
    Page page_id = Page::Message;
    bool configured = false;
    bool authorized = false;
    bool loading = false;
    bool can_retry = false;
    uint8_t root_selected = 0;
    uint8_t list_selected = 0;
    int8_t playing_row = -1;
    char message[128] = {};
    char fixed_dir[kPathBytes] = {};
    char qr_url[kPathBytes] = {};
    char login_status[64] = {};
    char now_name[kNameBytes] = {};
    char now_folder[kFolderBytes] = {};
    char now_format[8] = {};
    char player_note[96] = {};
    uint32_t revision = 0;
};

Model &model();
bool model_lock(uint32_t timeout_ms = 1000);
void model_unlock();

enum class RowKind : uint8_t { None, Prev, Pin, File, Next, Retry };

inline bool list_has_prev(const Model &model) { return model.list.page > 0; }

inline bool list_can_pin(const Model &model) {
    return model.list.source == Source::Directory && model.list.dir[0] &&
           model.list.dir[1];
}

inline int root_row_count(const Model &model) {
    (void)model;
    return 4;
}

inline int list_row_count(const Model &model) {
    if (model.loading) return 0;
    if (model.list.count == 0 && !list_can_pin(model)) return 1;
    return (list_has_prev(model) ? 1 : 0) + (list_can_pin(model) ? 1 : 0) +
           model.list.count +
           (model.list.has_more ? 1 : 0);
}

inline RowKind list_row(const Model &model, int row, int *file_index) {
    if (model.loading) return RowKind::None;
    int cursor = row;
    if (list_has_prev(model)) {
        if (cursor == 0) return RowKind::Prev;
        --cursor;
    }
    if (list_can_pin(model)) {
        if (cursor == 0) return RowKind::Pin;
        --cursor;
    }
    if (model.list.count == 0) return cursor == 0 ? RowKind::Retry : RowKind::None;
    if (cursor >= 0 && cursor < model.list.count) {
        if (file_index) *file_index = cursor;
        return RowKind::File;
    }
    if (cursor == model.list.count && model.list.has_more) return RowKind::Next;
    return RowKind::None;
}

}  // namespace baidu
