"""One way to make a picture for its places (docs/PICTURES.md, "In ESP Screen Manager: one service").

A question (picture_question) names a box and places in it; each place gets its source's picture painted the way the
place says: filled or whole, rounded over its ground, shaded under words, darkened, turned, reflected. The screen draws
the result as it is, pixel for pixel, so nothing of this happens on a screen. Every picture a screen gets is painted
here: a camera's still, a cover, a tile's picture, a page of a library, the screensaver's, a plugin's places.

Pure functions of bytes (or a picture a source drew) in and bytes out, run in an executor: tests/test_picture_paint.py
checks them against the pictures the code they replaced made.
"""
import colorsys
import contextlib
import io

import picture_question

# The shade under a camera's name (app 0.3.8, live_view.h FADE_PERCENT and FADE_DEPTH): the bottom share of the place,
# from clear to this much black.
FADE_SHARE = 0.42
FADE_DEPTH = 150
# The shade of a large cover tile (picture_question.WORDS_SHADE, media_large.h): a little over the whole cover, so a white
# one is no lamp, and dark under its words: the top WORDS_HEAD and the bottom WORDS_FOOT of the place, each from its edge's
# strength to none (of 255).
WORDS_ALL = 26
WORDS_HEAD, WORDS_HEAD_DEPTH = 0.30, 185
WORDS_FOOT, WORDS_FOOT_DEPTH = 0.62, 225
# The cover of a player that takes the page over (picture_question.SHOWS, docs/MEDIA_SHOW.md): where along the picture it
# starts to go over into its stage and where it has, and how far (of 1). Over the whole glass it leaves a little of the
# cover under its words; at a side or a foot where the stage goes on beside it, nothing.
SHOW_RAMPS = {picture_question.SHOW_GLASS: (0.52, 0.82, 0.92), picture_question.SHOW_SIDE: (0.58, 1.0, 1.0),
              picture_question.SHOW_FOOT: (0.50, 1.0, 1.0)}
# At the head of the glass, and at its foot where the cover reaches that, stand the top bar and the page keys, always in
# white: there the cover goes into its own dark, over HEAD_WHOLE of its height at least as far as its brightest there
# needs, deeper still at the edge and eased out at HEAD_END, so it is a dusk and no band (HEAD_READS, the luminance under the quietest white for a contrast of 4.5 and a little more)
# and never less than HEAD_LEAST, so it looks the same on every cover and a dark one keeps its look.
HEAD_WHOLE, HEAD_END, HEAD_LEAST, HEAD_READS = 0.12, 0.46, 0.35, 0.065
# The stage: the cover's own colour where it meets it, dark enough for light words whatever the cover is.
STAGE_LIGHTNESS, STAGE_SATURATION, STAGE_VIVID, STAGE_GREY = 0.115, 0.55, 1.25, 0.08
# What a see-through logo stands on, a grey on a panel of 16 bits too; and up to how bright a logo's own ground is a
# stage as it is.
STAGE_PLAIN, DARK_GROUND = 0x181818, 0x38
# A logo or a small picture is shown whole on its own colour, at most this many times its size.
LOGO_SCALE = 2
# A place's picture turned (plugin API 0.10, tessera::Turn): its far edge this share of the near one. A reflection under
# a picture (`mirror`) takes MIRROR_PERCENT of the picture's height under it (plugin_api.h MIRROR_PERCENT, a test keeps
# them equal), starting at MIRROR_ALPHA and fading out.
FAR_EDGE = 0.70
MIRROR_PERCENT = 30
MIRROR_ALPHA = 0.38
# The screensaver's cover (fit `saver`): it fills the glass while the glass is about square (neither side a quarter
# longer than the other, saver_view.h has the same rule), else it takes the glass's height at the left (lying) or its
# width at the top (standing), on the cover's own colour, where the screen writes the title.
SQUARE = (5, 4)
# A photo shown whole (fit `auto`) lies on its own colour, darkened this much.
PHOTO_GROUND_DIM = 0.55
# Every rounded corner is drawn at this many times the place's size and brought down, so its edge is smooth.
CORNER_SUPERSAMPLE = 4
# A baseline JPEG for a screen whose decoder is the ESP32-P4's hardware (picture_question.FORMATS `jpeg`).
JPEG_QUALITY = 85


def rgb(colour):
    return tuple((colour >> shift) & 0xFF for shift in (16, 8, 0))


@contextlib.contextmanager
def opened(raw, draft=None):
    """A source's picture as Pillow reads it, turned the way its EXIF says. `raw` is bytes, or a picture a source drew
    itself (a map). `draft` lets a JPEG decode at a half, quarter or eighth of its size while that is still larger."""
    from PIL import Image, ImageOps
    if isinstance(raw, Image.Image):
        yield raw
        return
    import saver_photos
    saver_photos.heif()
    with Image.open(io.BytesIO(raw)) as source:
        # Never more pixels than a photo may have (saver_photos.readable reads the same limit): a crafted picture of a
        # billion pixels is refused from its header, before it is decoded.
        if source.width * source.height > saver_photos.pixel_limit(source):
            raise ValueError('picture too large')
        if draft:
            source.draft('RGB', (max(1, draft[0]), max(1, draft[1])))
        yield ImageOps.exif_transpose(source)


def size_of(raw):
    """(width, height) of a picture as a screen will see it, read from its header without decoding it: a camera that
    writes its picture turned and says so in EXIF (orientations 5 to 8) is measured the way it will be shown."""
    from PIL import Image
    with Image.open(io.BytesIO(raw)) as source:
        width, height = source.size
        try:
            turned = source.getexif().get(0x0112) in (5, 6, 7, 8)
        except Exception:  # noqa: BLE001 - a picture without readable EXIF is as it is
            turned = False
    return (height, width) if turned else (width, height)


def opaque(image, ground):
    """RGB of any picture Home Assistant hands out, transparency landing on `ground` (0xRRGGBB)."""
    from PIL import Image
    if image.mode in ('RGBA', 'LA', 'P', 'PA'):
        image = image.convert('RGBA')
        flat = Image.new('RGB', image.size, rgb(ground))
        flat.paste(image, mask=image.getchannel('A'))
        return flat
    return image if image.mode == 'RGB' else image.convert('RGB')


def fills(size, box):
    """Whether a picture of `size` is about the shape of `box`: neither a quarter wider nor taller (SQUARE)."""
    (pw, ph), (bw, bh) = size, box
    return pw * bh * SQUARE[1] <= bw * ph * SQUARE[0] and bw * ph * SQUARE[1] <= pw * bh * SQUARE[0]


def fitted(size, box):
    """The largest size with the proportions of `size` within `box`, at least one pixel each way."""
    width, height = size
    scale = min(box[0] / width, box[1] / height)
    return max(1, min(box[0], round(width * scale))), max(1, min(box[1], round(height * scale)))


def rounded(size, radius):
    """A mask of `size` with corners of `radius`, smooth at its edge (CORNER_SUPERSAMPLE)."""
    from PIL import Image, ImageDraw
    w, h = size
    n = CORNER_SUPERSAMPLE
    mask = Image.new('L', (w * n, h * n))
    ImageDraw.Draw(mask).rounded_rectangle((0, 0, w * n - 1, h * n - 1), radius=radius * n, fill=255)
    return mask.resize((w, h), Image.Resampling.LANCZOS)


def _perspective(size, quad):
    """Pillow's PERSPECTIVE coefficients that draw a picture of `size` into `quad` (its top left, top right, bottom
    right and bottom left corners in the output): the transform maps each output point back to the picture."""
    w, h = size
    source = [(0, 0), (w, 0), (w, h), (0, h)]
    rows, rhs = [], []
    for (x, y), (u, v) in zip(quad, source):
        rows.append([x, y, 1, 0, 0, 0, -u * x, -u * y]); rhs.append(u)
        rows.append([0, 0, 0, x, y, 1, -v * x, -v * y]); rhs.append(v)
    # Gaussian elimination with partial pivoting: eight equations, no numpy in the app.
    n = 8
    m = [row + [r] for row, r in zip(rows, rhs)]
    for c in range(n):
        pivot = max(range(c, n), key=lambda r: abs(m[r][c]))
        m[c], m[pivot] = m[pivot], m[c]
        for r in range(n):
            if r != c and m[c][c]:
                f = m[r][c] / m[c][c]
                m[r] = [a - f * b for a, b in zip(m[r], m[c])]
    return [m[i][n] / m[i][i] for i in range(n)]


def _turned(place, raw):
    """A place's picture turned and or reflected (plugin API 0.10) as an RGBA layer of the place: whole (`cover` and
    `within` alike: a turned cover is squeezed whole, as a cover turned away is) or cut to the place, the reflection fading
    out under it, transparent where nothing is drawn."""
    from PIL import Image, ImageOps
    w, h = place.w, place.h
    picture_h = max(1, round(h * 100 / (100 + MIRROR_PERCENT))) if place.mirror else h
    with opened(raw) as source:
        source = source.convert('RGBA')
        if place.turn:
            base = source.resize((max(1, round(picture_h * source.width / source.height)), picture_h), Image.Resampling.LANCZOS)
        elif place.fit in ('within', 'contain'):
            base = ImageOps.contain(source, (w, picture_h), method=Image.Resampling.LANCZOS)
        else:
            base = ImageOps.fit(source, (w, picture_h), method=Image.Resampling.LANCZOS)
    if place.radius:
        base.putalpha(Image.composite(base.getchannel('A'), Image.new('L', base.size), rounded(base.size, place.radius)))
    total = base.height + (h - picture_h if place.mirror else 0)
    tall = Image.new('RGBA', (base.width, total))
    tall.paste(base, (0, 0))
    if place.mirror and total > base.height:
        reflection = base.transpose(Image.Transpose.FLIP_TOP_BOTTOM).crop((0, 0, base.width, total - base.height))
        ramp = Image.linear_gradient('L').resize((base.width, reflection.height))
        fade = ramp.point(lambda v: round((255 - v) * MIRROR_ALPHA))
        reflection.putalpha(Image.composite(fade, Image.new('L', reflection.size), reflection.getchannel('A')))
        tall.paste(reflection, (0, base.height))
    if not place.turn:
        out = Image.new('RGBA', (w, h))
        out.paste(tall, ((w - tall.width) // 2, (picture_h - base.height) // 2))
        return out
    # The near edge the full height, the far edge FAR_EDGE of the picture's height, both about the picture's middle.
    inset = picture_h * (1 - FAR_EDGE) / 2
    far_total = total * FAR_EDGE
    if place.turn == 'left':    # facing left: the left edge far, the right edge near (a cover right of the middle)
        quad = [(0, inset), (w, 0), (w, total), (0, inset + far_total)]
    else:                       # facing right: the right edge far (a cover left of the middle)
        quad = [(0, 0), (w, inset), (w, inset + far_total), (0, total)]
    return tall.transform((w, h), Image.Transform.PERSPECTIVE, _perspective(tall.size, quad), Image.Resampling.BICUBIC)


def _darker(image, share):
    """`image` blended `share` (0 to 1) toward black, its transparency kept."""
    from PIL import Image
    alpha = image.getchannel('A')
    out = Image.blend(image.convert('RGB'), Image.new('RGB', image.size), share).convert('RGBA')
    out.putalpha(alpha)
    return out


def _under_words(image):
    """`image` with the shade of a large cover tile: dark where its words stand, its own colours between them."""
    from PIL import Image, ImageChops
    w, h = image.size
    shadow = Image.new('L', (w, h), WORDS_ALL)
    for share, depth, foot in ((WORDS_HEAD, WORDS_HEAD_DEPTH, False), (WORDS_FOOT, WORDS_FOOT_DEPTH, True)):
        ramp = Image.linear_gradient('L').resize((w, max(1, round(h * share))))
        if not foot:
            ramp = ramp.transpose(Image.Transpose.FLIP_TOP_BOTTOM)
        layer = Image.new('L', (w, h))
        layer.paste(ramp.point(lambda v, depth=depth: round(depth * (v / 255) ** 1.1)), (0, h - ramp.height if foot else 0))
        shadow = ImageChops.lighter(shadow, layer)
    out = Image.composite(Image.new('RGB', (w, h)), image.convert('RGB'), shadow).convert('RGBA')
    out.putalpha(image.getchannel('A'))
    return out


def _vivid(colour):
    """How much of a colour a colour is (0 to 1), as an eye has it: what sets it apart from a grey, against its brightness.
    HLS calls a white with a breath of cream a strong yellow, and a black with one of green a strong green."""
    return (max(colour) - min(colour)) / max(*colour, 64)


def _panel(colour):
    """A colour (r, g, b) as 0xRRGGBB in steps a panel of 16 bits shows, the same for all three, so a grey stays one."""
    r, g, b = (step << 3 | step >> 2 for step in (round(c * 31 / 255) for c in colour))
    return r << 16 | g << 8 | b


def stage_colour(image, side):
    """The one dark colour a cover goes over into (0xRRGGBB): that of its lower third, or of its right quarter where the
    stage goes on beside it (`side`). There the strongest of its colours counts, not their mean: two colours beside each
    other mix to a grey that is in neither. In steps a panel of 16 bits shows, the same for all three, so a grey stays
    one there and the screen's own ground beside the picture is the same."""
    from PIL import Image, ImageStat
    w, h = image.size
    small = image.convert('RGB').crop((w * 3 // 4, 0, w, h) if side else (0, h * 2 // 3, w, h)).resize((48, 48))
    colour = ImageStat.Stat(small).mean
    if side:
        quantized = small.quantize(6, method=Image.Quantize.MEDIANCUT)
        palette, best = quantized.getpalette(), -1.0
        for count, index in quantized.getcolors():
            one = palette[index * 3:index * 3 + 3]
            hue, light, _ = colorsys.rgb_to_hls(*(c / 255 for c in one))
            # Skin and wood are in half of all covers and make every stage the same brown: they count for a third.
            score = _vivid(one) * min(light, 0.4) * (0.35 if 0.06 < hue < 0.22 else 1)
            if count > 48 * 48 * 0.08 and score > best:
                colour, best = one, score
    hue = colorsys.rgb_to_hls(*(c / 255 for c in colour))[0]
    dark = colorsys.hls_to_rgb(hue, STAGE_LIGHTNESS, min(STAGE_SATURATION, max(0, _vivid(colour) - STAGE_GREY) * STAGE_VIVID))
    return _panel(c * 255 for c in dark)


def _smooth(at, start, end):
    t = min(1.0, max(0.0, (at - start) / (end - start)))
    return t * t * (3 - 2 * t)


def _luminance(colour):
    """WCAG's relative luminance of a colour (r, g, b)."""
    linear = [c / 255 / 12.92 if c <= 10 else ((c / 255 + 0.055) / 1.055) ** 2.4 for c in colour]
    return 0.2126 * linear[0] + 0.7152 * linear[1] + 0.0722 * linear[2]


def _depth(strip, dark):
    """How far (of 1) a strip of the cover goes into `dark` for white words on it: by its brightest two-hundredth."""
    counts, left = strip.convert('L').histogram(), strip.width * strip.height // 200
    bright = 255
    while bright and left >= counts[bright]:
        left -= counts[bright]
        bright -= 1
    for step in range(round(HEAD_LEAST * 100), 100, 2):
        if _luminance([a + (b - a) * step / 100 for a, b in zip((bright,) * 3, dark)]) <= HEAD_READS:
            return step / 100
    return 0.98


def _on_stage(place, image):
    """A player's cover as its page shows it (docs/MEDIA_SHOW.md): filling its place, or whole on its own colour where it is a
    logo (see-through, small or a strip), going over into the stage's colour, and dark enough at the head for white words."""
    from PIL import Image, ImageChops, ImageOps, ImageStat
    w, h = place.w, place.h
    stage = False  # whether the picture stands on one already
    seen = sum(image.getchannel('A').resize((32, 32)).histogram()[:128]) > 32 * 32 // 50
    if seen or max(image.size) > 2 * min(image.size) or max(image.size) * LOGO_SCALE < min(w, h):
        # A see-through logo stands on the stage's plain dark; one with a ground of its own on that ground, from its corners.
        flat = opaque(image, STAGE_PLAIN)
        edge = [flat.getpixel(at) for at in ((0, 0), (flat.width - 1, 0), (0, flat.height - 1), (flat.width - 1, flat.height - 1))]
        ground = tuple(round(sum(c[n] for c in edge) / 4) for n in range(3)) if not seen else rgb(STAGE_PLAIN)
        room = (w * 3 // 5, h * 3 // 5) if place.shade == picture_question.SHOW_GLASS else (w * 7 // 10, h * 7 // 10)
        size = fitted(flat.size, tuple(min(r, s * LOGO_SCALE) for r, s in zip(room, flat.size)))
        stage = max(ground) <= DARK_GROUND
        picture = Image.new('RGB', (w, h), ground)
        # Over the whole glass the words stand at the foot, so what it shows stands above the middle.
        top = (h * (45 if place.shade != picture_question.SHOW_SIDE else 50) // 100) - size[1] // 2
        picture.paste(flat.resize(size, Image.Resampling.LANCZOS), ((w - size[0]) // 2, max(0, top)))
    else:
        picture = ImageOps.fit(opaque(image, place.ground), (w, h), method=Image.Resampling.LANCZOS)
    if stage:
        return picture.convert('RGBA')
    side = place.shade == picture_question.SHOW_SIDE
    start, end, deep = SHOW_RAMPS[place.shade]
    long = w if side else h
    ramp = Image.new('L', (long, 1) if side else (1, long))
    ramp.putdata([round(255 * deep * _smooth((n + 0.5) / long, start, end)) for n in range(long)])
    dark = rgb(stage_colour(picture, side))
    whole = max(1, round(h * HEAD_WHOLE))
    bars = [0] * h
    for foot in (False, True) if side else (False,):
        deep = _depth(picture.crop((0, h - whole, w, h) if foot else (0, 0, w, whole)), dark)
        for n in range(h):
            from_edge = (n + 0.5) / h
            much = round(255 * (deep * (1 - _smooth(from_edge, HEAD_WHOLE, HEAD_END)) if from_edge > HEAD_WHOLE
                                else 1 - (1 - deep) * (0.4 + 0.6 * _smooth(from_edge, 0, HEAD_WHOLE))))
            at = h - 1 - n if foot else n
            bars[at] = max(bars[at], much)
    shade = Image.new('L', (1, h))
    shade.putdata(bars)
    # Together as two layers of the one dark.
    ramp = ImageChops.screen(ramp.resize((w, h)), shade.resize((w, h)))
    return Image.composite(Image.new('RGB', (w, h), dark), picture, ramp).convert('RGBA')


def _flat(place, raw):
    """A place's picture as an RGBA layer of the place, filled or whole as its fit says, shaded, darkened and rounded.
    Transparent where nothing is drawn: outside its rounded corners, beside a picture shown whole on the place's own
    ground (`within`), and where the picture itself is transparent, so what lies under the place shows there (its ground,
    or a place under it). A picture shown whole on black (`contain`) has its own transparency on the place's ground."""
    from PIL import Image, ImageOps, ImageStat
    w, h = place.w, place.h
    with opened(raw, None if isinstance(raw, Image.Image) else (w * 2, h * 2)) as source:
        image = source.convert('RGBA')
    centre = lambda inner: ((w - inner.width) // 2, (h - inner.height) // 2)
    if place.shade in picture_question.SHOWS:
        return _on_stage(place, image)
    if place.fit == 'contain':
        inner = ImageOps.contain(opaque(image, place.ground), (w, h), method=Image.Resampling.LANCZOS)
        picture = Image.new('RGBA', (w, h), (0, 0, 0, 255))
        picture.paste(inner, centre(inner))
    elif place.fit == 'within':
        inner = ImageOps.contain(image, (w, h), method=Image.Resampling.LANCZOS)
        picture = Image.new('RGBA', (w, h))
        picture.paste(inner, centre(inner))
    elif place.fit == 'whole' or (place.fit == 'auto' and not fills(image.size, (w, h))):
        inner = ImageOps.contain(opaque(image, place.ground), (w, h), method=Image.Resampling.LANCZOS)
        colour = tuple(int(c * (1 - PHOTO_GROUND_DIM)) for c in ImageStat.Stat(inner.resize((16, 16))).mean[:3])
        picture = Image.new('RGBA', (w, h), colour + (255,))
        picture.paste(inner, centre(inner))
    elif place.fit == 'saver' and not fills((w, h), (1, 1)):
        side = min(w, h)
        picture = Image.new('RGBA', (w, h), rgb(place.ground) + (255,))
        picture.paste(ImageOps.fit(opaque(image, place.ground), (side, side), Image.Resampling.LANCZOS), (0, 0))
    elif place.fit == 'exact':
        picture = image if image.size == (w, h) else image.resize((w, h), Image.Resampling.LANCZOS)
    else:
        picture = ImageOps.fit(image, (w, h), method=Image.Resampling.LANCZOS)
    if place.fade:
        ramp = Image.linear_gradient('L').resize((w, max(1, round(h * FADE_SHARE))))
        shadow = Image.new('L', (w, h))
        shadow.paste(ramp.point(lambda v: v * FADE_DEPTH // 255), (0, h - ramp.height))
        alpha = picture.getchannel('A')
        picture = Image.composite(Image.new('RGB', (w, h)), picture.convert('RGB'), shadow).convert('RGBA')
        picture.putalpha(alpha)
    if place.shade == picture_question.WORDS_SHADE:
        picture = _under_words(picture)
    elif place.shade:
        picture = _darker(picture, place.shade / 255)
    if place.dim:
        picture = _darker(picture, place.dim / 100)
    if place.radius:
        picture.putalpha(Image.composite(picture.getchannel('A'), Image.new('L', (w, h)), rounded((w, h), place.radius)))
    return picture


def _overlaps(a, b):
    return a.x < b.x + b.w and b.x < a.x + a.w and a.y < b.y + b.h and b.y < a.y + a.h


def picture(question, raws):
    """The question's picture (a Pillow RGB image) from one raw picture per place (bytes, a picture a source drew, or
    None for a place without one). A place lies over the places before it; one that lies over none is first filled with
    its ground, so its rounded corners show its own ground (a page's tiles of different colours); one over another shows
    what is under it beside its picture (a plugin's cover flow)."""
    return _laid(question, raws)[0]


def _laid(question, raws):
    """(the picture, its grounds, where something is drawn): the grounds as the picture has them with nothing on them, and
    a mask that is 255 where a place's picture covers its ground. Both None where the picture is all there is."""
    from PIL import Image, ImageChops
    width, height = question.box
    first = question.places[0] if question.places else None
    if first is not None and len(question.places) == 1 and first.fit == 'shrink':
        return _shrunk(first, raws[0], (width, height)), None, None
    if first is not None and len(question.places) == 1 and first.move and first.fit in ('cover', 'auto'):
        moved = _moved(first, raws[0])
        if moved is not None:
            return moved, None, None
    canvas = Image.new('RGBA', (width, height), rgb(first.ground) + (255,) if first else (0, 0, 0, 255))
    grounds, drawn = canvas.convert('RGB'), Image.new('L', (width, height))
    for n, (place, raw) in enumerate(zip(question.places, raws)):
        if not any(_overlaps(place, earlier) for earlier in question.places[:n]):
            canvas.paste(Image.new('RGBA', (place.w, place.h), rgb(place.ground) + (255,)), (place.x, place.y))
            grounds.paste(rgb(place.ground), (place.x, place.y, place.x + place.w, place.y + place.h))
        if raw is None:
            continue
        try:
            layer = _turned(place, raw) if place.turn or place.mirror else _flat(place, raw)
        except Exception:  # noqa: BLE001 - a picture Pillow cannot read stays its place's ground
            if len(question.places) == 1:
                raise
            continue
        canvas.alpha_composite(layer, (place.x, place.y))
        here = Image.new('L', (width, height))
        here.paste(layer.getchannel('A'), (place.x, place.y))
        drawn = ImageChops.lighter(drawn, here)
    return canvas.convert('RGB'), grounds, drawn


def _shrunk(place, raw, box):
    """A full view's still (fit `shrink`): the picture at its own proportions within the box, as large as fits; the screen
    shows it in the middle of its glass."""
    from PIL import Image
    with opened(raw, box) as source:
        image = opaque(source, place.ground)
    size = fitted(image.size, box)
    return image if image.size == size else image.resize(size, Image.Resampling.LANCZOS)


def _moved(place, raw):
    """A photo that moves slowly (`move`, picture_motion.h): cut `move` percent larger than its place on either side when
    it fills the glass, so the screen moves it within that room; None for one shown whole, painted as any place."""
    from PIL import Image, ImageOps
    from dataclasses import replace
    with opened(raw, (place.w, place.h)) as source:
        image = opaque(source, place.ground)
    if place.fit == 'auto' and not fills(image.size, (place.w, place.h)):
        return None
    big = (round(place.w * (1 + place.move / 100)), round(place.h * (1 + place.move / 100)))
    picture = ImageOps.fit(image, big, Image.Resampling.LANCZOS)
    return _flat(replace(place, w=big[0], h=big[1], fit='exact', move=0), picture).convert('RGB')


MCU = 16
# The APP15 segment a JPEG goes with (picture_fetch.h, jpeg_notes): this, its own size (width, height: it may be made
# larger to whole MCUs), then how many corners and each corner's place (x, y, w, h), radius and ground (RGB565). JPEG
# rings where a corner's edge meets its ground (white flecks on a light page around a dark cover), so the screen sets what
# lies wholly outside each arc back to the ground, exactly as a BMP has it. Every value is big-endian, 2 bytes, the
# radius 1.
JPEG_SIZE = b'TSSR'
MAX_CORNERS = 64


def _whole_mcus(image):
    """`image` grown to a multiple of MCU each way, its last column and row carried on (no seam where the screen cuts)."""
    width, height = image.size
    full = (-(-width // MCU) * MCU, -(-height // MCU) * MCU)
    if full == image.size:
        return image
    out = image.crop((0, 0) + full)  # what lies beyond is black until it is filled below
    if full[0] > width:
        out.paste(image.crop((width - 1, 0, width, height)).resize((full[0] - width, height)), (width, 0))
    if full[1] > height:
        out.paste(out.crop((0, height - 1, full[0], height)).resize((full[0], full[1] - height)), (0, height))
    return out


def jpeg_notes(body):
    """((width, height), corners) a JPEG made by encode is shown at and with: its APP15 segment, else its own size and
    no corners. Each corner (x, y, w, h, radius, ground565)."""
    from PIL import Image
    if body[2:4] == b'\xff\xef' and body[6:10] == JPEG_SIZE:
        size = int.from_bytes(body[10:12], 'big'), int.from_bytes(body[12:14], 'big')
        count, corners, at = body[14], [], 15
        for _ in range(count):
            x, y, w, h = (int.from_bytes(body[at + 2 * i:at + 2 * i + 2], 'big') for i in range(4))
            corners.append((x, y, w, h, body[at + 8], int.from_bytes(body[at + 9:at + 11], 'big')))
            at += 11
        return size, tuple(corners)
    with Image.open(io.BytesIO(body)) as image:
        return image.size, ()


def jpeg_size(body):
    """(width, height) a JPEG made by encode is shown at."""
    return jpeg_notes(body)[0]


def rgb565(colour):
    r, g, b = rgb(colour)
    return ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3)


def corners_of(question, size):
    """The rounded corners a screen makes exact after a JPEG of `question` at `size`: each flat place's with a radius that
    no later place lies over (a corner under another place is that place's picture), (x, y, w, h, radius, ground565).
    None for a picture of another size than the question's box (a photo cut larger to move)."""
    if tuple(size) != tuple(question.box):
        return ()
    places = question.places
    found = [(p.x, p.y, p.w, p.h, min(p.radius, 255), rgb565(p.ground)) for n, p in enumerate(places)
             if p.radius > 0 and not p.turn and not p.mirror and not any(_overlaps(p, later) for later in places[n + 1:])]
    return tuple(found[:MAX_CORNERS])


def encode(image, fmt='bmp24', corners=(), kept=None):
    """`image` in the format a screen takes: `bmp24`, `bmp8` (on a palette of the picture's own 256 colours, dithered so a
    shade stays smooth: a third of the bytes, at about the quality of an RGB565 glass; Pillow's fast octree keeps it cheap
    on a Raspberry Pi; `kept`: a colour that has to come through as it is) or `jpeg` (baseline, for the ESP32-P4's hardware decoder)."""
    from PIL import Image
    out = io.BytesIO()
    if fmt == 'jpeg':
        # Whole MCUs: the P4's decoder refuses a picture whose sides do not divide (a cover of 226x254, 2026-10-20: "Picture
        # sizes not divisible by 8 are not supported"), so the picture is made a multiple of 16 each way, its last row and
        # column carried on, and its own size goes along in an APP15 segment (JPEG_SIZE) the screen shows it at.
        rgb = image.convert('RGB')
        width, height = rgb.size
        padded = _whole_mcus(rgb)
        padded.save(out, 'JPEG', quality=JPEG_QUALITY, optimize=True, progressive=False, subsampling='4:2:0')
        body = out.getvalue()
        if padded.size == rgb.size and not corners:
            return body
        segment = JPEG_SIZE + width.to_bytes(2, 'big') + height.to_bytes(2, 'big') + bytes([len(corners)])
        for x, y, w, h, radius, ground in corners:
            segment += b''.join(n.to_bytes(2, 'big') for n in (x, y, w, h)) + bytes([radius]) + ground.to_bytes(2, 'big')
        return body[:2] + b'\xff\xef' + (len(segment) + 2).to_bytes(2, 'big') + segment + body[2:]
    if fmt == 'bmp8':
        palette = image.quantize(255 if kept else 256, method=Image.Quantize.FASTOCTREE)
        if kept:
            colours = palette.getpalette()
            palette.putpalette(colours + list(kept) * (256 - len(colours) // 3))
        image = image.quantize(palette=palette, dither=Image.Dither.FLOYDSTEINBERG)
    image.save(out, 'BMP')
    return out.getvalue()


# The greys a glass of ink prints, as the screen's ink step reads them (components/paper_glass/paper_ink.h, grey()):
# black and white for two inks, and for four the middles of the driver's four bands.
INKS = {2: (0, 255), 4: (0, 64, 128, 255)}


def inked(image, inks, grounds=None, drawn=None):
    """`image` as a glass of `inks` greys prints it (docs/PAPER.md, "Pictures"): its tones spread from black to white,
    then every pixel one of the inks, with what it lost handed on to its neighbours (Floyd-Steinberg). A photo keeps
    its shades as grain that way, where the screen's own raster, made for a tint under a word, would lay a pattern
    over it. The screen prints an ink as that ink, so what is made here is what stands on the glass.

    `grounds` and `drawn` (_laid): beside the picture, in its rounded corners, stands its ground, which is the page's or
    the card's and no tone of the picture. It stays as it is, and the screen prints it as it prints the page beside it.
    Spread with the picture's tones, the light grey of a page came out black in a map's four corners."""
    from PIL import Image
    if drawn is not None:
        covered = drawn.point(lambda alpha: 255 if alpha >= 128 else 0)
        if not covered.getbbox():
            return grounds
        if covered.getextrema() != (255, 255):
            return Image.composite(_printed(image, inks, covered), grounds, covered)
    return _printed(image, inks)


# How far a picture's tones are spread apart for a glass of ink, at most. A photo of a grey day becomes readable by it; a
# picture that hardly has any tones (a map of an empty place, a pale logo) keeps saying that it is pale.
SPREAD_MOST = 3
# The share of the pixels at either end that are let go of, so one dark speck does not hold up a whole photo.
SPREAD_LOOSE = 0.01


def _spread(grey, covered=None):
    """The tones of a picture from black to white, or SPREAD_MOST times as far apart where that does not get there: then
    both ends move as far, and what one has no room for goes to the other: a map's nearly white ground becomes paper."""
    counts = grey.histogram(covered)
    loose = sum(counts) * SPREAD_LOOSE

    def end(tones):
        seen = 0
        for tone in tones:
            seen += counts[tone]
            if seen > loose:
                return tone
        return 0
    low, high = end(range(256)), end(range(255, -1, -1))
    if high <= low:
        return grey
    wide = min(255, SPREAD_MOST * (high - low))
    more = wide - (high - low)
    start = low - min(low, max(more / 2, more - (255 - high)))
    return grey.point([max(0, min(255, round(start + (tone - low) * wide / (high - low)))) for tone in range(256)])


def _printed(image, inks, covered=None):
    """A picture in inks, its tones spread as they are where it is (`covered`)."""
    from PIL import Image
    grey = _spread(image.convert('L'), covered)
    levels = INKS.get(inks, INKS[2])
    if len(levels) == 2:
        return grey.convert('1', dither=Image.Dither.FLOYDSTEINBERG).convert('RGB')
    palette = Image.new('P', (1, 1))
    palette.putpalette([tone for level in levels for tone in (level, level, level)] * (256 // len(levels)))
    return grey.convert('RGB').quantize(palette=palette, dither=Image.Dither.FLOYDSTEINBERG).convert('RGB')


def paint(question, raws, fmt=None, inks=0):
    """The bytes a screen downloads for a question: its picture (picture()) in `fmt`, the question's own when not given,
    and in the screen's `inks` when its glass prints with them."""
    image, grounds, drawn = _laid(question, raws)
    if inks:
        image = inked(image, inks, grounds, drawn)
    fmt = fmt or question.format
    # The colour a stage ends in goes on beside the picture: the screen reads it off there (docs/MEDIA_SHOW.md).
    stage = question.places[0].shade in picture_question.SHOWS and not inks
    return encode(image, fmt, corners_of(question, image.size) if fmt == 'jpeg' else (),
                  image.convert('RGB').getpixel((image.width - 1, image.height - 1)) if stage else None)
