"""Guard the global session-only sleep timer and its settings/voice entries."""

from pathlib import Path


root = Path(__file__).resolve().parents[1]
service = (root / "main/launcher/sleep_timer.cc").read_text(encoding="utf8")
settings = (root / "main/launcher/settings.cc").read_text(encoding="utf8")
registry = (root / "main/launcher/app_registry.cc").read_text(encoding="utf8")
mcp = (root / "main/device_control_mcp.cc").read_text(encoding="utf8")
music = (root / "main/apps/netease/netease_ui.cc").read_text(encoding="utf8")
radio = (root / "main/apps/radio/radio_ui.cc").read_text(encoding="utf8")

for action in (
    "SLEEP_TIMER_SCREEN_OFF",
    "SLEEP_TIMER_POWER_OFF",
    "SLEEP_TIMER_RESTART",
):
    assert action in service
assert "esp_timer_start_once" in service
assert "xTaskCreate(worker_task" in service
assert "power_off(nullptr)" in service
assert "esp_restart()" in service
assert "app_registry_screen_off_now()" in service
assert "retire_foreground_app()" in service
assert "app_registry_request_switch(APP_ID_LAUNCHER)" in service
assert "app_registry_switch_to(APP_ID_LAUNCHER)" not in service
worker = service[service.index("void worker_task"):service.index("void refresh_ui")]
assert worker.index("bsp_audio_get_master_volume()") < worker.index("bsp_audio_set_master_volume(0)")
assert worker.index("bsp_audio_set_master_volume(0)") < worker.index("retire_foreground_app()")
assert worker.count("retire_foreground_app();") == 1
assert "if (retired) bsp_audio_set_master_volume(previous_volume);" in worker
assert worker.index("retire_foreground_app();") < worker.index("app_registry_screen_off_now()")
assert worker.index("retire_foreground_app();") < worker.index("esp_restart()")
assert worker.index("retire_foreground_app();") < worker.index("power_off(nullptr)")
assert "nvs_" not in service
assert "sleep_timer_ui_open" in settings
assert "sleep_timer_ui_back" in settings
assert "sleep_timer_ui_close" in settings
assert "constexpr size_t kRowCount = 13;" in settings
assert '"睡眠定时"' in settings
assert "app_registry_screen_off_now" in registry
assert 'self.power.sleep_timer' in mcp
assert '"screen_off"' in mcp and '"power_off"' in mcp and '"restart"' in mcp
assert "sleep_timer_remaining_seconds()" in music
assert "sleep_timer_remaining_seconds()" in radio
assert "radio_sleep_timer_remaining_seconds" not in radio

print("Sleep timer: global service, settings UI, media status and voice tool PASS")
