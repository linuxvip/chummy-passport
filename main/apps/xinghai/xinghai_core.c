#include "xinghai_core.h"

#include <math.h>
#include <stdbool.h>
#include <string.h>

static float clampf(float value, float low, float high) {
    if (value < low) return low;
    if (value > high) return high;
    return value;
}

static float next_unit(uint32_t *rng) {
    *rng = *rng * 1664525u + 1013904223u;
    return (float)((*rng >> 8) & 0xffffu) / 65535.0f;
}

static void clamp_paddles(xh_game_t *game) {
    game->player_y = clampf(game->player_y, 1.0f,
                            XH_COURT_HEIGHT - XH_PLAYER_PADDLE_HEIGHT - 1.0f);
    game->rival_y = clampf(game->rival_y, 1.0f,
                           XH_COURT_HEIGHT - XH_RIVAL_PADDLE_HEIGHT - 1.0f);
}

static void set_serve_velocity(xh_game_t *game, float direction) {
    const float spread = (next_unit(&game->rng) - 0.5f) * 0.52f;
    const float magnitude = XH_BASE_SPEED;
    const float divisor = sqrtf(1.0f + spread * spread);
    game->vx = direction * magnitude / divisor;
    game->vy = magnitude * spread / divisor;
}

static void begin_serve(xh_game_t *game, float direction) {
    game->ball_x = XH_COURT_WIDTH * 0.5f - XH_BALL_SIZE * 0.5f;
    game->ball_y = XH_COURT_HEIGHT * 0.5f - XH_BALL_SIZE * 0.5f;
    game->speed_scale = 1.0f;
    game->rally = 0;
    game->serve_delay_ms = 450;
    set_serve_velocity(game, direction);
}

static void bounce_from_paddle(xh_game_t *game, float direction, float offset) {
    const float ratio = clampf(offset, -1.0f, 1.0f) * 0.72f;
    const float divisor = sqrtf(1.0f + ratio * ratio);
    const float magnitude = XH_BASE_SPEED * game->speed_scale;
    game->vx = direction * magnitude / divisor;
    game->vy = magnitude * ratio / divisor;
}

static void record_hit(xh_game_t *game) {
    if (game->rally < UINT16_MAX) ++game->rally;
    if (game->rally > game->longest_rally) game->longest_rally = game->rally;
    if (game->rally > 0 && game->rally % 4 == 0) {
        game->speed_scale = fminf(1.6f, game->speed_scale + 0.08f);
    }
}

static void finish_point(xh_game_t *game, int player_scored) {
    if (game->rally > game->longest_rally) game->longest_rally = game->rally;
    if (player_scored) {
        if (game->player_score < XH_WIN_SCORE) ++game->player_score;
    } else {
        if (game->rival_score < XH_WIN_SCORE) ++game->rival_score;
    }
    if (game->player_score >= XH_WIN_SCORE || game->rival_score >= XH_WIN_SCORE) {
        game->phase = XH_PHASE_GAME_OVER;
        game->serve_delay_ms = 0;
        game->vx = 0;
        game->vy = 0;
        return;
    }
    // Serve toward the side that lost the point.
    begin_serve(game, player_scored ? 1.0f : -1.0f);
}

void xh_reset(xh_game_t *game, uint32_t seed) {
    if (!game) return;
    memset(game, 0, sizeof(*game));
    game->phase = XH_PHASE_READY;
    game->rng = seed ? seed : 0x9e3779b9u;
    game->player_y = (XH_COURT_HEIGHT - XH_PLAYER_PADDLE_HEIGHT) * 0.5f;
    game->rival_y = (XH_COURT_HEIGHT - XH_RIVAL_PADDLE_HEIGHT) * 0.5f;
    game->ball_x = XH_COURT_WIDTH * 0.5f - XH_BALL_SIZE * 0.5f;
    game->ball_y = XH_COURT_HEIGHT * 0.5f - XH_BALL_SIZE * 0.5f;
    game->speed_scale = 1.0f;
}

void xh_start_match(xh_game_t *game, uint32_t seed) {
    if (!game) return;
    xh_reset(game, seed);
    game->phase = XH_PHASE_PLAYING;
    // The first ball travels toward the rival so the player can read the court.
    begin_serve(game, 1.0f);
}

void xh_set_player_direction(xh_game_t *game, int direction) {
    if (!game) return;
    if (direction < 0) game->player_direction = -1.0f;
    else if (direction > 0) game->player_direction = 1.0f;
    else game->player_direction = 0.0f;
}

void xh_nudge_player(xh_game_t *game, int direction) {
    if (!game || game->phase != XH_PHASE_PLAYING) return;
    game->player_y += direction < 0 ? -12.0f : 12.0f;
    clamp_paddles(game);
}

void xh_pause(xh_game_t *game) {
    if (game && game->phase == XH_PHASE_PLAYING) {
        game->phase = XH_PHASE_PAUSED;
        game->player_direction = 0;
    }
}

void xh_resume(xh_game_t *game) {
    if (game && game->phase == XH_PHASE_PAUSED) game->phase = XH_PHASE_PLAYING;
}

void xh_toggle_pause(xh_game_t *game) {
    if (!game) return;
    if (game->phase == XH_PHASE_PLAYING) xh_pause(game);
    else if (game->phase == XH_PHASE_PAUSED) xh_resume(game);
}

void xh_tick(xh_game_t *game, uint32_t elapsed_ms) {
    if (!game || game->phase != XH_PHASE_PLAYING || elapsed_ms == 0) return;
    const uint32_t clamped_ms = elapsed_ms > 100 ? 100 : elapsed_ms;
    const float seconds = (float)clamped_ms / 1000.0f;
    game->elapsed_ms += clamped_ms;

    game->player_y += game->player_direction * 138.0f * seconds;
    clamp_paddles(game);

    const bool chase = game->vx > 0 && game->ball_x > XH_COURT_WIDTH * 0.28f;
    const float rival_target = chase
        ? game->ball_y + XH_BALL_SIZE * 0.5f - XH_RIVAL_PADDLE_HEIGHT * 0.5f
        : XH_COURT_HEIGHT * 0.5f - XH_RIVAL_PADDLE_HEIGHT * 0.5f;
    const float rival_delta = rival_target - game->rival_y;
    if (fabsf(rival_delta) > 8.0f) {
        const float step = 82.0f * seconds;
        game->rival_y += clampf(rival_delta, -step, step);
        clamp_paddles(game);
    }

    if (game->serve_delay_ms > 0) {
        const uint32_t wait = game->serve_delay_ms > clamped_ms
            ? clamped_ms : game->serve_delay_ms;
        game->serve_delay_ms -= (uint16_t)wait;
        return;
    }

    const float travel = (fabsf(game->vx) + fabsf(game->vy)) * seconds;
    int steps = (int)ceilf(travel / 4.0f);
    if (steps < 1) steps = 1;
    if (steps > 12) steps = 12;
    const float step_seconds = seconds / (float)steps;

    for (int i = 0; i < steps; ++i) {
        game->ball_x += game->vx * step_seconds;
        game->ball_y += game->vy * step_seconds;

        if (game->ball_y < 0.0f) {
            game->ball_y = 0.0f;
            game->vy = fabsf(game->vy);
        } else if (game->ball_y > XH_COURT_HEIGHT - XH_BALL_SIZE) {
            game->ball_y = XH_COURT_HEIGHT - XH_BALL_SIZE;
            game->vy = -fabsf(game->vy);
        }

        const bool player_contact =
            game->vx < 0.0f &&
            game->ball_x <= XH_PLAYER_X + XH_PADDLE_WIDTH &&
            game->ball_x + XH_BALL_SIZE >= XH_PLAYER_X &&
            game->ball_y + XH_BALL_SIZE >= game->player_y &&
            game->ball_y <= game->player_y + XH_PLAYER_PADDLE_HEIGHT;
        if (player_contact) {
            game->ball_x = XH_PLAYER_X + XH_PADDLE_WIDTH + 0.01f;
            record_hit(game);
            const float center = game->player_y + XH_PLAYER_PADDLE_HEIGHT * 0.5f;
            const float offset = (game->ball_y + XH_BALL_SIZE * 0.5f - center) /
                                 (XH_PLAYER_PADDLE_HEIGHT * 0.5f);
            bounce_from_paddle(game, 1.0f, offset);
        }

        const bool rival_contact =
            game->vx > 0.0f &&
            game->ball_x + XH_BALL_SIZE >= XH_RIVAL_X &&
            game->ball_x <= XH_RIVAL_X + XH_PADDLE_WIDTH &&
            game->ball_y + XH_BALL_SIZE >= game->rival_y &&
            game->ball_y <= game->rival_y + XH_RIVAL_PADDLE_HEIGHT;
        if (rival_contact) {
            game->ball_x = XH_RIVAL_X - XH_BALL_SIZE - 0.01f;
            record_hit(game);
            const float center = game->rival_y + XH_RIVAL_PADDLE_HEIGHT * 0.5f;
            const float offset = (game->ball_y + XH_BALL_SIZE * 0.5f - center) /
                                 (XH_RIVAL_PADDLE_HEIGHT * 0.5f);
            bounce_from_paddle(game, -1.0f, offset);
        }

        if (game->ball_x + XH_BALL_SIZE < 0.0f) {
            finish_point(game, 0);
            return;
        }
        if (game->ball_x > XH_COURT_WIDTH) {
            finish_point(game, 1);
            return;
        }
    }
}
