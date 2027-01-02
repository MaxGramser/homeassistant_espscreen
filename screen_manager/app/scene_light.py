"""The light a scene gives, for its tile (docs/SCENES.md): a few colours and how much each counts.

Home Assistant keeps what a scene does to each lamp in the scene's own config, which its scene editor reads over REST
(config/scene/config/<id>); the scene's state says none of it. A scene of an integration (a Hue bridge's, for one) has no
such config and tells no colours: its tile is the standard one.

A house has a dozen lamps in a scene and a tile has room for a few colours, so lamps alike are put together and the
strongest five are kept. The screen makes a picture of them (scene_colours.h); it knows nothing of lamps.
"""
import colorsys
import math

DISPLAYS = ('disc', 'colours')
FEATURE = 'scene_colours'
# How long what a scene does is kept; Home Assistant says so at once when one is saved (the event scene_reloaded).
SECONDS = 1800
MOST = 5
# Two lamps are alike when their colours are this near each other (the distance in red, green and blue, of 441).
ALIKE = 46
# The deepest a lamp's colour is drawn, as on a light's Glow: pure red and blue are harsher on glass than on a wall.
DEEPEST = 0.88
# A lamp that is on without a colour: a plain bulb's warm light (theme::scene::LAMPLIGHT).
LAMPLIGHT = (255, 198, 112)


def _numbers(value, count):
    return isinstance(value, (list, tuple)) and len(value) == count and all(
        isinstance(v, (int, float)) and not isinstance(v, bool) and math.isfinite(v) for v in value)


def of_kelvin(kelvin):
    """The colour of a white of this temperature, as Home Assistant works it out (color_temperature_to_rgb)."""
    t = min(40000, max(1000, kelvin)) / 100
    red = 255 if t <= 66 else 329.698727446 * (t - 60) ** -0.1332047592
    green = 99.4708025861 * math.log(t) - 161.1195681661 if t <= 66 else 288.1221695283 * (t - 60) ** -0.0755148492
    blue = 255 if t >= 66 else 0 if t <= 19 else 138.5177312231 * math.log(t - 10) - 305.0447927307
    return tuple(min(255, max(0, v)) for v in (red, green, blue))


def of_xy(x, y):
    """The colour of a point of the CIE 1931 diagram at its brightest (Home Assistant's color_xy_brightness_to_RGB)."""
    y = y or 1e-11
    big_x, big_z = x / y, (1 - x - y) / y
    linear = (big_x * 1.656492 - 0.354851 - big_z * 0.255038, -big_x * 0.707196 + 1.655397 + big_z * 0.036152,
              big_x * 0.051713 - 0.121364 + big_z * 1.011530)
    parts = [max(0, 12.92 * v if v <= 0.0031308 else 1.055 * v ** (1 / 2.4) - 0.055) for v in linear]
    top = max(parts) or 1
    return tuple(255 * v / top for v in parts)


def colour(lamp):
    """What one lamp of a scene shines in, as red, green and blue of 255 at full strength."""
    kelvin = lamp.get('color_temp_kelvin')
    mired = lamp.get('color_temp')
    if _numbers(lamp.get('rgb_color'), 3):
        found = lamp['rgb_color']
    elif _numbers(lamp.get('hs_color'), 2):
        hue, saturation = lamp['hs_color']
        found = [255 * v for v in colorsys.hsv_to_rgb(hue % 360 / 360, min(100, max(0, saturation)) / 100, 1)]
    elif _numbers(lamp.get('xy_color'), 2):
        found = of_xy(*lamp['xy_color'])
    elif _numbers([kelvin], 1) and kelvin > 0:
        found = of_kelvin(kelvin)
    elif _numbers([mired], 1) and mired > 0:
        found = of_kelvin(1000000 / mired)
    else:
        found = LAMPLIGHT
    hue, saturation, _ = colorsys.rgb_to_hsv(*(min(255, max(0, v)) / 255 for v in found))
    return tuple(round(255 * v) for v in colorsys.hsv_to_rgb(hue, min(saturation, DEEPEST), 1))


def lamps(config):
    """[(colour, brightness of 1)] of the lamps a scene turns on."""
    entities = config.get('entities') if isinstance(config, dict) else None
    found = []
    for entity, lamp in (entities if isinstance(entities, dict) else {}).items():
        # Home Assistant takes a bare state for an entity as well as its attributes; YAML reads a bare `on` as true.
        lamp = lamp if isinstance(lamp, dict) else {'state': lamp}
        if not str(entity).startswith('light.') or lamp.get('state') not in ('on', True):
            continue
        brightness = lamp.get('brightness')
        brightness = min(255, max(0, brightness)) / 255 if _numbers([brightness], 1) else 1
        found.append((colour(lamp), brightness))
    return found


def light(config):
    """{'l': how much light it gives, 0 to 100, 'c': [colour, weight in hundredths, ...]} with the strongest first, or
    None for a scene without a lamp that is on."""
    groups = []
    for rgb, brightness in sorted(lamps(config), key=lambda lamp: -lamp[1]):
        for group in groups:
            if math.dist(group['rgb'], rgb) < ALIKE:
                group['n'] += 1
                group['sum'] += brightness
                break
        else:
            groups.append({'rgb': rgb, 'n': 1, 'sum': brightness, 'top': brightness})
    if not groups:
        return None
    for group in groups:
        # Bright lamps count for more than dim ones and many for more than one, both by their root: the eye sees it so,
        # and a single coloured lamp stays in the picture beside ten white ones.
        group['weight'] = math.sqrt((group['sum'] / group['n'] + group['top']) / 2) * math.sqrt(group['n'])
    kept = sorted(groups, key=lambda group: -group['weight'])[:MOST]
    level = math.sqrt(sum(group['sum'] for group in kept) / sum(group['n'] for group in kept))
    return {'l': round(100 * level),
            'c': [part for group in kept for part in ('%02X%02X%02X' % group['rgb'], max(1, round(100 * group['weight'])))]}
