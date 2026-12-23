"""Hold what two builds of the firmware draw and do against each other, to the pixel.

A change of how the code is built, and not of what a screen shows, has to prove that nothing on the glass moved. The
firmware preview in Git (web/src/wasm) is the whole firmware's interface, built for every commit that touches it, so
any commit is a "before" without building anything:

    python tools/compare_glass.py                 the working copy's preview against origin/dev's
    python tools/compare_glass.py --base <commit> against another commit's
    python tools/compare_glass.py --quick         a few glasses instead of every board (a minute)
    python tools/compare_glass.py --out <folder>  pictures of what differs: before, after and where
    python tools/compare_glass.py --build <folder>  another build than the working copy's web/src/wasm
    python tools/compare_glass.py --held          one build, a quick finger against one that stays on every key

What is compared (web/wasm/glass_walk.mjs draws and presses it, in both builds):

- every card of the layout audit (tests/test_layout_audit.py: each type with each face and control set in every size, with
  a short and a long name) on every board, lying down and standing up, light and dark, and on paper in its inks;
- on a handful of glasses the cards a tile opens, in the states that make them differ (CARDS below), and every key and
  slider on the tile, on the card and on what the card opens: how it looks under the finger, what stands on the glass
  after it, and which actions went to Home Assistant. What a card asks the app (a history, a folder of music, a picture)
  is answered.

Build the preview first (sh web/wasm/build.sh). Exits non-zero when anything differs. A difference that is meant is
looked at in the pictures and named in the commit.
"""
import argparse
from collections import Counter
from concurrent.futures import ThreadPoolExecutor
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tests'))
import test_layout_audit as audit  # noqa: E402

WASM = 'web/src/wasm'
WALK = ROOT / 'web/wasm/glass_walk.mjs'
# The glasses whose cards are walked with a finger: a small one of the lite firmware, a square one, a wide one with a page
# beside its cards, a large one, and paper.
WALKED = ('cyd-landscape', 'cyd-portrait', 'guition-landscape', 'jc4880p443-portrait', 'jc8012p4a1-landscape', 'reterminalsticky-landscape')
QUICK = (*WALKED, 'crowpanel101-portrait', 'jc4880p443-landscape', 'jc8012p4a1-portrait-6x8', 'reterminald1001-landscape')
# How far a finger goes into a card: a key of the card, and a key of what that one opened.
DEPTH = 2


def tile(entity, state, a=None, o=None, x=None, name=None):
    out = {'entity': entity, 'name': name or entity.split('.')[1].replace('_', ' ').capitalize(), 'state': state, 'slot': 0,
           'o': o or {}, 'a': a or {}}
    return {**out, 'x': x} if x else out


def cards():
    """The tiles whose cards are walked: {name: tile}. Each stands for a form of its card that no other has."""
    lamp = {'brightness': 128, 'color_temp_kelvin': 3000, 'min_color_temp_kelvin': 2000, 'max_color_temp_kelvin': 6500}
    lamps = [{'e': 'light.pendant', 'n': 'Pendant', 's': 1, 'd': 1, 'b': 50}, {'e': 'light.spots', 'n': 'Spots', 's': 0, 'd': 1}]
    library = json.loads((ROOT / 'tests/fixtures/media-library.json').read_text())
    many = [f'Choice number {i}' for i in range(1, 17)]
    air = {'hvac_modes': ['off', 'cool', 'heat', 'heat_cool', 'dry', 'fan_only'], 'temperature': 21, 'current_temperature': 19.5,
           'min_temp': 7, 'max_temp': 35, 'target_temp_step': 0.5}
    fans = {'fan_modes': ['auto', 'low', 'high'], 'fan_mode': 'auto', 'swing_modes': ['off', 'on'], 'swing_mode': 'off'}
    song = {'media_title': 'Woman at the Loom', 'media_artist': 'Nova Coast', 'volume_level': 0.4, 'is_volume_muted': False}
    rooms = [['kitchen', 'Kitchen', 'F0B7C', 0], ['living_room', 'Living room', 'F04B9', 0], ['hall', 'Hallway', 'F081A', 0],
             ['bedroom', 'Bedroom', 'F02E3', 0]]
    robot = {'bat': 76, 'vc': {'map': {'e': 'image.robot_home', 'm': '2026-09-15T08:00:00+00:00'}, 'rooms': rooms,
                               'rt': [['script.morning', 'Morning round'], ['script.night', 'Night round']]}}
    whole = 4 | 8 | 16 | 32 | 512 | 4096 | 8192 | 16384
    alarm = {'code_format': 'number', 'code_arm_required': False, 'supported_features': 63}
    found = {
        'light dims': tile('light.desk', 'on', {'brightness': 170, 'color_mode': 'brightness', 'supported_color_modes': ['brightness']}),
        'light off': tile('light.desk', 'off', {'supported_color_modes': ['brightness']}),
        'light on or off': tile('light.desk', 'on', {'supported_color_modes': ['onoff'], 'color_mode': 'onoff'}),
        'light colour': tile('light.desk', 'on', {**lamp, 'color_mode': 'hs', 'hs_color': [30, 60], 'supported_color_modes': ['color_temp', 'hs']}),
        'light warmth': tile('light.desk', 'on', {**lamp, 'color_mode': 'color_temp', 'supported_color_modes': ['color_temp']}),
        'light effects': tile('light.desk', 'on', {**lamp, 'color_mode': 'hs', 'hs_color': [200, 80], 'supported_color_modes': ['hs'],
                                                   'supported_features': 4, 'effect': 'Rainbow'},
                              x={'effects': ['Rainbow', 'Fire', 'Colour loop', 'Aurora', 'Candle', 'Police', 'Ocean', 'Sunrise']}),
        'light group': tile('light.kitchen', 'on', {'brightness': 128, 'color_mode': 'brightness', 'supported_color_modes': ['brightness']}, x={'lamps': lamps}),
        'fan': tile('fan.ceiling', 'on', {'percentage': 60, 'percentage_step': 20, 'supported_features': 49}),
        'cover blind': tile('cover.blind', 'open', {'supported_features': 255, 'current_position': 60, 'current_tilt_position': 40, 'device_class': 'blind'}),
        'cover curtain': tile('cover.curtain', 'open', {'supported_features': 15, 'current_position': 35, 'device_class': 'curtain'}),
        'cover flat': tile('cover.shade', 'open', {'supported_features': 15, 'current_position': 80}, {'cover_look': 'flat'}),
        'cover tilt': tile('cover.slats', 'open', {'supported_features': 240, 'current_tilt_position': 50}, {'tilt_open': '50'}),
        'cover garage': tile('cover.garage', 'closed', {'supported_features': 3, 'device_class': 'garage'}),
        'cover group': tile('cover.all', 'open', {'supported_features': 15, 'current_position': 50},
                            x={'covers': [{'e': 'cover.left', 'n': 'Left', 'f': 15, 'p': 40, 's': 'open'}, {'e': 'cover.right', 'n': 'Right', 'f': 15, 'p': 60, 's': 'open'}]}),
        'climate rows': tile('climate.living', 'heat', {**air, **fans, 'supported_features': 425, 'hvac_action': 'heating'}),
        'climate many': tile('climate.living', 'cool', {**air, **fans, 'supported_features': 441, 'fan_modes': [str(i) for i in range(1, 9)], 'fan_mode': '7',
                                                        'preset_modes': ['none', 'eco', 'away', 'boost'], 'preset_mode': 'eco'}),
        'climate range': tile('climate.living', 'heat_cool', {**air, 'target_temp_low': 19, 'target_temp_high': 23, 'supported_features': 442}),
        'climate off': tile('climate.living', 'off', {**air, 'supported_features': 385}),
        'lock open': tile('lock.front', 'unlocked', {'supported_features': 1}),
        'lock jammed': tile('lock.front', 'jammed', {'supported_features': 1}),
        'lock code': tile('lock.front', 'locked', {'supported_features': 1, 'code_format': '^\\d{4}$'}),
        'media playing': tile('media_player.kitchen', 'playing', {**song, 'supported_features': 252349}, x={'dur': 200, 'pos': 60, 'at': 1789401800, 'sh': 0, 'rp': 'off'}),
        'media library': tile('media_player.kitchen', 'paused', {**song, 'supported_features': library['features']}, x=library['x']),
        'media cover': tile('media_player.kitchen', 'playing', {**song, 'supported_features': 252349}, x={'pic': 'picture1', 'dur': 200, 'pos': 60, 'at': 1789401800}),
        'camera': tile('camera.door', 'idle', {'supported_features': 2}, {'display': 'picture'}),
        'media off': tile('media_player.kitchen', 'off', {'supported_features': 252349 | 128 | 256}),
        'vacuum plain': tile('vacuum.robot', 'cleaning', {'battery_level': 80, 'fan_speed': 'balanced', 'fan_speed_list': ['quiet', 'balanced', 'turbo'], 'supported_features': 14204}),
        'vacuum rooms': tile('vacuum.robot', 'docked', {'supported_features': whole, 'fan_speed': 'balanced', 'fan_speed_list': ['quiet', 'balanced', 'turbo']}, x=robot),
        'vacuum many rooms': tile('vacuum.robot', 'docked', {'supported_features': whole}, x={**robot, 'vc': {**robot['vc'], 'rooms': [
            [f'room_{i}', f'Room {i}', 'F04B9', 0] for i in range(1, 25)]}}),
        'vacuum tile rooms': tile('vacuum.robot', 'docked', {'supported_features': whole}, {'size': 'square', 'controls': 'rooms'}, robot),
        'alarm away': tile('alarm_control_panel.house', 'armed_away', alarm),
        'alarm free': tile('alarm_control_panel.house', 'disarmed', {**alarm, 'code_arm_required': True}),
        'alarm off': tile('alarm_control_panel.house', 'triggered', alarm),
        'alarm plain': tile('alarm_control_panel.house', 'disarmed', {'supported_features': 3}),
        'select many': tile('select.scene', many[2], {'options': many}),
        'remote activities': tile('remote.tv', 'on', {'supported_features': 4, 'current_activity': 'Watch TV', 'activity_list': ['Watch TV', 'Music', 'Games']}),
        'remote keys': tile('remote.box', 'on', x={'keys': ['up', 'down', 'left', 'right', 'select', 'menu', 'home', 'top_menu', 'volume_up', 'volume_down', '']}),
        'timer idle': tile('timer.eggs', 'idle', {'duration': '0:05:00'}),
        'timer paused': tile('timer.eggs', 'paused', {'duration': '0:05:00', 'remaining': '0:03:10'}),
        'script ran': tile('script.bed', 'off', x={'last': 1789394640}),
        'switch history': tile('switch.kettle', 'on', o={'tap': 'detail'}),
        'number bar': tile('number.target', '5', {'min': 0, 'max': 10, 'step': 1}, {'size': 'wide', 'controls': 'slider'}),
        'number keys': tile('number.target', '5', {'min': 0, 'max': 10, 'step': 1}, {'size': 'wide', 'controls': 'stepper'}),
        'weather hours': tile('weather.home', 'rainy', {'temperature': 18, 'temperature_unit': '°C', 'humidity': 88, 'supported_features': 3},
                              {'display': 'hourly', 'size': 'wide'},
                              {'days': [{'d': d, 'c': 'rainy', 'h': 24, 'l': 14, 'r': 9.9} for d in ('Fri', 'Sat', 'Sun', 'Mon', 'Tue')],
                               'hours': [{'t': f'{h}:00', 'c': 'cloudy', 'h': 17, 'r': 0.4} for h in range(18, 24)]}),
    }
    for sort in ('heat', 'solar'):
        found[f'button {sort}'] = tile('screen.button', 'ok', o={'icon': 'F0425'}, name=sort.capitalize())
    return found


def gone(message):
    """The same tile while Home Assistant does not hear its device."""
    return {**message, 'state': 'unavailable'}


def screens(quick):
    """The list the walk draws: every glass with its layouts, light and dark."""
    out = []
    for screen in audit.boards():
        if quick and screen['key'] not in QUICK:
            continue
        inks = json.loads((ROOT / 'screen_manager/app/boards.json').read_text())[screen['board']].get('inks')
        layouts = audit.layouts(screen)
        shown = [(key, True) for key in (False, True)]
        for dark, _ in shown:
            name = f"{screen['key']}, {'dark' if dark else 'light'}"
            base = {**{k: screen[k] for k in ('width', 'height', 'dpi', 'columns', 'rows', 'board', 'pictures')}, 'dark': dark, **({'inks': inks} if inks else {})}
            out.append({**base, 'key': name, 'layouts': layouts})
            if screen['key'] not in WALKED or (dark and screen['key'] != 'guition-landscape'):
                continue
            # A fresh screen for the walk, so a card is never looked at through what the pages before it left behind.
            walked = [{'key': key, 'tiles': [message], 'walk': DEPTH} for key, message in cards().items()]
            walked += [{'key': f'{key}, unavailable', 'tiles': [gone(message)], 'walk': 1} for key, message in cards().items()]
            singles = [layout for layout in layouts if layout['key'].endswith((' single short', ' full short'))]
            walked += [{**layout, 'walk': DEPTH if layout['key'].endswith('single short') else 1} for layout in singles]
            for part in range(4):
                out.append({**base, 'key': f'{name}, by finger', 'layouts': walked[part::4]})
    return out


def baseline(commit, folder):
    """The preview of a commit, as Git has it."""
    names = subprocess.run(['git', 'ls-tree', '-r', '--name-only', commit, WASM], cwd=ROOT, check=True, capture_output=True, text=True).stdout.split()
    for name in names:
        path = folder / Path(name).relative_to(WASM)
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(subprocess.run(['git', 'show', f'{commit}:{name}'], cwd=ROOT, check=True, capture_output=True).stdout)
    return folder


def node(*args, finger=None):
    done = subprocess.run(['node', str(WALK), *map(str, args)], capture_output=True, text=True, cwd=ROOT, env={**os.environ, **(finger or {})})
    if done.returncode:
        raise SystemExit(done.stderr[-3000:])
    return done.stdout


def uncounted(line):
    """A moment without the numbers that only count what went before it: one slow press that opens a card where a quick
    one sent an action shifts them for every moment after. A session and its revision number the pages walked so far."""
    return re.sub(r'(\\"(?:session|rev)\\":\\")[0-9a-f]+', r'\g<1>0', re.sub(r'(\\"(?:call_id|view)\\":(?:\\")?)\d+', r'\g<1>0', line))


def pictures(work, builds, screen_list, keys, out, fingers):
    """Before, after and where they differ, of up to 60 moments, as PNGs."""
    from PIL import Image, ImageChops
    out.mkdir(parents=True, exist_ok=True)
    made = {}
    for label, build in builds.items():
        folder = work / f'pictures-{label}'
        folder.mkdir()
        node(build, screen_list, folder, *keys, finger=fingers.get(label))
        for info in folder.glob('*.json'):
            facts = json.loads(info.read_text())
            pixels = info.with_suffix('.raw').read_bytes()
            made.setdefault(facts['key'], {})[label] = Image.frombytes('RGBA', (facts['width'], facts['height']), pixels).convert('RGB')
    for index, key in enumerate(keys):
        both = made.get(key, {})
        if len(both) < 2:
            continue
        before, after = both['before'], both['after']
        where = ImageChops.difference(before, after).convert('L').point(lambda v: 255 if v else 0)
        sheet = Image.new('RGB', (before.width * 3 + 20, before.height), 'white')
        for column, picture in enumerate((before, after, where.convert('RGB'))):
            sheet.paste(picture, (column * (before.width + 10), 0))
        sheet.save(out / f'{index:02d}.png')
        print(f'  {out / f"{index:02d}.png"}: {key}, {where.getbbox()}')


def main():
    options = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    options.add_argument('--base', default='origin/dev', help='a commit, or the folder of a build of your own')
    options.add_argument('--quick', action='store_true')
    options.add_argument('--only', help='only the layouts whose name holds this text')
    options.add_argument('--out', type=Path)
    options.add_argument('--build', type=Path, default=ROOT / WASM, help='the folder of the build to hold against the base')
    options.add_argument('--jobs', type=int, default=max(2, (os.cpu_count() or 4) - 2))
    options.add_argument('--held', type=int, nargs='?', const=700, metavar='MS',
                         help='hold a quick finger against one that stays this long on every key, in the one build')
    options.add_argument('--list', type=int, default=60, help='how many of the moments that differ are named')
    chosen = options.parse_args()
    fingers = {'before': {'WALK_STAY': str(chosen.held)}, 'after': {'WALK_STAY': str(chosen.held), 'WALK_HELD': '1'}} if chosen.held else {}
    with tempfile.TemporaryDirectory() as temporary:
        work = Path(temporary)
        builds = {'before': chosen.build.resolve(), 'after': chosen.build.resolve()} if chosen.held else \
            {'before': Path(chosen.base).resolve() if Path(chosen.base).is_dir() else baseline(chosen.base, work / 'before'), 'after': chosen.build.resolve()}
        wanted = screens(chosen.quick)
        if chosen.only:
            for screen in wanted:
                screen['layouts'] = [layout for layout in screen['layouts'] if chosen.only in layout['key']]
        wanted = [screen for screen in wanted if screen['layouts']]
        lists = []
        for index, screen in enumerate(wanted):
            path = work / f'{index}.json'
            path.write_text(json.dumps([screen]))
            lists.append(path)
        with ThreadPoolExecutor(chosen.jobs) as pool:
            jobs = {(label, path): pool.submit(node, build, path, finger=fingers.get(label)) for path in lists for label, build in builds.items()}
            try:
                answers = {key: [json.loads(uncounted(line)) for line in job.result().splitlines()] for key, job in jobs.items()}
            except SystemExit:
                pool.shutdown(cancel_futures=True)  # the first that fails says why; the rest would say the same
                raise
        moments, refused, different = 0, 0, []
        for path in lists:
            before = {record['key']: record for record in answers['before', path]}
            after = {record['key']: record for record in answers['after', path]}
            moments += len(before)
            refused += sum('error' in record for record in before.values())
            for key in list(before) + [key for key in after if key not in before]:
                if chosen.held and key.endswith(' pressed'):
                    continue  # a press looks the same however long it will last
                if before.get(key) != after.get(key):
                    different.append((path, key, before.get(key), after.get(key)))
        held = sum(key.endswith(' pressed') for _, key, _, _ in different)
        print(f'{moments} moments on {len(wanted)} glasses, {refused} refused in both, {len(different)} differ, {held} of those with a finger on a key')
        def kind(before, after):
            if not before or not after or 'error' in before or 'error' in after:
                return 'only one has it'
            return 'pixels' if before.get('glass') != after.get('glass') else 'actions'
        # Every picture that differs, with how often and in what: the moments below are only the first of them.
        for (what, picture), count in Counter((kind(before, after), key.split(' | ')[-1].split(':')[0])
                                              for _, key, before, after in different).most_common():
            print(f'  {count:5} {picture}: {what}')
        for path, key, before, after in different[:chosen.list]:
            what = 'only one build has it' if not before or not after else 'pixels' if before.get('glass') != after.get('glass') else \
                f"actions {before.get('actions')} -> {after.get('actions')}" if 'error' not in before and 'error' not in after else f'{before} -> {after}'
            print(f'  {key}: {what}')
        if different and chosen.out:
            # One of each picture, on a glass that is lit and on paper: the first moment of it that differs.
            shown, seen = {}, set()
            for path, key, before, after in different:
                one = ('paper' if 'reterminal' in key else 'lit', key.split(' | ')[-1].split(':')[0])
                if kind(before, after) == 'pixels' and one not in seen:
                    seen.add(one)
                    shown.setdefault(path, []).append(key)
            for index, (path, keys) in enumerate(shown.items()):
                folder = work / f'made-{index}'
                folder.mkdir()
                pictures(folder, builds, path, keys, chosen.out / f'{index:02d}', fingers)
        return 1 if different else 0


if __name__ == '__main__':
    sys.exit(main())
