<script setup lang="ts">
// The items of the page's right mouse button for what is under the pointer (composables/usePageMenu.ts): tiles chosen
// together, one tile, a section or a place, an empty cell, or the page itself.
import type { MenuTarget } from "../composables/usePageMenu";
import { copiedTiles, copyChosen, cutChosen, pasteCopied, removeTiles, shortcut } from "../editor/clipboard";
import { addSection, canMakeSection, sectionsOffered } from "../editor/sections";
import { t } from "../i18n";
import { useDocumentStore } from "../stores/document";
import { useInspectorStore } from "../stores/inspector";
import { useUiStore } from "../stores/ui";
import PageMenuItems from "./PageMenuItems.vue";
import SectionMenuItems from "./SectionMenuItems.vue";
import TileMenuItems from "./TileMenuItems.vue";
import UiMenuItem from "./ui/UiMenuItem.vue";
import UiMenuSeparator from "./ui/UiMenuSeparator.vue";

// `inSection`: an empty cell inside a section takes a tile, never a section of its own (a section never holds another).
const props = defineProps<{ target: MenuTarget; page: number; pageId: string; inSection: (slot: number) => boolean }>();
const doc = useDocumentStore(), insp = useInspectorStore(), ui = useUiStore();
function mark(slot: number) {
  doc.selectedPageId = props.pageId;
  insp.insert = { kind: "cell", slot };
}
function addHere(slot: number) {
  mark(slot);
  if (ui.phone) { insp.closeInspector(); ui.addSheet = true; }
}
function pasteHere(slot: number) { mark(slot); void pasteCopied(); }
</script>

<template>
  <template v-if="target.kind === 'tile' && target.several">
    <UiMenuItem class="tiles-copy" icon="content-copy" :hint="shortcut('C')" @select="copyChosen">{{ t("editor.selection.copy") }}</UiMenuItem>
    <UiMenuItem class="tiles-cut" icon="content-cut" :hint="shortcut('X')" @select="cutChosen">{{ t("editor.menu.cut") }}</UiMenuItem>
    <UiMenuItem v-if="canMakeSection()" class="tiles-section" icon="view-grid-outline" @select="insp.makingSection = true">{{ t("editor.sections.make") }}</UiMenuItem>
    <UiMenuSeparator />
    <UiMenuItem class="tiles-remove" icon="delete-outline" danger hint="⌫" @select="removeTiles(insp.chosenTiles)">{{ t("editor.selection.remove", { n: insp.chosenTiles.length }, insp.chosenTiles.length) }}</UiMenuItem>
  </template>
  <TileMenuItems v-else-if="target.kind === 'tile'" :tile="target.tile" />
  <SectionMenuItems v-else-if="target.kind === 'section'" :id="target.id" />
  <template v-else-if="target.kind === 'cell'">
    <UiMenuItem class="cell-add" icon="plus" @select="addHere(target.slot)">{{ t("editor.menu.add_here") }}</UiMenuItem>
    <UiMenuItem v-if="sectionsOffered() && !inSection(target.slot)" class="cell-add-section" icon="view-grid-outline" @select="addSection(page, target.slot)">{{ t("editor.sections.add_here") }}</UiMenuItem>
    <UiMenuItem class="cell-paste" icon="content-paste" :hint="shortcut('V')" :disabled="!copiedTiles()" @select="pasteHere(target.slot)">{{ t("editor.menu.paste_here") }}</UiMenuItem>
  </template>
  <PageMenuItems v-else :id="pageId" />
</template>
