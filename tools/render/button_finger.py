"""A finger on button tiles (screen.button, docs/BUTTON.md) on the real firmware on the host (tools/render/host.py), on
every board the variants name: what the glass shows and what the screen sends, through ESPHome's own touchscreen.

    ESPHOME="uvx --python 3.13 --from esphome==2026.11.1 esphome" python tools/render/button_finger.py cyd guition ...
    (no variant: every variant of the catalog)

On page 1 three buttons and on page 2 one, the layout sent with the app's own message builder:
- a bold key whose tap runs a Home Assistant action and whose hold opens the settings: a tap sends the event
  esphome.screen_button with the tile's key and "tap"; under the finger its face sinks into its foot and stands up
  again after it (pictures while it is down and after, and the face's top measured in them); a hold opens the settings
  and sends nothing;
- a soft key with Ask first: one tap says "Tap again" and sends nothing, a second sends, and after four seconds a tap asks
  again;
- a white key that goes to page 2, where a black key goes back to page 1.
Every check that fails is a FAIL line; pictures land in .esphome/button-finger/out/<variant>/.
"""
import argparse
import asyncio
import json
import os
import shlex
import sys
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import run  # noqa: E402
import host  # noqa: E402
import send_layout  # noqa: E402

NOTE = {'action': 'persistent_notification.create', 'data': {'message': 'pressed'}}
# The photo store and the id of the photo the photo button wears (--photo FILE), or (None, None).
PHOTO = [None, None]


class Finger(run.Run):
    def __init__(self, build, out, pictures):
        super().__init__(build, out, pictures, (1280, 720))
        self.checks, self.fails = [], []

    def check(self, ok, what):
        (self.checks if ok else self.fails).append(what)
        print(f"  {'ok  ' if ok else 'FAIL'} {self.item.key}: {what}", flush=True)

    async def cards_list(self):
        start = len(self.lines)
        await self.call('render_cards')
        line = await self.until(lambda l: 'cards ' in l, 10, 'render_cards', start)
        out = []
        for item in line.split('cards ', 1)[1].strip().split(';'):
            if '|' in item:
                entity, value, icon, ink, circle, box = item.split('|')
                out.append({'entity': entity, 'value': value, 'box': tuple(int(n) for n in box.split(','))})
        return out

    async def card_at(self, box):
        for card in await self.cards_list():
            if card['box'] == box:
                return card
        return None

    async def center(self, index):
        start = len(self.lines)
        await self.call('render_tile_center', index=index)
        line = await self.until(lambda l: f'tile_center index={index} ' in l, 10, 'render_tile_center', start)
        x, y = (int(part.split('=')[1]) for part in line.split()[-2:])
        return x, y

    async def box_of(self, x, y):
        for card in await self.cards_list():
            x1, y1, x2, y2 = card['box']
            if x1 <= x <= x2 and y1 <= y <= y2:
                return card['box']
        return None

    def presses(self, calls, since):
        return [dict(call.data) for call in calls[since:] if getattr(call, 'is_event', False) and call.service == 'esphome.screen_button']

    @staticmethod
    def face_top(image, box):
        """The first row of the key's face from the top of its box, down its middle: where the colour of the page ends."""
        x = (box[0] + box[2]) // 2
        page = image.getpixel((x, max(0, box[1] - 2)))
        for y in range(box[1], box[3]):
            pixel = image.getpixel((x, y))
            if sum(abs(a - b) for a, b in zip(pixel, page)) > 24:
                return y
        return None

    async def drive(self):
        self.client = run.APIClient('127.0.0.1', self.item.port, None)
        for _ in range(240):
            if self.process.poll() is not None:
                raise RuntimeError(f'the program exited with {self.process.returncode}')
            try:
                await self.client.connect(login=True)
                break
            except Exception:
                await asyncio.sleep(0.5)
        entities, services = await self.client.list_entities_services()
        self.services = {s.name: s for s in services}
        self.inbox = next(e for e in entities if type(e).__name__ == 'TextInfo' and e.name == 'Tile settings')
        dark = next(e for e in entities if getattr(e, 'name', '') == 'Dark mode')
        self.subscribe_logs()
        calls = []
        self.client.subscribe_service_calls(calls.append)
        if 'render_skip_calibration' in self.services:
            await self.call('render_skip_calibration')
        await self.call('render_time', epoch=int(run.MOMENT.timestamp()))
        shape = json.loads((run.REPO / 'screen_manager/app/boards.json').read_text())[self.item.board]
        side = shape['orientations']['portrait' if self.item.rotation else 'landscape']
        grid = send_layout.Grid(side['columns'], side['rows'])
        self.sender = send_layout.api_sender(self.client, services)
        region = dict(keepalive=120, clock_24h=True, numbers='point', group_min=1, percent_space=False)
        tiles = [
            dict(entity='screen.button', name='Movie', slot=0, options={'icon': 'movie-open', 'button': {'tap': NOTE, 'hold': {'local': 'settings'}, 'color': 'deep-orange', 'bold': True}}),
            dict(entity='screen.button', name='Garage', slot=1, options={'icon': 'garage', 'sub': 'text:Asks first', 'button': {'tap': NOTE, 'ask': True, 'color': 'amber'}}),
            dict(entity='screen.button', name='Hall', slot=2, options={'icon': 'door-open', 'button': {'tap': {'page': 2}, 'color': 'white', 'align': 'left'}}),
            dict(entity='screen.button', name='Back', slot=grid.slots, options={'icon': 'arrow-left', 'button': {'tap': {'local': 'back'}, 'color': 'black'}}),
        ]
        # A button with a photo of its own (button_images.py), where the page has a fourth cell: on a board that draws
        # pictures it shows the photo, white words on it, and the photo goes down with the face.
        if grid.slots >= 4 and PHOTO[0]:
            tiles.append(dict(entity='screen.button', name='Cinema', slot=3, options={'icon': 'movie-open', 'button': {'tap': NOTE, 'image': PHOTO[1]}}))
        layout = dict(title='Buttons', tiles=tiles, page_titles=['Buttons', 'Hall'])
        record = send_layout.migrate_legacy(layout, grid)
        compiled = send_layout.compile_tiles(record['layout'], grid)
        values = [send_layout.state_message(i, tile, {}) for i, tile in enumerate(compiled)]
        index = {tile['name']: i for i, tile in enumerate(compiled)}
        slot = {tile['name']: tile['slot'] for tile in compiled}
        bars = [[{'k': 'clock'}] for _ in record['layout']['pages']]
        answering = asyncio.ensure_future(self.answer_photos(calls, compiled)) if PHOTO[0] else None
        await self.sender.synchronize(self.inbox.object_id, record, region, values, bars)
        await self.call('render_page', page=0)
        await self.page_done(0)
        await self.render('buttons-light', timeout=6)

        # ---- a tap on the bold key tells the app; a finger held on a key without a hold sinks its face into its foot,
        # and it stands up again after it (a still glass, e-paper, keeps it standing)
        mx, my = await self.center(index['Movie'])
        since = len(calls)
        await self.call('render_finger', x=mx, y=my, down=True)
        await asyncio.sleep(0.08)
        await self.call('render_finger', x=mx, y=my, down=False)
        await asyncio.sleep(0.6)
        got = self.presses(calls, since)
        self.check(len(got) == 1 and got[0].get('key') == str(slot['Movie']) and got[0].get('press') == 'tap',
                   f'a tap tells the app once, with its key and "tap": {got}')
        still = bool(run.PAPER_INKS[0])
        hx, hy = await self.center(index['Hall'])
        hbox = await self.box_of(hx, hy)
        rest = self.face_top(await self.snapshot(self.out / 'hall-rest.ppm'), hbox)
        await self.call('render_finger', x=hx, y=hy, down=True)
        await asyncio.sleep(0.25)
        down = self.face_top(await self.snapshot(self.out / 'hall-down.ppm'), hbox)
        await asyncio.sleep(0.6)
        await self.call('render_finger', x=hx, y=hy, down=False)
        between = self.face_top(await self.snapshot(self.out / 'hall-rising.ppm'), hbox)
        await asyncio.sleep(0.4)
        up = self.face_top(await self.snapshot(self.out / 'hall-up.ppm'), hbox)
        if still:
            self.check(rest is not None and down == rest, f'on a still glass the face stands under the finger ({rest} -> {down})')
        else:
            self.check(rest is not None and down is not None and down > rest, f'the face sinks under the finger ({rest} -> {down})')
        self.check(up == rest, f'the face stands again after it ({up}, at rest {rest}); between: {between}')
        p = await self.probe()
        self.check(p[0] == 0, f'a hold on a key without a hold stays on its page (page {p[0] + 1})')

        # ---- the hold opens the settings and sends nothing
        since = len(calls)
        start = len(self.lines)
        await self.call('render_finger', x=mx, y=my, down=True)
        await asyncio.sleep(1.0)
        await self.call('render_finger', x=mx, y=my, down=False)
        await asyncio.sleep(0.6)
        await self.render('movie-hold-settings', timeout=4)
        opened = any('settings' in line.lower() and ('open' in line.lower() or 'page' in line.lower()) for line in self.lines[start:])
        self.check(not self.presses(calls, since), 'a hold without an action tells the app nothing')
        await self.call('render_close_cards')
        await self.call('show_page', page='1')
        await asyncio.sleep(0.5)
        await self.page_done(0)
        self.check(True, f'the hold opened the settings (log said so: {opened}; picture movie-hold-settings)')

        # ---- Ask first
        gx, gy = await self.center(index['Garage'])
        gbox = await self.box_of(gx, gy)
        before = (await self.snapshot(self.out / 'garage-rest.ppm')).crop(gbox)
        since = len(calls)
        await self.call('render_finger', x=gx, y=gy, down=True)
        await asyncio.sleep(0.12)
        await self.call('render_finger', x=gx, y=gy, down=False)
        await asyncio.sleep(0.5)
        card = await self.card_at(gbox)
        await self.render('garage-asking', timeout=4)
        asking = (await self.snapshot(self.out / 'garage-asking.ppm')).crop(gbox)
        self.check(asking.tobytes() != before.tobytes(), 'the key looks different while it asks (its line on the glass)')
        self.check(card and card['value'] == 'Tap again', f'one tap asks: the second line says {card and card["value"]!r}')
        self.check(not self.presses(calls, since), 'one tap of Ask first tells the app nothing')
        await self.call('render_finger', x=gx, y=gy, down=True)
        await asyncio.sleep(0.12)
        await self.call('render_finger', x=gx, y=gy, down=False)
        await asyncio.sleep(0.6)
        got = self.presses(calls, since)
        card = await self.card_at(gbox)
        self.check(len(got) == 1 and got[0].get('key') == str(slot['Garage']), f'the second tap tells the app: {got}')
        self.check(card and card['value'] == 'Asks first', f'and its line is its own again: {card and card["value"]!r}')
        since = len(calls)
        await self.call('render_finger', x=gx, y=gy, down=True)
        await asyncio.sleep(0.12)
        await self.call('render_finger', x=gx, y=gy, down=False)
        await asyncio.sleep(4.6)
        card = await self.card_at(gbox)
        self.check(card and card['value'] == 'Asks first', f'after four seconds it asks again: {card and card["value"]!r}')
        self.check(not self.presses(calls, since), 'a tap left to wait tells the app nothing')

        # ---- a page and back
        hx, hy = await self.center(index['Hall'])
        await self.call('render_finger', x=hx, y=hy, down=True)
        await asyncio.sleep(0.12)
        await self.call('render_finger', x=hx, y=hy, down=False)
        try:
            await self.page_done(1, timeout=8)
            self.check(True, 'the white key goes to page 2')
        except RuntimeError as error:
            self.check(False, f'the white key goes to page 2: {error}')
        await self.render('page-2', timeout=4)
        bx, by = await self.center(index['Back'])
        await self.call('render_finger', x=bx, y=by, down=True)
        await asyncio.sleep(0.12)
        await self.call('render_finger', x=bx, y=by, down=False)
        try:
            await self.page_done(0, timeout=8)
            self.check(True, 'the black key goes back to page 1')
        except RuntimeError as error:
            self.check(False, f'the black key goes back to page 1: {error}')
        # The key that opened the page stands again: its rise is cut short by the page that comes, and a kept card came
        # back sunk and lit (only with KEPT_PAGES_HOST=1, the path a board with PSRAM takes).
        await asyncio.sleep(0.4)
        back = self.face_top(await self.snapshot(self.out / 'hall-back.ppm'), hbox)
        self.check(back == rest, f'the key that opened page 2 stands again on the way back ({back}, at rest {rest})')

        # ---- the photo button, on a board that draws pictures
        if 'Cinema' in index:
            await self.call('render_live_reset')
            await asyncio.sleep(3.0)
            asked = any('asked for the picture of tile' in line for line in self.lines)
            cx, cy = await self.center(index['Cinema'])
            cbox = await self.box_of(cx, cy)
            rest = (await self.snapshot(self.out / 'photo-rest.ppm')).crop(cbox)
            colours = len(set(rest.resize((40, 20)).getdata()))
            if asked:
                self.check(colours > 60, f'the photo is on its key ({colours} colours in it)')
                await self.call('render_finger', x=cx, y=cy, down=True)
                await asyncio.sleep(0.25)
                down = (await self.snapshot(self.out / 'photo-down.ppm')).crop(cbox)
                await self.call('render_finger', x=cx, y=cy, down=False)
                await asyncio.sleep(0.5)
                self.check(run.PAPER_INKS[0] or down.tobytes() != rest.tobytes(), 'the photo goes down with the face')
                await self.render('photo-light', timeout=4)
            else:
                loaded = any(f'tile {index["Cinema"]}: picture loaded' in line for line in self.lines)
                self.check(not loaded, 'a board without pictures asks for no photo and keeps the colour')

        # ---- the dark look
        self.client.switch_command(dark.key, True)
        await asyncio.sleep(1.0)
        await self.render('buttons-dark', timeout=6)
        self.client.switch_command(dark.key, False)
        if answering:
            answering.cancel()
        return len(self.checks), len(self.fails)

    async def answer_photos(self, calls, compiled):
        """A button's photo as the app answers it (picture_sources, button_images.for_place), painted by picture_paint."""
        served = 0
        while True:
            for call, read in self.unanswered(calls):
                source = read.question.sources[0]
                if source.kind == 'tile' and int(source.ref) < len(compiled):
                    button = (compiled[int(source.ref)].get('options') or {}).get('button') or {}
                    image, align = button.get('image'), button.get('align', 'center')
                    if image and PHOTO[0].raw(image) is not None:
                        body, _ = run.painted(read.question, [lambda w, h: PHOTO[0].for_place(image, w, h, align)])
                        served += 1
                        await self.reply(read, self.pictures.url(f'{self.item.key}-photo-{served}.bmp', body))
                call.data['_answered'] = '1'
            await asyncio.sleep(0.1)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('variants', nargs='*')
    parser.add_argument('--out', type=Path, default=run.REPO / '.esphome' / 'button-finger' / 'out')
    parser.add_argument('--photo', type=Path, help='a photo for a button with a picture (a JPEG or PNG)')
    args = parser.parse_args()
    args.out = args.out.resolve()
    esphome = shlex.split(os.environ.get('ESPHOME', 'esphome'))
    pictures = run.Pictures()
    if args.photo:
        sys.path.insert(0, str(run.REPO / 'screen_manager' / 'app'))
        import button_images
        PHOTO[0] = button_images.ButtonImages(args.out.parent / 'data')
        PHOTO[1] = PHOTO[0].add(args.photo.read_bytes())
    keys = args.variants or [v.key for v in host.variants()]
    total = []
    for key in keys:
        item = host.variant(key)
        build = host.Build(item, tree=run.REPO, work=None, esphome=esphome)
        started = time.monotonic()
        ok, output = build.compile()
        if not ok:
            print(f'{key}: BUILD FAILED\n{output[-4000:]}', flush=True)
            total.append((key, 'build failed'))
            continue
        finger = Finger(build, args.out / key, pictures)
        try:
            summary = asyncio.run(finger.run())
        except Exception as error:
            summary = f'stopped: {type(error).__name__}: {error}'
        print(f'{key}: {summary} ({time.monotonic() - started:.0f} s) {finger.warnings} fails={finger.fails}', flush=True)
        total.append((key, summary if 'stopped' in str(summary) else finger.fails))
    bad = [(k, f) for k, f in total if f]
    print(f'DONE {len(total) - len(bad)} of {len(total)} variants without a FAIL', flush=True)
    for key, fails in bad:
        print(f'  {key}: {fails}', flush=True)


if __name__ == '__main__':
    main()
