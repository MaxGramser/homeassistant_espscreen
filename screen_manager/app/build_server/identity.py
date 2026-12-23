"""A key's fingerprint, as the person compares it on both sides, and the ESPHome a build asks for.
tests/test_build_server.py"""
import hashlib

# The seven emoji of a key's fingerprint, as Device Builder shows them (helpers/pin_emoji.py there, from Matrix's SAS
# emoji list): the person compares them on both sides, so the order is fixed.
SAS = (('\U0001f436', 'Dog'), ('\U0001f431', 'Cat'), ('\U0001f981', 'Lion'), ('\U0001f40e', 'Horse'),
       ('\U0001f984', 'Unicorn'), ('\U0001f437', 'Pig'), ('\U0001f418', 'Elephant'), ('\U0001f430', 'Rabbit'),
       ('\U0001f43c', 'Panda'), ('\U0001f413', 'Rooster'), ('\U0001f427', 'Penguin'), ('\U0001f422', 'Turtle'),
       ('\U0001f41f', 'Fish'), ('\U0001f419', 'Octopus'), ('\U0001f98b', 'Butterfly'), ('\U0001f337', 'Flower'),
       ('\U0001f333', 'Tree'), ('\U0001f335', 'Cactus'), ('\U0001f344', 'Mushroom'), ('\U0001f30f', 'Globe'),
       ('\U0001f319', 'Moon'), ('☁️', 'Cloud'), ('\U0001f525', 'Fire'), ('\U0001f34c', 'Banana'),
       ('\U0001f34e', 'Apple'), ('\U0001f353', 'Strawberry'), ('\U0001f33d', 'Corn'), ('\U0001f355', 'Pizza'),
       ('\U0001f382', 'Cake'), ('❤️', 'Heart'), ('\U0001f600', 'Smiley'), ('\U0001f916', 'Robot'),
       ('\U0001f3a9', 'Hat'), ('\U0001f453', 'Glasses'), ('\U0001f527', 'Wrench'), ('\U0001f385', 'Santa'),
       ('\U0001f44d', 'Thumbs up'), ('☂️', 'Umbrella'), ('⌛️', 'Hourglass'), ('⏰', 'Clock'),
       ('\U0001f381', 'Gift'), ('\U0001f4a1', 'Light bulb'), ('\U0001f4d5', 'Book'), ('✏️', 'Pencil'),
       ('\U0001f4ce', 'Paperclip'), ('✂️', 'Scissors'), ('\U0001f512', 'Lock'), ('\U0001f511', 'Key'),
       ('\U0001f528', 'Hammer'), ('☎️', 'Telephone'), ('\U0001f3c1', 'Flag'), ('\U0001f682', 'Train'),
       ('\U0001f6b2', 'Bicycle'), ('✈️', 'Aeroplane'), ('\U0001f680', 'Rocket'), ('\U0001f3c6', 'Trophy'),
       ('⚽️', 'Ball'), ('\U0001f3b8', 'Guitar'), ('\U0001f3ba', 'Trumpet'), ('\U0001f514', 'Bell'),
       ('⚓️', 'Anchor'), ('\U0001f3a7', 'Headphones'), ('\U0001f4c1', 'Folder'), ('\U0001f4cc', 'Pin'))


def fingerprint(pin):
    """The seven (emoji, name) of a key's pin (the hex SHA-256 of its public key): its first 42 bits, six at a time."""
    bits = int(pin[:11], 16)
    return [SAS[(bits >> (44 - 6 * (i + 1))) & 0x3F] for i in range(7)]


def pin_of(public):
    return hashlib.sha256(public).hexdigest()


def esphome_version():
    """The ESPHome this app builds with, which the server is asked to build with too; '' when it cannot tell."""
    try:
        from importlib.metadata import version
        return version('esphome')
    except Exception:  # noqa: BLE001 - a test without ESPHome; the server then builds with its own
        return ''
