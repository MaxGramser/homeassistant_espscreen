"""A board of your own (docs/OWN_BOARDS.md): check it, and write a screen's YAML to try it with.

    python3 tools/own_board.py check FOLDER             # what is wrong with it, or what Tessera makes of it
    python3 tools/own_board.py try FOLDER OUT [--ref R]  # OUT/test.yaml, for `esphome run`: the board with Tessera on it
    python3 tools/own_board.py pack FOLDER              # FOLDER as a zip to send to someone, checked first
    python3 tools/own_board.py photo FOLDER PICTURE     # a photo as FOLDER/photo.jpg, without where it was taken
    python3 tools/own_board.py share FOLDER OUT --github NAME  # what goes on GitHub, and the file that lists it for everyone
    python3 tools/own_board.py shape FOLDER             # the same as `check`, as JSON for the app (own_boards.py)
    python3 tools/own_board.py listing FOLDER           # whether everyone may find it on the Boards page, as JSON
                                                        # (tools/build_boards.py of the tessera-plugins repository)

FOLDER holds `tessera-board.yaml` and the board file it names. The same rules hold here, in the app and in the helper
package someone downloads from it (tools/generate_board_kit.py): screen_manager/app/board_file.py. This file adds what
needs Tessera's own parts beside it: whether every include exists, and the glass, the grid and the letters that follow.
Needs PyYAML, jinja2 and Pillow, which ESPHome's own Python has.
"""
import argparse
import json
import re
import sys
import zipfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
sys.path.append(str(HERE.parent / 'screen_manager/app'))
import board_file  # noqa: E402
import generate_board_shapes  # noqa: E402
import profiles  # noqa: E402

BoardError = board_file.BoardError
ABOUT = ('id', 'maker', 'version', 'works', 'does_not_work', 'not_tested')


def read(folder):
    """(description, the board file's text) of a folder, both checked."""
    folder = Path(folder)
    texts = []
    for name in (board_file.DESCRIPTION, None):
        path = folder / (name or board['file'])
        if not path.is_file():
            raise BoardError(f'{path.name} is missing')
        if path.stat().st_size > board_file.FILE_MAX:
            raise BoardError(f'{path.name} is larger than {board_file.FILE_MAX // 1024} KB')
        texts.append(path.read_text(encoding='utf-8'))
        if name:
            board = board_file.description(texts[0])
    return board, texts[1]


def most(key):
    """The most of something any board of Tessera takes: the editor and its preview are built for that many."""
    return max(int(profiles.substitutions_of(path).get(key, 0)) for path in profiles.BOARDS.values())


def shape(folder):
    """What the app keeps of a board: the shape every board has (boards.json), and what its maker says of it."""
    board, text = read(folder)
    data = board_file.check(text)
    for name, part in board_file.parts(data).items():
        # A part chosen by a substitution: any file it may name, the board's own value is resolved below.
        if not list((profiles.ROOT / 'packages').glob(re.sub(r'\$\{\w+\}', '*', part))):
            raise BoardError(f'packages: {name} includes {part}, which Tessera does not have')
    ceilings = {key: most(key) for key in ('SCREEN_MAX_TILES', 'SCREEN_MAX_PAGES', 'SCREEN_MAX_BAR_ITEMS')}
    key = board['key']
    profiles.add_board(key, Path(folder) / board['file'], {
        'name': board['name'], 'model': board['model'], 'status': 'experimental', 'choices': board['choices']})
    try:
        for path in profiles.chain(profiles.BOARDS[key]):
            if not path.is_file():
                raise BoardError(f'{path.name} is not one of Tessera\'s parts')
        found = generate_board_shapes.shape_of(key)
        values = profiles.board_values(key)
    except BoardError:
        raise
    except KeyError as error:
        raise BoardError(f'the board file lacks {error.args[0]}') from None
    except SystemExit as error:   # a rule of boards.yaml, which reads as one of the description's here
        raise BoardError(str(error).replace('boards.yaml', board_file.DESCRIPTION)) from None
    except Exception as error:  # noqa: BLE001 - a size that is no number, an expression that does not work out
        raise BoardError(f'its sizes do not work out: {error}') from None
    for name, limit in ceilings.items():
        if int(values[name]) > limit:
            raise BoardError(f'substitutions: {name} is at most {limit}')
    if not (160 <= found['width'] <= 2560 and 160 <= found['height'] <= 2560 and 60 <= found['dpi'] <= 500):
        raise BoardError(f'its glass reads as {found["width"]} x {found["height"]} at {found["dpi"]} dpi, which cannot be right')
    found['catalog'].update(order=len(profiles.CATALOG), recommended=False)
    found['own'] = {name: board[name] for name in ABOUT}
    return found


# ----- For the Boards page (docs/OWN_BOARDS.md, "On the Boards page")

PHOTOS = ('photo.jpg', 'photo.png')
PHOTO_MAX, PHOTO_SIDE = 2 * 1024 * 1024, (640, 4000)
CHANGELOG = 'CHANGELOG.md'
HEADING = re.compile(r'(?m)^## \[?v?(\d+(?:\.\d+){0,2})\b')
PLACE = 0x8825   # the part of a photo's EXIF that says where it was taken
# What the description to start from says (board_helper/my-board/).
UNFILLED = {'id': 'my-board', 'name': 'Brand', 'model': 'What is printed on the board', 'maker': 'Your name or nickname'}


def photo_of(folder):
    """The name of the board's photo, checked: a person must see what they are about to build for."""
    from PIL import Image
    found = [name for name in PHOTOS if (folder / name).is_file()]
    if len(found) != 1:
        raise BoardError('a board on the Boards page has one photo of the real board with Tessera on it, photo.jpg or photo.png')
    path = folder / found[0]
    if path.stat().st_size > PHOTO_MAX:
        raise BoardError(f'{found[0]} is larger than {PHOTO_MAX // 1024 // 1024} MB')
    try:
        with Image.open(path) as picture:
            (width, height), kind, place = picture.size, picture.format, picture.getexif().get_ifd(PLACE)
    except (OSError, ValueError, SyntaxError, Image.DecompressionBombError):
        raise BoardError(f'{found[0]} is no picture') from None
    if kind != {'photo.jpg': 'JPEG', 'photo.png': 'PNG'}[found[0]]:
        raise BoardError(f'{found[0]} is a {kind} inside')
    if width < height or not all(PHOTO_SIDE[0] * least <= side <= PHOTO_SIDE[1] for side, least in ((width, 1), (height, 0.5))):
        raise BoardError(f'{found[0]} is {width} x {height}; it lies down, from {PHOTO_SIDE[0]} to {PHOTO_SIDE[1]} pixels wide')
    if place:
        raise BoardError(f'{found[0]} says where it was taken; `own_board.py photo` leaves that out')
    return found[0]


def changes_of(folder, version):
    """CHANGELOG.md, its newest heading being this version: what people read before they update their screen."""
    path = folder / CHANGELOG
    if not path.is_file() or path.stat().st_size > board_file.FILE_MAX:
        raise BoardError(f'{CHANGELOG} is there, with what changed in each version')
    text = path.read_text(encoding='utf-8')
    first = HEADING.search(text)
    if not first or first[1] != version:
        raise BoardError(f'{CHANGELOG} begins with "## {version}", the version of {board_file.DESCRIPTION}')
    if not HEADING.split(text)[2].strip():
        raise BoardError(f'{CHANGELOG} says nothing under {version}')
    return text


def listing(folder):
    """What the Boards page shows of a board: its shape, its photo and its changes. BoardError when it may not stand there."""
    folder = Path(folder)
    for path in folder.iterdir():
        if path.is_symlink():
            raise BoardError(f'{path.name} is a symbolic link')
    found, (board, _) = shape(folder), read(folder)
    for key, words in UNFILLED.items():
        if board[key] == words:
            raise BoardError(f'{board_file.DESCRIPTION}: {key} is still the example\'s')
    if not board['works']:
        raise BoardError(f'{board_file.DESCRIPTION}: works is empty; a board on the Boards page was seen working')
    return {'shape': found, 'photo': photo_of(folder), 'changelog': changes_of(folder, board['version'])}


def photo(folder, picture):
    """A photo from a phone as the Boards page takes it: upright, at most 1600 pixels wide, with nothing of the phone in it."""
    from PIL import Image, ImageOps
    with Image.open(picture) as found:
        upright = ImageOps.exif_transpose(found).convert('RGB')
    upright.thumbnail((1600, 1600))
    clean = Image.new('RGB', upright.size)
    clean.paste(upright)
    clean.save(Path(folder) / 'photo.jpg', quality=86, optimize=True)
    (Path(folder) / 'photo.png').unlink(missing_ok=True)
    print(f'wrote {Path(folder) / photo_of(Path(folder))}, {clean.width} x {clean.height}')


README = '''# {name} {model}, for Tessera

![The board with Tessera on it]({photo})

A board for [Tessera](https://github.com/MaxGramser/homeassistant_espscreen), touch screens for Home Assistant.
Made and kept up by {maker}. Tessera has not tested it.

**Use it:** in Tessera, open Plugins, then Boards, and choose this board. Or add this page's link under New screen >
I have another screen > Add a board with a link or a folder.

What works, what doesn't and what nobody has tried is in [{description}]({description}); what changed is in
[CHANGELOG.md](CHANGELOG.md). Something wrong with this board? Open an issue here.
'''


def share(folder, out, owner):
    """OUT/tessera-board-<id>/, the maker's own repository, and OUT/boards/<id>.yaml, the one file that lists it. Run again
    for a new version: the repository keeps its Git folder and its own README."""
    if not re.fullmatch(r'[A-Za-z0-9](?:-?[A-Za-z0-9]){0,38}', owner or ''):
        raise BoardError('--github is your name on GitHub')
    found, folder = listing(folder), Path(folder)
    board, _ = read(folder)
    name = f'tessera-board-{board["id"]}'
    place = Path(out) / name
    place.mkdir(parents=True, exist_ok=True)
    for old in PHOTOS:
        (place / old).unlink(missing_ok=True)
    for file in (board_file.DESCRIPTION, board['file'], found['photo'], CHANGELOG):
        (place / file).write_bytes((folder / file).read_bytes())
    if not (place / 'README.md').is_file():
        (place / 'README.md').write_text(README.format(photo=found['photo'], description=board_file.DESCRIPTION, **{
            key: board[key] for key in ('name', 'model', 'maker')}), encoding='utf-8')
    entry = Path(out) / 'boards' / f'{board["id"]}.yaml'
    entry.parent.mkdir(exist_ok=True)
    entry.write_text(f'repo: https://github.com/{owner}/{name}\npath: .\nmaintainer: {owner}\n', encoding='utf-8')
    said(found['shape'])
    print(f'wrote {place}, for a repository of your own: publish it with a release v{board["version"]}')
    print(f'wrote {entry}, for one pull request to the tessera-plugins repository')


TRY = '''# Written by tools/own_board.py try: your board with Tessera on it. Put your Wi-Fi in secrets.yaml beside it
# (wifi_ssid, wifi_password), then: esphome run test.yaml
substitutions:
  DEVICE_NAME: "board-test"
  DEVICE_FRIENDLY_NAME: "Board test"
  BOARD_ID: "{key}"
  GITHUB_REF: "{ref}"

esphome:
  name: "board-test"
  friendly_name: "Board test"

packages:
  display:
    url: {repo}
    ref: {ref}
    files: [{entry}]
    refresh: 0s
  board: !include board.yaml

wifi:
  ssid: !secret wifi_ssid
  password: !secret wifi_password
  power_save_mode: none
'''
REPO = 'https://github.com/MaxGramser/homeassistant_espscreen'


def attempt(folder, out, ref):
    found = shape(folder)
    _, text = read(folder)
    out = Path(out)
    out.mkdir(parents=True, exist_ok=True)
    # No hotspot here: a first try is on a cable, and ESPHome wants a captive portal with it.
    (out / 'board.yaml').write_text(board_file.for_screen(text, REPO, hotspot=False), encoding='utf-8')
    (out / 'test.yaml').write_text(TRY.format(key=found['board'], ref=ref, repo=REPO, entry=board_file.ENTRY), encoding='utf-8')
    print(f'wrote {out / "test.yaml"}')


def pack(folder):
    """Only what Tessera reads, and the maker's own words: nothing else in the folder leaves this computer."""
    found, folder = shape(folder), Path(folder)
    board, _ = read(folder)
    name = f'{board["id"]}-{board["version"]}'
    with zipfile.ZipFile(f'{name}.zip', 'w', zipfile.ZIP_DEFLATED) as out:
        for file in (board_file.DESCRIPTION, board['file'], 'README.md'):
            if (folder / file).is_file():
                out.write(folder / file, f'{board["id"]}/{file}')
    said(found)
    print(f'wrote {name}.zip')


def said(found):
    side = found['orientations']['landscape']
    print(f'{found["catalog"]["name"]} {found["catalog"]["model"]}: {found["chip"]}, {side["width"]} x {side["height"]}, '
          f'{found["catalog"]["inch"]} inch at {found["dpi"]} dpi, {side["columns"]} x {side["rows"]} tiles a page, '
          f'touch {found["catalog"]["touch"] or "none"}.')
    for key, title in (('works', 'Works'), ('does_not_work', "Doesn't work"), ('not_tested', 'Not tested yet')):
        print(f'{title}: ' + ('; '.join(found['own'][key]) or '-'))
    print('Tessera can read this board.')


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('what', choices=('check', 'try', 'pack', 'photo', 'share', 'shape', 'listing'))
    parser.add_argument('folder')
    parser.add_argument('out', nargs='?')
    parser.add_argument('--ref', default='main', help='the branch or release of Tessera to build from')
    parser.add_argument('--github', help='share: your name on GitHub')
    args = parser.parse_args()
    if args.what in ('try', 'photo', 'share') and not args.out:
        parser.error(f'{args.what} needs a second path (see --help)')
    try:
        if args.what == 'try':
            attempt(args.folder, args.out, args.ref)
        elif args.what == 'photo':
            photo(args.folder, args.out)
        elif args.what == 'share':
            share(args.folder, args.out, args.github)
        elif args.what == 'listing':
            print(json.dumps(listing(args.folder)))
        elif args.what == 'pack':
            pack(args.folder)
        else:
            found = shape(args.folder)
            print(json.dumps(found)) if args.what == 'shape' else said(found)
    except (BoardError, OSError, UnicodeDecodeError) as error:
        # The app reads the last line; a person reads the same.
        print(str(error), file=sys.stderr)
        return 1
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
