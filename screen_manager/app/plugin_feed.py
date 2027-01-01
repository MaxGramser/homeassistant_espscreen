"""A news feed as a plugin's `fetch` reads it (`format: feed`, plugin API 0.36): RSS 2.0, RSS 1.0 and Atom become one
shape, so a manifest maps a feed as it maps JSON, and an article is handed to a screen in pages of whole paragraphs.

    {"title": the feed's name, "items": [{"id", "title", "text", "link", "date", "picture", "body"}]}

`id` is a short name of the article in letters and digits, made of the feed's own (guid, id or link): the same on every
ask, and a value a screen may give back (plugin_manifest.ASKED_VALUE). `text` is the article's first paragraph, `body`
every paragraph of it, a heading as "# ...". No markup reaches a screen. Knows XML and HTML, nothing of plugins."""
import hashlib
import re
from datetime import timezone
from email.utils import parsedate_to_datetime
from html.parser import HTMLParser
from xml.etree import ElementTree

MAX_FEED = 512 * 1024      # a feed carries its whole articles
MAX_ARTICLES = 100
PAGE_BYTES = 2000          # one page of an article: with everything around it under the 4 KB of a screen's message
MAX_PAGES = 24

BLOCKS = {'p', 'div', 'br', 'li', 'ul', 'ol', 'tr', 'table', 'blockquote', 'section', 'article', 'figure', 'hr', 'pre'}
HEADINGS = {'h1', 'h2', 'h3', 'h4', 'h5', 'h6'}
SILENT = {'script', 'style', 'figcaption', 'iframe', 'noscript', 'svg'}


class _Paragraphs(HTMLParser):
    def __init__(self):
        super().__init__(convert_charrefs=True)
        self.out, self.words, self.heading, self.silent, self.picture = [], [], False, 0, None

    def end(self):
        text = ' '.join(''.join(self.words).split())
        if text:
            self.out.append(f'# {text}' if self.heading else text)
        self.words = []

    def handle_starttag(self, tag, attrs):
        if tag in SILENT:
            self.silent += 1
        elif tag in HEADINGS or tag in BLOCKS:
            self.end()
            self.heading = tag in HEADINGS
            if tag == 'li':
                self.words.append('• ')
        elif tag == 'img' and self.picture is None:
            self.picture = dict(attrs).get('src')

    def handle_endtag(self, tag):
        if tag in SILENT:
            self.silent = max(0, self.silent - 1)
        elif tag in HEADINGS or tag in BLOCKS:
            self.end()
            self.heading = False

    def handle_data(self, data):
        if not self.silent:
            self.words.append(data)


def paragraphs(markup):
    """(the paragraphs of a piece of HTML, the address of its first picture or None)."""
    reader = _Paragraphs()
    reader.feed(markup or '')
    reader.close()
    reader.end()
    return reader.out, reader.picture


def pages(body, most=PAGE_BYTES):
    """The paragraphs in pages of at most `most` bytes of whole paragraphs; one longer than a page is cut at a sentence,
    else at a space."""
    out, page, size = [], [], 0
    for text in body:
        while text:
            part, text = _head(text, most)
            cost = len(part.encode()) + 4
            if page and size + cost > most:
                out.append(page)
                page, size = [], 0
            page.append(part)
            size += cost
    if page:
        out.append(page)
    return out[:MAX_PAGES]


def _head(text, most):
    if len(text.encode()) + 4 <= most:
        return text, ''
    head = text.encode()[:most - 4].decode('utf-8', errors='ignore')
    cut = max(head.rfind(end) for end in ('. ', '! ', '? ')) + 1
    if cut < len(head) // 2:
        cut = head.rfind(' ')
    if cut <= 0:
        cut = len(head)
    return text[:cut].rstrip(), text[cut:].lstrip()


def _name(element):
    return element.tag.rsplit('}', 1)[-1].lower() if isinstance(element.tag, str) else ''


def _date(text):
    """A feed's time as ISO 8601, which `as: epoch` reads: RSS writes RFC 822, Atom ISO 8601 already."""
    text = (text or '').strip()
    if not text or re.match(r'\d{4}-\d\d-\d\d', text):
        return text or None
    try:
        moment = parsedate_to_datetime(text)
    except (TypeError, ValueError):
        return None
    return (moment if moment.tzinfo else moment.replace(tzinfo=timezone.utc)).isoformat()


def _picture(parts):
    """The article's picture as the feed names it: an enclosure, Media RSS or Atom's enclosure link; the widest."""
    found = []
    for name, element in parts:
        kind, medium = element.get('type') or '', element.get('medium') or ''
        address = element.get('url') or (element.get('href') if element.get('rel') == 'enclosure' else None)
        if not address or name not in ('enclosure', 'content', 'thumbnail', 'link'):
            continue
        if name == 'thumbnail' or kind.startswith('image/') or medium == 'image' or \
                (not kind and re.search(r'\.(jpe?g|png|webp)(\?|$)', address, re.I)):
            width = element.get('width') or ''
            found.append((int(width) if width.isdigit() else 0, address))
    return max(found, key=lambda one: one[0])[1] if found else None


def _article(item):
    parts = [(_name(element), element) for element in item.iter() if element is not item]
    own = [(_name(element), element) for element in item]

    def text(*names):
        for name in names:
            for found, element in own:
                if found == name and not element.get('url'):
                    whole = ''.join(element.itertext()).strip()
                    if whole:
                        return whole
        return ''

    link = text('link') or next((e.get('href') for n, e in own if n == 'link' and e.get('rel', 'alternate') == 'alternate'), '') or ''
    # The longest of what the feed gives of its text: `encoded` and `content` are the whole article where it has them.
    bodies = [paragraphs(text(name)) for name in ('encoded', 'content', 'description', 'summary')]
    body, shown = max(bodies, key=lambda one: sum(map(len, one[0])))
    key = text('guid', 'id') or link or text('title')
    lead = next((one for one in body if not one.startswith('# ')), '')
    return {'id': hashlib.sha1(key.encode()).hexdigest()[:12], 'title': ' '.join(paragraphs(text('title'))[0]).removeprefix('# '),
            'text': lead, 'link': link, 'date': _date(text('pubdate', 'published', 'updated', 'date')),
            'picture': _picture(parts) or shown, 'body': body}


def parse(raw):
    """The feed in `raw` bytes, or ValueError. A document type is refused: a feed has none, and its entities are how a
    small XML file grows into gigabytes."""
    if b'<!DOCTYPE' in raw[:4096].upper() or b'<!ENTITY' in raw.upper():
        raise ValueError('a feed with a document type is not read')
    try:
        root = ElementTree.fromstring(raw)
    except ElementTree.ParseError as error:
        raise ValueError('the answer is not a feed') from error
    items = [element for element in root.iter() if _name(element) in ('item', 'entry')]
    if not items and _name(root) not in ('rss', 'feed', 'rdf'):
        raise ValueError('the answer is not a feed')
    title = next((''.join(e.itertext()).strip() for e in root.iter() if _name(e) == 'title'), '')
    return {'title': title, 'items': [_article(item) for item in items[:MAX_ARTICLES]]}
