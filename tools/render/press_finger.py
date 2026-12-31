"""A finger on tiles that are no button, with a tap and a hold of someone's choice (docs/BUTTON.md, "On any other tile"),
on the real firmware on the host (tools/render/host.py), through ESPHome's own touchscreen: what the screen sends and
where it goes. The layout goes through the app's own rules and message builder.

    ESPHOME="uvx --python 3.13 --from esphome==2026.11.1 esphome" python tools/render/press_finger.py cyd guition ...

Every check that fails is a FAIL line; pictures land in .esphome/press-finger/out/<variant>/.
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
from button_finger import NOTE, Finger  # noqa: E402

TEMP = {'state': '21.5', 'attributes': {'friendly_name': 'Outside', 'unit_of_measurement': '°C', 'device_class': 'temperature'}}
LAMP = {'state': 'on', 'attributes': {'friendly_name': 'Lamp', 'brightness': 128, 'supported_color_modes': ['brightness'], 'color_mode': 'brightness'}}
AWAY = {'state': 'unavailable', 'attributes': {}}
BACK = {'tap': {'local': 'back'}}
# Name, entity, its state and options; three to a page, the least a board shows.
TILES = [
    ('Outside', 'sensor.outside', TEMP, {'button': {'tap': {'page': 4}, 'hold': NOTE}}),
    ('Plain', 'light.plain', LAMP, {}),
    ('Swapped', 'light.swapped', LAMP, {'button': {'tap': {'local': 'none'}, 'hold': {'local': 'toggle'}}}),
    ('Asks', 'light.asks', LAMP, {'button': {'tap': {'local': 'toggle'}, 'ask': True}}),
    ('Clock', 'screen.clock', {}, {'button': {'tap': NOTE, 'ask': True}}),
    ('Away', 'light.away', AWAY, {'button': {'tap': {**NOTE, 'page': 4}, 'hold': {'local': 'toggle'}}}),
    ('Held', 'light.held', LAMP, {'button': {'hold': {'page': 4}}}),
    ('Tapped', 'light.tapped', LAMP, {'button': {'tap': {'page': 4}}}),
    ('Front', 'lock.front', {'state': 'locked', 'attributes': {'friendly_name': 'Front'}}, {'button': {'hold': {'page': 4}}}),
    ('Last', 'sensor.last', TEMP, {'button': BACK}),
]


class Presses(Finger):
    def heard(self, call):
        """Home Assistant's part: an action gets its answer, or the screen says over everything that none came."""
        self.calls.append(call)
        if getattr(call, 'call_id', 0):
            self.client.send_homeassistant_action_response(call.call_id)

    async def touch(self, name, seconds=0.1, settle=0.7):
        page = self.page_of[name]
        await self.call('render_close_cards')
        await self.call('show_page', page=str(page + 1))
        await self.page_done(page)
        await asyncio.sleep(0.8)
        return await self.again(name, seconds, settle)

    async def again(self, name, seconds=0.1, settle=0.7):
        """A finger on the tile where it is now: the presses and the services the screen sent for it."""
        x, y = await self.center(self.index[name])
        since = len(self.calls)
        await self.call('render_finger', x=x, y=y, down=True)
        await asyncio.sleep(seconds)
        await self.call('render_finger', x=x, y=y, down=False)
        await asyncio.sleep(settle)
        presses = [(p.get('key'), p.get('press')) for p in self.presses(self.calls, since)]
        services = [c.service for c in self.calls[since:] if c.service.split('.')[0] in ('light', 'lock', 'homeassistant')]
        return presses, services

    async def page(self):
        return (await self.probe())[0]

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
        self.subscribe_logs()
        self.calls = []
        self.client.subscribe_service_calls(self.heard)
        if 'render_skip_calibration' in self.services:
            await self.call('render_skip_calibration')
        await self.call('render_time', epoch=int(run.MOMENT.timestamp()))
        shape = json.loads((run.REPO / 'screen_manager/app/boards.json').read_text())[self.item.board]
        side = shape['orientations']['portrait' if self.item.rotation else 'landscape']
        grid = send_layout.Grid(side['columns'], side['rows'])
        self.sender = send_layout.api_sender(self.client, services)
        region = dict(keepalive=120, clock_24h=True, numbers='point', group_min=1, percent_space=False)
        self.page_of = {name: i // 3 for i, (name, *_) in enumerate(TILES)}
        tiles = [dict(entity=entity, name=name, slot=(i // 3) * grid.slots + i % 3, options=options) for i, (name, entity, _, options) in enumerate(TILES)]
        states = {entity: state for _, entity, state, _ in TILES}
        record = send_layout.migrate_legacy(dict(title='Presses', tiles=tiles, page_titles=['One', 'Two', 'Three', 'Four']), grid)
        compiled = send_layout.compile_tiles(record['layout'], grid)
        values = [send_layout.state_message(i, tile, states) for i, tile in enumerate(compiled)]
        self.index = {tile['name']: i for i, tile in enumerate(compiled)}
        slot = {tile['name']: str(tile['slot']) for tile in compiled}
        await self.sender.synchronize(self.inbox.object_id, record, region, values, [[{'k': 'clock'}] for _ in record['layout']['pages']])
        await self.call('render_page', page=0)
        await self.page_done(0)
        await self.render('one', timeout=6)

        self.check(await self.touch('Outside') == ([], []) and await self.page() == 3, 'a tap on a temperature goes to page 4')
        self.check(await self.again('Last') == ([], []) and await self.page() == 0, 'a tap on a temperature goes back')
        got = await self.touch('Outside', 1.0)
        self.check(got == ([(slot['Outside'], 'hold')], []) and await self.page() == 0, f'a hold tells the app, once: {got}')

        got = await self.touch('Plain')
        self.check(got[0] == [] and len(got[1]) == 1, f'a lamp nobody changed still switches on a tap: {got}')
        got = await self.touch('Plain', 1.0)
        self.check(got == ([], []), f'and only opens its card on a hold: {got}')
        await self.render('plain-held', timeout=4)

        got = await self.touch('Swapped')
        self.check(got == ([], []), f'a tap set to nothing does nothing: {got}')
        got = await self.touch('Swapped', 1.0)
        self.check(got[0] == [] and len(got[1]) == 1, f'a hold set to On / off switches, once: {got}')

        got = await self.touch('Asks')
        self.check(got == ([], []), f'a lamp that asks first does not switch: {got}')
        await self.render('asks', timeout=4)
        got = await self.again('Asks')
        self.check(got[0] == [] and len(got[1]) == 1, f'it does on the second tap: {got}')
        got = await self.touch('Clock')
        self.check(got == ([], []), f'a clock that asks first tells the app nothing: {got}')
        got = await self.again('Clock')
        self.check(got == ([(slot['Clock'], 'tap')], []), f'it does on the second tap: {got}')
        await self.touch('Clock')
        await self.render('clock-asks', timeout=4)  # a clock never stands still: after the check, or its time is up
        await asyncio.sleep(4.2)
        got = await self.again('Clock')
        self.check(got == ([], []), f'a second tap that comes too late asks again: {got}')

        got = await self.touch('Away', 1.0)
        self.check(got == ([], []), f'a lamp that is away does not switch: {got}')
        got = await self.touch('Away')
        self.check(got == ([(slot['Away'], 'tap')], []) and await self.page() == 3, f'but runs its action and goes to page 4: {got}')

        got = await self.touch('Held')
        self.check(got[0] == [] and len(got[1]) == 1 and await self.page() == 2, f'a hold of its own leaves the tap alone: {got}')
        await self.touch('Held', 1.0)
        self.check(await self.page() == 3, 'and goes to page 4')
        got = await self.touch('Tapped', 1.0)
        self.check(got == ([], []) and await self.page() == 2, f"a tap of its own leaves the hold the lamp's card: {got}")
        got = await self.touch('Tapped')
        self.check(got == ([], []) and await self.page() == 3, f'and goes to page 4: {got}')
        got = await self.touch('Front')
        self.check(got == ([], []), f'a lock still asks before it opens: {got}')
        got = await self.again('Front')
        self.check(got == ([], ['lock.unlock']), f'and opens on the second tap: {got}')
        return len(self.checks), len(self.fails)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('variants', nargs='*')
    parser.add_argument('--out', type=Path, default=run.REPO / '.esphome' / 'press-finger' / 'out')
    args = parser.parse_args()
    esphome = shlex.split(os.environ.get('ESPHOME', 'esphome'))
    pictures, bad = run.Pictures(), []
    for key in args.variants or [v.key for v in host.variants()]:
        build = host.Build(host.variant(key), tree=run.REPO, work=None, esphome=esphome)
        started = time.monotonic()
        ok, output = build.compile()
        if not ok:
            print(f'{key}: BUILD FAILED\n{output[-4000:]}', flush=True)
            bad.append(key)
            continue
        finger = Presses(build, args.out.resolve() / key, pictures)
        try:
            said = asyncio.run(finger.run())
        except Exception as error:
            said = f'stopped: {type(error).__name__}: {error}'
        print(f'{key}: {said} ({time.monotonic() - started:.0f} s) {finger.warnings} fails={finger.fails}', flush=True)
        if finger.fails or 'stopped' in str(said):
            bad.append(key)
    print(f'DONE, failed: {bad or "none"}', flush=True)
    sys.exit(bool(bad))


if __name__ == '__main__':
    main()
