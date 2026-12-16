"""Photos for a screen's SD card (docs/STORAGE.md, "The photo album"): one photo of a person made ready for one glass, and
the small picture inside a photo.

`ready` makes a copy the screen reads fast: upright, as large as the glass needs, a baseline JPEG (what the screen's own
decoder takes) in sRGB, with a small picture in its first kilobytes and nothing of where or with what it was taken. The
original stays where it is. All of it is pure: bytes in, bytes out, no file and no log."""
import io
import struct

import picture_paint

QUALITY = 88
SMALL_SIDE = 288        # the shorter side of the small picture: a square of the editor's grid on a sharp display
SMALL_QUALITY = 72
SMALL_BYTES = 28 * 1024  # it fits the head the app asks of our own photos (storage.HEAD_OURS), with room for the rest
LOOK_SIDE = 2048        # a photo a person looks at in the editor
WIDEST = 2              # a panorama is no longer than this many times the glass


def target(size, glass):
    """The size a photo gets: it fills the glass when the screen hangs the way the photo was taken, and is never larger
    than it was. `glass` is the screen's canvas, whichever way it hangs now."""
    width, height = size
    long, short = max(glass), min(glass)
    side, other = max(width, height), min(width, height)
    scale = min(1, max(long / side, short / other), WIDEST * long / side)
    return max(1, round(width * scale)), max(1, round(height * scale))


def in_srgb(image):
    """The photo's colours as a screen shows them: an iPhone's are in a wider space (Display P3), which read as sRGB is
    dull. A profile that cannot be read leaves them as they are."""
    profile = image.info.get('icc_profile')
    if profile and image.mode in ('RGB', 'RGBA', 'CMYK'):
        try:
            from PIL import ImageCms
            return ImageCms.profileToProfile(image, ImageCms.ImageCmsProfile(io.BytesIO(profile)), ImageCms.createProfile('sRGB'),
                                             outputMode='RGB')
        except Exception:  # noqa: BLE001 - a broken profile, or a Pillow without LittleCMS
            pass
    return picture_paint.opaque(image, 0xFFFFFF)


def jpeg(image, quality, exif=b''):
    out = io.BytesIO()
    image.save(out, 'JPEG', quality=quality, optimize=True, progressive=False, subsampling='4:2:0', **({'exif': exif} if exif else {}))
    return out.getvalue()


def small_jpeg(image):
    """The small picture of a photo, within SMALL_BYTES."""
    from PIL import Image
    scale = min(1, SMALL_SIDE / min(image.size))
    size = (min(4 * SMALL_SIDE, max(1, round(image.width * scale))), min(4 * SMALL_SIDE, max(1, round(image.height * scale))))
    small = image.resize(size, Image.Resampling.LANCZOS, reducing_gap=3.0)
    for quality in (SMALL_QUALITY, 60, 45, 30):
        data = jpeg(small, quality)
        if len(data) <= SMALL_BYTES:
            break
    return data


def exif_with(small):
    """An EXIF block that says upright and carries `small`, and nothing else: two directories of TIFF, as cameras write
    them (JEITA CP-3451, IFD0 and IFD1)."""
    def entry(tag, kind, value):
        return struct.pack('<HHI', tag, kind, 1) + (struct.pack('<HH', value, 0) if kind == 3 else struct.pack('<I', value))
    first = 8
    second = first + 2 + 12 + 4
    picture = second + 2 + 3 * 12 + 4
    return (b'Exif\0\0' + b'II*\0' + struct.pack('<I', first)
            + struct.pack('<H', 1) + entry(0x0112, 3, 1) + struct.pack('<I', second)
            + struct.pack('<H', 3) + entry(0x0103, 3, 6) + entry(0x0201, 4, picture) + entry(0x0202, 4, len(small)) + struct.pack('<I', 0)
            + small)


def ready(raw, glass):
    """(the photo for a screen of `glass`, its small picture). Raises when it is no picture Pillow reads."""
    from PIL import Image
    long = max(glass)
    with picture_paint.opened(raw, draft=(2 * long, 2 * long)) as source:
        size = target(source.size, glass)
        image = source if source.size == size else source.resize(size, Image.Resampling.LANCZOS, reducing_gap=3.0)
        image.info.setdefault('icc_profile', source.info.get('icc_profile'))
        image = in_srgb(image)
        image.info.clear()
    small = small_jpeg(image)
    return jpeg(image, QUALITY, exif_with(small)), small


def small_of(raw):
    """A small picture of a whole photo."""
    with picture_paint.opened(raw, draft=(2 * SMALL_SIDE, 2 * SMALL_SIDE)) as source:
        return small_jpeg(in_srgb(source))


def to_look_at(raw):
    """A photo as a browser shows it: a JPEG, also of a HEIC."""
    from PIL import Image
    with picture_paint.opened(raw, draft=(LOOK_SIDE, LOOK_SIDE)) as source:
        image = in_srgb(source)
        image.thumbnail((LOOK_SIDE, LOOK_SIDE), Image.Resampling.LANCZOS)
        image.info.clear()
        return jpeg(image, 85)


def _directory(tiff, order, at):
    """(the tags of a TIFF directory, where the next one is)."""
    count = struct.unpack_from(order + 'H', tiff, at)[0]
    tags = {}
    for number in range(min(count, 200)):
        tag, kind, _, value = struct.unpack_from(order + 'HHI4s', tiff, at + 2 + 12 * number)
        tags[tag] = struct.unpack(order + 'H', value[:2])[0] if kind == 3 else struct.unpack(order + 'I', value)[0]
    return tags, struct.unpack_from(order + 'I', tiff, at + 2 + 12 * count)[0]


def small_inside(head):
    """The small picture in the first bytes of a JPEG, upright, as a JPEG; None when there is none. `head` may end in the
    middle of the file, and may be anything at all."""
    try:
        if head[:2] != b'\xff\xd8':
            return None
        at = 2
        while at + 4 <= len(head) and head[at] == 0xFF and head[at + 1] not in (0xDA, 0xD9):
            length = struct.unpack_from('>H', head, at + 2)[0]
            if head[at + 1] == 0xE1 and head[at + 4:at + 10] == b'Exif\0\0':
                tiff = head[at + 10:at + 2 + length]
                order = {b'II': '<', b'MM': '>'}.get(bytes(tiff[:2]))
                if order is None:
                    return None
                first, then = _directory(tiff, order, struct.unpack_from(order + 'I', tiff, 4)[0])
                if not then:
                    return None
                second, _ = _directory(tiff, order, then)
                start, size = second.get(0x0201), second.get(0x0202)
                picture = bytes(tiff[start:start + size]) if start and size else b''
                if len(picture) != size or picture[:2] != b'\xff\xd8':
                    return None
                return _upright(picture, first.get(0x0112, 1))
            at += 2 + length
    except (struct.error, IndexError, TypeError):
        pass
    return None


def _upright(picture, way):
    """A camera writes its small picture the way its sensor lay, as the large one, and says so once for both."""
    from PIL import Image
    turn = {3: Image.Transpose.ROTATE_180, 6: Image.Transpose.ROTATE_270, 8: Image.Transpose.ROTATE_90}.get(way)
    if turn is None:
        return picture
    try:
        with Image.open(io.BytesIO(picture)) as source:
            return jpeg(source.convert('RGB').transpose(turn), 80)
    except Exception:  # noqa: BLE001 - a small picture that is none
        return None
