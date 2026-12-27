# The button tile

A button is a tile of Tessera itself (`screen.button`): a key on the glass that does what you set. It looks like a key you
can press, a face in its own colour as flat as the cards round it, with a card's hairline, standing on a low edge of the
same colour made deeper, and a finger pushes the face down into that edge. It can carry an icon, a name and a second line, each of them optional (at least one), in the middle or to
the left or the right. It takes the place of the Go to page tile: going to a page is one of the things a button does.

## What a press does

A button has a tap and, if you like, a hold. Each press does up to three things, in this order:

1. **A Home Assistant action**: activate a scene, run a script or an automation, toggle, turn on or turn off an entity,
   press a button entity, or any action with its own data (`light.turn_on` with a brightness, `notify.mobile_app_phone`
   with a message).
2. **Something of the screen's own**: go back, go to page 1, go to standby, open the settings.
3. **A page** to go to.

A press may be one of these alone, or an action followed by a page: Movie runs the scene and shows the media page.
**Ask first** makes a tap ask a second tap within four seconds before it acts; the button's second line says "Tap again"
meanwhile. That suits a garage door or a lock.

The page and the screen's own the screen does by itself, also while Home Assistant is away. The action stays in the app:
the screen tells the app of a press (the event `esphome.screen_button`, with the button's key, its tile's slot) and the
app runs the action it keeps for that tile. So an action of any size, with any data, costs the screen nothing, and a
press is checked against the layout the screen holds now: a press from an old layout or another screen runs nothing.

In the editor a press is set by a wizard, one question at a time (`ButtonPressWizard.vue`): what kind of thing (a
device, a scene, a script, an automation, a button entity, or the screen's own), which one (the house's entities by
room, searchable), for a device what to do with it (the actions Home Assistant offers for that entity under its own
names, the usual ones first, a value only when asked for), and last where the screen goes after the action. The action is
stored before that last question, which starts at staying on the page: leaving it open loses nothing. Closed, it says in
two lines what the press does. Anything else, an action and its data as JSON, is behind "Another action".

From Home Assistant, `esp_screens_add_tile` puts a button on a screen with the same option, `button` (an object, or
that object as JSON text), and its second line as `line`; a page in a press may be the page's id from the screen's
sensor, which becomes its number of that moment (`core.event_page_ids`). The sensor gives each button's `button` and
`line` back. The Claude skill (`claude_skill.py`, Settings, Claude) says how, so Claude in Home Assistant can make
buttons too (`tests/test_tile_events.py`, `tests/test_claude_skill.py`).

## On any other tile

A tap and a hold of your own choice are not a button's alone. Every other tile can have them too, by the same rules, with
the same wizard and through the same event: a temperature that goes to the page with the heating, a graph that opens
another page, a camera that turns on the porch light when you hold it. It is a choice on top of what a tile does by
itself. A tile without one behaves as it always did, a chosen hold leaves the tap alone, and the other way round.

- **The editor.** The inspector of a tile keeps its own choices under On tap (Automatic, Open control, On / off and so on)
  and has one more, Something else, which opens the wizard. On hold has Automatic and Something else. Going back to one
  of the tile's own choices takes the press away (`TilePresses.vue`, `web/src/composables/usePresses.ts`).
- **Three more of the screen's own** (`button.TILE_LOCALS`). `card` opens the tile's own card, so a tile whose hold does
  something else can still open it with a tap. `toggle` is the tile's own On / off, shown on the glass at once; with Ask
  first it is a lamp that asks before it switches. `none` does nothing. The first two exist on the tile of an entity, and
  `toggle` only where Home Assistant can switch it (`ha_catalogue.unsupported`).
- **What is on the tile goes first.** A key, a slider, a robot's rooms, a to-do item, the booking key of a calendar and a
  circle of the energy card keep their own tap; the press is for the rest of the tile. A hold is the whole tile's, but for
  the keys and sliders, which are objects of their own.
- **A page and the screen's own work without Home Assistant,** and on a tile whose entity is unavailable.
- **Ask first** says "Tap again" on the tile's second line, and over the whole card where a tile draws a face without one
  (a clock, a gauge, a picture; `button_view::ask_sign`).
- **Not on** a Go to page tile, which is its page, the bedside clock and its keys.

It is kept in the option `button`, as a button's presses are, with `tap`, `hold` and `ask` only and at least one of the
two (`button.validate_tile`). A `tap` there is the tile's tap, so `tap` and `action` of the tile's own are dropped; a
`hold` alone leaves them. A screen whose hello says `tile_press` gets the same `bt`, `bh`, `ask` and `bk`. An older one
gets the nearest tap it knows (`button.for_screen`): Perform action for an action on the tile's own entity, On / off and
View only for `toggle` and `none`, and for anything else the tile's card, never its usual tap, which could switch
something nobody meant to. Its hold is the tile's own until the screen is updated, and the inspector says so. What a
press costs in memory is in docs/TILE_MEMORY.md (`press`).

Tests: `OnAnyTile` in `tests/test_button.py`, a finger on every kind of tile in `web/wasm/test_tile_presses.mjs`, and the
inspector in `web/tests/components.spec.ts`.

## Its colour and its words

A button is neutral (the stepper's key: white by day, graphite at night, its icon in the screen's blue), pure white,
pure black, or one of Home Assistant's theme colours. The screen works out its words itself (`theme_lit.h`, `cap`), and
the swatches in the editor's inspector the same way (`web/src/model/button-cap.ts`):

- **A colour, soft** (the default): a pastel of the colour, as a card's disc has it, with the words in ink and the icon
  in the colour. The pastel is as strong as the words still read on at 4.5:1, and the icon is made deeper where it would
  read under 3:1. A soft key sits with the other cards of a page.
- **A colour, bold** (the option Bold): the colour itself, for a key that stands out. Its words and icon are white where
  they read at 3:1 at least, the rule WCAG sets for large and bold words, on the colour itself or on it made up to two
  small steps deeper, which the face then takes. On a colour too light for that (yellow, lime, amber, orange) they are
  dark.
- **Pure white and pure black** are that colour exactly, soft or bold, with dark words on white and white words on
  black.

Every key stands as high as a card: its edge is half a millimetre of glass (`foot_of` in `button_view.cpp`), with no
light from above and no shadow, and it has the hairline a card has, the card's own on a neutral key and the face's
colour a little deeper by day and lighter at night on any other, so white by day and black at night still have their
shape. Firmware 0.74.0 stood a key on a foot of 1 to 1.5 mm with a shadow, which lifted it out of the page of flat
cards round it.

On a glass of ink a button is paper with an ink rim on a low edge of ink, in any colour, and it stands still under a finger.

## A picture

On a board that draws pictures (one with PSRAM), a button can carry a photo of its own on its key's face: one you drop
on the key in the editor, paste, or add in its settings. The app keeps every photo for good in its own data
(`screen_manager/app/button_images.py`, `api/button-images`), once, as a JPEG of at most 1600 pixels on its longest side,
so every editor and every screen has them. A screen gets the photo as any tile's picture (docs/PICTURES.md, the source
`tile:<index>`): the app draws it for the key's face, the card less its edge, cut to it and darkened where the words
stand (the middle, or the side they are set to) until white words read on it at 4.5:1 wherever 99 in 100 of its pixels
there lie, softly beyond that place, so the rest of the photo keeps its light; a dark photo stays as it is. The words
and the icon on a photo are the words on a picture (CAMERA_INK), and the photo goes down with the face under a finger.
The editor shows the photo as the screen gets it, drawn by the app for the key's size; it hands the photo's address to
CSS whole (`cssUrl` in `web/src/stores/buttonImages.ts`), since a url() in a custom property is read against the built
stylesheet's folder, not the page's. A board without pictures, and a
glass of ink, shows the button in its colour.

Its name is as large as you choose (`size`), one of the text steps every screen has: S is a tile's name, M the page's
headline, L the large value, XL the large title, which the boards of 7 inches and more have (the others draw XL as L,
and the editor offers it only where the board has it). A name wider than its key rolls by, the way a tile's long name
does, its soft ends in the key's own colour (`face_under`), and ends in dots on a glass of ink; a step taller than the key's face takes the largest step that stands on it.
Without a choice a key says its name in a tile's name size, and a key two rows tall in the page's headline size where
the whole name fits. Its icon has the size of a tile's icon on every key, whatever the icon, the key's
size or the words beside it, so keys beside each other match. `icon_size` `l` (Icon size, Large) draws it one size larger,
in the big icon font, where the key's face holds it with its words; elsewhere it keeps the usual size. The big font holds
every icon on a board with more than 4 MB of flash (docs/ICONS.md, "The large size"), so the editor offers the choice only
there. `center_icon` steps a wide glyph down to the smaller keys' font in a disc; on a key it never does (`icon_box` in
`button_view.cpp`, `tests/test_icon_glyphs.py`). A key at least twice as wide as it is tall, set to the left or the right, puts its
icon beside its words.

## How it is kept and sent

Stored, a button's tile has the option `button`:

```json
{"tap": {"action": "scene.turn_on", "target": "scene.movie", "page": 2},
 "hold": {"local": "standby"}, "ask": true, "color": "deep-orange", "bold": true, "align": "left", "size": "l", "icon_size": "l",
 "image": "5857c65604db8773"}
```

In the page document a page is the page's id, in a flat layout its number from 1 (`button.ids_to_pages`,
`button.pages_to_ids`). The name and the second line are the tile's own name and `sub` (`text:...`), its icon its `icon`.

A screen whose hello says `button` gets `bt` and `bh` (the tap and the hold in words: `e` tells the app, `p3` goes to
page 3, `back`, `home`, `standby`, `settings`, joined by `+`), `ask`, `kc` (the colour as a number; none for the
neutral key, so black is `0`), `bold`, `al`, `ts` (the size, `s` to `xl`; firmware before 0.75.0 reads past it and
chooses), `is` (`l` for a large icon; older firmware reads past it), `bi` (the photo's id: the screen asks for its tile's picture) and `bk`.
A screen without it gets a button that only goes to a page as the Go to page tile it understands, and any other button as
a Go to page tile that does nothing, so it shows its name and icon and the rest of the layout is not refused.

## Where it lives

- The firmware: `button_press.h` (the words of a press, `tests/test_button_press.cpp`), `Tile::Button` in
  `runtime_model.h`, the key, its push, its layout and its colours in `button_view.cpp` (a unit of its own: in
  `main.cpp` it pushed the ESP32-S3 boards out of the Xtensa literal range, docs/RELEASING.md), the tap
  in `tile_tap_lvgl.h` (`own_press`), its colours in `theme_lit.h` and `theme_ink.h` (`tests/test_button_cap.cpp`).
- The app: `screen_manager/app/button.py`, `button_images.py`, `answer_button` in `manager/actions.py`, `tests/test_button.py`.
- The editor: `web/src/components/inspector/ButtonSection.vue`, `ButtonPressWizard.vue`,
  `TilePresses.vue`, `web/src/model/button.ts`, `web/src/model/button-cap.ts`, `web/src/stores/buttonImages.ts`, `web/tests/button-cap.spec.ts`.
- The host render of a page of buttons: `tools/render/button_pages.py` (`--dashboard`, `--photos FOLDER` with
  `KEPT_PAGES_HOST=1`), and a finger on them on every board: `tools/render/button_finger.py`; on other tiles with a press
  of their own: `tools/render/press_finger.py`.
