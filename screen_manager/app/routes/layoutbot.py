"""The chat that arranges pages (docs/LAYOUTBOT.md)."""
import logging

from aiohttp import web

import layoutbot
from core import has_module
from i18n import t
from page_layout import FORMAT as PAGE_FORMAT, LayoutError, validate_document
from routes.editor import Controller

LOG = logging.getLogger('screen_manager')


# The answer Layoutbot gives the editor: 2 is a checked plan the editor places (dev 2026-11), 1 was a whole document.
LAYOUTBOT_PLAN = 2


class Layoutbot(Controller):
    def routes(self):
        return [
            web.put('/api/layoutbot', self.change),
            web.post('/api/screens/{inbox}/layoutbot', self.ask),
        ]

    async def ask(self, request):
        """Layoutbot (docs/LAYOUTBOT.md): a sentence and the editor's draft in, a checked plan out (layoutbot.checked),
        made by the AI Task the person connected to Home Assistant; the editor places it (web/src/model/layoutbot.ts).
        Other screens only when the person chose all of them (`all_screens`). It saves nothing and calls no action but
        ai_task.generate_data."""
        data = await request.json()
        inbox = self.manager.aliases.get(request.match_info['inbox'], request.match_info['inbox'])
        screen = self.manager.screen(inbox)
        grid = self.manager.verified_grid(inbox)
        if screen is None or grid is None:
            raise LayoutError(t('addon.errors.not_paired'))
        # Restructuring the person's own tiles (docs/LAYOUTBOT.md, "Restructuring"): a page or the whole screen, asked by
        # its own key in the chat, with or without words of the person's.
        restructure = data.get('restructure') if isinstance(data, dict) and isinstance(data.get('restructure'), dict) else None
        if not isinstance(data, dict) or not isinstance(data.get('prompt'), str) or (not data['prompt'].strip() and restructure is None):
            raise ValueError(t('addon.errors.pages.fields'))
        # An editor from before plans (it applied a whole document the add-on made) would show nothing of this answer:
        # it is told to reload, as an old tab is for a save (LAYOUTBOT_PLAN).
        if data.get('version') != LAYOUTBOT_PLAN:
            raise ValueError(t('addon.errors.refresh_page'))
        agents = layoutbot.agents(self.manager.ha.states)
        if not agents:
            raise ValueError(t('addon.layoutbot.none'))
        draft = validate_document(data.get('layout'), grid)
        agent = data.get('agent') if data.get('agent') in {a['id'] for a in agents} else await layoutbot.preferred(self.manager.ha.request, agents)
        _, entities = self.manager.inventory()
        known = {entity['id'] for entity in entities}
        name_of = lambda item: self.manager.labels.get(item.get('device_id')) or item['name']
        # The other screens with a page document, described to the model only when the person chose all screens.
        if restructure is not None:
            restructure = {'scope': restructure.get('scope'), 'page': restructure.get('page')}
            if not layoutbot.scope_entities(draft, restructure):
                raise ValueError(t('addon.layoutbot.nothing_to_restructure'))
        others = []
        if data.get('all_screens') is True and restructure is None:
            for other in self.manager.screens():
                record = self.manager.store.get(other['id'])
                other_grid = self.manager.verified_grid(other['id'])
                if other['id'] == inbox or not record or record.get('format') != PAGE_FORMAT or other_grid is None:
                    continue
                others.append({'id': other['id'], 'name': name_of(other), 'grid': other_grid,
                               'sections': has_module(other, 'sections'), 'document': record['layout']})
        answer, seconds = await layoutbot.ask(self.manager.ha.request, data['prompt'][:layoutbot.PROMPT_CHARS], draft, grid,
                                              entities, has_module(screen, 'sections'), agent, name=name_of(screen), others=others,
                                              restructure=restructure, area=screen.get('area') or '')
        words = lambda notes: [t(f"addon.layoutbot.notes.{note['key']}", **{k: v for k, v in note.items() if k != 'key'}) for note in notes]
        if restructure is not None:
            plan, notes = layoutbot.restructured(answer, draft, restructure, entities)
            elsewhere = []
        else:
            # Another screen's plan is checked against its saved document; the editor shows it before anything is saved.
            plan, notes, elsewhere = layoutbot.answered(answer, draft, known, others, data.get('all_screens'))
        elsewhere = [{**other, 'notes': words(other['notes'])} for other in elsewhere]
        LOG.info('Layoutbot answered in %.1f s with %s (%d notes, %d other screens)', seconds, agent, len(notes), len(elsewhere))
        return web.json_response({'version': LAYOUTBOT_PLAN, 'reply': answer.get('reply') if isinstance(answer.get('reply'), str) else '',
                                  'plan': plan, 'notes': words(notes), 'elsewhere': elsewhere, 'agent': agent,
                                  'seconds': round(seconds, 1)})

    async def change(self, request):
        """Settings -> Layoutbot: show the bot in the editor or not (choice.Choice)."""
        self.manager.layoutbot.set((await request.json()).get('on'))
        return web.json_response({'layoutbot_on': self.manager.layoutbot.on})
