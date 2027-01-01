"""A shot of the firmware in a photograph of a room whose screen is plain green: the shot takes the green's place.

    python tools/render/gallery_rooms.py room.png shot.png out.webp [--dim 0.9]

The photograph is drawn at twice its size, so the shot keeps its own pixels. The shot keeps its proportions: where the
green is wider or higher than the glass, the rest is the bezel's black.
"""
import argparse
from pathlib import Path

from PIL import Image, ImageChops, ImageFilter


def corners(mask):
    """The green's four corners: top left, top right, bottom right, bottom left."""
    left, top, right, bottom = mask.getbbox()
    seen = [(x, y) for y in range(top, bottom) for x in range(left, right) if mask.getpixel((x, y))]
    return [min(seen, key=lambda p: p[0] + p[1]), max(seen, key=lambda p: p[0] - p[1]),
            max(seen, key=lambda p: p[0] + p[1]), min(seen, key=lambda p: p[0] - p[1])]


def solved(rows, goal):
    """The answer of a small set of equations, by elimination."""
    m = [list(map(float, row)) + [float(value)] for row, value in zip(rows, goal)]
    for i in range(len(m)):
        best = max(range(i, len(m)), key=lambda r: abs(m[r][i]))
        m[i], m[best] = m[best], m[i]
        m[i] = [v / m[i][i] for v in m[i]]
        for r in range(len(m)):
            if r != i:
                m[r] = [a - m[r][i] * b for a, b in zip(m[r], m[i])]
    return [row[-1] for row in m]


def warp(size, quad, shot):
    """`shot` laid on `quad` of a picture of `size`, with its own mask."""
    w, h = shot.size
    rows, goal = [], []
    for (X, Y), (x, y) in zip(quad, ((0, 0), (w, 0), (w, h), (0, h))):
        rows += [[X, Y, 1, 0, 0, 0, -x * X, -x * Y], [0, 0, 0, X, Y, 1, -y * X, -y * Y]]
        goal += [x, y]
    way, full = solved(rows, goal), Image.new('L', shot.size, 255)
    return shot.transform(size, Image.PERSPECTIVE, way, Image.BICUBIC), full.transform(size, Image.PERSPECTIVE, way, Image.BICUBIC)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('room', type=Path)
    parser.add_argument('shot', type=Path)
    parser.add_argument('out', type=Path)
    parser.add_argument('--dim', type=float, default=.95)
    args = parser.parse_args()
    room = Image.open(args.room).convert('RGB')
    room = room.resize((room.width * 2, room.height * 2), Image.LANCZOS)
    r, g, b = room.split()
    green = ImageChops.darker(ImageChops.subtract(g, r), ImageChops.subtract(g, b)).point(lambda v: 255 * (v > 90))
    green = green.filter(ImageFilter.MinFilter(9)).filter(ImageFilter.MaxFilter(9))
    quad = corners(green)
    left, top, right, bottom = min(quad[0][0], quad[3][0]), min(quad[0][1], quad[1][1]), max(quad[1][0], quad[2][0]), max(quad[2][1], quad[3][1])
    # The green light round the screen goes: there no pixel is greener than it is red or blue.
    m = (right - left) // 6
    box = (max(0, left - m), max(0, top - m), min(room.width, right + m), min(room.height, bottom + (bottom - top) // 2))
    r, g, b = room.crop(box).split()
    room.paste(Image.merge('RGB', (r, ImageChops.darker(g, ImageChops.lighter(r, b)), b)), box)
    # What it threw on the table under the screen as well: there green stays near the middle of red and blue, as wood has it.
    box = (box[0], bottom + (bottom - top) // 12, box[2], box[3])
    r, g, b = room.crop(box).split()
    room.paste(Image.merge('RGB', (r, ImageChops.darker(g, ImageChops.blend(r, b, .5).point(lambda v: min(255, round(v * 1.08)))), b)), box)
    shot = Image.open(args.shot).convert('RGB')
    shape = (right - left) / (bottom - top)
    w, h = shot.size
    if abs(shape * h / w - 1) < .04:  # as good as the glass's own shape
        glass = Image.new('RGB', (w, h))
    elif shape > w / h:
        glass = Image.new('RGB', (round(h * shape), h), (8, 8, 9))
    else:
        glass = Image.new('RGB', (w, round(w / shape)), (8, 8, 9))
    glass.paste(shot.point(lambda v: round(v * args.dim)), ((glass.width - w) // 2, (glass.height - h) // 2))
    glass = glass.resize((glass.width * 2, glass.height * 2), Image.LANCZOS) if glass.width < right - left else glass
    # A little past the green, so none of it is left at the edge.
    o = 4
    out = [(x + dx * o, y + dy * o) for (x, y), (dx, dy) in zip(quad, ((-1, -1), (1, -1), (1, 1), (-1, 1)))]
    small = max(glass.width / (right - left), 1)
    if small > 1.2:
        glass = glass.resize((round(glass.width / small), round(glass.height / small)), Image.LANCZOS)
    laid, mask = warp(room.size, out, glass)
    room.paste(laid, mask=mask)
    room.save(args.out, quality=86, method=6)
    print(args.out.name, quad, round(shape, 3))


if __name__ == '__main__':
    main()
