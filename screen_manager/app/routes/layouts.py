"""A screen's pages: saved, imported from another screen, begun again, and the work that is not saved yet
(docs/PAGES.md)."""
from aiohttp import web

from i18n import screen_t, t
from layout_migrations import migrate_legacy
from layout_store import LayoutStore
from page_layout import flattened, FORMAT as PAGE_FORMAT, grid_of_record, LayoutError, validate_document
from routes.editor import Controller


class Layouts(Controller):
    def routes(self):
        return [
            web.post('/api/firmware-preview/import', self.import_pages),
            web.put('/api/screens/{inbox}', self.save),
            web.post('/api/screens/{inbox}/import', self.import_pages),
            web.post('/api/screens/{inbox}/migration/dismiss', self.dismiss_migration),
            web.post('/api/screens/{inbox}/migration/reset', self.start_fresh),
            web.put('/api/screens/{inbox}/workspace', self.save_workspace),
        ]

    async def save(self, request):
        data = await request.json()
        inbox = self.manager.aliases.get(request.match_info['inbox'], request.match_info['inbox'])
        if self.manager.screen(inbox) is None: raise LayoutError(t('addon.errors.not_paired'))
        if not isinstance(data, dict) or data.get('format') != PAGE_FORMAT:
            raise LayoutError(t('addon.errors.editor_reload'))
        await self.manager.check_supported(request.match_info['inbox'], data)
        record = self.manager.save(request.match_info['inbox'], data)
        return web.json_response({'saved': True, **({'document': record} if record else {})})

    async def import_pages(self, request):
        """Validate an export into a draft; importing never saves or sends it."""
        if 'inbox' in request.match_info and self.manager.screen(request.match_info['inbox']) is None:
            raise LayoutError(t('addon.errors.not_paired'))
        data = await request.json()
        if not isinstance(data, dict) or set(data) != {'document', 'sourceGrid'}:
            raise LayoutError(t('addon.errors.layout.invalid'))
        source = data['document']
        if not isinstance(source, dict): raise LayoutError(t('addon.errors.layout.invalid'))
        if source.get('esp_screens_layout') == 2:
            if set(source) - {'esp_screens_layout', 'sourceGrid', 'layout', 'editor'}:
                raise LayoutError(t('addon.errors.layout.invalid'))
            grid = grid_of_record(source)
            record = {'format': PAGE_FORMAT, 'sourceGrid': source['sourceGrid'],
                      'layout': validate_document(flattened(source.get('layout'))[0], grid), 'revision': ''}
            if 'editor' in source:
                editor = source['editor']
                if not isinstance(editor, dict) or set(editor) != {'positions'}:
                    raise LayoutError(t('addon.errors.pages.workspace_refs'))
                record['workspace'] = LayoutStore._workspace({'revision': '', 'positions': editor['positions']},
                                                              {page['id'] for page in record['layout']['pages']})
        else:
            if source.get('esp_screens_layout', 1) != 1: raise LayoutError(t('addon.errors.layout.invalid'))
            # Old exports omitted their source grid. The editor asks the user
            # to confirm it explicitly before crossing this migration boundary.
            grid = grid_of_record({'sourceGrid': data['sourceGrid']})
            record = {**migrate_legacy({key: value for key, value in source.items() if key != 'esp_screens_layout'}, grid), 'revision': ''}
        return web.json_response(record)

    async def start_fresh(self, request):
        data = await request.json()
        if not isinstance(data, dict) or set(data) != {'revision'}:
            raise LayoutError(t('addon.errors.pages.fields'))
        inbox = self.manager.aliases.get(request.match_info['inbox'], request.match_info['inbox'])
        screen = self.manager.screen(inbox)
        if not screen: raise LayoutError(t('addon.errors.pages.source_grid'))
        record = self.manager.store.start_fresh(inbox, data['revision'], screen_t('screen.status.home'))
        self.manager.ha.changed.set()
        self.manager.notify()
        return web.json_response(record)

    async def dismiss_migration(self, request):
        data = await request.json()
        if not isinstance(data, dict) or set(data) != {'revision'}:
            raise LayoutError(t('addon.errors.pages.fields'))
        inbox = self.manager.aliases.get(request.match_info['inbox'], request.match_info['inbox'])
        record = self.manager.store.dismiss_migration(inbox, data['revision'])
        self.manager.notify()
        return web.json_response(record)

    async def save_workspace(self, request):
        data = await request.json()
        if not isinstance(data, dict) or set(data) != {'revision', 'workspace'}:
            raise LayoutError(t('addon.errors.pages.workspace_refs'))
        inbox = self.manager.aliases.get(request.match_info['inbox'], request.match_info['inbox'])
        workspace = self.manager.store.save_workspace(inbox, data['revision'], data['workspace'])
        self.manager.notify()
        return web.json_response(workspace)
