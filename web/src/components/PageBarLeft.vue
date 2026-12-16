<script setup lang="ts">
// The left of a page's top bar: its title and its Home button. The same fields in the page's settings and under the
// title chosen in the bar's own inspector, so the title is typed where it was clicked and nothing sends you elsewhere
// for it. The screen's own title, which every page without one says, waits behind a link under the page's.
import { nextTick, ref, watch } from "vue";
import { t } from "../i18n";
import { usePageTitle } from "../composables/usePageTitle";
import { setPageHomeControl } from "../editor/pages";
import HelpTip from "./HelpTip.vue";
import Icon from "./ui/Icon.vue";
import SwitchRow from "./ui/SwitchRow.vue";
import { useDocumentStore } from "../stores/document";
import { useInspectorStore } from "../stores/inspector";
import { useScreenStore } from "../stores/screen";

const props = defineProps<{ id: string }>();
const doc = useDocumentStore();
const insp = useInspectorStore();
const scr = useScreenStore();
const { page, own, screenDraft, pageDraft } = usePageTitle(() => props.id);
const screenTitleOpen = ref(false);
// Asked to rename this page where its row is not on the page (a phone): the title field takes the focus, selected.
watch(() => insp.naming, async (asked) => {
  if (!asked || asked.kind !== "page" || asked.id !== props.id) return;
  insp.naming = null;
  await nextTick();
  const field = document.querySelector<HTMLInputElement>("#owned-page-title, #screen-title");
  field?.focus();
  field?.select();
}, { immediate: true });
</script>

<template>
  <template v-if="page">
    <div v-if="own" class="f">
      <span class="f-label"><label for="owned-page-title">{{ t('editor.pages.title') }}</label><HelpTip :text="t('editor.pages.title_hint')" /></span>
      <input id="owned-page-title" :value="pageDraft.value.value" :placeholder="doc.document?.title"
        maxlength="60" @focus="doc.beginFieldEdit(`page:${id}`); pageDraft.focus()" @blur="doc.endFieldEdit(); pageDraft.blur()"
        @input="pageDraft.input(($event.target as HTMLInputElement).value)" />
      <button type="button" class="disclosure" :aria-expanded="screenTitleOpen ? 'true' : 'false'" @click="screenTitleOpen = !screenTitleOpen">
        <Icon :name="screenTitleOpen ? 'chevron-down' : 'chevron-right'" />{{ t('editor.topbar.screen_name') }}
      </button>
    </div>
    <div v-if="!own || screenTitleOpen" class="f" :class="{ nested: own }">
      <span class="f-label"><label for="screen-title">{{ own ? t('editor.topbar.screen_name') : t('editor.topbar.name') }}</label><HelpTip v-if="own" id="screen-title-hint" :text="t('editor.topbar.screen_name_hint')" /></span>
      <input id="screen-title" :value="screenDraft.value.value" maxlength="60" :placeholder="t('editor.topbar.name_placeholder')"
        @focus="doc.beginFieldEdit('screen-title'); screenDraft.focus()" @blur="doc.endFieldEdit(); screenDraft.blur()"
        @input="screenDraft.input(($event.target as HTMLInputElement).value)" />
      <small v-if="scr.noTitle" class="help">{{ t('editor.topbar.no_title_hint') }}</small>
    </div>
    <SwitchRow class="home-control" :label="t('editor.pages.home_control')" :description="t('editor.pages.home_control_hint')"
      :model-value="!!page.topbar.leading.length" :disabled="!scr.pageReady" @update:model-value="(on) => setPageHomeControl(id, on)" />
  </template>
</template>

<style scoped>
.nested { padding-left: 12px; border-left: 2px solid var(--line); }
</style>
