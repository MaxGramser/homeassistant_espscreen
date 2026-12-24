"""My screen doesn't work right, and does it work as you expect? (reports.py, feedback.py, docs/REPORTS.md)"""
from aiohttp import web

from i18n import t
from routes.editor import Controller


# Why an answer on the feedback card was not taken (feedback.py), each with a sentence.
FEEDBACK_ERRORS = {'outcome': 'addon.errors.feedback.invalid', 'issues': 'addon.errors.feedback.invalid',
                   'comment': 'addon.errors.feedback.comment', 'board': 'addon.errors.feedback.unknown_board',
                   'deleting': 'addon.errors.feedback.deleting', 'storage': 'addon.errors.feedback.storage',
                   'revision': 'addon.errors.feedback.invalid', 'action': 'addon.errors.invalid_input'}


class Reports(Controller):
    def routes(self):
        return [
            web.get('/api/screens/{inbox}/report', self.status),
            web.post('/api/screens/{inbox}/report', self.start_report),
            web.get('/api/reports/{id}.zip', self.download),
            web.get('/api/reports/{id}', self.view),
            web.get('/api/reports/{id}/files/{name}', self.file),
            web.post('/api/reports/{id}/send', self.send),
            web.delete('/api/reports/{id}', self.delete),
            web.post('/api/screens/{inbox}/feedback', self.feedback),
        ]

    async def start(self, app):
        # The answers that are still waiting after a restart try again (feedback.py).
        self.manager.feedback.start()
        self.manager.reports.watch()

    # ---- My screen doesn't work right (reports.py, app 0.4.91) ----
    def screen(self, request):
        screen = self.manager.screen(request.match_info['inbox'])
        if screen is None:
            raise ValueError(t('addon.errors.unknown_screen'))
        return screen

    async def status(self, request):
        screen = self.screen(request)
        return web.json_response(self.manager.reports.status(screen['id'], screen))

    async def start_report(self, request):
        screen = self.screen(request)
        data = await request.json()
        depth = data.get('depth', 'basic') if isinstance(data, dict) else 'basic'
        return web.json_response({'id': self.manager.reports.start(screen['id'], screen, depth)}, status=202)

    async def view(self, request):
        return web.json_response(self.manager.reports.get(request.match_info['id']).view())

    async def file(self, request):
        text = self.manager.reports.file(request.match_info['id'], request.match_info['name'])
        return web.Response(text=text, content_type='text/plain', charset='utf-8', headers={'Cache-Control': 'no-store'})

    async def download(self, request):
        id = request.match_info['id']
        return web.Response(body=self.manager.reports.zip_bytes(id), content_type='application/zip',
                            headers={'Content-Disposition': f'attachment; filename="{self.manager.reports.filename(id)}"', 'Cache-Control': 'no-store'})

    async def send(self, request):
        report = self.manager.reports.get(request.match_info['id'])
        screen = self.manager.screen(report.inbox)
        if screen is None:
            raise ValueError(t('addon.errors.unknown_screen'))
        data = await request.json()
        if not isinstance(data, dict):
            raise ValueError(t('addon.errors.invalid_input'))
        try:
            result = await self.manager.reports.send(report.id, data.get('consent'), data.get('note'), data.get('email'),
                                                     data.get('remember_email') is True, screen)
        except ValueError as error:
            if str(error) in ('note', 'email'):
                raise ValueError(t(f'addon.errors.report.{error}')) from None
            raise
        return web.json_response(result)

    async def delete(self, request):
        self.manager.reports.delete(request.match_info['id'])
        return web.Response(status=204)

    async def feedback(self, request):
        """The owner's choice on the feedback card: answer, later, never, cancel, retry or delete. The page names the
        screen; the key, the revision and the model are this app's own, for a screen paired with this Home Assistant."""
        screen = self.manager.screen(request.match_info['inbox'])
        if screen is None:
            raise ValueError(t('addon.errors.not_paired'))
        data = await request.json()
        if not isinstance(data, dict):
            raise ValueError(t('addon.errors.invalid_input'))
        board, device = self.manager.feedback_board(screen, self.manager.firmware.profile_names()), screen.get('device_id')
        if not board or not device:
            raise ValueError(t('addon.errors.feedback.unknown_board'))
        action, store = data.get('action'), self.manager.feedback
        try:
            if store.readonly:
                raise ValueError('storage')
            if action == 'answer':
                await store.answer(device, board, data.get('outcome'), data.get('issues'), data.get('comment'),
                                   self.manager.feedback_versions(screen))
            elif action == 'later':
                store.later(device)
            elif action == 'never':
                store.never(device)
            elif action == 'cancel':
                await store.cancel(device)
            elif action == 'retry':
                await store.retry(device)
            elif action == 'delete':
                await store.delete(device)
            else:
                raise ValueError('action')
        except ValueError as error:
            raise ValueError(t(FEEDBACK_ERRORS.get(str(error), 'addon.errors.invalid_input'))) from None
        return web.json_response({'feedback': store.view(device)})
