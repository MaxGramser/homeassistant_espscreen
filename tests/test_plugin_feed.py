"""A news feed as a plugin reads it (plugin API 0.36): plugin_feed.py, and the manifest and the map around it."""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'screen_manager' / 'app'))
import plugin_feed  # noqa: E402
import plugin_fetch  # noqa: E402
import plugin_manifest as pm  # noqa: E402

RSS = '''<?xml version="1.0"?><rss version="2.0"><channel><title>Example news</title>
<item><title><![CDATA[Rain & wind]]></title><link>https://news.example/1</link><guid>https://news.example/1</guid>
<pubDate>Sun, 27 Dec 2026 09:40:35 +0100</pubDate>
<description><![CDATA[<p>The first <b>paragraph</b>.</p><h2>Later</h2><p>The second&nbsp;one.</p><script>no()</script>]]></description>
<enclosure type="image/webp" url="https://img.example/1.webp"/></item>
<item><title>Second</title><guid>two</guid><description>Plain words</description></item></channel></rss>'''.encode()
ATOM = b'''<feed xmlns="http://www.w3.org/2005/Atom" xmlns:m="http://search.yahoo.com/mrss/"><title>Atom</title>
<entry><id>a</id><title>One</title><link href="https://news.example/a"/><updated>2026-12-27T08:00:00Z</updated>
<summary>Short</summary><content type="html">&lt;p&gt;Long text here&lt;/p&gt;</content>
<m:thumbnail url="https://img.example/s.jpg" width="100"/><m:content url="https://img.example/l.jpg" width="900" type="image/jpeg"/>
</entry></feed>'''
NETWORK = ['news.example']
ARTICLE = {'id': 'article', 'asked': ['id', 'part'], 'url': 'https://news.example/feed', 'every': '5m', 'format': 'feed',
           'map': {'items': '$.items[*]', 'where': {'id': '{id}'}, 'limit': 1,
                   'fields': {'id': 'id', 'body': {'path': 'body', 'as': 'pages', 'page': '{part}'}}}}


def fetch(spec, api='0.36', used=False):
    return pm.check_fetch(spec, 'fetch[0]', NETWORK, [], {}, set(), used=used, api=api)


class FeedTest(unittest.TestCase):
    def test_rss(self):
        feed = plugin_feed.parse(RSS)
        self.assertEqual(feed['title'], 'Example news')
        first, second = feed['items']
        self.assertEqual((first['title'], first['text'], first['picture'], first['date']),
                         ('Rain & wind', 'The first paragraph.', 'https://img.example/1.webp', '2026-12-27T09:40:35+01:00'))
        self.assertEqual(first['body'], ['The first paragraph.', '# Later', 'The second one.'])
        self.assertEqual((second['body'], second['picture'], second['date']), (['Plain words'], None, None))
        self.assertTrue(all(pm.ASKED_VALUE.match(item['id']) for item in feed['items']), 'a screen may give it back')
        self.assertEqual(first['id'], plugin_feed.parse(RSS)['items'][0]['id'])

    def test_atom(self):
        item = plugin_feed.parse(ATOM)['items'][0]
        self.assertEqual((item['title'], item['text'], item['link'], item['picture'], item['date']),
                         ('One', 'Long text here', 'https://news.example/a', 'https://img.example/l.jpg', '2026-12-27T08:00:00Z'))

    def test_what_is_no_feed_is_refused(self):
        for raw in (b'{}', b'<html><body/></html>', b'<rss><channel>', b'<!DOCTYPE rss [<!ENTITY a "b">]><rss><channel/></rss>'):
            with self.assertRaises(ValueError):
                plugin_feed.parse(raw)

    def test_pages_lose_nothing_and_fit(self):
        body = ['Een zin. ' * 40, '# Kop', 'x' * 5000, 'Slot €.']
        pages = plugin_feed.pages(body)
        self.assertTrue(all(sum(len(line.encode()) + 4 for line in page) <= plugin_feed.PAGE_BYTES for page in pages))
        self.assertEqual(''.join(''.join(sum(pages, [])).split()), ''.join(''.join(body).split()))

    def test_an_article_is_asked_by_page(self):
        checked, feed = fetch(ARTICLE), plugin_feed.parse(RSS)
        wanted = feed['items'][0]['id']
        got = plugin_fetch.apply_map(checked['map'], feed, {'id': wanted, 'part': '0'})
        self.assertEqual(got, {'items': [{'id': wanted, 'body': {'page': 0, 'pages': 1, 'text': feed['items'][0]['body']}}]})
        past = plugin_fetch.apply_map(checked['map'], feed, {'id': wanted, 'part': '7'})
        self.assertEqual(past['items'][0]['body'], {'page': 7, 'pages': 1, 'text': []})
        self.assertEqual(plugin_fetch.apply_map(checked['map'], feed, {'id': 'gone', 'part': '0'}), {'items': []})

    def test_a_long_text_is_cut_where_the_manifest_says(self):
        spec = {'id': 'news', 'url': ARTICLE['url'], 'every': '5m', 'format': 'feed',
                'map': {'items': '$.items[*]', 'fields': {'title': {'path': 'title', 'most': 60}, 'short': 'title'}}}
        item = plugin_fetch.apply_map(fetch(spec, used=True)['map'], {'items': [{'title': 'a' * 100}]})['items'][0]
        self.assertEqual((len(item['title']), len(item['short'])), (60, plugin_fetch.TEXT_BYTES))

    def test_the_manifest_is_held_to_its_api(self):
        with self.assertRaises(pm.ManifestError):
            fetch(ARTICLE, api='0.35')
        for wrong in ({'format': 'xml'}, {'asked': ['id', 'part', 'other']}):
            with self.assertRaises(pm.ManifestError):
                fetch({**ARTICLE, **wrong})
        fields = {'id': 'id', 'body': {'path': 'body', 'as': 'pages'}}
        with self.assertRaises(pm.ManifestError):
            fetch({**ARTICLE, 'map': {**ARTICLE['map'], 'fields': fields}})


if __name__ == '__main__':
    unittest.main()
