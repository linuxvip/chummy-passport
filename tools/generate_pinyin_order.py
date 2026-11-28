#!/usr/bin/env python3
"""Generate stable full-name pinyin sort keys for the offline city catalog.

This maintenance tool is only needed when the city snapshot changes. Normal
firmware generation reads the checked-in JSON and does not depend on pypinyin.
"""
import json
from pathlib import Path

from pypinyin import lazy_pinyin

from generate_city_catalog import PROVINCES, ROOT

OUTPUT = ROOT / 'third_party/china-cities/pinyin_order.json'

# Administrative names whose local pronunciation is not chosen by pypinyin's
# default phrase dictionary. Keys are compact lowercase ASCII sort strings.
OVERRIDES = {
    '朝阳': 'chaoyang',
    '单县': 'shanxian',
    '长治': 'changzhi',
    '长垣': 'changyuan',
    '长葛': 'changge',
    '长子': 'changzi',
    '涡阳': 'guoyang',
    '洪洞': 'hongtong',
    '浚县': 'xunxian',
    '陕西': 'shaanxi',
}


def main():
    rows = json.loads((ROOT / 'main/apps/home/cities.json').read_text('utf-8'))
    names = set(PROVINCES)
    for row in rows:
        names.add(row[1])
        names.add(row[4])
        names.add(row[5])
    keys = {
        name: OVERRIDES.get(name, ''.join(lazy_pinyin(name)).lower())
        for name in sorted(names)
    }
    payload = {
        'generator': 'pypinyin==0.55.0',
        'keys': keys,
    }
    OUTPUT.write_text(
        json.dumps(payload, ensure_ascii=False, indent=2, sort_keys=True) + '\n',
        encoding='utf-8',
    )
    print(f'Pinyin order: {len(keys)} names -> {OUTPUT.relative_to(ROOT)}')


if __name__ == '__main__':
    main()
