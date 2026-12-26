"""What a plugin on a screen asks (tessera::send), and what it tells automations (docs/SIGNALS.md)."""
import json
import logging
import time

import plugin_fetch
import plugin_manifest as pm
import plugin_reads
import signals
from plugins.known import glyph, version_tuple
from plugins.sizes import bounded

LOG = logging.getLogger('plugins')

# A fetch the screen asks for (plugin API 0.27, `fetch:<id>` through tessera::send): how many a plugin on one screen may
# ask in a minute. Each is a question of the fetcher, shared and cached as every other, so most never reach the service.
FETCH_ASKS_PER_MINUTE = 20
FETCH_ASK = 'fetch:'


class Answers:
    async def fetch_reply(self, entry, fetch_id, data, inbox=None):
        """The answer to a fetch the screen asks for (0.27, `{"ask": "fetch:<id>", "data": {...}}`): {"ok": True,
        "result": the mapped answer as a tile of that fetch would get it, bounded as a command's} or {"ok": False,
        "error": refused | not_filled | failed}. Refused: no such fetch, one without `asked`, a name of `asked` not
        given, a name it does not have, or a value that is not a text of 1 to 64 of A-Z a-z 0-9 _ . : + - and the space
        (a number is taken as its text). The question is the fetcher's, shared and cached as every other: an answer
        younger than the fetch's `every` is served without asking the service, and a failure waits as always."""
        fetch = entry.fetch(fetch_id) if entry and isinstance(fetch_id, str) else None
        if not fetch or not fetch.get('asked') or not isinstance(data, dict) or set(data) != set(fetch['asked']):
            return {'ok': False, 'error': 'refused'}
        values = {}
        for name in fetch['asked']:
            value = data[name]
            if isinstance(value, bool) or not isinstance(value, (str, int, float)):
                return {'ok': False, 'error': 'refused'}
            word = plugin_fetch.word_of(value)
            if not pm.ASKED_VALUE.match(word):
                return {'ok': False, 'error': 'refused'}
            values[name] = word
        try:
            _, cached = await self.fetcher.get(entry.id, entry.manifest, fetch, values, self.secret_values(entry, inbox))
        except plugin_fetch.FetchRefused as error:
            return {'ok': False, 'error': 'not_filled' if 'not filled' in str(error) else 'refused'}
        if not cached or cached['data'] is None:
            return {'ok': False, 'error': 'failed'}
        try:
            result = plugin_fetch.apply_map(fetch['map'], cached['data'], values, zone=self.zone())
        except Exception as error:   # an answer of another shape than the map expects
            LOG.warning('plugin %s: the answer did not fit its map (%s)', entry.id, error)
            return {'ok': False, 'error': 'failed'}
        if cached['stale']:
            result['stale'] = True
        return {'ok': True, 'result': bounded(result, mapped=True)}

    def fetch_ask_allowed(self, inbox, plugin, now=None):
        """Whether a plugin on this screen may ask one more of its fetches now (FETCH_ASKS_PER_MINUTE), counted."""
        now = time.monotonic() if now is None else now
        recent = [at for at in self.fetch_asks.get((inbox, plugin), ()) if now - at < 60]
        if len(recent) >= FETCH_ASKS_PER_MINUTE:
            self.fetch_asks[(inbox, plugin)] = recent
            return False
        self.fetch_asks[(inbox, plugin)] = recent + [now]
        return True

    async def ask_home(self, ask, data):
        """What Home Assistant answers to a command of a plugin (permissions.ha_commands)."""
        if not ask.startswith('call_service:'):
            return await self.manager.ha.request(ask, **data)
        domain, service = ask.split(':', 1)[1].split('.', 1)
        target = {key: data[key] for key in ('entity_id', 'device_id', 'area_id') if key in data}
        fields = {key: value for key, value in data.items() if key not in target}
        result = await self.manager.ha.request('call_service', domain=domain, service=service,
                                               service_data=fields, target=target, return_response=True)
        return (result or {}).get('response', result) if isinstance(result, dict) else result

    async def reply(self, inbox, screen, plugin, body, preview=False, example=None):
        """The answer to one question of a plugin that runs on this screen. `preview`: its code asks from the editor's
        preview of the screen, where nobody touched anything, so it is answered only what reads (plugin_reads.READS),
        and its questions are counted apart from the screen's own. `example`: the plugin's preview.yaml, which answers
        for the entities only it has."""
        import plugin_examples
        reply = {'re': body.get('re') if isinstance(body.get('re'), int) else 0}
        entry = self.entry_for(self.store.get(inbox, plugin))
        where = 'the preview of ' * preview + (screen.get('name') or inbox)
        ask = body.get('ask')
        data = body.get('data') if isinstance(body.get('data'), dict) else {}
        if entry and isinstance(ask, str) and ask.startswith(FETCH_ASK):
            # A fetch of its own (0.27): its host is in permissions.network already, so it needs no ha_commands.
            fetch_id = ask[len(FETCH_ASK):]
            if not self.fetch_ask_allowed((inbox, 'preview') if preview else inbox, plugin):
                reply.update(ok=False, error='too_often')
            else:
                LOG.info('Plugin %s on %s asks its fetch: %s', plugin, where, fetch_id[:32])
                reply.update(await self.fetch_reply(entry, fetch_id, body.get('data'), inbox))
        elif not entry or not isinstance(ask, str) or ask not in entry.manifest['permissions']['ha_commands'] \
                or preview and not plugin_reads.READS.fullmatch(ask):
            reply.update(ok=False, error='not_allowed')
        else:
            LOG.info('Plugin %s on %s asks Home Assistant: %s', plugin, where, ask)
            try:
                result = plugin_examples.command(example, ask, data, getattr(self.manager.ha, 'states', None) or {}) if example else None
                if result is None:
                    result = await self.ask_home(ask, data)
                # An answer the manifest maps (`answers`) goes as its fields, the rest as it came; both bounded.
                spec = next((a for a in entry.manifest.get('answers') or [] if a['command'] == ask), None)
                if spec:
                    result = {name: plugin_fetch.field_value(result, field, self.zone())
                              for name, field in spec['fields'].items()}
                reply.update(ok=True, result=bounded(result, mapped=bool(spec)))
            except Exception as error:   # Home Assistant said no, or did not answer
                reply.update(ok=False, error=str(error)[:120] or type(error).__name__)
        return reply

    async def answer(self, request):
        """One question of a plugin on a screen: a Home Assistant command its manifest names, asked on its behalf, or one
        of its own fetches with values of the screen (0.27, `fetch:<id>`, fetch_reply), the answer sent back bounded (op
        "plugin"). Every question goes into the log with the screen, the plugin and the command or fetch, never its
        values."""
        if not isinstance(request, dict):
            return
        inbox = getattr(self.manager, 'aliases', {}).get(request.get('inbox'), request.get('inbox'))
        plugin = request.get('plugin')
        screen = self.manager.screen(inbox) if isinstance(inbox, str) else None
        if not screen or not isinstance(plugin, str) or not self.store.get(inbox, plugin):
            return
        try:
            body = json.loads(request.get('body') or '{}')
        except ValueError:
            return
        if not isinstance(body, dict):
            return
        if isinstance(body.get('event'), str):   # tessera::emit(): for Home Assistant's automations, nothing to answer
            if hasattr(self.manager, 'signals'):
                await self.manager.signals.tell(plugin, body['event'], body.get('data'), screen.get('node'))
            return
        reply = await self.reply(inbox, screen, plugin, body)
        action = self.manager.transport(inbox, screen) if hasattr(self.manager, 'transport') else None
        if action:
            await self.manager.send_auxiliary(inbox, {'v': 2, 'op': 'plugin', 'p': plugin, 'm': reply}, action, request)

    def signal_sources(self):
        """The plugins on the home's screens that declare events or actions, as sources of signals.py. Two screens may run
        two versions of one: the newest declares, and a screen is asked only what its own version has."""
        running, found = self.running(), {}
        for inbox, records in self.store.everywhere().items():
            for record in records:
                entry = self.entry_for(record)
                if (entry and record.get('state', 'active') != 'failed' and not self.blocked_record(record)
                        and (entry.manifest.get('events') or entry.manifest.get('actions'))
                        and (entry.id not in found or version_tuple(entry.version) > version_tuple(found[entry.id].version))):
                    found[entry.id] = entry
        return [self.signal_source(entry, running) for entry in found.values()]

    def signal_source(self, entry, running):
        def can(screen, action):
            own = self.known(entry.id, screen['id']) if self.store.get(screen['id'], entry.id) else None
            return bool(own and any(one['id'] == action for one in own.manifest.get('actions') or ())
                        and any(item.get('id') == entry.id for item in running.get(screen['id']) or ()))

        async def do(action, given, screens):
            for screen in screens:
                way = self.manager.transport(screen['id'], screen)
                message = {'v': 2, 'op': 'plugin', 'p': entry.id, 'm': {'action': action, 'data': given}}
                if not way or not await self.manager.send_auxiliary(screen['id'], message, way, self.manager.page_scope(screen['id'])):
                    LOG.warning('Signals: %s %s did not reach %s', entry.id, action, screen.get('node') or screen['id'])
        words = lambda key: dict(entry.texts.get(key) or {'en': key})
        return signals.Source(entry.id, words('name'), glyph(entry.manifest['icon']), entry.manifest['events'], entry.manifest['actions'],
                              entry.texts, can=can, do=do, summary=words('summary'))
