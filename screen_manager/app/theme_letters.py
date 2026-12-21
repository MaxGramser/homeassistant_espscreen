"""The letters of a screen's theme for the editor's preview (docs/THEMES.md, "In the editor").

A board is built with its theme's font; the preview is one program for every screen, with the standard letters in it. So
the app draws the theme's font itself, at the sizes one kind of glass has (theme_data.json, made from the board files),
with the calculations of ESPHome's own font component (components/font, glyph_to_glyphinfo and to_code), which this
image has with the FreeType it uses. What comes out is one pack the preview puts in place of its own letters
(web/wasm/theme_fonts.h, which says how it is written).

Without FreeType (an app started from a checkout) there is no pack, and the preview shows the theme in the standard letters.
"""
import json
import re
import struct
from functools import lru_cache
from pathlib import Path

DATA = Path(__file__).resolve().parent / 'theme_data.json'
MAGIC = 0x32544654  # "TFT2"
NAME = 32  # the bytes of a font's name in the pack
# The standard letters, and what a glyph's row in ESPHome's table takes (components/font/font.h: seven words).
OWN = Path(__file__).resolve().parent / 'fonts'
ROW = 28
# A theme file names one font for every word and digit, or one per weight, exactly as packages/core.yaml reads it. Its icons
# are a font of their own.
WEIGHTS = {'text': 'THEME_FONT_TEXT', 'strong': 'THEME_FONT_STRONG', 'bold': 'THEME_FONT_BOLD', 'digits': 'THEME_FONT_DIGITS'}
ICONS = {'icons': 'THEME_FONT_ICONS'}
EXPRESSION = re.compile(r'\$\{([^{}]*)\}')
# No glass has larger digits than this, whatever a theme's figures say.
LARGEST = 1200


@lru_cache(maxsize=1)
def data():
    return json.loads(DATA.read_text(encoding='utf-8'))


@lru_cache(maxsize=1)
def _jinja():
    # Set up as ESPHome sets up its own (tools/profiles.py _jinja), and in a sandbox: only our own calculations are read,
    # with figures checked to be numbers.
    from jinja2 import StrictUndefined
    from jinja2.sandbox import SandboxedEnvironment
    return SandboxedEnvironment(variable_start_string='${', variable_end_string='}', block_start_string='<%',
                                block_end_string='%>', undefined=StrictUndefined)


def figures(substitutions):
    """The theme's THEME_ figures, the standard font's where it names none."""
    return {name: str(float(substitutions.get(name, own))) for name, own in data()['figures'].items()}


def sizes(profile, substitutions):
    """The sizes of the letters and digits that follow from a theme's figures on this kind of glass, as its board's build works them out."""
    from jinja2 import meta
    known = {**data()['profiles'][profile]['values'], **figures(substitutions)}
    written = data()['sizes']

    def value(name):
        if name not in known:
            text = written[name]
            reads = {read for found in EXPRESSION.finditer(text) for read in meta.find_undeclared_variables(_jinja().parse(found[0]))}
            around = {read: value(read) for read in reads}
            known[name] = EXPRESSION.sub(lambda found: str(_jinja().from_string(found[0]).render(around)), text)
        return known[name]
    return {name: int(value(name)) for name in written if name.startswith('FONT_')}


def fonts_named(substitutions):
    """{weight: the file as the theme writes it}: the weights a theme has a font for, and `icons`."""
    whole = substitutions.get('THEME_FONT')
    named = {weight: whole or substitutions.get(name) for weight, name in WEIGHTS.items()}
    return {weight: file for weight, file in {**named, 'icons': substitutions.get(ICONS['icons'])}.items() if file}


@lru_cache(maxsize=1)
def written_with():
    """{weight: every character of its fonts on some screen}, the icons left out: one a theme lacks is the standard one."""
    known = data()
    needs = {weight: set() for weight in WEIGHTS}
    for profile in known['profiles'].values():
        for _, _, weight, glyphs in profile['fonts'].values():
            if weight in needs:
                needs[weight].update(known['glyphs'][glyphs])
    return needs


def lacking(files, letters):
    """The characters a theme's fonts have no glyph for, of those the screens' texts are written with (`letters`: the ones
    of the screen's own script beside them): ESPHome stops the build at the first. None without FreeType."""
    try:
        from freetype import Face
    except ImportError:
        return None
    found = set()
    for weight in WEIGHTS.keys() & files.keys():
        face = Face(str(files[weight]))
        needs = written_with()[weight] | (set() if weight == 'digits' else set(letters))
        found |= {char for char in needs if not face.get_char_index(ord(char))}
    return ''.join(sorted(found))


def pixels(points):
    return (points + 63) // 64


def glyph(face, char, size, bits):
    """One character's (pixels, advance, offset x, offset y, width, height), packed as ESPHome packs it."""
    from freetype import FT_LOAD_NO_BITMAP, FT_LOAD_RENDER, FT_LOAD_TARGET_MONO
    face.set_pixel_sizes(size, 0)
    face.load_char(ord(char), FT_LOAD_RENDER | (FT_LOAD_NO_BITMAP if bits != 1 else FT_LOAD_TARGET_MONO))
    slot, bitmap = face.glyph, face.glyph.bitmap
    width, height, pitch, raw = bitmap.width, bitmap.rows, bitmap.pitch, bytes(bitmap.buffer)
    if bits == 1:
        rows = [[raw[y * pitch + x // 8] >> (7 - x % 8) & 1 for x in range(width)] for y in range(height)]
    else:
        scale = 256 >> bits
        rows = [[value // scale for value in raw[y * pitch:y * pitch + width]] for y in range(height)]
    left = top = 0
    if width * height > 1:
        used = [y for y, row in enumerate(rows) if any(row)]
        if used:
            across = [x for x in range(width) if any(row[x] for row in rows)]
            left, top, width, height = across[0], used[0], across[-1] + 1 - across[0], used[-1] + 1 - used[0]
        else:
            width = height = 0
    # The bits one behind the other, the last byte filled up with zeros.
    text = ''.join(format(value, f'0{bits}b') for row in rows[top:top + height] for value in row[left:left + width])
    text += '0' * (-len(text) % 8)
    packed = int(text, 2).to_bytes(len(text) // 8, 'big') if text else b''
    return (packed, pixels(slot.metrics.horiAdvance), slot.bitmap_left + left,
            pixels(face.size.ascender) - slot.bitmap_top + top, width, height)


def drawn(profile, substitutions, files):
    """[(font, its metrics, [(code point, glyph)])] of one profile of the preview. `files`: {weight: a TrueType file's
    path}. None without FreeType, for a profile this app does not know, and for a theme without a font of its own."""
    known = data()['profiles'].get(profile)
    if not known or not files:
        return None
    try:
        from freetype import Face
    except ImportError:
        return None
    worked, faces = sizes(profile, substitutions), {weight: Face(str(path)) for weight, path in files.items()}
    made = []
    for name, (size, bits, weight, glyphs) in known['fonts'].items():
        face = faces.get(weight)
        if face is None:
            continue
        size = min(worked.get(size, 0) if isinstance(size, str) else size, LARGEST)
        found = [(ord(char), glyph(face, char, size, bits)) for char in data()['glyphs'][glyphs] if face.get_char_index(ord(char))]
        # The metrics once more at this size: another font of the same file may have left it at its own.
        face.set_pixel_sizes(size, 0)
        head = [pixels(face.size.ascender), pixels(face.size.height), abs(pixels(face.size.descender))]
        tall = []
        for char in 'xX':
            face.load_char(ord(char), 4)  # FT_LOAD_RENDER, uncropped, as ESPHome measures them
            tall.append(face.glyph.bitmap.rows)
        made.append((name, [*head, *tall, bits], found))
    return made


def pack(profile, substitutions, files):
    """The pack for one profile of the preview, None where nothing is drawn."""
    made = drawn(profile, substitutions, files)
    if made is None:
        return None
    room = 2 + sum(NAME // 4 + 7 + 7 * len(found) for _, _, found in made)
    words, bitmaps, at = [], bytearray(), room * 4
    for name, head, found in made:
        words.append(name.encode().ljust(NAME, b'\0') + struct.pack('<7i', *head, len(found)))
        for point, (packed, *rest) in found:
            words.append(struct.pack('<II5i', point, at + len(bitmaps), *rest))
            bitmaps += packed
    return struct.pack('<II', MAGIC, len(made)) + b''.join(words) + bytes(bitmaps)


def growth(board, substitutions, files):
    """How many bytes more (or less) of a board's flash the letters of a theme take than the standard ones: their pixels
    and a row of a table each, as the build writes them. Its icons are left out: they are as many and as large as the
    standard ones. None where it cannot be told."""
    profile = next((key for key, known in data()['profiles'].items() if board in known['boards']), None)
    theirs = drawn(profile, substitutions, {weight: path for weight, path in files.items() if weight in WEIGHTS})
    ours = drawn(profile, {}, {weight: OWN / f'Roboto-{500 if weight in ("strong", "bold") else 400}.ttf' for weight in WEIGHTS})
    if theirs is None or ours is None:
        return None

    def weigh(made):
        return sum(ROW + len(pixels[0]) for _, _, found in made for _, pixels in found)
    return weigh(theirs) - weigh(ours)
