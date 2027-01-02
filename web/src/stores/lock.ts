// The lock of the open screen (docs/LOCK.md): a code of four digits that the whole screen asks after standby, or the
// pages chosen for it. Settings (components/LockCard.vue) and a page's own settings both read and change it here. What
// locks is the screen's and no part of the draft: it applies at once, by the pages' ids. The code is sent and forgotten:
// this app only ever knows whether the screen has one.
import { defineStore } from "pinia";
import { computed, ref } from "vue";
import { send } from "../api";
import { t } from "../i18n";
import { titleOf } from "../model/pages";
import { lockedPages } from "../model/locked-pages";
import { durationText } from "../model/settings";
import type { Screen, ScreenLock } from "../types";
import { useDocumentStore } from "./document";
import { useScreenStore } from "./screen";
import { useSettingsStore } from "./settings";
import { useUiStore } from "./ui";

const word = (key: string, values: Record<string, unknown> = {}) => t(`editor.screen_settings.lock.${key}`, values);

export const useLockStore = defineStore("lock", () => {
  const scr = useScreenStore(), doc = useDocumentStore(), settings = useSettingsStore(), ui = useUiStore();
  const lock = computed<ScreenLock | undefined>(() => (scr.currentScreen?.virtual ? undefined : scr.currentScreen?.lock));
  const code = computed(() => Boolean(lock.value?.code));
  const offline = computed(() => !scr.currentScreen?.online);
  /** The screen's firmware has the lock: a page then offers it. */
  const ready = computed(() => Boolean(lock.value?.ready));
  const wholeScreen = computed(() => code.value && Boolean(lock.value?.screen));
  const locked = (page: string) => Boolean(scr.currentScreen && lockedPages(scr.currentScreen).includes(page));

  const pages = computed(() => (doc.document?.pages || []).map((page, index) => ({
    page, name: titleOf(doc.document!, page) || t("editor.page.label", { page: index + 1 }) })));
  /** The names of what locks now: the screen first, then its pages in their order. */
  const names = computed(() => [...(wholeScreen.value ? [word("screen_title")] : []),
    ...pages.value.filter(({ page }) => locked(page.id)).map(({ name }) => name)]);
  const summary = computed(() => (!code.value ? word("off") : names.value.join(" · ") || word("set_idle")));
  /** When the whole screen locks, in the time this screen really has. */
  const when = computed(() => {
    const seconds = settings.settingValues().standby_seconds;
    return typeof seconds === "number" ? word("after", { time: durationText(seconds) }) : word("after_standby");
  });

  // One change after the other, so two quick switches never arrive the wrong way round; what the add-on answers to the
  // last one is what stands.
  let queue: Promise<unknown> = Promise.resolve(), edits = 0;
  const put = <T>(screen: Screen, path: string, body: object) => {
    const sent = queue.then(() => send<T>(`screens/${encodeURIComponent(screen.id)}/${path}`, "PUT", body));
    queue = sent.catch(() => undefined);
    return sent;
  };
  async function choose(patch: { screen?: boolean; pages?: string[] }) {
    const screen = scr.currentScreen, before = lock.value;
    if (!screen || !before?.code) return;
    const next = { ...before, ...patch }, edit = ++edits;
    screen.lock = next;
    try {
      const result = await put<{ lock: Partial<ScreenLock> }>(screen, "lock", { lock: { screen: next.screen, pages: next.pages } });
      if (edit === edits) screen.lock = { ...next, ...result.lock };
    } catch (error: any) {
      if (edit === edits) screen.lock = before;
      ui.toast(error.message);
    }
  }
  const setScreen = (on: boolean) => choose({ screen: on });
  const setPage = (page: string, on: boolean) => choose({ pages: [...(lock.value?.pages || []).filter((id) => id !== page), ...(on ? [page] : [])] });
  /** A copy of a page that locks locks as well: what it shows is the same. */
  const copied = (from: string, to: string) => { if (locked(from)) void setPage(to, true); };

  /** A new code, or none any more (null). Whether the screen took it. */
  const busy = ref(false);
  async function setCode(digits: string | null) {
    const screen = scr.currentScreen;
    if (!screen || busy.value) return false;
    busy.value = true;
    try {
      const result = await put<{ lock: Partial<ScreenLock> }>(screen, "lock/code", { code: digits });
      screen.lock = { ...(screen.lock as ScreenLock), ...result.lock };
      return true;
    } catch (error: any) {
      ui.toast(error.message);
      return false;
    } finally {
      busy.value = false;
    }
  }
  return { lock, code, offline, ready, wholeScreen, locked, pages, names, summary, when, busy, setScreen, setPage, copied, setCode };
});
