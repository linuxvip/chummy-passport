#include "apps/app_base.h"

#include "apps/baidu/baidu_api.h"
#include "apps/baidu/baidu_model.h"
#include "apps/baidu/baidu_player.h"
#include "apps/baidu/baidu_ui.h"
#include "audio_workspace.h"
#include "bsp_audio.h"
#include "bsp_button.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "launcher/app_registry.h"
#include "launcher/settings.h"
#include "ui/ui_palette.h"
#include "wifi_manager.h"

#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>

namespace baidu {
namespace {

constexpr char kTag[] = "baidu";
constexpr uint32_t kControllerStackBytes = 7168;
constexpr size_t kPageHistory = 32;

enum class CommandKind : uint8_t {
    Boot,
    Retry,
    OpenAll,
    OpenBrowse,
    OpenFixed,
    OpenSelected,
    PagePrev,
    PageNext,
    Back,
    Parent,
    BackRoot,
    Toggle,
    Next,
    Prev,
    Logout,
};

struct Command {
    CommandKind kind;
};

std::atomic<bool> s_active{false};
std::atomic<bool> s_shutdown{false};
std::atomic<bool> s_interrupt{false};
std::atomic<bool> s_task_running{false};
std::atomic<bool> s_pause_request{false};
QueueHandle_t s_queue;
SemaphoreHandle_t s_stopped;
SemaphoreHandle_t s_model_mutex;
TaskHandle_t s_task;
Client s_client;
bool s_player_ready;
bool s_owner;
int8_t s_playing_row = -1;
bool s_paused;
uint32_t s_last_position;
uint32_t s_page_starts[kPageHistory];
CommandKind s_retry_command = CommandKind::Boot;
Source s_retry_source = Source::AllAudio;
char s_retry_dir[kPathBytes] = "/";
int s_retry_page;
uint32_t s_retry_start;
bool s_volume_hold;
uint8_t s_volume_hold_value;

ListPage &fetch_page() {
    // The compressed stream FIFO is idle while a list request runs. Reusing it
    // avoids adding a 5 KiB .bss object to the C3's static RAM budget.
    static_assert(sizeof(ListPage) <= audio_workspace::radio::kCompressedBytes);
    return *reinterpret_cast<ListPage *>(audio_workspace::aux());
}

struct Guard {
    bool held = model_lock();
    ~Guard() {
        if (!held) return;
        model().revision++;
        model_unlock();
    }
};

bool shutting_down() {
    return s_shutdown.load(std::memory_order_acquire);
}

bool command_pending() {
    return s_queue && uxQueueMessagesWaiting(s_queue) > 0;
}

bool worker_cancelled() {
    return shutting_down() || s_interrupt.load(std::memory_order_acquire) ||
           command_pending();
}

bool player_interrupted() {
    return worker_cancelled();
}

bool post(CommandKind kind, bool interrupt = false) {
    if (!s_queue || shutting_down()) return false;
    const Command command{kind};
    const bool sent = xQueueSend(s_queue, &command, 0) == pdTRUE;
    if (sent && interrupt) s_interrupt.store(true, std::memory_order_release);
    return sent;
}

void set_message(const char *message, bool retry = false,
                 CommandKind retry_command = CommandKind::Boot) {
    Guard guard;
    if (!guard.held) return;
    Model &state = model();
    state.page_id = Page::Message;
    state.loading = false;
    state.can_retry = retry;
    std::snprintf(state.message, sizeof(state.message), "%s", message ? message : "");
    state.qr_url[0] = '\0';
    state.login_status[0] = '\0';
    s_retry_command = retry_command;
}

void set_retry_list(Source source, const char *dir, int page, uint32_t start) {
    s_retry_source = source;
    std::snprintf(s_retry_dir, sizeof(s_retry_dir), "%s", dir ? dir : "/");
    s_retry_page = page;
    s_retry_start = start;
}

void show_root(const char *note) {
    Guard guard;
    if (!guard.held) return;
    Model &state = model();
    state.page_id = Page::Root;
    state.loading = false;
    state.authorized = true;
    state.root_selected = 0;
    state.player_note[0] = '\0';
    std::snprintf(state.message, sizeof(state.message), "%s", note ? note : "");
}

bool load_list(Source source, const char *dir, int page, uint32_t start);
void start_login();

void refresh_fixed_dir() {
    std::string fixed;
    const bool have_fixed = load_fixed_dir(&fixed);
    Guard guard;
    if (!guard.held) return;
    std::snprintf(model().fixed_dir, sizeof(model().fixed_dir), "%s",
                  have_fixed ? fixed.c_str() : "");
}

void open_preferred() {
    if (model_lock()) {
        char fixed[kPathBytes];
        std::snprintf(fixed, sizeof(fixed), "%s", model().fixed_dir);
        model_unlock();
        if (fixed[0]) {
            load_list(Source::Directory, fixed, 0, 0);
            return;
        }
    }
    load_list(Source::AllAudio, "/", 0, 0);
}

const char *format_name(const char *name) {
    const char *dot = name ? std::strrchr(name, '.') : nullptr;
    if (!dot) return "";
    if (!strcasecmp(dot, ".mp3")) return "MP3";
    if (!strcasecmp(dot, ".m4a")) return "M4A";
    if (!strcasecmp(dot, ".aac")) return "AAC";
    if (!strcasecmp(dot, ".wav")) return "WAV";
    return "";
}

void set_playing_model(const File &file, int row) {
    Guard guard;
    if (!guard.held) return;
    Model &state = model();
    state.page_id = Page::Player;
    state.playing_row = static_cast<int8_t>(row);
    state.now_name[0] = state.now_folder[0] = state.now_format[0] = '\0';
    std::snprintf(state.now_name, sizeof(state.now_name), "%s", file.name);
    std::snprintf(state.now_folder, sizeof(state.now_folder), "%s", file.folder);
    std::snprintf(state.now_format, sizeof(state.now_format), "%s",
                  format_name(file.name));
    std::snprintf(state.player_note, sizeof(state.player_note), "正在获取下载地址");
}

void set_player_note(const char *note) {
    Guard guard;
    if (!guard.held) return;
    std::snprintf(model().player_note, sizeof(model().player_note), "%s",
                  note ? note : "");
}

int next_playable_after(int current, int direction) {
    Guard guard;
    if (!guard.held) return -1;
    const Model &state = model();
    for (int row = current + direction;
         row >= 0 && row < state.list.count; row += direction) {
        if (state.list.files[row].playable) return row;
    }
    return -1;
}

int first_playable() {
    Guard guard;
    if (!guard.held) return -1;
    const Model &state = model();
    for (int row = 0; row < state.list.count; ++row)
        if (state.list.files[row].playable) return row;
    return -1;
}

int next_track_after_current() {
    int next = next_playable_after(s_playing_row, 1);
    if (next >= 0) return next;

    Source source;
    char dir[kPathBytes];
    int page;
    uint32_t start;
    bool more;
    if (!model_lock()) return -1;
    source = model().list.source;
    std::snprintf(dir, sizeof(dir), "%s", model().list.dir);
    page = model().list.page + 1;
    start = model().list.next_start;
    more = model().list.has_more;
    model_unlock();
    if (!more || !load_list(source, dir, page, start)) return -1;
    next = first_playable();
    s_playing_row = static_cast<int8_t>(next);
    return next;
}

bool play_row(int row, uint32_t start_offset = 0) {
    int current = row;
    uint32_t offset = start_offset;
    for (;;) {
        File file;
        if (!model_lock()) return false;
        if (current < 0 || current >= model().list.count ||
            !model().list.files[current].playable) {
            model_unlock();
            return false;
        }
        file = model().list.files[current];
        model_unlock();

        if (!file.playable || worker_cancelled()) return false;
        s_playing_row = static_cast<int8_t>(current);
        s_paused = false;
        s_last_position = 0;
        set_playing_model(file, current);

        std::string url;
        Result link = s_client.download_link(file.fs_id, &url);
        if (link == Result::Cancelled) return false;
        if (link == Result::Unauthorized) {
            set_message("百度授权已失效，正在重新授权", false);
            s_paused = true;
            start_login();
            return false;
        }
        if (link != Result::Ok) {
            set_player_note(s_client.error().empty()
                                ? "下载地址获取失败"
                                : s_client.error().c_str());
            s_paused = true;
            return false;
        }

        if (esp_get_free_heap_size() < 36 * 1024 ||
            heap_caps_get_largest_free_block(MALLOC_CAP_8BIT) < 24 * 1024) {
            set_player_note("内存不足");
            s_paused = true;
            return false;
        }
        set_player_note("");
        const bool resumable = !strcasecmp(format_name(file.name), "MP3") ||
                               !strcasecmp(format_name(file.name), "AAC");
        if (!resumable) offset = 0;
        const PlayRequest request{url.c_str(), offset, player_interrupted};
        const PlayOutcome outcome = play(request, model().tasks);
        s_last_position = outcome.position;

        if (outcome.end == PlayEnd::Interrupted) {
            s_paused = true;
            set_player_note("已暂停");
            return false;
        }
        if (outcome.end == PlayEnd::NoMemory) {
            set_player_note("内存不足");
            s_paused = true;
            return false;
        }
        if (outcome.end == PlayEnd::Expired) {
            set_player_note("下载地址已失效");
            s_paused = true;
            return false;
        }
        if (outcome.end == PlayEnd::NetworkLost) {
            set_player_note("网络中断");
            s_paused = true;
            return false;
        }
        if (outcome.end == PlayEnd::Failed) {
            set_player_note("无法解码");
            s_paused = true;
            return false;
        }

        const int next = next_track_after_current();
        if (next < 0 || worker_cancelled()) {
            s_paused = true;
            set_player_note("播放结束");
            return false;
        }
        current = next;
        offset = 0;
    }
}

void start_login() {
    {
        Guard guard;
        if (!guard.held) return;
        Model &state = model();
        state.page_id = Page::Login;
        state.loading = true;
        state.can_retry = false;
        state.qr_url[0] = '\0';
        std::snprintf(state.login_status, sizeof(state.login_status), "正在获取授权码");
    }
    if (!s_client.initialize()) {
        set_message(s_client.error().c_str());
        return;
    }
    if (!WifiManager::GetInstance().IsConnected()) {
        set_message("请先连接 Wi-Fi，再打开网盘音乐", true, CommandKind::Boot);
        return;
    }

    for (int round = 0; round < 3; ++round) {
        DeviceCode code;
        Result result = s_client.device_code(&code);
        if (result == Result::Cancelled || worker_cancelled()) return;
        if (result != Result::Ok) {
            set_message(s_client.error().c_str(), true, CommandKind::Boot);
            return;
        }
        {
            Guard guard;
            if (!guard.held) return;
            Model &state = model();
            std::snprintf(state.qr_url, sizeof(state.qr_url), "%s", code.qr_url);
            std::snprintf(state.login_status, sizeof(state.login_status),
                          "等待百度网盘 App 确认");
        }

        const int64_t deadline =
            esp_timer_get_time() + static_cast<int64_t>(code.expires_seconds) * 1000000;
        int network_errors = 0;
        while (esp_timer_get_time() < deadline && !worker_cancelled()) {
            for (int second = 0; second < code.interval_seconds; ++second) {
                if (worker_cancelled()) return;
                vTaskDelay(pdMS_TO_TICKS(1000));
            }
            Tokens tokens;
            result = s_client.poll_device_token(code.device_code, &tokens);
            if (result == Result::Pending) continue;
            if (result == Result::Cancelled) return;
            if (result == Result::Network) {
                if (++network_errors >= 3) break;
                continue;
            }
            if (result == Result::Ok) {
                {
                    Guard guard;
                    if (!guard.held) return;
                    model().authorized = true;
                    model().configured = true;
                }
                open_preferred();
                return;
            }
            break;
        }
        if (worker_cancelled()) return;
    }
    set_message("百度授权码已过期，请按确定重新获取", true, CommandKind::Boot);
}

bool load_list(Source source, const char *dir, int page, uint32_t start) {
    if (worker_cancelled()) return false;
    {
        Guard guard;
        if (!guard.held) return false;
        Model &state = model();
        state.page_id = Page::List;
        state.loading = true;
        state.list_selected = 0;
        state.list.source = source;
        state.list.page = page;
        state.list.start = start;
        std::snprintf(state.list.dir, sizeof(state.list.dir), "%s",
                      source == Source::AllAudio ? "/" : (dir ? dir : "/"));
    }
    set_retry_list(source, dir, page, start);
    ListPage &result = fetch_page();
    const Result status = s_client.list(source, dir, page, start, &result);
    if (status == Result::Cancelled) return false;
    if (status == Result::Unauthorized || status == Result::NotConfigured) {
        start_login();
        return false;
    }
    if (status != Result::Ok) {
        set_message(s_client.error().empty()
                        ? "读取网盘失败，请按确定重试"
                        : s_client.error().c_str(),
                    true, CommandKind::Retry);
        return false;
    }
    if (page >= 0 && page < static_cast<int>(kPageHistory))
        s_page_starts[page] = start;
    {
        Guard guard;
        if (!guard.held) return false;
        Model &state = model();
        state.list = result;
        state.page_id = Page::List;
        state.loading = false;
        state.list_selected = 0;
        state.playing_row = -1;
        s_playing_row = -1;
    }
    return true;
}

void toggle_fixed_current() {
    Source source;
    char path[kPathBytes];
    bool already_fixed = false;
    if (!model_lock()) return;
    source = model().list.source;
    std::snprintf(path, sizeof(path), "%s", model().list.dir);
    already_fixed = !std::strcmp(model().fixed_dir, path);
    model_unlock();
    if (source != Source::Directory || path[0] != '/' || !path[1]) return;

    if (already_fixed) {
        clear_fixed_dir();
    } else if (!save_fixed_dir(path)) {
        set_message("固定目录保存失败，请稍后重试");
        return;
    }
    {
        Guard guard;
        if (!guard.held) return;
        std::snprintf(model().fixed_dir, sizeof(model().fixed_dir), "%s",
                      already_fixed ? "" : path);
    }
    char note[128];
    const char *name = std::strrchr(path, '/');
    name = name && name[1] ? name + 1 : path;
    std::snprintf(note, sizeof(note), already_fixed ? "已取消固定目录"
                                                     : "已固定：%.48s", name);
    show_root(note);
}

void open_selected() {
    int selected = 0;
    int file_index = -1;
    RowKind kind = RowKind::None;
    Source source;
    char dir[kPathBytes];
    int page;
    uint32_t start;
    bool has_more;
    if (!model_lock()) return;
    selected = model().list_selected;
    source = model().list.source;
    std::snprintf(dir, sizeof(dir), "%s", model().list.dir);
    page = model().list.page;
    start = model().list.start;
    has_more = model().list.has_more;
    kind = list_row(model(), selected, &file_index);
    File file;
    if (kind == RowKind::File && file_index >= 0)
        file = model().list.files[file_index];
    model_unlock();

    if (kind == RowKind::Pin) {
        toggle_fixed_current();
    } else if (kind == RowKind::Prev) {
        if (page > 0 && page - 1 < static_cast<int>(kPageHistory))
            load_list(source, dir, page - 1, s_page_starts[page - 1]);
        else
            load_list(source, dir, 0, 0);
    } else if (kind == RowKind::Next && has_more) {
        uint32_t next_start = 0;
        if (model_lock()) {
            next_start = model().list.next_start;
            model_unlock();
        }
        load_list(source, dir, page + 1, next_start);
    } else if (kind == RowKind::Retry) {
        load_list(source, dir, page, start);
    } else if (kind == RowKind::File) {
        if (file.is_dir) {
            char child[kPathBytes];
            if (file.path[0])
                std::snprintf(child, sizeof(child), "%s", file.path);
            else if (std::snprintf(child, sizeof(child), "%s%s%s",
                                   !std::strcmp(dir, "/") ? "" : dir,
                                   !std::strcmp(dir, "/") ? "" : "/",
                                   file.name) <= 0)
                child[0] = '\0';
            if (!child[0] || std::strlen(child) >= sizeof(child))
                set_message("目录路径过长");
            else
                load_list(Source::Directory, child, 0, 0);
        } else if (file.playable && file_index >= 0) {
            play_row(file_index);
        }
    }
}

void go_parent() {
    Source source;
    char current[kPathBytes];
    if (!model_lock()) return;
    source = model().list.source;
    std::snprintf(current, sizeof(current), "%s", model().list.dir);
    model_unlock();
    if (source != Source::Directory || !std::strcmp(current, "/")) {
        show_root(nullptr);
        return;
    }
    char parent[kPathBytes];
    std::snprintf(parent, sizeof(parent), "%s", current);
    char *slash = std::strrchr(parent, '/');
    if (!slash || slash == parent) std::snprintf(parent, sizeof(parent), "/");
    else *slash = '\0';
    load_list(Source::Directory, parent, 0, 0);
}

void toggle_pause() {
    if (s_pause_request.exchange(false, std::memory_order_acq_rel)) {
        if (model_lock()) {
            s_paused = true;
            std::snprintf(model().player_note, sizeof(model().player_note),
                          "已暂停");
            model_unlock();
        }
        return;
    }
    if (!model_lock()) return;
    const bool paused = s_paused;
    const int row = s_playing_row;
    model().player_note[0] = '\0';
    model_unlock();
    if (!paused) return;
    if (row >= 0) {
        s_paused = false;
        char name[kNameBytes]{};
        if (model_lock()) {
            if (row < model().list.count)
                std::snprintf(name, sizeof(name), "%s",
                              model().list.files[row].name);
            model_unlock();
        }
        const uint32_t offset = !strcasecmp(format_name(name), "MP3") ||
                                !strcasecmp(format_name(name), "AAC")
            ? s_last_position : 0;
        play_row(row, offset);
    }
}

void dispatch(const Command &command) {
    switch (command.kind) {
        case CommandKind::Boot:
            s_client.set_cancel([](void *) { return worker_cancelled(); }, nullptr);
            if (!s_client.initialize()) {
                set_message(s_client.error().c_str());
            } else if (!WifiManager::GetInstance().IsConnected()) {
                set_message("请先连接 Wi-Fi，再打开网盘音乐", true,
                            CommandKind::Boot);
            } else if (s_client.authorized()) {
                refresh_fixed_dir();
                open_preferred();
            } else {
                refresh_fixed_dir();
                start_login();
            }
            break;
        case CommandKind::Retry:
            if (s_retry_command == CommandKind::Retry) {
                load_list(s_retry_source, s_retry_dir, s_retry_page, s_retry_start);
            } else if (s_retry_command == CommandKind::OpenAll) {
                open_selected();
            } else {
                dispatch(Command{CommandKind::Boot});
            }
            break;
        case CommandKind::OpenAll:
            load_list(Source::AllAudio, "/", 0, 0);
            break;
        case CommandKind::OpenBrowse:
            load_list(Source::Directory, "/", 0, 0);
            break;
        case CommandKind::OpenFixed: {
            char fixed[kPathBytes] = {};
            if (model_lock()) {
                std::snprintf(fixed, sizeof(fixed), "%s", model().fixed_dir);
                model_unlock();
            }
            if (fixed[0]) load_list(Source::Directory, fixed, 0, 0);
            else load_list(Source::Directory, "/", 0, 0);
            break;
        }
        case CommandKind::OpenSelected:
            open_selected();
            break;
        case CommandKind::PagePrev: {
            Source source;
            char dir[kPathBytes];
            int page = 0;
            if (!model_lock()) break;
            source = model().list.source;
            std::snprintf(dir, sizeof(dir), "%s", model().list.dir);
            page = model().list.page;
            model_unlock();
            if (page > 0 && page - 1 < static_cast<int>(kPageHistory))
                load_list(source, dir, page - 1, s_page_starts[page - 1]);
            else if (page > 0)
                load_list(source, dir, 0, 0);
            break;
        }
        case CommandKind::PageNext: {
            Source source;
            char dir[kPathBytes];
            int page = 0;
            uint32_t start = 0;
            bool more = false;
            if (!model_lock()) break;
            source = model().list.source;
            std::snprintf(dir, sizeof(dir), "%s", model().list.dir);
            page = model().list.page;
            start = model().list.next_start;
            more = model().list.has_more;
            model_unlock();
            if (more) load_list(source, dir, page + 1, start);
            break;
        }
        case CommandKind::Back:
            if (model_lock()) {
                model().page_id = Page::List;
                std::snprintf(model().player_note, sizeof(model().player_note),
                              "已暂停");
                model_unlock();
            }
            s_paused = true;
            break;
        case CommandKind::Parent:
            go_parent();
            break;
        case CommandKind::BackRoot:
            show_root(nullptr);
            break;
        case CommandKind::Toggle:
            toggle_pause();
            break;
        case CommandKind::Next:
        {
            const int next = next_track_after_current();
            if (next >= 0) play_row(next);
            break;
        }
        case CommandKind::Prev: {
            int row = next_playable_after(s_playing_row, -1);
            if (row >= 0) play_row(row);
            else if (s_playing_row >= 0) play_row(s_playing_row);
            break;
        }
        case CommandKind::Logout:
            s_client.logout();
            clear_fixed_dir();
            s_playing_row = -1;
            s_paused = false;
            {
                Guard guard;
                if (guard.held) {
                    model().authorized = false;
                    model().root_selected = 0;
                    model().fixed_dir[0] = '\0';
                }
            }
            start_login();
            break;
    }
}

void controller_task(void *) {
    s_task_running.store(true, std::memory_order_release);
    dispatch(Command{CommandKind::Boot});
    Command command;
    while (!shutting_down()) {
        s_interrupt.store(false, std::memory_order_release);
        if (xQueueReceive(s_queue, &command, pdMS_TO_TICKS(250)) != pdTRUE) continue;
        dispatch(command);
    }
    s_task_running.store(false, std::memory_order_release);
    xSemaphoreGive(s_stopped);
    vTaskSuspend(nullptr);
}

void release_all() {
    if (s_task) {
        vTaskDelete(s_task);
        s_task = nullptr;
    }
    if (s_player_ready) {
        player_deinit();
        s_player_ready = false;
    }
    if (s_queue) {
        vQueueDelete(s_queue);
        s_queue = nullptr;
    }
    if (s_stopped) {
        vSemaphoreDelete(s_stopped);
        s_stopped = nullptr;
    }
    if (s_model_mutex) {
        vSemaphoreDelete(s_model_mutex);
        s_model_mutex = nullptr;
    }
    if (s_owner) audio_workspace::release(audio_workspace::Owner::Baidu);
    s_owner = false;
    s_task_running.store(false, std::memory_order_release);
}

bool volume_key(uint8_t button, app_btn_event_t event) {
    if (button != BSP_BTN_UP && button != BSP_BTN_DOWN) return false;
    if (event == BTN_EVT_LONG) {
        if (app_registry_get_active() != APP_ID_BAIDU) return false;
        s_volume_hold = true;
        s_volume_hold_value = bsp_audio_get_master_volume();
    }
    if ((event == BTN_EVT_LONG || event == BTN_EVT_LONG_REPEAT) && s_volume_hold) {
        s_volume_hold_value = static_cast<uint8_t>(
            std::clamp<int>(static_cast<int>(s_volume_hold_value) +
                                (button == BSP_BTN_UP ? 10 : -10),
                            0, 100));
        bsp_audio_set_master_volume(s_volume_hold_value);
        return true;
    }
    if ((event == BTN_EVT_LONG_UP || event == BTN_EVT_RELEASE) && s_volume_hold) {
        settings_set_volume(s_volume_hold_value);
        s_volume_hold = false;
        return true;
    }
    return false;
}

void app_init() {}

void app_start() {
    if (s_task_running.load(std::memory_order_acquire)) {
        ui_show_unavailable("上次的网盘播放仍在退出，请稍后再试");
        return;
    }
    s_shutdown.store(false);
    s_interrupt.store(false);
    s_pause_request.store(false);
    s_volume_hold = false;
    s_playing_row = -1;
    s_paused = false;
    s_owner = audio_workspace::acquire(audio_workspace::Owner::Baidu);
    if (!s_owner) {
        ui_show_unavailable("音频资源被占用，请稍后再试");
        return;
    }
    static_assert(sizeof(Model) <= audio_workspace::music::kModelBytes);
    std::memset(audio_workspace::aux() + audio_workspace::radio::kCompressedBytes,
                0, audio_workspace::music::kModelBytes);
    s_model_mutex = xSemaphoreCreateMutex();
    s_stopped = xSemaphoreCreateBinary();
    s_queue = xQueueCreate(8, sizeof(Command));
    s_player_ready = s_model_mutex && s_stopped && s_queue && player_init();
    if (!s_player_ready) {
        ESP_LOGE(kTag, "Start failed free=%u largest=%u",
                 static_cast<unsigned>(esp_get_free_heap_size()),
                 static_cast<unsigned>(heap_caps_get_largest_free_block(
                     MALLOC_CAP_8BIT)));
        release_all();
        ui_show_unavailable("内存不足，请稍后再试");
        return;
    }
    ui_create();
    s_active.store(true);
    s_task = xTaskCreateStatic(
        controller_task, "baidu", kControllerStackBytes, nullptr, 6,
        reinterpret_cast<StackType_t *>(audio_workspace::storage),
        reinterpret_cast<StaticTask_t *>(model().tasks.controller_tcb));
    if (!s_task) {
        s_active.store(false);
        ui_destroy();
        release_all();
        ui_show_unavailable("启动失败，请稍后再试");
    }
}

bool app_prepare_stop() {
    s_active.store(false);
    s_shutdown.store(true, std::memory_order_release);
    s_interrupt.store(true, std::memory_order_release);
    return !s_task_running.load(std::memory_order_acquire);
}

void app_stop() {
    app_prepare_stop();
    for (int waited = 0; s_task_running.load() && waited < 8000; waited += 50)
        vTaskDelay(pdMS_TO_TICKS(50));
    ui_destroy();
    if (s_task_running.load()) {
        ESP_LOGE(kTag, "Controller did not stop; retaining its resources");
        return;
    }
    if (s_stopped) xSemaphoreTake(s_stopped, 0);
    release_all();
}

bool app_on_back() {
    if (!s_active.load()) return false;
    Page page;
    bool has_fixed = false;
    if (!model_lock(200)) return true;
    page = model().page_id;
    has_fixed = model().fixed_dir[0] != '\0';
    model_unlock();
    if (page == Page::Player) {
        s_pause_request.store(false);
        post(CommandKind::Back);
        return true;
    }
    if (page == Page::List) {
        Source source;
        char dir[kPathBytes];
        if (!model_lock(200)) return true;
        source = model().list.source;
        std::snprintf(dir, sizeof(dir), "%s", model().list.dir);
        model_unlock();
        if (source == Source::Directory && std::strcmp(dir, "/"))
            post(CommandKind::Parent);
        else
            post(CommandKind::BackRoot);
        return true;
    }
    if (page == Page::Message && has_fixed) {
        show_root("固定目录读取失败，可浏览后重新固定");
        return true;
    }
    return false;
}

void app_on_key(uint8_t button, app_btn_event_t event, uint16_t) {
    if (!s_active.load()) return;
    if (volume_key(button, event)) return;
    if (event != BTN_EVT_CLICK) return;

    Page page;
    if (!model_lock(200)) return;
    page = model().page_id;
    if (page == Page::Root) {
        if (button == BSP_BTN_UP || button == BSP_BTN_DOWN) {
            const int count = root_row_count(model());
            model().root_selected = static_cast<uint8_t>(
                (model().root_selected + (button == BSP_BTN_UP ? count - 1 : 1)) %
                count);
            model().revision++;
            model_unlock();
            return;
        }
        const uint8_t selected = model().root_selected;
        model_unlock();
        if (button == BSP_BTN_OK) {
            if (selected == 0) post(CommandKind::OpenFixed);
            else if (selected == 1) post(CommandKind::OpenAll);
            else if (selected == 2) post(CommandKind::OpenBrowse);
            else post(CommandKind::Logout, true);
        }
        return;
    }
    if (page == Page::List) {
        const int count = list_row_count(model());
        if ((button == BSP_BTN_UP || button == BSP_BTN_DOWN) && count > 0) {
            int selected = model().list_selected;
            selected = (selected + (button == BSP_BTN_UP ? count - 1 : 1)) % count;
            model().list_selected = static_cast<uint8_t>(selected);
            model().revision++;
        } else if (button == BSP_BTN_OK) {
            model_unlock();
            post(CommandKind::OpenSelected);
            return;
        }
        model_unlock();
        return;
    }
    if (page == Page::Message) {
        const bool retry = model().can_retry;
        model_unlock();
        if (button == BSP_BTN_OK && retry) post(CommandKind::Retry);
        return;
    }
    if (page == Page::Player) {
        model_unlock();
        if (button == BSP_BTN_OK) {
            if (player_active()) s_pause_request.store(true);
            post(CommandKind::Toggle, true);
        } else if (button == BSP_BTN_UP) {
            post(CommandKind::Prev, true);
        } else if (button == BSP_BTN_DOWN) {
            post(CommandKind::Next, true);
        }
        return;
    }
    model_unlock();
}

}  // namespace

Model &model() {
    return *reinterpret_cast<Model *>(
        audio_workspace::aux() + audio_workspace::radio::kCompressedBytes);
}

bool model_lock(uint32_t timeout_ms) {
    return s_model_mutex &&
           xSemaphoreTake(s_model_mutex, pdMS_TO_TICKS(timeout_ms)) == pdTRUE;
}

void model_unlock() {
    if (s_model_mutex) xSemaphoreGive(s_model_mutex);
}

}  // namespace baidu

extern const passport_app_t g_baidu_app;
const passport_app_t g_baidu_app = {
    .id = APP_ID_BAIDU,
    .name = "网盘音乐",
    .en_name = "NETDISK",
    .desc = "扫码播放在线网盘音乐",
    .tag = "Wi-Fi",
    .theme_color = 0x2D7DFF,
    .init = baidu::app_init,
    .start = baidu::app_start,
    .stop = baidu::app_stop,
    .on_key = baidu::app_on_key,
    .prepare_stop = baidu::app_prepare_stop,
    .on_back = baidu::app_on_back,
};
