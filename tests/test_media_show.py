"""A media player that takes the page over (docs/MEDIA_SHOW.md): when the app says so, what of it is kept, what the line
under a title says, and how its cover is painted. Where its parts go on a glass is tests/test_media_show.cpp, which this
file runs."""
import colorsys
import io
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from types import SimpleNamespace

from PIL import Image

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'screen_manager/app'))
import picture_paint  # noqa: E402
import picture_question as pq  # noqa: E402
from core import Grid, media_extras, PreviewFeatures, screen_options, validate_layout  # noqa: E402
from manager.tile_message import TileMessage  # noqa: E402

SPEAKER = 'media_player.office'
SAID = ('media_takeover', 'takeover')


def kept(options, entity=SPEAKER):
    layout = {'title': 'x', 'tiles': [{'entity': entity, 'name': '', 'slot': 0, 'options': options}]}
    return validate_layout(layout)['tiles'][0].get('options', {})


def said(options, grid=None, features=SAID, entity=SPEAKER):
    """What the message of a tile tells its screen of its size and of taking the page over."""
    states = {entity: {'entity_id': entity, 'state': 'playing', 'attributes': {'supported_features': 21437}}}
    manager = SimpleNamespace(ha=SimpleNamespace(states=states), registry_index=dict, device_entries=lambda entity: [])
    tile = {'entity': entity, 'name': '', 'slot': 0, 'options': options}
    message = TileMessage(manager, 0, tile, features=features, grid=grid)
    message.message = {'o': screen_options(tile, states[entity]['attributes'], 'playing')}
    message.takeover()
    options = message.message.get('o', {})
    return options.get('size', 'single'), options.get('takeover', False)


class WholePage(unittest.TestCase):
    def test_full_or_on_every_cell_is_the_whole_page(self):
        self.assertEqual(said({'size': 'full'}, Grid(2, 3)), ('full', True))
        self.assertEqual(said({'size': 'square'}, Grid(2, 2)), ('full', True))
        self.assertFalse(said({'size': 'square'}, Grid(2, 3))[1])
        self.assertFalse(said({'size': 'wide'}, Grid(2, 2))[1])

    def test_a_screen_that_does_not_draw_it_gets_the_tile_as_it_was(self):
        self.assertEqual(said({'size': 'square'}, Grid(2, 2), features=('takeover',)), ('square', False))
        self.assertFalse(said({'size': 'full'}, Grid(2, 3), features=None)[1])
        self.assertFalse(said({'size': 'full'}, Grid(2, 3), PreviewFeatures('cyd'))[1])
        self.assertTrue(said({'size': 'full'}, Grid(2, 3), PreviewFeatures('sensecapd1'))[1])

    def test_it_can_be_switched_off(self):
        self.assertFalse(said({'size': 'full', 'takeover': False}, Grid(2, 3))[1])

    def test_no_other_tile_does(self):
        self.assertFalse(said({'size': 'full'}, Grid(2, 3), entity='light.desk')[1])


class Kept(unittest.TestCase):
    def test_only_a_no_on_a_whole_page_is_kept(self):
        self.assertEqual(kept({'size': 'full', 'takeover': False}), {'size': 'full', 'takeover': False})
        for options in ({'size': 'full', 'takeover': True}, {'size': 'wide', 'takeover': False}):
            self.assertNotIn('takeover', kept(options))
        self.assertNotIn('takeover', kept({'size': 'full', 'takeover': False}, entity='light.desk'))
        with self.assertRaises(ValueError):
            kept({'size': 'full', 'takeover': 'yes'})


class Words(unittest.TestCase):
    def by(self, **attrs):
        return (media_extras({f'media_{key}': value for key, value in attrs.items()}) or {}).get('artist')

    def test_an_episode_names_its_series(self):
        self.assertEqual(self.by(series_title='The Harbour', season='2', episode=4), 'The Harbour · S2 E4')
        self.assertEqual(self.by(series_title='The Harbour'), 'The Harbour')
        self.assertEqual(self.by(series_title='The Harbour', artist='Nova Coast'), 'Nova Coast')
        self.assertIsNone(self.by(season='2'))


def raw(image):
    out = io.BytesIO()
    image.save(out, 'PNG')
    return out.getvalue()


def painted(image, shade, size=(240, 240)):
    place = pq.Place(0, 0, *size, 0, shade)
    question = pq.Question(pq.Owner('tile', 0), (pq.Source('tile', '0'),), size, (place,), formats=('bmp24',))
    return Image.open(io.BytesIO(picture_paint.paint(question, (raw(image),)))).convert('RGB')


def tone(pixel):
    return sum(pixel) / 3


class Cover(unittest.TestCase):
    WHITE = Image.new('RGB', (300, 300), (250, 250, 250))
    RED = Image.new('RGB', (300, 300), (210, 30, 40))

    def test_it_goes_over_into_a_dark_that_words_read_on(self):
        for cover in (self.WHITE, self.RED):
            glass, side, foot = (painted(cover, shade) for shade in pq.SHOWS)
            for picture, end in ((glass, (120, 236)), (side, (238, 120)), (foot, (120, 238))):
                self.assertLess(tone(picture.getpixel(end)), 60)
            # And stays itself where nothing stands on it.
            for picture, start in ((glass, (120, 114)), (side, (60, 120)), (foot, (120, 114))):
                self.assertLess(abs(tone(picture.getpixel(start)) - tone(cover.getpixel((0, 0)))), 8)

    def test_white_words_read_at_the_head_and_the_foot_of_any_cover(self):
        # The bars are always white (module_takeover.h whiten): the lightest pixels behind them, against theme.h's ink of
        # the dark look and, for the artist's line, that ink a quarter into the ground (media_card_lvgl.h media_soft).
        ink = 0xDA
        noise = Image.effect_noise((600, 600), 90)
        stripes = Image.new('RGB', (600, 600), (12, 12, 20))
        for x in range(0, 600, 24):
            stripes.paste((255, 250, 180), (x, 0, x + 10, 600))
        covers = {'white': Image.new('RGB', (600, 600), (255, 255, 255)), 'noise': Image.merge('RGB', (noise, noise.rotate(90), noise.rotate(180))),
                  'stripes': stripes, 'dark': Image.new('RGB', (600, 600), (24, 20, 40)), 'yellow': Image.new('RGB', (600, 600), (255, 235, 0))}

        def contrast(picture, box, quiet=False):
            strip = picture.crop(box)
            ground = max(picture_paint._luminance(c) for _, c in strip.getcolors(strip.width * strip.height))
            return (picture_paint._luminance((round(ink * (0.75 if quiet else 1)),) * 3) + 0.05) / (ground + 0.05)
        for name, cover in covers.items():
            for shade, (w, h) in ((pq.SHOW_GLASS, (480, 480)), (pq.SHOW_SIDE, (480, 480)), (pq.SHOW_SIDE, (614, 600)), (pq.SHOW_FOOT, (480, 480))):
                picture = painted(cover, shade, (w, h))
                with self.subTest(name, shade=shade):
                    self.assertGreaterEqual(contrast(picture, (0, 0, w, round(h * 0.12))), 4.5)
                    if shade != pq.SHOW_FOOT:   # under that one the glass goes on in the plain dark
                        self.assertGreaterEqual(contrast(picture, (0, round(h * 0.89), w, h)), 4.5)
                    if shade == pq.SHOW_GLASS:  # the title, and the artist's quieter line under it
                        self.assertGreaterEqual(contrast(picture, (0, round(h * 0.76), w, h)), 4.5)
                        self.assertGreaterEqual(contrast(picture, (0, round(h * 0.83), w, h), quiet=True), 4.5)

    def test_the_head_goes_dark_without_an_edge_and_a_dark_cover_keeps_its_look(self):
        for shade in pq.SHOWS:
            picture = painted(Image.new('RGB', (600, 600), (255, 255, 255)), shade, (480, 480))
            down = [tone(picture.getpixel((60, y))) for y in range(0, 200)]
            self.assertLess(max(abs(b - a) for a, b in zip(down, down[1:])), 5)
            self.assertEqual(down, sorted(down))
        dark = painted(Image.new('RGB', (600, 600), (40, 30, 60)), pq.SHOW_GLASS, (480, 480))
        self.assertLess(abs(tone(dark.getpixel((60, 5))) - tone((40, 30, 60))), 16)

    def test_the_dark_is_the_covers_own_colour(self):
        hue = colorsys.rgb_to_hls(*(c / 255 for c in painted(self.RED, pq.SHOW_FOOT).getpixel((120, 239))))[0]
        self.assertLess(min(hue, 1 - hue), 0.05)
        r, g, b = painted(self.WHITE, pq.SHOW_FOOT).getpixel((120, 239))
        self.assertLess(max(r, g, b) - min(r, g, b), 8)   # without a colour, none is made up
        # Nor of a white with a breath of cream, which is no yellow, and a grey is one on a panel of 16 bits.
        cream = Image.new('RGB', (300, 300), (246, 244, 240))
        for side in (True, False):
            colour = picture_paint.stage_colour(cream, side)
            self.assertEqual(len({colour >> 16, colour >> 8 & 255, colour & 255}), 1)

    def test_a_logo_on_a_dark_ground_stands_on_the_stage_already(self):
        logo = Image.new('RGBA', (400, 400), (0, 0, 0, 0))
        logo.paste((240, 100, 40, 255), (50, 50, 350, 350))
        for shade in pq.SHOWS:
            made = painted(logo, shade).convert('RGB')
            self.assertEqual(made.getpixel((2, 2)), made.getpixel((237, 237)))   # no step between its ground and the screen's
            self.assertEqual(len(set(made.getpixel((2, 2)))), 1)                 # and a grey
            across = {made.getpixel((x, 108)) for x in range(70, 170)}
            self.assertEqual(len(across), 1, 'the logo itself is not darkened')

    def test_256_colours_keep_the_dark_as_it_is(self):
        # The screen carries the ground on beside the picture from these pixels.
        cover = Image.radial_gradient('L').resize((300, 300)).convert('RGB')
        cover.paste((90, 40, 120), (200, 0, 300, 300))
        for shade, box in ((pq.SHOW_SIDE, (236, 0, 240, 240)), (pq.SHOW_FOOT, (0, 236, 240, 240))):
            place = pq.Place(0, 0, 240, 240, 0, shade)
            question = pq.Question(pq.Owner('tile', 0), (pq.Source('tile', '0'),), (240, 240), (place,), formats=('bmp8',))
            edge = Image.open(io.BytesIO(picture_paint.paint(question, (raw(cover),)))).convert('RGB').crop(box)
            colours = edge.getcolors(1000)
            self.assertGreater(max(colours)[0], 0.9 * sum(count for count, _ in colours))
            self.assertLessEqual(max(abs(a - b) for a, b in zip(max(colours)[1], painted(cover, shade).getpixel((239, 239)))), 2)

    def test_a_logo_is_shown_whole_and_sharp(self):
        logo = Image.new('RGBA', (300, 300))
        logo.paste((240, 120, 60, 255), (60, 60, 240, 240))
        picture = painted(logo, pq.SHOW_GLASS)
        self.assertLess(tone(picture.getpixel((4, 4))), 60)
        small = Image.new('RGB', (40, 40), (20, 120, 90))
        small.paste((250, 250, 250), (10, 10, 30, 30))
        picture = painted(small, pq.SHOW_SIDE)
        self.assertEqual(sum(tone(picture.getpixel((x, 120))) > 200 for x in range(240)), 40)   # twice its size, no more


class Layout(unittest.TestCase):
    def test_its_parts_on_every_glass(self):
        with tempfile.TemporaryDirectory() as folder:
            out = Path(folder) / 'media_show'
            subprocess.run(['c++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-I', str(ROOT), str(ROOT / 'tests/test_media_show.cpp'), '-o', str(out)], check=True)
            subprocess.run([str(out)], check=True, stdout=subprocess.DEVNULL)


if __name__ == '__main__':
    unittest.main()
