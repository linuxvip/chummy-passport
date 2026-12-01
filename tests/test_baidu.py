"""Static contracts for the runtime-configured Baidu Netdisk music app."""

from pathlib import Path
import re
import subprocess
import tempfile


ROOT = Path(__file__).resolve().parents[1]
app_base = (ROOT / "main/apps/app_base.h").read_text(encoding="utf-8")
registry = (ROOT / "main/launcher/app_registry.cc").read_text(encoding="utf-8")
api = (ROOT / "main/apps/baidu/baidu_api.cc").read_text(encoding="utf-8")
config = (ROOT / "main/apps/baidu/baidu_config.cc").read_text(encoding="utf-8")
phone = (ROOT / "main/apps/home/phone_setup.html").read_text(encoding="utf-8")
upload = (ROOT / "main/apps/home/home_upload.cc").read_text(encoding="utf-8")
source = (ROOT / "main/apps/radio/radio_source.cc").read_text(encoding="utf-8")
sdk = (ROOT / "sdkconfig.defaults").read_text(encoding="utf-8")
model = (ROOT / "main/apps/baidu/baidu_model.h").read_text(encoding="utf-8")

assert app_base.index("APP_ID_BAIDU") < app_base.index("APP_ID_COUNT")
assert "extern const passport_app_t g_baidu_app;" in registry
assert "&g_baidu_app" in registry
assert registry.count("APP_ID_BAIDU") >= 3
assert "Baidu" in (
    ROOT / "components/bsp/include/bsp_audio_workspace.h"
).read_text(encoding="utf-8")

assert "https://openapi.baidu.com/oauth/2.0/device/code" in api
assert "scope=basic%2Cnetdisk" in api
assert "grant_type=refresh_token" in api
assert "xpan/multimedia?method=categorylist" in api
assert "xpan/file?method=list" in api
assert "filemetas" in api and "access_token=" in api
assert "cJSON_ParseWithLength" in api
assert "mbedtls_sha256" in config
assert 'nvs_set_str(config, "secret"' in config
assert "clear_tokens" in config
assert 'nvs_set_str(handle, "fixed_dir"' in config
assert "load_fixed_dir" in config and "save_fixed_dir" in config
assert "clear_fixed_dir" in config

assert 'id="baiduAppkey"' in phone
assert 'id="baiduSecret"' in phone
assert "await api('/api/baidu',{appkey,secret});" in phone
assert "await api('/api/baidu',undefined,'DELETE');" in phone
assert "values.appkey_hint" in phone
assert "$('baiduSecret').value='';" in phone
assert '{"/api/baidu", HTTP_GET' in upload
assert '{"/api/baidu", HTTP_POST' in upload
assert '{"/api/baidu", HTTP_DELETE' in upload
assert "cJSON_AddStringToObject(root, \"secret\"" not in upload

assert "ftyp" in source and "ESP_AUDIO_SIMPLE_DEC_TYPE_M4A" in source
assert "WAVE" in source and "ESP_AUDIO_SIMPLE_DEC_TYPE_WAV" in source
assert "CONFIG_MBEDTLS_SSL_IN_CONTENT_LEN=16384" in sdk
assert "list_has_prev" in model and "list_row" in model

source_files = "\n".join(
    path.read_text(encoding="utf-8", errors="ignore")
    for path in (ROOT / "main/apps/baidu").glob("*")
    if path.is_file()
)
assert not re.search(r"BP_BAIDU_(?:APPKEY|SECRET)\s+\"", source_files)
assert "client_secret=" in source_files
assert "ESP_LOG.*secret" not in source_files
app = (ROOT / "main/apps/baidu/app_baidu.cc").read_text(encoding="utf-8")
assert "open_preferred()" in app
assert "CommandKind::OpenFixed" in app
assert "toggle_fixed_current()" in app
assert "state.playing_row = static_cast<int8_t>(row);" in app
ui = (ROOT / "main/apps/baidu/baidu_ui.cc").read_text(encoding="utf-8")
assert "固定当前目录" in ui and "取消固定目录" in ui
assert '"今天听点什么？"' in ui
assert '"NOW PLAYING"' not in ui and '"PINNED FOLDER"' not in ui
assert '"全部音频"' in ui and '"浏览文件夹"' in ui
assert '"DIR"' not in ui and '"RETRY"' not in ui and '"UNPIN"' not in ui
assert 'lv_obj_set_style_border_width(s_rows[row], selected ? 1 : 0, 0);' in ui
assert "file_index == model.playing_row && player_active()" in ui
assert '"上下切歌 · 长按调音量"' in ui
assert '"确定打开 · 长按确定返回"' not in ui

with tempfile.TemporaryDirectory(prefix="baidu-model-test-") as temporary:
    test = Path(temporary) / "test.cc"
    test.write_text(
        r'''
#include "apps/baidu/baidu_model.h"
#include <cassert>
#include <cstdio>
#include <cstring>
int main() {
    using namespace baidu;
    Model model{};
    model.list.count = 3;
    model.list.page = 1;
    model.list.has_more = true;
    model.list.source = Source::Directory;
    std::snprintf(model.list.dir, sizeof(model.list.dir), "/音乐");
    int index = -1;
    assert(list_row_count(model) == 6);
    assert(list_row(model, 0, &index) == RowKind::Prev);
    assert(list_row(model, 1, &index) == RowKind::Pin);
    assert(list_row(model, 2, &index) == RowKind::File && index == 0);
    assert(list_row(model, 4, &index) == RowKind::File && index == 2);
    assert(list_row(model, 5, &index) == RowKind::Next);
    assert(root_row_count(model) == 4);
    std::snprintf(model.fixed_dir, sizeof(model.fixed_dir), "/音乐");
    assert(root_row_count(model) == 4);
    model.list.count = 0;
    model.list.page = 0;
    model.list.has_more = false;
    assert(list_row_count(model) == 1);
    assert(list_row(model, 0, &index) == RowKind::Pin);
    model.list.source = Source::AllAudio;
    assert(list_row_count(model) == 1);
    assert(list_row(model, 0, &index) == RowKind::Retry);
    model.loading = true;
    assert(list_row_count(model) == 0);
    assert(list_row(model, 0, &index) == RowKind::None);
    model = {};
    assert(list_row_count(model) == 1);
    assert(list_row(model, 0, &index) == RowKind::Retry);
}
''',
        encoding="utf-8",
    )
    subprocess.run(
        ["c++", "-std=c++17", "-Wall", "-Wextra", "-Werror",
         "-I" + str(ROOT / "main"), str(test), "-o", str(Path(temporary) / "test")],
        check=True,
    )
    subprocess.run([str(Path(temporary) / "test")], check=True)

print("Baidu Netdisk: runtime credentials, OAuth/API, audio containers and row model PASS")
