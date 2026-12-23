"""A floor plan of your own under a robot vacuum (docs/VACUUM.md, "A map of your own"): the robot's map as a picture to
draw over, and the picture that takes its place on every screen, with the robot driving on it.

The robot's map goes out as a picture to download (template): drawn clean, without the robot, in the middle of a frame of
three to two, the shape image editors and image models hand back too. The frame is written down with it, so a picture that
comes back in that shape lies on the map by itself; one that does not is moved and scaled over it in the editor (`fit`).

Where the frame lies is known in cells of the robot's map, and, as soon as the robot was laid on it (vacuum_live.Fix), in
the robot's own measure. That one stays right when the robot makes its map larger or anew on the same ground.

It belongs to the robot, not to a tile or a screen: one picture per robot and per map of it (a robot with a map for each
floor has one for each), in `<data>/vacuum_maps/`: `<robot>~<map>.png` as it was sent, at most MOST_SIDE pixels, and
`<robot>~<map>.json`. Every tile of that robot on every screen shows it, and a better one is put in its place once.
What it knows: pictures and places. What it does not: Home Assistant, a screen. tests/test_vacuum_picture.py proves it.
"""
import hashlib
import io
import json
from pathlib import Path
import re

import atomic

MOST_BYTES = 24 * 1024 * 1024
MOST_SIDE = 2048
FRAME = (1536, 1024)     # the template: three to two
FILLS = 0.88             # how much of it the map takes
EDGE = 0.03              # what stays around the map on a screen, of the map's own size
SHAPE_OFF = 0.03         # a picture this near the frame's shape is the frame
NEAR, PLAIN = 14, 0.9    # how near a colour is to the ground's, and how much of the edge has it to be a ground
BODY_CELLS = 7           # a robot is 35 cm wide, a cell of its map 5
LIGHT = (0x17, 0xB8, 0xA6)  # theme.h FLOOR_LIGHT
ENTITY = re.compile(r'vacuum\.[a-z0-9_]{1,120}\Z')
MAP = re.compile(r'(image|camera)\.[a-z0-9_]{1,100}\Z')


def frame_of(drawing):
    """Where the template lies: its left, top, width and height in cells of the robot's whole picture, and the part of it a
    screen shows (the map with a little around it), as parts of the frame."""
    per = min(FILLS * FRAME[0] / drawing.w, FILLS * FRAME[1] / drawing.h)
    w, h = FRAME[0] / per, FRAME[1] / per
    x, y = drawing.corner[0] - (w - drawing.w) / 2, drawing.corner[1] - (h - drawing.h) / 2
    edge = max(drawing.w, drawing.h) * EDGE
    view = [(w - drawing.w) / 2 - edge, (h - drawing.h) / 2 - edge, drawing.w + 2 * edge, drawing.h + 2 * edge]
    return {'sheet': list(drawing.sheet), 'cells': [x, y, w, h], 'view': [view[0] / w, view[1] / h, view[2] / w, view[3] / h]}


def template(drawing):
    """The map to draw over: a PNG of FRAME, the map without its robot on white."""
    from PIL import Image
    image = drawing.styled(False, bare=True) if drawing.flat else drawing.full
    per = min(FILLS * FRAME[0] / image.width, FILLS * FRAME[1] / image.height)
    size = (max(1, round(image.width * per)), max(1, round(image.height * per)))
    fitted = image.convert('RGBa').resize(size, Image.Resampling.LANCZOS).convert('RGBA')
    out = Image.new('RGB', FRAME, (255, 255, 255))
    out.paste(fitted, ((FRAME[0] - size[0]) // 2, (FRAME[1] - size[1]) // 2), fitted)
    data = io.BytesIO()
    out.save(data, 'PNG', optimize=True)
    return data.getvalue()


def fitted(width, height):
    """Where a picture lies on the frame by itself: over all of it when it has its shape, else whole in its middle."""
    shape, own = FRAME[0] / FRAME[1], width / height
    if abs(own / shape - 1) <= SHAPE_OFF:
        return [0.0, 0.0, 1.0, 1.0]
    w, h = (1.0, shape / own) if own > shape else (own / shape, 1.0)
    return [(1 - w) / 2, (1 - h) / 2, w, h]


def without_ground(image):
    """A picture with one plain colour all around it, without that colour: what an image model or an editor hands back has
    a ground of its own, which would lie on the tile as a block. Only what is joined to the edge goes, so a white room
    stays white. A picture that already lets something through, or has no plain edge, stays as it is."""
    from PIL import Image, ImageChops, ImageDraw, ImageFilter
    if image.getchannel('A').getextrema()[0] < 250:
        return image
    colors = image.convert('RGB')
    small = colors.resize((max(8, round(image.width / 4)), max(8, round(image.height / 4))), Image.Resampling.BOX)
    w, h = small.size
    px = small.load()
    edge = [px[x, y] for x in range(w) for y in (0, h - 1)] + [px[x, y] for y in range(h) for x in (0, w - 1)]
    ground = tuple(sorted(value[i] for value in edge)[len(edge) // 2] for i in range(3))
    if sum(max(abs(value[i] - ground[i]) for i in range(3)) <= NEAR for value in edge) < PLAIN * len(edge):
        return image

    def far(picture):
        """How far each pixel is from the ground's colour, in the channel it is furthest in."""
        r, g, b = ImageChops.difference(picture, Image.new('RGB', picture.size, ground)).split()
        return ImageChops.lighter(ImageChops.lighter(r, g), b)
    field = far(small).point(lambda v: 255 if v <= NEAR else 0)
    for x, y in [(x, y) for x in range(w) for y in (0, h - 1)] + [(x, y) for y in range(h) for x in (0, w - 1)]:
        if field.getpixel((x, y)) == 255:
            ImageDraw.floodfill(field, (x, y), 128)
    outside = field.point(lambda v: 255 if v == 128 else 0).filter(ImageFilter.MaxFilter(5)).resize(image.size, Image.Resampling.NEAREST)
    # Between the ground and a wall the pixels are a bit of both: those let through as much as they have of the ground.
    solid = far(colors).point(lambda v: 0 if v <= NEAR else min(255, (v - NEAR) * 8))
    out = image.copy()
    out.putalpha(ImageChops.lighter(ImageChops.invert(outside), solid))
    return out


def stamp(image, at, radius):
    """A robot from above, its light on the floor around it, as the screens that draw it themselves do (module_vacuum_floor.cpp)."""
    from PIL import Image, ImageDraw
    k, far = 4, radius * 1.5
    side = int(far * 2) + 4
    left, top = int(at[0] - side / 2), int(at[1] - side / 2)
    out = Image.new('RGBA', (side * k, side * k), (*LIGHT, 0))
    pen, cx, cy = ImageDraw.Draw(out), (at[0] - left) * k, (at[1] - top) * k

    def disc(r, fill, outline=None, dx=0.0, dy=0.0):
        r, x, y = r * radius * k, cx + dx * radius * k, cy + dy * radius * k
        pen.ellipse((x - r, y - r, x + r, y + r), fill=fill, outline=outline, width=max(1, round(radius * k * 0.05)))
    for step in range(12):
        disc(1.5 - step * 0.04, (*LIGHT, round(140 * ((step + 1) / 12) ** 2)))
    disc(1, (255, 255, 255, 255), (159, 177, 188, 255))
    disc(0.34, (227, 235, 239, 255), (159, 177, 188, 255), dy=0.16)
    disc(0.13, (*LIGHT, 255), dy=-0.52)
    out = out.convert('RGBa').resize((side, side), Image.Resampling.BOX).convert('RGBA')
    image.paste(out, (left, top), out)


class MapPictures:
    """`map_of(entity)`: the map entity a robot is on now, or None while that is not known (the one it was on last, then)."""

    def __init__(self, data_dir, map_of=None):
        self.dir = Path(data_dir) / 'vacuum_maps'
        self.map_of, self._on = map_of, {}
        self._metas, self._images = {}, {}

    def key(self, entity):
        """The name a robot's picture is kept under: the robot and the map it is on."""
        if not isinstance(entity, str) or not ENTITY.fullmatch(entity):
            raise ValueError('entity')
        now = self.map_of(entity) if self.map_of else None
        if isinstance(now, str) and MAP.fullmatch(now):
            self._on[entity] = now
        on = self._on.get(entity)
        return f'{entity}~{on}' if on else entity

    def _path(self, key, suffix):
        return self.dir / f'{key}{suffix}'

    def of(self, entity):
        """The picture of a robot: {digest, width, height, fit, frame}, or None."""
        try:
            key = self.key(entity)
        except ValueError:
            return None
        if key not in self._metas:
            meta = atomic.read_json(self._path(key, '.json'), 1)
            self._metas[key] = meta if meta and self._path(key, '.png').is_file() else None
        return self._metas[key]

    def raw(self, entity):
        try:
            return self._path(self.key(entity), '.png').read_bytes() if self.of(entity) else None
        except OSError:
            return None

    def handed_out(self, entity, drawing):
        """The template for a robot; its frame is kept for the picture that comes back."""
        data = template(drawing)
        atomic.write_json(self._path(self.key(entity), '.frame.json'), {'version': 1, 'frame': frame_of(drawing)})
        return data

    def add(self, entity, data, drawing):
        """A picture for a robot's map. ValueError when it is none. It lies on the frame of the template that was handed
        out last, and without one on that of the map as it is now."""
        import picture_paint
        path = self._path(self.key(entity), '.png')
        if not data or len(data) > MOST_BYTES:
            raise ValueError('size')
        try:
            with picture_paint.opened(bytes(data)) as source:
                image = source.convert('RGBA')
        except Exception:
            raise ValueError('picture') from None
        image.thumbnail((MOST_SIDE, MOST_SIDE))
        image = without_ground(image)
        kept = atomic.read_json(path.with_suffix('.frame.json'), 1) or {}
        out = io.BytesIO()
        image.save(out, 'PNG')
        meta = {'version': 1, 'digest': hashlib.sha1(out.getvalue()).hexdigest()[:12], 'width': image.width, 'height': image.height,
                'fit': fitted(image.width, image.height), 'frame': kept.get('frame') or frame_of(drawing)}
        atomic.write_bytes(path, out.getvalue())
        self._write(entity, meta)
        return meta

    def place(self, entity, fit):
        """Moved or scaled over the map: [left, top, width, height] in parts of the frame."""
        meta = self.of(entity)
        if not meta:
            raise ValueError('picture')
        if not (isinstance(fit, list) and len(fit) == 4 and all(isinstance(v, (int, float)) and not isinstance(v, bool) for v in fit)):
            raise ValueError('fit')
        x, y, w, h = (float(v) for v in fit)
        if not (-3 <= x <= 3 and -3 <= y <= 3 and 0.05 <= w <= 5 and 0.05 <= h <= 5):
            raise ValueError('fit')
        self._write(entity, {**meta, 'fit': [round(v, 5) for v in (x, y, w, h)]})
        return self.of(entity)

    def _write(self, entity, meta):
        key = self.key(entity)
        atomic.write_json(self._path(key, '.json'), meta)
        self._metas[key] = meta
        self._images.pop(key, None)

    def remove(self, entity):
        key = self.key(entity)
        for suffix in ('.png', '.json'):
            self._path(key, suffix).unlink(missing_ok=True)
        self._metas.pop(key, None)
        self._images.pop(key, None)

    # ----- on a screen -----
    @staticmethod
    def mark(meta):
        """What tells one picture from another, moved ones included: a screen asks for it anew when this changes."""
        return 'o' + hashlib.sha1(json.dumps([meta['digest'], meta['fit'], meta['frame']['view']]).encode()).hexdigest()[:14]

    @staticmethod
    def shape(meta):
        """Its width to its height on a screen."""
        _, _, w, h = meta['frame']['view']
        return w * FRAME[0] / (h * FRAME[1])

    @staticmethod
    def cells(meta):
        """How many cells of the robot's map its width on a screen is."""
        return meta['frame']['view'][2] * meta['frame']['cells'][2]

    def laid(self, entity, offset, per_cell, sheet):
        """The robot's measure was laid on the map (vacuum_live.Fix, exact): the frame in that measure. Only on the sheet the
        frame was made for, whose cells it counts in; and again when what was exact turned out to lie elsewhere."""
        meta = self.of(entity)
        if meta and offset and list(sheet) == meta['frame'].get('sheet'):
            x, y, w, h = meta['frame']['cells']
            measure = [(x - offset[0]) * per_cell, (offset[1] - y) * per_cell, w * per_cell, h * per_cell]
            if measure == meta['frame'].get('measure'):
                return
            self._write(entity, {**meta, 'frame': {**meta['frame'], 'measure': measure}})

    def spot(self, entity, place=None, cell=None, sheet=None):
        """(x, y) in parts of the picture a screen shows: from the robot's own measure, else from a cell of a map on the
        sheet the frame was made for (its size and that of its cells). None off the picture, or when neither says."""
        meta = self.of(entity)
        if not meta:
            return None
        frame = meta['frame']
        if place and 'measure' in frame:
            left, top, w, h = frame['measure']
            x, y = (place[0] - left) / w, (top - place[1]) / h
        elif cell and sheet and list(sheet) == frame.get('sheet'):
            left, top, w, h = frame['cells']
            x, y = (cell[0] - left) / w, (cell[1] - top) / h
        else:
            return None
        vx, vy, vw, vh = frame['view']
        x, y = (x - vx) / vw, (y - vy) / vh
        return (x, y) if -0.05 <= x <= 1.05 and -0.05 <= y <= 1.05 else None

    def spots(self, entity, cells, sheet):
        """`spot` of many cells at once: of a whole run."""
        meta = self.of(entity)
        if not meta or list(sheet) != meta['frame'].get('sheet'):
            return []
        (left, top, w, h), (vx, vy, vw, vh) = meta['frame']['cells'], meta['frame']['view']
        return [(((x - left) / w - vx) / vw, ((y - top) / h - vy) / vh) for x, y in cells]

    def drawn(self, entity, drawing=None):
        """(mark, draw(box, background)) of a robot's own picture, or None. `drawing`: the robot's map as it is now, for a
        screen that does not draw the robot itself; the picture then has it, where that map has it."""
        meta = self.of(entity)
        if not meta:
            return None
        spot = self.spot(entity, cell=drawing.robot_at, sheet=drawing.sheet) if drawing and drawing.flat and drawing.robot_at else None
        where = f'@{spot[0]:.3f},{spot[1]:.3f}' if spot else ''
        return self.mark(meta) + where, lambda box, background: self.render(entity, box, background, spot)

    def render(self, entity, box, background, robot=None):
        """A 24-bit BMP of exactly `box`: the picture whole in its middle on `background`, as vacuum_map.render's. `robot`: where
        one is drawn on it, in parts of what shows."""
        from PIL import Image
        meta, key = self.of(entity), self.key(entity)
        if key not in self._images:
            self._images[key] = Image.open(io.BytesIO(self.raw(entity))).convert('RGBA')
        image, (width, height), shape = self._images[key], box, self.shape(meta)
        w, h = (width, max(1, round(width / shape))) if width / shape <= height else (max(1, round(height * shape)), height)
        ground = tuple((background >> shift) & 0xFF for shift in (16, 8, 0))
        x, y, pw, ph = meta['fit']
        vx, vy, vw, vh = meta['frame']['view']
        # The part of the picture that shows, cut out before it is scaled: a large one is not made larger first.
        part = [((vx - x) / pw) * image.width, ((vy - y) / ph) * image.height, ((vx + vw - x) / pw) * image.width, ((vy + vh - y) / ph) * image.height]
        shown = image.convert('RGBa').transform((w * 2, h * 2), Image.Transform.EXTENT, part, Image.Resampling.BICUBIC).resize((w, h), Image.Resampling.BOX).convert('RGBA')
        if (part[2] - part[0]) > w * 4:   # much smaller than it is: every pixel counts, not four of them
            cut = [int(max(0, part[0])), int(max(0, part[1])), int(min(image.width, part[2])), int(min(image.height, part[3]))]
            if cut[2] > cut[0] and cut[3] > cut[1]:
                sx, sy = w / (part[2] - part[0]), h / (part[3] - part[1])
                size = (max(1, round((cut[2] - cut[0]) * sx)), max(1, round((cut[3] - cut[1]) * sy)))
                small = image.crop(cut).convert('RGBa').resize(size, Image.Resampling.BOX).convert('RGBA')
                shown = Image.new('RGBA', (w, h), (0, 0, 0, 0))
                shown.paste(small, (round((cut[0] - part[0]) * sx), round((cut[1] - part[1]) * sy)))
        out = Image.new('RGB', (width, height), ground)
        out.paste(shown, ((width - w) // 2, (height - h) // 2), shown)
        if robot:
            at = (width - w) / 2 + robot[0] * w, (height - h) / 2 + robot[1] * h
            stamp(out, at, max(7, w * BODY_CELLS / self.cells(meta) / 2))
        data = io.BytesIO()
        out.save(data, 'BMP')
        return data.getvalue()
