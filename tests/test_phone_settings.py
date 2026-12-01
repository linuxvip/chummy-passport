"""Static checks for phone-editable system settings and safe persistence."""

from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
header = (ROOT / "main/launcher/settings.h").read_text()
source = (ROOT / "main/launcher/settings.cc").read_text()
page = (ROOT / "main/apps/home/phone_setup.html").read_text()

for field in (
    "volume",
    "brightness",
    "screen_timeout",
    "theme",
    "home_layout",
    "launcher_style",
    "xiaozhi_avatar",
    "late_zi",
    "key_sound",
):
    assert field in header

assert "settings_get_snapshot(settings_snapshot_t *out);" in header
assert "settings_snapshot_valid(const settings_snapshot_t *in);" in header
assert "settings_save_snapshot(const settings_snapshot_t *in);" in header
assert "if (!settings_snapshot_valid(in) || !write_snapshot(*in)) return false;" in source
assert "ui_sfx_set_enabled(in->key_sound);" in source
assert "apply_settings();" in source

for element_id in (
    "settingVolume",
    "settingBrightness",
    "settingTimeout",
    "settingTheme",
    "settingHomeLayout",
    "settingLauncherStyle",
    "settingXiaozhiAvatar",
    "settingKeySound",
    "settingLateZi",
    "saveSettings",
    "savedNetworkList",
    "baiduAppkey",
    "baiduSecret",
    "saveBaidu",
    "clearBaidu",
    "baiduStatus",
):
    assert f'id="{element_id}"' in page

assert "await api('/api/settings',values);" in page
assert "await api('/api/forget-network',{ssid});" in page
assert "await api('/api/baidu',{appkey,secret});" in page
assert "await api('/api/baidu',undefined,'DELETE');" in page
assert "function openMoreSettings()" in page

print("Phone settings: validated snapshot persistence and page controls PASS")
