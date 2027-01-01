# Firmware preview architecture

There is one drawing of everything a screen shows: the firmware's C++. The editor runs that firmware in the browser,
compiled to WebAssembly, and shows its pixels: a page, a card, the library, a proposed layout, the screensaver. The
editor itself (Vue) draws its own controls only: a card's outline and handles, menus, fields.

```text
Shared firmware YAML ── ESPHome codegen ── styles, widgets, fonts
Shared runtime_tiles.h + ESPHome font.cpp + LVGL ── Emscripten ── WASM
Manager's normal layout/header/state packets ── WASM receive()
Firmware image requests ── browser transport ── Manager ── Home Assistant
WASM display flush ── RGBA framebuffer ── canvas
```

The host owns transport and time. Firmware owns tile placement, sizing, colours, glyph selection, detail rendering and
page transitions. No browser tile renderer is a fallback.

**The browser's own time.** The host's firmware has no time zone: its local time is UTC (`host_shims.h`
`from_epoch_local`), so a test and a render give the same picture wherever they run. The preview hands it the browser's
distance from UTC with every tick (`preview_time`, `host_utc_offset`), and every time of day the firmware writes reads
as the clock beside it does: the top bar's clock, when a script last ran, a plugin's own clock. Before, only the clock
was shifted, and a script that ran at 05:36 said 04:36 in the editor. `web/wasm/test_last_run.mjs` holds it.

The layers, each knowing only the one below it:

| Layer | Where | What it answers |
|---|---|---|
| The files | `web/src/wasm/load.ts` | The binary (compiled once for every preview on the page), the fonts of one kind of glass, a plugin's module |
| The protocol | `web/src/wasm/session.ts` | The hello and the numbered messages a screen gets |
| A screen's glass | `web/src/composables/useScreenGlass.ts` | What a screen is drawn with: its board, pixels, grid, look, inks, plugins and settings |
| One preview | `web/src/components/FirmwarePreview.vue` | A layout on a glass, kept up to date with Home Assistant, its pages on demand |
| Who shows it | `GlassFaces.vue` (the editor's pages and cards), `LayoutPictures.vue` (a layout that is only proposed), `ScreenPicture.vue` (a screen of the overview), `SaverPicture.vue` with `wasm/saver.ts` (the screensaver) | |
| The pixels | `web/src/model/pixels.ts` | A card cut from the firmware's frame, a page without its cards |
| A picture | `web/src/components/CanvasPicture.vue`, `model/paint-queue.ts` | The glass's pixels at the size they are seen at, all pictures of a frame measured and then painted together |

A new card, a new clock face or a plugin's tile needs nothing in any of these.

Nothing in the editor is touched through the firmware: no finger lands on a preview, and the editor sends Home Assistant
nothing for one. The full view that did ("Preview") is gone: the pages are the preview.

### Every glass its own profile

The firmware works its sizes out while it is built (docs/RESPONSIVE.md): the glass's millimetres give the scale of every
font, circle, margin and gap, and a board may differ in one of them (a larger title on a 7-inch, a bar three pixels
lower). So the preview is built with a profile for every way a board is drawn: `web/wasm/preview_profiles.py` resolves
each board's own files and compares what reaches a pixel (its fonts, its pictures, its frame, its boot bindings). Boards
that come out the same share a profile (the five 10.1-inch panels do), a board that differs in one number has its own, and
the next board added gets one by itself. The glass's pixels and the grid are no part of a profile: they are handed over
when a preview starts (`preview_init`).

The editor asks for its board's profile (`profileOf` in `web/src/model/preview.ts`, from `web/src/wasm/renderer.json`). A
glass without a board of its own (a preview screen sized by hand) takes the board that stands for its density. A screen
of another project's firmware (TECHO5 on an Echo Show) may have a density no board has, or say none; it is drawn at the
nearest density the preview has in its look (`previewShapeOf`).

The editor lays a page out (where a card lies, what a finger drags) with the same numbers, and
`web/tests/firmware-geometry.spec.ts` asks the real preview for every board, lying down and standing up, with and without
the page bar, where each card stands: the two must agree to the pixel.

### What a browser carries

Measured on 2026-12-13. A preview was one file of 28 MB (7.3 MB packed), of which 23 MB were the glyphs of every board at
once, and each screen on the overview held a copy of it. Now:

- **The binary** holds no glyphs: 6.8 MB, 2.4 MB packed. It is compiled once for the page, and every preview is only a
  memory of its own. There is one per tier of the firmware (docs/MODULES.md): a board with 4 MB of flash runs the lite
  one, whose energy card is rows and whose covers are flat, and the editor shows it with that very build.
- **The fonts** are a file per profile (`web/src/wasm/fonts/<profile>.bin`, written by `generate_host_ui.py`): 0.2 to
  3.2 MB, 0.07 to 0.5 MB packed, of which a screen loads its own alone. A glyph's table in the binary says where its pixels
  start in that file, and `take_fonts()` turns the places into addresses when the file is handed over (`preview_fonts`,
  before `preview_init`).

- **A step** draws what changed. The preview keeps its picture as a board with a frame buffer does
  (`LV_DISPLAY_RENDER_MODE_DIRECT`), so a name that rolls by costs its own strip, and only that card's pixels are copied.
- **The pace** follows the computer (`web/src/model/pace.ts`): what moves by itself is drawn up to 20 times a second and
  never for more than a sixth of the time, so a small laptop draws the same picture less often and stays quick under the
  hand. A page out of sight, a hidden tab and a screen at rest cost nothing.
- **A page lives under the pointer.** On the page that is pointed at (a finger: the one touched last) names roll by as on
  the glass; every other page is a picture that stands, its names at their beginning (`preview_still`, held by
  `web/wasm/test_still_lines.mjs`), and half a minute after the last sign of a hand the living one stands too. A spinner
  turns wherever it is. The firmware has one page on its glass: with a rolling name on two pages in sight it turned
  between them forty times a second and drew both whole, 11 to 17 times the work of the strip that moved. And nothing
  else on the page may move for ever: one CSS animation without an end (Layoutbot's key floated) has the browser make the
  whole page sixty times a second. Measured 2026-12-15 on a home whose names all roll, nobody touching it, in shares of
  one core:

  | | Main thread | Page's process | Graphics process |
  |---|---|---|---|
  | M1 Max, before | 15 % | 19 % | 16 % |
  | M1 Max, now | 1 % | 0 % | 0 % |
  | Mac mini 2018 (i5-8500B), before | 16 % | 25 % | 22 % |
  | Mac mini 2018, now | 1 % | 2 % | 0 % |
  | Mac mini 2018, now, pointing at a page of six rolling names | 7 % | 11 % | 9 % |

  On that Mac mini a kept editor stands in 2 s, a first visit takes 3 to 7 s on a home network.

  What the firmware itself takes of one core of that M1, drawn 20 times a second without a browser: 0.01 % for a page that
  stands, 0.1 % with one name rolling, 0.4 % with six. So when the editor is busy, look at what is around the firmware
  first (how often a page is turned, what is copied, what the browser is made to paint), never at LVGL: a screen does the
  same drawing on a chip of 240 MHz. The flush says what changed by comparing as it writes; only a page that just came
  has its cards read whole (`note_cards`). The library costs nothing at rest, since its tiles are pictures and no name on
  it rolls; scrolled as fast as a wheel goes it takes a third of a core on the M1 and two thirds on the Mac mini, with
  every tile in sight drawn when it stops.

- **In sight, and near it.** One observer for every card (`composables/useSight.ts`) says which are in sight and which a
  scroll reaches next. Those are drawn first and ahead, so a library of hundreds of tiles scrolls without an empty card.
- **The library is pictures too.** A tile the library offers is drawn once and kept in the browser
  (`model/face-cache.ts`), under the key of its face. It shows what the tile will look like, not what the entity reads
  now, so the picture of an earlier visit is as good as a new one and the library of a second visit asks the firmware
  nothing. The kept pictures are unfolded one by one as a card first asks for one, never all at the start.
- **The overview is pictures.** A screen of the overview is a picture its firmware drew (`ScreenPicture.vue`), kept in
  the browser under a hash of what it shows: the screen, its glass and look, the language, the firmware and its home
  page as it is laid out. The kept picture stands at once, and the app keeps these pictures for other browsers too
  ("Kept in the app", below), so a phone shows the overview before any firmware has started. But what a kept picture
  shows of the moment (a lamp that is on, a temperature, the time) is of the moment it was drawn, days ago perhaps and
  in another browser. So a screen in sight is drawn again in its turn, two at a time at most (`model/turns.ts`), and
  its kept picture stays until the new one stands still with its own pictures in it: no cover is seen to go and come
  back. A firmware goes as soon as its page stands still, and none starts for a screen out of sight, or for one drawn
  less than a minute ago (`FRESH`: an overview left for a tile and come back to is not drawn over and over). Eight
  firmwares at once left an iPhone's page without memory. Measured 2026-12-14 with eight screens in sight: every
  picture stood after 2.4 s (six after 0.8 s, from the app), and all eight were of that moment 7.8 s after the
  overview opened.

**Never one canvas drawn from another that is written again.** Safari queues the drawing and writes the pixels first, so
a card got the pixels of the page after it (an iPhone, 2026-12-13: 894 of 900 pieces wrong, none in Chrome). The
firmware's frame is read where the firmware keeps it and a piece is written straight onto the canvas that keeps it
(`model/pixels.ts`, canvases with `willReadFrequently`). `web/tests/pixels.spec.ts` holds the one way.

### What the app sends a preview

The app shapes its messages for a screen by the features the screen's hello says. A preview says none, so the app asks
what a preview of that board draws: `core.PreviewFeatures`, every feature of its own firmware less the modules that
board's tier of the preview is built without (`preview_lacks` in `boards.json`, from `modules.py`) and less what a
browser lacks. A CYD's preview is so sent what a CYD is sent.

Home Assistant's ingress compresses no WebAssembly, so the build ships these files packed: `packedFirmware` in
`web/vite.config.ts` writes each gzipped as an asset of its own, and the editor unpacks it itself with the browser's
`DecompressionStream`. The packing is fflate's, in JavaScript (`web/packed-firmware.ts`), not node's zlib, whose output
differs from one machine to another: the bundle in Git has to be the very bytes CI builds, and
`web/tests/packed-firmware.spec.ts` holds the hash of a fixed packing. They are named `.bin` and served without a
Content-Encoding, so no server or proxy on the way unpacks them first. `npm run dev` and the tests take the files as they
are, and the loader tells the two apart by their first bytes.

The modules of the full tier that draw from what the add-on sends are built in (`preview` in
`components/smart_display/modules.py`, every source file of each by its `units`), so the preview draws a robot's larger
tile and its card, sections, the to-do list and the text card as a screen of that tier does (docs/MODULES.md).
The module call is not one of them, since a browser calls nobody; the preview takes the Call tile all the same and draws
it, and a tap on it does nothing (`runtime_model.h`, `valid_entity`). A tile the preview refused would leave the whole
layout undrawn. An emoji in a text is drawn as its icon through the shared core's own `text_icons::bind` line, which
`generate_host_ui.py` reads. `web/wasm/test_text_icons.mjs` proves both.

A board of e-paper is drawn on paper (docs/PAPER.md, "In the editor's Preview"): the browser gives the
preview the board's inks before it starts (`preview_inks`), the firmware takes the glass of ink from there, and the
flush runs the paper glass's own ink step (`paper_ink.h`) over every frame.

`renderer_host_api.h` declares the browser adapter's C interface. A source fingerprint
covers the shared renderer's local dependencies, generated UI/font assets, UI-related
YAML and the host adapter. Changing board pins alone does not change it. The manifest
check rejects changed source, and the runtime test compares the binary's embedded
fingerprint with the manifest, so updating only a header cannot pass.

When updating firmware:

1. Run the regular firmware checks (`tools/check.sh --firmware`).
2. Run `web/wasm/build.sh` against that same checkout. It uses the add-on's pinned
   ESPHome version and the LVGL that ESPHome pins (`LVGL_VERSION` in `web/wasm/toolchain.py`,
   refused when the two differ), and regenerates every font/style profile from the shared YAML.
3. Run the WASM runtime tests at the supported profiles and the normal repository checks.
4. Build the editor and include its generated static assets in the change.

Changes to renderer internals normally compile directly. Changes to hardware APIs or
ESPHome's code-generation shape may require an adapter/generator update; these should
fail the build, rather than loading a stale imitation. Resolution and grid are runtime
inputs. Font/style density profiles are generated at build time. A feature may add glyphs
to a shared font with `- id: !extend <font id>` in its `font:` list; the generator merges
that item into the font with that id, as ESPHome does, and fails when no font has it.

A preview that is older than the firmware says so itself. CI rebuilds the preview and the editor after every firmware
change on dev (`.github/workflows/preview.yml`); when that job fails, the editor that was built last is a developer's,
and `web/preview-age.ts` has told it that the firmware changed after the preview was last built. The preview pane then
shows one quiet line with the date. An editor built by CI never shows it. The built editor carries the dates only while
the preview is stale: a current preview says nothing that changes from one commit to the next, so the bundle in Git
equals a build of the same sources (`tools/check.sh`, "bundle in Git is fresh").

The build asks two questions, the cheap one first. By the commits: did a commit change a firmware path (the paths
`preview.yml` watches) after the last commit that changed the preview? No is current. Yes is not yet stale, because
such a commit need not change the preview at all (a pin in a board file, a comment in a feature file), and the preview
built again would then be the same file, with nothing to commit that could ever make the commits say current. So the
build then asks the preview's own check, `web/wasm/generate_renderer_manifest.py --check`, which hashes exactly what
the preview is built from: the manifest in Git matches and the preview is current, or the check says "Stale firmware
preview" and it is stale. When the check cannot run (no Python, PyYAML or jinja2 missing) the answer of the commits
stands and the build prints a line that says so. The check runs with the Python the environment variable `PYTHON`
names, else `python3`. `tools/check.sh` and `web/wasm/land.py` hand their own Python to the build; a build by hand
sets it (`PYTHON=.venv-portal/bin/python npm run build`) when the plain `python3` lacks those modules, so that the
bundle that goes into Git is the one CI builds.

## Plugins

A plugin's tile is drawn by the plugin's own C++ (docs/PLUGINS.md), which is not part of the shared firmware, so the
preview cannot have it built in. It gets it the way a program gets a library: as a module of its own that is loaded
into the running preview.

```text
Plugin's components/<name>/*.cpp ── web/wasm/build_plugin.py (Emscripten, the preview's own flags) ── <id>.wasm
<id>.wasm ── checked by the add-on (plugin_module.py) ── api/plugins/<id>/module ── the editor (stores/plugin-code.ts)
The editor writes it into the preview's file system ── loadDynamicLibrary ── preview_plugin() runs the plugin's setup()
The add-on's normal state packets for the plugin tile (its options, its data) ── the plugin's create(), on_state(), on_tick()
```

- **The preview is a main module.** It is built with the plugin host whole (`USE_TESSERA_PLUGINS`), every symbol
  visible and kept (`-fvisibility=default`, `-sMAIN_MODULE=1`), so a plugin's module finds LVGL, the plugin API and the
  C++ library in it, whatever it calls. `web/wasm/toolchain.py` holds the flags the preview and a module share.
  What that costs, measured on 2026-11-24: the binary went from 15.5 MB to 17.4 MB (4.6 MB to 5.3 MB compressed), and
  Emscripten's own script from 43 KB to 584 KB. The app serves the binary as it is, not compressed, under a name of
  its content that a browser keeps, so an editor pays 1.9 MB more once per update of the app: about two seconds at
  1 MB a second. The script is loaded with the first preview and no longer with the editor, so the editor's own
  script did not grow (2.02 MB before, 2.01 MB after). Not measured: the first load through Home Assistant's ingress
  on a slow link, and Safari on a phone.
- **A module is the plugin's component and its start.** `build_plugin.py` compiles every `.cpp` of the component and
  generates what the screen's build generates for it (`smart_display.register_plugin`): its object, its id and version,
  its tiles' memory, its texts in every language (one is chosen when the preview starts it) and a call of its
  `setup()`. Its last section, `tessera`, says what it is: `{id, version, api, abi, reads}`.
- **The number that says whether a module fits** (`toolchain.plugin_abi`, the preview's `preview_plugin_abi()`,
  `plugin_abi` in `renderer.json`): the pinned Emscripten, LVGL and ArduinoJson, the defines, LVGL's configuration and
  every header of the core a plugin can reach through the plugin API, as they are written. A module calls straight into
  the preview's memory, so one built against other headers would be wrong without any error; the number makes it unfit
  instead. A change to `theme.h` or `plugin_api.h` is a new number, and every module is built again for it.
- **What a module may include** is `web/wasm/host_include`: the plugin API, the few headers of ESPHome a tile needs
  (`Component`, `millis`, the log macros) and the kinds of entity a plugin can be handed (below). A plugin that needs or
  brings hardware (a speaker, a camera) has nothing a browser can run and is not built, with one sentence saying so.
- **Where a module comes from.** The plugins repository builds one for every release its index lists, for the preview
  of main and of dev, and publishes them on its branch `modules` (`modules/<number>/index.json`,
  `modules/<number>/<id>-<version>.wasm`). The add-on reads the list with the index, fetches a module once, when an
  editor first asks for it, checks it and keeps it under `data/plugins/modules`. A plugin someone is making in a folder
  brings its own: `<folder>/.preview/<id>.wasm`, where `build_plugin.py` writes it. A plugin from a link or a branch has
  none until someone has it drawn ("Drawing a plugin on this machine", below).
- **When a new number has its modules.** The plugins repository's workflow `modules` builds what is missing after each
  run of its index, which is every hour, and by hand; a full run for a new number took 2 minutes 50 seconds on
  2026-11-24. So on dev, a change to one of the headers the number is made of shows placeholders until the next run:
  up to an hour, plus those minutes. Tessera's workflows have no token that reaches the plugins repository, so the
  preview's own build cannot start that run. A release does not wait for the hour: `tools/release.py publish` looks
  whether every plugin the plugins repository's main offers has its module, or the reason it has none, for the number
  of the released preview, has the workflow build what is missing, and says the release is not done while one is
  (docs/RELEASING.md, `tools/release_plugins.py`). The release commit is a commit of dev and the number is made of
  headers, not of a version, so in most releases the modules built for dev are the release's and nothing is built.
- **What the add-on checks** (`plugin_module.py`, before any byte reaches a browser): the module names this plugin, this
  version and this preview's number; a published one is the file the list names (its size and SHA-256); and its only
  way out is the preview. A module's imports must come from the preview itself (`env`, `GOT.func`, `GOT.mem`); one that
  carries script for the page (Emscripten's `EM_ASM`, `EM_JS`), asks to run script, or asks for a file or a socket is
  refused. The editor's content security policy forbids evaluating script, so the browser refuses the same.
- **Nothing is built where the add-on runs unless a person asks.** A published module is built by the plugins
  repository's own build, drawn in the browser of whoever has the editor open, and the add-on hands out files of some tens
  of kilobytes. A module
  file is read and checked once and remembered by its time and size; the list of published modules is read with the
  index, at most every ten minutes; and a module's address names its version and the preview's number, so a browser
  keeps it for a day.
- **A plugin without a module is no error.** The preview draws its tile as a screen without that plugin does (a plain
  card that says the plugin is missing), and the page editor says which tile it is.
- **A top bar item** of such a plugin would be missing without a word, since an item says by itself when it shows. So
  on the editor's pages its manifest's `example` stands in its place: the editor names the items (`bar_examples` of
  `POST api/firmware-preview`, `stoodIn` in `web/src/stores/topbar.ts`), the add-on puts the example in the bar in the
  language of the screens (`Plugins.bar_examples`, `header_bar.plugin_example`), and the firmware draws it as any item,
  with the room it takes. The page lays nothing over it: a layer that dimmed it stood where the editor worked the bar out
  by itself, and half over the words whenever a value beside it was newer on the page than in the editor (2026-12-14).
  With the plugin's module in the preview the plugin draws its item itself. The overview shows no example: its picture is the
  screen as it is. The bar at the head of the inspector shows the example always, and the item's settings say
  that it is one; an item whose plugin is not on the screen is hidden there, with that as the reason.

### Drawing a plugin on this machine

A plugin from a folder, a link or a branch has no published module. Its tile then has the key **Draw this tile**
(`PluginDrawing.vue`, also in the tile's settings), and the add-on builds the module on the machine Home Assistant runs on
(`plugins/drawing.py`). None of the plugin's code runs there: it is compiled, and runs in the browser as any module does.

- **One line for everything heavy.** A drawing is a build of the build line (docs/BUILDS.md, kind `drawing`), so a small
  machine never draws and compiles firmware at once. With a build server the firmware is compiled elsewhere, and a drawing
  goes beside it; never two drawings. A person waits for it, so it goes before automatic updates, and nothing that runs is
  interrupted. The tile, its settings and the list of builds say its place, what runs first, its step and its percent.
- **The same build.** `screen_manager/app/draw_kit/` is `web/wasm/build_plugin.py` and the headers it takes, copied by
  `tools/generate_draw_kit.py` with their paths, so the preview's number comes out the same. `tools/check.sh` compares it.
- **The tools** are the pinned Emscripten without what a module never needs (`tools/draw_tools.py`): 64 MB to fetch and
  about 330 MB on the disk, against 2 GB. `.github/workflows/draw-tools.yml` packs them for both kinds of machine, proves
  that they build the same bytes as the whole Emscripten, and puts them on the release `draw-tools`, where no file is ever
  replaced. `draw_tools.py` in the add-on pins them by SHA-256 and fetches them at the first drawing (`pinned_tool.py`, as
  Node is). They stand in `data/draw_tools`: not in a backup, and the clean-up in Settings takes them away.
- **Made once.** A drawing's name (`data/plugins/drawn`) says what it was made of: the commit, or the files of a folder. A
  plugin that changed has none and is offered again; one that is no longer here loses its drawing.
- **What it costs**, on a Home Assistant Yellow (4 cores, 8 GB, 2027-01-01): about a minute for a plugin of four files, at
  the lowest priority, with one compiler of some 110 MB. Under 400 MB of free memory it does not start and says so.
- **What goes wrong** is one sentence under the tile's settings, with the log beside it: no memory, no room on the disk, no
  internet, code that does not compile, something only a screen has. It stays until the plugin changes or the person tries
  again. A cancel stops the compiler at once and is no failure.

When `VERSION` in `draw_tools.py` no longer matches `toolchain.package()` (a newer Emscripten, LVGL or ArduinoJson), run the
workflow on dev and pin what it prints; `tests/test_drawing.py` fails until then.

### What a plugin is wired to

On a screen a plugin gets more than its tiles' messages. Its `plugin.yaml` makes entities of ESPHome (a sensor that
follows Home Assistant, a switch a person sets), its `to_code` hands them to its code, and its code asks the app for a
fetch or for a calendar's events. The preview gives a plugin all of it, by one road for every plugin:

```
plugin.yaml + to_code ── read by web/wasm/plugin_wiring.py ── the module's start: stand-ins made, setters called
the module's `reads`  ── screen_manager/app/plugin_reads.py ── this screen's values ── op `plugin` to `<id>:in` ── the stand-ins
tessera::send()       ── POST api/firmware-preview/ask ── Plugins.reply, as a screen's question ── op `plugin` to `<id>`
```

- **`to_code` is read, never run.** A plugin is someone else's code, and the place that builds modules holds keys. The
  reader knows the part of Python such a function is written in (the config's keys, constants, `if`, `for`, f-strings)
  and the calls that hand something over (`cg.new_Pvariable`, `cg.get_variable`, `cg.add(var.set_x(...))`,
  `cg.add_define`). Anything else ends the build with its line as the reason. Nothing is guessed: a setter that was not
  called is a null pointer in the page of whoever opens the editor.
- **The kinds of entity** are one table (`plugin_wiring.KINDS`) and a class each in `host_include/host_entities.h`, with
  ESPHome's names, fields and calls: `sensor`, `text_sensor`, `binary_sensor`, `switch`, `number`, `select`, `button`,
  of the platforms `homeassistant` and `template`. Another kind is a line and a class. They are no part of the number a
  module and a preview share, as only a module includes them (`host_plugin.h` stands before each of its files).
- **Where a value comes from** is said by the module itself (`reads`), so the app needs no knowledge of any plugin: an
  entity of Home Assistant, with the person's input filled in and else the plugin's default, its state or one
  attribute, as the text the ESPHome integration would send; or the screen's own entity of that name, so a switch in
  the plugin's settings stands as it stands on that screen. A sensor only the plugin fills has no source, and the app
  leaves it alone. The editor follows those entities as it follows its tiles' (`follows` in the answer).
- **A question only reads.** In a preview nobody touched a screen, so the app answers a fetch of the plugin's own and
  the commands its manifest names that read (`plugin_reads.READS`), and refuses any other. It is the same code that
  answers the screen, counted apart from it.
- **Its pictures follow the same rules as on the screen.** A preview's question for a picture is looked up in the layout
  that preview compiled, with the plugins of the screen it shows (`Manager.plugin_home`), so a map or a poster is there
  where that screen may show it.
- **An example brings its own home.** Where a tile shows the plugin's example, `states` and `commands` of its
  `preview.yaml` stand in for the entities this home does not have, and only for those.
- **A card is kept when it has its answer.** A plugin reads its entities in `on_tick`, once a second, and many ask in
  `on_interval`. The editor looks at a page for a few milliseconds, so the preview gives the plugins those moments with
  the page and after every message (`moments_owed` in `firmware_preview.cpp`), and while a question is out the plugins'
  cards say `wait`, as one whose picture is on its way. The overview's picture of a screen waits for it too, and where an item
  in the home page's bar says what the plugin's tile on another page read, the preview goes by that page first, unseen
  (`FirmwarePreview.vue` `visitsOf`).

A maker sees whether a plugin has a preview by building its module (`web/wasm/build_plugin.py <folder>`): exit 2 with
one sentence says what has no stand-in. Measured 2026-12-14 with the plugins repository's own build: 50 of the 56
plugins of the index have a module. Four of the six others need hardware and one draws nothing. `wifi_qr` keeps its placeholder: its `plugin.yaml` adds a widget of LVGL's to the screen's build,
and its card is a Wi-Fi password.

Known limits, each with its cause:

- **A plugin's fetched data follows with the preview's refresh, every ten seconds.** An entity a tile reads is on the
  add-on's entity stream and reaches the editor's card as it changes. What the add-on fetched from a web service for
  a plugin is not on that stream, so the editor's card has it at the next refresh. A screen gets it sooner.
- **A picture a plugin's example names stays a block.** An example in `preview.yaml` names the address of a cover or a
  poster and, for the bench, a file to show in its place (`pictures`). The add-on asks the address itself, as for a
  tile on a screen, and does not read those files; an address that is a stand-in gives no picture. A tile on a page
  shows its real pictures.
- **No module** for a plugin that needs or brings hardware, one whose wiring has something without a stand-in (below),
  and one added with a link or from a branch. The editor names each where it stands.
- **What a plugin keeps in flash starts empty** (`global_preferences`): a pomodoro that counts on a screen stands at
  its beginning in the preview.
- **A plugin's clock face is drawn without its entities' values** (`web/src/wasm/saver.ts`): they hold what they start
  with. No plugin of the index has a face that reads one.
- **A card on a page out of sight** follows the clock once a minute, not each second: a countdown on it steps by the
  minute until its page is looked at.

### The page editor's own cards

The editor draws no card itself. Every card, on a page, in the library, in the inspector's head, beside a choice that is
pointed at and under a drag, is the firmware's own drawing, cut from a firmware preview's frame, and so is the page around
the cards: its top bar, the panels and titles of its sections and its page bar (`PageGlass.vue`). A change to a card is
made once, in C++, and the editor shows it with the next build of the preview. The editor's own card (`TileCard.vue`) is a
frame only: its ring, its handles, its menu, its remove key and its place on the grid.

**One call.** `useFace(() => ask)` in `web/src/stores/faces.ts` gives a component the picture of a card for as long as
it stands: it asks while it is wanted and gives the asking back when it leaves. `TileFace.vue` is its one caller.
What a tile asks is decided in one place, `faceOf()` in `web/src/model/faces.ts`: the tile, its cells, what draws it
(`firmware:` and the preview's own build for every card, or `drawnBy()` in `web/src/stores/plugin-code.ts` for a
plugin's tile, whose plugin brings a module of its own), and the keys under a bedside clock. While the firmware has not
drawn a card yet the card waits with its name; while the only picture there is was drawn for other cells that one stands
in, dimmed, until the new one comes (stretched over its new place where the card grew, cut to it from the top left
where it was made smaller, so its words are never pressed together), and only a picture of the same tile: a cell that gets another tile
(one dropped where a tile stood while it was dragged) waits with its name. A tile just put down shows the library's
picture of it. A plugin
without code for the preview (it brings hardware or makes entities of its own, or runs from a branch) has no card to ask
for: its tile says with its icon, its name and its plugin's name which tile stands there, and that the card is on the
screen, since the firmware alone would draw it as missing.

**A choice before it is made.** `useTilePreview()` shows a tile as a choice would leave it: `show(tile)` while the pointer
is on it, and `offer(() => tiles)` for the ones that may be next, which are drawn ahead so nothing is waited for. What the
tile would be comes from the very function the click uses (`withOption`, `sizedTile` in `web/src/editor/tiles.ts`), so a
choice never looks different from what it becomes. Every list of choices uses it (`ChoiceField.vue` with `preview-key`, the
icons, the backgrounds, the sizes in a tile's tip, the grips while they are pulled), also for a tile that is not selected.

**One key.** A face is keyed by what is drawn and never by where it stands (`faceKey`). A tile moved to another cell,
a copy of it, and the same tile shown in the library ask the same question and share one picture. The key is its own
full text, not a short hash: it names a picture kept for weeks. Its parts, and what each stands for:

| Part | What it stands for |
|---|---|
| The glass: the screen's id | What is installed on that screen and how it is set: its plugins, their versions and inputs, its settings. Two screens never share a card. |
| The glass: pixels, grid, density | The size of a cell and of everything on it. |
| The glass: look and language | Light or dark, and the words the firmware writes. |
| The glass: the page bar | Without one (a screen of one page, or with its page buttons off) every card is a little higher. |
| What drew it (`by`) | The code that draws this kind of card: the plugin, its version, and the preview's own number. A card another version drew is another card, so an update never shows an old one as today's. |
| The tile type, its cells | `plugin:<plugin>.<tile>` and columns by rows. A card is drawn per size, never scaled: a plugin lays itself out differently at each. |
| The tile's name and options | As the screen gets them, with the options in a fixed order. |
| `example` | Whether the card shows the plugin's own example instead of what the tile reads now (below). A tile nobody set up and a library sample have the same options and must not share a card. |
| The keys under it | A bedside clock draws the keys under it on its own card: their places, entities, names and options. Only a tile that holds keys has this part. |
| Its place on a page with sections | Sections make the cards of their page lower and narrower (docs/PAGES.md "Sections"). A card there is keyed by its place and the blocks of the page's sections, and by nothing on any other page. |

Widen the key when something else starts to change the picture, and only then.

**One firmware, living in the draft.** `GlassFaces.vue` keeps a single preview nobody sees (`FirmwarePreview` with
`manual`). It runs the draft as it stands, page for page, so its top bars, its sections and every card on them are the
screen's own, with the library's cards on pages behind it that are in no row and no Dock (`model/face-layout.ts`,
`draftLayout`). Three layouts follow each other:

1. `own`, the draft alone: the first thing it gets, so the pages stand before anything else is asked of the app;
2. `quick`, the cards that have no picture yet, alone: a name typed, a size pulled, a choice pointed at. Such a layout is
   small, so it is there and back in some tens of milliseconds;
3. `live`, the draft and what shows a tile of it another way (a choice pointed at), 0.7 s after the last change, where
   it stays and follows its values. What the library offers is never part of it.

**What is drawn first.** One rule decides what the next `quick` layout holds (`wanted()`), and it is the order of what
somebody is waiting for:

1. a tile of the draft without a picture, one just put on a page above all. It goes at once, also over a layout of
   library cards that is still on its way;
2. what the library offers in sight;
3. what a scroll reaches next (near), at most 24 cards at a time.

What the library holds further away is not drawn until it comes near. A layout on its way that holds nothing in sight
any more (the library was scrolled on) makes room for the cards that are, at most once in 400 ms, so a library being
scrolled asks the app for one layout where it comes to rest.

**Nothing is read from a layout on its way.** The firmware numbers its cards by their place, so a card read while the
layout before still runs would be another tile's picture. `FirmwarePreview` gives no card until the firmware has the
layout as it is now, and says with `synced` which layout that is; `GlassFaces` reads only from that one.

**An app that goes away under the page.** The app restarts for an update while an editor stands open. A request
that was under way then may never be answered, and a browser waits for it for as long as the page stands. Whatever
counted on the answer waited with it: the preview drew nothing more and asked nothing more, the save button turned for
good, and over plain http, where a browser keeps six connections to one host, a few such requests left none for any
other. So every request the editor makes by itself ends after a time of its own (`model/within.ts`): a layout after
twenty seconds, a picture after twelve, a question to the app's keeping after ten, the top bar's values after fifteen.
The one who asked asks again, so a preview is drawing once more within half a minute of the app's return. A save,
which the app answers at once, is given up after thirty seconds; the draft stays and the saved revision is read
before the next attempt. Every read has a time too, in the one place all of them pass (`api.ts` `getJson`, twenty
seconds): the inventory, without which the editor stands at "Loading your configuration" and whose poll waited for the
answer before it set the next one; what an entity can do, which a tile of the library waits for before it asks for its
picture (six seconds there, `entities.ts` `LEARN_WAIT`, after which it is drawn as the plain tile and asked again); and
the library's states. Until the inventory has been read once every poll asks for all of it, since a light answer has
no entities.

**No card waits for good.** Each wait before a picture has a time of its own, and a new way to wait would still show
as a card that turns its spinner for as long as the page stands. So a card without a picture after eight seconds
stands with its icon, its name and its kind (`TileFace.vue` `overdue`), as in a browser that cannot draw: it is
dragged, added and set as ever, its picture is still asked for and takes its place when it comes, and the console says
why, each reason once. A hidden tab and the first time, which says itself what it waits for, are not counted.

**A request that is given up names itself.** A browser ends a request in its own words (Safari: "Fetch is aborted"),
whatever reason it was ended for. `api.ts` keeps what is on its way (`outNow`), throws the reason the wait ended
with, and writes one line to the console for a request that waited three seconds or more: its path, how long, whether
the tab was hidden, and the others that were out with it. Several that all waited is a browser with no connection
left (six to one host over plain http, for every tab of Home Assistant together); one alone is the app taking long.
A firmware download that stands still says the same, with how many bytes had come (`wasm/load.ts`).

**No worker of Home Assistant between the editor and its requests.** Over https Home Assistant registers a service
worker at the root of its site that passes every request under `/api/` on, and the editor lives under
`/api/hassio_ingress/`. Safari does not end a request that goes through a worker when the page aborts it: its
connection stays taken until the app answers, and for good on one that died while the Mac slept. With six to a host,
the editor stopped loading after a few of them (measured in WebKit, 2026-12-17). The app serves a worker of its own at
`sw.js` (`routes/page.py` `own_worker`) that the editor registers first thing for its own address (`own-worker.ts`): the
narrowest worker serves a page, this one claims it at once, and it has no fetch handler, so the browser sends the
editor's requests itself. To ever take it away, serve a `sw.js` that unregisters itself.

**A card that waits for its picture.** `preview_cards` marks a card `wait` while its own picture is on its way, or
while a spinner turns in it (a map that has no map yet). What happens then depends on whose card it is:

- A tile of the draft is taken as the glass has it, at once. Its page lives, so the picture follows when it comes and a
  spinner in it turns: a face taken while its card waited (`spun`) is taken again at every frame the firmware draws.
  One that has a picture of an earlier visit keeps that until the new one is there.
- A tile the library offers is drawn once and kept, and a picture of a spinner would stand still for ever. It shows the
  editor's own moving wait until its picture is there. When the picture has not come after the firmware stood on its
  page for six seconds, the card stands with its name and "No picture yet" (`faces.lacking`), and is not asked for
  again in this visit.

**The glass stands on a page that waits.** The firmware fetches the pictures of the page on its glass first and lets
those of other pages wait (`picture_loader.h`). So when the cards that wait are on more than one page, `GlassFaces`
stands on one of those pages for three seconds, then the next (`STAND`, `lingers()`). Turning between them at every
step would leave none of them the time to fetch anything, and a camera in the library would wait for ever.
The same holds once the firmware lives in the draft, and there it is stricter. The firmware starts a download only
when no page was turned for most of a second (`camera_view.h`, `SETTLE_MS`: on a real screen a download that starts
during a swipe is for a page on its way past). The editor shows every page in sight that has something moving, a name
that rolls by, by turning to it at every step, forty turns a second with two such pages, so a tile that needed a
picture never got it. (Since 2026-12-15 only the page pointed at moves; its glass is taken the same way.) A page whose card waits for a picture therefore has the glass to itself (`hang`) until the
picture is there, six seconds at most; after that it is left alone for a minute and its cards stand as the glass has
them. Measured on a real home: a tile put on a new page got its picture after 1.9 s, where before it never came.

**Requests in the right order.** Three rules keep a slow app, or a home reached from far away, from holding the editor
up. A request for new values never goes out over a layout that is on its way: that would throw the layout's answer away
and start over, and in a home where some sensor always changes the layout would never arrive. The pictures the cards ask
for (a camera, a map, a cover) wait in one line of three for all previews (`pictureLine` in `model/turns.ts`), because a
browser keeps only a handful of connections to one host and a layout must not wait behind them. And a picture asked for
a layout that was replaced meanwhile is not fetched. A question or a download that is not answered within twelve seconds is given
up, so one that hangs never holds the line, or the one download at a time, for good.

It lives while something is asked for and a minute after, on the glass it was asked for: on another screen, or in another
look or language, it goes at once.

**One refused tile is one card.** A layout is refused whole, by the editor's rules (`validatePages`) as by the
add-on's, and a layout of a hundred unrelated cards must not be lost for one of them. `faceLayout()` leaves out what the
editor's rules refuse, and the add-on, asked with `cards: true`, answers with the slots it takes in no layout
(`refused`, `page_layout.refused_tiles`) instead of an error; the rest is asked again without them. A refused tile waits
with its name, and the console says which it was and why. Never let a layout of cards fail in silence.

**What it is loaded with, and when it stops.** What a screen runs is read from the add-on's list of installed plugins,
by the screen's id (`nodeOf` in `model/plugins.ts`, the key every part of the editor reads that list by). `codeFor`
waits for that list, so a preview that starts with the page is not started without its plugins' code, and
`GlassFaces.vue` follows `runsOn(screen)`: a plugin added or updated while the page is open gets its code without a
reload. A refresh the add-on refused or did not answer, as when the app restarts under an open page and a write waits
for its new token, is asked again by the preview ten seconds on, and no card is copied meanwhile (`failed` with
`final` false). A firmware that cannot go on (it did not load in this browser, or it threw in a frame) ends it for
that glass and that code: the cards keep what was kept from the last visit, or wait with their names, and nothing is
tried again and again.

**Parts of a card.** The editor answers on parts of a card: a click on its icon opens the icons, a click on its name
the name, a bedside clock's key opens that key's tile, and a free place under the clock takes the next tile. It knows
where they stand because the firmware says so: `preview_cards` (`web/wasm/firmware_preview.cpp`) reports, beside each
card's box, the box of its icon circle (`icon`) and of its name (`name`) where the card draws them, and for a key of a
bedside clock the tile that holds it (`parent`) and its place (`key`). `partsOf()` in `stores/faces.ts` keeps them
with the face, relative to the card, and `TileFace.vue` lays a transparent part over the picture at each, in shares of
the card so they stand right at any zoom. No number of the firmware's layout is written a second time in the editor.

**The glass's colours.** The page around the cards, its empty cells and the page bar take the firmware's own colour
roles (`theme.h`, read at build time) in the look the screen is set to (`model/glass-colours.ts`, set by `App.vue`), so
a screen in Dark mode has a dark page in the editor too, as its cards are.

**A tile on no page shows the plugin's own example.** A tile in the library has no id, and nothing of its own to read:
drawn as it is, it would say that it waits to be set up. The request names the slots that want the example
(`examples` in `POST api/firmware-preview`), and the add-on fills each with the plugin's `preview.yaml`, the file its
maker wrote for the plugins repository's bench: the tile's options, the answer of each fetch as the web service gives
it, the entities as Home Assistant has them, and moments written from now (`plugin_examples.py`). It goes through the
app's own shaping (`Plugins.tile_message`: the fetch's map, the entity's part, the bounds of the message), and nothing
is asked of a web service or of Home Assistant for it. The file comes from the plugin's folder, or once from GitHub at
the plugin's commit, kept under `data/plugins/examples`. A plugin without the file shows the tile as it waits.

**Drawing is quick, waiting is not.** A page of cards takes the firmware about 2 ms; a camera's picture takes the house
a second. So `GlassFaces.vue` does the two apart. As soon as the firmware has a layout, one sweep over its pages draws
every page and every card that has no picture yet, those in sight first (measured 2026-12-13 on a home's own screens: the
whole draft, 54 tiles, in 0.75 s from the first request). Only then is a page stood on whose cards wait, at most 5 s, three
times. A card that has a picture keeps it meanwhile.

**The firmware says what a card is doing.** `preview_cards` reports with each card `wait`, a picture it still waits for (a
camera, a cover, a map, a plugin's own), and `moves`, whether anything in it is in motion (a name that rolls by, a
spinner), both asked of LVGL and of the picture loader and never of a list of tile types. So a new card or a plugin waits
and moves right by itself: the page pointed at is drawn 20 times a second when a card on it moves, any other once a second, and
a card that waits for its picture turns its spinner over the tile's name.

**A card never shows what it was on another screen.** While a new picture is on its way the last one stands, but only of
the same screen (`useFace`): the library of the next screen holds the same tiles, and they stood for seconds in the look
of the screen before, pressed into this one's cells. And what the editor draws itself around them, the strip the library
stands on and an empty cell, has the colours of the glass it is for: the firmware's roles, and for a screen of e-paper
its ink table in the greys a panel shows (`web/firmware-theme.ts` `inkedRoles`, read from `theme.h` and `paper_ink.h`).

**Asked, not polled, and nothing copied twice.** The firmware is handed a new layout when the draft changed or a card is
asked for that it does not have, and new values when the add-on has them: the entity stream for the entities of the asked
tiles, at most every 5 s since in a home some sensor always changes, and a slow refresh behind it. A card is copied only
when the firmware says its pixels changed: `preview_cards` carries a count per card that moves when that card looks
different, and `preview_glass` one number for the page around them. A step in which nothing changed copies nothing, not
even the frame. The clock stops while nothing is asked for or the page is out of sight. While the layout changed and the
firmware does not have it yet, nothing is taken.

**A hidden tab holds no connection.** A browser keeps at most six connections to one host over HTTP/1.1, which is what
Home Assistant speaks, and shares them among all its tabs. An open stream holds one for as long as it is open, and an
editor has two: the app's news (`stores/inventory.ts`) and the values of the asked tiles (`FirmwarePreview.vue`). Three
tabs of the editor therefore held all six, also the two nobody looked at, and from then on nothing was answered in any
of them: tiles stayed dimmed or at their spinner without an error (measured 2026-12-14; the fifth tab opened after one
another did not load at all). A tab that is hidden now closes its streams and reads everything again when it is shown,
and eight tabs each stand in half a second. Every new stream does the same: open it only while the page is visible.

**The glass's own pixels.** A card and a page are kept at the glass's size, and shown through `CanvasPicture.vue`: scaled
once, with care, to the very pixels the place has on this monitor, instead of by the browser, which skips pixels of a
canvas it shows smaller and breaks thin letters. Shown at its own size or larger, a picture keeps every pixel.

**Kept between visits.** The cards are kept in the browser by the same key (`model/face-cache.ts`, IndexedDB). Nothing
waits for that keeping: an answer that takes longer than 1.5 s is no answer, a glass is asked for its keys alone, a
picture is read when its card comes near, and what was drawn is written once and again when the page is left. With 3214
pictures in it a single question took 21 s in Chrome, behind the editor's own reading and writing there, and the library
stood still for 54 s; since 2026-12-14, with 3200 pictures kept and a thousand entities, what was drawn before stands
0.3 s after a jump through the library and what is new in 1 to 2 s, in Chrome and in WebKit, over 24 changes of screen
and 120 jumps. A firmware that ended (a bad frame, a browser short of memory) starts again after 2 s, longer each time.

**What is shown is what is held.** A card of the library is asked for while it is near (`TileFace.vue` `far`), and
further away its place on the shelf holds no card at all (`LibraryShelf.vue`, docs/PAGES.md "The library"). The
pictures of cards nobody shows any more stay up to 48 MB (`stores/faces.ts` `trim`): a home has a thousand entities, and
Safari gives a page's canvases a few hundred MB in all and draws in none of them after that. A card whose own picture
did not come (a camera that is away) says so for five minutes, on the next visit to its screen too, and is tried again
after that (`lacking`). A card that shows no picture on this glass waits for none (`keeps_icon`, `tile_picture_lvgl.h`).

**The first time is said once.** A browser that has none of the preview's files fetches some three megabytes before
anything is drawn: one or two seconds at home, 10 on a line of 2 Mbit. While nothing of the page or the overview has a
picture yet, drawn or kept, one message says so with how far it is (`stores/first-drawing.ts`, `FirstDrawing.vue`), and no
card turns a spinner of its own. It comes after 0.6 s, so most visits never see it, and also after an update that draws the
screens anew, since every picture kept is then one of the version before. How far is counted in bytes as they come in
(`model/arrival.ts`) against the size each file had when the editor was built, so a proxy that leaves out the length does
not matter. A download that fails is said as well, and is asked again by itself. Until the editor's own script is there
(800 KB as Home Assistant packs it) the page shows the Tessera mark (`web/index.html`).

**Who draws.** This browser does, with the firmware in WebAssembly: nothing is quicker, and the app's machine is often a
Raspberry Pi. The app draws for a browser that cannot (`web/src/stores/who-draws.ts` `byApp`):

- one without WebAssembly, or without `DecompressionStream`, which unpacks the files: an iPad before iPadOS 16.4. The
  editor itself starts from Safari 15.4 on, since an iPad Air 2 gets nothing newer than iPadOS 15: the build writes nothing
  later (`vite.config.ts` `target`) and `web/tests/older-browsers.spec.ts` holds the source to what it cannot rewrite;
- one in which the firmware ended twice within five minutes (short of memory, files that do not come);
- one whose person asked for it: Settings, Drawing the tiles, "Let Home Assistant draw them", kept in that browser.

`AppPreview.vue` then stands where `FirmwarePreview.vue` stands (`GlassFaces.vue`, `ScreenPicture.vue`,
`LayoutPictures.vue`), is asked the same and answers the same: `capture(page)`, the page's cards and its pixels. It hands the
layout to `POST api/firmware-preview/draw`, which is the question of `api/firmware-preview` with the glass beside it, and
gets every page as a PNG with its cards. So the editor is one editor: the cards, the library, the choices ahead, the
keys of the pictures and what browsers keep are the same whoever drew.

There is **one drawing**, and nothing is made twice for it. `face_drawer.py` runs `drawer/draw.mjs` under Node, and that
loads the very files the browser loads, as the editor's build ships them (`static/drawer.json` says which is which;
Emscripten's script goes along packed, 0.3 MB in all). A new card, a colour or a plugin is drawn by the app the day a
browser draws it. What has to follow is the conversation alone: how a layout is handed over and what a card reports.
`web/wasm/test_app_draws.mjs` holds the two to the same pixels and the same cards on every kind of glass.

- **Its process.** It starts at the first question, ends a minute after the last, takes one question at a time and runs at a
  lower priority than anything else. It begins only with 400 MB of memory free. It gets no environment (so no token of Home
  Assistant's) and runs under Node's permission model: it reads the editor's build and its own script, writes nothing,
  starts nothing and makes no script out of a text, since it runs plugins' code, behind the same check as in a browser
  (`plugin_module.py`).
- **Node** is not in the app's image. It is fetched once, the first time it is needed, at one version with its SHA-256
  (`node_runtime.py`; docs/RELEASING.md, "Libraries a screen builds with"): 31 MB to download, 128 MB in the app's data,
  outside its backups. Meanwhile the editor says how far it is (`state: preparing`). A home that cannot fetch it, or has
  too little memory, is told why (`state: unable`): a browser that can draw does it again, and one that cannot shows
  names (below).
- **Two questions for a card's own picture.** A layout comes back at once as it stands (`waits`), and the editor asks again
  with `patient`: then the app fetches what the cards ask for, page by page, the page standing on the glass meanwhile,
  since the firmware drops a picture whose page is turned. It is handed the second it waits for a page to stand, not
  waited for. Whatever it asked is kept until it is answered: a question that was taken and dropped it asks again only
  after ten seconds.
- **A plugin's own question** (a forecast it fetches, a calendar's events) is the plugin's, not the layout's: it outlives a
  layout that is replaced, its answer is handed over with whatever is asked next, and until then the plugin's cards wait, as
  they do in a browser.
- **What differs.** Names stand at their beginning and nothing moves; what a tile reads is asked every fifteen seconds
  (a page that reads the same in the same minute is not drawn again); and there is no Preview to walk through where the
  browser cannot run one, since every touch would go to the app and back.

Measured 2026-12-15 on a Home Assistant Yellow (a Raspberry Pi 4 module, Debian 13 in the app's image): Node fetched,
unpacked, checked and the first page drawn in 10 s, once; then 1.3 to 3 s for the first question after a pause and 0.1 to 0.5 s for
the next (nine pages with 27 tiles 0.25 s, nine with 73 tiles 0.9 s), in 130 to 250 MB of memory. In the editor a first visit is
whole in 3 s, on a Wi-Fi where the browser itself takes 2 to 4. And in WebKit 15.4 itself (Playwright 1.22 in a container, a
page the size of an iPad): the pages and the library after 2.7 s, a tile chosen, dragged to a new page and set.

Pictures of every kind of tile made ahead were weighed first and left: 36 kinds in four sizes, two looks and 22 profiles
are some 6,300 pictures of about 3 KB, 18 MB in one language, and they would carry another tile's name and value.

**Where neither can draw, the editor still works.** The message of the first time stands for six seconds and then goes
(`first.without`): every tile is a card with its icon in the colours of its kind, its name and what it is (`TileFace.vue`
`known`), which is dragged, resized, added and sent as ever, and drawing is tried again behind it.

**No wait is for good.** The message ended only once something was drawn or the firmware ended, so a layout the app refused
each time it was asked, a download that stood still and plugins' code that never came each left it there for hours with
nothing in any log (a tester on dev, 2026-12-16; held by `first-drawing.spec.ts`, `plugin-faces.spec.ts`,
`stalled-download.spec.ts`). Now it ends after 20 s in which nothing came nearer (`QUIET`), not counting a hidden tab or the
Preview in front, and one toast says why (`faces.trouble`). A file of which nothing comes in for 15 s has failed
(`wasm/load.ts` `STALLED`), and after two of those the app draws. Plugins' code is waited for 15 s (`plugin-code.ts`
`PATIENCE`): the pages are drawn without it, and again with it when it comes after all. The app writes a layout it refuses
in its log, each reason once (`server.py` `undrawn`: "The editor cannot draw its tiles").

**A pale card is an old one.** A card that was kept from the last visit stands dimmed until it is drawn with what its tile
reads now. At home that is half a second, and for a card with a picture of its own a second and a half more; from far
away it is longer. Past half a second the page says so at the edge of its glass (`DevicePage.vue` `updating`), on a phone
as well. The preview does not wait for what it can skip: the firmware asks for a picture only once its page stood still for most of
a second (`camera_view.h` `SETTLE_MS`), since on a screen a page may be on its way past, and `capture` hands it that second.

**A canvas is emptied, not forgotten.** Safari keeps a canvas nobody refers to any more for as long as it likes and counts
it all the same (WebKit bug 195325). So who makes one lets go of it (`letGo`, `web/src/model/canvas-room.ts`), who shows
another's holds it (`hold`), and a canvas nobody holds and that left the page is made nothing wide. Without it one round
along four screens left 362 MB behind with 0.7 MB in sight; with it the most that stands at one time is 80 to 145 MB,
round after round, in Chrome and in WebKit (2026-12-14). `tests/test_editor_endurance.py` holds the editor to that and to
how long a jump through the library takes; `web/tests/canvas-owners.spec.ts` fails for a file that makes a canvas and never
lets go of it.

Starting the firmware takes a few seconds; at the next visit the cards of the last one stand at once, dimmed, until the
firmware has drawn them again. Nothing of this runs while no face is asked for, and the preview's own script is loaded
with the first preview, not with the editor.

**Kept in the app.** A browser's own keeping is only that browser's: a phone opened for the first time drew a whole
library again, and drawing is what a phone is slowest at. The app's host may be a Raspberry Pi, so the app draws
only for a browser that cannot (above), but it can keep what a browser drew. A picture depends on the glass, the firmware and the tile, never
on the browser, so what one drew is right for the next. The order is: this browser's keeping, then the app's
(`model/shared-faces.ts`, `screen_manager/app/face_store.py`), then the firmware.

- **What is shared.** The cards the library offers (asked for without a tile's id) and the overview's pictures. A tile
  of a draft is drawn anew anyway, and a draft's page is that browser's own.
- **Who gains.** A second computer or a tablet gets the library and the overview; a phone gets the overview, since its
  library is a list of names without cards (`Library.vue` `tilesView`).
- **Never a camera.** The card of a `camera.` or `image.` entity stays in the browser that showed it, out of the
  app's data. So does any other card whose key names such an entity (a plugin's tile of a camera, a tile with one in
  an option), and an overview picture whose page names one anywhere. The editor sends none (`shareable`,
  `showsCamera`) and the app takes none (`face_store.shareable`).
- **By name.** The app keeps a picture as `faces/<name of the glass>/<name of the key>` in its data: one line of JSON
  and the PNG. A name is a hash both sides work out alike (`faceName`, `face_store.name`; each side's test holds it
  to the same numbers). `POST api/faces/look` with a glass gives the names kept for it, asked once the first card is
  asked for; with `keys` it gives those pictures, sixty at most. So the editor asks only for what the app has, and
  an app that keeps nothing costs a first visit one small request.
- **The library waits for the app's word, briefly.** No card of the library is drawn before the app said what it
  keeps, or 1.5 s passed; a tile of the draft waits for nothing. A card on its way from the app is not drawn
  meanwhile (`faces.looking`).
- **Handing in.** What a browser drew of the library, and what it kept from before the app kept anything, goes to
  `POST api/faces/keep` once the page has been at rest for a few seconds, twelve pictures at a time.
- **Never out of date.** The key holds the firmware's build, the look, the language and the tile's options, so another
  firmware asks under other keys. The app lets go of what nobody asked for in thirty days, and of the pictures used
  longest ago past 64 MB.
- **A key follows the house where the card does.** A screen in its dark look is another glass than the same screen in
  its light look, so a library drawn by day is drawn once more the first evening, and both are kept from then on. And
  the tile the library offers of an entity can change with what the entity reads: a meter's range is a round one around
  its value (`model/sensor-look.ts`), a lamp's controls follow what it can do now. Such a tile is another card under
  another key, drawn by the browser that meets it. Measured 2026-12-14 on a house of 656 library tiles, a night after
  another browser filled the app: 622 of the 647 that may be shared came from the app, and the other 25 were sensors,
  lamps and numbers whose offered tile had changed.

**Drawn ahead.** After every update of the app the firmware is another one, so every picture has another key and all of them
are drawn anew, by whoever opens the editor first, while they look at it. The app's machine is on all night. So it draws
them when nobody is there (`screen_manager/app/faces_ahead.py`), with the same process as above, into the same keeping:
the next browser finds the library and the pages there, also one that cannot draw.

- **The editor says what there is to draw.** Only the editor knows which tile its library offers of an entity (its size,
  its controls, by what Home Assistant says it can do), and none of that is written a second time. While an editor stands
  open and nobody touched it for twenty seconds, it walks its whole library, a few entities a second, and hands the app the very layouts it
  would have its own firmware draw, each card with its key (`web/src/composables/useLibraryAhead.ts`, `POST api/faces/ahead`):
  the screen's own pages first, then the library in its order. It does that once a day for each glass, stops the moment
  somebody moves, and never tells of a draft that is not saved. A phone, whose library is a list, tells its pages alone, and
  what another browser told of the library stays.
- **The app keeps that** per glass (`data/ahead`), and draws what is not kept yet. After an update it writes the new
  firmware's name in each key, as the editor of that update will ask for it (`key_now`), and the pictures of the firmware
  before go. A glass no browser asked for in thirty days is forgotten.
- **Never in the way.** It begins when nobody asked the app anything for twenty minutes, no editor stands open in sight
  and no screen is being built; with 800 MB of memory free; and while its pictures take less than four fifths of the
  app's room for them. It draws one layout of at most 24 cards, rests twice as long as that took, and looks again whether somebody came.
- **Settings, Drawing the tiles** turns it off, and says how many tiles stand ready. With it on, Node is fetched the first
  time there is something to draw; a home where that fails (no internet) tries again the next day.

A card of the library is asked for once it is known which tile it is (`stores/entities.ts` `learn`, `TileFace.vue`). It
used to be drawn at once as a plain tile, and again a moment later with the controls Home Assistant says it has: twice the work,
a tile that changed under one's eyes, and a first picture that no app could have ahead.

Measured 2026-12-15. A home of a thousand entities, a browser that was never there before: the pages and the library in
sight stand after 0.5 s, where they took 1.7 s, and scrolled through at speed no tile waits and nothing is drawn. The same in a
browser without WebAssembly. On a Raspberry Pi 4 a library of 1,360 tiles takes 17 s of work, under a minute with its
rests, and 5 MB.

`web/wasm/test_plugin_module.mjs` builds the preview probe (`tests/fixtures/plugins/preview_probe`) into a module, loads
it into the real preview and reads back the line only that plugin's code can have written, its ticks, the card a tap
opens, and that a card's count moves only when that card changed. `tests/test_plugin_module.py` holds what the add-on
reads, refuses, fetches and keeps, `tests/test_plugin_examples.py` a plugin's example through the app's shaping, and
`web/tests/plugin-faces.spec.ts` the key, the asking, the sweep and the preview its owner draws,
`web/tests/face-layout.spec.ts` the layouts, and `web/wasm/test_face_parts.mjs` what the firmware says of a card.

See [the build instructions and current limitations](../web/wasm/README.md).
