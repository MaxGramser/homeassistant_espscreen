"""Puts showcase.py's shots in a plain screen bezel for the README and the website: docs/images/show-*.webp, and the two
screens side by side of show-hero.jpg. Only the bezel, the ground and the shadow are drawn here; the glass is the firmware's.

    python tools/render/showcase_frames.py [--out docs/images] [--tour]
"""
import argparse
from pathlib import Path

from PIL import Image, ImageDraw, ImageFilter

REPO = Path(__file__).resolve().parents[2]
SHOTS = REPO / '.esphome' / 'showcase' / 'out'
BIG, SMALL = SHOTS / 'jc8012p4a1', SHOTS / 'guition'
# The welcome tour's pictures that are pages of the showcase (web/src/model/welcome.ts), without a bezel: the tour draws one.
TOUR = {
    'home': BIG / 'home-light.png', 'door': BIG / 'features' / 'doorbell-talking.png', 'door-call': BIG / 'features' / 'call-video.png',
    'energy': BIG / 'energy' / 'energy-light.png', 'meters': BIG / 'energy' / 'meters-light.png', 'music': BIG / 'music-light.png',
    'controls': BIG / 'tiles-light.png', 'weather': BIG / 'weather' / 'weather-full.png',
    'calendar': BIG / 'calendar' / 'calendar-full.png', 'events': BIG / 'energy' / 'alert-light.png',
}
# What each picture of the README is, from the folder of its board.
PICTURES = {
    'tiles': BIG / 'tiles-light.png', 'music': BIG / 'music-light.png', 'climate': BIG / 'climate-dark.png',
    'energy': BIG / 'energy' / 'energy-light.png', 'doorbell': BIG / 'features' / 'doorbell-talking.png',
    'intercom': BIG / 'features' / 'call-video.png', 'weather': BIG / 'weather' / 'weather-full.png',
    'calendar': BIG / 'calendar' / 'calendar-full.png', 'screensaver': BIG / 'saver' / 'saver-photos.png',
    'small-music': SMALL / 'music-light.png', 'small-simple': SMALL / 'simple-light.png', 'small-console': SMALL / 'console-dark.png',
}


def framed(shot, bezel=None, radius=None):
    """A shot in its bezel, on a clear ground, drawn at four times its size so the corners are smooth."""
    shot = shot.convert('RGB')
    w, h = shot.size
    bezel = bezel or round(min(w, h) * .045)
    radius = radius or round(min(w, h) * .055)
    W, H, k = w + 2 * bezel, h + 2 * bezel, 4
    mask = Image.new('L', (W * k, H * k), 0)
    ImageDraw.Draw(mask).rounded_rectangle((0, 0, W * k - 1, H * k - 1), radius * k, fill=255)
    out = Image.new('RGBA', (W, H), (17, 17, 19, 255))
    out.paste(shot, (bezel, bezel))
    out.putalpha(mask.resize((W, H), Image.LANCZOS))
    return out


def hero(large, small, size=(2400, 1200), ground=(236, 233, 227)):
    """The large screen and the small one beside it, on one calm ground, each with a soft shadow."""
    page = Image.new('RGB', size, ground)
    large, small = framed(large), framed(small)
    lw = 1540
    large = large.resize((lw, round(large.height * lw / large.width)), Image.LANCZOS)
    sw = 560
    small = small.resize((sw, round(small.height * sw / small.width)), Image.LANCZOS)
    gap = (size[0] - lw - sw) // 3
    base = (size[1] + large.height) // 2
    for screen, x in ((large, gap), (small, 2 * gap + lw)):
        y = base - screen.height
        shade = Image.new('L', size, 0)
        shade.paste(screen.getchannel('A').point(lambda a: a * 70 // 255), (x, y + 26))
        page.paste((60, 52, 44), mask=shade.filter(ImageFilter.GaussianBlur(30)))
        page.paste(screen, (x, y), screen)
    return page


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--out', type=Path, default=REPO / 'docs' / 'images')
    parser.add_argument('--tour', action='store_true', help="write the welcome tour's pictures (TOUR) instead")
    args = parser.parse_args()
    if args.tour:
        for name, path in ((n, p) for n, p in TOUR.items() if p.exists() or print('missing', p)):
            Image.open(path).convert('RGB').save(REPO / 'web' / 'src' / 'assets' / 'welcome' / f'{name}.webp', quality=80, method=6)
        return
    for name, path in PICTURES.items():
        if path.exists():
            framed(Image.open(path)).save(args.out / f'show-{name}.webp', quality=90, method=6)
        else:
            print('missing', path)
    if (BIG / 'home-light.png').exists() and (SMALL / 'music-dark.png').exists():
        hero(Image.open(BIG / 'home-light.png'), Image.open(SMALL / 'music-dark.png')).save(args.out / 'show-hero.jpg', quality=92)


if __name__ == '__main__':
    main()
