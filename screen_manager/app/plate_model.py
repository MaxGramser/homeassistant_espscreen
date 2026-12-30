"""A print as it is being built (docs/PICTURES.md, `model:`): from a slicer's picture of the plate and its view from above,
the height of every part of that picture, and the picture again at any moment of the print: what is built in its own
colour, the layer it is at glowing, what is still to come as glass.

Bambu Studio and Orca draw the plate's picture with a fixed camera (GLCanvas3D::render_thumbnail, Camera::Iso_3): no
perspective, a quarter turned and 45 degrees from above, the model's box widened and centred. So with x to the right and
y away on the plate, and z up, a point is seen at
    across = (x + y) / sqrt 2      into = (y - x) / sqrt 2      up = (into + z) / sqrt 2
and a point of the picture only lacks its height. The view from above (`pick`, the parts each in a colour) says where
something stands. Every column of the picture is walked from the bottom up: a side that faces the camera is height, a
flat top is depth, and how light the slicer lit it tells the two apart. Without a view from above, or with a picture of
another kind, a moment of the print is a level line over the picture: less true, never wrong about how far it is.

Pillow alone, no network, nothing kept: the caller keeps what `read` gives (picture_sources).
"""
from dataclasses import dataclass, field
import math

from PIL import Image, ImageChops, ImageFilter

import picture_paint

ROOT2 = math.sqrt(2)
SIZE = 256               # the picture is read at this size: a P1S's 512 pixels say no more, and it takes a fifth of a second
# The air the slicer leaves around the model's box: its width and depth, its height, and around the whole.
WIDER, HIGHER, MARGIN = 1.2, 1.4, 1.025
KEPT = 512               # and kept and drawn at this one at most, whatever came
MOST = 2048 * 2048       # a slicer's picture never has more pixels: refused from its header
SLACK = 3                # how far a point may lie beside what stands on the plate, in steps of the view from above
HOT = (255, 150, 40)     # the layer being laid: molten, whatever the filament's colour
MAX_LINES = 60           # more layer lines than this are noise at any size


def _slopes():
    """By how light a surface is (percent of one that lies flat): how much of a step up the picture is height. The
    slicer's two lamps, over every slope that faces the camera."""
    level = .3 + .48 * .8626 + .3 * .593
    lamps = (lambda c, s: .3 + .48 * max(0, .8626 * c + .476 * s) + .3 * max(0, .593 * c - .215 * s),
             lambda c, s: .3 + .48 * max(0, .8626 * c - .17 * s) + .3 * max(0, .593 * c + .773 * s))
    total, count = [0.0] * 161, [0] * 161
    for lamp in lamps:
        seen = {}
        for degrees in range(121):
            c, s = math.cos(math.radians(degrees)), math.sin(math.radians(degrees))
            light, up = round(100 * lamp(c, s) / level), s + ROOT2 * c
            value = min(2.0, s / up) if up > .3 else 2.0
            if degrees <= 30 and light >= 100:
                value = min(value, .25)
            seen.setdefault(light, []).append(value)
        for light, values in seen.items():
            total[light] += min(values) if light >= 100 else sum(values) / len(values)
            count[light] += 1
    known = [n for n in range(161) if count[n]]
    table = []
    for n in range(161):
        near = min(known, key=lambda k: abs(k - n))
        table.append(total[near] / count[near])
    table[99] = table[100] = table[101] = 0.0
    return table


SLOPE = _slopes()


@dataclass
class Model:
    """A plate read once: its picture, the height of every point of it (0 nothing, 1 the plate to 255 the top), how light
    a flat surface is in it, and where the camera stood (None: a level line, no view from above)."""
    picture: Image.Image
    height: Image.Image
    level: int
    camera: 'Camera' = None
    ready: dict = field(default_factory=dict)   # what no moment of the print changes (_ready), for the last few looks


@dataclass
class Camera:
    """Where the picture was taken from, in pixels of the view from above."""
    footprint: Image.Image   # the view from above, 255 where something stands
    box: tuple               # what of it is used
    across: float            # the box's middle, along the picture
    base: float              # the height of the picture's middle
    scale: float             # pixels of a SIZE picture per pixel of the view from above
    top: float               # the model's height
    tops: Image.Image = None  # how high it reaches over every part of `box`, on the scale of Model.height


def solid(image):
    return image.convert('RGBA').getchannel('A').point(lambda v: 255 * (v > 127))


def _level(alpha, light):
    """How light a surface that lies flat is: the lightest there is a fair amount of."""
    counts = [0] * 258
    for inside, value in zip(alpha, light):
        if inside:
            counts[value] += 1
    total = sum(counts)
    for value in range(255, 0, -1):
        if counts[value - 1] + counts[value] + counts[value + 1] >= total * .03 and counts[value] >= counts[value - 1]:
            return value
    seen = 0
    for value in range(255, 0, -1):
        seen += counts[value]
        if seen >= total * .05:
            return value
    return 255


def _kept(image):
    """A picture as RGBA, square with nothing beside it, and never larger than what is drawn."""
    image, side = image.convert('RGBA'), max(image.size)
    if side > KEPT:
        image = image.resize([max(1, round(n * KEPT / side)) for n in image.size], Image.Resampling.BOX)
    if image.width == image.height:
        return image
    side = max(image.size)
    out = Image.new('RGBA', (side, side))
    out.paste(image, ((side - image.width) // 2, (side - image.height) // 2))
    return out


def read(picture, above=None):
    """The Model of a plate's picture and its view from above, both Pillow images; None for a picture that shows nothing."""
    square = picture.width == picture.height and above is not None and above.width == above.height
    picture = _kept(picture)
    mask = solid(picture)
    if mask.getbbox() is None:
        return None
    if square:
        found = _heights(picture, _kept(above))
        if found is not None:
            return found
    # Its own picture, a level line that rises: the lowest point the plate, the highest the top.
    _, high, _, low = mask.getbbox()
    column = Image.new('L', (1, picture.height))
    column.putdata([max(1, min(255, round(1 + 254 * (low - 1 - y) / max(1, low - 1 - high)))) for y in range(picture.height)])
    height = Image.composite(column.resize(picture.size), Image.new('L', picture.size), mask)
    light = picture.convert('RGB').convert('HSV').getchannel('V')
    return Model(picture, height, _level(mask.tobytes(), light.tobytes()))


def read_bytes(picture, above=None):
    """`read` of the two pictures as they come from Home Assistant; a view from above that cannot be opened is none."""
    def pixels(raw):
        width, height = picture_paint.size_of(raw)
        if width * height > MOST:
            raise ValueError('no slicer\'s picture is this large')
        with picture_paint.opened(raw) as image:
            return image.convert('RGBA')
    image = pixels(picture)
    seen = None
    if above:
        try:
            seen = pixels(above)
        except Exception:  # noqa: BLE001 - whatever is wrong with it, the model goes without
            seen = None
    return read(image, seen)


def _heights(picture, above):
    small = picture if picture.width == SIZE else picture.resize((SIZE, SIZE), Image.Resampling.BOX)
    mask, footprint = solid(small), solid(above)
    seen, box = mask.getbbox(), footprint.getbbox()
    if not seen or not box:
        return None
    left, high, right, low = seen
    cut = footprint.crop(box)
    wide, deep = cut.size
    pixels = cut.tobytes()
    stands = [pixels[(deep - 1 - y) * wide:(deep - y) * wide] for y in range(deep)]   # y away from the front
    middle, length = SIZE / 2, wide + deep
    # The slicer's own zoom. It follows the box's wide side or its high side, so where the outline is narrower than the
    # wide side would make it, the high side set it and the height is known exactly.
    spans = [(row.find(b'\xff') + y, row.rfind(b'\xff') + y + 2) for y, row in enumerate(stands) if b'\xff' in row]
    widest = SIZE / (WIDER * length / ROOT2 * MARGIN)
    scale = min((right - left) * ROOT2 / (max(e for _, e in spans) - min(s for s, _ in spans)), widest)
    across, into, first_step = length / 2, (deep - wide) / 2, -wide

    # What stands on the plate under every column of the picture, from the front to the back.
    alpha = mask.tobytes()
    lines = []
    for u in range(left, right):
        a, line = (u + .5 - middle) * ROOT2 / scale + across, bytearray(length)
        for i in range(length):
            t = first_step + i + .5
            x, y = (a - t) / 2, (a + t) / 2
            if 0 <= x < wide and 0 <= y < deep and stands[int(y)][int(x)]:
                line[i] = 1
        lines.append(line)
    if scale < widest * .985:
        top = (SIZE / scale / MARGIN * ROOT2 - WIDER * length / ROOT2) / HIGHER
    else:   # else as high as the outline needs
        needs = []
        for line, u in zip(lines, range(left, right)):
            column = alpha[u::SIZE]
            foot, head, front, back = column.rfind(b'\xff'), column.find(b'\xff'), line.find(1), line.rfind(1)
            if front < 0 or foot < 0:
                continue
            needs.append(2 * ((first_step + front) / ROOT2 - into / ROOT2 - (middle - foot - 1) * ROOT2 / scale))
            needs.append(2 * ((middle - head) * ROOT2 / scale + into / ROOT2 - (first_step + back + 1) / ROOT2))
        needs.sort()
        top = needs[int(len(needs) * .97)] if needs else 0
    if top <= 1:
        return None
    base = into / ROOT2 + top / 2

    light = small.convert('RGB').convert('HSV').getchannel('V').tobytes()
    level = _level(alpha, light)
    columns = []
    for line, u in zip(lines, range(left, right)):
        nearer, last = [-1] * length, -1
        for i in range(length):
            last = i if line[i] else last
            nearer[i] = last
        further, first = [-1] * length, -1
        for i in range(length - 1, -1, -1):
            first = i if line[i] else first
            further[i] = first
        if first >= 0:
            columns.append((u, line, nearer, further, first, last))
    walk = _Walk(alpha, light, columns, (high, low), first_step, length, top, base, scale)
    # A model without a flat top has nothing as light as one: try it a little lighter, and keep what contradicts the
    # view from above least.
    tries = [(walk.run(level * factor, 4)[1], factor) for factor in (1, 1.08, 1.17, 1.27)]
    best = min(wrong for wrong, _ in tries)
    level *= next(factor for wrong, factor in tries if wrong <= best * 1.15 + 1e-6)
    raw = Image.frombytes('L', (SIZE, SIZE), bytes(walk.run(level)[0]))
    height = raw.filter(ImageFilter.MedianFilter(5))
    height.paste(raw, mask=mask.point(lambda v: 255 - v))
    camera = Camera(footprint, box, across, base, scale, top)
    camera.tops = _tops(camera, height, cut)
    return Model(picture, height, level, camera)


def _tops(camera, height, cut):
    """How high the model reaches over every part of the plate it stands on: every point of the picture put back where it
    stands, the highest there. What something in front of it hides takes what it borders on. A layer of the print is then
    what reaches that high, and not all that stands on the plate."""
    coarse = max(1.0, 1.5 / camera.scale)     # so the picture has a point for every step
    wide, deep = (max(2, math.ceil(side / coarse)) for side in cut.size)
    step, middle, values, tops = ROOT2 / camera.scale, SIZE / 2, height.tobytes(), bytearray(wide * deep)
    for v in range(SIZE):
        up = (middle - v - .5) * step + camera.base
        for u in range(SIZE):
            value = values[v * SIZE + u]
            if not value:
                continue
            a, t = (u + .5 - middle) * step + camera.across, (up - (value - 1) / 254 * camera.top) * ROOT2
            k = (deep - 1 - int((a + t) / 2 / coarse)) * wide + int((a - t) / 2 / coarse)
            if 0 <= a - t < 2 * coarse * wide and 0 <= a + t < 2 * coarse * deep and tops[k] < value:
                tops[k] = value
    seen = Image.frombytes('L', (wide, deep), bytes(tops))
    stands = cut.resize((wide, deep), Image.Resampling.BOX).point(lambda v: 255 * (v > 100))
    for _ in range(wide + deep):
        holes = ImageChops.multiply(seen.point(lambda v: 0 if v else 255), stands)
        if holes.getbbox() is None:
            break
        grown = ImageChops.multiply(seen.filter(ImageFilter.MaxFilter(3)), holes)
        if grown.getbbox() is None:
            break
        seen = ImageChops.lighter(seen, grown)
    return seen.filter(ImageFilter.MedianFilter(3))


class _Walk:
    """The columns of the picture, walked from the bottom up."""

    def __init__(self, alpha, light, columns, rows, first_step, length, top, base, scale):
        self.alpha, self.light, self.columns, self.rows = alpha, light, columns, rows
        self.first_step, self.length, self.top, self.base, self.scale = first_step, length, top, base, scale

    def run(self, level, every=1):
        """(the height of every point as bytes, how far it had to be put right on average), over one column in `every`."""
        out, wrong, points = bytearray(SIZE * SIZE), 0.0, 0
        rise = [SLOPE[min(160, round(100 * v / level))] for v in range(256)]
        for column in self.columns[::every]:
            w, n = self._column(column, rise, out, every == 1)
            wrong, points = wrong + w, points + n
        return out, wrong / max(1, points)

    def _column(self, column, rise, out, beside):
        u, line, nearer, further, first, last = column
        alpha, light, top, length, start = self.alpha, self.light, self.top, self.length, self.first_step
        step, middle = ROOT2 / self.scale, SIZE / 2
        z, inside, before, wrong, points = 0.0, False, 0.0, 0.0, 0

        def depth(i):
            return (start + i + .5) / ROOT2
        for v in range(self.rows[1] - 1, self.rows[0] - 1, -1):
            k = v * SIZE + u
            if not alpha[k]:
                inside = False
                continue
            up = (middle - v - .5) * step + self.base     # into + z, over the plate
            slope = rise[light[k]]
            if not inside:
                neighbour = out[k - 1] if beside else 0
                if neighbour and abs(light[k] - light[k - 1]) < 4:
                    z = (neighbour - 1) / 254 * top       # the surface of the column beside it goes on here
                else:
                    z = up - depth(max(first, nearer[min(last, max(first, int(up * ROOT2 - start)))]))
            else:
                i = max(0, min(length - 1, int((up - z) * ROOT2 - start)))
                if slope > .6 and before < .3:            # a flat top ended at something steep: a part behind it?
                    end = line.find(0, i)
                    end = length if end < 0 else end
                    behind = further[end] if end < length else -1
                    if behind > 0 and end - i <= SLACK + 2 and 0 <= up - depth(behind) <= top:
                        z = up - depth(behind)
                    elif z >= top * .96:
                        z = max(0.0, up - depth(last))
                    else:
                        z += step * slope
                else:
                    z += step * slope
            inside, before = True, slope
            # Only where something stands, and never above the top or under the plate.
            low = max(first, math.ceil((up - top) * ROOT2 - start) - SLACK)
            high = min(last, int(up * ROOT2 - start) + SLACK)
            i = int((up - z) * ROOT2 - start)
            j = max(low, min(high, i)) if low <= high else max(0, min(length - 1, low))
            if 0 <= j < length and not line[j]:
                near = [q for q in (nearer[j], further[j]) if q >= 0 and low <= q <= high]
                if near:
                    j = min(near, key=lambda q: abs(q - j))
            if j != i:
                right = up - depth(j)
                wrong += min(6, abs(right - z))
                z = right
            points += 1
            z = max(0.0, min(top, z))
            out[k] = 1 + round(254 * z / top)
        return wrong, points


# ----- drawing -----

def _mix(a, b, share):
    return tuple(round(x + (y - x) * share) for x, y in zip(a, b))


def _light(colour):
    return .299 * colour[0] + .587 * colour[1] + .114 * colour[2]


def _grey(shade, ink):
    return Image.merge('RGB', [shade.point(lambda v, tone=tone: min(255, round(v * tone / 215))) for tone in ink])


def _body(picture, shade, colour, dark):
    """The model in its own colour, lifted off the card where the two would run into each other: black on a dark card,
    white on a light one, and a black that would be a hole in a light one."""
    own, light = picture.convert('RGB'), _light(colour)
    if dark and light < 95:
        return Image.blend(own, _grey(shade, (150, 153, 160)), min(.75, (95 - light) / 125))
    if not dark and light > 205:
        return Image.blend(own, _grey(shade, (196, 200, 207)), min(.8, (light - 205) / 66))
    if not dark and light < 70:
        return Image.blend(own, _grey(shade, (74, 76, 82)), .75)
    return own


def _layer(camera, at, size):
    """The layer of the print at `at` (on the scale of Model.height) as the picture sees it: all that reaches that high."""
    height = (at - 1) / 254 * camera.top
    cut = camera.footprint.crop(camera.box)
    # A wall of one step wide stays, a lone point goes, and an edge is no staircase.
    reach = camera.tops.point(lambda v: 255 if v > at - 5 else 0).filter(ImageFilter.GaussianBlur(1)).resize(cut.size, Image.Resampling.BICUBIC)
    reach = reach.point(lambda v: max(0, min(255, (v - 80) * 6 + 128)))
    layer = Image.new('L', camera.footprint.size)
    layer.paste(ImageChops.multiply(cut, reach), camera.box[:2])
    step, middle, box = ROOT2 * SIZE / (camera.scale * size), size / 2, camera.box
    t = (middle * step + camera.base - height) * ROOT2
    a = camera.across - middle * step
    return layer.transform((size, size), Image.Transform.AFFINE, (
        step / 2, step * ROOT2 / 2, (a - t) / 2 + box[0], -step / 2, step * ROOT2 / 2, box[3] - (a + t) / 2),
        Image.Resampling.BILINEAR)


def _strips(image, wide, high=64):
    """A median of `wide` pixels, a strip at a time: the same picture as in one go."""
    out, more = Image.new('L', image.size), wide // 2
    for y in range(0, image.height, high):
        above, under = min(more, y), min(more, max(0, image.height - y - high))
        part = image.crop((0, y - above, image.width, min(image.height, y + high) + under)).filter(ImageFilter.MedianFilter(wide))
        out.paste(part.crop((0, above, image.width, part.height - under)), (0, y))
    return out


@dataclass
class _Ready:
    """What stays the same through a whole print, at one size and on one ground: nearly all of the work."""
    alpha: Image.Image
    height: Image.Image
    body: Image.Image
    glass: Image.Image
    molten: tuple


def _ready(model, size, dark, layers):
    picture = model.picture.resize((size, size), Image.Resampling.LANCZOS) if model.picture.size != (size, size) else model.picture
    alpha = picture.getchannel('A')
    # Pillow lets nothing else of the app run while one filter runs, so the large ones go in strips (_strips).
    wide = 9 if size == 512 else 5
    height = _strips(model.height, wide).resize((size, size), Image.Resampling.BICUBIC)
    height = _strips(height, wide)
    level = max(1, model.level)
    shade = picture.convert('RGB').convert('HSV').getchannel('V').point(lambda v: min(255, round(215 * v / level)))
    tones = sorted((c[:3] for n, c in picture.resize((64, 64), Image.Resampling.BOX).getcolors(64 * 64) if c[3] > 250
                    for _ in range(n)), key=_light)
    colour = tones[len(tones) * 3 // 4] if tones else (160, 160, 160)
    body = _body(picture, shade, colour, dark)
    if layers:
        count = min(layers, MAX_LINES if size == 512 else MAX_LINES // 2)
        lines = height.point(lambda v: 255 if (v * count / 254) % 1 < .38 else 0).filter(ImageFilter.GaussianBlur(.6))
        lines = ImageChops.multiply(lines, shade.point(lambda v: 255 if v < 200 else 0))   # on its sides, not on a flat top
        body = Image.composite(Image.blend(body, Image.new('RGB', body.size), .13), body, lines)

    # What is still to come: glass, seen by its edges.
    edges = ImageChops.lighter(shade.filter(ImageFilter.GaussianBlur(.7)).filter(ImageFilter.FIND_EDGES),
                               alpha.filter(ImageFilter.FIND_EDGES))
    share, most = (.13, 110) if dark else (.11, 95)
    veil = ImageChops.multiply(ImageChops.lighter(shade.point(lambda v: round(v * share) + 6),
                                                  edges.point(lambda v: min(most, v * 2))), alpha)
    glass = Image.new('RGBA', (size, size), ((255, 255, 255) if dark else (20, 24, 32)) + (0,))
    glass.putalpha(veil)
    return _Ready(alpha, height, body, glass, _mix(tuple(min(255, round(v * 215 / level)) for v in colour), HOT, .35))


def draw(model, done, side, dark=True, layers=0):
    """The print at `done` (0 nothing yet, 1 finished) as an RGBA picture of `side` pixels square, the model as large as
    it goes and nothing behind it. `layers` (0 unknown) gives what is built the lines of its layers."""
    done = max(0.0, min(1.0, done))
    size = 512 if side > 180 else 256
    look = size, dark, layers
    ready = model.ready.get(look)
    if ready is None:
        ready = _ready(model, size, dark, layers)
        for old in list(model.ready)[:-1]:     # two are kept: a tile and its window, or two screens
            model.ready.pop(old, None)
        model.ready[look] = ready
    alpha, height, out = ready.alpha, ready.height, ready.glass.copy()
    at = round(1 + 254 * done)
    built = alpha if done >= 1 else Image.new('L', (size, size)) if done <= 0 else \
        ImageChops.multiply(height.point(lambda v: max(0, min(255, (at - v) * 90 + 128))), alpha)

    def lay(ink, mask):
        part = Image.new('RGBA', (size, size), ink + (0,))
        part.putalpha(mask)
        out.alpha_composite(part)
    moving = 0 < done < 1
    near = height.point(lambda v: 255 if abs(v - at) <= 3 else 0)
    if moving and model.camera:
        slab = ImageChops.multiply(_layer(model.camera, at, size), alpha)
        cap = ImageChops.multiply(slab, ImageChops.invert(built))
        lay(ready.molten, cap.point(lambda v: round(v * .8)))
        rim = ImageChops.multiply(ImageChops.subtract(slab.filter(ImageFilter.MaxFilter(3)), slab.filter(ImageFilter.MinFilter(3))), alpha)
        rim = ImageChops.multiply(rim, ImageChops.lighter(near.filter(ImageFilter.MaxFilter(3)).filter(ImageFilter.MaxFilter(3)), cap.filter(ImageFilter.MaxFilter(3))))
    elif moving:
        rim = ImageChops.multiply(height.point(lambda v: 255 if abs(v - at) <= 1 else 0), alpha)
    part = ready.body.convert('RGBA')
    part.putalpha(built)
    out.alpha_composite(part)
    if moving:   # the layer it is at glows
        for blur, strength in ((7 * size / 512, 1.5), (.6, 1.4)):
            lay(HOT, rim.filter(ImageFilter.GaussianBlur(blur)).point(lambda v, by=strength: min(255, round(v * by))))

    left, high, right, low = alpha.getbbox()
    reach, x, y = max(right - left, low - high) * .53, (left + right) / 2, (high + low) / 2
    return out.crop((round(x - reach), round(y - reach), round(x + reach), round(y + reach))).resize((side, side), Image.Resampling.LANCZOS)
