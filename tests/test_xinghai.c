#include "apps/xinghai/xinghai_core.h"

#include <assert.h>
#include <math.h>
#include <stdio.h>

static void test_ready_and_pause(void) {
    xh_game_t game;
    xh_reset(&game, 7);
    assert(game.phase == XH_PHASE_READY);
    assert(game.player_y == (XH_COURT_HEIGHT - XH_PLAYER_PADDLE_HEIGHT) * 0.5f);
    xh_start_match(&game, 7);
    assert(game.phase == XH_PHASE_PLAYING);
    const float original_x = game.ball_x;
    xh_tick(&game, 40);
    assert(fabsf(game.ball_x - original_x) < 0.001f);
    for (int i = 0; i < 6; ++i) xh_tick(&game, 100);
    assert(game.ball_x > original_x);
    const float paused_x = game.ball_x;
    xh_pause(&game);
    xh_tick(&game, 100);
    assert(game.phase == XH_PHASE_PAUSED);
    assert(game.ball_x == paused_x);
    xh_resume(&game);
    assert(game.phase == XH_PHASE_PLAYING);
}

static void test_player_hit_and_speed(void) {
    xh_game_t game;
    xh_start_match(&game, 19);
    game.serve_delay_ms = 0;
    game.ball_x = XH_PLAYER_X + XH_PADDLE_WIDTH + 0.01f;
    game.ball_y = game.player_y + XH_PLAYER_PADDLE_HEIGHT * 0.5f;
    game.vx = -XH_BASE_SPEED;
    game.vy = 0;
    xh_tick(&game, 20);
    assert(game.vx > 0);
    assert(game.rally == 1);
    assert(game.longest_rally == 1);
    game.rally = 3;
    game.speed_scale = 1.0f;
    game.ball_x = XH_RIVAL_X - XH_BALL_SIZE - 0.01f;
    game.ball_y = game.rival_y + XH_RIVAL_PADDLE_HEIGHT * 0.5f;
    game.vx = XH_BASE_SPEED;
    game.vy = 0;
    xh_tick(&game, 20);
    assert(game.vx < 0);
    assert(game.rally == 4);
    assert(fabsf(game.speed_scale - 1.08f) < 0.0001f);
}

static void test_scoring_and_match_end(void) {
    xh_game_t game;
    xh_start_match(&game, 31);
    game.player_score = 4;
    game.rival_score = 4;
    game.longest_rally = 11;
    game.serve_delay_ms = 0;
    game.ball_x = XH_COURT_WIDTH + 1.0f;
    game.vx = XH_BASE_SPEED;
    xh_tick(&game, 16);
    assert(game.player_score == 5);
    assert(game.phase == XH_PHASE_GAME_OVER);
    assert(game.longest_rally == 11);
    assert(game.vx == 0 && game.vy == 0);
}

static void test_bounds_and_nudge(void) {
    xh_game_t game;
    xh_start_match(&game, 47);
    game.player_y = 0;
    xh_nudge_player(&game, -1);
    assert(game.player_y == 1.0f);
    game.player_y = XH_COURT_HEIGHT;
    xh_nudge_player(&game, 1);
    assert(game.player_y == XH_COURT_HEIGHT - XH_PLAYER_PADDLE_HEIGHT - 1.0f);
}

int main(void) {
    test_ready_and_pause();
    test_player_hit_and_speed();
    test_scoring_and_match_end();
    test_bounds_and_nudge();
    puts("Xinghai core: serve, pause, hit angle, speed cap, scoring and bounds PASS");
    return 0;
}
