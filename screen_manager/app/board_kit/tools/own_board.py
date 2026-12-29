"""A board of your own (docs/OWN_BOARDS.md): check it, and write a screen's YAML to try it with.

    python3 tools/own_board.py check FOLDER             # what is wrong with it, or what Tessera makes of it
    python3 tools/own_board.py try FOLDER OUT [--ref R]  # OUT/test.yaml, for `esphome run`: the board with Tessera on it
    python3 tools/own_board.py pack FOLDER              # FOLDER as a zip to send to someone, checked first
    python3 tools/own_board.py shape FOLDER             # the same as `check`, as JSON for the app (own_boards.py)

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
    parser = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    parser.add_argument('what', choices=('check', 'try', 'pack', 'shape'))
    parser.add_argument('folder')
    parser.add_argument('out', nargs='?')
    parser.add_argument('--ref', default='main', help='the branch or release of Tessera to build from')
    args = parser.parse_args()
    try:
        if args.what == 'try':
            if not args.out:
                parser.error('try needs a folder to write in')
            attempt(args.folder, args.out, args.ref)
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
