"""Validate the full offline payload and every city glyph, without the Internet."""
import gzip
import json
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
subprocess.run([sys.executable, 'tools/generate_city_catalog.py', '--check'], cwd=ROOT, check=True)
raw = gzip.decompress((ROOT / 'main/apps/home/cities.json.gz').read_bytes())
rows = json.loads(raw)
assert rows == json.loads((ROOT / 'main/apps/home/cities.json').read_text('utf-8'))
assert len({r[0] for r in rows}) == len(rows)
assert len({r[4] for r in rows}) == 34
assert {'CN', 'HK', 'MO', 'TW'} == {r[6] for r in rows}
for key, maximum in ((1,47),(4,31),(5,47)):
    assert all(len(r[key].encode('utf-8')) <= maximum for r in rows)
assert all(-90 <= r[2] <= 90 and -180 <= r[3] <= 180 for r in rows)
glyphs = {int(c,16) for c in re.findall(r'/\* U\+([0-9A-Fa-f]{4,6})',
                                     (ROOT/'main/fonts/buddy_font_16.c').read_text('utf-8'))}
missing = {c for r in rows for c in r[1]+r[4]+r[5] if ord(c) not in glyphs}
assert not missing, f'missing city glyphs: {missing}'
zhuhai = next(r for r in rows if r[1]=='珠海' and r[4]=='广东')
assert zhuhai[2:4] == [22.2707,113.5767] and zhuhai[5]=='珠海'
chongqing = next(r for r in rows if r[1]=='重庆')
assert chongqing[2:4] == [29.563,106.5516]
bazi_catalog = (ROOT / 'main/apps/bazi/bazi_cities.inc').read_text('utf-8')
assert f'#define BAZI_CITY_COUNT {len(rows)}u' in bazi_catalog
assert '#define BAZI_PROVINCE_COUNT 34u' in bazi_catalog
assert '#define BAZI_PREFECTURE_COUNT 369u' in bazi_catalog
city_section = bazi_catalog.split('static const char kCityNameData[] =', 1)[1].split(
    'static const uint16_t kCityNameOffset', 1)[0]
assert sum(1 for line in city_section.splitlines() if line.startswith('    "') and line.endswith('\\0"')) == len(rows)

pinyin = json.loads((ROOT / 'third_party/china-cities/pinyin_order.json').read_text('utf-8'))['keys']
def pinyin_key(name):
    return pinyin[name], name

def embedded_strings(start, end):
    section = bazi_catalog.split(start, 1)[1].split(end, 1)[0]
    return [value.removesuffix(r'\0')
            for value in re.findall(r'^\s*"([^"]*)",?$', section, re.M)]

provinces = sorted({r[4] for r in rows}, key=pinyin_key)
assert embedded_strings('static const char *const kProvinceNames', '};') == provinces
expected_prefectures = []
expected_cities = []
for province in provinces:
    groups = {}
    for row in rows:
        if row[4] == province:
            groups.setdefault(row[5], []).append(row)
    for prefecture in sorted(groups, key=pinyin_key):
        expected_prefectures.append(prefecture)
        expected_cities.extend(sorted((row[1] for row in groups[prefecture]), key=pinyin_key))
assert embedded_strings('static const char kPrefectureNameData', ';') == expected_prefectures
assert embedded_strings('static const char kCityNameData', ';') == expected_cities
print(f'Offline catalog: {len(rows)} places, all coordinates/ids/profile bounds and city glyphs: PASS')
