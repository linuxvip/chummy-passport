#include "apps/baidu/baidu_player.h"

#include "apps/radio/radio_source.h"
#include "apps/radio/radio_stream_buffer.h"
#include "audio_workspace.h"
#include "bsp_audio.h"

#include "decoder/esp_audio_dec_default.h"
#include "simple_dec/esp_audio_simple_dec.h"
#include "simple_dec/esp_audio_simple_dec_default.h"

#include <algorithm>
#include <atomic>
#include <cstring>

namespace baidu {
namespace {

constexpr std::size_t kInputSize = 1024;
constexpr std::size_t kOutputSize = 8192;
constexpr std::size_t kReaderStackBytes = 6144;
constexpr std::size_t kMusicStackBytes = 7168;
static_assert(kMusicStackBytes + kInputSize + kOutputSize + kReaderStackBytes <=
              audio_workspace::kRealtimeBytes);
static_assert(sizeof(StaticTask_t) <= sizeof(PlayerTasks::controller_tcb));
static_assert(sizeof(StaticTask_t) <= sizeof(PlayerTasks::reader_tcb));

std::atomic<uint32_t> s_elapsed_ms{0};
std::atomic<bool> s_buffering{false};
std::atomic<bool> s_active{false};
bool s_registered = false;

struct Reader {
    radio_stream::Buffer buffer;
    RadioSource &source;
    std::atomic<bool> stop{false};
    std::atomic<bool> finished{false};
    Reader(uint8_t *storage, std::size_t capacity, RadioSource &http)
        : buffer(storage, capacity), source(http) {}
};

void reader_task(void *argument) {
    auto &reader = *static_cast<Reader *>(argument);
    unsigned empty_reads = 0;
    while (!reader.stop.load(std::memory_order_acquire)) {
        std::size_t room = 0;
        uint8_t *target = reader.buffer.write_data(room);
        if (!room) {
            vTaskDelay(pdMS_TO_TICKS(5));
            continue;
        }
        const int received =
            reader.source.read(target, std::min<std::size_t>(room, kInputSize));
        if (received < 0) break;
        if (!received) {
            if (reader.source.complete() || ++empty_reads > 3) break;
            vTaskDelay(pdMS_TO_TICKS(20));
            continue;
        }
        empty_reads = 0;
        reader.buffer.commit(static_cast<std::size_t>(received));
    }
    reader.finished.store(true, std::memory_order_release);
    vTaskSuspend(nullptr);
}

std::size_t downmix_to_mono(uint8_t *pcm, std::size_t bytes, uint8_t channels) {
    if (channels <= 1) return bytes & ~static_cast<std::size_t>(1);
    auto *samples = reinterpret_cast<int16_t *>(pcm);
    const std::size_t frames = bytes / (sizeof(int16_t) * channels);
    for (std::size_t frame = 0; frame < frames; ++frame) {
        int32_t mixed = 0;
        for (uint8_t channel = 0; channel < channels; ++channel)
            mixed += samples[frame * channels + channel];
        samples[frame] = static_cast<int16_t>(mixed / channels);
    }
    return frames * sizeof(int16_t);
}

}  // namespace

bool player_init() {
    if (bsp_audio_init_playback() != ESP_OK) return false;
    if (esp_audio_dec_register_default() != ESP_AUDIO_ERR_OK) {
        bsp_audio_deinit();
        return false;
    }
    if (esp_audio_simple_dec_register_default() != ESP_AUDIO_ERR_OK) {
        esp_audio_dec_unregister_default();
        bsp_audio_deinit();
        return false;
    }
    s_registered = true;
    bsp_audio_set_volume(100);
    return true;
}

void player_deinit() {
    if (s_registered) {
        esp_audio_simple_dec_unregister_default();
        esp_audio_dec_unregister_default();
        s_registered = false;
    }
    bsp_audio_deinit();
}

uint32_t player_elapsed_ms() {
    return s_elapsed_ms.load(std::memory_order_relaxed);
}

bool player_buffering() {
    return s_buffering.load(std::memory_order_relaxed);
}

bool player_active() {
    return s_active.load(std::memory_order_relaxed);
}

PlayOutcome play(const PlayRequest &request, PlayerTasks &tasks) {
    PlayOutcome outcome{PlayEnd::Failed, request.offset, false};
    s_active.store(true, std::memory_order_relaxed);
    s_elapsed_ms.store(0, std::memory_order_relaxed);
    s_buffering.store(true, std::memory_order_relaxed);

    struct Cancel {
        std::atomic<bool> stop{false};
        bool (*interrupted)();
    } cancel;
    cancel.interrupted = request.interrupted;

    RadioSource source([](void *context) {
        auto &state = *static_cast<Cancel *>(context);
        return state.stop.load(std::memory_order_acquire) || state.interrupted();
    }, &cancel);
    source.set_client("pan.baidu.com", nullptr, 2048);
    if (!source.open(request.url, request.offset)) {
        const int status = source.status();
        outcome.end = request.interrupted() ? PlayEnd::Interrupted
            : source.oom() ? PlayEnd::NoMemory
            : (status == 403 || status == 404 || status == 410 || status == 416)
                ? PlayEnd::Expired
            : PlayEnd::NetworkLost;
        s_buffering.store(false, std::memory_order_relaxed);
        s_active.store(false, std::memory_order_relaxed);
        return outcome;
    }

    const uint32_t offset = source.status() == 206 ? request.offset : 0;
    outcome.position = offset;
    esp_audio_simple_dec_cfg_t config{
        .dec_type = source.type(), .dec_cfg = nullptr, .cfg_size = 0,
        .use_frame_dec = false,
    };
    esp_audio_simple_dec_handle_t decoder = nullptr;
    const esp_audio_err_t opened = esp_audio_simple_dec_open(&config, &decoder);
    if (opened != ESP_AUDIO_ERR_OK) {
        outcome.end = opened == ESP_AUDIO_ERR_MEM_LACK ? PlayEnd::NoMemory
                                                      : PlayEnd::Failed;
        s_buffering.store(false, std::memory_order_relaxed);
        s_active.store(false, std::memory_order_relaxed);
        return outcome;
    }

    uint8_t *input = audio_workspace::storage + kMusicStackBytes;
    uint8_t *output = input + kInputSize;
    constexpr std::size_t capacity = audio_workspace::radio::kCompressedBytes;
    Reader reader(audio_workspace::aux(), capacity, source);
    TaskHandle_t reader_handle = xTaskCreateStatic(
        reader_task, "baidu_http", kReaderStackBytes, &reader, 5,
        reinterpret_cast<StackType_t *>(output + kOutputSize),
        reinterpret_cast<StaticTask_t *>(tasks.reader_tcb));
    if (!reader_handle) {
        esp_audio_simple_dec_close(decoder);
        s_buffering.store(false, std::memory_order_relaxed);
        s_active.store(false, std::memory_order_relaxed);
        outcome.end = PlayEnd::NoMemory;
        return outcome;
    }

    bool format_ready = false;
    bool buffering = true;
    bool failed = false;
    bool no_memory = false;
    uint8_t channels = 1;
    uint32_t rate = 0;
    uint64_t samples = 0;
    uint32_t fed = 0;

    while (!request.interrupted()) {
        const bool finished = reader.finished.load(std::memory_order_acquire);
        const std::size_t available = reader.buffer.available();
        if (finished && !available) break;
        if (buffering && available < capacity / 2 && !finished) {
            vTaskDelay(pdMS_TO_TICKS(10));
            continue;
        }
        if (buffering) {
            buffering = false;
            s_buffering.store(false, std::memory_order_relaxed);
        }
        const std::size_t received = reader.buffer.read(input, kInputSize);
        if (!received) {
            buffering = true;
            s_buffering.store(true, std::memory_order_relaxed);
            continue;
        }
        fed += static_cast<uint32_t>(received);

        esp_audio_simple_dec_raw_t raw{
            .buffer = input,
            .len = static_cast<uint32_t>(received),
            .eos = reader.finished.load(std::memory_order_acquire) &&
                   source.complete() && !reader.buffer.available(),
            .consumed = 0,
            .frame_recover = ESP_AUDIO_SIMPLE_DEC_RECOVERY_NONE,
        };
        while (raw.len && !request.interrupted()) {
            esp_audio_simple_dec_out_t frame{
                .buffer = output, .len = kOutputSize,
                .needed_size = 0, .decoded_size = 0,
            };
            const uint32_t before = raw.len;
            const esp_audio_err_t result =
                esp_audio_simple_dec_process(decoder, &raw, &frame);
            if (result == ESP_AUDIO_ERR_MEM_LACK) {
                no_memory = true;
                break;
            }
            if (result != ESP_AUDIO_ERR_OK) {
                failed = true;
                break;
            }
            if (raw.consumed > raw.len) raw.consumed = raw.len;
            raw.buffer += raw.consumed;
            raw.len -= raw.consumed;
            if (frame.decoded_size) {
                if (!format_ready) {
                    esp_audio_simple_dec_info_t info{};
                    if (esp_audio_simple_dec_get_info(decoder, &info) ==
                            ESP_AUDIO_ERR_OK &&
                        info.bits_per_sample == 16 && info.sample_rate >= 8000 &&
                        info.sample_rate <= 48000) {
                        channels = std::clamp<uint8_t>(info.channel, 1, 2);
                        rate = info.sample_rate;
                        if (bsp_audio_set_format(rate, 16, 1) != ESP_OK) {
                            failed = true;
                            break;
                        }
                        bsp_audio_set_volume(100);
                        format_ready = true;
                    }
                }
                if (format_ready) {
                    const std::size_t mono =
                        downmix_to_mono(frame.buffer, frame.decoded_size, channels);
                    if (bsp_audio_write(frame.buffer, mono) == ESP_OK) {
                        outcome.played = true;
                        samples += mono / sizeof(int16_t);
                        s_elapsed_ms.store(
                            static_cast<uint32_t>(rate ? samples * 1000 / rate : 0),
                            std::memory_order_relaxed);
                    }
                }
            }
            if (raw.len == before || raw.consumed == 0) break;
        }
        if (failed || no_memory) break;
    }

    const bool interrupted = request.interrupted();
    const bool complete = reader.finished.load(std::memory_order_acquire) &&
                          source.complete() && !reader.buffer.available();
    reader.stop.store(true, std::memory_order_release);
    cancel.stop.store(true, std::memory_order_release);
    while (!reader.finished.load(std::memory_order_acquire))
        vTaskDelay(pdMS_TO_TICKS(10));
    vTaskDelete(reader_handle);
    esp_audio_simple_dec_close(decoder);
    outcome.position = offset + fed;
    outcome.end = no_memory ? PlayEnd::NoMemory
                : failed ? PlayEnd::Failed
                : interrupted ? PlayEnd::Interrupted
                : complete ? PlayEnd::Finished
                : PlayEnd::NetworkLost;
    s_buffering.store(false, std::memory_order_relaxed);
    s_active.store(false, std::memory_order_relaxed);
    return outcome;
}

}  // namespace baidu
