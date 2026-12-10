"""A button's own picture (docs/BUTTON.md, "A picture"): photos uploaded in the editor, kept in the app's data for good,
and the picture a screen gets of one, darkened as far as white words on it need.

A photo is kept once, by what it is (its id: the first 16 hex characters of the SHA-1 of the file kept), as a JPEG of
at most MOST_SIDE pixels on its longest side, turned the way its camera held it. Beside it a small JSON says its size,
when it came and how far it is darkened (`dim`, the factor every colour is multiplied by): white words on it read at
4.5:1 at least (WCAG) wherever nine in ten of its pixels lie, so its lightest tenth may be lighter. The editor draws a
button's photo with the same factor, so the mockup shows what the glass will.

A screen gets the photo through the pictures' one route (docs/PICTURES.md): the source `tile:<index>` of a button with a
picture (picture_sources), drawn for the key's face (for_place): cut to the face, and darkened where its words stand (the
middle, or the side they are set to) until white words read on it at 4.5:1 wherever its pixels
there lie (99 in 100), softly, so the rest of the photo keeps its light. Only a board that draws pictures asks; every other keeps
the button's colour."""
import hashlib
import io
import json
import re
import time
from pathlib import Path

MOST_BYTES = 16 * 1024 * 1024      # an upload as a phone takes it
MOST_SIDE = 1600                   # the longest side kept: twice the widest key on the largest glass
QUALITY = 88
ID = re.compile(r'[0-9a-f]{16}\Z')
# The darkest white words need: (1.0 + 0.05) / (L + 0.05) >= 4.5, so a pixel under them at most this luminance.
WORDS_LUMINANCE = 1.05 / 4.5 - 0.05


def _linear(channel):
    c = channel / 255.0
    return c / 12.92 if c <= 0.04045 else ((c + 0.055) / 1.055) ** 2.4


def dim_for(image, share=0.9):
    """The factor that darkens `image` (a PIL image) until white words read on `share` of its pixels: 1.0 for a photo
    dark enough already."""
    small = image.convert('RGB').resize((48, 48))
    lum = sorted(0.2126 * _linear(r) + 0.7152 * _linear(g) + 0.0722 * _linear(b) for r, g, b in small.getdata())
    light = lum[min(len(lum) - 1, int(len(lum) * share))]
    if light <= WORDS_LUMINANCE:
        return 1.0
    # Multiplying every colour by f multiplies the luminance by about f ** 2.2.
    return round(max(0.2, (WORDS_LUMINANCE / light) ** (1 / 2.2)), 3)


class ButtonImages:
    """The photos kept for buttons, in `<data>/button_images/`."""

    def __init__(self, data_dir):
        self.dir = Path(data_dir) / 'button_images'
        self._dimmed, self._placed = {}, {}

    def _meta(self, image_id):
        try:
            return json.loads((self.dir / f'{image_id}.json').read_text())
        except (OSError, ValueError):
            return None

    def add(self, data):
        """A photo from the editor: its id. ValueError when it is no picture."""
        import picture_paint
        if not data or len(data) > MOST_BYTES:
            raise ValueError('size')
        # Read as every picture of the app is (picture_paint.opened): JPEG, PNG, HEIC, turned by its EXIF, and refused
        # from its header when it has more pixels than any photo may.
        try:
            with picture_paint.opened(bytes(data)) as source:
                image = source.convert('RGB')
        except Exception:
            raise ValueError('picture') from None
        image.thumbnail((MOST_SIDE, MOST_SIDE))
        out = io.BytesIO()
        image.save(out, 'JPEG', quality=QUALITY, optimize=True)
        kept = out.getvalue()
        image_id = hashlib.sha1(kept).hexdigest()[:16]
        self.dir.mkdir(parents=True, exist_ok=True)
        (self.dir / f'{image_id}.jpg').write_bytes(kept)
        if self._meta(image_id) is None:
            meta = {'id': image_id, 'width': image.width, 'height': image.height, 'dim': dim_for(image), 'added': int(time.time())}
            (self.dir / f'{image_id}.json').write_text(json.dumps(meta))
        return image_id

    def list(self):
        """Every photo kept, the newest first: id, width, height, dim."""
        if not self.dir.is_dir():
            return []
        found = [meta for meta in (self._meta(path.stem) for path in self.dir.glob('*.json')) if meta and (self.dir / f"{meta['id']}.jpg").is_file()]
        return sorted(found, key=lambda meta: -meta.get('added', 0))

    def raw(self, image_id):
        """The photo as it is kept, or None."""
        if not isinstance(image_id, str) or not ID.fullmatch(image_id):
            return None
        try:
            return (self.dir / f'{image_id}.jpg').read_bytes()
        except OSError:
            return None

    def dimmed(self, image_id):
        """The photo as a screen gets it: darkened by its factor (dim_for), or None."""
        if image_id in self._dimmed:
            return self._dimmed[image_id]
        raw, meta = self.raw(image_id), self._meta(image_id) or {}
        if raw is None:
            return None
        factor = float(meta.get('dim', 1.0))
        if factor < 1.0:
            from PIL import Image
            image = Image.open(io.BytesIO(raw)).convert('RGB').point(lambda v: int(v * factor + 0.5))
            out = io.BytesIO()
            image.save(out, 'JPEG', quality=QUALITY)
            raw = out.getvalue()
        if len(self._dimmed) > 32:
            self._dimmed.clear()
        self._dimmed[image_id] = raw
        return raw

    def for_place(self, image_id, width, height, align='center'):
        """The photo for a key's face of `width` x `height` (a PIL image), its words' place darkened (see the head of
        this file), or None. `align`: where the words stand, 'center', 'left' or 'right'."""
        key = (image_id, width, height, align)
        if key in self._placed:
            return self._placed[key]
        raw = self.raw(image_id)
        if raw is None or width <= 0 or height <= 0:
            return None
        from PIL import Image, ImageDraw, ImageFilter, ImageOps
        image = ImageOps.fit(Image.open(io.BytesIO(raw)).convert('RGB'), (width, height), Image.Resampling.LANCZOS)
        # Where the words stand: the middle seven tenths, or from their side to three quarters across.
        across = (int(width * 0.15), int(width * 0.85)) if align == 'center' else (0, int(width * 0.75)) if align == 'left' \
            else (int(width * 0.25), width)
        box = (across[0], int(height * 0.15), across[1], int(height * 0.85))
        # Darkened in full over the words' place and softly beyond it, measured again until white words read there.
        soft = max(2, min(width, height) // 10)
        mask = Image.new('L', (width, height), 0)
        ImageDraw.Draw(mask).rounded_rectangle((box[0] - soft, box[1] - soft, box[2] + soft, box[3] + soft),
                                               radius=min(width, height) // 5, fill=255)
        mask = mask.filter(ImageFilter.GaussianBlur(soft))
        placed = image
        for _ in range(4):
            factor = dim_for(placed.crop(box), share=0.99)
            if factor >= 0.99:
                break
            mild = max(factor, 0.88)
            dark, rest = placed.point(lambda v: int(v * factor + 0.5)), placed.point(lambda v: int(v * mild + 0.5))
            placed = Image.composite(dark, rest, mask)
        if len(self._placed) > 64:
            self._placed.clear()
        self._placed[key] = placed
        return placed

    def remove(self, image_id):
        if not isinstance(image_id, str) or not ID.fullmatch(image_id):
            raise ValueError('picture')
        for suffix in ('.jpg', '.json'):
            (self.dir / f'{image_id}{suffix}').unlink(missing_ok=True)
        self._dimmed.pop(image_id, None)
        self._placed = {key: value for key, value in self._placed.items() if key[0] != image_id}
