"""Guard hold-to-adjust music volume across player and playing track list."""

from pathlib import Path


root = Path(__file__).resolve().parents[1]
main = (root / "main/main.cc").read_text(encoding="utf8")
app = (root / "main/apps/netease/app_netease.cc").read_text(encoding="utf8")
ui = (root / "main/apps/netease/netease_ui.cc").read_text(encoding="utf8")

assert "BTN_EVT_LONG_REPEAT" in main
assert "pdMS_TO_TICKS(160)" in main
assert "stable == BSP_BTN_UP || stable == BSP_BTN_DOWN" in main
assert "stable == BSP_BTN_OK" in main

assert "bool volume_key(Model &m, uint8_t btn, app_btn_event_t event)" in app
assert "volume_gesture_allowed(m.page_id, playback_active)" in app
assert "event == BTN_EVT_LONG || event == BTN_EVT_LONG_REPEAT" in app
assert "event == BTN_EVT_LONG_UP || event == BTN_EVT_RELEASE" in app
assert "bsp_audio_set_master_volume(s_volume_hold_value)" in app
assert "settings_set_volume(s_volume_hold_value)" in app
assert "if (volume_key(m, btn, event))" in app
assert "if (s_volume_hold_active)" in app
assert "v.playback_active = m.now_index >= 0 && (m.session || m.paused)" in ui
assert 'footer("确定播放 · 长按上下调音量"' in ui

repeat_body = app.split(
    "(event == BTN_EVT_LONG || event == BTN_EVT_LONG_REPEAT)",
    1,
)[1].split(
    "(event == BTN_EVT_LONG_UP || event == BTN_EVT_RELEASE)",
    1,
)[0]
assert "bsp_audio_set_master_volume" in repeat_body
assert "settings_set_volume" not in repeat_body

print("Music volume hold: repeat event, Player/Tracks routing and save-on-release PASS")
