"""A screen's passport (docs/PREBUILT.md): the block of a prebuilt firmware's flash image that makes it one particular
screen. components/smart_display/passport.h reads what this writes; tests/test_passport.py holds the two together.

Only an image for the cable gets one. The firmware itself has no code that writes the block."""
import base64
import hashlib
import struct
import zlib

ADDRESS = 0xC000
SIZE = 4096
MAGIC = b'TESSPAS1'
HEAD = len(MAGIC) + 8
TABLE = 0x8000   # ESP-IDF's partition table: 32 bytes an entry, the magic AA 50 first
FIELDS = {'name': 1, 'friendly_name': 2, 'wifi_ssid': 3, 'wifi_password': 4, 'wifi_mark': 5, 'api_key': 6,
          'ota_password': 7, 'hotspot_ssid': 8, 'hotspot_password': 9, 'language': 10, 'upright': 11}


def wifi_mark(ssid, password):
    """The firmware's mark of the network a screen was given (components/smart_display/wifi_keep_hash.py), which a build
    of the screen's own YAML makes the same: a network entered on the hotspot's page then outlives the first update."""
    told = hashlib.sha256()
    for value in (ssid.encode(), password.encode()):
        told.update(len(value).to_bytes(2, 'big') + value)
    return int.from_bytes(told.digest()[:4], 'big')


def block(*, name, friendly_name, wifi_ssid, wifi_password, api_key, ota_password, hotspot_ssid, hotspot_password,
          language, upright=False):
    """The 4096 bytes for ADDRESS; ValueError for a value the firmware would refuse."""
    values = {'name': name.encode(), 'friendly_name': friendly_name.encode(), 'wifi_ssid': wifi_ssid.encode(),
              'wifi_password': wifi_password.encode(), 'wifi_mark': struct.pack('<I', wifi_mark(wifi_ssid, wifi_password)),
              'api_key': base64.b64decode(api_key, validate=True), 'ota_password': ota_password.encode(),
              'hotspot_ssid': hotspot_ssid.encode(), 'hotspot_password': hotspot_password.encode(),
              'language': language.encode(), 'upright': b'\x01' if upright else b'\x00'}
    limits = {'name': (1, 31), 'friendly_name': (1, 255), 'wifi_ssid': (1, 32), 'wifi_password': (0, 64), 'api_key': (32, 32),
              'ota_password': (1, 255), 'hotspot_ssid': (1, 32), 'hotspot_password': (8, 63), 'language': (1, 16)}
    for field, (least, most) in limits.items():
        if not least <= len(values[field]) <= most:
            raise ValueError(f'passport: {field} takes {least} to {most} bytes')
    fields = b''.join(bytes((number, len(values[field]))) + values[field] for field, number in FIELDS.items())
    return (MAGIC + struct.pack('<II', len(fields), zlib.crc32(fields)) + fields).ljust(SIZE, b'\xff')


def room(image):
    """ValueError unless a passport's place in this image is free: outside every partition, and still erased."""
    table = image[TABLE:TABLE + 0xC00]
    entries = [struct.unpack('<2sBBII', table[at:at + 12]) for at in range(0, len(table) - 31, 32) if table[at:at + 2] == b'\xaa\x50']
    if not entries:
        raise ValueError('passport: this is no flash image with a partition table')
    if any(start < ADDRESS + SIZE and ADDRESS < start + size for _, _, _, start, size in entries):
        raise ValueError('passport: a partition lies where the passport goes')
    if image[ADDRESS:ADDRESS + SIZE] != b'\xff' * SIZE:
        raise ValueError('passport: the image already has something where the passport goes')


def fill(image, passport):
    """The image with this passport in it; nothing else in it changes."""
    room(image)
    if len(passport) != SIZE:
        raise ValueError('passport: a block is 4096 bytes')
    return image[:ADDRESS] + passport + image[ADDRESS + SIZE:]
