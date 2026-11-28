"""Guard the agreed portrait-casting, landscape-chart Liuyao contract."""

from pathlib import Path
import re


root = Path(__file__).resolve().parents[1]
app = (root / "main/apps/liuyao/app_liuyao.cc").read_text()
core = (root / "main/apps/liuyao/liuyao_core.c").read_text()
core_header = (root / "main/apps/liuyao/liuyao_core.h").read_text()
cmake = (root / "main/CMakeLists.txt").read_text()
registry = (root / "main/launcher/app_registry.cc").read_text()
capture = (root / "main/ui/ui_capture.c").read_text()

assert all(method in core_header for method in (
    'LIUYAO_METHOD_TIME', 'LIUYAO_METHOD_MANUAL', 'LIUYAO_METHOD_SPECIFIED'))
assert 'LIUYAO_METHOD_NUMBER' not in core_header
assert 'line_values[LIUYAO_LINE_COUNT]' in core_header
assert 'moving_mask' in core_header and 'moving_mask' in core
assert 'fill_time_preview(chart)' in core
assert 'fill_number_preview(chart)' not in core
assert '"时间起卦"' in app and '"手动摇卦"' in app
assert '"数字起卦"' not in app
assert '"输入数字"' not in app
assert 'open_editor' not in app
assert 'preview_row' not in app
assert 'set_landscape(false);' in app and 'set_landscape(true);' in app
# Landscape chart must put the physical keys on the top edge, which is the
# opposite rotation from LV_DISPLAY_ROTATION_90 (keys on the bottom edge).
assert 'LV_DISPLAY_ROTATION_270' in app
# Wi-Fi signal sits on the left like the other apps, not next to the battery.
assert 'ui_pixel_wifi_bars_create(top, UI_STATUS_WIFI_X' in app
# The chart has no bottom hint row; the meaning page uses the shared top bar.
assert '"确定看卦意' not in app
assert 'add_top_bar("六爻排盘-卦意")' in app
assert 'add_band("卦意"' not in app
assert 'void cast_current_time(void)' in app
assert 'cast_current_time();' in app
assert 'open_manual();' in app
assert 'open_specified();' in app
assert '"当前时间直接起卦"' in app
assert '"三枚铜钱摇六次"' in app
assert '"手工指定"' in app and '"按宫选卦并指定动爻"' in app
assert 'LIUYAO_METHOD_SPECIFIED' in core
assert 'void build_specified(void)' in app
assert 'void specified_key(uint8_t btn' in app
assert 'for (uint8_t i = 0; i < 3; ++i) {' in app
assert 'uint8_t specified_hex_id(void)' in app
assert 'uint8_t specified_palace_index(void)' in app
assert 'set_text(s_spec_palace, liuyao_palace_name(palace));' in app
assert 'set_text(s_spec_hex, liuyao_hex_name(specified_hex_id()));' in app
assert 'label(summary, "卦宫", &buddy_font_16' in app
assert 'label(summary, "卦名", &buddy_font_16' in app
assert '"卦象"' not in app
assert '"上下选爻　确定切换"' in app
assert '"上下选爻　确定排盘"' in app
assert 'set_text(s_spec_edit_hints[slot], selected ? "确定切换" : "");' in app
assert 'if (btn == BSP_BTN_UP)' in app and 's_spec_focus = LIUYAO_LINE_COUNT;' in app
assert 's_spec_focus == LIUYAO_LINE_COUNT - 1' in app
assert 's_spec_focus = LIUYAO_LINE_COUNT - 1;' in app
assert 'uint8_t &value = s_spec_line_values[s_spec_focus];' in app
assert 'if (value == 7) value = 9;' in app
assert 'else if (value == 9) value = 8;' in app
assert 'else if (value == 8) value = 6;' in app
assert 'label(s_spec_action_row, "完成排盘", &buddy_font_16' in app
assert '&buddy_font_16, UI_TEXT_DIM,' in app
assert 'lv_obj_set_style_text_align(s_footer_primary, LV_TEXT_ALIGN_CENTER, 0);' in app
assert 'lv_obj_set_style_text_align(s_footer_secondary, LV_TEXT_ALIGN_CENTER, 0);' in app
assert '事项' not in app
assert 'kCategories' not in app
assert 'add_hex_title(1, "本卦"' in app
assert 'add_hex_title(0, "变卦"' in app
assert 'void build_meaning(void)' in app
assert 'liuyao_hex_explanation(s_chart.original_id)' in app
assert 'liuyao_hex_explanation(s_chart.changed_id)' in app
assert '单爻详参' not in app
assert 'return line.yang ? "O →" : "X →";' in app
# The chart itself adds no per-line number labels; the shake page does.
chart_rows = app.split('void add_chart_rows(bool has_change)')[1].split('void meta_row_text')[0]
for line_label in ('初爻', '二爻', '三爻', '四爻', '五爻', '上爻'):
    assert line_label not in chart_rows
    assert line_label in app
assert 'void add_single_hex_title(const char *name)' in app
assert 'label(s_screen, "本卦", &liuyao_font_12, UI_TEXT_DIM,' in app
assert '124, 90, 100, 24, LV_TEXT_ALIGN_CENTER' in app
assert 'void add_hidden_line(lv_obj_t *row' in app
assert 'line.hidden_count) add_hidden_line' in chart_rows
assert '&liuyao_hidden_font_9' in app
assert 'if (!has_change) continue;' in chart_rows
assert 'const int row_x = has_change ? 8 : 52;' in chart_rows
assert 'const int row_width = has_change ? 152 : 216;' in chart_rows
chart_body = app.rsplit('void build_chart(void)', 1)[1].split('void meaning_column')[0]
assert 'add_chart_rows(has_change);' in chart_body
assert 'add_single_hex_title(liuyao_hex_name(s_chart.original_id));' in chart_body
assert 'block(s_screen, 160, 89, 1, 143, UI_BORDER);' in chart_body
assert '世%u应%u' not in app
assert 'label(box, name, &buddy_font_16, UI_WARNING, 4, y, 36, 20);' in app
assert 'label(box, value, &buddy_font_16, UI_TEXT, 44, y, 252, 20);' in app
assert 'label(box, kind, &buddy_font_16, UI_WARNING, 8, 2, 132, 22, LV_TEXT_ALIGN_CENTER);' in app
assert 'ui_pixel_label(box, meaning, &buddy_font_16, UI_TEXT)' in app
assert 'lv_obj_set_size(body, 140, 112);' in app
assert 'void meaning_single_column(const char *name, const char *meaning)' in app
assert 'lv_obj_t *box = panel(s_screen, 24, 34, 272, 172);' in app
assert 'label(box, "本卦 无动爻", &buddy_font_16, UI_WARNING,' in app
assert 'lv_obj_set_size(body, 248, 112);' in app
meaning_body = app.rsplit('void build_meaning(void)', 1)[1].split('void chart_key')[0]
assert meaning_body.count('meaning_column(0, "本卦"') == 1
assert 'meaning_single_column(liuyao_hex_name(s_chart.original_id),' in meaning_body
assert 'label(s_screen, "无动爻", &liuyao_title_20' not in app
assert 'label(meta, "旬空", &buddy_font_16, UI_WARNING, 4, 40, 36, 20);' in app
assert 'label(meta, text, &buddy_font_16, UI_TEXT, 44, 40, 252, 20, LV_TEXT_ALIGN_CENTER);' in app
assert 'home_profile_get(&profile)' in app
assert 'BAZI_TIME_STANDARD' in app
assert '"六爻排盘-%s"' in app
assert 'add_top_bar(title);' in app
assert 'add_top_bar("六爻排盘-起卦方式");' in app
assert 'add_top_bar("六爻排盘-手动摇卦");' in app
assert 'add_band("起卦方式", "");' not in app
assert 'nvs_set' not in app
assert 'nvs_' not in app
assert 'esp_random' in app
assert 'lv_timer_create' in app
assert '确定摇卦' in app
assert '确定看盘' in app
assert '长按确定重摇' in app
assert '长按确定返回' in app
assert '摇动中' in app
assert '背' in app and '字' in app
assert 'chart_has_change()' in app
assert '无动爻' in app
# Long OK is consumed by the registry before app on_key; the shake page must
# reset in on_back when lines exist and return to the method page when empty.
on_back = app.split('bool on_back(void)')[1].split('bool prepare_stop')[0]
assert 'reset_manual_state();' in on_back
assert 'build_method();' in on_back
assert 's_toss_count > 0' in on_back
assert 'else if (s_input.method == LIUYAO_METHOD_SPECIFIED) build_specified();' in on_back
assert 'apps/liuyao/liuyao_core.c' in cmake
assert 'apps/liuyao/app_liuyao.cc' in cmake
assert '&g_liuyao_app' in registry
assert 'APP_ID_LIUYAO' in registry
assert 'lv_display_get_horizontal_resolution(disp)' in capture
assert 'lv_display_get_vertical_resolution(disp)' in capture

used = "".join(re.findall(r'"([^"\\]*(?:\\.[^"\\]*)*)"', app + core))
used += "甲乙丙丁戊己庚辛壬癸子丑寅卯辰巳午未申酉戌亥"
for font in ("liuyao_font_12.c", "liuyao_title_20.c"):
    glyph_source = (root / "main/fonts" / font).read_text(errors="ignore")
    glyphs = {chr(int(match, 16)) for match in re.findall(r"/\* U\+([0-9A-Fa-f]{4,6})", glyph_source)}
    missing = sorted({char for char in used if ord(char) > 127 and char not in glyphs})
    assert not missing, (font, "".join(missing))

hidden_font = (root / "main/fonts/liuyao_hidden_font_9.c").read_text(errors="ignore")
hidden_glyphs = {
    chr(int(match, 16))
    for match in re.findall(r"/\* U\+([0-9A-Fa-f]{4,6})", hidden_font)
}
hidden_required = set(
    "伏父母兄弟子孙妻财官鬼"
    "甲乙丙丁戊己庚辛壬癸"
    "子丑寅卯辰巳午未申酉戌亥"
)
assert not hidden_required - hidden_glyphs
font_script = (root / "main/fonts/gen_liuyao_fonts.sh").read_text()
assert 'liuyao_hidden_font_9.c' in font_script

buddy_font = (root / "main/fonts/buddy_font_16.c").read_text(errors="ignore")
buddy_glyphs = {
    chr(int(match, 16))
    for match in re.findall(r"/\* U\+([0-9A-Fa-f]{4,6})", buddy_font)
}
palace_required = set(
    "乾兑离震巽坎艮坤宫"
    "本一二三四五世游魂归"
)
assert not palace_required - buddy_glyphs, (
    "Liuyao palace row has missing body-font glyphs:",
    "".join(sorted(palace_required - buddy_glyphs)),
)
buddy_script = (root / "main/fonts/gen_buddy_font.sh").read_text()
assert 'buddy_16_liuyao_symbols.txt' in buddy_script

print("Liuyao UI: hidden lines, centered still chart, centered still meaning: PASS")
