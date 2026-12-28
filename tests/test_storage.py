"""The SD card of a screen from the app (screen_manager/app/storage.py, docs/STORAGE.md), against a screen that speaks the
wire over real HTTP (storage_screen.py): what goes right, and each thing that can go wrong."""
import asyncio
import io
import logging
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT / 'screen_manager' / 'app'), str(ROOT / 'tests')]

try:
    from aiohttp import web
    HAS_AIOHTTP = True
except ImportError:
    HAS_AIOHTTP = False

try:
    from PIL import Image
    HAS_PILLOW = True
except ImportError:
    HAS_PILLOW = False

if HAS_AIOHTTP and HAS_PILLOW:
    import photo_album
    import picture_links
    import storage
    from storage import Fault, card_of, free_name, join, moment, path_ok, safe_name
    from storage_screen import Card, StorageScreen

OLD = 46 << 25 | 8 << 21 | 3 << 16 | 14 << 11 | 5 << 5  # 2026-08-03 14:05


def photo(width=1600, height=1200, kind='JPEG', colour=(200, 90, 30), **more):
    image = Image.new('RGB', (width, height), colour)
    image.paste((20, 60, 200), (0, 0, width // 3, height // 2))
    out = io.BytesIO()
    image.save(out, kind, **more)
    return out.getvalue()


@unittest.skipUnless(HAS_AIOHTTP and HAS_PILLOW, 'Run using .venv-portal/bin/python for server tests')
class Rules(unittest.TestCase):
    def test_a_path_is_what_the_screen_takes(self):
        for good in ('/', '/a', '/Tessera/photos/été 1.jpg'):
            self.assertTrue(path_ok(good), good)
        for bad in ('', 'a', '/a//b', '/a/', '/../a', '/a/..', '/a:b', '/a\\b', '/a\nb', '/' + 'a' * 300, None):
            self.assertFalse(path_ok(bad), bad)

    def test_a_name_a_card_can_hold(self):
        self.assertEqual(safe_name('C:\\fakepath\\IMG 1.HEIC'), 'IMG 1.HEIC')
        self.assertEqual(safe_name('../../etc/passwd'), 'passwd')
        self.assertEqual(safe_name('a:b*c?.jpg'), 'a_b_c_.jpg')
        self.assertEqual(safe_name('..hidden'), 'hidden')
        self.assertEqual(safe_name(''), 'file')
        self.assertEqual(safe_name('.jpg', 'photo'), 'jpg')
        long = safe_name('é' * 300 + '.jpeg')
        self.assertTrue(long.endswith('.jpeg') and path_ok(join('/Tessera/photos', long)))

    def test_a_taken_name_gets_a_number_whatever_its_capitals(self):
        self.assertEqual(free_name('a.jpg', []), 'a.jpg')
        self.assertEqual(free_name('a.jpg', ['A.JPG']), 'a (2).jpg')
        self.assertEqual(free_name('a.jpg', ['a.jpg', 'a (2).jpg']), 'a (3).jpg')
        self.assertEqual(free_name('notes', ['notes']), 'notes (2)')

    def test_fat_time(self):
        self.assertEqual(moment(OLD), '2026-08-03T14:05')
        self.assertEqual(moment(0), '')
        self.assertEqual(moment(None), '')

    def test_the_record(self):
        self.assertIsNone(card_of(None))
        self.assertIsNone(card_of({'state': 'odd'}))
        self.assertEqual(card_of({'state': 'empty', 'n': 2, 'mb': 4}), {'state': 'empty', 'n': 2})
        self.assertEqual(card_of({'state': 'ready', 'fs': 'exfat', 'mb': 100, 'free_mb': 900, 'n': True}),
                         {'state': 'ready', 'fs': 'exfat', 'mb': 100, 'free_mb': 100, 'n': 0})


@unittest.skipUnless(HAS_AIOHTTP and HAS_PILLOW, 'Run using .venv-portal/bin/python for server tests')
class Photos(unittest.TestCase):
    def test_a_photo_fills_the_glass_and_is_never_larger_than_it_was(self):
        self.assertEqual(photo_album.target((4032, 3024), (1280, 800)), (1280, 960))
        self.assertEqual(photo_album.target((3024, 4032), (1280, 800)), (960, 1280))
        self.assertEqual(photo_album.target((300, 200), (800, 480)), (300, 200))
        self.assertEqual(photo_album.target((12000, 2000), (800, 480)), (1600, 267))

    def test_it_is_baseline_upright_and_says_nothing_of_where(self):
        exif = Image.Exif()
        exif[0x0112] = 6          # held upright
        exif[0x010F] = 'A camera'
        exif.get_ifd(0x8825)[2] = (52.0, 22.0, 0.0)
        data, small = photo_album.ready(photo(exif=exif, progressive=True), (800, 480))
        made = Image.open(io.BytesIO(data))
        self.assertEqual(made.size, (600, 800))
        self.assertFalse(made.info.get('progressive'))
        self.assertEqual(dict(made.getexif()), {0x0112: 1})
        self.assertNotIn(b'A camera', data)
        self.assertEqual(photo_album.small_inside(data[:storage.HEAD_OURS]), small)
        self.assertLessEqual(len(small), photo_album.SMALL_BYTES)

    def test_a_busy_photo_keeps_its_small_picture_within_the_head(self):
        noise = Image.effect_noise((2400, 1800), 90).convert('RGB')
        out = io.BytesIO()
        noise.save(out, 'JPEG', quality=95)
        data, small = photo_album.ready(out.getvalue(), (1280, 800))
        self.assertEqual(photo_album.small_inside(data[:storage.HEAD_OURS]), small)

    def test_the_small_picture_of_a_camera_is_turned_as_its_photo(self):
        inside = photo(160, 120)
        block = photo_album.exif_with(inside)
        turned = block.replace(b'\x12\x01\x03\x00\x01\x00\x00\x00\x01\x00', b'\x12\x01\x03\x00\x01\x00\x00\x00\x06\x00')
        self.assertNotEqual(block, turned)
        found = photo_album.small_inside(photo(exif=turned)[:65536])
        self.assertEqual(Image.open(io.BytesIO(found)).size, (120, 160))

    def test_anything_else_has_no_small_picture(self):
        for raw in (b'', b'\xff\xd8', b'\xff\xd8\xff\xe1\x00\x20Exif\0\0II*\0\xff\xff\xff\xff', b'not a photo' * 50, photo(), photo(kind='PNG')):
            self.assertIsNone(photo_album.small_inside(raw))


@unittest.skipUnless(HAS_AIOHTTP and HAS_PILLOW, 'Run using .venv-portal/bin/python for server tests')
class WithAScreen(unittest.IsolatedAsyncioTestCase):
    async def asyncSetUp(self):
        logging.getLogger('storage').setLevel(logging.ERROR)
        self.screen = StorageScreen(Card(files={
            '/DCIM/IMG_1.HEIC': (b'h' * 2000, OLD), '/DCIM/100/IMG_2.JPG': (b'j' * 3000, OLD),
            '/recipes.pdf': (b'p' * 500, OLD), '/.Trashes/x': (b'', OLD), '/System Volume Information/log': (b'1', OLD)}))
        self.online, self.changes = True, 0
        self.now = 0.0  # added to the clock, to let time pass
        self.saved = {name: getattr(storage, name) for name in ('KNOCK_SECONDS', 'SILENT_SECONDS')}
        self.port = 0
        await self.serve()
        self.hear()

    async def serve(self):
        """The app's service on its port, as after a start: it knows no link and no file."""
        loop = asyncio.get_running_loop()
        self.storage = storage.Storage(self.send, self.base, lambda inbox: self.online, lambda inbox: (800, 480),
                                       self.changed, clock=lambda: loop.time() + self.now)
        self.runner = web.AppRunner(picture_links.web_app(picture_links.Links(), storage=self.storage), access_log=None, shutdown_timeout=0.05)
        await self.runner.setup()
        site = web.TCPSite(self.runner, '127.0.0.1', self.port, reuse_address=True)
        await site.start()
        self.port = site._server.sockets[0].getsockname()[1]

    async def asyncTearDown(self):
        self.storage.forget('s')
        if self.screen.task:
            self.screen.task.cancel()
        await self.runner.cleanup()
        for name, value in self.saved.items():
            setattr(storage, name, value)

    def changed(self):
        self.changes += 1

    async def send(self, inbox, message):
        return await self.screen.take(message)

    async def base(self, inbox):
        return f'http://127.0.0.1:{self.port}'

    def hear(self):
        self.storage.heard('s', card_of(self.screen.record()))

    def put(self, name, data, **more):
        view = self.storage.start('s', name, len(data), **more)
        for at in range(0, len(data), storage.MAX_PIECE):
            self.storage.piece('s', view['id'], at, data[at:at + storage.MAX_PIECE])
        return view['id']

    async def until(self, number, *states, seconds=8):
        """The upload's view once it is in one of `states`."""
        for _ in range(int(seconds / 0.02)):
            upload = self.storage.desk('s').uploads.get(number)
            if upload and upload.state in states:
                return upload.view()
            await asyncio.sleep(0.02)
        self.fail(f'never {states}: {upload and upload.view()}')

    # ----- what goes right -----
    async def test_a_photo_goes_to_the_card_and_shows_in_the_album(self):
        self.assertEqual((await self.storage.overview('s'))['photos'], {'count': 0, 'bytes': 0, 'first': []})
        raw = photo()
        number = self.put('IMG 7.png', raw)
        await self.until(number, 'done')
        data, _ = self.screen.card.files['/Tessera/photos/IMG 7.jpg']
        self.assertEqual(Image.open(io.BytesIO(data)).size, (800, 600))
        self.assertEqual(self.storage.desk('s').uploads[number].bytes, bytearray(), 'the app let the photo go')
        self.assertIsNone(self.storage.desk('s').uploads[number].job.data)
        before = len(self.screen.seen)
        [one] = await self.storage.photos('s')
        self.assertEqual((one['name'], one['size'], one['picture']), ('IMG 7.jpg', len(data), True))
        self.assertTrue((await self.storage.small('s', one['key'])).startswith(b'\xff\xd8'))
        self.assertEqual(len(self.screen.seen), before, 'what the app just sent it need not ask')
        self.assertEqual((await self.storage.delete('s', [one['key']]))['deleted'], 1, 'with the time the screen gave it')
        self.assertNotIn('/Tessera/photos/IMG 7.jpg', self.screen.card.files)
        self.assertEqual(await self.storage.photos('s'), [])

    async def test_the_screensaver_knows_how_many_photos_there_are(self):
        """photos_there: asked of the card once, in its own time, and followed from then on."""
        told = []
        self.storage.album_changed = lambda: told.append(self.storage.photos_there('s'))
        async def settle():
            for _ in range(2000):
                if self.storage.desk('s').counting.done():
                    return
                await asyncio.sleep(0.01)
        self.assertEqual(self.storage.photos_there('s'), 0)
        await settle()
        asked = len(self.screen.seen)
        for _ in range(20):
            self.assertEqual(self.storage.photos_there('s'), 0)
        self.assertEqual(len(self.screen.seen), asked, 'not asked again while nothing changed')
        await self.until(self.put('a.png', photo()), 'done')
        self.assertEqual((self.storage.photos_there('s'), told), (1, [1]))
        # What was read of the card is forgotten once the page closed; the count stays.
        self.storage.desk('s').uploads.clear()
        self.now += storage.IDLE_SECONDS + 1
        self.storage.tidy()
        self.assertIsNone(self.storage.desk('s').album)
        self.assertEqual(self.storage.photos_there('s'), 1)
        # A person copied photos at a computer: the last count holds until the album is read again. A PNG is none.
        self.screen.card.files.update({'/Tessera/photos/b.JPG': (b'b', OLD), '/Tessera/photos/c.png': (b'c', OLD)})
        self.screen.n += 1
        self.hear()
        self.assertEqual(self.storage.photos_there('s'), 1)
        await settle()
        self.assertEqual((self.storage.photos_there('s'), told[-1]), (2, 2))
        self.storage.heard('s', {'state': 'empty', 'n': 99})
        self.assertEqual(self.storage.photos_there('s'), 0)

    async def test_a_screen_that_does_not_say_the_time_is_asked_for_the_list(self):
        self.screen.untimed = True
        await self.storage.photos('s')
        await self.until(self.put('a.jpg', photo()), 'done')
        [one] = await self.storage.photos('s')
        self.assertEqual((await self.storage.delete('s', [one['key']]))['deleted'], 1)

    async def test_the_same_name_twice_is_two_files(self):
        first, second = self.put('a.jpg', photo()), self.put('A.JPG', photo(colour=(1, 2, 3)))
        await self.until(first, 'done')
        await self.until(second, 'done')
        self.assertEqual(sorted(path for path in self.screen.card.files if path.startswith('/Tessera')),
                         ['/Tessera/photos/A (2).jpg', '/Tessera/photos/a.jpg'])

    async def test_the_same_name_at_the_same_time_is_two_files(self):
        # Both ask the card for its names before either has one: whichever goes first, the other sees it.
        album, asked = self.storage._album, []

        async def slow(inbox, *more):
            asked.append(inbox)
            for _ in range(200):
                if len(asked) > 1:
                    break
                await asyncio.sleep(0.01)
            return await album(inbox, *more)

        self.storage._album = slow
        first, second = self.put('a.jpg', photo()), self.put('A.JPG', photo(colour=(1, 2, 3)))
        await self.until(first, 'done')
        await self.until(second, 'done')
        names = sorted(path.lower() for path in self.screen.card.files if path.startswith('/Tessera'))
        self.assertEqual(names, ['/tessera/photos/a (2).jpg', '/tessera/photos/a.jpg'])

    async def test_files_are_a_tree_with_the_folders_first(self):
        root = (await self.storage.files('s'))['entries']
        self.assertEqual([(one['name'], one['folder']) for one in root], [('DCIM', True), ('recipes.pdf', False)])
        self.assertEqual(root[1]['at'], '2026-08-03T14:05')
        self.assertEqual(await self.storage.count_of('s', root[0]['key']), {'files': 2, 'bytes': 5000})
        inside = (await self.storage.files('s', root[0]['key']))['entries']
        self.assertEqual([one['name'] for one in inside], ['100', 'IMG_1.HEIC'])
        self.assertEqual((await self.storage.delete('s', [root[0]['key']]))['deleted'], 1)
        self.assertNotIn('/DCIM/IMG_1.HEIC', self.screen.card.files)
        self.assertIn('/recipes.pdf', self.screen.card.files)

    async def test_a_file_goes_as_it_is_into_the_folder_that_is_open(self):
        root = (await self.storage.files('s'))['entries']
        data = bytes(range(256)) * 10000
        await self.until(self.put('song.mp3', data, album=False, key=root[0]['key']), 'done')
        self.assertEqual(self.screen.card.files['/DCIM/song.mp3'][0], data)
        await self.until(self.put('list.txt', b'milk', album=False), 'done')
        self.assertEqual(self.screen.card.files['/list.txt'][0], b'milk')

    async def test_the_card_by_what_it_is_for(self):
        self.screen.card.files |= {'/Tessera/photos/b.jpg': (photo(40, 30), OLD), '/Tessera/weather_log/1.csv': (b'x' * 70, OLD),
                                   '/Tessera/photos/note.txt': (b'x', OLD)}
        self.screen.card.extra_mb = 100
        self.screen.n += 1
        self.hear()
        seen = await self.storage.overview('s')
        self.assertEqual((seen['photos']['count'], len(seen['photos']['first'])), (1, 1))
        [plugin] = seen['plugins']
        self.assertEqual((plugin['id'], plugin['files'], plugin['bytes']), ('weather_log', 1, 70))
        self.assertTrue(seen['others_there'])
        self.assertGreater(seen['others'], 99 * 1024 * 1024)
        self.assertEqual([one['name'] for one in (await self.storage.files('s', plugin='weather_log'))['entries']], ['1.csv'])
        self.assertEqual((await self.storage.delete('s', [plugin['key']]))['deleted'], 1)

    async def test_a_small_picture_a_photo_of_the_person_carries_is_read_from_its_head(self):
        self.screen.card.files['/big.jpg'] = (photo(exif=photo_album.exif_with(photo(160, 120))) + b'\0' * 2_000_000, OLD)
        self.screen.card.files['/plain.jpg'] = (photo() + b'\0' * 2_000_000, OLD)
        self.screen.card.files['/little.png'] = (photo(300, 300, 'PNG'), OLD)
        keys = {one['name']: one['key'] for one in (await self.storage.files('s'))['entries']}
        self.assertEqual(Image.open(io.BytesIO(await self.storage.small('s', keys['big.jpg']))).size, (160, 120))
        self.assertIsNone(await self.storage.small('s', keys['plain.jpg']))
        self.assertIsNotNone(await self.storage.small('s', keys['little.png']))
        self.assertTrue((await self.storage.large('s', keys['little.png'])).startswith(b'\xff\xd8'))
        with self.assertRaises(Fault):
            await self.storage.small('s', keys['recipes.pdf'])

    async def test_what_a_person_waits_for_goes_before_the_files(self):
        self.screen.hold = asyncio.Event()
        first, second = self.put('a.jpg', photo()), self.put('b.jpg', photo(colour=(9, 9, 9)))
        await self.until(first, 'sending', 'checking')
        await self.until(second, 'waiting')
        with self.assertRaises(Fault) as busy:
            self.storage.start('s', 'c.jpg', 10)
        self.assertEqual(busy.exception.why, 'enough')
        listing = asyncio.ensure_future(self.storage.files('s'))
        await asyncio.sleep(0.05)
        self.screen.hold.set()
        await listing
        await self.until(second, 'done')
        done = [do for do, _ in self.screen.seen]
        self.assertLess(len(done) - 1 - done[::-1].index('list'), len(done) - 1 - done[::-1].index('put'))

    # ----- what goes wrong -----
    async def test_a_full_card_says_so(self):
        self.screen.card.extra_mb = self.screen.card.mb - 64
        self.assertEqual((await self.until(self.put('a.jpg', photo()), 'failed'))['why'], 'full', 'the screen refuses')
        self.screen.n += 1
        self.hear()
        seen = len(self.screen.seen)
        self.assertEqual((await self.until(self.put('b.jpg', photo()), 'failed'))['why'], 'full')
        self.assertEqual(len(self.screen.seen), seen, 'a card known to be full is not asked')

    async def test_a_card_pulled_out_waits_and_goes_on_when_it_is_back(self):
        card = self.screen.card
        self.screen.pull_at = 1
        number = self.put('a.jpg', photo())
        view = await self.until(number, 'waiting')
        while not view['why']:
            await asyncio.sleep(0.02)
            view = self.storage.desk('s').uploads[number].view()
        self.assertEqual(view['why'], 'gone')
        self.assertEqual(self.storage.desk('s').card['state'], 'empty')
        with self.assertRaises(Fault) as gone:
            await self.storage.files('s')
        self.assertEqual(gone.exception.why, 'gone')
        self.screen.insert(card)
        self.hear()
        self.now += 11
        await self.until(number, 'done')
        self.assertIn('/Tessera/photos/a.jpg', card.files)

    async def test_a_screen_that_goes_away_gets_the_file_when_it_is_back(self):
        storage.KNOCK_SECONDS = 0.05
        self.screen.silent = True
        number = self.put('a.txt', b'x' * 100, album=False)
        await self.until(number, 'sending', 'checking')
        self.online = False
        self.now += storage.PUT_SECONDS + 1
        await self.until(number, 'waiting')
        self.assertEqual(self.storage.watch('s', [number])[0]['why'], 'offline')
        another = self.put('b.txt', b'y', album=False)
        await asyncio.sleep(0.05)
        self.assertEqual(self.storage.watch('s', [another])[0], {'id': another, 'state': 'waiting', 'percent': 0, 'why': 'offline', 'name': 'b.txt'})
        with self.assertRaises(Fault) as away:
            await self.storage.files('s')
        self.assertEqual(away.exception.why, 'offline')
        self.online, self.screen.silent = True, False
        await self.until(number, 'done')
        await self.until(another, 'done')
        self.assertEqual(self.screen.card.files['/a.txt'][0], b'x' * 100)

    async def test_a_screen_that_never_ends_a_file_does_not_hold_the_line(self):
        storage.KNOCK_SECONDS = 0.02
        self.screen.silent = True
        number = self.put('a.txt', b'x', album=False)
        for _ in range(storage.MAX_SILENT):
            await self.until(number, 'sending', 'checking')
            self.now += storage.PUT_SECONDS + 1
            self.storage.upload('s', number)  # its page is still there
            await asyncio.sleep(0.6)
        self.assertEqual((await self.until(number, 'failed'))['why'], 'broken')

    async def test_an_answer_that_breaks_off_is_asked_again(self):
        self.screen.cut = 1
        self.assertEqual(len((await self.storage.files('s'))['entries']), 2)
        self.screen.cut = 1
        number = self.put('a.txt', b'once', album=False)
        await asyncio.sleep(0.1)
        await self.until(number, 'done')
        self.assertEqual([path for path in self.screen.card.files if path.startswith('/a')], ['/a.txt'], 'the second time it was there')

    async def test_bytes_that_came_damaged_go_once_more_and_then_fail(self):
        self.screen.spoil = 1
        await self.until(self.put('a.txt', b'abc', album=False), 'done')
        self.screen.spoil = 9
        self.assertEqual((await self.until(self.put('b.txt', b'abc', album=False), 'failed'))['why'], 'broken')
        self.assertNotIn('/b.txt', self.screen.card.files)

    async def test_a_busy_screen_is_asked_again(self):
        self.screen.busy = 2
        number = self.put('a.txt', b'abc', album=False)
        await asyncio.sleep(0.2)
        for _ in range(40):
            if self.storage.desk('s').uploads[number].state == 'done':
                break
            self.now += 3
            self.storage.upload('s', number)
            await asyncio.sleep(0.2)
        self.assertEqual(self.screen.card.files['/a.txt'][0], b'abc')
        self.screen.busy = 99
        asked = asyncio.ensure_future(self.storage.files('s'))
        for _ in range(20):
            await asyncio.sleep(0.1)
            self.now += 1
        with self.assertRaises(Fault) as busy:
            await asked
        self.assertEqual(busy.exception.why, 'busy')

    async def test_a_worn_card_and_a_file_that_is_no_photo(self):
        self.assertEqual((await self.until(self.put('a.jpg', b'not a photo'), 'failed'))['why'], 'unreadable')
        self.screen.worn = True
        self.assertEqual((await self.until(self.put('b.jpg', photo()), 'failed'))['why'], 'card')

    async def test_a_name_taken_behind_the_app_s_back(self):
        await self.storage.photos('s')
        self.screen.card.files['/Tessera/photos/a.jpg'] = (b'other', OLD)  # the app's list does not have it
        number = self.put('a.jpg', photo())
        await self.until(number, 'done')
        self.assertEqual(self.screen.card.files['/Tessera/photos/a.jpg'][0], b'other')
        self.assertIn('/Tessera/photos/a (2).jpg', self.screen.card.files)

    async def test_another_file_under_the_name_is_never_deleted(self):
        key = next(one['key'] for one in (await self.storage.files('s'))['entries'] if not one['folder'])
        self.screen.card.files['/recipes.pdf'] = (b'another', OLD + 9)
        done = await self.storage.delete('s', [key, 'f' * 20])
        self.assertEqual(done, {'deleted': 0, 'failed': [(key, 'changed'), ('f' * 20, 'changed')]})
        self.assertIn('/recipes.pdf', self.screen.card.files)

    # ----- another card in the slot, so quick that nobody saw it empty -----
    def exchange(self, files):
        self.screen.insert(Card(files=files))

    async def test_nothing_is_deleted_from_another_card_than_the_one_that_was_looked_at(self):
        root = {one['name']: one for one in (await self.storage.files('s'))['entries']}
        same = {'/DCIM/mine.jpg': (b'the only copy', OLD), '/recipes.pdf': (b'p' * 500, OLD)}  # the same name, size and time
        self.exchange(same)
        for name in ('DCIM', 'recipes.pdf'):
            done = await self.storage.delete('s', [root[name]['key']])
            self.assertEqual((done['deleted'], [why for _, why in done['failed']]), (0, ['changed']), name)
        self.assertLessEqual(set(same), set(self.screen.card.files))
        # What is read of the new card can be deleted from it, and what was read of the old one is forgotten.
        root = {one['name']: one for one in (await self.storage.files('s'))['entries']}
        self.assertEqual((await self.storage.delete('s', [root['DCIM']['key']]))['deleted'], 1)
        self.assertNotIn('/DCIM/mine.jpg', self.screen.card.files)

    async def test_several_at_once_stop_when_the_card_is_another(self):
        keys = [one['key'] for one in (await self.storage.files('s'))['entries']]
        self.exchange({'/DCIM/mine.jpg': (b'the only copy', OLD), '/recipes.pdf': (b'p' * 500, OLD)})
        done = await self.storage.delete('s', keys)
        self.assertEqual((done['deleted'], {why for _, why in done['failed']}, len(done['failed'])), (0, {'changed'}, len(keys)))
        self.assertIn('/recipes.pdf', self.screen.card.files)

    async def test_no_picture_of_the_card_before_is_shown_for_the_one_after(self):
        self.screen.card.files['/a.jpg'] = (photo(), OLD)
        self.screen.n += 1
        self.hear()
        [one] = [one for one in (await self.storage.files('s'))['entries'] if one['name'] == 'a.jpg']
        self.exchange({'/a.jpg': (photo(colour=(250, 10, 10)), OLD)})
        with self.assertRaises(Fault) as refused:
            await self.storage.large('s', one['key'])
        self.assertEqual(refused.exception.why, 'changed')

    async def test_a_folder_stays_with_a_screen_that_names_no_card(self):
        [folder] = [one for one in (await self.storage.files('s'))['entries'] if one['folder']]
        self.storage.desk('s').word = ''
        self.assertEqual((await self.storage.delete('s', [folder['key']]))['failed'], [(folder['key'], 'changed')])

    async def test_a_file_that_stood_there_already_is_not_taken_away_with_a_cancelled_one(self):
        raw = b'b' * 5000
        self.screen.card.files['/same.bin'] = (raw, OLD)
        desk = self.storage.desk('s')
        desk.undone['gone'] = ('/same.bin', len(raw))
        self.storage._undo(desk, '/same.bin', len(raw), 'application/json', b'{"ok": true, "there": true, "time": 5, "n": 1}')
        self.assertEqual((desk.jobs, self.screen.card.files['/same.bin'][0]), ([], raw))

    async def test_a_cancelled_file_is_let_go_and_the_rest_goes_on(self):
        self.screen.hold = asyncio.Event()
        first, second = self.put('a.bin', b'a' * 3_000_000, album=False), self.put('b.bin', b'b' * 10, album=False)
        await self.until(first, 'sending', 'checking')
        self.storage.cancel('s', first)
        self.screen.hold.set()
        self.storage.desk('s').knocked = -1e9
        await self.until(second, 'done')
        self.assertNotIn('/a.bin', [path for path in self.screen.card.files if path == '/a.bin' and self.storage.desk('s').uploads.get(first)])
        self.assertEqual(self.storage.watch('s', [first])[0]['why'], 'lost')

    async def test_a_file_cancelled_while_the_screen_finishes_it_goes_again(self):
        """Seen on a real screen (2026-12-13): all bytes were there, the person cancelled, and the photo stood on the card."""
        real, gate, there = self.screen.do_put, asyncio.Event(), asyncio.Event()
        async def do_put(http, job):
            done = await real(http, job)
            there.set()
            await gate.wait()
            return done
        self.screen.do_put = do_put
        number = self.put('a.jpg', photo())
        await asyncio.wait_for(there.wait(), 8)
        self.assertIn('/Tessera/photos/a.jpg', self.screen.card.files)
        self.storage.cancel('s', number)
        gate.set()
        for _ in range(400):
            if self.screen.seen and self.screen.seen[-1][0] == 'delete' and not self.storage.desk('s').current:
                break
            await asyncio.sleep(0.01)
        self.assertEqual([path for path in self.screen.card.files if path.startswith('/Tessera/photos/')], [])
        self.assertEqual((self.storage.desk('s').undone, await self.storage.photos('s')), ({}, []))

    async def test_a_page_that_went_away_takes_its_files_along(self):
        self.screen.hold = asyncio.Event()
        number = self.put('a.txt', b'abc', album=False)
        await self.until(number, 'sending', 'checking')
        self.now += storage.AWAY_SECONDS + 1
        for _ in range(100):
            if not self.storage.desk('s').uploads:
                break
            await asyncio.sleep(0.02)
        self.assertEqual(self.storage.desk('s').uploads, {})

    async def test_a_hundred_photos_leave_nothing_in_the_app(self):
        """A quarter goes well, a quarter is stopped, a quarter's page is closed, and a quarter's screen goes away."""
        import gc
        import tracemalloc
        noise = io.BytesIO()
        Image.effect_noise((1600, 1200), 60).convert('RGB').save(noise, 'JPEG', quality=90)
        raw = noise.getvalue()
        self.assertGreater(len(raw), 500_000)

        async def one(number):
            kind, desk = number % 4, self.storage.desk('s')
            if kind == 0:
                await self.until(self.put('a.jpg', raw), 'done')
                [entry] = await self.storage.photos('s')
                await self.storage.small('s', entry['key'])
                await self.storage.large('s', entry['key'])
                self.storage.watch('s', list(desk.uploads))
                await self.storage.delete('s', [entry['key']])
                return
            self.screen.hold = asyncio.Event()
            upload = self.put('b.jpg', raw)
            await self.until(upload, 'sending', 'checking')
            if kind == 1:
                self.storage.cancel('s', upload)
            elif kind == 2:
                self.now += storage.AWAY_SECONDS + 1
            else:
                self.online = False
                self.now += storage.PUT_SECONDS + 1
                await asyncio.sleep(0.02)
                self.now += storage.AWAY_SECONDS + 1
            self.screen.hold.set()
            for _ in range(200):
                if not desk.uploads and (self.screen.task is None or self.screen.task.done()):
                    break
                await asyncio.sleep(0.02)
            self.assertEqual(desk.uploads, {})
            self.online = True
            self.screen.card.files.pop('/Tessera/photos/b.jpg', None)
            self.screen.part.clear()
            self.screen.n += 1
            self.hear()

        def held():
            self.screen.seen.clear()
            gc.collect()
            return tracemalloc.get_traced_memory()[0]
        asyncio.get_running_loop().set_debug(False)  # a loop that debugs keeps where each of its callbacks came from
        tracemalloc.start()
        try:
            # aiohttp keeps the last 128 addresses it read, and every job has one of its own: a list with an end, and none
            # of ours. So the count starts once it is full.
            for number in range(160):
                await one(number)
                if number in (59, 159):
                    self.now += storage.IDLE_SECONDS + 1
                    self.storage.tidy()
                    before, after = (held(), 0) if number == 59 else (before, held())
        finally:
            tracemalloc.stop()
        desk = self.storage.desk('s')
        left = {name: getattr(desk, name) for name in ('token', 'jobs', 'current', 'uploads', 'keys', 'small', 'album', 'rest', 'counts')}
        self.assertEqual(left, {'token': '', 'jobs': [], 'current': None, 'uploads': {}, 'keys': {}, 'small': {}, 'album': None, 'rest': None, 'counts': {}})
        self.assertEqual(self.storage.tokens, {})
        self.assertFalse([thing for thing in gc.get_objects() if isinstance(thing, (storage.Job, storage.Upload))], 'a job or a file is still held')
        print(f'\nthe app after 100 more photos: {after - before:+d} bytes (a photo is {len(raw)})')
        self.assertLess(after - before, 100_000, 'a fraction of one photo, after a hundred')

    async def test_a_link_is_one_screen_s_and_dies(self):
        await self.storage.files('s')
        token = self.storage.desk('s').token
        self.assertEqual((await self.storage.serve_next(token))[0], 204)
        self.assertEqual((await self.storage.serve_next('x' * 20))[0], 404)
        self.now += storage.LINK_SECONDS + 1
        self.assertEqual((await self.storage.serve_next(token))[0], 404)
        self.assertNotIn(token, self.storage.tokens)

    async def test_no_name_is_in_the_knock(self):
        sent = []
        async def send(inbox, message):
            sent.append(message)
            return await self.screen.take(message)
        self.storage.send = send
        await self.storage.files('s')
        self.assertEqual([set(message) for message in sent], [{'op', 'u'}])


if __name__ == '__main__':
    unittest.main()
