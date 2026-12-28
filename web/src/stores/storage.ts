// The SD card of the screen that is open (docs/STORAGE.md): what is on it, read from the screen through the add-on, and
// the files on their way to it. What was read belongs to the card as it was (`n`, its count of changes): when the screen
// says another count, what is on the glass is read again. The files are sent one after the other, with one ready behind
// the one that goes, and go on while the person is elsewhere in the editor; a closed page ends what was not sent yet.
import { useEventListener } from "@vueuse/core";
import { defineStore } from "pinia";
import { computed, ref, watch } from "vue";
import { api, getJson, send as request } from "../api";
import { askConfirm } from "../composables/useConfirm";
import { t } from "../i18n";
import { letGo } from "../model/canvas-room";
import { MAX_FILE, PIECE, ended, type Entry, type Overview, type Send, type SendState } from "../model/storage";
import { useScreenStore } from "./screen";
import { useUiStore } from "./ui";

type Folder = { key: string; name: string };
type UploadView = { id: string; state: SendState; percent: number; error: string };
// How often the add-on is asked how far the files are, and how long what is done stays in sight.
const WATCH_MS = 600, SEEN_MS = 2600;
// Files the add-on holds at once for a screen (storage.MAX_UPLOADS).
const AT_ONCE = 2;

/** A photo of this computer as small as its line shows it, "" when the browser cannot read it (a HEIC outside Safari). It
 *  is made when the photo's turn comes, never for a hundred at once: each is decoded whole for it. */
async function smallPicture(file: File): Promise<string> {
  try {
    const picture = await createImageBitmap(file, { resizeWidth: 96, resizeQuality: "medium" });
    const canvas = document.createElement("canvas");
    canvas.width = picture.width; canvas.height = picture.height;
    canvas.getContext("2d")!.drawImage(picture, 0, 0);
    picture.close();
    const small = canvas.toDataURL("image/jpeg", 0.8);
    letGo(canvas);
    return small;
  } catch { return ""; }
}

export const useStorageStore = defineStore("storage", () => {
  const ui = useUiStore();
  const scr = useScreenStore();

  const screen = computed(() => scr.currentScreen);
  const id = computed(() => screen.value?.id ?? "");
  const slot = computed(() => screen.value?.storage ?? null);
  const card = computed(() => slot.value?.card ?? null);
  const online = computed(() => Boolean(screen.value?.online));
  // The card can be asked: the screen is there, takes jobs, and has one in.
  const reachable = computed(() => online.value && slot.value?.ready === true && card.value?.state === "ready");
  const path = (rest = "") => `screens/${encodeURIComponent(id.value)}/storage${rest}`;

  // ---- What is on it ----
  const overview = ref<Overview | null>(null);
  const photos = ref<Entry[] | null>(null);
  const folder = ref<{ entries: Entry[]; more: boolean } | null>(null);
  const trail = ref<Folder[]>([]);   // the folders that are open under the card's root, or under a plugin's folder
  const plugin = ref("");            // the plugin whose folder is open, "" for the person's own files
  const counts = ref<Record<string, { files: number; bytes: number }>>({});
  const error = ref("");
  const opened = ref(false);         // the tab is open
  let asking = 0;

  function clear() {
    asking++;
    overview.value = photos.value = folder.value = null;
    trail.value = [];
    plugin.value = error.value = "";
    counts.value = {};
  }
  watch(id, clear);
  // The tab closed: nothing of the card stays in this page, and no question goes on. Files on their way do.
  watch(opened, (open) => { if (!open) clear(); });
  // Another card has nothing of the one before it. One that is taken out leaves what was seen until it is back.
  watch(() => card.value?.state, (state, before) => { if (state !== "ready" && before === "ready") clear(); });

  async function read<T>(work: () => Promise<T>, take: (found: T) => void) {
    const mine = asking, at = id.value;
    try {
      const found = await work();
      if (mine === asking && at === id.value) { take(found); error.value = ""; }
    } catch (problem) {
      if (mine === asking && at === id.value) error.value = (problem as Error).message;
    }
  }
  const loadOverview = () => read(() => getJson<Overview>(path()), (found) => { overview.value = found; });
  const loadPhotos = () => read(() => getJson<{ photos: Entry[] }>(path("/photos")), (found) => { photos.value = found.photos; });
  async function loadFolder() {
    const key = trail.value.at(-1)?.key ?? "", of = plugin.value;
    await read(() => request<{ entries: Entry[]; more: boolean }>(path("/files"), "POST", key ? { key } : { plugin: of }), (found) => {
      if ((trail.value.at(-1)?.key ?? "") !== key || plugin.value !== of) return;
      folder.value = found;
      void countFolders(found.entries);
    });
  }
  // What a folder holds is counted after the list shows, one folder after the other: it walks the whole of it.
  async function countFolders(entries: Entry[]) {
    for (const entry of entries) {
      if (!entry.folder || counts.value[entry.key]) continue;
      if (!opened.value || !folder.value?.entries.includes(entry)) return;
      try {
        counts.value = { ...counts.value, [entry.key]: await request(path("/count"), "POST", { key: entry.key }) };
      } catch { return; }
    }
  }
  function openFolder(entry: Entry) {
    trail.value = [...trail.value, { key: entry.key, name: entry.name }];
    folder.value = null;
    return loadFolder();
  }
  /** Back to a folder of the trail; -1 for where it began. */
  function backTo(index: number) {
    trail.value = trail.value.slice(0, index + 1);
    folder.value = null;
    return loadFolder();
  }
  function openFiles(of = "") {
    if (plugin.value === of && folder.value && !trail.value.length) return Promise.resolve();
    plugin.value = of;
    return backTo(-1);
  }
  const smallUrl = (key: string) => `api/${path(`/small/${key}`)}`;
  const largeUrl = (key: string) => `api/${path(`/large/${key}`)}`;

  /** What is in sight, read again: the tab opened, a part opened, or the card has other things on it. */
  async function refresh() {
    if (!reachable.value) return;
    await loadOverview();
    const part = ui.storagePart;
    if (part === "photos") await loadPhotos();
    else if (part === "files") { plugin.value = ""; await loadFolder(); }
    else if (part) { plugin.value = part.slice("plugin-".length); await loadFolder(); }
  }
  watch(() => [opened.value, reachable.value, card.value?.n, ui.storagePart, id.value] as const, ([open, , n, part], before) => {
    if (!open) return;
    if (before && before[3] !== part) { trail.value = []; folder.value = null; }
    if (n !== before?.[2]) counts.value = {};
    void refresh();
  });
  /** The tab is open: the screen looks at its slot often, and says now what is in it. Said again every minute. */
  async function look() {
    if (!online.value || !slot.value?.ready) return;
    try { await request(path("/look"), "POST", {}); } catch { /* the inventory says when a screen is away */ }
  }

  // ---- Deleting ----
  const deleting = ref(false);
  async function remove(keys: string[], question: string, detail: string, ofPhotos = false) {
    if (!keys.length || !(await askConfirm(question, { confirm: t("editor.storage.delete.yes"), danger: true, detail }))) return false;
    deleting.value = true;
    try {
      const done = await request<{ deleted: number; failed: { error: string }[] }>(path("/delete"), "POST", { keys });
      const gone = new Set(keys);
      if (!done.failed.length) {
        if (photos.value) photos.value = photos.value.filter((one) => !gone.has(one.key));
        if (folder.value) folder.value = { ...folder.value, entries: folder.value.entries.filter((one) => !gone.has(one.key)) };
      }
      ui.toast(done.failed.length ? done.failed[0].error : ofPhotos ? t("editor.storage.delete.photos_done", { n: done.deleted }, done.deleted) : t("editor.storage.delete.done"));
      void refresh();  // the counts follow; who asked is done
      return true;
    } catch (problem) {
      ui.toast((problem as Error).message);
      return false;
    } finally {
      deleting.value = false;
    }
  }

  // ---- Files on their way ----
  const sends = ref<Send[]>([]);
  const here = computed(() => sends.value.filter((one) => one.screen === id.value));
  const going = computed(() => sends.value.some((one) => !ended(one)));
  let counter = 0, watching: ReturnType<typeof setTimeout> | undefined;

  function add(files: Iterable<File>, { album = true, into = "" } = {}) {
    const list = [...files];
    if (!list.length || !id.value) return;
    // What is done and seen makes room for the new ones.
    for (const old of sends.value.filter((one) => one.screen === id.value && ended(one))) letGo(old);
    sends.value = [...sends.value, ...list.map((file): Send => ({
      id: `send-${++counter}`, screen: id.value, name: file.name, album, folder: into, file,
      picture: "",
      state: file.size > MAX_FILE ? "failed" : "queued", percent: 0, number: "",
      error: file.size > MAX_FILE ? t("editor.storage.send.too_large") : "",
    }))];
    pump();
  }
  const of = (one: string) => sends.value.find((send) => send.id === one);
  function letGo(send: Send) {
    sends.value = sends.value.filter((one) => one.id !== send.id);
  }
  const urlOf = (send: Send, rest = "") => `screens/${encodeURIComponent(send.screen)}/storage/uploads${rest}`;
  function fail(send: Send, why: string) { send.state = "failed"; send.error = why; send.file = null; }
  function follow(send: Send, view: UploadView) {
    if (ended(send)) return;
    send.state = view.state; send.percent = view.percent; send.error = view.error;
    if (ended(send)) send.file = null;
  }

  // The next files go to the add-on while it holds fewer than it takes.
  function pump() {
    for (const screenId of new Set(sends.value.map((one) => one.screen))) {
      const mine = sends.value.filter((one) => one.screen === screenId);
      const held = mine.filter((one) => !ended(one) && one.state !== "queued").length;
      for (const next of mine.filter((one) => one.state === "queued").slice(0, AT_ONCE - held)) void carry(next.id);
    }
    if (going.value && !watching) watching = setTimeout(follows, WATCH_MS);
  }
  async function carry(which: string) {
    const send = of(which);
    if (!send?.file) return;
    const file = send.file;
    send.state = "receiving";
    if (send.album) void smallPicture(file).then((picture) => { send.picture = picture; });
    try {
      const view = await request<UploadView>(urlOf(send), "POST", { name: file.name, size: file.size, album: send.album, key: send.folder });
      send.number = view.id;
      for (let at = 0; at < file.size; at += PIECE) {
        if (!of(which)) { void cancelThere(send); return; }
        const answer = await api(urlOf(send, `/${view.id}?at=${at}`), { method: "PUT", body: file.slice(at, at + PIECE), headers: { "Content-Type": "application/octet-stream" } });
        follow(send, await answer.json());
      }
      send.file = null;  // the add-on has all of it
    } catch (problem) {
      if (of(which)) fail(send, (problem as Error).message);
      if (send.number) void cancelThere(send);
      settle();
    }
  }
  const cancelThere = (send: Send) => request(urlOf(send, `/${send.number}`), "DELETE").catch(() => { /* it lets go by itself */ });

  // How far they are. Asking also says that this page is still here: the add-on drops a file nobody asks after.
  async function follows() {
    watching = undefined;
    const out = sends.value.filter((one) => one.number && !ended(one));
    for (const screenId of new Set(out.map((one) => one.screen))) {
      const mine = out.filter((one) => one.screen === screenId);
      try {
        const { uploads } = await request<{ uploads: UploadView[] }>(urlOf(mine[0], "/watch"), "POST", { uploads: mine.map((one) => one.number) });
        // A file this page still sends has its state from its own pieces.
        for (const view of uploads) { const send = mine.find((one) => one.number === view.id); if (send && !(send.file && view.state === "receiving")) follow(send, view); }
      } catch { /* the add-on restarts, or the phone was asleep: the next round asks again */ }
    }
    settle();
  }
  function settle() {
    pump();
    for (const screenId of new Set(sends.value.map((one) => one.screen))) {
      const mine = sends.value.filter((one) => one.screen === screenId);
      if (!mine.every((one) => one.state === "done")) continue;
      // Every one is on the card: said once, and the list goes after a moment.
      if (!finished.has(mine[0].id)) {
        finished.add(mine[0].id);
        ui.toast(t(mine[0].album ? "editor.storage.send.photos_done" : "editor.storage.send.files_done", { n: mine.length }, mine.length));
        setTimeout(() => { for (const one of mine) letGo(one); finished.delete(mine[0].id); }, SEEN_MS);
      }
    }
  }
  const finished = new Set<string>();

  function cancel(send: Send) {
    letGo(send);
    if (send.number && !ended(send)) void cancelThere(send);
    settle();
  }
  /** Everything that is not on the card yet; what is stays. */
  function stop() {
    const all = here.value.slice(), left = all.filter((one) => !ended(one));
    for (const send of all) letGo(send);  // all of them first, so none of them is started in the place of another
    for (const send of left) if (send.number) void cancelThere(send);
    if (left.length) ui.toast(t("editor.storage.send.stopped"));
  }
  useEventListener(window, "beforeunload", (event) => { if (going.value) event.preventDefault(); });

  return { screen, slot, card, online, reachable, overview, photos, folder, trail, plugin, counts, error, opened, refresh, look,
    openFolder, backTo, openFiles, smallUrl, largeUrl, deleting, remove, sends, here, going, add, cancel, stop };
});
