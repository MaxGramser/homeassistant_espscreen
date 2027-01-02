<script setup lang="ts">
// The Dock in small, as the glass draws it (docs/PAGES.md "The Dock"): a panel that floats on the page's ground, every
// page with its icon and its name under it, and this page on a patch of its own. Another page is one click away; on this
// page a click opens its icons. The glass's own colours (model/glass-colours.ts).
import { computed, nextTick, ref, watch } from "vue";
import { t } from "../i18n";
import { automaticPageIcon, dockName, inDock } from "../model/page-icon";
import { glyph } from "../model/topbar";
import { useDocumentStore } from "../stores/document";
import { useEntitiesStore } from "../stores/entities";
import { useLockStore } from "../stores/lock";
import Icon from "./ui/Icon.vue";

const props = defineProps<{ id: string }>();
const emit = defineEmits<{ page: [id: string]; icon: [] }>();
const doc = useDocumentStore();
const entities = useEntitiesStore();
const lock = useLockStore();
const items = computed(() => (doc.document?.pages ?? []).flatMap((page, index) => {
  if (!inDock(page)) return [];
  const cp = (entities.iconNamed(page.icon) ?? entities.iconNamed(automaticPageIcon(page, page.id === doc.document!.homePageId)))?.cp;
  return [{ id: page.id, glyph: cp ? glyph(cp) : "", name: dockName(doc.document!, page) || t("editor.page.label", { page: index + 1 }) }];
}));
// A long Dock scrolls, as it does on the glass: the page it is about comes into sight.
const shelf = ref<HTMLElement | null>(null);
watch(() => props.id, async () => {
  await nextTick();
  const at = shelf.value?.querySelector<HTMLElement>("[aria-current]");
  if (at && shelf.value) shelf.value.scrollLeft = at.offsetLeft - (shelf.value.clientWidth - at.offsetWidth) / 2;
}, { immediate: true });
const pick = (id: string) => (id === props.id ? emit("icon") : emit("page", id));
</script>

<template>
  <nav class="mini-dock" :aria-label="t('editor.pages.in_dock')">
    <div v-if="items.length > 1" ref="shelf" class="mini-shelf">
      <button v-for="item in items" :key="item.id" type="button" class="mini-page" :aria-current="item.id === id ? 'page' : undefined"
        :title="item.id === id ? t('editor.pages.dock_change_icon') : t('editor.pages.dock_go_to', { page: item.name })" @click="pick(item.id)">
        <span class="mdi" aria-hidden="true">{{ item.glyph }}</span><Icon v-if="lock.locked(item.id)" name="lock" class="mini-lock" /><span class="mini-name">{{ item.name }}</span>
      </button>
    </div>
    <small v-else>{{ t("editor.pages.dock_needs_two") }}</small>
  </nav>
</template>

<style scoped>
.mini-dock { min-width: 0; display: flex; justify-content: center; padding: 14px 10px; border-radius: 12px; background: var(--glass-page); color: var(--glass-muted); }
.mini-shelf { position: relative; display: flex; max-width: 100%; padding: 5px; overflow-x: auto; scrollbar-width: none; border-radius: 17px; background: var(--glass-dock); border: 1px solid var(--glass-line);
  box-shadow: 0 3px 10px rgb(20 24 40 / 0.12); }
.mini-shelf::-webkit-scrollbar { display: none; }
.mini-page { position: relative; flex: 0 1 84px; min-width: 62px; display: grid; justify-items: center; gap: 3px; padding: 7px 4px 6px; border-radius: 12px; color: var(--glass-muted); cursor: pointer; transition: background 0.12s, color 0.12s; }
.mini-lock { position: absolute; top: 5px; left: calc(50% + 10px); font-size: 12px; }
.mini-page:hover { color: var(--glass-ink-soft); }
.mini-page[aria-current] { background: var(--glass-dock-on); color: var(--glass-ink); }
.mini-page:focus-visible { outline: 2px solid var(--accent); outline-offset: -2px; }
.mini-page .mdi:not(.mini-lock) { font-family: "Tile Icons"; font-size: 23px; line-height: 1; }
.mini-name { max-width: 100%; overflow: hidden; text-overflow: ellipsis; white-space: nowrap; font-size: 10.5px; line-height: 1.25; }
.mini-page[aria-current] .mini-name { font-weight: 600; }
.mini-dock small { font-size: 12px; text-align: center; }
</style>
