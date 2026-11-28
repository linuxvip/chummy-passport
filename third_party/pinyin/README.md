# Pinyin sort data

The city catalog's offline pinyin keys were generated with
[pypinyin 0.55.0](https://github.com/mozillazg/python-pinyin), which is
available under the MIT license in this directory.

Only the derived per-name ordering keys are checked in. Firmware builds do not
link pypinyin and do not need it installed. If the city snapshot changes, run
`python3 tools/generate_pinyin_order.py` with pypinyin installed, then regenerate
the city catalog and its tests.
