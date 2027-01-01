#!/usr/bin/env python3
"""Compile the real pinned LVGL BiDi algorithm and the keyboard caret tests, without a full firmware build.

Run: python3 tools/probe_hebrew_caret.py /path/to/lvgl-9.6.0
The glyph widths are synthetic: this checks the mapping, planner and hit testing, not actual font rendering.
"""
import argparse
from pathlib import Path
import subprocess
import tempfile
from probe_hebrew_bidi import bidi_body


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('checkout', type=Path)
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[1]
    with tempfile.TemporaryDirectory() as folder:
        path = Path(folder)
        source = path / 'bidi.c'
        obj = path / 'bidi.o'
        exe = path / 'caret'
        source.write_text(bidi_body(args.checkout), encoding='utf-8')
        subprocess.run(['cc', '-std=c99', '-c', str(source), '-o', str(obj)], check=True)
        subprocess.run(['c++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-DTESSERA_TEST_LVGL_BIDI',
                        str(root / 'tests/test_screen_text_caret.cpp'), str(obj), '-o', str(exe)], check=True)
        subprocess.run([str(exe)], check=True)


if __name__ == '__main__':
    main()
