"""Check every Home preset is independently selectable and persisted."""

from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
layout = (ROOT / "main/apps/home/home_layout.h").read_text()
settings = (ROOT / "main/launcher/settings.cc").read_text()
home = (ROOT / "main/apps/home/app_home.cc").read_text()

for value in (
    "HOME_LAYOUT_ALMANAC = 0",
    "HOME_LAYOUT_MINIMAL = 1",
    "HOME_LAYOUT_WEATHER = 2",
    "HOME_LAYOUT_PROFILE = 3",
    "HOME_LAYOUT_CINEMA = 4",
    "HOME_LAYOUT_COUNT",
):
    assert value in layout
for label in ("命海拾遗", "极简四柱", "天气生活", "人物志", "全屏影像"):
    assert label in layout

assert "constexpr size_t kRowCount = 14;" in settings
assert '"首页样式"' in settings
assert '"应用页样式"' in settings
assert 'nvs_set_u8(handle, "home_layout"' in settings
assert 'nvs_get_u8(handle, "home_layout"' in settings
assert "s_home_layout = HOME_LAYOUT_ALMANAC;" in settings

for builder in ("create_almanac_ui", "create_minimal_ui", "create_weather_ui",
                "create_profile_ui", "create_cinema_ui"):
    assert f"void {builder}()" in home
assert "s_layout = settings_get_home_layout();" in home
assert "HOME_LAYOUT_MINIMAL" in home
assert "HOME_LAYOUT_WEATHER" in home
assert "HOME_LAYOUT_PROFILE" in home
assert "HOME_LAYOUT_CINEMA" in home
assert "sync_profile_photo();" in home
assert "s_lbl_profile_city" not in home
assert "s_lbl_profile_wtext" not in home
assert "s_lbl_profile_temp" not in home
assert "px_block(s_screen, 126, 82, 108, 1, kPhosBorder);" in home
assert "lv_obj_set_pos(s_lbl_profile_intro, 126, 88);" in home
assert "lv_obj_set_size(s_lbl_profile_intro, 108, 90);" in home
assert "一页人物志" not in home
assert "一张彩色相片" not in home
assert "lv_obj_set_size(s_profile_photo, 240, 320);" in home
assert "lv_image_set_inner_align(s_profile_photo, LV_IMAGE_ALIGN_COVER);" in home
assert "确定应用　长按下设置" in home
assert "还没有照片\\n长按下键，在手机设置中选择" in home
print("Home layouts: five presets, full-screen photo and NVS selection PASS")
