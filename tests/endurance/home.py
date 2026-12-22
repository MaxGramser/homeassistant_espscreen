"""A home to leave the editor open in: four screens of different glass and a thousand entities, the app's own server in
front of them. Nothing of it is real: Home Assistant is the stand-in the other tests use (test_scaling.fake_ha), so the
editor, the app and the firmware preview are the real ones and only the house is made up.
"""
from pathlib import Path

from aiohttp import ClientConnectionError, web

HERE = Path(__file__).resolve().parent
# A board with a colour glass, a large one, one of e-paper and one of the lite tier: each its own firmware and size.
SCREENS = [('Hall', 'guition', '480x480 2x3'), ('Kitchen', 'jc8012p4a1', '1280x800 5x5'), ('Desk', 'reterminalsticky', '480x800 1x4'),
           ('Attic', 'cyd', '320x240 2x3')]
ENTITIES = 1000


def entities():
    """A house's worth of entities, a few kinds mixed as a library shows them, none with a picture from elsewhere."""
    kinds = [('light', 'on', {'brightness': 140, 'supported_color_modes': ['brightness'], 'color_mode': 'brightness'}),
             ('switch', 'off', {}), ('sensor', '21.5', {'unit_of_measurement': '°C', 'device_class': 'temperature', 'state_class': 'measurement'}),
             ('binary_sensor', 'on', {'device_class': 'door'}), ('automation', 'on', {}), ('scene', '2026-01-01T10:00:00+00:00', {}),
             ('cover', 'open', {'current_position': 60, 'supported_features': 15, 'device_class': 'blind'}),
             ('climate', 'heat', {'temperature': 20, 'current_temperature': 19.5, 'hvac_modes': ['off', 'heat'], 'min_temp': 7, 'max_temp': 30, 'supported_features': 1}),
             ('sensor', '412', {'unit_of_measurement': 'W', 'device_class': 'power', 'state_class': 'measurement'}), ('fan', 'on', {'percentage': 50, 'supported_features': 1})]
    for n in range(ENTITIES):
        domain, state, attributes = kinds[n % len(kinds)]
        yield f'{domain}.thing_{n}', state, {'friendly_name': f'Thing {n} of a name that is rather long', **attributes}


def home_assistant():
    import preview_events
    from test_scaling import fake_ha
    ha = fake_ha(firmware='99.0.0')
    ha.state_events = preview_events.Changes()
    ha.registry, ha.devices, ha.states = [], [], {}
    for name, board, shape in SCREENS:
        key = name.lower()
        ha.devices.append({'id': key, 'name': name})
        for entity, said, state in ((f'text.{key}', 'Tile settings', 'Synced'), (f'sensor.{key}_firmware', 'Screen firmware', '99.0.0'),
                                    (f'text.{key}_node', 'Device name', key), (f'sensor.{key}_board', 'Screen board', board),
                                    (f'sensor.{key}_layout', 'Screen layout', shape)):
            ha.registry.append({'entity_id': entity, 'platform': 'esphome', 'original_name': said, 'device_id': key})
            ha.states[entity] = {'state': state}
    for entity, state, attributes in entities():
        ha.registry.append({'entity_id': entity, 'platform': 'demo'})
        ha.states[entity] = {'state': state, 'attributes': attributes}
    return ha


class NoInternet:
    """The plugins' list and their pictures come from GitHub: not here."""
    closed = False

    def get(self, *_args, **_named):
        raise ClientConnectionError('this home has no internet')

    async def close(self):
        pass


def app(folder, said):
    """The app over that home, its page with `page.js` before the editor's own script. `said` gets what the page says."""
    from manager import Manager
    from server import create_app
    manager = Manager(home_assistant(), Path(folder) / 'screens.json')
    manager.plugins.http = NoInternet()
    names = [entity for entity, _, _ in entities()]
    for at, (name, _, shape) in enumerate(SCREENS):
        columns, rows = (int(part) for part in shape.split()[1].split('x'))
        manager.save(f'text.{name.lower()}', {'title': name, 'tiles': [{'entity': entity, 'name': ''} for entity in names[at * 40:at * 40 + 2 * columns * rows]][:24]})

    @web.middleware
    async def beside(request, handler):
        # The page's own script and what it says, before the app looks at anything: the app does not know of this.
        if request.path == '/endurance.js':
            return web.Response(text=(HERE / 'page.js').read_text(), content_type='text/javascript')
        if request.path == '/endurance':
            said(await request.json())
            return web.Response(text='heard')
        response = await handler(request)
        if request.path == '/':
            response.text = response.text.replace('<head>', '<head><script src="endurance.js"></script>', 1)
        return response
    made = create_app(manager, True)
    made.middlewares.insert(0, beside)
    return made
