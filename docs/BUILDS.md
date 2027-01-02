# Builds: one line for everything that builds

Everything that builds a screen's firmware in Tessera Screen Manager waits its turn in one line: a firmware update (one screen, Update all, the nightly round), a plugin build, New screen, and Firmware & USB with
its YAML check. Nothing is refused because something else builds. It waits, and the editor says what it waits for. The
machine Home Assistant runs on compiles one firmware at a time, and every build server one beside it (Several builds at
once, below).

The line is `screen_manager/app/build_queue.py` (`BuildQueue`). The Manager holds one (`manager.build_queue`), and it is
the only thing that starts an ESPHome job (`Firmware.start`).

## What a build is

A build is what was asked for one profile, with the steps of its kind:

| Kind (`by`) | Who asks | Its steps |
|---|---|---|
| `update` | Update, Update all, the nightly round, Reinstall from dev | `Updater.update_one`: install (over the bridge on a board with 4 MB when it must), wait for the screen to report the firmware, settle |
| `plugins` | Plugins page, a screen's Plugins tab | install the screen's firmware with its plugins file, then settle the plugins (`Plugins._built`) |
| `icons` | A screen's Icons page, Put on every screen | install the screen's firmware with its plugins file, then settle its icons (docs/ICONS.md) |
| `install` | New screen, Firmware & USB | one ESPHome action: build, install or download |
| `check` | Override YAML, Firmware & USB | `esphome config` |
| `drawing` | Draw this tile, in the editor | a plugin's code for the preview (`plugins/drawing.py`); of no screen |

A build has the places it needs (Several builds at once) and gives them back as soon as it only waits.

## The order

- As asked, one after the other.
- What a person follows on the page goes first: New screen, Firmware & USB and the YAML check (`attended`) go before
  the updates and plugin builds that wait. They never stop the build that runs.
- A build that runs is never stopped for another. Only a person stops one (Cancelling a build, below).

## One build per screen

What is asked for a profile that already waits joins that build (`Build.join`):

- A plugin asked while the screen's plugin build waits builds once, with everything asked for it.
- A plugin build and an update of the same screen are one build. An update builds the screen's plugins file too, so the
  build becomes the update and settles the plugins once the screen's firmware went on (`installed`).
- An update asked again while it waits or runs stays the one update it is.
- What is asked while the screen's own build runs waits for a build after it. That build may have read its YAML
  already.

What a person follows (`attended`) never joins and is never joined. The same request twice (a second click) waits once.
However many computers build, two builds of one screen or one profile never run side by side (`BuildQueue._in_the_way`):
the second waits for the first.

A plugin build whose plugin parts changed starts from an empty build folder (`Build.fresh`, `Firmware.clean_build`),
and so does the build it joins. ESPHome never takes a file it wrote into the build folder away again (it wipes the
folder only when a component it had is gone), so a part that needs what an earlier build left a placeholder for would
find the placeholder (docs/CAMERA.md, Screen camera's video). The compile cache outside the folder stays.

## Several builds at once

`screen_manager/app/build_places.py` (`Places`) knows who is where. There is a place on every build server, and there are
two on this machine: ESPHome's (`MACHINE`) and the one for heavy work (`WORK`).

| A build that | Needs |
|---|---|
| compiles on a build server | that server; ESPHome here only for the seconds it packs the YAML |
| compiles here | both places here, so nothing else runs beside it |
| uploads, or checks a YAML | ESPHome here |
| draws a plugin for the preview | the place for heavy work |

So two screens compile at the same time on two build servers, and this machine never compiles two. Two ESPHome commands
at once would share the folders it fetches packages into, which is why packing, checking and uploading take turns here.

The line starts a build when what it needs first is free, and passes one by that has to wait for a place another can do
without. A build that has started goes before one in the line. Each ESPHome step is a `Job` of its own with its own
process and log (`firmware/job.py`), and a build's `Seat` is the only thing that gives it places. A build gives back what
it holds before it asks for something else, so two builds never wait for each other. The one exception keeps its
server while it packs; whoever has this machine then never waits for a server with it.

## Rounds

Update all and the nightly round are a `Round`: one build that fails leaves the builds of its round that still wait out
(`skipped`), so a bad build never reaches the next screen. Builds asked apart, such as another screen's Update or a
plugin build, stay in the line. A build of the round that someone also asks for by itself (its screen's Update or
Reinstall from dev, a plugin that joins it) leaves the round, so it is never left out for another screen's failure.

## Following a build

Every build has an id. The line goes to the editor with every live answer of the app, the inventory it pushes over its
event stream (`light_payload`): `line` holds what runs, what waits in order (with its turn, `place`, and the profile it
waits for, `after`) and the last builds that ended (`ENDED`, newest first), with how each ended (`ENDS`: `success`,
`failed`, `skipped`, `interrupted`, `cancelled` for one a person stopped, or `retry` for an update that goes once more at
the end of the line), its `reason`
and the memory it had. `builds` (`Manager.builds`) is, from the same look at the line, the build on its way for each
screen (`id`, `by`, `state`, `place`, `phase`, `plugins`, `stage`); a YAML check builds nothing and has no record
there. Every change of the line asks for a live answer (`BuildQueue._changed`), and so
does a new ESPHome step or memory plan of the build that runs (`Firmware._changed`).

Logs are too large for every live answer. The log of every build that runs is in the firmware answer (`logs` of
`GET api/firmware`, by the build's id), asked every few seconds only while someone follows a running build. The log of one build that
ended, also after the next one started, is `GET api/firmware/builds/{id}/log`.

In the editor, the builds store (`web/src/stores/builds.ts`) is the one place that reads them: `line`, `lineBuild`,
`buildOf` and the outcome of a build that ended all come from the inventory, the logs through `buildLogOf` and
`loadBuildLog`. `useLineBuild` (in `composables/useFirmwareJob.ts`) follows one build by its id: New screen, Firmware &
USB and the YAML check use it. A view keeps only which build it follows. Never follow a build by "what runs now": several
builds can run, and the next one starts at once.

## Cancelling a build

A person can cancel a build that waits or runs (GitHub #499), for instance the build a plugin install starts when they
would rather build on another computer. `POST api/firmware/builds/{id}/cancel` (`BuildQueue.cancel`) answers with the
build, and refuses one that ended already or that the line no longer knows.

- A build that waits leaves the line at once (`drop`). The builds after it move up a turn.
- A build that runs has its task cancelled. That stops whatever step it is at: ESPHome's process group is stopped
  (`Job.stop_process`, the same as when the app stops), a compile on a build server sends that server `cancel_job` for the
  job it sent, also before the server answered it (`BuildServer.compile`), and a build that waits for a server or for its
  screen stops waiting. Builds that run elsewhere go on. Its log ends with `Cancelled.`
- A build cancelled after it began but before its steps started ends without running a step.

It ends `cancelled`, never `failed`: nothing failed, so the rest of its round goes on, no Home Assistant notification is
left, and the next build in the line starts. What it brought for the screen's plugins settles as a failed build does
(`Plugins._built`): the screen still runs what it ran, so the plugins file goes back to that, and the plugin stays listed
with the kind `cancelled` and its key to build again. The plugins an update took along (`join_accepted`) settle the same
way, so the next look at the plugins (`Plugins.settle`) does not start the build again by itself. What already went onto
the screen before the cancel stays said (`installed`).

In the editor the builds store's `cancelBuild` is the one way to cancel: it asks first (useConfirm, in red) and then sends
the request. The head's list of builds (`BuildList.vue`) has a cross on each row, a screen's build note (`BuildLog.vue`)
and Firmware & USB have a Cancel build key; `canCancel` says where it is offered.

## Kept logs

The line keeps its last builds in memory, and those are gone when the app restarts. A build the app restarted during is
the one whose log matters most, so every build that runs an ESPHome step also writes its log to disk
(`screen_manager/app/build_logs.py`): `/data/build_logs/<key>.log`, line by line as ESPHome writes it, with
`<key>.json` beside it (kind, profile, screen, plugins, when it started and how it ended). A log whose build never ended
reads as `interrupted`. The newest 40 stay; the clean-up of build files leaves them alone. The lines are redacted before
they get there, as on the page.

A plugin build the app restarted during (an update of the app, a restart of Home Assistant) starts once more by itself:
its plugins file already holds the plugins, so `Plugins.settle` queues the same build again as soon as the screen has an
address, at the start (`resume_after_start`) and whenever the editor asks. The record is marked `resumed`; a build that is
cut off a second time, or a screen still without an address ten minutes after the start (`RESUME_WAIT`), counts as failed
(`interrupted`), with the log it wrote until then.

A build installs at the screen's address (`Updater.resolve`): its IP address sensor, else an address typed in for an
update, else the host Home Assistant's ESPHome integration reaches it at (`Manager.entry_host`, from that integration's
diagnostics: `screen_manager/app/esphome_entries.py`). The last one is for a screen without the Wi-Fi sensor, such as one
on Ethernet (GitHub #551).

A build names its log by that key (`log` in the line), and so does a plugin that did not build (`log` on a failed plugin,
`failed_update.log` on an update the screen went back from). `GET api/firmware/logs` lists the kept logs, newest first,
and `GET api/firmware/logs/{key}` sends one as a file. In the editor:

- A screen's Plugins tab says first what did not build on it (`PluginFailures.vue`, `plugins.failuresOn`): the plugin,
  the version, why, and the log to download, with the way to try again. It stays until the plugin builds or is taken
  off. When the build stopped on the plugin (not a restart of the app), it also offers an issue at the plugin's GitHub
  repository, filled in with the plugin, version, board, firmware and the line it stopped on (`issueUrl` in
  `web/src/model/plugins.ts`), naming no screen or home; the person attaches the log they downloaded.
- A plugin's details and the screen's build note (`BuildLog.vue`) offer the same download.
- The screen's Plugins tab lists its last builds with their logs (`BuildHistory.vue`).
- Firmware & USB shows the log of the build it follows first, as tall as the window allows (at least 320 px, up to
  two thirds of the window) and following its last line unless the reader scrolled up, and folds every kept log away
  under it, closed until it is opened, to download (GitHub #473).

## Building ahead

A build holds its places while ESPHome compiles or uploads, and gives them up while it only waits
(`BuildQueue.handoff`): while its screen restarts and is checked, and in a round while it waits for its turn to install.
The next build compiles meanwhile. Its next ESPHome step takes a place back before anything that waits in the line
(`BuildQueue.step`, for the build of its task, `build_queue.CURRENT`), after what runs there now. A build that gave its
places up still runs for its screen (`aside`, and `on_the_way`).

In a round of more than one screen an update is made in two steps (`Updater.build_and_install`): `build` (compile, on a
build server when one can), then `upload` (Firmware's action that sends what the last build made, also the build
server's images). Between the two it waits, beside the line (phase `ready`), until every screen before it in the round
has ended: its install goes only once those passed their check (they report the new firmware and stay up through
`settle_seconds`). A screen before it that failed ends the round, and the build made ahead is not installed
(`skipped`, `addon.updates.round_stopped`). A screen updated alone builds and installs in one `install`.

A failure that says nothing about the firmware does not end the round: a download the build needs that did not come
(`network`) or a screen that was away for its upload (`offline`, `Updater.passing`, by `build_failures.PASSING`). That
screen goes once more, at the end of the line in the same round (its build ends `retry`, `Build.attempt` 2), with what
it brought for the screen's plugins and whoever waits for its end; a second failure is a failure. A screen that was away
goes once more only with other screens of its round between. While a build waits beside the line no other build of its
screen starts (`BuildQueue._pick`): it would install over it or empty its build folder. A build keeps every step's lines
(`Build.logs`), so one made ahead keeps its compile log as well as its upload's, and a step refused before it ran (a file
that went, a wrong address) leaves no step and no log behind. A plugin build gives its
places up as well while its screen restarts and confirms the plugins (`Plugins._verify`). There is no pause between two updates
of a round any more: the check is the wait.

With build servers, each compiles a next screen while this app uploads to one screen and waits for another, so they are
busy as long as a round has screens left to build. The installs stay in the round's order, whichever build is done first.

## The steps of a build

Every place that shows a build shows its steps (`BuildSteps.vue`, `web/src/model/build-steps.ts`): waits its turn,
builds (on the build server or here), sends it to the screen, the screen confirms. The add-on says the ESPHome step a
build is at (`stage`: compile, upload) and the build's own phase (`verify`), and for a build that ended the step it got
to (`stage`) and whether the screen confirmed (`verified`).

A plugin build waits after its upload until the screen has restarted and says, in its hello, that it runs the plugins
at the versions built (`Plugins._verify`, up to four minutes). True is a confirmed build; false a screen that came back
without them (a plugin that crashed at boot), which the editor answers with the version before (below); null a screen
that could not tell. A build that went well stays on the page for ten minutes with its steps done.

## Why a build failed

A build that fails is given a kind (`failure_kind` in `screen_manager/app/build_failures.py`, the one place that reads a
build's log for its cause), and for a plugin build each kind has its own words and its own way out in the screen's
Plugins tab (`PluginFailures.vue`):

| Kind | What happened | The way out |
|---|---|---|
| `plugin` | a compiler error in the plugin's own component (`blame`) | a filled-in issue at the maker's GitHub, with the log |
| `memory` | this Home Assistant ran short of memory (build_memory.py) | a build server |
| `offline` | built, but the screen was not there for the upload | installed once more by itself within a minute of the screen being back (`Plugins.SETTLE_EVERY`), once |
| `network` | a download the build needs did not come | tried once more by itself at once; then a key to try again |
| `interrupted` | the app restarted during the build | built once more by itself after the start (above); this kind is a second cut |
| `build` | anything else | the log, and the issue at the maker |
| `cancelled` | a person cancelled the build (Cancelling a build, above) | a key to build it again; no issue, no notification |

The app holds a build's last 300 lines in memory. A compiler that stops leaves the others at work, and their warnings can
push its error out of those, so the log keeps the lines that name a cause (`names_cause`, `build_logs.Tee`) and a job that
fails writes them again as its last lines.

A failure is said in Home Assistant too: one notification per screen (`tessera_plugins_<screen>`), taken away by the
next build that goes well (`Plugins._tell_home_assistant`, through `ha_notice.py`, the one way this app leaves a
notification in Home Assistant). The page's own message after a failed plugin build opens the
screen's Plugins tab.

## A version that does not run well

A plugin build that went well keeps what the screen ran before (`before` on the record, its files kept as the release's
snapshot). The plugin's details offer "Back to <version>" (`POST api/screens/{inbox}/plugins/{plugin}/back`,
`Plugins.go_back`), first of all when the screen came back without the plugin. It is a plugin build like any other: a
failure keeps what runs.

## Updates of a screen

A screen's updates are in one card at the top of its Plugins tab (`ScreenUpdates.vue`): its firmware and each plugin,
from the version it runs to the new one, and one key for all of it. `POST api/screens/{inbox}/update-everything`
(`Plugins.update_everything`) writes the plugins file with the new versions and starts the firmware update, which builds
that file; the plugins settle with that build. Without a firmware update it is a plugin build.

The sidebar names a screen's plugin updates beside its name (a key that opens its Plugins tab) and marks a plugin that
did not build. The Updates card of the settings lists the screens with plugin updates, and lets the nightly round start
at an hour of the owner's choosing (`hour` in `updates.json`, three hours from it; `Updater.round_day` keeps a window
past midnight one round; the summary sends `hour` and `window`, so the editor shows the add-on's own numbers). That an update waits is said in Tessera
alone: Home Assistant gets a notification only when something failed.

A screen that runs another project's firmware (TECHO5 on an Echo Show) is offered no firmware update: its number only says
which protocol it speaks. It is known by its **Screen layout** sensor without a **Screen board**, which Tessera's firmware
has had together since 0.2.80 (`other_firmware` in `core/discovery.py`, `Updater.state_for`).

## Before a build

`build_room` in the live answer says whether this Home Assistant has the memory a build needs: free memory against the
heaviest file (build_memory.py), and whether build servers take the builds. Tight without a build server, the
editor says so where builds are started (`BuildRoom.vue`), with the two ways round it: a build server, or ESPHome
Device Builder on a computer. Building here stays the default; nothing is refused.

The editor also counts the plugin host for the first plugin on a 4 MB screen (`PLUGIN_HOST_KB` in
`web/src/model/plugins.ts`, #440), and New screen refuses a name with `"` or `\`, which would break the C++ strings it
goes into (#453).

## After an update of the app

A page keeps the editor it loaded, also after the app was updated or the dev app rebuilt, and an old editor against a
new app may not understand what the app sends. Every live answer names the editor the app serves (`editor`: the
`index-<hash>.js` its `static/index.html` names, `server.editor_bundle`). A page that runs another one reloads itself as
soon as nothing is in progress: no unsaved change of a screen, no plugin work the page holds (`plugins.pending`: the
tray, a change on its way), not in New screen or Firmware & USB (a flash from the browser would break off), not writing a
troubleshooting report. Until then it says so once, with a key to reload now (`web/src/stores/editor-version.ts`). It
reloads at most once for one editor the app serves (kept for the tab), so it never loops. Under SCREEN_DEV the live answer
reads the bundle with the page, so a fresh `npm run build` reloads the page once.

## On a build server

A Raspberry Pi takes a long time over a screen's firmware and can run short of memory. When a faster computer on the
same network runs an ESPHome build server, the app sends its builds there instead. The build server is ESPHome's own
remote build: the app speaks the sending side of it, as an ESPHome Device Builder does when it sends builds. You can
connect more than one, and then as many screens are built at once as there are servers free.

### Setting one up

1. Start a build server on the faster computer, one of these:
   - **ESPHome Desktop.** It builds for other devices from the start.
   - **ESPHome Device Builder** (in Docker, or the ESPHome app of another Home Assistant): Settings → Build server →
     Enable remote build.
   - **Without a screen:** `esphome-device-builder --remote-build-only <folder>`. It prints its fingerprint and a
     one-time pairing key.
   The build server listens on TCP port 6055. A firewall has to let that port through (Windows blocks it by default).
2. In Tessera: **Settings → Build server → Connect a build server**. Type the computer's IP address or host name (an
   app in Home Assistant cannot look for it on the network) and press **Look it up**.
3. Compare the seven emoji with the fingerprint the build server shows. Pair only when they match.
   - A headless build server asks for its one-time key, and lets Tessera in at once.
   - ESPHome Desktop and Device Builder: open **Pairing requests** there, check that Tessera's emoji match, and accept
     it. The card waits for that and then shows the server as Online.
4. Its switch is on from then on. Every build goes there: updates, plugin builds, New screen and Firmware & USB.
5. Another computer? **Connect another**, in the same way. It goes to the end of the list.

### Which one builds

The servers stand in a list, and you decide the order: drag a row by its handle, or choose it with Tab and move it with
the arrow keys. Put the fastest first.

- The first server in the list that is on, online and free builds. Is it busy, then the next one does.
- Are all of them busy, the build waits for the first that is done.
- Is none of them there, the machine Home Assistant runs on builds it. That is the last row of the list.

**A computer that is not always there**, such as a laptop, can be in the list. While it sleeps its row says Offline, which
is no error, and the next one builds. The app notices a computer that went to sleep within about a minute, also in the
middle of a build, and it is used again about half a minute after it is back, for the builds that start from then on.

**Every row has a switch**, Home Assistant's own row too. Off is a pause: the server stays connected and keeps its place,
finishes what it builds, and gets nothing new. With Home Assistant switched off a screen is never compiled there: when no
server that is on is online, the builds wait as long as it takes and start by themselves once one is. Each says what it waits
for, and you can cancel it. One row always stays on. What is light stays on Home Assistant's machine whatever its switch
says: packing, checking and installing, and the drawing of a plugin for the preview.

Builds that wait are in the app's memory, as all of the line is: after a restart of the app you ask for them again. A plugin
build starts again by itself (Kept logs, above), and a nightly round comes back the next night.

### When a server gets another address

When a build server gets another address (a router hands out a new one, or its network cable goes out and it is on
Wi-Fi), the app finds it again by itself: Home Assistant knows which devices are on the network, and among those with
the server's name only the one with its fingerprint is taken (`BuildServer._find_again`,
`home_assistant/neighbours.py`). It does not work when Home Assistant knows the computer by a wholly different name;
then pair it again at its new address.

A build server and Tessera must reach each other on the local network. Over a VPN or across networks it may work,
but ESPHome does not support remote builds there, and neither does Tessera.

### What happens in a build

- The app packs the screen's YAML with `esphome bundle` (its includes, the secrets it uses, local components) and
  sends it. Plugins kept in a folder beside the ESPHome folder go into the bundle too, which `esphome bundle` alone
  leaves out. Packages and plugins from GitHub are fetched by the build server itself.
- The build server compiles with the ESPHome version this app builds with: it installs that version once, beside its
  own, so a screen is the same firmware wherever it was built. The first build of a new version takes a few minutes
  longer there.
- The images come back into the app's build folder (`/data/build/<screen>/server`), and everything after the build
  runs here as before: the update over Wi-Fi, USB, the download for the browser, the bridge and the wide partition
  table on boards with 4 MB of flash (`esphome upload --file`).
- An update builds, then installs, the same YAML: the install takes the build just made instead of asking the server
  again. A YAML that takes its packages from a ref that moves is the same text after every push, as the server
  fetches the ref itself, so its build is taken again only within two minutes, the update it was made for. Only a
  release tag (`screens-v0.4.110`) or a full commit hash of 40 characters builds the same whenever; every other ref
  may move, a branch by any name (`main`, `dev`, `release-candidate`, a hotfix branch), a short hash, and a YAML that
  names no ref at all (`REUSE_MOVING_SECONDS`, `follows_branch`).
- The page says on which server a build runs and at which step (packing, sending, waiting, building, fetching), and each
  server's row in the Build server card says what it builds now, or how its last build went.

### Debug information

A firmware's ELF is some 135 MiB on an ESP32-P4, of which all but 11 is debug information, and Device Builder from 1.30.0
on packs it twice and refuses a bundle over 256 MiB unpacked. So the app asks the server's linker to leave the debug
information out (`-Wl,--strip-debug`, one line `build_flags:` under `esphome:` in the bundle; the YAML in the ESPHome
folder stays as it is). Measured on a Guition 10.1 (2026-12-23): 39 MiB instead of 287, and 16 over the network instead
of 102. A YAML that has `build_flags:` under `esphome:` itself goes as it is.

**Keep debug information** on the Build server card is for finding the cause of a crash: the linker packs the
information instead (`-Wl,--compress-debug-sections=zlib`, 125 MiB unpacked), the app keeps the ELF as
`build/<profile>/server/build/firmware.elf`, reads the screen's crashes with it, and the card offers it as a download.
It has to be on before the build that crashes, since a crash is read only with the ELF of that very build. Reading needs
`addr2line`, which is on this machine once it built a screen itself; elsewhere, use the download. The file holds the
Wi-Fi password and the screen's keys, as the firmware does.

### When it builds here instead

A build goes to the next server in the list, and runs here when none is left, when a server:

- is switched off, not paired, or not reachable;
- forgot Tessera (pair it again) or answers with another fingerprint than the one you checked;
- drops its link during the build, does not take the build, cannot install the ESPHome version, or the firmware does not
  come back.

The build's log and the page say why. A build that loses its server this way starts once more on the next. It goes back
to a server it lost only after that server was linked anew, and after three losses on one server not at all
(`Jobs.LOST_MAX`), so a link that keeps dropping never keeps a build going round. With Home Assistant's own row switched
off the build waits for a server instead; when every server turned it down for good it fails and says so.

When a server could not install the ESPHome this app builds with, it cannot build until that is put right, and the
page says so: its row in the Build server card shows **Needs an update**, the Builds row of Settings says the same,
and the card gives the advice (update ESPHome on the build server to the app's version or newer, or use another
computer when it cannot install that ESPHome at all) with what the server itself said under it (`last.detail` in the
card's view): its own sentence and the last lines of its pip run, where the reason stands. The app keeps both ends of
that text and takes a password out of an index's address (`said`). Until then the other servers build, or this machine.

A server on another ESPHome than the app's is fine as it is, older or newer: installing the app's version beside its
own is what it is for, and the card tells nobody to update for that. A server on the very version the app builds with
installs nothing.

A Mac with an Intel chip is the case that cannot be updated out of. Packages ESPHome depends on stopped shipping
ready-made builds for it:

- ESPHome 2026.9 needs a `cbor2` that is built with Rust there (github.com/esphome/esphome/issues/20286). Install
  Rust on that computer, or pin the package to its last release with a ready-made build (`PIP_CONSTRAINT` pointing at
  a file with `cbor2==5.9.0`, in the build server's environment).
- ESPHome 2026.11.1 cannot be installed with pip on an Intel Mac at all, whatever is installed there: it pins
  `cryptography==50.0.2`, which has no build for Intel Macs, while its own `aioesphomeapi` asks for `cryptography<49`
  on such a Mac, so pip ends with `ResolutionImpossible`; and its `smp` asks for `cbor2` 6, which is built with Rust
  there. Updating the build server does not help, since the build server's own ESPHome 2026.11 would have to be
  installed the same way. Use another computer as the build server. The way round for someone who keeps the Intel
  Mac: with Rust installed, make the environment the server looks for by hand
  (`<its folder>/.esphome/.remote_builds/venvs/esphome-<version>`: a venv with `esphome==<version>` installed without
  its dependencies, then everything ESPHome's package asks for except its pin of `cryptography`, and
  `cryptography==48.0.1`). The server uses an environment that is there when `python -m esphome version` in it says
  that version, and asks pip only when it is not. It has to be made again for every ESPHome the app moves to.
  `docs/open-issues/build-server-cannot-install-esphome-2026-11.md` has how this was found.

A build that fails on the server itself (a compile error) fails: the same YAML fails here too, after a much longer
wait. Its log is the server's.

### For developers

- `screen_manager/app/build_server/` is the pairing, the links and the builds: `servers.py` (`BuildServers`) keeps the list
  and its order, `server.py` (`BuildServer`) is one of them with its link and its build, `link.py` the wire. Which
  computer builds is one answer of one pure function, `choose` in `choice.py`: on this server, here, or wait for that one.
  No other place decides it.
- The list is `build-server.json` in the app's data folder, with the one key this app has for all servers. The file of an
  app that knew one server is taken over at the start, and kept once as `build-server.v1.backup.json`.
- `BuildServer` notices a dead link by itself: a ping every 15 seconds, and a link that said nothing for 45 is closed
  (`PING_SECONDS`, `DEAD_SECONDS` in `link.py`). It tries again every 20 seconds, and looks for a new address every 30.
- The live inventory carries the list as `build_servers`, and the build line `where`, `server`, `remote`, `fallback` and
  `waits` (`BuildQueue.view`, `Manager.builds`). The API is `GET` and `PUT api/build-servers` (the order, Home Assistant's
  own switch, the debug information), `POST api/build-servers/preview` and `/pair`, and `PUT` and `DELETE
  api/build-servers/{id}`. The editor's card is `web/src/components/BuildServerCard.vue` with a `BuildServerRow.vue` per
  server and `BuildServerPairing.vue`, the steps' words `serverStep` in `web/src/model/screen-status.ts`.
- The protocol is Device Builder's peer link (github.com/esphome/device-builder, docs/ARCHITECTURE.md "Remote build"
  and docs/API.md): a WebSocket on port 6055, a Noise XX handshake (`Noise_XX_25519_ChaChaPoly_SHA256`), then
  encrypted JSON frames. It has no version number; a frame the app does not know is ignored, and anything it cannot
  read ends the session, which means a build here. Asked upstream: github.com/orgs/esphome/discussions/3910.
- `tests/test_build_server.py` runs a small server in the test that speaks the server's side, `tests/test_build_servers.py`
  two of them, with every case of the choice, and `web/tests/build-server-card.spec.ts` holds the card. To try the real one:
  `uvx --from 'esphome-device-builder[esphome]' esphome-device-builder --remote-build-only <folder>`.

## Build files

Every build leaves files in the app's data folder (`/data`, or `data/` beside `compose.yaml` on Docker) so the next
build of the same screen is quick. `Firmware.build_env` says where each kind goes, and `screen_manager/app/build_files.py`
measures them and cleans them up. Measured in the app's own image with ESPHome 2026.9 (one Guition 4848S040 and one
Guition P4 10.1):

| Kind | Where | Size | Without it, the next build |
|---|---|---|---|
| A screen's build folder | `build/<profile>` | about 1 GB per screen (1.0 GB for the Guition 4848S040, 0.9 GB for the P4 10.1) | compiles that screen's firmware again; the compile cache answers most of it, so it takes a few minutes longer (57 seconds instead of 8 for an unchanged screen, and 223 for its first build, with four compilers on a Mac; several times that on a Raspberry Pi) |
| The compile cache | `idf/ccache` | up to 1 GB (`CCACHE_SIZE`) | fetches its board's cache from GitHub again (build_cache.py), or compiles from scratch where there is none |
| ESP-IDF and its compilers | `idf` (the rest), `platformio` | 2 GB with an ESP32-S3 screen, 3.9 GB once an ESP32-P4 screen was built too (its RISC-V compilers) | downloads them again first (about 1 GB), then compiles from scratch |
| What ESPHome fetched | `esphome` but `esphome/storage` | 0.6 GB | fetches this repository's packages and components from GitHub again |

So a home with eight screens holds 10 GB or more, most of it in the build folders. Everything else in `/data` (the
layouts in `screens.json`, keys, plugin data, icons, the update and build server settings) is never a build file.

### Cleaning up

Settings → Build files shows the sizes and has two buttons:

- **Clean up build folders** removes `build/*` for every screen, as ESPHome Device Builder's Clean Build Files does
  for one device. The toolchain and the compile cache stay, so the next build of a screen takes minutes more, not the
  first build's quarter of an hour.
- **Also remove the compile cache and ESP-IDF** removes the rest of the table too, as Device Builder's Clean All does.
  The next build downloads ESP-IDF again and compiles from the start.

Both ask first and say what they free and cost. A clean-up never runs while a build runs or waits (`BuildQueue.busy`
refuses it), and the build line holds what is asked meanwhile until it is done (`BuildQueue.hold` and `release`), so no
build starts on a folder that is half gone.

### When it is offered

From 2 GB of build folders (`OFFER_BYTES`, two or three screens) the editor offers the clean-up: the message that a
build is ready carries a Free button once per page, and the card says so with a Not now. Not now waits until the
build folders grew by another 2 GB (`OFFER_AGAIN_BYTES`). The sizes are measured off the loop when the line has nothing
more to build, when the app starts and after a clean-up, never during a build.

### Clean up after building

Off unless the owner turns it on (`build_files.json`, `auto`). When it is on, the build folders are removed each time
the line has nothing more to build, but not the folder of an image built to be fetched from the page (Download, This
computer) that the page has not fetched yet: the next quiet line after the fetch removes it. That keeps `/data` small,
at the cost the switch says beside it: every next build of a screen compiles everything again and takes a few minutes
longer. It keeps ESP-IDF and the compile cache.

### Backups

`backup_exclude` in `screen_manager/config.yaml` leaves `build/`, `esphome/`, `idf/`, `platformio/` and `faces/`
(the editor's own pictures, which a browser draws again) out of Home Assistant's backups, so a backup holds the layouts
and settings only. A restored backup has none of the build files:
the first build after it downloads ESP-IDF and compiles each screen as its first build did. On Docker, Home Assistant
backs up nothing of the container; docs/DOCKER.md says which files to keep.

`tests/test_build_files.py` proves the sizes, what each clean-up removes and keeps, the refusal while building, the
build that waits for a clean-up, the offer and the automatic clean-up; `web/tests/build-files.spec.ts` the card and
the offer.

## Adding a kind of build

1. Give its steps as a coroutine that takes the build and returns `'success'`, `'failed'` or `'skipped'`. Every ESPHome
   action in it goes through `BuildQueue.step`.
2. Add it with `BuildQueue.add(by, file, run, ...)`, or `attended(request)` for one ESPHome action a person follows.
   Name its kind in `KINDS`, `Manager.builds` and the editor's `Build` type (`web/src/types.ts`, `Build.by`; a kind
   that builds nothing, as the YAML check, stays out of `Build.by` and comes in `LineBuild.by` alone). A new outcome
   goes in `ENDS` and in `LineState` there; `tests/test_build_kinds_editor.py` holds the editor's types to both.
3. What must happen once it ended, whatever the outcome, goes in `build.ends`. A build can end `cancelled` at any step
   (`BuildQueue.cancel`): its steps see `asyncio.CancelledError` and let it pass.
4. Test it in `tests/test_build_queue.py`.
