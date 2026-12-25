"""A public picture's fetch (HomeAssistant.picture_address and picture_bytes), GitHub #552: a station's logo on
Wikimedia, which refuses a library's own User-Agent, and one that moved to another host. One of Home Assistant's own
(sent with the token) never follows a redirect (GitHub #77)."""
import asyncio
import importlib.util
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'screen_manager' / 'app'))
HAS_AIOHTTP = importlib.util.find_spec('aiohttp') is not None


class Content:
    def __init__(self, body):
        self.body = body

    async def iter_chunked(self, size):
        for start in range(0, len(self.body), size):
            yield self.body[start:start + size]


class Response:
    def __init__(self, status, body=b'', location=None):
        self.status, self.content, self.content_length = status, Content(body), len(body)
        self.headers = {'Location': location} if location else {}

    async def __aenter__(self):
        return self

    async def __aexit__(self, *exc):
        return False

    def raise_for_status(self):
        if self.status >= 400:
            raise ConnectionError(self.status)


class Session:
    """Answers by address, and keeps what each request sent."""
    def __init__(self, answers):
        self.answers, self.asked = answers, []

    def get(self, url, headers=None, **options):
        self.asked.append((url, dict(headers or {}), options.get('allow_redirects')))
        return self.answers[url]


@unittest.skipUnless(HAS_AIOHTTP, 'Run using .venv-portal/bin/python for server tests')
class PublicPictures(unittest.TestCase):
    def ha(self, answers):
        from home_assistant import HomeAssistant
        ha = HomeAssistant(Session(answers), 'http://supervisor/core/api', 'token')

        async def public(url):
            return url.startswith('https://')
        ha._allow_media_url = public
        return ha

    def test_a_public_picture_says_who_asks(self):
        import plugin_fetch
        ha = self.ha({})
        url, headers = asyncio.run(ha.picture_address('https://upload.wikimedia.org/logo.png', lambda path: False))
        self.assertEqual(headers, {'User-Agent': plugin_fetch.USER_AGENT})
        self.assertIn('github.com', plugin_fetch.USER_AGENT, 'Wikimedia wants a way to reach whoever asks')
        _, own = asyncio.run(ha.picture_address('/api/media_player_proxy/media_player.x/browse_media/a', lambda path: True))
        self.assertEqual(set(own), {'Authorization'})

    def test_a_plex_picture_is_asked_again_once_home_assistant_knows_the_item(self):
        """GitHub #610: Home Assistant forgets the pictures of Plex when it starts, until the item is browsed."""
        address = '/api/plex_image_proxy/0a1b2c/77'
        full = f'http://supervisor/core{address}'
        ha, browsed = self.ha({full: Response(404)}), []

        async def call_answer(domain, service, data):
            browsed.append((f'{domain}.{service}', data['entity_id'], data['media_content_id']))
            ha.session.answers[full] = Response(200, b'JPEG')
        ha.call_answer = call_answer
        for _again in range(2):
            self.assertEqual(asyncio.run(ha.browse_image('media_player.plex', address)), b'JPEG')
        self.assertEqual(browsed, [('media_player.browse_media', 'media_player.plex', 'plex://0a1b2c/77')])
        self.assertEqual({tuple(headers) for _, headers, _ in ha.session.asked}, {('Authorization',)})
        # Nothing else of Home Assistant's opens with it, and no other picture browses anything.
        for other in ('/api/plex_image_proxy/0a1b2c/77/../../config', '/api/plex_image_proxy/0a1b2c/x', '/api/config'):
            with self.assertRaises(ValueError):
                asyncio.run(ha.browse_image('media_player.plex', other))
        self.assertEqual(len(browsed), 1)

    def test_a_picture_that_moved_to_another_public_host_comes_along(self):
        old, new = 'https://www.francetvinfo.fr/logo.png', 'https://www.franceinfo.fr/logo.png'
        ha = self.ha({old: Response(301, b'<html>moved</html>', new), new: Response(200, b'PNG')})
        self.assertEqual(asyncio.run(ha.picture_bytes(old, {'User-Agent': 'x'}, 'thumbnail')), b'PNG')
        self.assertEqual([(url, follow) for url, _, follow in ha.session.asked], [(old, False), (new, False)])

    def test_a_redirect_not_followed_is_no_picture(self):
        moved = Response(302, b'<html>login</html>', 'http://192.168.1.2/logo.png')
        ha = self.ha({'https://a.example/logo.png': moved})
        with self.assertRaises(ValueError):
            asyncio.run(ha.picture_bytes('https://a.example/logo.png', {}, 'thumbnail'))
        # Home Assistant's own, with the token, never follows one, not even to a public address.
        own = 'http://supervisor/core/api/camera_proxy/camera.door'
        ha = self.ha({own: Response(302, b'', 'https://b.example/x.png')})
        with self.assertRaises(ValueError):
            asyncio.run(ha.picture_bytes(own, {'Authorization': 'Bearer token'}, 'snapshot'))
        self.assertEqual(len(ha.session.asked), 1)

    def test_a_picture_that_keeps_moving_is_gone(self):
        answers = {f'https://a.example/{n}': Response(301, b'', f'https://a.example/{n + 1}') for n in range(10)}
        ha = self.ha(answers)
        with self.assertRaisesRegex(ValueError, 'too often'):
            asyncio.run(ha.picture_bytes('https://a.example/0', {}, 'thumbnail'))
        self.assertEqual(len(ha.session.asked), ha.PICTURE_MOVES + 1)


if __name__ == '__main__':
    unittest.main()
