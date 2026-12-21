# Themes: how a screen looks, in one folder

A theme is one folder, `packages/themes/<name>`, with a file `theme.yaml` in it, and it is to a screen what a style
sheet is to a web page. A card only ever says **what** a thing is: this is a name, this is a key and it is on, this is a
level of 40 per cent. The theme says **how** that looks. So no card knows which theme it stands in, and one theme can be
a synthesizer and another a page of a notebook.

| Folder | What it is |
|---|---|
| `standard` | every screen as it was before there were themes, written out in full with a word beside each value |
| `synth` | thin letters, colour in values and pictures and never behind them, scales instead of bars |
| `paper` | a notebook: written by hand, washes of colour, a slider drawn with a pen (an example of a drawing of its own) |

A theme is part of the build, and a screen has one theme or none. Another theme is another build and never a switch on
the glass: a font lives in flash, and a board with 4 MB has room for one. Dark mode stays the switch it was, and a theme
has both looks in it.

## Use one

```yaml
substitutions:
  THEME: "standard"   # a folder of packages/themes
```

in the screen's own YAML, and build it. A theme of your own does not have to be in the repository. Add it as one more
package, after the screen's:

```yaml
packages:
  display: { url: ..., files: [packages/guition.yaml] }
  my_theme: !include my-theme/theme.yaml
```

## Make one

Copy `packages/themes/standard/theme.yaml`, change what should differ and leave out the rest: a theme lies on top of the
standard one. It has its letters, and then four layers, from what is cheapest to change to what changes most.

```yaml
substitutions:
  THEME_FONT: "${THEME_DIR}/fonts/Jura-300.ttf"   # every word and digit on the screen
  THEME_DIGIT_H: "0.7"                            # what that font measures: python3 tools/theme_font.py <the font>

smart_display:
  theme:
    corners: {card: 0, button: 0, disc: 6}            # 1. the base
    lines: {card: 2, part: 1}
    colors:
      page: "#F2F2F0 #0E0E10"                         #    light look, dark look
      ink: "#1B1B1B #E8E8E8"
    parts:                                            # 2. the parts
      disc: {ground: none, ink: state}
      choice: {on: {ground: ink, ink: card}}
    tiles:                                            # 3. the tiles
      small: "name > icon // value++"
    drawings: {slider: scale, dial: ticks}            # 4. the drawings
```

A name that does not exist, or a value that makes no sense, stops the build and says which it is.

### Letters

`THEME_FONT` replaces every font of the words and the digits. Left empty, each weight has its own file:
`THEME_FONT_TEXT`, `_STRONG`, `_BOLD` and `_DIGITS`. `THEME_FONT_ICONS` is a font with the icons the theme
draws itself, each at its code point of Material Design Icons. An icon it lacks is the standard one: a theme need not
have them all, and an icon a board, a plugin or a person adds never stops its build. Beside the font stand five
figures it measures, from which the clocks take their size and the top bar its height; `tools/theme_font.py` prints
them, and says which letters the font lacks (ESPHome stops at a letter a font does not have). The font stands in the
theme's own folder and is named `${THEME_DIR}/fonts/...`, so the folder is all there is to share; ship its licence
with it. `THEME_NAME_SIZE`, `THEME_TEXT_SIZE` and `THEME_ICON_SIZE` are the share of what the look drew for a tile's
name, its value with all small text, and its icon: narrow letters can stand larger in the same room.

### 1. The base

- **Colours.** `colors` are the roles (docs/THEME.md), `states` Home Assistant's colours for what a thing does, `cards`
  the colours a tile can be given and `keys` those of an alert's keys. Two colours are one text, `"#light #dark"`.
- **Corners.** One for each kind of shape (`theme::Shape`). A size is one of the 4-inch reference screen and scales
  with the glass. `round` is half circles, `standard` leaves what each card has by itself.
- **Lines** are pixels of the glass. `part` draws one around the grounds the standard theme leaves bare: round keys,
  tracks, an empty switch. `bar` is the one around the bar with the back key.
- **Strengths.** `strokes`, `tints` and `graph_fill` make every drawn line, every pale ground and the fill under a graph
  stronger or weaker.

### 2. The parts

| Part | What it is |
|---|---|
| `tile` | a plain tile; `on` while what it stands for is on |
| `disc` | the ground of an icon, and the icon |
| `name`, `value` | a tile's words (only their `ink`) |
| `key` | a key; `on` while it is lit |
| `main_key` | the key that stands out: play, confirm |
| `track` | what a row of choices or a stepper stands on |
| `choice` | one of a row of choices; `on` the chosen one |

Each has the same four properties: its `ground`, its `ink`, the `line` around it and that line's `width`. They stand
there for a part at rest, and again under `on:` and `pressed:` where the part differs then:

```yaml
key: {ground: none, line: line, on: {ink: state, line: state}}
```

A colour is one of these, and with a share behind it (`state 20%`) that much of it over what is under it:

| Word | What it gives |
|---|---|
| `none` | nothing: what is under it shows |
| `state` | Home Assistant's colour for what the thing stands for: amber for a light, or the colour it was given |
| `contrast` | black or white, whichever reads on that ground |
| `accent`, `ink`, `card`, ... | a colour of this theme, by its name in `colors` |
| `"#light #dark"` | a colour of its own |
| `standard` | what the card has by itself |

A new ground keeps its words readable: where the rule names no `ink` and the standard one would not read there, it
becomes one that does.

Words and glyphs in `state` are always readable too: where the colour itself would stand out less than three to one,
it is taken as far towards black or white as that asks. Amber words on white paper turn to ochre, while a graph or a
slider beside them keeps the amber.

### 3. The tiles

Where the icon, the name and the value stand on a tile, read as lines of writing:

| Sign | What it does |
|---|---|
| `icon name value` | the three things there are. The icon may be left out |
| `/` | the next row |
| `//` | the next row, as far down as there is room |
| `>` | sends what follows to the right end |
| `+` | behind a thing: a size larger. `++` is as large as fits |

`"name > icon // value++"` is a name with its icon at the right, and a large value at the foot. There are six forms, so
a theme can say it once for each kind of room: `small` (one cell), `strip` (over a slider or a graph along the foot),
`wide` (beside its control), `tall` (more rows with nothing else on it), `heading` (over the controls of a tall tile)
and `number` (a sensor that shows its value large). What does not fit a tile becomes smaller, and where even that does
not fit the tile keeps the standard layout, so a theme cannot make a word unreadable. The room for keys is never the
theme's: what a finger has to hit stays as large as it was.

### 4. The drawings

| Drawing | Forms |
|---|---|
| `slider` | `bar`, `scale`, `dots`, `blocks`, `fader` |
| `toggle` | `pill`, `box`, `lamp` |
| `dial` | `arc`, `ticks`, `dots` |
| `graph` | `line`, `steps`, `bars`, `dots` |
| `page` | `plain`, `dots`, `grid`, `lines` |
| `button` | `raised`, `flat` |

A drawing changes nothing of what a finger does: a slider that looks like a row of lamps is dragged as a bar is.

#### A drawing of your own

When no form is right, a theme brings one, in C++:

```yaml
drawings: {slider: own fader}                 # its own, and the form that stands for it in the editor
own_drawings: "${THEME_DIR}/drawings.h"
```

`drawings.h` has one function in `namespace theme_own` for each drawing called `own`: `slider(lv_layer_t *, const
theme_draw::Level &)`, `toggle(lv_layer_t *, const theme_draw::Switch &)`, `dial(lv_layer_t *, const theme_draw::Dial
&)`, `graph(lv_layer_t *, const theme_draw::Graph &)` or `page(lv_layer_t *, const theme_draw::Page &)`. It gets where
the thing stands, how far it is and its colours, and draws with `theme_draw::box`, `dot`, `line` and `stretch`
(`theme_drawings.h`). `packages/themes/paper/drawings.h` is an example. It is called for every frame in which something
moves over it, so it draws and remembers nothing.

## What a theme does not reach

- What a thing does, how large a key is, and which cards there are on which page.
- The page's grid and the bars. That is the look (`packages/looks`, docs/RESPONSIVE.md).
- What is round because of what it is: a clock's face, the sun, a dot, a spinner, a robot from above.
- Drawn scenes: the sky, the window of a cover, the floor under a robot.
- What the app writes in a picture: a name on a map stands in Roboto, and how many lines of an alert's words fit is
  measured in it.
- On a glass of ink the lines, the parts' colours, the tiles and the drawings stay those of ink (docs/GLASS_KINDS.md).
  Letters and corners are the theme's.

## The room it takes

A theme's font takes the place of the standard one, so a font alone hardly makes a firmware larger. What a theme adds is
the drawing of what it changes; the standard theme leaves that code out. On the CYD, the tightest board, whose update
slot holds 2,031,616 bytes (measured with the firmware after 0.77.0):

| Theme | Firmware | More than the standard | Its letters alone |
|---|---|---|---|
| `standard` | 1,876,800 bytes | | |
| `paper` | 1,888,320 bytes | 11 KB | 4 KB less |
| `synth` | 1,906,544 bytes | 29 KB | 6 KB less |

What costs is larger letters: `THEME_TEXT_SIZE` counts twice, in the width and in the height of every letter of every
size. The app measures the letters of a theme that is a plugin before it builds
(`screen_manager/app/theme_letters.py`, `growth`) and says so when a board of 4 MB has no room for them, instead of a
build that fails.

## Offer one

The folder of a theme is a plugin once it has a `tessera-plugin.yaml` beside `theme.yaml` (docs/PLUGINS.md, "A theme").
Fonts and `drawings.h` stand in the folder and are named `${THEME_DIR}/...`, so the same folder works in the repository,
beside a screen's YAML and in the store. A font must be free to pass on: put its licence in the folder.

## In the editor

A screen that wears the theme of a plugin looks like it in the editor too. The preview is the firmware itself, and
takes the theme when it runs: the numbers of all four layers, and a pack of its letters and icons which the app makes
from its fonts for that size of glass (`theme_letters.py`). What the editor draws around it, the glass's edge and the
page's ground, takes its colours. These stay as the standard theme has them:

- a drawing of the theme's own (`own_drawings`), which stands as the form named behind `own`;
- the examples of an alert, an alarm and a doorbell in the settings, and the colours a tile can be given in the list to
  pick one from;
- a screen that names a theme in its own YAML: the app does not read that file, so it shows the standard.

## Pictures the app draws

A map and the plan of a robot are drawn by the app. For a screen with a theme it takes the theme's colours
(`screen_manager/app/theme_pictures.py`): land is `page`, a road `card` between `line`s, water, a park and the rooms a
share of the state colours, a wall `ink_soft`. A theme says nothing about them. The app knows the theme of a plugin; a
screen whose YAML names a theme itself has the standard maps.

## See it

```sh
python3 tools/render/theme_book.py guition --theme synth
```

builds the board's real firmware for this computer with the theme and photographs a whole house on it: a thermostat with
its modes, lights with a slider, a robot with its map, people on a map, music, covers, a lock, the weather, sensors, and
the cards a hold opens, light and dark. `light.png` and `dark.png` are all of it on one sheet. `python3
tools/render/run.py guition --theme synth` goes on from there and checks that nothing falls outside its card.

## How it works

The look includes the theme, before anything that is worked out from its letters (`packages/looks/shared/`). ESPHome
works packages out from the last to the first, which is why it is the last of the look's. The letters are
substitutions the shared fonts are built from. The rest is `smart_display: theme:`;
`components/smart_display/theming.py` checks it and turns what differs from the standard into `THEME_` defines, which
are constants to the compiler:

| Layer | Defines | Read by | A card asks |
|---|---|---|---|
| base | `THEME_COLORS`, `THEME_SHAPES`, `THEME_LINE_*` | `theme.h`, `theme_design.h` | `theme::hex`, `theme::corner`, `theme::card_line` |
| parts | `THEME_PARTS` | `theme_design.h`, `theme_lit.h` | `theme::dress(obj, Part::key, theme::when(lit), colour)` |
| tiles | `THEME_TILES` | `tile_arrange.h` (the sum), `tile_arrange_lvgl.h` | `arrange_tile(...)`, after the standard layout |
| drawings | `THEME_DRAWINGS`, `THEME_OWN_*` | `theme_drawings.h` | `theme_draw::as_slider(slider)`, `as_toggle`, `as_dial`, `as_page` |

With the standard theme there are none, so its firmware is the one it was, and no theme costs memory or time on the
glass.

A card never writes a corner, a line or a colour of its own. It says what a thing is and what that is in the standard
theme:

```cpp
lv_obj_set_style_radius(key, theme::corner(theme::Shape::key, ui::px(12)), 0);
lv_obj_set_style_border_width(card, theme::card_line(), 0);
theme::dress(key, theme::Part::key, theme::when(lit), colour);
theme_draw::as_slider(slider);
```

`tests/test_theme_design.py` holds that, and that the standard theme's file names every value there is.
`tests/test_tile_arrange.cpp` holds the layouts. A new role, a new state colour or a new shape therefore needs its line
there, and nothing in the Python.
