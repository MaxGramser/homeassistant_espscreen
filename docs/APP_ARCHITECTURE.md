# The app: its layers and where a rule lives

ESP Screen Manager (`screen_manager/app/`) stands between Home Assistant, the screens and the editor. It keeps the layouts,
sends every screen its tiles, answers what a screen asks (a picture, a page of history, a list), builds the firmware and
serves the editor. The firmware's own map is docs/ARCHITECTURE.md.

## The layers

```
the editor (web/)          Home Assistant                 the screens
      |                          |                              |
  routes/  ----------------- home_assistant/                    |
      |                          |                              |
      +------- manager/ ---------+---- page_delivery.py --------+
                  |                    picture_service.py, live_stream.py (the camera port)
      core/, and a file or a package per subject
```

| Layer | What it is | What it does not do |
|---|---|---|
| `server.py` | Starts it all: the API, the camera port, Home Assistant, the manager and its loops | Know a subject |
| `routes/` | The editor's API: a controller per subject with the table of its addresses (`routes()`) | Decide anything: it reads the request, asks the manager or a service, and answers |
| `manager/` | The app at work: `Manager`, put together from a trait per subject, each with its state in `boot_<subject>` | Hold a rule that needs no state: that is in `core/` or the subject's own file |
| `home_assistant/` | Home Assistant as this app sees it: one websocket and its REST API | Know what a tile is |
| `core/` | What a screen is, what a tile can be and what travels between them: rules without state, a file per subject | Read a file, open a connection, keep anything |
| a file per subject | One thing done well: a calendar's events, a map card, the energy history, a sound | Reach into the manager; what it needs is handed to it |

A few subjects are packages, because they have parts of their own: `plugins/`, `firmware/` (the screens' YAML and the ESPHome
jobs), `build_server/` (the build servers and the choice between them), `reports/` and `mcp_server/` (docs/MCP.md). The head of each `__init__.py` says which file does what.

## How it is written

- **A trait per subject.** `Manager`, `Plugins`, `Firmware`, `Reports` and `HomeAssistant` are one object each to the
  outside, and a class put together from small ones inside. A trait keeps to its subject, and what they share is set up in
  the package's `__init__.py`.
- **Work of many steps is a class of its own.** One message, one save, one delivery, one build: an object that lives as long
  as the work, with a short method for each step and a method that reads as the list of them. `manager/tile_message.py`
  (`TileMessage`), `page_service.py` (`Saving`, `Round`), `page_delivery.py` (`Delivery`), `calendar_feed.py` (`Card`),
  `energy_history.py` (`Period`), `screen_update.py` (`ScreenUpdate`), `build_server/server_build.py` (`ServerBuild`),
  `reports/collection.py` (`Collection`) and `camera_rtc.py` (`Session`) are built this way.
- **A table before a row of ifs.** What differs per kind is a row: a setting (`SETTING_RULES`), a calendar's choices
  (`CHOICES`), an option of a tile (`core/option_rules.py`), a type's abilities (the generated catalogue).
- **No function over a hundred lines**, here and in the firmware: `tests/test_function_length.py`.
- **What runs by hand fits the app too**: `tests/test_tools_fit_the_app.py` reads every tool and diagnostic and holds its
  imports and calls against the functions as they are, so a renamed argument is found without a render.
- **Files go through `atomic.py`**, and a text a person reads through `i18n.py`.
- **Home Assistant is asked, never read from its `.storage`.** Those files are its own and change with any version. What its
  lists leave out, a screen's address and API key, `esphome_entries.py` asks for; `tests/test_esphome_entries.py` holds this.

## Where to start

| You want to | Read |
|---|---|
| add an address for the editor | the controller of its subject in `routes/`, then `routes/__init__.py` |
| change what a tile's message holds | `manager/tile_message.py`, then the subject's own file |
| change what may be saved | `page_layout.py` (the document), `page_service.py` (`Saving`: what this screen can take), `core/option_rules.py` (a tile's options) |
| change how a layout or a value reaches a screen | `page_service.py` (`Round`: what goes), `page_delivery.py` (how it goes), docs/PAGES.md |
| give an AI connected to Home Assistant another tool | `mcp_server/`, docs/MCP.md |
| change what an answer to a screen is | `manager/cards.py` and the trait of its subject |
| change how a screen's YAML is changed or a build runs | `firmware/`, docs/BUILDS.md |
