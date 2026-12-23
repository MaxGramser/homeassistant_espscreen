"""The editor with made-up screens that have an SD card: no Home Assistant, no screen, no network but this computer's.

    .venv-portal/bin/python diagnostics/storage_demo.py [port] [folder]
                                                                   the app and the editor, on port 8361, with the JPEGs of
                                                                   a folder as the photos on the card instead of drawn ones
    curl -X POST localhost:<port + 1>/<screen>/<what>              a screen's card: pull, insert, unreadable, offline,
                                                                   online, full, spoil, slow, fast, old

Screens: kitchen (a card with photos and files), living (no card), bedroom (an empty card), hall (older firmware).
Each speaks the wire of docs/STORAGE.md (tests/storage_screen.py), so the app and the editor are the real ones."""
import asyncio
import io
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT / 'screen_manager' / 'app'), str(ROOT / 'tests')]

from aiohttp import web  # noqa: E402
from PIL import Image, ImageDraw, ImageFilter  # noqa: E402
import picture_links  # noqa: E402
import storage  # noqa: E402
from manager import Manager
from server import create_app  # noqa: E402
from storage_screen import Card, StorageScreen  # noqa: E402
from test_page_delivery import Screen as Glass  # noqa: E402
from test_scaling import fake_ha  # noqa: E402

PORT = int(sys.argv[1]) if len(sys.argv) > 1 else 8361
PHOTOS = sorted(Path(sys.argv[2]).glob('*.jpg')) if len(sys.argv) > 2 else []
SCREENS = {'kitchen': ('Kitchen', 'jc4880p443', '800x480 3x3'), 'living': ('Living room', 'jc8012p4a1v2', '1280x800 5x5'),
           'bedroom': ('Bedroom', 'jc1060p470', '1024x600 4x4'), 'hall': ('Hall', 'jc4880p443', '800x480 3x3')}


def photo(number, size=(1500, 1000)):
    """A made-up landscape: a sky, a sun and hills, each number another hour of the day."""
    skies = [((250, 170, 90), (120, 60, 110)), ((150, 200, 240), (60, 120, 200)), ((30, 40, 90), (10, 12, 30)),
             ((240, 200, 210), (150, 110, 170)), ((200, 230, 230), (70, 150, 150))]
    low, high = skies[number % 5]
    width, height = size if number % 4 else size[::-1]
    sky = Image.new('RGB', (1, height))
    for y in range(height):
        sky.putpixel((0, y), tuple(high[i] + (low[i] - high[i]) * y // height for i in range(3)))
    image = sky.resize((width, height))
    draw = ImageDraw.Draw(image)
    sun = width * (number * 37 % 70 + 15) // 100
    draw.ellipse((sun - 70, height // 3 - 70, sun + 70, height // 3 + 70), fill=(255, 240, 200))
    for layer in range(3):
        base, shade = height * (55 + layer * 13) // 100, tuple(max(0, value - 45 * (layer + 1)) for value in low)
        step = width // 6
        draw.polygon([(0, height), *((x * step, base + (x * 53 + number * 29 + layer * 71) % 120 - 60) for x in range(8)), (width, height)], fill=shade)
    image = image.filter(ImageFilter.GaussianBlur(2))
    out = io.BytesIO()
    image.save(out, 'JPEG', quality=86)
    return out.getvalue()


def full_card():
    import photo_album
    card = Card(extra_mb=1700)
    for number in range(len(PHOTOS) or 14):
        data, _ = photo_album.ready(PHOTOS[number].read_bytes() if PHOTOS else photo(number), (800, 480))
        card.files[f'/Tessera/photos/IMG_{2041 + number * 3}.jpg'] = (data, card.stamp() + (number << 11))
    for number in range(3):
        card.files[f'/DCIM/100APPLE/IMG_00{12 + number}.JPG'] = (photo(number + 7), card.stamp())
    card.files['/DCIM/100APPLE/IMG_0016.HEIC'] = (b'h' * 2_400_000, card.stamp())
    card.files |= {'/Music/Sunday morning.mp3': (b'm' * 8_900_000, card.stamp()), '/Music/Rain.mp3': (b'm' * 7_300_000, card.stamp()),
                   '/recipes.pdf': (b'p' * 2_150_000, card.stamp()), '/shopping.txt': (b'milk', card.stamp()),
                   '/Tessera/weather_log/2026-12.csv': (b'c' * 900_000, card.stamp()), '/Tessera/weather_log/2026-11.csv': (b'c' * 1_800_000, card.stamp())}
    return card


class Demo(StorageScreen):
    def __init__(self, card=None, older=False):
        super().__init__(card)
        self.glass, self.older, self.state = Glass(), older, None

    def record(self):
        return {'state': self.state, 'n': self.n} if self.state else super().record()

    async def send(self, message):
        """The whole of a screen: its layout (test_page_delivery.Screen) and its card."""
        answer = await self.glass.send(message)
        if message['op'] == 'storage':
            await self.take(message)
        if message['op'] in ('hello', 'ping') and not self.older:
            answer = {**answer, 'features': ['storage', 'sections', 'screensaver', 'saver_photos', 'saver_card'], 'storage': self.record()}
        return answer


def home(demos):
    ha = fake_ha(firmware='0.77.0', node='kitchen')
    ha.registry = [item for item in ha.registry if item.get('device_id') != 'd1']
    ha.devices, ha.responses, ha.away = [], set(), set()
    for name, (title, board, grid) in SCREENS.items():
        ha.devices.append({'id': name, 'name': title})
        ha.responses.add(f'esphome.{name}_screen_message')
        for entity, original, state in ((f'text.{name}', 'Tile settings', 'Synced'), (f'sensor.{name}_fw', 'Screen firmware', '0.77.0'),
                                        (f'text.{name}_node', 'Device name', name), (f'sensor.{name}_grid', 'Screen layout', grid),
                                        (f'sensor.{name}_board', 'Screen board', board)):
            ha.registry.append({'entity_id': entity, 'platform': 'esphome', 'original_name': original, 'device_id': name})
            ha.states[entity] = {'state': state}

    async def send(inbox, message, action=None, respond=False):
        name = inbox.split('.')[1]
        if name in ha.away:
            raise TimeoutError
        return await demos[name].send(message)
    ha.send = send

    async def request(kind, wait=15, **data):
        return {}
    ha.request = request
    ha.storage_events = asyncio.Queue()
    return ha


async def main():
    demos = {'kitchen': Demo(full_card()), 'living': Demo(), 'bedroom': Demo(Card(mb=30436)), 'hall': Demo(older=True)}
    storage.MIN_FIRMWARE = (0, 77, 0)
    ha = home(demos)
    manager = Manager(ha, Path(tempfile.mkdtemp()) / 'screens.json')

    async def base(inbox):
        return f'http://127.0.0.1:{PORT + 2}'
    manager.storage.base = base
    for name in SCREENS:
        manager.save(f'text.{name}', {'title': SCREENS[name][0], 'tiles': [{'entity': 'light.a', 'name': ''}, {'entity': 'light.b', 'name': ''}]})

    async def control(request):
        name, what = request.match_info['screen'], request.match_info['what']
        demo, inbox = demos[name], f'text.{name}'
        demo.state = None
        if what == 'pull':
            demo.kept, _ = demo.card or getattr(demo, 'kept', None), demo.pull()
        elif what == 'insert':
            demo.insert(getattr(demo, 'kept', None) or demo.card or Card())
        elif what == 'unreadable':
            demo.state = 'unreadable'
        elif what == 'full':
            demo.card.extra_mb = demo.card.mb - 80
            demo.n += 1
        elif what == 'spoil':
            demo.spoil = 9
        elif what in ('slow', 'fast'):
            demo.pace = 0.35 if what == 'slow' else 0
        elif what in ('offline', 'online'):
            (ha.away.add if what == 'offline' else ha.away.discard)(name)
            ha.states[inbox] = {'state': 'unavailable' if what == 'offline' else 'Synced'}
            ha.changed.set()
        if what not in ('offline',):
            ha.storage_events.put_nowait({'device_id': name})
        return web.Response(text='ok\n')
    controls = web.Application()
    controls.router.add_post('/{screen}/{what}', control)
    for app, port in ((create_app(manager, True), PORT), (controls, PORT + 1),
                      (picture_links.web_app(manager.links, storage=manager.storage), PORT + 2)):
        runner = web.AppRunner(app, access_log=None)
        await runner.setup()
        await web.TCPSite(runner, '127.0.0.1', port).start()
    print(f'http://127.0.0.1:{PORT}', flush=True)
    await asyncio.gather(manager.run(), manager.storage_loop())


if __name__ == '__main__':
    asyncio.run(main())
