"""Guard the lightweight LVGL surface and physical-key contract of Xinghai."""

from pathlib import Path
import struct


root = Path(__file__).resolve().parents[1]
app = (root / "main/apps/xinghai/app_xinghai.cc").read_text(encoding="utf8")
core = (root / "main/apps/xinghai/xinghai_core.c").read_text(encoding="utf8")
header = (root / "main/apps/xinghai/xinghai_core.h").read_text(encoding="utf8")
registry = (root / "main/launcher/app_registry.cc").read_text(encoding="utf8")
launcher = (root / "main/launcher/launcher.cc").read_text(encoding="utf8")
network = (root / "main/launcher/network_launcher.cc").read_text(encoding="utf8")

assert "&g_xinghai_app" in registry
assert "constexpr size_t kMaxTiles = 11;" in launcher
assert "constexpr int kEntryCount = 13;" in network
assert "APP_ID_XINGHAI" in network

assert "lv_timer_create(tick, kTimerIdleMs, nullptr)" in app
assert "kTimerPlayingMs = 40" in app
assert "xh_tick(&s_game, delta_ms)" in app
assert "xh_toggle_pause(&s_game)" in app
assert "BTN_EVT_PRESS" in app and "BTN_EVT_RELEASE" in app
assert "xh_nudge_player" in app
assert "app_registry_keep_awake()" in app
assert "app_registry_screen_is_on()" in app
assert "nvs_set_u16(handle, \"best\"" in app
assert "nvs_get_u16(handle, \"best\"" in app

assert "canvas" not in app.lower()
assert "malloc" not in app
assert "esp_http_client" not in app
assert "bsp_audio" not in app
assert "LV_EVENT_DRAW_MAIN" in app
assert "s_star" in app and "s_trail[2]" in app
assert "XH_PHASE_READY" in app
assert "XH_PHASE_PAUSED" in app
assert "XH_PHASE_GAME_OVER" in app
assert "长按确定返回" in app
assert "UI_SUCCESS" in app and "UI_WARNING" in app

assert "#define XH_WIN_SCORE 5" in header
assert "#define XH_BASE_SPEED 104.0f" in header
assert "speed_scale = fminf(1.6f" in core
assert "serve_delay_ms = 450" in core
assert "rival_target" in core

for image in (
    "xinghai-game-launcher-device.png",
    "xinghai-game-ready-device.png",
    "xinghai-game-playing-device.png",
    "xinghai-game-paused-device.png",
):
    path = root / "docs" / image
    assert path.is_file(), image
    data = path.read_bytes()
    assert data.startswith(b"\x89PNG\r\n\x1a\n"), image
    assert struct.unpack(">II", data[16:24]) == (240, 320), image

print("Xinghai UI: launcher, three-key control, four phases, NVS best and no frame buffer: PASS")
