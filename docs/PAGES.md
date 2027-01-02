# Pages, top bars and navigation

App 0.3.1 stores each page as a complete unit: its tiles, top bar, navigation choice and stable identity. Moving a page keeps links pointing to that page. A page's number is its current position in the editor, not its identity.

## Editing

The toolbar above the pages holds **Add**, Undo and Redo, and on the right the two views, **Row** and **Map**, and a **?** with a short how-to.

### The head and the toolbar

A screen's page says what matters in one look, in two rows with one job each (`ScreenView.vue`, `LayoutView.vue`):

- **The head** says where you are and whether it is well: the screen's name, the tabs **Layout**, **Screen settings**,
  **Plugins** and, on a screen with a slot for an SD card, **Storage**, one pill for the screen's state, and **Save & send**, the only filled key on the page, which is there
  only while something is unsaved. Its three parts never lie over each other (`.main-head` in `web/src/styles/app.css`):
  the pill and Save & send take what their words need, the tabs stand right after the screen's name, and the
  name gives way first. The tabs stay where they are: in the middle of the head they moved sideways each time the pill
  changed its words or the inspector opened. Where the head is under 960 px on a wide page, which is so on a laptop while the inspector is
  open, the tabs are their icons, each with its word as its name and its tip. They are that whether or not something is
  unsaved, so the tabs do not change shape as you type.
- **The pill** says one thing, the worst that is going on (`headStatus` in `web/src/model/screen-status.ts`): the screen
  away, restarting with its update, a layout larger than its memory for tiles, one that takes 80 % of it or more,
  changes that are not sent, a layout on its way, one that just arrived. While none of that is so it is grey and says
  the screen is online and all is saved. A click opens the rest (`ScreenStatus.vue`): the connection, the count of
  pages and tiles, whether the changes are sent, and the memory the layout takes with the lines that explain it
  (docs/TILE_MEMORY.md). A new fact about a screen goes behind the pill, and becomes what the pill says only when
  someone has to act on it.
- **The toolbar** is what you can do to the pages. **Add** is the one key with colour and holds everything that is
  made: a tile (it opens the library with the cursor in its search), a section on a screen that draws them, a page, and
  **Auto layout**. Undo and Redo stand beside it without a frame (`.btn.ghost`), the view and the **?** on
  the right. A new thing to make goes under **Add**, a new view beside Row and Map; what is rare goes in the head's
  **···** menu, never as one more key in the row.

A phone keeps its own head and dock (app 0.4.40): the line under the screen's name says its state, and the dock holds
Add tile and Save & send.

### Preview

The pages in the editor show the screen; **Preview**, beside undo and redo (on a phone in the screen's menu), is the
screen to walk through (`PreviewDialog.vue`). It is the same firmware with the layout as it stands in the editor, saved or not,
and it starts on the page you are at. A tap, a hold and a swipe do what they do on the screen: the windows of the tiles
with their history, the pages, the Dock and the settings page (down from the top edge). The finger is the firmware's own
touch (`composables/useWalk.ts`), so a swipe starts at an edge and Swipe between pages decides about the pages, as on the
screen.

What a tap asks to show something, the app answers with the code that answers a screen (`preview_questions.py`,
`POST api/firmware-preview/tap`): a history, an event's details, a player's folders. What would do something at home goes
out only while **Taps control devices** is on, and that is off each time the Preview opens. Off, the window says that
nothing changed at home and the tile goes back to its true state. A new question of a card belongs in `READS` or `DOES`
there; `tests/test_preview_questions.py` fails on one that is in neither.

While the Preview is open, the firmware that draws the pages behind it rests.

### The mockup's scale

A page in the editor is a picture of a screen that may hang in another room, so inside a tile it has to look as it does
on that screen, and the page as a whole has to be comfortable to work on. The two are kept apart
(`web/src/stores/canvas.ts`):

- **The layout is the glass in the hand.** A page is laid out with its glass as large as it is in life (`lifeGlass`,
  96 CSS pixels to the inch from the board's density), the scale the mockup's letters, icons and controls are drawn
  for. So a name that fits its tile on the screen fits it in the editor, and one the screen cuts is cut here too.
- **The page is shown scaled whole** to the width that suits the editor (`pageWidth`, `pageScale`; the `.device-fit`
  wrapper in `DevicePage.vue`): at least 300 px on its shorter side, as large as in life where the room allows, never
  larger than its room, times the zoom. A 2.8 inch screen is shown about twice as large as it is, a tablet a little
  smaller, and both keep their proportions. Before, the page's boxes followed that width while its letters stayed as
  they were, so a small screen's tiles looked roomier and a tablet's fuller than the real ones.
- **What the editor lays over a tile** to work on it (the key that removes it, the handles that size it) is no part of
  the glass and keeps its own size at any scale. A tile carried by the pointer is a copy at the size it is shown at. So is everything else that is dragged: a section, a page and the Home label (`web/src/drag/`), a row of a list and a page on the map (`composables/liftedCopy.ts`).
- A size computed in the mockup's code is a layout size: `canvas.deviceStyle` and `--glass` are the layout's, and
  `canvas.pageWidth` is what a part outside the glass needs (the page to add, the map's cards). A board that does not
  say its density, and a phone, whose page is as wide as the phone, are laid out at the size they are shown at.

The library's shelf follows the same rule with a width of its own ("The library").

### The panes

A screen's page is three panes on the app's ground, the way a window of macOS has its sidebar, its content and its
inspector as planes of their own (`ScreenView.vue`, `.screen-shell` in `web/src/styles/app.css`):

- **The page**: the head and what the tab shows, a rounded card.
- **The library**: a card of its own under the page, with the ground between them. `LayoutView.vue` owns it and moves it
  into the screen's dock (`#library-dock`, a deferred Teleport), so it is no part of the page's card; mounted by
  itself, as in a test, it stays where it is written.
- **The inspector**: a card of its own beside both, from the top of the window to its bottom, there only while
  something is selected.

The card the app gives every other page (`.main`) steps back on a screen's page, so the three stand directly on the
ground beside the sidebar. A margin keeps them apart, never a gap of the grid: a pane that is not there leaves no room
behind. A narrow page keeps the three flush with the lines they had, and on a phone the library and the inspector are
sheets, so there the wrappers are no boxes at all (`display: contents`). A new pane of a screen's page goes in the
shell's grid as a card of its own, never inside the page's card.

Every pane that has a size of its own is sized by its edge, one way for all three: the sidebar's right edge
(`.side-resize`), the inspector's left one (`.drawer-resize`) and the library's top one (`.lib-resize`). The whole edge
is held, never a tab on it. A line in the accent lies on the edge under the pointer and while it is held, the arrow
keys move a focused edge, and a double click gives the size the pane starts with (`useResizeHandle` in
`web/src/composables/`). The library's edge is an element of its own before the drawer in the dock, because the drawer
cuts off what leaves its box; on a wide page it also takes the ground between the page and the library, so nobody has to
aim at a line. On a narrow page the library is held to the bottom of the window, and there its dock is what sticks:
the library fills its dock, so it has no room of its own to stick in.

**Row** is the default: the pages side by side, as you swipe through them on the screen. Drag entities from the library onto the page grid, or select an empty cell and add an entity. Each page has a header with its number, its title, a **Home** label on the Home page (drag it to another page to make that one Home: the label follows the pointer and the page it would land on is outlined) and one **···** menu: **Page settings**, **Change title**, **Edit top bar**, **Set as Home**, **Duplicate page**, **New empty page with this top bar** and **Remove page**. Every page can have different top-bar items. Copying a bar creates independent items on the chosen pages.

The title in a page's header is the page's name and a field (`DevicePage.vue`, `usePageTitle` in `web/src/composables/`): one click puts the cursor in it, and **Change title** in the menu does the same. The number beside it is only the page's place in the row, so it is the quieter of the two. On a phone, where the header is not shown, **Change title** opens the page's settings with the cursor in the title.

Page settings (`PageInspector.vue`) are groups of one question each and show no small copy of the page, which stands on the canvas beside them: **Top bar** (the page title, with the screen title that every page without its own shows one click under it, **Show a Home control on this page**, and a row that opens the bar's items), **Navigation** (**Set as Home**, **Show in navigation**, the page order, a row that says what stands at the bottom of the screen and leads to it, the page's id), on a board with the Dock **In the Dock** (below), and with the map open the page's place and links on it. The head names the page by its title, with its number under it.

The top bar's inspector (`TopbarInspector.vue`) keeps the bar in small at its head. The title chosen there shows the same fields as the page's settings (`PageBarLeft.vue`), so a title is typed where it was clicked and nothing leads elsewhere for it. Adding from the bar's **+** leaves the list of things to add open while the bar has room, so several items are one click each; a new item lights up in the bar, where a click opens its settings. **Copy this bar to other pages** is a button under whatever part of the bar is open; it takes chosen pages or every page at once, and says how many it went to with **Undo**, since they are often out of sight.

The bar in small shows the bar as the glass does: no title where the page shows none, the time and the date as words alone, and a plugin's item by its example, here and on the page (docs/EMULATOR_ARCHITECTURE.md, "A top bar item"). An item the screen never shows, such as one of a plugin it does not run, stands dashed with the reason.

#### The page bar

The page bar under a page is a way to its own settings, as the top bar is (`.foot-wrap` in `DevicePage.vue`, `PagerInspector.vue`): for every page what stands **At the bottom of the screen**, **Swipe between pages** and **Loop pages**, with a row that leads to the rest under Screen settings, and then this page's place in the row and whether a swipe, the dots and the Dock have it (`PagePlace.vue`) and on a board with a Dock how it stands there (`PageDock.vue`). The first are the screen's own settings and apply at once, as the line under them says; the last two are the same fields as in the page's settings and part of the draft. They have one name everywhere: **Dock and pages** on a board with a Dock, **Page bar** on another (`pagerName` in `web/src/editor/pages.ts`). Over the top bar and over the page bar the pointer brings a cog on the glass's corner (`.edit-mark`), where a tile has its own key, so it covers nothing; the page's header, whose free room opens the page's settings, gets a ground of its own.

What stands at the bottom is one choice wherever the editor asks it, here and under Screen settings (`PageFoot.vue`, `usePageFoot.ts`): **Page buttons**, **Dock** where the Dock can always stand (**Dock always visible**, [SETTINGS.md](SETTINGS.md)), or **Nothing**. The line under it says what the choice does, and on a screen with a Dock that a swipe up still brings it. On the screen and in Home Assistant these are two switches, of which the Dock goes first. With **Dock** chosen the canvas, the library and the places leave the Dock's room under the tiles (`footHeight` in `web/src/model/ui-scale.ts`). That room is `spacing.dock` in `boards.json`, for the glass lying down and standing up, which `tools/generate_board_shapes.py` works out as `dock_layout::band` does; `tests/test_dock_band.py` compares the two on every board.

#### The Dock

**In the Dock** (`PageDock.vue`) is in the page's settings and in those of the page bar. For a page that is not in the navigation it only says that the Dock has it no more than a swipe does. It shows the Dock in small as the glass draws it (`MiniDock.vue`): every page with its icon and its name, this page marked. A click on another page goes to its settings, and a click on this one opens its icons. A page without a title of its own is there by its number (**Page 2**), and the Home page by the screen's title, so no two pages share a name. Under it stand **Show in the Dock**, the page's **Name**, which is its title (in the page's settings the title is asked above, once), and its icon. The wizard for a new page asks for the icon and for **Show in the Dock** too (`DockField.vue`).

The Dock needs two pages to choose from. With fewer in it there is none: a swipe up goes home, and nothing stands under the tiles. The editor says so where the Dock would be.

A page always has an icon. Without one of its own (`icon` in the page document) it is automatic, and the icons open with **Automatic** first, with the icon it gives. The rule is `screen_manager/app/page_icon.py`:

1. what the page's title says, a room or a subject in any language of the app;
2. for the Home page a house;
3. the kind of tile that takes the most cells;
4. a switch, for a page that says nothing.

The app sends that icon as `dock_icon` in the page's message, beside `icon` for a chosen one (firmware 0.87.0+; older firmware reads past it). The editor reads the same tables from `page-rules.json` (`web/src/model/page-icon.ts`), and `tests/fixtures/page-icon.json` holds the cases both sides answer. A word for another language goes in the table of `page_icon.py`, then run `tools/generate_page_rules.py`.

### The library's rows

The library lists everything a tile can show: the rows come as the list is scrolled (`libraryWindow` in `web/src/model/library.ts`), and a room's number is the whole room's. A search (`web/src/model/search.ts`) takes each word on its own, in any order, in the name, the entity id, the device, the room or what the entity is: its kind in the editor's language and its device class in Home Assistant's words (`kind_words` in `core/discovery.py`). Case, accents and whether words are joined by a space, a dash or an underscore make no difference, and a match in the name stands first.

### The shell and the sidebar

On a wide page the editor is one window in two parts. The sidebar lies on the app's own ground (`--shell` in
`web/src/styles/tokens.css`) without a line of its own, and the page is a rounded card in that ground (`.main`, under
"The page as a card" in `web/src/styles/app.css`). The card scrolls by itself, so a part that sticks to the top sticks
to the top of the card, and a part that fills the height takes `--main-h` instead of the height of the window. Below
961 pixels and on a phone the page runs from edge to edge as before: the sidebar is a row above it, or a sheet from the
left.

The sidebar (`web/src/components/Sidebar.vue`) reads from top to bottom: the logo with search beside it, then where the
app goes (**Overview**, the tiles that ask for a look while there are any, **Plugins**, **Events**), then the screens,
and at the foot the manual and the settings. A screen's row starts with its picture (`ScreenMini.vue`,
`web/src/model/miniature.ts`): its glass in its own proportions with the tiles of its home page where they stand, and a
dark glass while the screen is away. The picture draws places only, never states or names, so nothing in it goes stale.
Folded to its icons, the sidebar keeps the same order and each screen is its picture. `tests/miniature.spec.ts` proves
the picture, and the Sidebar tests in `tests/components.spec.ts` the rows.

### The library

The library shows what a tile can show on a shelf or in a list, switched at its top right and remembered in the browser:

- **The shelf** (the default): every entity as one tile, the mockup's own card (`TileCard`), in a strip of the screen's
  glass for each room. The strip is a wide page of the screen: its tiles stand in the screen's own cells, each on the
  cells it takes on a page, with the glass's own gaps, at one scale, so they compare. Under every tile stands the
  entity's name on a line of its own, since a tile's own name shares its room with a slider or a curve and the name is
  what a thing is found by; on the shelf a name never rolls.
- **The shelf's scale is its own**, not the page mockup's, which follows the room a page has: a tile is laid out with the
  glass as large as in the hand (`lifeGlass` in `web/src/stores/canvas.ts`, the scale the mockup's letters are drawn
  for), so inside it everything has the proportions it has on the screen, and is then scaled whole so one cell is
  between 128 and 168 px wide (`CELL` in `Library.vue`). A small screen's tiles stand a little larger than life, a large
  one's a little smaller, and the shelf reads the same on a 2.8 inch screen and on a tablet. A tile is the same size
  whatever the drawer's height: a taller drawer shows more lines, and a low one opens at least a line high.
- **Which tile** is the view's choice (`shelfSample` in `web/src/editor/library-tiles.ts`). **Best fit** shows each
  entity at the size that suits its type best: the size its type names in the catalogue (`shelf`, docs/CATALOGUE.md
  "The library's tiles": a light as a row of two with its slider, a player as a row of two with its cover), else the
  size the tile starts at, and never higher than one row where the entity has such a size, so the shelf's lines stand
  even. **1 x 1**, **2 x 1** and **2 x 2** (the tall size where the grid has no 2 x 2) show every entity at
  that size, and one that does not take it at the largest it takes under it, so nothing leaves the shelf for the size
  it is shown at. A click puts that very tile on the marked cell or the first free one, a drag where it is let go, and
  Enter adds the result the arrows stand on as the shelf shows it.
- **All of an entity's sizes** open in a card over its tile once the pointer has rested on it a moment, and on the
  result the arrow keys stand on (`LibrarySizes.vue`): its name in full, where it is, and one cell, a row of two and two
  rows of two side by side, each as rich as the screen draws it there (the face its type is shown in, catalogue
  `showcase`, and of the control sets that fit the one with the most parts), with its cells and its controls under it. A
  light stands there filled with its light as well, and the weather as its sky, on a screen that draws them (catalogue `beside`). A
  click or a drag takes one. The card follows the pointer from tile to tile while it is open, stays while the pointer is
  on it, and goes when the pointer leaves both, the list scrolls, a tile is placed or the search changes. A finger opens
  no card: a touch places the tile, and the view's sizes are how a touch screen gets another size.
- A light shown with presets gets a first set that suits it (`starterPresets` in `web/src/model/light-presets.ts`). Only
  a tile the add-on saves is shown. The strip takes the screen's own colours, the firmware's roles
  (`web/src/model/glass-colours.ts`), as the page mockup does. A plugin's tile stands on the shelf as the plugin's own
  code draws it (docs/EMULATOR_ARCHITECTURE.md, "The page editor's own cards"); a plugin without a module for the preview
  keeps its placeholder face, as on a page. `LibraryShelf.vue` draws one entity's tile, `LibrarySample.vue` one tile.
- **List**: the entities as rows, as the library always was. A phone keeps the list.
- **All is an overview.** With no kind, no room and no search the library is every room of the house, and a home has a
  thousand entities: nobody scrolls through them, and the room wanted stood a long way down. So All shows each room by
  its first line (the tiles that stand beside each other on the shelf, six rows in the list), with a key beside the
  room's name that opens the room where it stands, "Show all 34", and folds it again (`overview`, `firstLine` in
  `Library.vue`). The room's number is the whole room's, and its extras come with the room. A kind, a room and a search
  show everything they hold, and so does a house with fewer than two rooms, which is one list.
- **A tile far from sight is its place alone** (`LibraryShelf.vue`): the cells it takes in the shelf's grid, with nothing
  in them, so nothing on the shelf moves. Its card, its name and what they watch come when a scroll can reach it
  (`useSight` `near`, about three screenfuls) and go again behind it. A library scrolled to its end so holds what is
  near, and not every tile it passed.

A device's extras stand apart, the way Home Assistant's device page puts them apart from the controls: a setting
(`entity_category: config`, such as a lamp's power-on behaviour), a reading for diagnosis (`diagnostic`) and an entity
hidden in Home Assistant. The add-on marks them (`category`, `hidden` in the inventory, `discover` in `core/discovery.py`), and the
library lists them after the rest of their room, folded under "N extras", in both views. A search finds them, after an
equally good match that is not an extra.

**Map** adds a spatial page map and links from navigation tiles to their destinations. Workspace positions belong to the editor, so arranging pages vertically does not change their order on the device. A map that is only looked at writes nothing: the places worked out for it are kept from the first change of the pages or of the map (`initializeWorkspace` in `stores/document.ts`). Reordering pages changes the device order while preserving destinations. Returning to Row removes the map connections and keeps the same pages and tiles.

**Auto layout**, under **Add** in the toolbar, makes a whole layout from the home's areas and devices, and a screen without tiles
offers it at once; it lands as one edit to undo or change (docs/AUTO_LAYOUT.md).

Explicitly adding a page opens a compact setup dialog for its title, Home control,
clock and optional Home Assistant entities. Cancelling leaves the document unchanged;
creating the page is one undo step. Dragging a tile onto a new page skips the dialog.
The new page gets a title from its shared HA area, or from its entity domain when
there is no shared area. Mixed content without a common area uses the screen title.
Suggestions are applied only at creation and never rename an existing page.

A tile is held by the cell you take it by: a large tile taken by its lower right corner lands with that
corner on the cell where you let it go, and one taken by its top left lands as before. It stays on the page under the
pointer, moved just inside it when part of it would fall off, instead of being refused (`anchorAt` in
`web/src/model/layout.ts`, `grabbedCell` in `web/src/drag/hits.ts`).

Several tiles can be chosen at once: hold ⌘ (Ctrl on Windows and Linux) or Shift and click them, drag a band with the
mouse from beside the tiles, or press ⌘A for every tile of the chosen page. The inspector then lists them, with Copy and
Remove. ⌘C copies them with every setting and ⌘X cuts them. ⌘V pastes them on the chosen page, at the empty cell marked
on it if there is one, on the same screen or on another one; another browser tab of the editor can paste them too. The
group keeps its arrangement where it fits. Otherwise the tiles fill the free places of the page in reading order, and
what does not fit goes on new pages right after it, so tiles from a large screen spread over the pages of a smaller
one. A tile larger than the grid it lands on takes the largest size that grid offers for it; a full-page tile stays a
full page. A Go to page tile that leads to a page of another screen, an entity the screen takes only once that is
already there, and anything past the screen's tile limit or page limit are left out, and the message says how many
went on. Paste, cut and removing several tiles are each one undo step. The pasted tiles stay chosen, so they can be
moved or pasted again at once.

A paste goes into a section when the marked cell is one of its cells (Paste Here in an empty cell's menu), or, with no
cell marked, when the chosen tiles all stand in one section: the group keeps its arrangement where it fits in the
section whole, else the tiles take the section's free cells in reading order from the marked cell (or from the
section's first cell). Each stays wholly inside the section and a full-page tile never goes in. What the section has
no room for is pasted as anywhere else on the page; the section does not grow for a paste, as it does for a drop
(`pasteTiles` in `web/src/model/tile-clipboard.ts`). Marking a cell puts the cursor in the library's search: ⌘V there
pastes the copied tiles while the search is empty and a cell is marked or tiles are chosen, and pastes text once
something is typed in it.

Under the list stand the settings the chosen tiles share (`web/src/editor/shared-settings.ts`,
`web/src/components/inspector/SharedSettings.vue`), under the same headings as in one tile's inspector. A setting shows
when every chosen tile offers it with the same choices: three blinds of the same kind share what a blind can be set to
(its controls, what a tap does, the small slider), and a blind beside a lamp only what any tile has (the second line,
the colour). A row shows the value the tiles all have, or the word Mixed where they differ, and a pick is written to
every one of them as one step of undo. What belongs to one tile alone stays in its own inspector: its name, its entity,
the page a link goes to, the action to perform, and what is of one entity (a favourite, a map, a calendar, a to-do
list, a meter, a template, a light's presets). The conditions of a row are those of the tile inspector
(`TileInspector.vue`): a row added there is added in `offersOf` too, or it is one tile's alone.

Contextual help uses Floating Vue through `HelpTip.vue`: a small help icon beside a label, only where the
words alone don't say it. Help icons work with keyboard focus, pointer hover and a tap; Escape or leaving the
help closes it. Errors, compatibility notices and unsaved-change status remain visible.

Menus, lists to pick from and switches use Reka UI (app 0.3.19), wrapped in `web/src/components/ui/` so every
panel uses the same few building blocks. Build a new control from Reka's rich parts, never from a hand-made list or
popup: `UiMenu` for a few fixed actions, `UiSelect` for one value from a short fixed list, and `UiPicker` (a Reka
Popover with a Combobox) for anything picked from the user's own Home Assistant, such as entities, players or areas.
`UiSegmented` (Reka's ToggleGroup, one at a time) switches between a few views or modes that all stay in sight, such
as the library's Tiles and List; the older hand-made `.seg` rows move to it as they are touched.
Such a list can run to dozens of items, so it needs a search field and a list that scrolls inside the window. When
Reka has a part for what you need (Combobox, Popover, Tooltip, Dialog, Tabs, Slider, ...), wrap it in
`web/src/components/ui/` first and use that wrapper. Some views still have a native `<select>` or a list made by hand
(its own search field and arrow keys): `web/tests/hand-made-controls.spec.ts` names each with how many, fails on a new
one, and only shrinks as a view moves to the wrappers. The inspector groups a tile's settings in five cards (Text, Look,
Size and place, Controls, Icon and color) and a page's in three (Title, Navigation, Top bar). The icons of the
editor's own controls are Material Design Icons, listed in `web/src/model/ui-icons.json`.

### The address

What is open is in the page's address, and nowhere else: the editor has one router (vue-router with a hash history,
`web/src/router.ts`, since the page lives in Home Assistant's ingress iframe where only the hash is the page's own).
`#/` is the overview, `#/screens/<inbox id>` a screen, `#/screens/<inbox id>/report` its troubleshooting report
(docs/REPORTS.md) and `#/screens/<inbox id>/icons` the icons it takes beside the fixed set (docs/ICONS.md).
`#/settings`, `#/new-screen`, `#/firmware`, `#/events` and `#/plugins` are the pages of the app, `#/settings/<part>`
one part of Settings, and `#/events/<kind>` one part of Events (`alerts`, `doorbell`, `alarm`, `calls`, or a source of signals by its id, such as `zoom` or a plugin), and `#/plugins/<shelf>` another shelf of Plugins (`boards`, what the community made); `#/alerts`,
the address of the Alerts page before Events, opens `#/events/alerts`. `#/override/<profile>` is a screen's Override
YAML (`#/override` alone says the screen has no profile), and any other address opens the overview. On a screen's
address, `?settings=<part>` opens one part of its Settings tab (see "Settings" below) and `?chat=layoutbot` its
Layoutbot chat (docs/LAYOUTBOT.md, "Where the chat stands"). `tests/test_editor_addresses.py` holds this list to the
routes of `web/src/router.ts`. A reload opens the same again once the inventory has arrived (the session follows
the address, `followAddress`), the browser's Back and Forward walk through what was open, a link to a screen can be kept, and the addresses from before the router (`#settings`)
still work. Home Assistant's sidebar shows the editor in a frame whose address nobody sees, and makes it anew on a
reload at the bare address: the route is mirrored into the hash of Home Assistant's own address
(`/app/<slug>#/screens/...`, which can be copied), kept in the tab as well (`sessionStorage`), and a frame that starts
at the overview goes back to what that hash or the tab says (`restoreKeptRoute`). Leaving a screen with unsaved changes by the address bar asks the same question as the sidebar does
(`router.beforeEach` in the session store), and a no leaves the page and the address where they were. Code never reads
or writes `location.hash`: a view is opened with `ui.go()` (the route names the pages know, `""` being the open screen
or the overview), a screen with `session.select()`, an override with `ui.openOverride()`; what is open is read from
`ui.route`, `scr.selected` and `ui.overrideProfile`.

### Pages of parts

A page that holds many things is a page of parts, the way Home Assistant's own Settings are: the app's Settings, a
screen's Settings tab and Events. Each opens on a list of its parts, one row per part with its icon, its name and one
line of what is set now, and a row opens its part as a page of its own, with the way back to the list above its title.
The look is Home Assistant's too: one column of 600 px in the middle of a wide page, the rows in a few separate cards,
each part's icon white on a round colour of its own (`PART_LOOK` in `settings-parts.ts`: every part's icon, colour and
card in one table; the `--tone-*` tokens in
`styles/tokens.css`). A part is in the address, so a link, a reload and Back reach it.

It is one design system, in `web/src/model/parts.ts` and `web/src/components/parts/`:

| Piece | What it is |
|---|---|
| `PartRow`, `cardsOf` (`model/parts.ts`) | a part as its list shows it (icon, colour, card, title, summary, badge), and the rows in their cards |
| `PartsPage.vue` | a whole page of parts: its title and intro over the list, or an open part with the way back; the key that leaves |
| `PartList.vue` | the cards of rows, with a slot for one control of a row's own |
| `PartLink.vue` | one row |
| `PartHead.vue` | the head of an open part: the way back and its title |

| Page | Parts | Address |
|---|---|---|
| Settings (`AppSettingsView.vue`, a `PartsPage`) | Updates, Builds, Language & region, Plugins, Layoutbot, Drawing the tiles (whether the app draws them ahead, and who draws them in this browser: docs/EMULATOR_ARCHITECTURE.md, "Who draws" and "Drawn ahead"), Home Assistant | `#/settings/<part>` |
| A screen's Settings tab (`SettingsTab.vue`, `PartList` and `PartHead` inside the screen's tabs) | Display, Standby & night, Screensaver, Lock, Navigation, This board, Help | `?settings=<part>` on the screen's address |
| A screen's Storage tab (`StorageTab.vue`, docs/STORAGE.md) | Photos, one per plugin that keeps something, Other files | `?storage=<part>` on the screen's address |
| Events (`EventsView.vue`, a `PartsPage`) | Alerts and Doorbell (fired by an automation), Zoom and every plugin that tells or does something for automations ([SIGNALS.md](SIGNALS.md)), Alarm and Calls (followed by the screens) | `#/events/<part>` |

A part that has nothing on this app or this screen (Language on an add-on without languages, This board on a preview
screen) has no row, and its address opens the list. The rows of the screen's own settings are `SettingRows.vue`, which a
part shows by key, so the editor groups them by what a person looks for while the screen's own settings page keeps the
groups of `settings_screen.h`. The screensaver is a part of its own for that reason: people look for it by its name,
and inside Standby & night nobody found it; Standby keeps a row that leads to it. Its row says which steps are on and
have something to show, and the part opens on the clock as the glass will draw it where the clock is what the screen
shows at rest. A row may carry one control for what people change most there, so that needs no page:
dark mode, on the row of Display, with its name beside the switch. A setting ⌘K finds opens its part and marks its row. Leaving the Settings tab takes the
part out of the address again, in place, so Back does not walk through it. Events says of each part what Home Assistant
has: its automations of Tessera, its alarm panels, the ring a call plays, read from the stores the parts read too
(`stores/automations.ts`, `stores/alarms.ts`, `stores/sounds.ts`), so a change in a part shows in the list at once.

A page that grows gets one more part, never a longer page; a new page that holds many things is a `PartsPage`. A new
card goes in the part it belongs to, and a new part needs a good reason: its name in the list, an icon of
`web/src/model/ui-icons.json` (`tools/generate_icons.py` puts a new one in the editor's font), its icon, colour and card
in `PART_LOOK`, a summary line made of what is set, and its texts in every language.

### Menus

Everything you do to a thing as a whole, as opposed to its settings, is in one menu, and that menu is the same in two
places: behind the thing's ··· and on the right mouse button on it (`UiContextMenu`). Its items live in one component,
so the two never differ: `TileMenuItems` for a tile, `PageMenuItems` for a page. A new action goes in that component
and shows in both places. The mockup holds one menu per page (`DevicePage`), which shows the items of what is under
the pointer, so a page of many tiles carries one menu, not one per card.

- The right mouse button chooses the thing first, as a file manager does: a tile that isn't chosen opens in the
  inspector, and a right click on one of several chosen tiles keeps them all and offers what works on all of them
  (copy, cut, remove).
- What a thing gets: a tile, the tiles chosen together, an empty cell (add a tile there, or paste there), the page
  anywhere else on it, the top bar's items in the bar at the head of its inspector, and the screensaver clock's row.
- A menu that closes gives the focus back to its button, unless an item put it in a field (Rename, Change title) or
  another menu took it (`components/ui/menu-focus.ts`, for `UiMenu` and `UiContextMenu` alike).
- The order is always the same: what changes the thing (rename, its entity, its data), then where it stands (move to
  a page), then the clipboard, and Remove last in red, with a line between the groups. A key that does the same
  shows on the right (`⌘C`, `⌫`).
- A menu holds actions, never settings: a choice with a value (size, colour, display) stays in the inspector, and a
  tile's size stays with the handles on its card.
- The right mouse button is the mouse's alone. A finger held on a tile or a bar item drags it, so on a touch screen
  the ··· is the way to the menu.
- Under a finger (`@media (pointer: coarse)` in `web/src/styles/app.css`) a menu's rows are 40 px tall and the menu
  takes the room the window has before it scrolls.

### What is open over the page

What opens over the page stands apart from it, in the light look and the dark one:

- A sheet, a dialog, a wizard and the search dim the page behind them with one colour, `--dim`
  (`web/src/styles/tokens.css`). A new one uses that token and writes no colour of its own. A `<dialog>`'s backdrop
  names a fallback beside it, since an older browser's backdrop does not read the page's tokens.
- A popover (a menu, a list, a picker, a tip: `.ui-popover`) has no dim. It has a line around it, and in the dark look
  its own greys a step lighter than what it opens over, set on `.ui-popover` so everything inside it reads them. It is
  never wider than the window.
- A toast shows above the phone's dock, and at the top of the window while a sheet is open, so it stays clear of the
  sheet's keys. A sheet at its full height therefore starts 48 px from the top (`.app.phone .library`, `UiSheet`'s
  `TOP`): the toast never lies on the sheet's head and the key that closes it. A tap on a toast's words sends it away.
- The smallest keys (a tile's remove key, a switch, a help key) keep their look and get room around them that takes
  the tap, under a finger. Such a key is the box its room is placed in (`position: relative` or `absolute`): the bot's
  key in the phone's dock was not, and its ring, placed in the dock instead, took every tap meant for Add tile and
  Save & send (docs/LAYOUTBOT.md, "On a phone").

### The welcome

The first time the editor opens in a browser it shows what the screens can do, so a new house sees more than a row of
switches: the welcome tour (`components/WelcomeTour.vue`). A window over the page with a 10-inch screen on the left and
its words on the right: a welcome, one idea per step (`model/welcome.ts`), and a last step that starts the first screen,
or the editor in New screen's other way (`#/new-screen?try=preview`), or with screens already closes. Back, Next, the
dots, the arrow keys and the welcome's chips walk through it; on a phone it is a sheet from the bottom.

- It opens by itself once per browser, as soon as the add-on has answered (`App.vue`), for a new house and for one that
  updated alike. It counts as seen when it opens (`esp-screens.welcome-seen`), so a reload in the middle of it does not
  start it again. **Ideas** in the sidebar and the palette open it again (`ui.openWelcome`).
- The pictures are the firmware's own: `tools/render/welcome.py` (`SHOTS`) and `tools/render/showcase_frames.py --tour` (`TOUR`,
  the README's own pages) name the renders of the 10.1 each idea shows and write them to `web/src/assets/welcome/` as
  WebP (their docstrings have the recipe). The entities are made up with every feature
  Home Assistant gives their kind, and covers and camera pictures are photographs free under the Unsplash License
  (`tools/render/covers.json` and `showcase.json`, with each photographer), or covers of THNDR, used with permission;
  no other record's artwork is shown. Only the cinema plugin shows real
  films with their TMDB posters, as it does on a screen. When the firmware draws a card
  of the tour another way, its picture is rendered and exported again.
- An idea's words are `editor.welcome.ideas.<id>` (a label, a title, a line, and what it needs). A new idea is an entry
  in `IDEAS`, its picture in `SHOTS` or `TOUR`, and its words in every language.

## Home and detail pages

Choose any page as Home. Home controls, automatic return and return on standby use that destination. Existing Home settings and entity identifiers stay compatible. The **Back to Home automatically** setting (internally still named "Back to page 1") returns to the configured Home page, and so do the home button in the top bar (the Tessera logo) and a swipe up from the bottom edge; existing entity names and IDs are retained so automations keep working.

Every page initially participates in the bottom paginator and sequential swipes. Turn off **Show in navigation** to opt a page out. Links and the existing numeric Show page action can still open it. Numeric actions follow the current editor order; links stored in the layout follow stable page IDs.

### A page's id

Every page has an id of its own, sixteen hex characters made when the page is made (`PAGE_ID` in `page_layout.py`). It stays with the page however the pages are ordered and whichever others are removed, a copy of a page gets a new one, and it ends with the page. A page's number is only its place. So whatever names a page from outside the layout names it by its id:

- **The screen's `show_page` action** takes the id or the number as its `page` (`page_protocol::ask`, `Pages::asked`; firmware dev). The screen already holds every page's id, from its page message. An id that is no page of the layout opens nothing and leaves a line in the log; it never opens another page. A number opens that place, as before. `page` is text so that it takes both: Home Assistant hands a number in an automation over as text.
- **The layout sensor** (`sensor.esp_screens_<node>`) lists the pages as `page_list`, each with its `number`, `id` and `title` (`page_list` in `page_layout.py`, `layout_snapshot` in `core/snapshot.py`).
- **The tile events** take an id wherever they take a `page` or a `from_page` (`event_page_ids` in `core/tile_events.py`), and refuse one that is no page of the screen.
- **The editor** shows the id under a page's settings, with Copy id.

The Claude skill tells an assistant to use the id (`claude_skill.py`, "Open a page on a screen"). `tests/test_page_protocol.cpp` proves that an id keeps naming its page when a page before it goes, and `tests/test_show_page.py` the action, the sensor and the events.

A page can ask the screen's code before it opens ([LOCK.md](LOCK.md)). What locks goes by the page's id and is not part of
the layout.

An excluded page is a detail page:

- With the bottom bar enabled, that strip shows **Back**. It reserves the same space on all pages, so navigating does not resize tiles.
- With the bottom bar hidden, a left chevron replaces the top-bar Home control at the same visible height, with the same touch target and title position. Back works even when the ordinary Home control is disabled.
- Back follows the route used to reach the page. Nested routes keep at most eight page IDs. Deleted destinations are skipped, and an entry without history falls back to Home.
- Home clears that route. Sequential swipes stay within included pages and do not turn a detail page into a shortcut through the paginator.

A single-page layout retains the existing absence of a bottom strip. Device grid dimensions and tile capacity remain authoritative. They cannot be overridden per page.

## Tile sizes

A tile has one of the named sizes in `catalogue/_tile.yaml`: `single` (one cell), `wide` (two cells side by side),
`tall` (two cells stacked), `square` (two by two) and `full` (the whole page). Any other rectangle smaller than the
grid is a span such as `3x2` (columns × rows, app 0.4.32, firmware 0.19.0+). A screen names the spans its grid takes in
its hello (`tile_sizes`), and the add-on never sends a size the screen did not name (`core.TILE_SIZES_ON_SCREEN`,
`core.span_offered`).

A hello from the add-on to a screen it has no tiles for yet carries `"empty": true` (app 0.4.74). The screen's starting
screen then stops waiting for Tessera and says how its tiles are chosen, in three steps (firmware 0.45.0). The first
layout's hello leaves the field out, and older firmware reads only the request.

A tall or square tile reserves two rows, including their normal gap. Tiles cannot overlap or extend beyond a page, and the screen's tile capacity does not change. If there is no free rectangle during resizing, the previous size and position stay intact.

Hover over a tile or focus its edge handle to resize it. The right handle changes width; the bottom handle changes height. Handles offer only supported sizes that fit at the current position without moving neighbours. Drag to preview, release to apply, or press Escape to cancel. Arrow keys work on a focused handle. Each completed resize is one undo step. A tile that grows gets the richest controls its new size has room for, and a tip beside it lists every set that fits, so you can keep that one, pick another or choose none (docs/CATALOGUE.md, "A tile that grows"). Full-page cards retain their existing inspector setting and do not have edge handles.

Most kinds reuse existing designs. A tall tile (1 × 2) keeps the single-column design, including its optional slider or graph. A square tile (2 × 2) keeps the double-width design and its direct controls. Some kinds use the height (app 0.3.8, firmware 0.3.3): a weather tile of two rows lists the days under each other with a low-to-high bar, and a thermostat shows its temperature between − and + with a mode bar under it. A **Live picture** fills its tile on every size (app 0.3.13, firmware 0.3.7). Extra height does not force a full-page design. Moving, copying, exporting and undoing keep the rectangular footprint with the tile.

Taller standard tiles extend the existing header. Media uses the selected playback or volume controls below track information. Selecting **Album cover** uses the artwork as a dimmed background on boards that support pictures, on every size: a card of one row has it behind its name and state too, its words light and its icon in a dark circle (older firmware put it in the icon's place). While nothing plays, a player whose library has covers shows them there, darkened: two along the shorter side of a taller card, one strip as high as the card on a card of one row (`rest_mosaic.py`). A thermostat of two rows shows its temperature between − and + and a bar with one segment per mode (the active one filled; an airco shows heat and cool first, the rest behind "…"). Off is not on the bar: a tap on the tile's circle turns the thermostat on or off (firmware 0.3.3). Light brightness and other sliders reuse the existing large controls. Unavailable entities keep their unavailable state and their detail action.

Controls remain an explicit choice in the tile inspector. Increasing height preserves a previously selected group and does not enable a default group on a previously unconfigured tile. There is one selected group per tile, and additional height alone does not combine playback with volume. Two choices are combined groups on purpose: climate's **Temperature − / + and mode keys** (on a tile of two rows or more) and a cover's position or buttons with **Slat tilt**. Single-row tiles and existing full-page designs keep their original renderer; only the album cover lies behind a single-row card too.

A thermostat's tile says its mode, the temperature it is set to and the room's temperature under its name: "Cool · 19° · Now 22.5°" (firmware 0.68.0, `tile_controls::climate_tile_line`). While the second line is **Automatic**, chips under it choose the parts: **Mode**, **Action** (what it is doing, Home Assistant's `hvac_action`), **Set to** and **Now**. The choice is kept in the tile's second line as `show:` and the parts in that order (`show:mode,now`), and the three parts a thermostat says by itself are stored as nothing at all. A thermostat that is off says Off and, when chosen, the room's temperature. Where the tile's own − and + show the temperature it is set to, the line leaves it out, and a tile too narrow for the whole line drops the room's temperature first, then the mode (`tile_controls::climate_tile_shorter`), so the temperature it is set to stays readable beside a long word for the mode. A screen with older firmware reads `show:` as Automatic and says its own line.

A tile's name and its second line roll by when they are too wide for the tile: LVGL's own circular scroll, after a short reading pause and with a pause each round, each round easing in and out (gently off, quickest midway, slowing to a stop where it began: `marquee_ease`), and they stand still when they fit (firmware dev, `Tile::name_scroll` and `Tile::sub_scroll`, the same `marquee()` a player's title uses). Two switches under Second line turn each off, **Roll a long name** and **Roll a long second line**; only the off choice is stored, as `name_scroll` and `sub_scroll` set to `off` (in the page document `labelScroll` and `subtitleScroll`). Off, the name ends in dots and the second line takes its shorter wording or dots, as before; a line that rolls keeps all its words, so it takes no shorter wording. A big number never rolls: it takes a smaller face. A rolling line ends softly instead of being cut (dev): over a band of about 3 mm at each side the words fade into the card (`marquee_edges`, a gradient in the card's colour drawn over the label), at its end while it waits and at both ends while it rolls, the leading band growing in and out with the roll so no letter pops. A line that stands on a picture of its card (an album cover, a camera, a favourite) keeps its cut, since a band in the card's colour would smear the picture (`on_picture`). A graph on a tile ends the same way: it fades in at its left and out at its right (`extra_edges`). A glass of ink shows neither. Each fade is one line of a pixel a step at its own share (`soft_edge`): a gradient from solid to clear rounds down on the 16 bits a panel takes and left a dark edge (12-09).

A graph on a tile is an illustration of the trend, not the values (12-09): its averages are gentled (a Gaussian one average wide, `graph_picture::place`), a monotone curve runs through them and one even, light tone lies under it, without a fade towards the bottom, which 16 bits show as bands. A board with PSRAM draws it as a picture of its own, the curve computed between pixels and every pixel mixed by how much the line and the area cover it (`graph_picture.h`, drawn again only when its points, size or colours change); a board without (the CYD) draws the same curve with LVGL's line through rounded points a few pixels apart, and leaves the picture's code out. The open card's graph is the values themselves: a monotone curve through every average, nothing gentled. `tools/render/graph_study.py` draws the graphs before and now in RGB565, as the glass does. The editor's mockup rolls them the same way (`MarqueeText`). with the same soft ends A screen with older firmware reads neither option and ends both in dots. `tools/render/run.py <variant> --only marquee` draws a rolling line and name and the same two with their roll off on the host, frame by frame (`marquee-NN.png`, the times in `marquee.txt`), and warns when nothing moved.

The layout measures the available content rectangle, active fonts and physical touch sizes. Optional text gives way before touch targets. A control group that cannot fit an unusually dense custom grid is left in the detail view instead of drawing overlapping buttons. Source artwork is cropped, dimmed and rounded by the add-on at exactly the tile's pixels, one picture per tile (docs/CAMERA.md, "A picture per tile"), and each picture is bounded by the size cap on its own; a missing or changed picture returns to the normal tile palette. The editor fetches prepared pixels through its relative Ingress API, never a Home Assistant token or source URL.

Update the screen before choosing a taller size. Its supported sizes are negotiated, separately from the page protocol. The add-on checks them before starting a replacement, so a saved rectangle cannot be silently reduced on an older screen. The storage version and migration path are unchanged.

Add-ons older than 0.3.1 cannot read version 2 storage at all, so going back needs the pre-upgrade backup (see Storage and recovery). There is no public 0.3.0 release: it was the internal page-owned development round, and its test results are linked below.

## Sections

A section is a block of cells on a page's grid, like one large tile, with a title, an icon and a soft panel behind its
tiles; its tiles stand inside it. A page's other tiles are loose: they stay on the page's own cells, gaps and all,
exactly as before sections, and never reflow. A section never holds another section. Only screens of the full tier
draw sections (docs/MODULES.md, module `sections`); the editor offers them nowhere else, so a CYD or another board
with 4 MB of flash gets none of it.

A section is for grouping: what the app proposes by itself (a first layout made for a screen) puts two or more cards
in each section and leaves a lone card loose. A user may still make a section of one card, or keep one; nothing warns
or refuses it.

**The look** (`components/smart_display/module_sections.h`): the panel covers exactly the section's cells, the
`SECTION` role, its corner the card's radius plus the padding. The title stands in the panel's top, in the tile name's
font and ink, its capitals as far from the panel's top as from its side; its icon from the small icon font stands
before it, centred on the capitals; the summary, one entity's state in the words of the top bar, stands at the title's
right end in the small grey font. A section can stand out (**Contrast background**, off unless chosen): its panel takes
the page's opposite, `SECTION_CONTRAST`, and its title, icon and summary `SECTION_CONTRAST_INK`; its tiles keep their
own cards. With **Tiles in contrast too** (beside it, off unless chosen) the whole section is a piece of the other look:
its panel, its words and its tiles' cards, dark on a dark panel by day and light in Dark mode. The firmware gives each
card its look and what lies behind it where the card is placed on its own page (`sections::place`), paints the card in
that look through `CardScope` (docs/THEME.md, "A card's look") and trades the shared paints on its objects for their
copies in the other look when it changes look (`theme::restyle_card`); the editor shows the firmware's own drawing, and
turns only its empty cells in such a section (`OTHER_LOOK` in `web/src/model/sections.ts`). A picture on a card in a section (an album cover, a
camera, still or live) rounds its corners over the section's panel, the dark one in contrast, never over the page
(`runtime_tiles::card_ground`): a cover asked over the page left a light frame around its card on
a contrast panel. The editor draws the same from `boards.json`'s `section` metrics, so a page built in the editor is the page
on the glass.

**Room.** Adding a section changes no tile outside it: the page's rows stay what they are, and a loose tile keeps its
full height. The room the title takes (the header: the title's top, its line and a gap) and the padding under the last
row come out of the section's own tiles, shared evenly by its rows, so every tile inside is the same height and the
panel's top and foot stay on the rows beside it. A tile of rows `k1` to `k2` of a section of `n` rows gets the margins
`header - k1·d` above and `(k2 + 1)·d - header` below, `d = (header + gap) / n`, rounded half away from zero in whole
pixels, and the grid's gap at the section's sides (`section_layout.h inside`, `tests/test_section_layout.cpp`; the
editor's `insideMargins` in `web/src/model/sections.ts`, `web/tests/sections.spec.ts`, the same cases). A section one
row high leaves its cards the least room: where that is too low for a card's name and state as two lines, they share
one line, the state at the right (docs/RESPONSIVE.md, the head of a card; `tests/test_editor_parity.py` holds the
firmware and the editor to the same boards and the same pixels).

**Making and changing a section** (editor):

- Choose tiles (⌘ or Ctrl and a click, Shift and a click, or a frame drawn over the page) and click **Make a section**
  beside them, or in the drawer of the chosen tiles, or in their menu. A name field opens at once and the page shows
  the section while you type; Enter makes it, Escape leaves everything as it was. Tiles that fill a rectangle become
  that block where they stand; any other choice gets a block at its first tile, as wide as the choice, its tiles in
  reading order, and loose tiles in the way move aside as a drag moves them.
- Or start from nothing: **Add a section** stands at the top of the library (so a click on an empty cell offers a tile
  or a section in one place), in the right-click menu of an empty cell (**Add a section here**) and in the page's own
  menu. The new section is empty, two by two where that fits around the cell (else two by one, one by two or one cell;
  without a cell, on the page's first free cells), nothing moves, and its drawer opens with the name selected to type
  over. Its empty cells take tiles as any cell does (`emptySection` in `web/src/model/sections.ts`).
- A tile dragged onto a free cell of a section lands there; dragged onto one of its tiles, or onto a full section, it
  takes that place in the section's reading order, the tiles after it move on, and the section grows by rows, or wider
  where the page has no rows left, the loose tiles in the way making room. From the library, from the page and from
  another section alike. A tile dragged out of a section is loose again.
- A section is dragged by its title row, as one block; loose tiles in its way make room. The grips at its right and bottom
  edges make it wider, narrower, taller or lower; a section that gets too narrow for its tiles lays them out again in
  reading order. A click on the title row opens its drawer: name, icon, summary, contrast background, size, and Remove section (its tiles stay,
  loose, where they are) or Remove section and tiles. A click on the title names it in place.
- Hints, never blocks: loose tiles beside a section get the offer to make them a row of their own above the sections,
  and on a grid of three rows or fewer the drawer says how high the tiles of a section become.

**A grid change or a turn** (`adaptGrid`): a section takes part as one unit of its cells. It keeps its place where
the new grid has it free, else goes whole to the first free place of its page, else to a new page after it; only a
section wider than the new grid gets narrower, its tiles laid out again in reading order, and one taller than a page
then continues as a section of its own with the same title and icon.

**The document.** A page keeps every one of its tiles in `tiles`, each at its own cell, exactly as before sections, and
may have `sections`: each with its `id`, `title` (at most 48 bytes), optional `icon`, `summary` (an entity), `contrast`
(true) and `contrastTiles` (true, only beside `contrast`), and its `placement` on the page's grid. A section holds no
tiles of its own. A tile belongs to the section whose block it lies in, and that is said in one place per side:
`page_layout.section_of` in the add-on, `sectionOf` in `web/src/model/page-tiles.ts` in the editor. So nothing that
counts, finds or checks a page's tiles has to know sections, and a tile's section is never said twice. A tile stands
wholly in one block or wholly outside every block, never across an edge, and a tile that fills its page stands in none.
A page without sections has no key, so a layout from before sections is unchanged, and so is every message and
revision a screen gets for it (`tests/test_sections.py`). A tile's slot is its own cell, whatever section it is in.

Sections first kept their tiles inside themselves, placed from the block's corner (on dev from 2026-11-15, never
released). A store written that way is read once, kept beside itself as `screens.v3.backup.json`, and written in the
form above (`page_layout.flattened`, `layout_store`).

**The protocol.** A screen that draws sections says `sections` in its hello's features. Its pages' messages then carry
`"sections": [[column, row, columns, rows, icon, title, summary, options], ...]` (options as bits: 1 the contrast, 2 its tiles in it) for a
page that has some, and a summary that
changes comes as `{"op": "sums", "p": page, "t": [...]}`. A screen without the feature gets the same tiles in the same
cells, without the sections; the editor says the screen needs an update to show them. A screen that starts to draw
sections gets the layout again with them (the revision counts the feature only for a layout that has sections).

The screen takes a page's sections whole or refuses the page with "Error: sections": a list that is not one or has more
than sixteen, a section of fewer than six fields, a place that is not a number or leaves the grid, two sections over each
other, a section without a title. A `sums` update needs one text for each section of its page and changes nothing
otherwise. `tools/render/sections.py` sends each of these to the real firmware on the host as the add-on's Sender sends
them (its receiver round), with a layout from an app that knows no sections and back.

## The console and the widget column

Besides sections a page can have two places of its own, each once: the **console**, a block across the top that holds
one to four instruments (a ring to turn, with what it is and its keys), and the **widget column** at the left, called the
sidebar in the editor, which holds things to read. Both are kept in the page's `sections` with a `place` (`console` or
`widgets`) and no title; a console has `light` when it is light instead of dark. They are off unless somebody turns them
on. An empty console shows its ground, so turning it on is seen at once.

**How large they are** follows from the glass in millimetres and is never chosen (`spot_rule.h`, the editor's
`web/src/model/places.ts`): an instrument is at least 30 mm wide, so a 4-inch board has two and no board more than four; the console takes
the first rows that are 28 mm high together; the column needs a glass 145 mm wide and takes the first columns that are
52 mm wide together, over the page's whole height. With both, the console stands beside the column. A glass without the
room is not offered the place, and one with 4 MB of flash has neither, as it has no sections.

**What goes in.** The console takes what is turned or switched: climate, lights, media players, vacuums, locks and
covers. The column takes what is read: the clock, weather, calendars, to-do lists and sensors. A plugin's tile says in its
manifest where it may stand (`places`, docs/PLUGINS.md); one that names the column alone is offered nowhere else. The
add-on refuses only a block that cannot stand there (`page_layout.py`), never a kind, so a page made by hand still opens.

**How they are drawn** (`spot_view.cpp`). The instruments share the console evenly in reading order, whatever their
cells. The line under a ring keeps air at both sides; a longer one rolls by (`rolling_line.h`), with dots on a still
glass. A robot that needs something has the badge of its tile on its icon and says it under the ring (docs/VACUUM.md). The top
bar lies on the console. Widgets have no cards: words, lines and pictures on the page itself, a hairline
between them. A clock and the weather have the looks a card gives them as well (`display`), drawn in the column's own room
without a card (`tile_faces_lvgl.h`, `in_column`); not those that are a ground themselves (the LCD, the flag, the sky)
or the small ring beside a name.

**In the editor** the gear on the page's top right corner turns them on and off, sets the console's background, and opens
the settings of the top bar, of the Dock and paging, and of the page. Turning one on takes the page's own tiles
that belong there; what no longer fits beside it goes to a page of its own, with an Undo. While a place is chosen the
library shows what it takes, each as the firmware draws it there: a ring on the console's ground, a widget as wide as the
column (`sampleBlock` in `web/src/model/places.ts`). A tile that does not belong there is refused with the reason, and the library then shows what
does. A tile dropped on a ring of a full console swaps with it. A ring moved within
the console takes the seat it is let go on, and with the sidebar turned off the console runs along the whole top again. A widget has one width, the column's, and any
height the others leave. Moved within the column, a widget takes the row of the one it is let go on, or the free rows
it is held over; while the pointer is still on the widget itself, its own upper or lower edge says where it goes
(`inColumn`). A clock or the weather that comes into the column starts with the column's own words, and **Display** in its
settings offers the others (`looksInPlace`, `lookInColumn`). Every landing goes through `landing()` in `web/src/editor/places.ts`
(`web/tests/places.spec.ts`).

## Updating at different times

Update the add-on and screens in either order. Screens are negotiated individually.

| Add-on | Screen | Behaviour |
| --- | --- | --- |
| Older | Older | Existing behaviour |
| 0.3.1+ | Older | Compatible layouts keep working through the add-on's older wire format. The editor asks to update that screen before enabling independent bars, a different Home target or pagination exclusions. |
| Older | 0.3.1+ | The screen displays a configuration problem asking to update the add-on. New firmware carries no old layout decoder. |
| 0.3.1+ | 0.3.1+ | The latest saved layout is sent and activated automatically. No second Save or activation button is required. |

An unsaved editor draft remains a draft during an update. Updating one screen does not change the capabilities of another. A firmware downgrade cannot represent features its version never supported; the saved document is retained instead of being flattened.

The add-on checks the saved layout before installing new firmware. An external firmware update cannot perform that preflight. Missing grid information or invalid old references are shown as specific migration problems and must be resolved before that layout can activate.

## A hello

The app opens every session with a hello, and the screen answers with a new lease (`page_protocol::Transfer::grant`).
That happens each time the app starts: after an update, a restart or a rebuild. A hello alone costs the glass nothing.
The layout the screen holds stays whole and its values stay trusted, because nothing has said otherwise: while the app
was gone the screen already kept them for its keepalive, and between the hello and the session's begin no value can
land, because the old lease is refused and the new one is not yet begun. The begin then decides:

- **The same layout** (the same revision) is `Begin::unchanged`: nothing is drawn again and no value turns grey.
- **Another layout** is `Begin::replace`: the screen holds no whole layout until its last tile, the loading cover goes
  over the glass, and the new layout comes in whole, as any new layout does.

`begun` says only that the lease has had its one begin. What decides whether the screen shows a whole layout, and
trusts its values, is `Transfer::whole()`: the transfer is active and the model has every tile. `fresh()` (values and
actions) and `navigation_ready()` (turning pages) both ask it. Before firmware of 2026-11-16, `fresh()` also asked for
`begun`, so each start of the app greyed the values for a moment and drew every card twice. The host render's
`hello_again` round proves the rule with a second sender over the same screen.

On glass (2026-11-16): a Waveshare ESP32-P4 10.1 inch (chip revision 3.2) with one Home Assistant and one app, a
layout of three pages with a live camera tile on the glass, its whole log read over the API. The app was stopped and
started again twice, and each time the log was watched for a minute after the screen had its layout again. Neither time
did "the feed is no longer fresh" or "every card drawn" appear, while the log kept coming (69 lines in the second
minute, among them the camera tile's stream starting again about a quarter of a second after it was asked). Before the
change, the same restart on the same board logged "no longer fresh (... transfer active/not begun ...)" and every card
drawn twice.

## An answer that does not come

Every message of a session waits at most 5 seconds for the screen's answer (`ANSWER_TIMEOUT_SECONDS`). On a lossy link
one message or one answer is lost now and then, and a layout is dozens of messages, so a lost one must not start it over:

- **The same packet goes out once more**, with the same sequence number (`Sender._packet`). A screen that took the first
  one answers `Packet::duplicate` without doing it again. A hello is never sent twice, so a screen that is gone costs no
  second wait.
- **When that fails too**, the session ends and the next pass opens a new one (`Sender.timed_out`). What the screen said
  it can do stays, and so do the values it acknowledged (`held`). If the new session's begin finds the same layout active,
  only the values without an answer go out; the bars always do. A screen that restarted holds no layout, so it gets all
  of it. Any other failure, or a screen Home Assistant says is offline, forgets the values.

`tests/test_page_delivery.py` proves both, with lost messages and lost answers.

### A screen that keeps failing

After a round that failed, the app waits a second before that screen's next one, and twice as long for every failure in
a row after it, to 30 seconds (`Delivery.breathe`, `RETRY_MOST_SECONDS`). One late answer costs no more than it did; a
screen that is on but never answers gets two rounds a minute instead of one every few seconds, each of them an action
call that Home Assistant writes to its database. A screen that comes back (its status or its being online changes) is
asked at once, and a round that goes through starts the pauses over (`tests/test_screen_passes.py`).

## A value alone

Every message to a screen is an action in Home Assistant (`esphome.<node>_screen_message`), and Home Assistant's
recorder keeps every action with its data for as long as it keeps its history (ten days unless set otherwise). Its
settings can only leave out every action at once, which also takes the logbook's "triggered by action" from every other
one. So the add-on keeps what it sends small and rare, in two ways.

- **A tile drawn from sensors is paced** (`screen_manager/app/value_pace.py`), each tile and each page's top bar with a
  beat of five seconds of its own. One that sent nothing for five seconds goes at once, so a jump shows straight away.
  One drawn anew within its beat only because sensors changed keeps what it sent, and is drawn with their last values
  when its beat comes. A card drawn from several sensors, such as the energy card, has one beat however many of its
  sensors take turns. A change of anything a finger controls is never paced. `tests/test_value_pace.py` proves it.
- **A sensor whose state alone changed goes as op `value`** to a screen whose hello names `short_values`:
  `{"op": "value", "i": 3, "entity": "sensor.power", "state": "512"}`, with `icon` when that changed too. Its name,
  attributes, extras and day of history stay on the screen as the last state message left them. The add-on sends it
  only when the screen acknowledged that last state message (`page_delivery.short_value`). After an answer that did not
  come, the whole state goes. When anything else changed (the history every five minutes, a second line), the whole
  state goes too. A lamp, a switch or anything else a finger controls always goes whole, with what its wish waits for
  (docs/OPTIMISTIC.md). A screen without the feature gets every value whole, as before.
  `tests/test_page_delivery.py` proves it. The screen takes it in `receive_layout.h`.

## Storage and recovery

Layouts live in the add-on's `/data/screens.json`. Wi-Fi, API and OTA keys remain in the screen's ESPHome configuration. Layout exports contain no connection credentials.

On opening a version 1 store, the add-on creates a durable `screens.v1.backup.json` before replacing the store. Each convertible screen receives its stable IDs once. A screen whose source grid or data cannot be established safely keeps its original payload in a pending record. Other screens can still migrate and be edited. Pending records are retried when relevant screen/profile information changes, without requiring Save.

Normal saves write only version 2. State changes never rerun storage migration. Saves compare revisions and use a shared file lock, atomic replacement and durability checks. A stale editor receives a conflict instead of overwriting a newer edit. A failed send leaves a successful save intact for automatic retry.

Migration keeps valid tiles when individual tiles or old page settings are
invalid. The editor lists dropped tiles and settings replaced with defaults;
dismissing that note leaves the original backup intact. A readable pending
layout can still be sent to verified old firmware. For unreadable data,
**Start fresh for this screen** creates one empty page after confirmation,
retains the backup, and leaves other screens unchanged.

Top-bar value updates negotiate the `bar_values` capability. Identical rendered
values share one `bar_value` packet with explicit destinations, encoded as
`page index * 6 + item index`. The receiver validates all destinations before
changing any item. There are at most 48 destinations and no additional stored
firmware configuration. Different formatting remains independent; a change in
the number of visible items replaces that page's bar. Peers without the
capability continue receiving individual `bar` messages.

Cards from the top bar negotiate `bar_cards` (firmware 0.56.0). An entity's item in a top bar opens the card that
holding its tile opens, and nothing else: a switch there opens its card instead of switching. A tile and an item reach
that card the same way (`runtime_tiles::hold_card`). The item names the tile (`d`, its index). An entity that is on no
tile gets a tile of the top bar: a tile without a cell, sent after every other tile with `bar` instead of a slot, drawn
on no page, kept up to date like any tile. The add-on sends these tiles only to a screen whose hello names
`bar_cards`, and only as many as the screen's tile ceiling leaves room for. Past that, an item keeps its value and
opens nothing. They count in the memory budget like any tile (docs/TILE_MEMORY.md). The saved layout does not change,
so a screen without the capability gets the layout as before.

Title, label and background-only saves negotiate `appearance_updates`. The
add-on compares the remaining configuration before choosing one atomic
`appearance` packet, bound to the current revision. The receiver checks every
index and value before updating the existing records. Open cards, page history
and tile storage remain in place. Structural changes, older peers and edits
that exceed one bounded packet use the full transaction. No second layout or
compatibility decoder is stored on the screen.

The store stays at version 2 while no screen has a section, so an older app reads it as before. The first save with
a section keeps the version 2 file as `screens.v2.backup.json` beside the store (never overwritten, as the version 1
backup) and writes version 3, which an older app refuses without rewriting it: going back needs that backup.

Keep the pre-upgrade backup if an older add-on must be restored. Older add-ons cannot read version 2. Stop the add-on before restoring a backup; restoring it deliberately discards changes made after that backup. Unknown future storage versions are refused without rewriting them.

## Code boundaries and later features

| Responsibility | Source |
| --- | --- |
| Validated page document, stable references and compiled card inputs | `screen_manager/app/page_layout.py` |
| Historical storage/export conversion only | `screen_manager/app/layout_migrations.py` |
| Durable storage, backups, revisions and editor workspace | `screen_manager/app/layout_store.py` |
| Acknowledged device delivery and stale-response protection | `screen_manager/app/page_delivery.py` |
| Page save policy and capability checks | `screen_manager/app/page_service.py` |
| Editor history, workspace persistence and conflict recovery | `web/src/model/draft-history.ts`, `page-workspace.ts`, `page-conflict.ts` |
| Editor page operations and preview navigation | `web/src/model/pages.ts` |
| A layout on another grid | `web/src/model/adapt-grid.ts` |
| The console and the sidebar in the editor: what they take, where things stand in them, what a change does | `web/src/model/places.ts`, `place-layout.ts`, `place-edits.ts` |
| What a tile keeps, under the page document's names and the option's | `page_layout.py`, written to `web/src/model/page-rules.json` by `tools/generate_page_rules.py`, read by `model/option-fields.ts` |
| Firmware page metadata, navigation history and transfer guards | `components/smart_display/page_protocol.h` |
| Firmware transaction and appearance receiver | `components/smart_display/page_receiver.cpp` (the messages and their readers), `receive_layout.h` |
| Header widgets with explicit view data and a guarded action callback | `components/smart_display/page_header.h` |

The editor (`web/src`) is in layers, and each leans only on what lies under it (`web/tests/structure.spec.ts` holds this):

| Folder | What it is |
| --- | --- |
| `model/` | The rules, pure: what goes in comes out, nothing is kept. `wasm/` beside it draws with the firmware |
| `stores/` | What the editor holds: the draft, the screens, what is chosen. A store changes only itself |
| `editor/` | What a person does to the draft: a tile, a page, a section, a grid, a file, a drop. It asks where it has to, changes the draft as one step to undo and says what happened. A change that arranges tiles goes through `editor/arrange.ts` |
| `drag/` | A pointer that carries something: what lies under it, the copy it carries, scrolling along. The drop is `editor/drop.ts`'s |
| `composables/` | What several components share |
| `components/` | What is on the page. A component shows and passes on; it holds no rule |

The firmware keeps one active configuration. A structural replacement checks its required record reservations before releasing old storage; equal-size replacements reuse it. A failed reservation leaves the old model usable. A replacement becomes usable only when complete. Acknowledged sessions and revisions reject stale values and delayed responses. Pages and tiles share the existing PSRAM-first allocator; boards without PSRAM use their internal heap. The small Back history holds IDs only.

Editor placement helpers use a document-owned `createLayout` instance. They read the current document grid synchronously, without a shared mutable grid or watcher. The slot view remains a rendering and drag adapter; an arrangement must include every existing tile ID.

Tile placement has row, column, row span and column span, separated from content, appearance and interaction. A new size extends the negotiated `tile_sizes` capability without replacing the page model. A full-page card still means the whole current grid, even when its dimensions match another presentation.

Three rules hold for every message between the add-on and a screen:

- **4096 bytes at most.** `core.encode` refuses a larger message and `page_receiver.cpp` answers "message too large".
  A new message or extra that can grow caps its own size or sends pages, as the light group's lamps and the effects
  page's options do.
- **A screen asks with an event, never an action.** Requests (`esphome.screen_options`, the history request and the
  others) are fired as `esphome.` events (`is_event = true` in `app_requests_lvgl.h`). Home Assistant's ESPHome
  integration fires such events without the "perform Home Assistant actions" permission, so a request works on a
  screen that may not run actions.
- **The add-on answers about the screen's own layout only.** A request for history, options, a camera or a live
  picture is answered only for an entity on that screen's layout (or a camera in one of its recent alerts) and only
  for a screen that is online (`manager/tiles.py`, `answer_options` and its neighbours in the other traits), so a screen can never read an
  arbitrary Home Assistant entity. A new kind of request makes the same check.

Historical readers and the older wire adapter are separate add-on concerns. They can be retired independently after documenting a minimum supported source version and an intermediate upgrade or offline conversion route. Removing them never requires keeping migration machinery in firmware or changing current documents.
