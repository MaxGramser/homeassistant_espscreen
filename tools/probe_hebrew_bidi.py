#!/usr/bin/env python3
"""Probe the pinned LVGL BiDi algorithm without building a screen.

Run: python3 tools/probe_hebrew_bidi.py /path/to/lvgl-9.6.0
Compiles the checkout's unmodified lv_bidi.c body and its three UTF-8 helpers against
standard-library memory shims, and runs the real C++ display adapter.
Not a font, layout, cursor or rendering test.
"""
import argparse
import json
from pathlib import Path
import re
import shutil
import subprocess
import tempfile

# Logical input, expected visual left-to-right character order. LRM is not drawn.
SAMPLES = (
    ('שלום עולם', 'םלוע םולש'),
    ('טמפרטורה 24.5°C', '24.5°C הרוטרפמט'),
    ('מזגן AC 2', 'AC 2 ןגזמ'),
    ('דוד פועל (12:30)', '(12:30) לעופ דוד'),
    ('דוד פועל 12:30', '12:30 לעופ דוד'),
    ('מחיר 120 ₪', '120 ₪ ריחמ'),
    ('דוד -12.5', '-12.5 דוד'),
    ('דוד 60%', '60% דוד'),
    ('19/12/2026 תאריך', 'ךיראת 19/12/2026'),
    ('25°C דוד', 'דוד 25°C'),
    ('שעה 08:45 עד 12:30', '12:30 דע 08:45 העש'),
)
EXTRA_CASES = (
    ('טמפרטורה: 24.5', '24.5 :הרוטרפמט'),
    ('(12:30) דוד', 'דוד (12:30)'),
    ('דוד 10-12', '10-12 דוד'),
    ('12/19 תאריך', 'ךיראת 12/19'),
    ('דוד 12:30:45', '12:30:45 דוד'),
    ('דוד (12:30)', '(12:30) דוד'),
)


def function(source, name):
    start = re.search(r'static (?:uint8_t|uint32_t) ' + name + r'\([^;]*?\)\n\{', source)
    if not start:
        raise ValueError(f'Cannot find {name} in the pinned LVGL source')
    depth, end = 1, start.end()
    while depth and end < len(source):
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    if depth:
        raise ValueError(f'Incomplete function {name}')
    return source[start.start():end]


def adapt(inputs, compiler):
    root = Path(__file__).resolve().parents[1]
    with tempfile.TemporaryDirectory() as temp:
        path = Path(temp) / 'adapter.cpp'
        exe = Path(temp) / 'adapter'
        path.write_text(r'''#include "components/smart_display/screen_text_runs.h"
#include <iostream>
int main() {
    std::string line;
    while (std::getline(std::cin, line))
        std::cout << screen_text_runs::mark_ltr_runs(line) << '\n';
}
''', encoding='utf-8')
        subprocess.run([compiler, '-std=c++17', '-I', str(root), str(path), '-o', str(exe)], check=True)
        result = subprocess.check_output([str(exe)], input='\n'.join(inputs) + '\n',
                                         text=True, encoding='utf-8').splitlines()
    if len(result) != len(inputs):
        raise RuntimeError('Adapter output has the wrong number of lines')
    return result


def bidi_body(checkout):
    text = (checkout / 'src/misc/lv_text.c').read_text(encoding='utf-8')
    bidi = (checkout / 'src/misc/lv_bidi.c').read_text(encoding='utf-8')
    macros = '\n'.join(line for line in text.splitlines() if line.startswith('#define LV_IS_'))
    head = '''#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define LV_USE_BIDI 1
typedef enum { LV_BASE_DIR_LTR, LV_BASE_DIR_RTL, LV_BASE_DIR_AUTO,
               LV_BASE_DIR_NEUTRAL, LV_BASE_DIR_WEAK } lv_base_dir_t;
#define LV_BIDI_BASE_DIR_DEF LV_BASE_DIR_AUTO
#define lv_malloc malloc
#define lv_free free
#define lv_memcpy memcpy
#define lv_memzero(p,n) memset((p),0,(n))
'''
    body = '\n'.join((head, macros, function(text, 'lv_text_utf8_size'),
                      function(text, 'lv_text_utf8_next'),
                      '#define lv_text_encoded_size lv_text_utf8_size',
                      '#define lv_text_encoded_next lv_text_utf8_next',
                      function(text, 'lv_text_utf8_prev'),
                      '#define lv_text_encoded_prev lv_text_utf8_prev',
                      'void lv_bidi_process_paragraph(const char *, char *, uint32_t, lv_base_dir_t, uint16_t *, uint16_t);',
                      'lv_base_dir_t lv_bidi_detect_base_dir(const char *);',
                      re.sub(r'^#include "lv_(?:bidi|text)_private.h"\s*$', '', bidi, flags=re.M)))
    return body


def probe(checkout, compiler, cxx):
    body = bidi_body(checkout)
    cases = dict(SAMPLES)
    cases.update(EXTRA_CASES)
    adapted = adapt(list(cases), cxx)
    samples = SAMPLES + tuple(zip(adapted, cases.values()))
    literals = ',\n'.join(json.dumps(s, ensure_ascii=False) for s, _ in samples)
    body += '\nint main(void) {\n const char *s[] = {\n' + literals + '\n};\n'
    body += ''' for (size_t i = 0; i < sizeof(s) / sizeof(s[0]); ++i) {
     char out[256] = {0};
     lv_bidi_process(s[i], out, LV_BASE_DIR_AUTO);
     puts(out);
 }
 return 0;
}
'''
    with tempfile.TemporaryDirectory() as temp:
        path = Path(temp) / 'probe.c'
        exe = Path(temp) / 'probe'
        path.write_text(body, encoding='utf-8')
        subprocess.run([compiler, '-std=c99', str(path), '-o', str(exe)], check=True)
        output = subprocess.check_output([str(exe)], text=True, encoding='utf-8').splitlines()
    if len(output) != len(samples):
        raise RuntimeError('Probe output has the wrong number of lines')
    failures = []
    for i, ((logical, expected), visual) in enumerate(zip(samples, output)):
        marked = i >= len(SAMPLES)
        ok = visual.replace('\u200e', '') == expected
        print(f'{"PASS" if ok else "FAIL"} {"adapter" if marked else "raw"}: {logical!r} -> {visual!r}')
        if not ok:
            failures.append(marked)
    return failures


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('checkout', type=Path)
    parser.add_argument('--cc', default=shutil.which('cc') or 'cc')
    parser.add_argument('--cxx', default=shutil.which('c++') or 'c++')
    parser.add_argument('--require-unmarked', action='store_true',
                        help='also fail when the unmarked LVGL output is wrong')
    args = parser.parse_args()
    failures = probe(args.checkout, args.cc, args.cxx)
    print(f'{failures.count(False)} raw failures; {failures.count(True)} adapter failures')
    return int(any(failures) or (args.require_unmarked and bool(failures)))


if __name__ == '__main__':
    raise SystemExit(main())
