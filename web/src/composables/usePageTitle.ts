// A page's title as its fields edit it: on the page's own row, in its settings and at the left of its top bar. One page
// and the screen's title are one thing, so a screen of one page edits the screen's; a page that kept a title of its own
// from a longer row keeps its own, so nothing is set that nobody can see. `key` is the field's step of undo.
import { computed, toValue, type MaybeRefOrGetter } from "vue";
import { pageTitle, screenTitle, setPageTitle, setScreenTitle } from "../editor/pages";
import { useDocumentStore } from "../stores/document";
import { useScreenStore } from "../stores/screen";
import { useTextDraft } from "./useTextDraft";

export function usePageTitle(id: MaybeRefOrGetter<string | undefined>) {
  const doc = useDocumentStore();
  const scr = useScreenStore();
  const index = computed(() => doc.document?.pages.findIndex((item) => item.id === toValue(id)) ?? -1);
  const page = computed(() => doc.document?.pages[index.value]);
  const own = computed(() => (doc.document?.pages.length || 0) > 1 || !!pageTitle(index.value));
  // Firmware 0.17.0+ takes a screen without a title: an empty field leaves the home key alone in the top bar.
  const screenDraft = useTextDraft(screenTitle, setScreenTitle, () => !scr.noTitle);
  // A page's own title keeps the spaces you type while you type, and is saved without the ones at its ends (app 0.4.2).
  const pageDraft = useTextDraft(() => (page.value?.topbar.title.source === "text" ? page.value.topbar.title.text : ""), (value) => setPageTitle(index.value, value));
  // The one field a row has room for: the page's own title, or the screen's where they are one.
  const draft = computed(() => (own.value ? pageDraft : screenDraft));
  const key = computed(() => (own.value ? `page:${toValue(id)}` : "screen-title"));
  return { index, page, own, screenDraft, pageDraft, draft, key };
}
