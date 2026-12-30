# A media player over the whole page

A media player that is all there is on its page takes the page over: its cover runs on behind the top bar and the page
buttons, to every edge of the glass, and the page takes its colours from it.

## When

Two things make a tile the whole page, and either is enough: its size is `full`, or it stands on every cell of the page's
grid (`Grid.whole`, a 2 by 2 tile on a 2 by 2 page). The app says so, in one place (`core/grid.py takes_page`), and sends
the tile as `size: full` with `takeover: true` (`TileMessage.takeover`). It does so only to a screen that names
`media_takeover` in its hello, so any other screen gets the tile it always got.

It is on by itself. The switch **Takeover** in the tile's settings turns it off; only that is stored, as `size: full` with
`takeover: false`. A favourite (`display: favorite`) keeps its own face.

The module `takeover` draws it (docs/MODULES.md), so a 4 MB board does not have it. Nor does a glass of ink, which mixes no
shades: its firmware has the module for plugins and leaves `media_takeover` out of its hello.

## What is on it

The glass's own shape decides (`media_show.h`, pure arithmetic, tested on every glass in `tests/test_media_show.cpp`):

- **About square** (4-inch): the cover is the glass. At rest there is the cover, the title, who made it, one key and a thin
  line along the foot of the glass for how far it is. A tap anywhere brings previous and next, the bar with its times and
  the volume; six seconds after the last touch they go away again. On a player that says nothing of a position, no bar.
- **Wide**: the cover stands against the top, the left and the foot of the glass and goes over to the right into one dark
  colour. The words and the keys stand there, always.
- **Upright**: the same, with the cover at the top and the words under it.

A title is as large as fits on its lines and else one step smaller, with dots after two lines. It does not roll: rolling
words draw the glass ten times a second. An episode says its series and its number under the title. A change of the volume
is said for a moment in that line. A key that a player does not have is not there.

A radio or another live stream has no bar. Its logo, see-through or a wide strip or small, stands whole on its colour
and never larger than twice its own size. On a dark ground of its own, or see-through, that ground is the page's and
nothing goes over it.

## Without a cover

Four things can stand where the cover would be (`media_show::scene`):

- **The cover.** Until a new track's own is there, the one before stays, under the new words.
- **On its way**, and none before it: its place stays empty, so nothing comes and goes in that moment.
- **Bare**: something plays that has no cover, or whose cover stayed away for eight seconds. The page takes a colour of its
  own from who made it (else from the title), so the same station or artist always has the same one. The player's icon stands
  in three soft discs, as a record and as sound. The hues leave out the yellows, which are olive when dark.
- **Idle**: nothing plays. The same discs, grey on black, the player's name, what it says of itself, and the key that is of
  use then.

The screen draws all of it, so there is nothing to download, and the words and the keys stand where they stand over a cover.

## The picture

The app paints the whole of it: the cover, cut, and the way it goes over into the dark (`picture_paint.py _on_stage`). The
screen asks for one picture, as for any cover, with one of three shades (docs/PICTURES.md): 2 the whole glass, 3 to the
right, 4 downwards. So the screen mixes nothing while a page turns.

The dark colour is the cover's own: its strongest hue, dark enough for light words whatever the cover is; a cover without a
colour gives a plain dark grey. The screen reads it off the picture's last pixels (`read_ground`), so the ground beside the
picture meets it without a seam and no colour travels twice. The key and the bar take a light tint of the same hue
(`media_show::tint`).

All words are white, whatever the cover and in both looks: the player's own, and every word and sign of the top bar and the
page bar (`module_takeover.h whiten`). An item of the top bar with a colour of its own keeps it. So the app also takes the
cover into its dark at the head of the glass, and at its foot, as far as the brightest of the cover there needs for a
contrast of 4.5 under the quietest of those words (`picture_paint.py _depth`). A dark cover is hardly touched, and the
middle is the cover itself. Over a plugin's drawing the bars still choose their ink (docs/PLUGINS.md "Takeover").
