# A board of your own

Someone with a screen Tessera does not know can add its board to their own app and use it at once, without a pull request
and without a release: from a link to GitHub, from a folder on their Home Assistant machine, or from a zip someone sent
them. Its maker can also put it on the Boards page, where everyone finds it ("On the Boards page", below). A board file is written the way every file under `packages/boards/` is, so one that proves itself moves into this
repository as it is (docs/ADDING_A_BOARD.md).

Tessera's own boards come first. A board someone added stands at the end of New screen's list, never among the
recommended ones, and says who made it and what does not work or was never tried. The boards of the community list are
folded away under Tessera's own, and open with a click or when a search finds one.

## What a board is

A folder with two files:

| File | What |
| --- | --- |
| `tessera-board.yaml` | what the board is and how far it is |
| `board.yaml` | the board file, as under `packages/boards/`, its includes written `!include ../hardware/...` |

```yaml
tessera_board: 1
id: proto4            # keeps the board known; never changes
name: Brand
model: What is printed on the board
maker: Someone
version: "0.1"        # goes up with each change sent out
file: board.yaml
works: [Picture, Touch]
does_not_work: ["Sound: the codec has no driver yet"]
not_tested: [Standing up]
```

The three lists are required, also when they are empty (`[]`): who leaves one out has not said there is nothing. `choices`
may be there as in `boards.yaml`.

`screen_manager/app/board_file.py` holds what both files may say, one place for the app and for the maker's own computer:

- The blocks of a board file are a list (`BLOCKS`). No components from elsewhere, no Wi-Fi, no `!secret`, no include but
  Tessera's own parts, no files and no addresses, and of `esphome:` and `esp32:` only the usual lines.
- The substitutions the app writes itself (`KEPT`) are refused.

This keeps a board to describing hardware. It is no proof of good intentions: a lambda is C++ on a device in the owner's
network, and the machine that builds it compiles it. The editor therefore says to add a board only from someone you trust.

## From a board to a screen

1. **Read.** `screen_manager/app/own_boards.py` takes the two texts: from GitHub the newest release, else the newest commit
   of a branch, always pinned to its commit (`plugins/github.py`, as for a plugin); from `/config/tessera-boards/<name>/`; or
   from a zip, which is never unpacked to disk.
2. **Worked out.** `tools/own_board.py shape` works out the glass, the grid and the letters with the code that writes
   `boards.json` (`generate_board_shapes.shape_of`), in a process of its own without the app's environment.
3. **Kept.** `/data/own_boards/own-<id>.json` has both texts, where they came from and the shape. The shape goes into
   `core.SHAPES` with an `own` block; from there on it is a board like any other. `BOARD_KEYS` stays Tessera's own.
   A newer app works the shapes out again when it starts; one that no longer reads keeps the shape it had.
4. **Built.** The screen's YAML builds from `packages/own_board.yaml` (the core and all components, written by
   `tools/generate_entries.py`) and includes `<screen>.board.yaml` beside it: the board file with its includes written as one
   package from GitHub, in the same order and from the same `GITHUB_REF` as the screen. `BOARD_ID` in the screen's own YAML
   is `own-<id>`, so a board of someone else never reports itself as one of Tessera's.

There is no ready-made firmware for such a board: it is always built.

**A screen keeps its board** until its owner updates it. A new file from the maker shows up under Screen settings > This
board; updating writes the screen's `.board.yaml` again and builds it. An app update never changes it. A board in use
cannot be forgotten, and an `id` belongs to where it came from: another board under the same `id` is refused until the
first is forgotten.

## On the Boards page

Plugins > Boards shows the boards other people made and keep up. Each lives in its maker's own repository; the plugins
repository lists it in `boards/<id>.yaml`, and its docs/BOARDS.md is the manual for makers. A workflow there reads every
new release, checks it with `tools/own_board.py listing`, has ESPHome compile it with Tessera on it, and writes
`community-boards.json`. That list names **only releases that were built**.

`screen_manager/app/community_boards.py` reads it, at most every ten minutes and when someone looks: the dev app from the
branch dev (main while dev has none), every other app from main. The app runs nothing of the list. Someone who chooses a
board gets it from its maker's repository at the commit the list names, through the same check as any board of one's own,
with `source: index` in its record.

- **An update** is a newer release in the list, from the same repository and folder. Screen settings > This board says what
  changed, from the maker's `CHANGELOG.md`, and the owner decides.
- **`waits`**: the newest Tessera does not build this board. `Updater.state_for` then offers a screen on it no update and
  `start` refuses one, with the reason (`CommunityBoards.held`). The screen goes on as it is; its maker got an issue.
- **`since`**: from this Tessera on only the listed release is known to build. A screen that still has an older one gets the
  board and the new Tessera together, with the board's own update; its ordinary update waits for that.
- **`blocked`**: a release or a board nobody may build. It is not shown and not built, and a screen that has it says why.
- **Without the list** (no internet, a file that does not read, a board that left it) nothing changes for a board that is
  in use: its files are kept in `/data/own_boards/`, and the last good list in `/data/community_boards.json`.

The photo comes through the app (`/api/boards/community/<id>/photo`), kept per release, because the editor shows no picture
of another address.

## What people think of a board

A heart, one to five stars and the homes a board is in, by the rules of the plugins (docs/PLUGINS.md, "Likes, ratings and
counting") and along the same way: the website counts, the tessera-plugins repository copies the numbers into
`board-stats.json` every hour, and the app reads them there (`board_numbers.py`). Looking at boards asks the website nothing.

- **A heart** is for any board of the list. The first one asks once whether it may count in a public number.
- **Stars** are for a listed board a screen here has, and go with the board's version. They show from three ratings.
- **Counting** is off until the person turns it on, on the Boards page, where the switch stands once a screen here has such
  a board. Once a day, and after a change, each board's id and version go to the website. Turning it off deletes them.

They have a file (`board_likes.json`), a random key and a yes of their own: who agreed that their plugins are counted said
nothing about their boards. The routes: `PUT api/boards/community/<id>/like` (`{"like": bool, "consent": bool}`),
`PUT api/boards/community/<id>/rating` (`{"stars": 1-5 or null}`) and `PUT api/boards/community/counting` (`{"on": bool}`).

## The kit in the app

The app's image holds only `screen_manager/`, and reading a board needs Tessera's parts. `screen_manager/app/board_kit/` is a
copy of what it takes, written by `tools/generate_board_kit.py`. Never change a file there: change the original and run that
tool. `tools/check.sh` and `tests/test_own_boards.py` compare the two.

## The helper package

New screen > I have another screen > Add a board with a link or a folder has **Download the board helper**: a zip a person
opens in an AI that can run commands, such as Claude Code, to make a board work. `own_boards.helper_zip` makes it from the
kit, so it always has the parts of the app it came from. Its own texts are `board_helper/`:

- `AGENTS.md`: the recipe for the AI, from finding out what the board is to handing it over, and what it may not do;
- `README.md`: the same for the person, short;
- `my-board/`: the two files to start from;
- `probe/`: firmware that looks on the I2C bus, and firmware for the display and the touch alone.

`tools/own_board.py` in it does the app's own check on the maker's computer (`check`), writes a YAML to try the board with
(`try`) and makes the zip to send (`pack`). For the Boards page it cleans a photo (`photo`), says whether the board may stand
there (`listing`), and writes the maker's repository and the entry for the pull request (`share`).

What comes out is a folder: put it in `/config/tessera-boards/`, send its zip to someone, or share it with everyone.
`AGENTS.md` takes the AI through each of them, up to the pull request and later updates.
