# The vacuum card

A tap on a robot vacuum's tile starts it, and while it works a tap stops it and sends it home. Holding the tile opens its
card, and so does a tap on a tile set to open it. On a board with 8 MB of flash or more the card shows the robot's map,
cleaning per room and the robot's own routines, next to its state, battery, keys and suction and water. The CYD and
the other 4 MB boards keep the card they had: the robot, its keys and its suction and water.

## What it shows

Everything comes from Home Assistant, and the card shows only what your robot offers. A robot without a map, rooms or
routines gets a card without them; nothing is greyed out that it can never do.

- **The robot.** Its state as Home Assistant names it, with its battery (from the battery sensor on its device; a robot
  without one shows none). While it cleans: the room it is in, how far it is and the floor it did, with a thin bar.
  On an error: why, in Home Assistant's words, when the robot's integration reports it.
- **The map.** When the robot's device has a map (an image or camera entity, as Roborock, Ecovacs, Neato and Tuya give
  one), the card shows it. Tessera Screen Manager cleans the map up and draws it in the screen's own colours, light or
  dark: soft colours per room, walls as lines, without the hatching and specks the integration draws. A map that is
  more like a photo is only cut and fitted. Most robots draw a new map only while they clean, so the map of a robot in
  its dock is the one of its last run.
- **Start and Dock.** The keys follow what the robot can do, as Home Assistant's own dialog does: Pause while it
  cleans, or Stop for a robot that cannot pause, or Dock for one that can do neither; Resume while it is paused; Stop
  instead of Dock for a robot that cannot go home. Locate sits beside them as a round key where there is room, else
  in the top bar.
- **Per room.** For a robot that can clean by area (Home Assistant 2026.3 and later, `vacuum.clean_area`): tap the
  rooms in the order you want them cleaned and press Start, which counts them. The rooms are the areas you linked to
  the robot's segments in Home Assistant, in Home Assistant's order, on the card itself on a larger screen or behind
  the **By area** key. With rooms on more than one floor, the view shows one floor at a time; with more rooms than fit,
  it shows them in pages. A robot with more than one map only offers the rooms of the map it is on now, because it
  skips the others. Home Assistant itself notes that not every robot keeps the order.
- **Suction and water.** The cleaning mode, the suction and the water or mop intensity, the rows the chosen mode uses.
  On a larger screen they are on the card; on a smaller one the fan key in the top bar opens them.
- **Routines.** The buttons the robot's integration puts on its device that run something (Roborock's routines from
  its app, an Ecovacs station's actions), as a list on a larger screen or behind the **Routines** key. Buttons that
  reset a consumable or change a setting are left out.

## What it asks of you

A robot that needs a hand says so on its tile: an exclamation mark on its icon and the reason in words, such as
**Water tank empty** or **Stuck**, with how many more things there are (`+2`). Red means that it stopped, orange that it
needs something. While the robot cleans, the mark stays and the line keeps showing how far it is. In a page's console
the mark is on the robot's icon in the ring and the reason under it; a reason too long for its place rolls by.

The card has the exclamation mark in its top bar. It opens the list of everything the robot and its dock ask, on every
screen, the CYD too:

- **Needs you now.** An empty water tank, a full dirty water tank or dustbin, a brush that is stuck, a robot that is
  stuck or can't find its dock, with what to do about it and the room it was in.
- **Maintenance.** Parts whose life ran out, such as the filter, with how many hours of use they are over. These are
  only in the list: they never put a mark on the tile. When only maintenance is due, the key in the bar is grey.

Where Home Assistant can do something about it, the row has a key: **Empty** has the dock empty the dustbin, **Find** has
a stuck robot make a sound, **Resume** goes on with the run, and **Done** starts a part's count again once you cleaned or
replaced it (it asks for a second tap). Roborock's integration keeps the entities of those counts turned off; turn on
the robot's "Reset ... consumable" buttons in Home Assistant to get **Done**.

Tessera shows what your robot's integration reports. A robot that can't measure a full dustbin can't show one. A dock that
is a device of its own in Home Assistant, as Roborock's is, counts with its robot.

## Linking the rooms

Cleaning per room needs the robot's segments linked to your areas, once, in Home Assistant: open the vacuum's entity
settings and choose **Map vacuum segments to areas**. Until then the **By area** view says so. When the robot's map
changes (a new map, a firmware update), Home Assistant raises a repair to link them again.

## How it fits the glass

The card grows with the screen. Square and standing glass stack it in one column: the robot with its map, the keys,
and then the rooms, suction and water and routines as long as the map keeps its room; what does not fit becomes a key
to its own view. Landscape glass puts the map at the left and the rest at the right. Low glass (a 3.5-inch landscape
board) puts the state beside the map and one row of keys under it.

## A larger tile

On a board with 8 MB of flash or more, a robot's tile two rows high (a 2x2, a 2x3, a whole page) can show more than
Start and Dock. Choose it in the editor's inspector under the tile's controls, or take the choice the grow tip offers
when you drag the tile larger:

- **Map**: the robot's map. A robot that cleans by area gets the word
  "By area" beside its keys, which opens the card on its rooms.
- **Rooms to pick**: the rooms as icons. Tap them in the order you want them cleaned, then Start, which counts them;
  each room says its place in the order. Only for a robot that can clean by area.
- **Routines**: the robot's routines as a list of names; a tap runs one.
- **Map and rooms**: the map with the rooms beside it on a wide tile, or under it on a tall one. The rooms are the
  same icons there, and plain names where the icons do not all fit (beside the map on a 2x2).

Each is offered only where the robot has it: a map on its device, routines on its device, cleaning by area.

Every one of them is laid out the same way, as a player's tile is with its cover. One line at the bottom never changes:
the robot's icon, its name with its battery, its state, and the keys at the right. Over it one ground runs to the
card's edges and holds the map, the rooms or the routines, and nothing stands in a frame of its own. While the robot
cleans, a thin line between the two says how far it is, and the state says it in numbers with the room it is in.
Nothing is written over the map.

The keys follow the robot: Start in its dock (there is no Dock key while it stands there), Pause and Dock while it
cleans, Resume and Dock while it is paused, Stop while it returns, and Stop in the place of a key the robot does not
have. A robot that is unavailable has no keys. A tap anywhere else starts the robot or sends it home
(`tile_controls::robot_tap`), but not on a tile with rooms or routines: a finger beside one meant that one, so the card
opens. The cleaning mode is on the card, which holding the tile opens, as on every tile.

### From the tap to the first metre

Home Assistant answers a start at once, and the robot takes its time: a Roborock S8 said "cleaning" 29 seconds after the
tap (2026-12-15; it left its dock after about 16, and its integration asks it twice a minute). All that time a tile that
only shows states looks as if nothing came through. So from the tap the tile says **Starting...**, its icon is alive, the robot's
light breathes and Dock stands beside it, to call it back. It ends with the first other state the robot reports, or when Home
Assistant refuses. After a minute without a sign the tile says what Home Assistant says, and "No response".

Pause, Stop and Dock say **Paused**, **Idle** and **Returning** from the tap in the same way, and have the same minute. All
of them are one wish, `optimistic::Field::ROBOT` (docs/OPTIMISTIC.md, "A command to a device"), on every board.

### A floor

Two more choices for a larger tile, for a robot without a map or whoever likes it better: **Floor** and **Wooden floor**.
The robot stands in its dock, drives lanes while it cleans and leaves them clean, stands still when it is paused, shakes
with a red light on an error and drives home. The lanes are made up: they say that it works, not where. Drag the robot out
of its dock and it starts; drag it back and it goes home. A glass of ink is not offered it.

### The robot on its map

The map an integration hands out is made new now and then: the same S8's came 42 seconds after it began and then after 53
more. Roborock also says where the robot is when it is asked. So on the **Map** faces of a tile, and on the card a tap opens, the map is the ground,
without a robot on it, and the screen draws the robot itself, at the place it said it is, with the lane it leaves. It
drives from one place to the next in the time between two answers and stands when none comes.

While it cleans and no new place comes, it turns small rounds where it was last seen, so you see that it works: from
"cleaning" until its first other place of the run, and later in a run when it was nowhere else for 12 seconds
(`vacuum_live::waits`, `STANDS`). The rounds leave no lane, and it drives off from where its round had brought it.

- **The robot's maker is asked sparingly** (`screen_manager/app/vacuum_live.py`). A Roborock's map comes through its maker's cloud, and
  Home Assistant's question for its place fetches that whole map. The cloud takes so many questions and no more, says nothing
  about it and only stops answering: [python-roborock 318](https://github.com/Python-roborock/python-roborock/issues/318) tells to stay
  away for days then, and Home Assistant itself keeps 30 seconds between two maps for it. Over a thousand questions in an evening
  brought it on (2026-12-15): three were answered, then none for half a minute, and loading the integration again changed
  nothing. So the app asks, never a screen, and one answer serves all of them: every five seconds (`PACE`), while the
  robot drives and an awake screen with its map on the glass says that somebody looks (`esphome.screen_robot`, each twenty
  seconds). The more it was asked in the last day, the slower: the first `FREE` (an hour of looking) at that pace, then a gap
  that grows to thirty seconds (`SLOWEST`) by `DAY` questions and stays there. It slows down and never stops, and the screen
  drives the robot from one place to the next in the time between two, so a slower pace draws a coarser line, not a robot
  that stands still. Nothing is asked for half an hour after three of five questions got no answer (`QUIET`),
  and none counts in the first minute and a half of a run (`SETTLING`): Roborock makes its map then, and a question waits it
  out. It does so for one or two questions as a run ends too, before its state says it goes home.
  Without questions the robot stands where Home Assistant's last picture has it, new about every half minute, and its lane is
  whole all the same. A bench that measures asks along: count its questions too.
  It lays the robot's own measure on the picture by itself: the robot in the picture and the place it says, once while it
  stands, is enough. A run finds it as well: its last places all lie on the line Roborock draws of the run (`on_line`). That is kept, and a run checks it.
  Measured on an S8 (2026-12-15, a run of nine minutes): what it says is its middle, and its places lie within a centimetre of
  the line Roborock draws itself. The difference of the two measures is a whole number of cells, so it is rounded to
  one. A pair at
  rest never moves what is exact, since Home Assistant makes no new picture once a run is over. A place each 3 s cut
  corners by up to 68 cm, which the lane from the map puts right; an answer takes a second.
  Roborock refuses the question after a long rest and in about the first 20 seconds of a run (measured on an S8,
  2026-12-15), so the first run on a map is laid by its first new picture and later runs show the robot from its first answer.
  Until the robot has said its place, or while that cannot be laid on the map yet, it stands where the integration's last picture drew it.
- The place goes out as a message of a few bytes (`{"op": "robot", "e": ..., "at": [x, y, shape]}`, in ten-thousandths of
  the picture) to a screen whose hello says `vacuum_live`; `vc.at` carries it with the tile. Such a screen's map has another
  mark and no robot (`vacuum_map.Drawing.styled(bare=True)`).
- The fourth number of `at` is how wide the robot is on the picture (35 cm in its own measure). With it the screen draws the robot
  and its lane as large as they are in the house, the robot never smaller than a glance finds; its light lies on the floor around it, and while it works waves go out from it as from an alarm that arms (`map_robot::wave`), so it is found on a floor of its own grey. A still glass has no waves.
- **The whole lane comes from the robot's own map** (Roborock draws the line of a run in it): with each new map, the cells a screen does not
  have yet (`Robots.lane`, `tell_lane`; in the same message `w`: the grid and whether it starts anew, `l`: the cells, a run of the
  whole house in under 1 KB). So the lane is whole after a restart of the screen or the app, and has the corners between two places
  and the stretch from the dock that nobody saw. The places of the last seconds complete it.
- Further than four times its own width between two places it was out of sight, as it is from its dock to its first
  answer. It is then there at once and no lane says how it came (`vacuum_live::far`).
- Roborock draws the lanes of a run in its map, between the cells. After the whole house they are a fifth of it, so
  `vacuum_map.Drawing` tells them from a room (a lane never lies along a wall and is thin), fills the room in under them, and
  takes the size of a cell from the walls.
- A robot of another integration, or one that does not answer, keeps the map as it was, with the robot in it. An
  integration that can say where its robot is gets one row in `ROBOTS`.

### A map of your own

The map a robot makes is a measurement, not a picture to look at. In the settings of a tile with the map,
**Your own map** replaces it. It belongs to the robot (its entity), not to the tile or the screen: set once, it is on every tile of
that robot on every screen, also on one you add later, and the settings say which screens those are. A robot with a map for each
floor has a floor plan for each.

1. **Download this map** gives the map as a PNG of 1536 x 1024 pixels, without the robot, on white.
2. Draw over it in an image editor, or have an image model redraw it. The request to copy there asks for the one thing that
   matters: every wall in the same place, and the whole picture in the same shape.
3. **Use my own picture** puts it on every screen that shows this robot, on its tiles and on its card. A picture in the shape of
   the download lies on the walls by itself. Any other is laid by hand: drag it over the robot's walls and set its size.

The robot drives on it as on its own map. One plain color around the house is left out, so the picture stands on the tile in
light and in dark; a room of that color stays. **Use the robot's map** takes it away again.

- `screen_manager/app/vacuum_picture.py` keeps one picture per robot and map (`<robot>~<map>.png`) in `<data>/vacuum_maps/`, with where the download lay: in cells
  of the robot's map, and in the robot's own measure as soon as that is laid on it, so a map the robot makes larger does not
  move your picture. The frame is written down when the map is downloaded, not when it is looked at.
- `api/vacuum-map/<entity>` tells what there is (GET), takes a picture (POST), its place (PUT) or removes it (DELETE); `/template`
  is the map to draw over (`?save=1` is the download) and `/picture` the one that was sent. The editor's part is
  `web/src/components/inspector/VacuumMapSection.vue` with `web/src/model/map-picture.ts`.
- A robot that does not say where it is stands where its integration's last picture has it, so it moves as often as that comes.
  A screen that does not draw the robot itself (older firmware, 4 MB, a glass of ink) gets your picture with the robot drawn in it
  (`vacuum_picture.stamp`), where the robot's own map has it, anew with each map.
- `tests/test_vacuum_picture.py` holds the app's side, `web/wasm/test_vacuum_live.mjs` what moves on the glass.

A narrow tile gives way in a fixed order: the word "By area" goes first, then the robot's icon with the battery. The
name, the state and the keys stay. Rooms or routines that do not fit end in a last place that says how many more there
are and opens the card.

The CYD and the other 4 MB boards keep the tile with its keys: ESP Screen Manager sends them the keys instead, and a
screen with older firmware gets the keys too until it is updated.

## For developers

- `screen_manager/app/vacuum_card.py`: the `vc` block of a vacuum's state message, sent to a screen whose hello says
  `vacuum_card`: the map entity and its mark, the rooms (`[area id, name, icon, floor]`) with the floors, `unmapped`,
  the routines, the error (`err`), the progress (`pg`) and the floor cleaned (`ar`). `related()` lists the entities
  whose change sends it again.
- `screen_manager/app/vacuum_map.py`: the map read once per mark and drawn per size and look; served through the
  picture port (the source `vacuum:<entity>` in a picture question, docs/PICTURES.md; an older screen's `vmap` request is read as the same question and answered with `t` `vmap`).
- `components/smart_display/vacuum_model.h`: the block on the screen and the decisions without LVGL: the keys a robot
  gets, the rooms picked in order and the template for `cleaning_area_id`, floors and pages
  (`tests/test_vacuum_model.cpp`).
- `components/smart_display/module_vacuum_card.cpp`: the card of the module `vacuum_card` (docs/MODULES.md), a
  compilation unit of its own (as media_library.cpp: the S3's literal range): its plan per glass, its views (rooms,
  routines, suction and water) and the map's picture. `module_vacuum_card.h` is what the tile renderer reaches of it.
- `screen_manager/app/vacuum_notices.py`: the `nt` block, what the robot and its dock ask (`Manager.robot_entries` finds
  the dock's device), sent to a screen whose hello says `vacuum_notices`, which every board does: the words of the list
  (`t`, `n`, `c`) and its rows (`l`: `[level, icon, title, what to do, what its key does, the key's word]`), all in the
  screen's language, so another make of robot needs no new firmware. `fitted()` leaves the last rows out when the
  message would not fit. On the screen: `vacuum_notices` in `vacuum_card_lvgl.h` and `vacuum_view.cpp`.
  `tests/test_vacuum_notices.py` holds the rules; `tools/render/run.py --only notices` renders made-up robots
  (`fake_robot.py`).
- `tests/test_vacuum_module.py` checks the block and the map; `tools/render/run.py --only vacuum` renders the card in
  every state, with a drawn map or your own (`VACUUM_MAP=<a PNG>`).
- The larger tile: `catalogue/vacuum.yaml` has its four controls (`map`, `rooms`, `routines`, `map_rooms`), each with
  `screen: {feature: vacuum_tile, else: buttons}` and `needs: {device: [...]}` for what the robot's device must hold
  (`catalogue.device_holds`, `Manager.device_has`). `components/smart_display/vacuum_tile.h` places every part without
  LVGL (`tests/test_vacuum_tile.cpp`); `module_vacuum_tile.cpp` paints it in two layers around the map's picture, which
  the tile asks for as the source `vacuum:<entity>` at the map's exact size. The editor shows the firmware's own
  drawing of the tile, from its firmware preview. `tools/render/run.py --only vacuumtile` renders every face, picks, cleaning, an error and dark.
- What moves on it: `robot_floor.h` (the floor) and `map_robot.h` (the robot on its map) without LVGL
  (`tests/test_robot_floor.cpp`, `tests/test_map_robot.cpp`), `module_vacuum_floor.cpp` paints them, takes the finger and
  keeps the clock; `tests/test_vacuum_live.py` holds the app's side.
- The editor's Preview draws the larger tile and opens the card as a screen does: it is built with the module (its
  `preview` in `modules.py`, both units), the add-on hands it the `vc` block without a hello
  (`core.PreviewFeatures` in `firmware_preview`: the features a preview of the board draws), and its map comes through
  `api/firmware-preview/image` as any screen's, in ink for a board of e-paper. `web/wasm/test_vacuum_tile.mjs` holds it.
