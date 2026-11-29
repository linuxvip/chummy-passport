#!/usr/bin/env bash
set -euo pipefail

PROJ="$(cd -- "$(dirname -- "$0")/../.." && pwd)"
OTF="$PROJ/managed_components/lvgl__lvgl/scripts/built_in_font/SourceHanSansSC-Normal.otf"
OUT="$PROJ/main/fonts/launcher_font_12.c"
SYMBOLS="小智AI城市收音机音乐播放器备忘提醒事项清单文字清单八字六爻排盘万年历星海回击潮汐暂停你赢了手机遥控BLE工具箱设置选择一个应用应用网络首页上下逐项·长按跨行确定打开返回"

cd "$PROJ"
npx --yes lv_font_conv \
  --font "$OTF" \
  --range 0x20-0x7e \
  --symbols "$SYMBOLS" \
  --size 12 --bpp 2 --format lvgl --no-compress --no-prefilter --no-kerning \
  --lv-include lvgl.h --lv-font-name launcher_font_12 \
  -o "$OUT"

perl -0777 -pi -e 's/\n+\z/\n/' "$OUT"
echo "Generated $OUT"
