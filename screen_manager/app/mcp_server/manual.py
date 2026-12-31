"""The manual of Tessera for an assistant that does not know how something works (docs/MCP.md): the pages of the website, by their
list and one at a time. The app holds no copy, so what is read is what the website says now. Only pages of that list are fetched, from
that one host, without anything of the home in the request."""
import asyncio
from html.parser import HTMLParser
import logging
import re
import time

from mcp_server.tool import unknown
from plugins.known import read_whole

LOG = logging.getLogger('screen_manager')
SITE = 'https://tessera-maxgramser.on-forge.com'
LISTED = re.compile(r'^- \[([^\]\n]{1,120})\]\(' + re.escape(SITE) + r'/docs/([a-z0-9][a-z0-9/-]{0,80})\)\s*$', re.M)
KEEP_FOR, MOST_BYTES, MOST_WORDS = 3600, 500_000, 14_000
BLOCKS = {'p', 'div', 'ul', 'ol', 'table', 'pre', 'blockquote', 'tr'}
SKIPPED = {'script', 'style', 'svg', 'button', 'nav', 'template'}


class Unreachable(Exception):
    """The website did not answer, or with something that is no manual."""


class Manual:
    def __init__(self, fetch=None, clock=time.monotonic):
        self.fetch, self.clock = fetch or fetch_page, clock
        self.kept = {}

    async def get(self, path):
        """A file of the website, kept for an hour; an older one when the website does not answer."""
        kept = self.kept.get(path)
        if kept and self.clock() - kept[0] < KEEP_FOR:
            return kept[1]
        try:
            body = await self.fetch(path)
        except Unreachable:
            if kept:
                return kept[1]
            raise
        self.kept[path] = (self.clock(), body)
        return body

    async def pages(self):
        """{page: its title}"""
        found = {page: title for title, page in LISTED.findall(await self.get('/llms.txt'))}
        if not found:
            raise Unreachable
        return found

    async def page(self, page):
        """The text of a page of the list."""
        kept = self.kept.get(page)
        body = await self.get(f'/docs/{page}')
        if kept is None or kept[0] is not body:
            # A page is large; its text is worked out beside the app's own work, once.
            kept = self.kept[page] = (body, await asyncio.to_thread(article, body))
        if not kept[1]:
            raise Unreachable
        return kept[1]


async def fetch_page(path):
    """A file of the website as text. A session of its own: never the one that holds Home Assistant's token."""
    import aiohttp
    try:
        async with aiohttp.ClientSession(timeout=aiohttp.ClientTimeout(total=10), headers={'User-Agent': 'Tessera'}) as session, \
                session.get(SITE + path, allow_redirects=False) as response:
            if response.status != 200:
                raise Unreachable
            return (await read_whole(response, MOST_BYTES)).decode('utf-8', 'replace')
    except (aiohttp.ClientError, TimeoutError, ValueError, OSError) as error:
        LOG.info('MCP: the manual on the website could not be read (%s)', type(error).__name__)
        raise Unreachable from None


def article(html):
    """The words of a page's article, with its headings, lists and tables as marks."""
    reader = Words()
    reader.feed(html)
    reader.close()
    return re.sub(r'\n{3,}', '\n\n', re.sub(r'[ \t]*\n[ \t]*', '\n', ''.join(reader.out))).strip()


def parts(words):
    """{heading: its part of a page}, the words before the first heading under ''."""
    first, *rest = re.split(r'^## +', words, flags=re.M)
    return {'': first.strip(), **{part.split('\n', 1)[0].strip(): '## ' + part.strip() for part in rest}}


def shown(words, heading=None):
    """(the words to answer with, the headings to choose from): the whole page, one part of it, or of a long page its first part."""
    found = parts(words)
    names = [name for name in found if name]
    if heading:
        key = next((name for name in names if name.lower() == heading.strip().strip('#').strip().lower()), None)
        if key is None:
            raise unknown('heading', heading, names, ' on this page')
        words = found[key]
    if len(words) <= MOST_WORDS:
        return words, []
    return (words if heading else found[''] or words)[:MOST_WORDS], names


class Words(HTMLParser):
    def __init__(self):
        super().__init__(convert_charrefs=True)
        self.out, self.depth, self.skip, self.link = [], 0, 0, False

    def handle_starttag(self, tag, attrs):
        said = dict(attrs)
        if tag == 'article':
            self.depth += 1
        elif not self.depth:
            return
        elif tag in SKIPPED:
            self.skip += 1
        elif tag == 'a' and 'header-anchor' in (said.get('class') or ''):
            self.link = True
        elif re.fullmatch('h[1-6]', tag):
            self.out.append('\n\n' + '#' * int(tag[1]) + ' ')
        elif tag == 'li':
            self.out.append('\n- ')
        elif tag == 'br':
            self.out.append('\n')
        elif tag in ('td', 'th'):
            self.out.append(' | ')
        elif tag == 'img' and not self.skip and said.get('alt'):
            self.out.append(f'(Picture: {said["alt"]})')
        elif tag in BLOCKS:
            self.out.append('\n' if tag == 'tr' else '\n\n')

    def handle_endtag(self, tag):
        if tag == 'article':
            self.depth = max(0, self.depth - 1)
        elif not self.depth:
            return
        elif tag in SKIPPED:
            self.skip = max(0, self.skip - 1)
        elif tag == 'a':
            self.link = False
        elif re.fullmatch('h[1-6]', tag):
            self.out.append('\n\n')

    def handle_data(self, data):
        if self.depth and not self.skip and not self.link:
            self.out.append(re.sub(r'\s+', ' ', data))
