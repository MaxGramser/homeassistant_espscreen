// What stands under the tiles of every page, as one choice: the page buttons, the Dock (on a screen where it can always
// stand) or nothing. On the screen and in Home Assistant these are two switches, Page buttons and Dock always visible,
// of which the Dock goes first. One place for what is chosen, what there is to choose and choosing it.
import { computed } from "vue";
import { t } from "../i18n";
import { dockStarts } from "../model/page-icon";
import { useDocumentStore } from "../stores/document";
import { useScreenStore } from "../stores/screen";
import { useSettingsStore } from "../stores/settings";

export type PageFoot = "buttons" | "dock" | "none";

export function usePageFoot() {
  const doc = useDocumentStore();
  const scr = useScreenStore();
  const settings = useSettingsStore();
  const view = computed(() => settings.settingsView());
  const has = (key: string) => Boolean(view.value?.keys.includes(key));
  const values = computed(() => settings.settingValues());
  const offered = computed(() => !scr.currentScreen?.virtual && has("page_buttons"));
  const foot = computed<PageFoot>(() => (has("dock_standing") && values.value.dock_standing ? "dock" : values.value.page_buttons === false ? "none" : "buttons"));
  const name = (key: PageFoot) => t(`editor.pages.foot.${key}`);
  const choices = computed(() => (["buttons", "dock", "none"] as const).filter((key) => key !== "dock" || has("dock_standing")).map((key) => [key, name(key)] as const));
  const disabled = computed(() => (view.value?.owner === "screen" && !scr.currentScreen?.online) || Boolean(view.value?.unavailable.some((key) => key === "dock_standing" || key === "page_buttons")));
  // What the choice does; without the Dock at the bottom also how it comes up, and with too few pages in it why it is not there.
  const hint = computed(() => {
    if (foot.value === "dock") return t(doc.document && !dockStarts(doc.document) ? "editor.pages.dock_needs_two" : "editor.pages.foot.hint_dock");
    return [t(`editor.pages.foot.hint_${foot.value}`), ...(scr.currentScreen?.dock ? [t("editor.pages.foot.hint_swipe")] : [])].join(" ");
  });
  function pick(next: PageFoot) {
    if (next === foot.value) return;
    if (has("dock_standing") && Boolean(values.value.dock_standing) !== (next === "dock")) settings.setSetting("dock_standing", next === "dock", 150);
    // The Dock leaves the page buttons as they were, so turning it off brings back what stood there.
    if (next !== "dock" && (values.value.page_buttons !== false) !== (next === "buttons")) settings.setSetting("page_buttons", next === "buttons", 150);
  }
  return { offered, foot, name, choices, disabled, hint, pick };
}
