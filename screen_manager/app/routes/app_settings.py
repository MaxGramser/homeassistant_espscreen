"""What holds for every screen: the language and the region, Tessera video in Home Assistant, and Claude's skill."""
import logging

from aiohttp import ClientError, web

import claude_skill
import screen_video
from i18n import t
from routes.editor import Controller

LOG = logging.getLogger('screen_manager')


class AppSettings(Controller):
    def routes(self):
        return [
            web.put('/api/language', self.change_language),
            web.post('/api/claude-skill', self.install_claude_skill),
            web.get('/api/claude-skill.zip', self.download_claude_skill),
            web.post('/api/video', self.install_video),
            web.post('/api/video/restart', self.restart_for_video),
            web.get('/api/video.zip', self.download_video),
        ]

    async def change_language(self, request):
        """Settings -> Language & region (app 0.2.90): the language, clock and number format of every screen."""
        data = await request.json()
        before = (self.manager.region.language(), self.manager.region.clock_24h(), self.manager.region.number_style())
        self.manager.region.change({key: data[key] for key in ('setting', 'clock', 'numbers') if isinstance(data, dict) and key in data})
        if before != (self.manager.region.language(), self.manager.region.clock_24h(), self.manager.region.number_style()):
            self.manager.language_changed()
        return web.json_response({'language': self.manager.region.view()})

    async def install_claude_skill(self, request):
        """Settings → Claude → Install: writes the skill into Home Assistant's configuration folder, only on request."""
        return web.json_response(claude_skill.install(self.manager.skill_dir))

    async def download_claude_skill(self, request):
        """Settings → Claude → Download: the same skill as a zip for claude.ai; writes nothing."""
        return web.Response(body=claude_skill.archive(), content_type='application/zip',
                            headers={'Content-Disposition': f'attachment; filename="{claude_skill.NAME}.zip"'})

    async def install_video(self, request):
        """Settings, Video in Home Assistant, Install: writes tessera_video into Home Assistant's configuration folder,
        only on request. Home Assistant loads it at its next start (restart_for_video)."""
        return web.json_response({**screen_video.install(self.manager.videos.directory), **{
            k: v for k, v in self.manager.video_status().items() if k in ('loaded', 'screens', 'entries')}})

    async def download_video(self, request):
        """Settings, Video in Home Assistant, Download: the integration as a zip for a Home Assistant this app cannot write
        to (an app in Docker on its own, GitHub #357); writes nothing."""
        return web.Response(body=screen_video.archive(), content_type='application/zip',
                            headers={'Content-Disposition': f'attachment; filename="{screen_video.DOMAIN}.zip"'})

    async def restart_for_video(self, request):
        """Settings, Video in Home Assistant, Restart Home Assistant: as its own Restart does (homeassistant.restart,
        which checks the configuration first and refuses to restart a broken one)."""
        if not screen_video.status(self.manager.videos.directory)['installed']:
            raise web.HTTPConflict(text=t('addon.errors.video.not_installed'))
        try:
            await self.manager.ha.call_service('homeassistant', 'restart', {})
        except (ConnectionError, TimeoutError, ClientError):
            pass    # Home Assistant may close the connection before it answers: it is restarting
        LOG.info('Home Assistant restarts to load Tessera video')
        return web.json_response({'restarting': True})
