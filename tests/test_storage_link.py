"""The screen's side of the SD card against the app's: the firmware's own link (components/smart_display/storage_link.cpp)
runs as a program on this PC (tests/storage_link/host.cpp), with a folder as the card, and the app's service talks to it over
real HTTP. The cases are those of test_storage.py, where the screen is one made up in Python, so the two sides of
docs/STORAGE.md, "The wire", are held to the same words."""
import asyncio
import collections.abc
import json
import os
import shutil
import subprocess
import sys
import tempfile
import time
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import test_storage  # noqa: E402
from test_storage import HAS_AIOHTTP, HAS_PILLOW, OLD, ROOT, photo

if HAS_AIOHTTP and HAS_PILLOW:
    import storage
    from storage import card_of

CXX = shutil.which(os.environ.get('CXX', 'clang++')) or shutil.which('g++')
STUBS = {'defines.h': '', 'hal.h': '#include <cstdint>\nnamespace esphome { uint32_t millis(); }\n',
         'helpers.h': '#include <cstdint>\nnamespace esphome { uint32_t random_uint32(); }\n',
         'log.h': '#include <cstdio>\n#define ESP_LOGW(tag, ...) (std::fputs(tag, stderr), std::fputs(": ", stderr), std::fprintf(stderr, __VA_ARGS__), std::fprintf(stderr, "\\n"))\n#define ESP_LOGI ESP_LOGW\n'}


def build(folder, sanitize='address,undefined'):
    """The firmware's link as a program, with ESPHome's clock and log in three lines."""
    core = Path(folder) / 'esphome' / 'core'
    core.mkdir(parents=True, exist_ok=True)
    for name, text in STUBS.items():
        (core / name).write_text('#pragma once\n' + text)
    program = Path(folder) / ('storage_link' if sanitize else 'storage_link_plain')
    parts = ROOT / 'components' / 'smart_display'
    subprocess.run([CXX, '-std=c++17', '-O1', '-Wall', '-Wextra', '-Werror', *([f'-fsanitize={sanitize}'] if sanitize else []), '-pthread', '-DUSE_SD_CARD', '-DSCREEN_PICTURES',
                    f'-I{folder}', f'-I{ROOT}', str(ROOT / 'tests' / 'storage_link' / 'host.cpp'), str(parts / 'storage_link.cpp'),
                    str(parts / 'http_get.cpp'), '-o', str(program)], check=True)
    return program


def stamp_of(moment):
    t = time.localtime(moment)
    return ((t.tm_year - 1980) << 9 | t.tm_mon << 5 | t.tm_mday) << 16 | t.tm_hour << 11 | t.tm_min << 5 | t.tm_sec // 2


def moment_of(stamp):
    date, clock = stamp >> 16, stamp & 0xFFFF
    if not date:
        return 315532800
    return time.mktime((1980 + (date >> 9), date >> 5 & 15, date & 31, clock >> 11, clock >> 5 & 63, (clock & 31) * 2, 0, 0, -1))


class FolderFiles(collections.abc.MutableMapping):
    """The files of the card as test_storage.py knows them, {path: (bytes, FAT time)}, on a folder."""

    def __init__(self, root):
        self.root = Path(root)

    def __getitem__(self, path):
        file = self.root / path[1:]
        if not file.is_file():
            raise KeyError(path)
        return file.read_bytes(), stamp_of(file.stat().st_mtime)

    def __setitem__(self, path, value):
        file = self.root / path[1:]
        file.parent.mkdir(parents=True, exist_ok=True)
        file.write_bytes(value[0])
        os.utime(file, (moment_of(value[1]),) * 2)

    def __delitem__(self, path):
        (self.root / path[1:]).unlink()

    def __iter__(self):
        return iter(sorted('/' + str(file.relative_to(self.root)) for file in self.root.rglob('*') if file.is_file()))

    def __len__(self):
        return sum(1 for _ in self)

    def __ior__(self, other):
        self.update(other)
        return self


class LinkScreen:
    """test_storage.py's StorageScreen, with the firmware's program behind it."""
    task = held = None

    def __init__(self, program, folder, files, mb=15193):
        self.files, self.mb_, self.extra = FolderFiles(folder), mb, 0
        self.files.update(files)
        self.log = open(Path(folder).parent / 'link.log', 'w')
        self.run = subprocess.Popen([program, folder, str(mb)], stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=self.log, text=True, bufsize=1)
        self.events, self.knocks = [], 0
        self.card = self

    def tell(self, line):
        self.run.stdin.write(line + '\n')

    def record(self):
        self.tell('record')
        while True:
            word, *rest = self.run.stdout.readline().split()
            if word == 'event':
                self.events.append(rest)
                continue
            if rest == ['none']:
                return None
            state, n, fs, mb, free = rest
            return {'state': state, 'n': int(n), **({'fs': fs, 'mb': int(mb), 'free_mb': int(free)} if state == 'ready' else {})}

    def memory(self):
        """(bytes of the heap in use, open files and sockets) of the program."""
        self.tell('memory')
        while True:
            word, *rest = self.run.stdout.readline().split()
            if word == 'memory':
                return int(rest[0]), int(rest[1])
            self.events.append(rest)

    @property
    def n(self):
        return self.record()['n']

    @n.setter
    def n(self, _):
        self.tell('bump')

    @property
    def mb(self):
        return self.mb_

    @property
    def extra_mb(self):
        return self.extra

    @extra_mb.setter
    def extra_mb(self, mb):
        self.extra = mb
        self.tell(f'extra {mb}')

    @property
    def worn(self):
        return None

    @worn.setter
    def worn(self, _):
        self.tell('worn')

    @property
    def pull_at(self):
        return None

    @pull_at.setter
    def pull_at(self, size):
        self.tell(f'pull_at {size}')

    @property
    def hold(self):
        return self.held

    @hold.setter
    def hold(self, event):
        self.tell('hold')

        def go():
            self.tell('go')
        event.set, self.held = go, event

    async def take(self, message):
        self.knocks += 1
        self.tell('knock ' + message['u'])
        return True

    def insert(self, _):
        self.tell('insert')

    def exchange(self, files, after=0):
        """Another card in the slot, at once or after so many files were deleted; its files from now on."""
        folder = Path(self.files.root.parent) / f'card{self.knocks}-{len(files)}'
        folder.mkdir()
        other = FolderFiles(folder)
        other.update(files)
        self.tell(f'swap_after {after} {folder}' if after else f'swap {folder}')
        self.files = other

    def close(self):
        self.run.stdin.close()
        self.run.stdout.close()
        self.code = self.run.wait(10)
        self.log.close()


@unittest.skipUnless(HAS_AIOHTTP and HAS_PILLOW and CXX, 'Needs the server tests\' Python and a C++ compiler')
class TheFirmware(test_storage.WithAScreen):
    @classmethod
    def setUpClass(cls):
        cls.built = tempfile.TemporaryDirectory()
        cls.program = build(cls.built.name)

    @classmethod
    def tearDownClass(cls):
        cls.built.cleanup()

    async def asyncSetUp(self):
        await super().asyncSetUp()
        files = dict(self.screen.card.files)
        self.folder = tempfile.TemporaryDirectory()
        card = Path(self.folder.name) / 'card'
        card.mkdir()
        self.screen = LinkScreen(self.program, str(card), files)
        self.screen.seen = []
        self.hear()
        serve = self.storage.serve_next

        async def seen(token):
            status, body = await serve(token)
            if body:
                job = json.loads(body)
                self.screen.seen.append((job['do'], job['path']))
            return status, body
        self.storage.serve_next = seen

    async def asyncTearDown(self):
        self.screen.tell('go')
        self.screen.close()
        await super().asyncTearDown()
        said = (Path(self.folder.name) / 'link.log').read_text()
        self.folder.cleanup()
        self.assertNotIn('ERROR: AddressSanitizer', said, said[-3000:])
        self.assertNotIn('runtime error', said, said[-3000:])
        for name in ('IMG_', 'recipes', 'DCIM', 'song', 'photo'):
            self.assertNotIn(name, said, 'no name of a file in the screen\'s log')

    # Faults of a screen made up in Python that the firmware's own link does not have: it says a file's time, ends every job,
    # and does not spoil what it was sent.
    test_a_screen_that_does_not_say_the_time_is_asked_for_the_list = None
    test_a_screen_that_goes_away_gets_the_file_when_it_is_back = None
    test_a_screen_that_never_ends_a_file_does_not_hold_the_line = None
    test_an_answer_that_breaks_off_is_asked_again = None
    test_a_busy_screen_is_asked_again = None
    test_a_file_cancelled_while_the_screen_finishes_it_goes_again = None
    test_a_hundred_photos_leave_nothing_in_the_app = None
    test_bytes_that_came_damaged_go_once_more_and_then_fail = None

    # ----- what only the firmware's side can show -----
    def exchange(self, files, after=0):
        self.screen.exchange(files, after)

    async def test_another_card_in_the_middle_of_a_folder_keeps_every_file(self):
        """The person exchanges the card while a folder with many files is being deleted: not one file of the new card goes."""
        for number in range(120):
            self.screen.files[f'/Trip/p{number}.jpg'] = (b'old', OLD)
        self.screen.n += 1
        self.hear()
        [trip] = [one for one in (await self.storage.files('s'))['entries'] if one['name'] == 'Trip']
        new = {f'/Trip/p{number}.jpg': (b'the only copy', OLD) for number in range(120)}
        before = self.screen.files
        self.exchange(new, after=30)
        done = await self.storage.delete('s', [trip['key']])
        self.assertEqual((done['deleted'], [why for _, why in done['failed']]), (0, ['changed']))
        self.assertEqual(sorted(self.screen.files), sorted(new))
        self.assertLess(len(before), 120, 'the old card lost the files it was asked to lose until then')

    async def test_a_file_the_card_cannot_name_is_no_success(self):
        self.screen.files['/Trip/nameless.jpg'] = (b'x', OLD)
        self.screen.n += 1
        self.hear()
        self.screen.tell('nameless')
        [trip] = [one for one in (await self.storage.files('s'))['entries'] if one['name'] == 'Trip']
        done = await self.storage.delete('s', [trip['key']])
        self.assertEqual((done['deleted'], [why for _, why in done['failed']]), (0, ['card']))

    def part(self):
        folder = self.screen.files.root / 'Tessera' / '.part'
        return sorted(file.name for file in folder.iterdir()) if folder.is_dir() else []

    async def test_a_piece_that_was_left_behind_is_cleared_and_nothing_stays(self):
        self.screen.files['/Tessera/.part/0123'] = (b'half a photo', OLD)
        await self.until(self.put('a.jpg', photo()), 'done')
        self.assertEqual(self.part(), [])

    async def test_a_card_whose_room_is_still_counted_is_not_full(self):
        self.screen.tell('counting 600')
        self.assertEqual(self.screen.record()['state'], 'starting')
        await self.until(self.put('a.jpg', photo()), 'done')
        self.assertEqual(self.screen.record()['state'], 'ready')

    async def test_a_worn_card_leaves_nothing(self):
        self.screen.worn = True
        self.assertEqual((await self.until(self.put('b.jpg', photo()), 'failed'))['why'], 'card')
        self.assertEqual((self.part(), [path for path in self.screen.files if path.endswith('b.jpg')]), ([], []))

    async def test_a_large_file_and_one_of_exactly_a_piece(self):
        for size in (1, 8192, 8193, 5_000_000):
            data = os.urandom(size)
            await self.until(self.put(f'f{size}.bin', data, album=False), 'done', seconds=30)
            self.assertEqual(self.screen.files[f'/f{size}.bin'][0], data)

    async def test_a_deep_tree_is_listed_counted_and_deleted_whole(self):
        for number in range(130):
            self.screen.files[f'/Trip/{number % 5}/{number % 3}/p{number}.jpg'] = (b'x' * 10, OLD)
        self.screen.files['/Trip/.hidden/._p1.jpg'] = (b'y', OLD)
        self.screen.n += 1
        self.hear()
        root = {one['name']: one for one in (await self.storage.files('s'))['entries']}
        self.assertEqual(await self.storage.count_of('s', root['Trip']['key']), {'files': 131, 'bytes': 1301})
        listed = await self.storage.ask('s', 'list', '/Trip', deep=True, most=5000)
        self.assertEqual((len(listed['entries']), listed['more']), (130, False))
        short = await self.storage.ask('s', 'list', '/Trip', deep=True, most=50)
        self.assertEqual((len(short['entries']), short['more']), (50, True))
        self.assertEqual((await self.storage.delete('s', [root['Trip']['key']]))['deleted'], 1)
        self.assertFalse((self.screen.files.root / 'Trip').exists())
        self.assertIn('/recipes.pdf', self.screen.files)

    async def test_our_own_folder_and_what_is_no_job_are_refused(self):
        self.screen.files['/Tessera/photos/a.jpg'] = (b'a', OLD)
        for path in ('/', '/Tessera', '/tessera', '/TESSERA', '/Tessera/.part', '/Tessera/.PART', '/Tessera/.Part/x', '/TESSER~1', '/Tessera/PART~1'):
            with self.assertRaises(storage.Fault) as refused:
                await self.storage.ask('s', 'delete', path, folder=True)
            self.assertEqual(refused.exception.why, 'missing')
        with self.assertRaises(storage.Fault) as unknown:
            await self.storage.ask('s', 'format', '/DCIM')
        self.assertEqual(unknown.exception.why, 'unknown')
        with self.assertRaises(storage.Fault) as large:
            await self.storage.ask('s', 'read', '/recipes.pdf', most=10)
        self.assertEqual(large.exception.why, 'large')
        self.assertEqual(await self.storage.ask('s', 'head', '/recipes.pdf', most=10), b'p' * 10)
        self.screen.files['/empty.txt'] = (b'', OLD)
        self.assertEqual(await self.storage.ask('s', 'read', '/empty.txt', most=10), b'')
        self.assertIn('/Tessera/photos/a.jpg', self.screen.files)

    async def test_a_name_of_any_alphabet_comes_and_goes(self):
        for name in ('été à "Nice".txt', 'каникулы.txt', '日本 😀.txt'):
            data = name.encode()
            await self.until(self.put(name, data, album=False), 'done')
        listed = {one['name'] for one in (await self.storage.files('s'))['entries']}
        self.assertLessEqual({'été à _Nice_.txt', 'каникулы.txt', '日本 😀.txt'}, listed)

    async def test_a_card_that_comes_and_goes_is_said_once_each(self):
        self.screen.record()
        await asyncio.sleep(0.05)
        self.screen.events.clear()
        self.screen.tell('pull')
        await asyncio.sleep(0.05)
        self.screen.insert(None)
        await asyncio.sleep(0.05)
        self.screen.record()
        self.assertEqual([state for state, _ in self.screen.events], ['empty', 'ready'])
        self.screen.tell('unreadable')
        self.assertEqual(card_of(self.screen.record())['state'], 'unreadable')



class Memory(TheFirmware):
    """The same program without a sanitizer: what it holds after a hundred rounds is what it held after the first few."""

    @classmethod
    def setUpClass(cls):
        cls.built = tempfile.TemporaryDirectory()
        cls.program = build(cls.built.name, sanitize='')

    async def round(self, number):
        """Everything once: a photo in, shown, listed, counted and deleted, and one that breaks off in each way."""
        name = f'r{number}.jpg'
        await self.until(self.put(name, self.photo), 'done')
        [one] = [one for one in await self.storage.photos('s') if one['name'] == name]
        self.storage.desk('s').small.clear()
        await self.storage.small('s', one['key'])
        await self.storage.large('s', one['key'])
        root = {one['name']: one['key'] for one in (await self.storage.files('s'))['entries']}
        self.storage.desk('s').counts.clear()
        await self.storage.count_of('s', root['DCIM'])
        await self.storage.delete('s', [one['key']])
        with self.assertRaises(storage.Fault):
            await self.storage.ask('s', 'read', '/recipes.pdf', most=10)
        if number % 3 == 0:  # the card is pulled in the middle of a file, and comes back
            self.screen.pull_at = 20000
            waits = self.put('gone.bin', bytes(60000), album=False)
            for _ in range(400):
                if self.storage.desk('s').uploads[waits].why == 'gone':
                    break
                await asyncio.sleep(0.01)
            self.screen.insert(None)
            self.hear()
            self.storage.desk('s').knocked = -1e9
            await self.until(waits, 'done')
            [left] = [one for one in (await self.storage.files('s'))['entries'] if one['name'] == 'gone.bin']
            await self.storage.delete('s', [left['key']])
        if number % 3 == 1:  # the person stops it in the middle
            self.screen.hold = asyncio.Event()
            stopped = self.put('stopped.bin', bytes(900000), album=False)
            await self.until(stopped, 'sending', 'checking')
            self.storage.cancel('s', stopped)
            self.screen.hold.set()
            self.storage.desk('s').knocked = -1e9
            await self.storage.files('s')
        if number % 3 == 2:  # the app goes away in the middle of a file, and starts anew with nothing it knew
            self.screen.hold = asyncio.Event()
            lost = self.put('lost.bin', bytes(900000), album=False)
            await self.until(lost, 'sending', 'checking')
            self.storage.forget('s')
            await self.runner.cleanup()
            self.screen.hold.set()
            await asyncio.sleep(0.05)
            await self.serve()
            self.hear()
        self.storage.desk('s').uploads.clear()

    async def test_a_hundred_rounds_leave_nothing_behind(self):
        self.photo = photo()
        files = None
        for number in range(112):
            await self.round(number)
            if number in (11, 111):
                for _ in range(100):  # the last round's task and its socket are gone
                    heap, descriptors = self.screen.memory()
                    if files is None or descriptors <= files:
                        break
                    await asyncio.sleep(0.02)
                if files is None:
                    before, files = heap, descriptors
        self.assertEqual(descriptors, files, 'a file or a socket stayed open')
        # A Mac counts its heap in pages of its allocator's own (host.cpp), so one page more or less is no leak there; a
        # leak of a hundred bytes a round is ten thousand all the same.
        self.assertLess(heap - before, 8192 if sys.platform == 'darwin' else 4096, f'{heap - before} bytes more after a hundred rounds')
        self.assertEqual(self.part(), [])
        print(f'\nstorage_link after 100 more rounds: {heap - before:+d} bytes, {descriptors - files:+d} open files')


# Only its own case: the rest ran above with the sanitizers.
for name in dir(TheFirmware):
    if name.startswith('test_') and name != 'test_a_hundred_rounds_leave_nothing_behind':
        setattr(Memory, name, None)

if __name__ == '__main__':
    unittest.main()
