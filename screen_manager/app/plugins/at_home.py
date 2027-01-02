"""Why a plugin suits this home, for the store's shelf "Suits your home" (docs/PLUGINS.md, "Finding a plugin").

Nobody keeps a list of which plugin is for whom: the reason is read from what the plugin's manifest says it needs and
from what this Home Assistant has. The strongest one counts, in this order:

- `integration`: it calls actions of an integration that is not Home Assistant's own, and that integration is here;
- `device`: one device here fills two or more of the entities one of its tiles asks for (a printer, a toothbrush);
- `entity`: a tile wants entities with certain attributes, and there is one;
- `country`: it reads a service whose address ends in this home's country (nos.nl for a home in the Netherlands);
- `domain`: everything it does is for one kind of thing (calendars, media players), and this home has one.

It stays in the app: nothing of it leaves the home, and nothing is asked of anyone for it."""
import core
import plugin_manifest as pm

# Kinds of things that say something about a home. A light, a switch or a sensor is in every one.
TELLING = ('calendar', 'climate', 'lock', 'media_player', 'timer', 'todo', 'vacuum', 'water_heater')
# Country addresses the world uses for anything: they say nothing about where a service is for.
ANYWHERE = ('ai', 'cc', 'co', 'fm', 'gg', 'io', 'is', 'lol', 'ly', 'me', 'sh', 'so', 'to', 'tv', 'ws')
# Actions every Home Assistant has: calling one says nothing about an integration.
EVERYWHERE = core.DOMAINS | core.HEADER_ONLY_DOMAINS | {'homeassistant', 'notify', 'persistent_notification', 'script'}
STRENGTH = ('integration', 'device', 'entity', 'country', 'domain')


class Home:
    """What of this Home Assistant the reasons read, gathered once for a whole list of plugins."""

    def __init__(self, ha):
        states = getattr(ha, 'states', None) or {}
        registry = {item['entity_id']: item for item in getattr(ha, 'registry', None) or ()
                    if isinstance(item, dict) and isinstance(item.get('entity_id'), str)}
        self.states = {eid: (state or {}).get('attributes') or {} for eid, state in states.items() if isinstance(eid, str)}
        self.domains = {eid.split('.', 1)[0] for eid in self.states}
        self.services = set(getattr(ha, 'services', None) or ())
        self.integrations = getattr(ha, 'integration_names', None) or {}
        self.country = str(getattr(ha, 'country', None) or '').lower()
        self.names = {device['id']: str(device.get('name_by_user') or device.get('name') or '')
                      for device in getattr(ha, 'devices', None) or () if isinstance(device, dict) and device.get('id')}
        # (entity, its device, its device class, its translation key), of entities in use that belong to a device.
        self.parts = [(eid, item['device_id'], attributes.get('device_class') or item.get('original_device_class'), item.get('translation_key'))
                      for eid, attributes in self.states.items()
                      if (item := registry.get(eid)) and item.get('device_id') and not item.get('disabled_by')]


def actions(manifest):
    """The actions a plugin calls, as `domain.service`."""
    rights = manifest['permissions']
    return [*rights['home_assistant_actions'], *(c.removeprefix('call_service:') for c in rights['ha_commands'] if c.startswith('call_service:'))]


def integrations(manifest, home):
    """The integrations of this home a plugin calls actions of, by domain."""
    called = {action.split('.', 1)[0] for action in actions(manifest)}
    return sorted(domain for domain in called if domain in home.services and domain not in EVERYWHERE | home.domains)


def integration(manifest, home):
    found = integrations(manifest, home)
    return {'kind': 'integration', 'name': home.integrations.get(found[0]) or found[0].replace('_', ' ').title()} if found else None


def device(manifest, home):
    best = None
    for tile in manifest['tiles']:
        options = [o for o in tile['options'] if o.get('kind') == 'entity' and (o.get('device_class') or o.get('matches'))]
        if len(options) < 2:
            continue
        filled = {}
        for eid, owner, device_class, key in home.parts:
            for option in options:
                if pm.entity_fits(option, eid, device_class, key):
                    filled.setdefault(owner, set()).add(option['id'])
        for owner, ids in filled.items():
            if len(ids) >= 2 and home.names.get(owner) and (best is None or (len(ids), best[1]) > (best[0], home.names[owner])):
                best = (len(ids), home.names[owner])
    return {'kind': 'device', 'name': best[1]} if best else None


def entity(manifest, home):
    for tile in manifest['tiles']:
        wanted = tile.get('has_attributes')
        if not wanted:
            continue
        for eid, attributes in sorted(home.states.items()):
            if eid.split('.', 1)[0] in tile['domains'] and all(name in attributes for name in wanted):
                return {'kind': 'entity', 'name': str(attributes.get('friendly_name') or eid)}
    return None


def country(manifest, home):
    if not home.country or home.country in ANYWHERE:
        return None
    ending = 'uk' if home.country == 'gb' else home.country
    return {'kind': 'country', 'name': home.country.upper()} \
        if any(host.lower().rsplit('.', 1)[-1] == ending for host in manifest['permissions']['network']) else None


def domain(manifest, home):
    asked = {d for tile in manifest['tiles'] for d in tile['domains']} | {action.split('.', 1)[0] for action in actions(manifest)}
    return {'kind': 'domain', 'name': next(iter(asked))} if len(asked) == 1 and asked <= set(TELLING) & home.domains else None


def reason(manifest, home):
    """{"kind": one of STRENGTH, "name": what it is about}, or None for a plugin nothing here points to."""
    return next((found for rule in (integration, device, entity, country, domain) if (found := rule(manifest, home))), None)
