#pragma once

#include <cstddef>
#include <cstdint>

namespace baidu {

enum class PlayEnd : uint8_t {
    Finished,
    Interrupted,
    NetworkLost,
    Expired,
    Failed,
    NoMemory,
};

struct PlayRequest {
    const char *url;
    uint32_t offset;
    bool (*interrupted)();
};

struct PlayOutcome {
    PlayEnd end;
    uint32_t position;
    bool played;
};

struct PlayerTasks {
    alignas(8) uint8_t controller_tcb[400];
    alignas(8) uint8_t reader_tcb[400];
};

bool player_init();
void player_deinit();
PlayOutcome play(const PlayRequest &request, PlayerTasks &tasks);
uint32_t player_elapsed_ms();
bool player_buffering();
bool player_active();

}  // namespace baidu
