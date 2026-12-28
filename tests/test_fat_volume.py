"""Writing on the SD card (components/sd_card/fat_volume.h) with ESP-IDF's own FatFs on a card in memory, FAT32 and exFAT:
a file is put beside its place and renamed, never over another; a card that is full, pulled out or without power at any
single write leaves the person's own files byte for byte as they were, and no half file under a whole one's name.

ESP-IDF's sources come with the first build of a screen; without them there is nothing to run."""
import os
import re
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
CACHES = (Path(os.environ.get('ESPHOME_DATA_DIR', '/nowhere')), Path.home() / 'Library/Caches/esphome', Path.home() / '.cache/esphome')
FOUND = sorted(folder for cache in CACHES for folder in cache.glob('idf/frameworks/*/components/fatfs/src'))
OPTIONS = {'FF_USE_LFN': 3, 'FF_LFN_UNICODE': 2, 'FF_MAX_LFN': 255, 'FF_LFN_BUF': 255, 'FF_SFN_BUF': 12, 'FF_CODE_PAGE': 437, 'FF_VOLUMES': 1, 'FF_MULTI_PARTITION': 0, 'FF_STR_VOLUME_ID': 0,
           'FF_MIN_SS': 512, 'FF_MAX_SS': 512, 'FF_FS_EXFAT': 1, 'FF_LBA64': 0, 'FF_FS_REENTRANT': 0, 'FF_FS_LOCK': 0, 'FF_FS_TINY': 0,
           'FF_USE_DYN_BUFFER': 1, 'FF_FS_NOFSINFO': 0, 'FF_USE_FASTSEEK': 0, 'FF_USE_LABEL': 1, 'FF_USE_STRFUNC': 0}


@unittest.skipUnless(FOUND and shutil.which('clang++'), "needs clang++ and ESP-IDF's FatFs (a build of a screen fetches it)")
class FatVolume(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        folder = tempfile.TemporaryDirectory()
        cls.addClassCleanup(folder.cleanup)
        own = Path(folder.name)
        source = FOUND[-1]
        for name in ('ff.c', 'ff.h', 'ffunicode.c', 'diskio.h'):
            shutil.copy(source / name, own / name)
        # The screen's own choices, with formatting for the card this makes itself and without FreeRTOS.
        conf = (source / 'ffconf.h').read_text()
        conf = re.sub(r'#include [<"](freertos|sdkconfig|esp_)[^>"]*[>"]', '', conf)
        mine = ''.join(f'#undef {name}\n#define {name} {value}\n' for name, value in OPTIONS.items())
        (own / 'ffconf.h').write_text(conf[:conf.rindex('#endif')] + mine + '#endif\n')
        (own / 'memory.c').write_text('#include <stdlib.h>\n#include "ff.h"\nvoid *ff_memalloc(UINT n) { return malloc(n); }\nvoid ff_memfree(void *p) { free(p); }\n')
        for name in ('sdkconfig', 'esp_compiler', 'esp_attr'):
            (own / f'{name}.h').write_text('#pragma once\n')
        (own / 'esphome').mkdir()
        (own / 'esphome/components').symlink_to(ROOT / 'components')
        flags = ['-O1', '-g', '-fsanitize=address,undefined', f'-I{own}', f'-I{ROOT}']
        objects = []
        for name in ('ff.c', 'ffunicode.c', 'memory.c'):
            objects.append(str(own / name) + '.o')
            subprocess.run(['clang', *flags, '-w', '-c', str(own / name), '-o', objects[-1]], check=True)
        cls.program = own / 'volume'
        subprocess.run(['clang++', '-std=c++20', *flags, '-Wall', '-Wextra', '-Werror', str(ROOT / 'tests/fixtures/fat_volume/host.cpp'), *objects,
                        '-o', str(cls.program)], check=True)

    def whole(self, kind):
        done = subprocess.run([str(self.program), kind], capture_output=True, text=True, timeout=900)
        self.assertEqual((done.returncode, done.stdout.strip().splitlines()[-1:]), (0, ['ok']), done.stdout[-600:] + done.stderr[-3000:])
        for how in ('pulled', 'cut'):  # so many turns, each broken off one write later
            self.assertGreater(int(re.search(rf'{how} at each of (\d+) writes', done.stdout)[1]), 100)

    def test_fat32(self):
        self.whole('fat32')

    def test_exfat(self):
        self.whole('exfat')


if __name__ == '__main__':
    unittest.main()
