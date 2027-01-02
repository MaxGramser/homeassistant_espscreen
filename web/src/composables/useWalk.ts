// Someone walks through a screen in the Preview (components/PreviewDialog.vue): the finger on its glass, what a tap asks
// for or does, and the screen's own settings page. The glass itself is FirmwarePreview's, which hands this its firmware:
// what is here is only what a glass that is looked at has no use for.
//
// A tap does in the firmware what it does on the screen. What a card asks to show itself (its history, an event's
// details, a player's folders) the app answers as it answers the screen. What would do something at home goes only while
// `control` is on; else the firmware hears that it did not happen and shows what is true again (preview_questions.py).
import { useTimeoutFn } from "@vueuse/core";
import { onScopeDispose, watch } from "vue";
import { getJson, send } from "../api";
import { editorLanguage } from "../i18n";
import type { Texts } from "../model/plugins";
import { useInventoryStore } from "../stores/inventory";
import type { Screen } from "../types";
import type { FirmwarePreviewModule } from "../wasm/firmware_preview.js";
import { lockedPages } from "../model/locked-pages";
import { settingsOf } from "../wasm/session";

/** Walked through: whether a tap may do something at home, and the page it starts on (its id; the home page without). */
export type Walk = { control: boolean; page?: string };
type Extra = { entity: string | null; label: Texts; available: boolean; [key: string]: unknown };
type Host = {
  walk: () => Walk | undefined;
  screen: () => Screen;
  module: () => FirmwarePreviewModule | null;
  size: () => { width: number; height: number };
  // The tab is looked at; a stream is held only then.
  awake: () => boolean;
  title: () => string;
  time: () => void;
  // What the app is asked with, and what it told, for the firmware.
  question: () => { shape: Record<string, unknown>; revision: string };
  tell: (message: Record<string, unknown>, revision: string) => void;
  // The states as they are, also those the firmware was told before: a tap that did nothing leaves nothing behind.
  again: (all: boolean) => void;
  // A tap that would have done something at home, or one Home Assistant refused and why.
  held: () => void;
  failed: (message: string) => void;
};

// A mouse or a trackpad's tap can last a few milliseconds, which the firmware takes for noise on the glass
// (screen_input::TouchGuard): the finger stays down this long at least.
const SHORTEST_TAP_MS = 80;

export function useWalk(host: Host) {
  const inv = useInventoryStore();
  let pointer: number | null = null, gone = false;
  // Where the finger was let go while its tap was still too short to count.
  let up: { x: number; y: number } | null = null;
  const shortest = useTimeoutFn(lift, SHORTEST_TAP_MS, { immediate: false });

  // ---- The finger ----
  function lift() {
    if (!up) return;
    const { x, y } = up;
    up = null;
    host.time();
    host.module()?._preview_touch(x, y, 0);
  }
  function contact(event: PointerEvent) {
    const module = host.module(), glass = event.currentTarget as HTMLElement;
    if (!host.walk() || !module) return;
    if (event.type === "pointerdown") {
      if (pointer !== null || event.button !== 0) return;
      lift();
      pointer = event.pointerId;
      shortest.start();
      glass.setPointerCapture?.(pointer);
    }
    if (event.pointerId !== pointer) return;
    host.time();
    const place = glass.getBoundingClientRect(), { width, height } = host.size();
    const x = Math.round((event.clientX - place.left) * width / place.width), y = Math.round((event.clientY - place.top) * height / place.height);
    if (event.type !== "pointerup") { module._preview_touch(x, y, 1); return; }
    pointer = null;
    up = { x, y };
    if (!shortest.isPending.value) lift();
  }
  // The finger went away without being lifted (a call on a phone, a window in front): nothing was tapped.
  function cancel() {
    if (pointer !== null) host.module()?._preview_cancel();
    pointer = null;
  }

  // ---- What a tap asks or does, one after another ----
  let turn: Promise<void> = Promise.resolve();
  function tapped(request: Record<string, unknown>) {
    turn = turn.then(() => answer(request)).catch(() => {});
  }
  async function answer(request: Record<string, unknown>) {
    const asked = host.question(), control = host.walk()?.control === true;
    let done = false, why = "", messages: Record<string, unknown>[] = [];
    try {
      const told = await send<{ done: boolean; messages: Record<string, unknown>[] }>("firmware-preview/tap", "POST", { ...asked, control, request });
      done = told.done; messages = told.messages;
      if (!done && !control) host.held();
    } catch (e) { why = e instanceof Error ? e.message : String(e); if (!request.event) host.failed(why); }
    const module = host.module();
    if (gone || !module) return;
    host.time();
    // Refused is what Home Assistant says. A tap that was held back here is no refusal: the tile shows what the finger asked
    // for a moment, and then what is true.
    module.ccall("preview_action_response", null, ["number", "number", "string"], [request.call_id, done || !why ? 1 : 0, why]);
    for (const message of messages) host.tell(message, asked.revision);
    if (!messages.length) host.again(!done);
  }

  // ---- The screen's settings page: its own values, changed only with `control` ----
  let extras: Extra[] = [], stream: EventSource | null = null, sending = false;
  const words = (label: Texts) => { const language = inv.inventory.language?.effective || "en"; return label[language] || label[language.split("-")[0]!] || label.en || ""; };
  const real = () => { const screen = host.screen(); return host.walk()?.control && screen && !screen.virtual ? screen : null; };
  function settings() {
    const module = host.module(), screen = host.screen();
    if (!module?._preview_settings || gone || !host.walk()) return;
    module.ccall("preview_settings", null, ["string"], [JSON.stringify({ name: screen.name || host.title(), firmware: screen.firmware || "", online: screen.online ?? false,
      values: settingsOf({ ...screen.settings?.values, locked_pages: lockedPages(screen) }), dimmable: screen.settings?.keys?.includes("brightness"), standby: screen.screensaver?.standby })]);
    module._preview_settings_controls?.(real() ? 1 : 0);
  }
  const own = () => { if (!gone) host.module()?.ccall("preview_extras", null, ["string"], [JSON.stringify(extras.map((row) => ({ ...row, label: words(row.label) })))]); };
  function listen() {
    stream?.close(); stream = null;
    const screen = real();
    if (!host.module() || gone || !screen || !host.awake() || typeof EventSource === "undefined") return;
    const opened = (stream = new EventSource(`api/screens/${encodeURIComponent(screen.id)}/extras/events?language=${encodeURIComponent(editorLanguage())}`));
    opened.onmessage = (event) => { if (stream === opened) { extras = JSON.parse(event.data); own(); } };
    opened.onerror = () => { if (stream === opened) { extras = extras.map((row) => ({ ...row, available: false })); own(); } };
  }
  async function change() {
    if (sending || gone || !host.module()?._preview_next_setting) return;
    sending = true;
    try {
      for (let next = host.module()!.ccall("preview_next_setting", "string", [], []) as string; next && !gone; next = host.module()?.ccall("preview_next_setting", "string", [], []) ?? "") {
        const screen = real();
        if (!screen) { host.held(); settings(); continue; }
        const asked = JSON.parse(next) as { entity?: string; key: string; value: unknown }, route = `screens/${encodeURIComponent(screen.id)}`;
        try {
          if (asked.entity) await send(`${route}/extras`, "POST", asked);
          else {
            const view = await send<NonNullable<Screen["settings"]>>(`${route}/settings`, "PUT", { settings: { [asked.key]: asked.value } });
            const now = inv.inventory.screens.find((item) => item.id === screen.id);
            if (now) now.settings = view;
          }
        } catch (e) {
          if (gone) return;
          host.failed(e instanceof Error ? e.message : String(e));
          // A change that was refused may bring no state: the rows as they are, once.
          if (asked.entity) { try { extras = await getJson<Extra[]>(`${route}/extras`); own(); } catch { /* the stream brings them back */ } } else settings();
        }
      }
    } finally { sending = false; }
  }

  // Each on its own: one list of them is new at every push of the inventory, and the stream would be opened again with it.
  watch([() => host.walk()?.control, () => host.awake(), () => host.screen()?.id], () => { listen(); settings(); });
  watch(() => [host.screen()?.settings, host.screen()?.lock, host.screen()?.online], settings, { deep: true });
  onScopeDispose(() => { gone = true; cancel(); stream?.close(); stream = null; });
  return { contact, cancel, tapped, settings, change, start: () => { settings(); own(); listen(); } };
}
