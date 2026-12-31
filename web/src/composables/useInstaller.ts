// New screen (app 0.4.32), as one flow its steps share (components/InstallerView.vue and components/install/): the form
// and which step it is at, what the add-on says of its boards, ports and Wi-Fi (useFirmwareJob), and the installation
// once it was asked: its build in the add-on's one build line, followed by its id (useLineBuild), which may first wait
// for another screen's build, and this browser's own writing when that is the way. The steps only show and hide; the
// form, what it sends and when, is the one it always was. What it works out is model/installer.ts and
// model/install-progress.ts; whether the screen arrived on the network is useArrival.
import { computed, inject, type InjectionKey, onBeforeUnmount, onMounted, proxyRefs, reactive, ref, watch } from "vue";
import { send } from "../api";
import { t } from "../i18n";
import { afterBrowserBuild, errorLine, firmwareImage, memoryText } from "../model/firmware-job";
import { customPreview, previewProfiles } from "../model/preview";
import { boardAbilities, boardList } from "../model/boards";
import type { CommunityBoard } from "../model/community-boards";
import { areaCalled, areaNames, bestGrid as bestOf, boardOrientations, familyOf, firstCable, installStages, nameClash, pluginChoice, profileRequest, prebuiltPath,
  roomOf, screenPorts, shownEditions, stillBuilding, type Area, type Cable, type InstallForm, type InstallStage, type PrebuiltOffer, type SizeFilter } from "../model/installer";
import { buildShare, elapsedText, followDetail, furthest, installProgress, journey as journeyOf, type Follow } from "../model/install-progress";
import { nodeName } from "../model/slug";
import { costs, standing, unfinishedCalled, type Unfinished } from "../model/unfinished";
import { flashSupport } from "../flasher/logic";
import { useBrowserFlash } from "../flasher/session";
import type { BoardChoice, LineBuild, Orientation, OwnBoard, PluginSuggestion } from "../types";
import { useArrival } from "./useArrival";
import { useBusy } from "./useBusy";
import { useClock } from "./useClock";
import { useFirmwareJob, useLineBuild } from "./useFirmwareJob";
import { useBuildsStore } from "../stores/builds";
import { useCommunityStore } from "../stores/community";
import { useEventListener } from "@vueuse/core";
import { useInventoryStore } from "../stores/inventory";
import { useScreenStore } from "../stores/screen";
import { useSessionStore } from "../stores/session";
import { useUiStore } from "../stores/ui";

export function useInstaller() {
  const ui = useUiStore(), session = useSessionStore(), builds = useBuildsStore(), inv = useInventoryStore();

  // Download: ESP Screens builds, the owner flashes the file from their own computer with ESPHome Web (ESPHOME_WEB).
  const form = reactive<InstallForm>({ board: "", orientation: "landscape", grid: { columns: 2, rows: 3 }, choices: {}, friendly_name: "", name: "", room: null,
    wifi_ssid: "", wifi_password: "", target: "" });
  const mode = ref<"physical" | "virtual">("physical");
  const installer = reactive({
    view: "setup" as "setup" | "progress" | "done", file: null as string | null, friendly: "", calibrate: false, target: "",
    apiKey: null as string | null, nodeEdited: false, roomPicked: false, picked: false, action: null as string | null,
    browser: false, chip: null as string | null,
    // The build of this installation in the add-on's line, by its id, and the add-on's answer when it was asked, until
    // the line names it.
    build: null as number | null, asked: null as LineBuild | null,
    // The screen Home Assistant already has for the board on the cable (its MAC, app 0.4.96), while the wizard asks
    // whether to install that one again or to replace it; `replace` once replacing was chosen, until the add-on took
    // the old screen out after the write.
    known: null as KnownBoard | null, replace: null as KnownBoard | null,
    // Whether the write wipes the flash first: a new screen yes, as ESPHome does for a new device; a screen installed
    // again keeps its settings and its calibration, as Firmware & USB does.
    erase: true,
    // An installation taken up again (resume): its profile is there and its build may be done or on its way, but nobody
    // holds the cable's port yet, so the page waits for the click that connects.
    paused: false,
    // Going on with a screen that was begun (askCable): its profile is there, so only the cable is asked.
    goingOn: false,
    // This is a screen that was begun before: the board drawn and written is its profile's, not the form's.
    takenUp: false,
  });
  // This computer (browser): the add-on builds as for Download, and this page writes the image over Web Serial, in Chrome
  // or Edge on a page served over https. The fallback for a screen that can't reach the Home Assistant machine; Download
  // stays for a browser that can't.
  const flash = useBrowserFlash();
  const support = flashSupport();
  const data = ref<any>(null);
  const note = ref("");
  const status = ref("");
  const { busy: submitting, run: whileSubmitting } = useBusy();
  const logOpen = ref(false);
  // The steps the form goes through, one question each (model/installer.ts installStages). Plugins is there only for a
  // board the add-on suggests a plugin for (plugin_defaults.py): hardware of the board that a plugin makes work, on, each
  // with its reason.
  const step = ref(1);
  const suggested = ref<PluginSuggestion[]>([]);
  const picks = reactive<Record<string, boolean>>({});
  const query = ref("");
  // Every board, searchable, behind "I have another screen" on the first step.
  const browse = ref(false);
  // And behind that, adding a board Tessera does not know (AddBoardStep, docs/OWN_BOARDS.md).
  const adding = ref(false);
  // Where the USB cable is (model/installer.ts firstCable): the question before the way itself.
  const cable = ref<Cable>(firstCable(support));
  // The device name and the grid, for whoever wants them, behind More options on the name step.
  const more = ref(false);
  const size = ref<SizeFilter>("");
  // Ready Wi-Fi can still be the wrong one: "Another network" asks for both lines again, written before the build.
  const wifiOther = ref(false);

  watch(() => form.friendly_name, () => { if (!installer.nodeEdited) form.name = nodeName(form.friendly_name); });
  // What the add-on suggests for the chosen board; a board asked about earlier never answers for the one chosen now.
  watch(() => form.board, async (board) => {
    suggested.value = [];
    if (!board) return;
    try {
      const found: { plugins?: PluginSuggestion[] } | null = await send(`boards/${encodeURIComponent(board)}/plugins/suggested`, "GET");
      if (form.board !== board) return;
      suggested.value = found?.plugins || [];
      for (const plugin of suggested.value) if (!(plugin.id in picks)) picks[plugin.id] = true;
    } catch (err: any) { console.error("Asking which plugins go with the board failed:", err); }
  }, { immediate: true });
  // The firmware GitHub made ahead (docs/PREBUILT.md): asked for a recommended board, and again every half minute while
  // GitHub is still at it. The quick start is chosen whenever it can be, until the person says otherwise.
  const prebuilt = ref<PrebuiltOffer | null>(null);
  const wayPicked = ref<"quick" | "build" | null>(null);
  async function askPrebuilt() {
    const board = form.board, path = prebuiltPath(board, form.choices);
    if (!board) { prebuilt.value = null; return; }
    let found: PrebuiltOffer | null = { state: "missing" };
    try { found = await send(path, "GET") || found; } catch (err: any) { console.error("Asking for the prebuilt firmware failed:", err); }
    // A board that has none, or an app without any (a fork, a local copy), does not ask: the screen is built as always.
    if (path === prebuiltPath(form.board, form.choices)) prebuilt.value = found && (found.state as string) !== "off" ? found : null;
  }
  const quickState = computed(() => prebuilt.value?.state ?? "missing");
  const quickReady = computed(() => quickState.value === "ready");
  const way = computed({ get: () => (quickReady.value && wayPicked.value !== "build" ? "quick" : "build"), set: (chosen: "quick" | "build") => { wayPicked.value = chosen; } });
  const quick = computed(() => way.value === "quick");
  // The other editions of that firmware, one of which a person can take instead of the standard one: `edition` is what
  // they picked, and it stands only as long as that one is there.
  const editions = computed(() => (quickReady.value ? shownEditions(prebuilt.value) : []));
  const editionPicked = ref<string | null>(null);
  const edition = computed({ get: () => editions.value.find((one) => one.id === editionPicked.value && one.state === "ready")?.id ?? null,
    set: (chosen: string | null) => { editionPicked.value = chosen; } });
  const askAgain = window.setInterval(() => { if (installer.view === "setup" && stillBuilding(prebuilt.value) && !document.hidden) void askPrebuilt(); }, 30000);
  onBeforeUnmount(() => window.clearInterval(askAgain));
  // The boards and everything said about them come from the add-on (boards.yaml and the board files, through
  // boards.json): the list, each board's glass drawn to one scale, its abilities, its choices. Nothing here names a board.
  const boards = computed<Record<string, BoardChoice>>(() => data.value?.boards || {});
  const boardRows = computed(() => boardList(boards.value));
  const previews = computed(() => previewProfiles(boards.value));
  const previewForm = reactive({ profile: customPreview.key, width: 720, height: 720, columns: 2, rows: 3 });
  const previewProfile = computed(() => previews.value.find((profile) => profile.key === previewForm.profile) || customPreview);
  watch(() => previewForm.profile, () => Object.assign(previewForm, previewProfile.value.shape));
  const chosen = computed(() => boards.value[form.board]);
  const abilities = computed(() => (chosen.value ? boardAbilities(chosen.value) : []));
  // The choices besides the orientation (a CYD's display controller): each starts at the board file's own value. A value
  // says what it is (the display controller's model), and its first value is what most boards have.
  const choices = computed(() => Object.entries(chosen.value?.choices || {}).map(([key, options]) => ({ key, options })));
  // The first recommended board until someone picks one (app 0.4.102), once the add-on has said which there are.
  const firstBoard = (rows: readonly (BoardChoice & { key: string })[]) => (rows.find((row) => row.status === "stable" && row.recommended) || rows[0])?.key || "";
  watch(boardRows, (rows) => { if (!boards.value[form.board] && rows.length) form.board = firstBoard(rows); }, { immediate: true });
  // Which way the chosen board may hang, with the canvas and the cells of a page for each. A board this add-on has not
  // heard of asks nothing either, and builds lying down, which is what every board did before this choice existed.
  const orientations = computed(() => boardOrientations(boards.value[form.board]));
  // The grid it starts with (app 0.4.85): the board's own for the way it hangs, the best that board has. The wizard
  // never asks about it: the editor changes it beside the pages, where the tiles show what it does, without a new build.
  const side = computed(() => chosen.value?.orientations[form.orientation] || chosen.value?.orientations.landscape);
  const bestGrid = () => { form.grid = bestOf(side.value); };
  // A board that hangs one way only is always built lying down; a board that was asked about keeps whatever was chosen.
  // Resetting it on every board change would throw away an answer the person just gave.
  watch(() => form.board, () => {
    if (!orientations.value.length) form.orientation = "landscape";
    form.choices = Object.fromEntries(choices.value.map((choice) => [choice.key, choice.options[0]]));
    bestGrid();
  }, { immediate: true });
  // Another way of hanging starts at that way's own grid.
  watch(() => form.orientation, bestGrid);
  // ---- A board other people keep up (model/community-boards.ts) ----
  // One chosen that this app does not have yet: it is fetched, checked and kept when the person goes on.
  const community = useCommunityStore();
  const wanted = ref<string | null>(null);
  const { busy: fetching, runOnce: whileFetching } = useBusy();
  function pickCommunity(board: CommunityBoard) {
    status.value = "";
    const here = boards.value[board.key]?.own?.source === "index";
    wanted.value = here ? null : board.id;
    if (here) form.board = board.key;
  }
  function pickBoard(key: string) { status.value = ""; wanted.value = null; form.board = key; }
  async function fetchWanted() {
    if (!wanted.value) return true;
    return (await whileFetching(async () => {
      try {
        const added: OwnBoard = await send("boards/own", "POST", { community: wanted.value });
        await boardAdded(added.key);
        return true;
      } catch (err: any) { status.value = err.message; return false; }
    })) ?? false;
  }
  const siblings = computed(() => familyOf(boardRows.value, chosen.value));
  watch(() => prebuiltPath(form.board, form.choices), () => { prebuilt.value = null; void askPrebuilt(); }, { immediate: true });
  // Names the screens this app knows already carry (app 0.2.123), said before anything is built.
  const clash = computed(() => installer.goingOn ? { name: false, node: false, quote: false } : nameClash(data.value?.taken || { nodes: [], prefixes: [] }, form.friendly_name, form.name));
  // The screens that were begun and not finished, and the one of them that has the name typed here.
  const unfinished = computed<Unfinished[]>(() => inv.inventory.pending || []);
  const unfinishedHere = computed(() => (clash.value.name || clash.value.node) ? unfinishedCalled(unfinished.value, inv.inventory.screens, form.friendly_name, form.name) : null);
  // The room it stands in (Home Assistant's area), which Tessera sets once Home Assistant has the screen: the one its
  // name speaks of, until someone picks one, or none.
  const areas = computed<Area[]>(() => data.value?.areas || []);
  watch(() => [form.friendly_name, areas.value] as const, () => { if (!installer.roomPicked) form.room = roomOf(areas.value, form.friendly_name); });
  function pickRoom(id: string | null) {
    const area = areas.value.find((one) => one.id === id);
    form.room = area ? { id: area.id, name: area.name } : null;
    installer.roomPicked = true;
  }
  function addRoom(typed: string) {
    const name = typed.trim().replace(/\s+/g, " ").slice(0, 60), there = areaCalled(areas.value, name);
    if (there) return pickRoom(there.id);
    form.room = name ? { name } : null;
    installer.roomPicked = true;
  }
  const ports = computed<string[]>(() => data.value?.ports || []);
  const wifi = computed(() => data.value?.wifi);
  const askWifi = computed(() => wifi.value?.state === "new" || wifi.value?.state === "missing");
  const wifiMissing = computed<string[]>(() => wifi.value?.missing || []);
  const wifiNote = computed(() => wifi.value?.state === "ready" ? t("editor.installer.wifi.ready") : wifi.value?.state === "invalid" ? t("editor.installer.wifi.invalid") : "");
  // Another screen's build that runs or waits: this one is never refused for it, it waits its turn, and the way says so.
  const lineBusy = computed(() => builds.line.some((build) => build.state === "queued" || build.state === "running"));
  const goDisabled = computed(() => submitting.value || wifi.value?.state === "invalid" || form.target === "usb" ||
    (form.target === "browser" && support !== "ok") ||
    clash.value.node || clash.value.name || clash.value.quote || (!!form.target && !data.value?.available));
  // The ports on the Home Assistant machine: what may be the screen, and the radios and meters that certainly are not.
  const haPorts = computed(() => screenPorts(ports.value));
  // The drawing of the chosen screen, which way it hangs and with the name typed so far.
  const art = computed(() => {
    if (mode.value === "virtual") return { width: previewForm.width, height: previewForm.height, columns: previewForm.columns, rows: previewForm.rows };
    return { width: side.value?.width || chosen.value?.width || 480, height: side.value?.height || chosen.value?.height || 480, columns: form.grid.columns, rows: form.grid.rows };
  });

  // ---- The job, followed every few seconds while the page is in sight: every answer, this page's own or another's ----
  const firmware = useFirmwareJob({ onAnswer: take, onError: (e) => { note.value = e.message; } });
  // The steps this screen asks, and the one it is at.
  const asksModel = computed(() => familyOf(boardRows.value, chosen.value).length > 1 || choices.value.length > 0);
  const stages = computed<InstallStage[]>(() => installer.goingOn ? ["cable", "connect"] : installStages({ model: asksModel.value, hang: orientations.value.length > 0,
    way: !!prebuilt.value, plugins: suggested.value.length > 0 && !quick.value, wifi: askWifi.value }));
  const stage = computed<InstallStage>(() => stages.value[step.value - 1] || "connect");
  async function refresh() {
    try { await firmware.refresh(); } catch (e: any) { note.value = e.message; }
  }
  function take(next: any) {
    data.value = next;
    if (installer.view !== "setup") return;
    form.target = wayOf(cable.value);
    note.value = !next.available ? t("editor.installer.no_cli") : lineBusy.value ? t("editor.installer.waits_turn") : "";
  }
  /** The way for where the cable is: this browser writes it (or a file, where this browser cannot), or the add-on over
   * the Home Assistant machine's port: the one that may be the screen, the one picked of several, or "usb" until there
   * is one to take. */
  function wayOf(where: Cable) {
    if (where === "here") return support === "ok" ? "browser" : "download";
    const { screens } = haPorts.value;
    if (ports.value.includes(form.target) && installer.picked) return form.target;
    return screens.length === 1 ? screens[0] : "usb";
  }
  watch(cable, (where) => { installer.picked = false; form.target = wayOf(where); });
  // This installation's build (useLineBuild): the line's while it knows it, the add-on's answer until then.
  const line = useLineBuild(() => installer.build);
  const job = computed<LineBuild | null>(() => line.build.value ?? (installer.asked && installer.asked.id === installer.build ? installer.asked : null));
  const logs = computed(() => line.logs.value);
  function showProgress(build: LineBuild) {
    installer.view = "progress";
    installer.action = build.action;
    installer.build = build.id;
    installer.asked = build;
  }
  // A build that failed opens its log.
  watch(() => job.value?.state, (state) => { if (state && builds.lineEnded(job.value) && state !== "success") logOpen.value = true; });
  // From this browser the job only builds; the installation is done once the page has written the image.
  const flashing = computed(() => installer.browser && !installer.paused && job.value?.state === "success" && flash.state.phase !== "done" && flash.state.phase !== "failed");
  // The sidebar names the screen this page is writing, and not as a file to put on it by hand.
  watch(() => (!installer.browser ? "" : flashing.value ? "writing" : flash.state.phase === "done" ? "done" : ""), (now) => {
    builds.writtenHere = now && installer.file ? { file: installer.file, done: now === "done" } : null;
  });
  // Waiting its turn behind another screen's build: the steps wait, the page says what it waits for.
  const waiting = computed(() => job.value?.state === "queued");
  const running = computed(() => !installer.paused && (waiting.value || job.value?.state === "running" || flashing.value));
  const ok = computed(() => installer.view === "done" || (job.value?.state === "success" && (!installer.browser || flash.state.phase === "done")));
  const download = computed(() => installer.action === "download" && !installer.browser);
  // The build is done: write it, erased first as ESPHome does for a new device (not a screen installed again, `erase`). A retry after a finished build connects
  // again, and that writes the image it already has.
  watch(() => [job.value?.state, flash.state.phase] as const, ([state, phase]) => {
    if (installer.browser && installer.file && afterBrowserBuild(state, phase) === "write") flash.install(installer.file, installer.erase);
  });
  // A build that fails lets go of the port. Only when the build ends: a retry connects while the failed job is on screen.
  watch(() => job.value?.state, (state) => {
    if (installer.browser && afterBrowserBuild(state, flash.state.phase) === "release") flash.cancel();
  });
  // The image is on the board of a screen Home Assistant knew under another name, and replacing was chosen: now that
  // the old firmware is gone, the old screen leaves Home Assistant, so the new one can pair (app 0.4.96).
  watch(() => flash.state.phase, async (phase) => {
    const old = installer.replace;
    if (phase !== "done" || !old || !installer.file) return;
    installer.replace = null;
    try {
      await send("boards/replace", "POST", { mac: old.mac, by: installer.file });
      ui.toast(t("editor.installer.known.replaced", { name: old.name, new: installer.friendly }));
    } catch (err: any) { ui.toast(err.message); }
  });
  // The memory the build has (build_memory.py, app 0.4.65): why it runs with fewer compilers, or why it stopped.
  const memory = computed(() => memoryText(job.value));
  const follow = computed<Follow>(() => ({ saved: installer.view === "done", running: running.value, waiting: waiting.value,
    ahead: job.value?.place ?? 0, ok: ok.value, download: download.value,
    browser: installer.browser, writing: job.value?.stage === "upload" || flashing.value, calibrate: installer.calibrate,
    built: job.value?.state === "success", stopped: memory.value?.reason === "out" || memory.value?.reason === "limit",
    name: installer.friendly, file: installer.file || "" }));
  // Why it failed: the log's line, or the add-on's reason when it was refused at its turn (a USB cable pulled while it waited).
  const progressDetail = computed(() => followDetail(follow.value, errorLine(logs.value) || job.value?.reason || undefined));
  const image = computed(() => firmwareImage(installer.file || ""));
  // How far this build was seen, kept while its log's window moves on; a retry is another build and starts anew.
  const counted = ref<number | null>(null);
  watch(() => installer.build, () => { counted.value = null; });
  watch(logs, (lines) => { counted.value = furthest(counted.value, buildShare(lines)); });
  const progress = computed(() => installProgress(job.value, logs.value, { counted: counted.value, browser: installer.browser, mode: download.value ? "download" : "install", flash: flash.state }));
  // This page does the installation until the firmware is on the screen: the cable's port is its own. Leaving New screen
  // for another page of Tessera costs nothing then (App.vue keeps it), and closing the page is asked about first. What
  // no page can ask about is Home Assistant's own sidebar, which takes the whole editor away: `resume` is for that.
  const tied = computed(() => installer.browser && !installer.paused && installer.view === "progress" && flash.state.phase !== "done");
  useEventListener(window, "beforeunload", (event) => { if (tied.value && running.value) event.preventDefault(); });
  // It stopped while another page was open: said there, with the way back.
  watch(() => tied.value && !running.value && !ok.value && flash.state.phase !== "picking" && flash.state.phase !== "connecting", (stopped) => {
    if (stopped && ui.route !== "#new-screen") ui.toast(t("editor.installer.flow.stopped", { name: installer.friendly }), { label: t("editor.installer.flow.back_to"), run: () => ui.go("#new-screen") }, 20000);
  });
  // The clock of the time it takes, every second while the page is in sight.
  const now = useClock(1000);
  const elapsed = computed(() => elapsedText(Number(job.value?.started) * 1000, job.value?.finished && !flashing.value ? Number(job.value.finished) * 1000 : null, now.value));
  const artState = computed(() => running.value ? "working" : ok.value ? "done" : installer.view === "progress" ? "failed" : "idle");
  // Whether it reached the Wi-Fi, once it is on and the page waits for it.
  const waitsForWifi = computed(() => ok.value && installer.view === "progress");
  const { arrival, restart } = useArrival(() => waitsForWifi.value, () => installer.file, now, () => download.value);
  // The whole way until the screen works (model/install-progress.ts journey): done only once Home Assistant has it.
  const journey = computed(() => journeyOf(progress.value, arrival.value, download.value));
  watch(() => (tied.value && installer.file ? { file: installer.file, percent: journey.value.steps.find((step) => step.state === "running")?.percent ?? null, failed: !running.value } : null),
    (now) => { builds.installing = now; });
  // The screen Home Assistant has for this installation, once it does.
  const made = computed(() => inv.inventory.screens.find((screen) => screen.node === (installer.file || "").replace(/\.yaml$/, "")) || null);
  // The rooms of the home as names, from Home Assistant's areas (model/installer.ts areaNames).
  const rooms = computed(() => areaNames(inv.inventory.entities || [], inv.inventory.screens.map((screen) => screen.name)));

  // ---- What a click does ----
  async function submit(event: Event) {
    if (!(event.target as HTMLFormElement).reportValidity()) return;
    if (mode.value === "virtual") {
      try {
        const { width, height, columns, rows } = previewForm;
        session.createVirtualScreen(form.friendly_name, { ...previewProfile.value, shape: { ...previewProfile.value.shape, width, height, columns, rows } });
        ui.toast(t("editor.preview.created", { name: form.friendly_name.trim() }));
        ui.go("");
      } catch (err: any) { status.value = err.message; }
      return;
    }
    if (!installer.nodeEdited) form.name = nodeName(form.friendly_name);
    await whileSubmitting(() => install());
  }
  /** Keep the screen's settings without a build: it is installed later from Firmware & USB. */
  async function later() {
    if (installer.goingOn) { close(); return; }
    form.target = ""; installer.picked = true; await whileSubmitting(() => install());
  }
  /** Build a file to put on the screen by hand, from wherever the cable is. */
  async function downloadInstead() { form.target = "download"; installer.picked = true; await whileSubmitting(() => install()); }
  /** Install, with every port in the browser's list (BrowserFlash.vue). */
  async function installEvery() { await whileSubmitting(() => install(true)); }
  async function install(every = false) {
    status.value = "";
    installer.known = null;
    const browser = form.target === "browser";
    // The port picker opens only from this click, so it comes before anything else waits; nothing is written or built
    // when no port is chosen, or the board on it has another chip than the chosen board (ESPHome's order).
    if (browser && !(await flash.connect(chosen.value?.chip, every))) return;
    // A board Home Assistant already has as another screen (same MAC) cannot be added under a new name: the wizard
    // asks first, with the port kept open, whether to install that screen again or to replace it (app 0.4.96).
    if (browser && flash.state.mac && !installer.replace) {
      try {
        const known: KnownBoard | { known: false } | null = await send(`boards/known?mac=${encodeURIComponent(flash.state.mac)}`, "GET");
        if (known?.known && known.node !== form.name) { installer.known = known; return; }
      } catch (err: any) { console.error("Asking whether the board is known failed:", err); }
    }
    await build(browser);
  }
  /** Replace the screen Home Assistant has for this board with the one being made: build and write as usual, and tell
   * the add-on once the image is on the board, so the old screen leaves Home Assistant and the new one pairs. */
  async function replaceKnown() {
    if (!installer.known) return;
    installer.replace = installer.known;
    installer.known = null;
    await whileSubmitting(() => build(true));
  }
  /** Install the screen Home Assistant has for this board again, here: the port stays open, the add-on builds that screen's
   * own profile for the chip on the cable, and the page writes it without wiping, so the screen keeps its settings, its
   * calibration and its place in Home Assistant. The steps that follow are the ones of a new screen. A screen this app
   * has no profile for (built elsewhere) is left to Firmware & USB, as before. */
  async function againKnown() {
    const known = installer.known;
    if (!known) return;
    if (!known.file) { keepKnown(); return; }
    installer.known = null;
    await whileSubmitting(async () => {
      try {
        Object.assign(installer, { file: known.file, apiKey: null, friendly: known.name, calibrate: !!chosen.value?.calibrate,
          target: "browser", browser: true, chip: chosen.value?.chip || null, erase: false });
        showProgress(await builds.askBuild({ file: known.file!, action: "download", chip_revision: flash.state.revision }));
      } catch (err: any) {
        status.value = err.message;
        flash.cancel();
      }
    });
  }
  /** Keep the screen Home Assistant has: let the port go and send the person to that screen's Firmware & USB. */
  function keepKnown() {
    const known = installer.known;
    installer.known = null;
    flash.cancel();
    ui.toast(t("editor.installer.known.go_firmware", { name: known?.name || "" }));
    ui.go("#firmware");
  }
  async function build(browser: boolean) {
    try {
      if (installer.goingOn) {
        if (wifiOther.value) await saveWifi();
        const to = form.target;
        const asked = await builds.askBuild({ file: installer.file!, ...(browser || to === "download" ? { action: "download" } : { action: "install", target: to }),
          ...(browser ? { chip_revision: flash.state.revision } : {}) });
        Object.assign(installer, { goingOn: false, target: to, browser, chip: chosen.value?.chip || null });
        showProgress(asked);
        return;
      }
      const payload = profileRequest(form, { choices: choices.value, wifiMissing: askWifi.value ? wifiMissing.value : null, browser, prebuilt: quick.value, edition: edition.value });
      // What stayed ticked on the Plugins step goes into the first firmware; what was unticked is not suggested again.
      if (suggested.value.length && !payload.prebuilt) payload.plugins = pluginChoice(suggested.value, picks);
      // The chip's silicon revision, read from the board on the cable: the first firmware is built for it, so a board
      // with the newer ESP32-P4 silicon starts as well as one with the older (docs/CHIP_REVISIONS.md).
      if (browser && flash.state.revision !== null) payload.chip_revision = flash.state.revision;
      if (wifiOther.value) await saveWifi();
      const result = await send("firmware/profiles", "POST", payload);
      Object.assign(installer, { file: result.file, apiKey: result.api_key, friendly: form.friendly_name.trim(), calibrate: !!chosen.value?.calibrate,
        target: form.target, browser, chip: chosen.value?.chip || null });
      form.wifi_password = "";
      if (result.build) showProgress(result.build);
      else installer.view = "done";
    } catch (err: any) {
      status.value = err.message;
      if (browser) flash.cancel();
    }
  }
  /** The quick start could not be fetched: the same screen, built after all. */
  async function buildInstead() { await retry(false, false); }
  /** `ready`: whether the firmware GitHub made ahead goes on; left out, what was chosen for this screen stands. */
  async function retry(every = false, ready?: boolean) {
    const how = ready === undefined ? {} : { prebuilt: ready };
    try {
      if (installer.browser) {
        // Again from this click: pick the port, then write the image that is already built, wait for the one that is
        // being built, or build it first.
        if (!(await flash.connect(installer.chip || chosen.value?.chip, every))) return;
        installer.paused = false;
        if (job.value && (job.value.state === "success" || !builds.lineEnded(job.value))) return;
        showProgress(await builds.askBuild({ file: installer.file!, action: "download", chip_revision: flash.state.revision, ...how }));
        return;
      }
      if (!download.value) {
        const { ports: fresh } = await firmware.refresh();
        // The board may have been replugged; a single visible port is unambiguous.
        if (!fresh.includes(installer.target) && fresh.length === 1) installer.target = fresh[0];
      }
      showProgress(await builds.askBuild(download.value
        ? { file: installer.file!, action: "download", ...how }
        : { file: installer.file!, action: "install", target: installer.target, ...how }));
    } catch (err: any) {
      ui.toast(err.message);
    }
  }
  /** Go on with an installation that was broken off: the same page, with what is already done, waiting for the cable. */
  function takeUp(wanted: { file: string; friendly: string }) {
    const build = builds.lineOf(wanted.file);
    const usable = build && build.action === "download" && (build.state === "success" || !builds.lineEnded(build)) ? build : null;
    Object.assign(installer, { view: "progress", action: "download", file: wanted.file, friendly: wanted.friendly, browser: true, target: "browser", apiKey: null,
      known: null, replace: null, erase: true, chip: null, build: usable?.id ?? null, asked: usable, paused: true, takenUp: true });
    mode.value = "physical";
  }
  // ---- A screen that was begun and not finished (UnfinishedCard.vue) ----
  /** Go on with it: over this computer's cable at once, with what was already made; where this browser cannot write a
   * screen, the cable is asked first. */
  function goOn(entry: Unfinished) {
    takeUp(entry);
    installer.apiKey = entry.api_key || null;
    if (support !== "ok") askCable();
  }
  /** Where the cable of the screen being taken up is, as for a new one, with its own profile. */
  function askCable() {
    const file = installer.file;
    if (!file) return;
    const entry = unfinished.value.find((one) => one.file === file);
    Object.assign(installer, { view: "setup", goingOn: true, paused: false, browser: false, action: null, build: null, asked: null, picked: false, nodeEdited: true });
    Object.assign(form, { friendly_name: installer.friendly, name: entry?.node || file.replace(/\.yaml$/, "") });
    step.value = 1; browse.value = false; status.value = "";
    form.target = wayOf(cable.value);
  }
  /** Its build is on its way already, asked from another page or before this one was opened: follow that one. */
  function followUnfinished(entry: Unfinished) {
    const build = builds.lineOf(entry.file);
    if (!build || builds.lineEnded(build)) return;
    takeUp(entry);
    installer.apiKey = entry.api_key || null;
    // One the page writes itself needs this browser's cable (takeUp waits for that click); any other goes on by itself.
    if (build.action === "download" && support === "ok") return;
    Object.assign(installer, { paused: false, browser: false, target: build.target || "" });
    showProgress(build);
  }
  const { busy: startingOver, runOnce: whileStartingOver } = useBusy();
  /** Start it over: its profile and what it built go, and its name is free. True when that costs something nobody said
   * yes to (`agreed`) yet, so nothing went: asked of the add-on first, since its firmware may have left a moment ago.
   * What is filled in stays; at the first question that is its name and its board, and either can still be changed. */
  async function startOver(which: Unfinished, agreed = false): Promise<boolean> {
    return (await whileStartingOver(async () => {
      await inv.refresh(false);
      const entry = unfinished.value.find((one) => one.file === which.file);
      if (!entry) return false;   // Home Assistant has it by now, or it was removed on another page
      const price = costs(entry, standing(entry, builds.lineOf(entry.file)));
      if (!agreed && (price.keys || price.override)) return true;
      const board = data.value?.profiles?.find((p: { file: string; board?: string }) => p.file === entry.file)?.board;
      if (!(await useScreenStore().forgetPending(entry.file, entry.friendly))) return false;
      if (stage.value === "board") {
        if (board && boards.value[board]) form.board = board;
        if (!form.friendly_name.trim()) form.friendly_name = entry.friendly;
      }
      await refresh();
      return false;
    })) ?? false;
  }
  /** Start over from an installation that failed: at once when that costs nothing, else New screen opens with its card,
   * which asks. */
  async function startOverHere() {
    const entry = unfinished.value.find((one) => one.file === installer.file);
    reset();
    if (entry) await startOver(entry);
  }
  watch(() => builds.resume, (wanted) => {
    if (!wanted) return;
    builds.resume = null;
    if (!tied.value) takeUp(wanted);
  }, { immediate: true });
  // The board of the one taken up, for its drawing and its chip, once the add-on has said it.
  watch(() => [installer.takenUp, installer.file, data.value] as const, () => {
    const board = installer.takenUp && data.value?.profiles?.find((p: { file: string; board?: string }) => p.file === installer.file)?.board;
    if (board && boards.value[board] && form.board !== board) form.board = board;
    if (board) installer.calibrate = !!chosen.value?.calibrate;
  }, { immediate: true });
  function reset() {
    mode.value = "physical";
    flash.cancel();
    Object.assign(installer, { view: "setup", file: null, apiKey: null, nodeEdited: false, roomPicked: false, target: "", picked: false, action: null, browser: false, chip: null, known: null, replace: null, erase: true,
      build: null, asked: null, paused: false, goingOn: false, takenUp: false });
    Object.assign(form, { board: firstBoard(boardRows.value), orientation: "landscape" as Orientation, choices: {}, friendly_name: "", name: "", room: null, wifi_ssid: "", wifi_password: "", target: "" });
    bestGrid();
    step.value = 1; query.value = ""; size.value = ""; wanted.value = null; wifiOther.value = false; browse.value = false; adding.value = false; more.value = false; restart();
    cable.value = firstCable(support); form.target = wayOf(cable.value); edition.value = null;
    for (const id of Object.keys(picks)) delete picks[id];
    for (const plugin of suggested.value) picks[plugin.id] = true;
    status.value = ""; note.value = ""; logOpen.value = false;
    refresh();
  }
  function close() {
    // This page goes on with it behind whatever opens next, and says so; one that stopped is let go of.
    if (tied.value && running.value) ui.toast(t("editor.installer.flow.goes_on", { name: installer.friendly }), undefined, 8000);
    else if (installer.view === "progress" && !line.onItsWay.value) installer.view = "done";
    ui.go("");
  }
  /** Whether the step may go on: a board, then a name nobody else has, a port that is the screen. */
  const canGoOn = computed(() => {
    if (stage.value === "board") return (!!form.board || !!wanted.value) && !fetching.value;
    if (stage.value === "name") return !!form.friendly_name.trim() && !clash.value.name && !clash.value.node && !clash.value.quote;
    if (stage.value === "wifi") return !wifiMissing.value.includes("wifi_ssid") || !!form.wifi_ssid.trim();
    return true;
  });
  async function next() {
    if (!canGoOn.value || stage.value === "connect") return;
    if (stage.value === "board" && !(await fetchWanted())) return;
    step.value += 1; browse.value = false;
  }
  function back() {
    if (installer.goingOn && step.value === 1) { reset(); return; }
    if (stage.value === "board" && adding.value) adding.value = false; else if (stage.value === "board" && browse.value) browse.value = false; else if (step.value > 1) step.value -= 1;
  }
  /** A board was added: back in the list, with that one chosen. An answer already on its way may be from before it. */
  async function boardAdded(key: string) {
    await refresh();
    if (!boards.value[key]) await refresh();
    query.value = ""; size.value = "";
    wanted.value = null;
    form.board = key;
    adding.value = false;
  }
  async function forgetBoard(key: string) {
    try { await send(`boards/own/${encodeURIComponent(key)}`, "DELETE"); } catch (err: any) { ui.toast(err.message); return; }
    await refresh();
    if (boards.value[key]) await refresh();
  }
  // Asked from the Plugins page: a screen with one of its boards, or the page that adds one. An installation that runs goes on.
  watch(() => community.wish, (wish) => {
    if (!wish) return;
    community.wish = null;
    if (tied.value && running.value) return;
    reset();
    browse.value = true;
    adding.value = wish === "add";
    const board = wish !== "add" && community.boards.find((one) => one.id === wish.board);
    if (board) pickCommunity(board);
  }, { immediate: true });
  function tryVirtual() { mode.value = "virtual"; }
  function realScreen() { mode.value = "physical"; step.value = 1; }
  function pickWay(value: string) { form.target = value; installer.picked = true; refresh(); }
  async function saveWifi() {
    await send("firmware/wifi", "PUT", { wifi_ssid: form.wifi_ssid, wifi_password: form.wifi_password });
    form.wifi_password = "";
  }
  // The right network, then the same installation again: over the same cable, or from this computer after its click.
  const { busy: fixing, run: whileFixing } = useBusy();
  async function fixWifi(event: Event) {
    if (!(event.target as HTMLFormElement).reportValidity()) return;
    await whileFixing(async () => {
      try {
        await saveWifi();
        restart();
        await retry();
      } catch (err: any) { ui.toast(err.message); }
    });
  }
  // The first look at the job; from there it is followed (useFirmwareJob), and a hidden tab asks the add-on nothing.
  onMounted(refresh);
  onBeforeUnmount(() => { flash.cancel(); builds.installing = null; if (!builds.writtenHere?.done) builds.writtenHere = null; });

  return proxyRefs({
    form, mode, installer, flash, support, logs, note, status, logOpen, step, stages, stage, suggested, picks, query, size, wifiOther, submitting, fixing,
    browse, adding, boardAdded, forgetBoard, wanted, fetching, pickCommunity, pickBoard, cable, more, haPorts, canGoOn, journey, made, rooms, areas, pickRoom, addRoom, job,
    boardRows, previews, previewForm, chosen, abilities, choices, orientations, siblings, clash, wifi, askWifi, wifiMissing,
    wifiNote, goDisabled, art, running, ok, download, memory, progressDetail, image, progress, elapsed, artState, arrival, tied,
    prebuilt, quickState, quickReady, quick, way, editions, edition, buildInstead, submit, installEvery, retry, reset, close, next, back, tryVirtual, realScreen, pickWay, fixWifi, replaceKnown, againKnown, keepKnown, later, downloadInstead,
    unfinished, unfinishedHere, goOn, askCable, followUnfinished, startOver, startOverHere, startingOver,
  });
}
/** What the add-on knows of the board on the cable: the screen Home Assistant has with its MAC (boards/known). */
export type KnownBoard = { known: true; mac: string; name: string; node: string | null; file?: string | null; screen: string | null; device_id: string; entries: string[] };
export type Installer = ReturnType<typeof useInstaller>;
// The steps work on the one installer of the view that holds them: InstallerView.vue provides it, a step injects it. It
// is no prop of a step, since a step changes the form as a person fills it in, and a prop is read, never written.
export const INSTALLER: InjectionKey<Installer> = Symbol("installer");
export function injectInstaller(): Installer {
  const install = inject(INSTALLER);
  if (!install) throw new Error("an installer step needs InstallerView around it");
  return install;
}
