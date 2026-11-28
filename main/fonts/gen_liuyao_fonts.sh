#!/usr/bin/env bash
set -euo pipefail

PROJ="$(cd -- "$(dirname -- "$0")/../.." && pwd)"
OTF="$PROJ/managed_components/lvgl__lvgl/scripts/built_in_font/SourceHanSansSC-Normal.otf"
SYMBOL_FILE="$PROJ/main/fonts/liuyao_symbols.txt"
SYMBOLS="$(tr -d '\r\n ' < "$SYMBOL_FILE")"
HIDDEN_SYMBOL_FILE="$PROJ/main/fonts/liuyao_hidden_symbols.txt"
HIDDEN_SYMBOLS="$(tr -d '\r\n ' < "$HIDDEN_SYMBOL_FILE")"

cd "$PROJ"

npx --yes lv_font_conv \
  --font "$OTF" \
  --range 0x20-0x7e \
  --symbols "${SYMBOLS}→·名" \
  --size 12 --bpp 4 --format lvgl --no-compress --no-prefilter --no-kerning \
  --lv-include lvgl.h --lv-font-name liuyao_font_12 \
  -o main/fonts/liuyao_font_12.c

npx --yes lv_font_conv \
  --font "$OTF" \
  --range 0x20-0x7e \
  --symbols "${SYMBOLS}→·名" \
  --size 20 --bpp 4 --format lvgl --no-compress --no-prefilter --no-kerning \
  --lv-include lvgl.h --lv-font-name liuyao_title_20 \
  -o main/fonts/liuyao_title_20.c

npx --yes lv_font_conv \
  --font "$OTF" \
  --range 0x20-0x7e \
  --symbols "${HIDDEN_SYMBOLS}" \
  --size 9 --bpp 4 --format lvgl --no-compress --no-prefilter --no-kerning \
  --lv-include lvgl.h --lv-font-name liuyao_hidden_font_9 \
  -o main/fonts/liuyao_hidden_font_9.c

perl -0777 -pi -e 's/\n+\z/\n/' \
  main/fonts/liuyao_font_12.c \
  main/fonts/liuyao_title_20.c \
  main/fonts/liuyao_hidden_font_9.c
