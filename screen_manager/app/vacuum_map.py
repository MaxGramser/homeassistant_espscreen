"""A robot vacuum's map, cleaned up and in the screen's colours, for the vacuum card (module_vacuum.h).

A robot's map comes as the integration draws it: Roborock's is a PNG of 1508 x 1116 of which 780 x 395 is drawn, every
cell of its grid four pixels wide, rooms in loud colours, a carpet hatched in green and a speck for every chair leg.
Next to the screen's soft cards it looked like a foreign object, and on a dark screen it was a bright block. So the map
is read for what it says, generically and without knowing a brand:

1. cut to what is drawn (the alpha's box), and brought back to the robot's own grid (the size every colour run along a
   row is a multiple of);
2. the large flat colours are rooms; the darkest of them is the walls; a colour in many tiny pieces (a carpet's hatch) or
   in lines (where the robot drove: after a whole run a fifth of the map) is no room, and the room goes on under it;
3. specks of any other colour inside a room take the room's colour, and wall islands of one or two cells go; the robot
   itself (the largest light blob) stays, at its full size;
4. rooms get soft tints in the screen's look, by size, walls one ink, and the inside of a thick wall a lighter mass,
   so a wall reads as its edge;
5. back to full size with a mode filter, which draws the grid's stairs as smooth contours.

A map that is no flat drawing (a photo-like render with more than eight large colours) is only cut and fitted. The
colours are the screen's own (theme.h: SLATE for the walls in the light look, MUTED in the dark one; the rooms are the
tile palette's soft tints), written here as map_card.py writes its own, since the picture is drawn here.
"""
import io
from collections import Counter, deque

# Light and dark: the rooms by size (the largest first), the walls and a thick wall's inside.
LIGHT = {'rooms': ((0xD3, 0xE6, 0xF7), (0xF6, 0xD9, 0xD2), (0xE4, 0xDA, 0xF4), (0xF7, 0xE3, 0xC8), (0xD5, 0xEE, 0xDF), (0xEE, 0xEE, 0xD0)),
         'walls': (0x5E, 0x6E, 0x7E), 'mass': (0xB4, 0xBF, 0xCA)}
DARK = {'rooms': ((0x24, 0x3A, 0x50), (0x4A, 0x2E, 0x2E), (0x37, 0x2D, 0x4E), (0x4A, 0x3A, 0x22), (0x22, 0x40, 0x31), (0x3E, 0x3E, 0x26)),
        'walls': (0xA9, 0xB6, 0xC3), 'mass': (0x5C, 0x67, 0x73)}
LARGE_SHARE = 0.02      # a colour on at least this share of the cells is a room or the walls
ROOM_PIECE = 0.01       # ...and a room has at least one piece this large (a hatch has none)
LANE_WALL = 0.02        # ...and is no lane: that is where the robot's middle was, so it never lies along a wall (0.2 % of it
LANE_CORE = 0.01        # did, of a room 14 % and more), and it is thin (0.1 % of it has only itself for two cells around, of a
                        # room with lanes all over it 3 %). A Roborock S8 after a run of the whole house, 2026-12-15
MAX_LARGE = 8           # more large colours than this: a picture, not a drawing


def grid(image, only=None):
    """The size of one map cell in pixels: the largest g that nearly every colour run along a row is a multiple of (the
    first run of a row, cut by the crop, and the robot's smooth edge don't count). `only`: the runs of one colour."""
    px = image.load()
    runs = []
    for y in range(0, image.height, 5):
        row, run = [], 1
        for x in range(1, image.width):
            if px[x, y] == px[x - 1, y]:
                run += 1
            else:
                row.append((px[x - 1, y], run))
                run = 1
        runs += [length for colour, length in row[1:] if only is None or colour == only]
    for g in (8, 6, 5, 4, 3, 2):
        if runs and sum(r % g == 0 for r in runs) >= 0.9 * len(runs):
            return g
    return 1


def core(cells, w, h, colour):
    """How many cells have nothing but `colour` for two cells around: none of a line, however long it is."""
    across = [0] * (w * h)  # how many of it in a row end here
    for y in range(h):
        run = 0
        for x in range(w):
            run = run + 1 if cells[y * w + x] == colour else 0
            across[y * w + x] = run
    deep, found = [0] * w, 0
    for y in range(h):
        for x in range(w):
            deep[x] = deep[x] + 1 if across[y * w + x] >= 5 else 0
            found += deep[x] >= 5
    return found


def components(cells, w, h, keep):
    """Connected areas (4-neighbour) of cells whose colour `keep` takes: [(colour, [indices])]."""
    seen = bytearray(w * h)
    out = []
    for i in range(w * h):
        if seen[i] or not keep(cells[i]):
            continue
        colour = cells[i]
        queue, part = deque([i]), []
        seen[i] = 1
        while queue:
            j = queue.popleft()
            part.append(j)
            x, y = j % w, j // w
            for k in ((j - 1) if x else -1, (j + 1) if x < w - 1 else -1, (j - w) if y else -1, (j + w) if y < h - 1 else -1):
                if k >= 0 and not seen[k] and cells[k] == colour:
                    seen[k] = 1
                    queue.append(k)
        out.append((colour, part))
    return out


class Drawing:
    """The map read once: its cells, which colour is which, and the robot. `styled(dark)` paints it in a look."""

    def __init__(self, image):
        from PIL import Image
        box = image.getchannel('A').getbbox()
        self.full = image.crop(box) if box else image
        # The lines a robot drove lie between the cells, so after a whole run the walls say how large a cell is.
        ink = [c for k, c in (self.full.getcolors(1 << 20) or ()) if c[3] == 255 and k >= LARGE_SHARE * self.full.width * self.full.height]
        self.g = max(grid(self.full), grid(self.full, min(ink, key=lambda c: c[0] + c[1] + c[2])) if len(ink) > 1 else 1)
        # The whole picture's size and where the drawn part begins in it, in cells: what a robot's place is laid on.
        self.canvas = (image.width, image.height)
        self.sheet = (*self.canvas, self.g)  # with the size of a cell: a place in cells holds on the same sheet alone
        self.corner = ((box[0] if box else 0) / self.g, (box[1] if box else 0) / self.g)
        self.robot_at = None
        small = self.full.resize((max(1, self.full.width // self.g), max(1, self.full.height // self.g)), Image.Resampling.NEAREST)
        self.w, self.h = small.size
        cells = list(small.get_flattened_data() if hasattr(small, 'get_flattened_data') else small.getdata())
        n = self.w * self.h
        count = Counter(c for c in cells if c[3] == 255)
        large = [c for c, k in count.most_common() if k >= n * LARGE_SHARE]
        self.flat = 2 <= len(large) <= MAX_LARGE
        if not self.flat:
            return
        self.walls = min(large, key=lambda c: c[0] + c[1] + c[2])
        pieces = {c: max(len(p) for _, p in components(cells, self.w, self.h, lambda k, c=c: k == c)) for c in large if c != self.walls}
        self.rooms = sorted((c for c, size in pieces.items() if size >= n * ROOM_PIECE and not self.lane(cells, c, count[c])), key=lambda c: -count[c])
        rooms = set(self.rooms)
        self.lines = {c for c in large if c not in rooms and c != self.walls}  # lanes and hatches
        w, h = self.w, self.h

        def around(i):
            x, y = i % w, i // w
            votes = Counter()
            for dx in range(-2, 3):
                for dy in range(-2, 3):
                    if 0 <= x + dx < w and 0 <= y + dy < h and cells[(y + dy) * w + x + dx] in rooms:
                        votes[cells[(y + dy) * w + x + dx]] += 1
            return votes.most_common(1)[0][0] if votes else None

        others = components(cells, w, h, lambda c: c[3] > 0 and c not in rooms and c != self.walls)
        robot = max((p for c, p in others if c[0] > 230 and c[1] > 230 and c[2] > 230), key=len, default=[])
        self.robot = None
        if robot:
            xs, ys = [i % w for i in robot], [i // w for i in robot]
            self.robot = (min(xs) - 3, min(ys) - 3, max(xs) + 3, max(ys) + 3)
            self.robot_at = self._robot_middle(min(xs), min(ys), max(xs), max(ys))
        fixed = list(cells)
        for _, part in others:
            for i in part:
                if not self.in_robot(i) and (room := around(i)):
                    fixed[i] = room
        # Where lanes lie side by side no room is near: it grows in from their edge.
        left = [i for c, part in others if c in large for i in part if fixed[i] == c]
        while left:
            grown = []
            for i in left:
                x, y = i % w, i // w
                near = Counter(fixed[k] for k in ((i - 1) if x else -1, (i + 1) if x < w - 1 else -1, (i - w) if y else -1, (i + w) if y < h - 1 else -1)
                               if k >= 0 and fixed[k] in rooms)
                if near:
                    grown.append((i, near.most_common(1)[0][0]))
            if not grown:
                break
            for i, room in grown:
                fixed[i] = room
            done = {i for i, _ in grown}
            left = [i for i in left if i not in done]
        for _, part in components(cells, w, h, lambda c: c == self.walls):
            if len(part) <= 2:
                for i in part:
                    if (room := around(i)):
                        fixed[i] = room
        self.cells = fixed
        if self.robot:
            fixed = self.cells = self._without_robot()
        # By the size they have without lanes on them, so a run does not give the rooms each other's colours.
        size = Counter(fixed)
        self.rooms.sort(key=lambda c: -size[c])

        def mass(i):
            x, y = i % w, i // w
            return all(0 <= x + dx < w and 0 <= y + dy < h and fixed[(y + dy) * w + x + dx] == self.walls
                       for dx in (-1, 0, 1) for dy in (-1, 0, 1))
        self.inner = {i for i in range(n) if fixed[i] == self.walls and mass(i)}

    def _robot_middle(self, x0, y0, x1, y1):
        """The middle of the robot in cells of the whole picture, from its own pixels: the cells alone are half a cell off."""
        g, px = self.g, self.full.load()
        left, top, right, low = max(0, (x0 - 1) * g), max(0, (y0 - 1) * g), min(self.full.width, (x1 + 2) * g), min(self.full.height, (y1 + 2) * g)
        light = [(x, y) for y in range(top, low) for x in range(left, right) if px[x, y][3] == 255 and min(px[x, y][:3]) > 230]
        xs, ys = [x for x, _ in light], [y for _, y in light]
        return (self.corner[0] + (min(xs) + max(xs)) / 2 / g, self.corner[1] + (min(ys) + max(ys)) / 2 / g)

    def lane(self, cells, colour, count):
        """Whether a colour is where the robot drove, not a room (LANE_WALL)."""
        w, h = self.w, self.h
        wall = lambda x, y: 0 <= x < w and 0 <= y < h and cells[y * w + x] == self.walls
        along = sum(1 for i, c in enumerate(cells) if c == colour and
                    (wall(i % w - 1, i // w) or wall(i % w + 1, i // w) or wall(i % w, i // w - 1) or wall(i % w, i // w + 1)))
        return along < LANE_WALL * count and core(cells, w, h, colour) < LANE_CORE * count

    def line(self, colour):
        """A byte for each pixel of `full`, set where the line of a run is or next to it."""
        from PIL import Image, ImageFilter
        held = self.__dict__.setdefault('_line', {})
        if colour not in held:
            masks = [band.point([255 if v == want else 0 for v in range(256)]) for band, want in zip(self.full.split(), (*colour, 255))]
            mask = masks[0]
            for other in masks[1:]:
                mask = Image.composite(mask, other, other)
            held[colour] = mask.filter(ImageFilter.MaxFilter(3)).tobytes()
        return held[colour]

    def driven(self, colour):
        """The cells of the whole picture (their middles) the line of a run goes through: at least a third of them has its colour."""
        held = self.__dict__.setdefault('_driven', {})
        if colour not in held:
            g, (left, top), full = self.g, self.corner, self.full
            data, wide = full.tobytes(), full.width
            want, count = bytes(colour), Counter()
            at = data.find(want)
            while at >= 0:
                if at % 4 == 0 and data[at + 3] == 255:
                    i = at // 4
                    count[(i % wide) // g, (i // wide) // g] += 1
                    at = data.find(want, at + 4)
                else:
                    at = data.find(want, at + 1)
            held[colour] = [(left + x + 0.5, top + y + 0.5) for (x, y), n in sorted(count.items(), key=lambda item: item[0][::-1]) if n * 3 >= g * g]
        return held[colour]

    def in_robot(self, i):
        if not self.robot:
            return False
        x, y = i % self.w, i // self.w
        return self.robot[0] <= x <= self.robot[2] and self.robot[1] <= y <= self.robot[3]

    def styled(self, dark, bare=False, look=None):
        """The map in the screen's look, at its full size (RGBA): made once per look, whatever sizes are asked of it.
        `bare`: without the robot, for a screen that draws it there itself (vacuum_live.py). `look`: the colours in
        place of LIGHT and DARK, for a screen with a theme (theme_pictures.py)."""
        cache, key = self.__dict__.setdefault('_styled', {}), (bool(dark), bool(bare), str(look or ''))
        if key not in cache:
            cache[key] = self._styled_once(dark, bare, look)
        return cache[key]

    def _without_robot(self):
        """The cells with the floor drawn on under the robot and its dock's mark: what is no room and no wall around it
        takes the room it lies in (a room at both its sides, or over and under it), and is empty where it lies outside. A
        dock's mark lets through what is under it: on nothing it is outside, and half wall is wall. So is what the robot
        covers between two pieces of wall with nothing over it: it stands with its back to it."""
        cells, w, h = list(self.cells), self.w, self.h
        rooms = set(self.rooms)
        solid = lambda c: c in rooms or c == self.walls
        x0, y0, x1, y1 = self.robot
        reach = 6
        spots = [(x, y) for y in range(max(0, y0 - reach), min(h, y1 + reach + 1)) for x in range(max(0, x0 - reach), min(w, x1 + reach + 1))
                 if not solid(self.cells[y * w + x])]

        def first(x, y, dx, dy):
            while 0 <= x < w and 0 <= y < h:
                if solid(self.cells[y * w + x]):
                    return self.cells[y * w + x]
                x, y = x + dx, y + dy
            return None
        marks = Counter(c for c in self.cells if 0 < c[3] < 255)
        mark = marks.most_common(1)[0][0] if marks else None
        half = tuple(round(self.walls[i] + (mark[i] - self.walls[i]) * mark[3] / 255) for i in range(3)) if mark else None
        for x, y in spots:
            c = self.cells[y * w + x]
            if 0 < c[3] < 255:
                cells[y * w + x] = (0, 0, 0, 0)
                continue
            if half and c[3] == 255 and max(abs(c[i] - half[i]) for i in range(3)) <= 6:
                cells[y * w + x] = self.walls
                continue
            left, right, up, down = first(x, y, -1, 0), first(x, y, 1, 0), first(x, y, 0, -1), first(x, y, 0, 1)
            if c[3] and left == right == self.walls and (up is None or down is None):
                cells[y * w + x] = self.walls
                continue
            inside = [a for a, b in ((left, right), (right, left), (up, down), (down, up)) if a in rooms and b is not None]
            if sum(c is not None for c in (left, right, up, down)) < 3:
                inside = []  # open to more than one side: outside the walls
            cells[y * w + x] = Counter(inside).most_common(1)[0][0] if inside else (0, 0, 0, 0)
        return cells

    def _styled_once(self, dark, bare=False, look=None):
        from PIL import Image, ImageFilter
        if not self.flat:
            return self.full
        palette = look or (DARK if dark else LIGHT)
        tint = {c: palette['rooms'][k % len(palette['rooms'])] + (255,) for k, c in enumerate(self.rooms)}
        walls, mass = palette['walls'] + (255,), palette['mass'] + (255,)
        out = []
        bare = bare and self.robot is not None
        for i, c in enumerate(self.cells):
            if i in self.inner:
                out.append(mass)
            elif c == self.walls:
                out.append(walls)
            else:
                out.append(tint.get(c, c if c[3] else (0, 0, 0, 0)))
        # By number, not by colour: the filter takes the channels one by one, and half a colour is another one.
        colours = [c for c, _ in Counter(out).most_common(256)]
        number = {c: k for k, c in enumerate(colours)}
        image = Image.new('L', (self.w, self.h))
        image.putdata([number.get(c, 0) for c in out])
        g = self.g
        image = image.resize((self.w * g, self.h * g), Image.Resampling.NEAREST)
        if g > 1:
            image = image.filter(ImageFilter.ModeFilter(g + 1))
        image = Image.merge('RGBA', [image.point([colours[k][band] if k < len(colours) else 0 for k in range(256)]) for band in range(4)])
        if self.robot and not bare:
            # The robot as the integration drew it, at its full size, over the cleaned map.
            full, px = self.full.load(), image.load()
            ground = set(self.rooms) | {self.walls} | self.lines
            x0, y0 = max(0, self.robot[0] * g), max(0, self.robot[1] * g)
            x1, y1 = min(image.width, (self.robot[2] + 1) * g), min(image.height, (self.robot[3] + 1) * g)
            for y in range(y0, min(y1, self.full.height)):
                for x in range(x0, min(x1, self.full.width)):
                    c = full[x, y]
                    if c[3] and c[:3] + (255,) not in ground:
                        a, b = c[3] / 255, px[x, y]
                        px[x, y] = c if not b[3] else tuple(round(c[k] * a + b[k] * (1 - a)) for k in range(3)) + (255,)
        return image


def read(raw):
    """The map Home Assistant hands out (PNG, JPEG, SVG rendered by the integration as PNG) read once."""
    from PIL import Image
    with Image.open(io.BytesIO(raw)) as source:
        return Drawing(source.convert('RGBA'))


def render(drawing, box, background, dark, bare=False, look=None):
    """A 24-bit BMP of exactly `box` (width, height): the map fitted in the middle, on `background` (0xRRGGBB, the card's
    colour, which the map's empty parts take)."""
    from PIL import Image
    image = drawing.styled(dark, bare, look)
    width, height = box
    scale = min(width / image.width, height / image.height)
    size = (max(1, round(image.width * scale)), max(1, round(image.height * scale)))
    # Premultiplied while it is scaled, so the empty parts don't darken the edges they meet.
    fitted = image.convert('RGBa').resize(size, Image.Resampling.LANCZOS if scale > 1 else Image.Resampling.BOX).convert('RGBA')
    ground = Image.new('RGB', box, tuple((background >> shift) & 0xFF for shift in (16, 8, 0)))
    ground.paste(fitted, ((width - size[0]) // 2, (height - size[1]) // 2), fitted)
    out = io.BytesIO()
    ground.save(out, 'BMP')
    return out.getvalue()
