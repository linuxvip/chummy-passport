#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define XH_COURT_WIDTH 214.0f
#define XH_COURT_HEIGHT 168.0f
#define XH_PLAYER_X 10.0f
#define XH_RIVAL_X 197.0f
#define XH_PADDLE_WIDTH 7.0f
#define XH_PLAYER_PADDLE_HEIGHT 38.0f
#define XH_RIVAL_PADDLE_HEIGHT 34.0f
#define XH_BALL_SIZE 12.0f
#define XH_WIN_SCORE 5
#define XH_BASE_SPEED 104.0f

typedef enum {
    XH_PHASE_READY = 0,
    XH_PHASE_PLAYING,
    XH_PHASE_PAUSED,
    XH_PHASE_GAME_OVER,
} xh_phase_t;

typedef struct {
    xh_phase_t phase;
    uint8_t player_score;
    uint8_t rival_score;
    uint16_t rally;
    uint16_t longest_rally;
    uint16_t serve_delay_ms;
    uint32_t elapsed_ms;
    uint32_t rng;
    float player_y;
    float rival_y;
    float ball_x;
    float ball_y;
    float vx;
    float vy;
    float speed_scale;
    float player_direction;
} xh_game_t;

void xh_reset(xh_game_t *game, uint32_t seed);
void xh_start_match(xh_game_t *game, uint32_t seed);
void xh_tick(xh_game_t *game, uint32_t elapsed_ms);
void xh_set_player_direction(xh_game_t *game, int direction);
void xh_nudge_player(xh_game_t *game, int direction);
void xh_pause(xh_game_t *game);
void xh_resume(xh_game_t *game);
void xh_toggle_pause(xh_game_t *game);

#ifdef __cplusplus
}
#endif
