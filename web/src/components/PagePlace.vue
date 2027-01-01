<script setup lang="ts">
// A page's place in the row of pages: whether the dots and a swipe reach it, and which one it is. The same fields in the
// page's settings (PageInspector.vue) and in those of the page bar (PagerInspector.vue).
import { computed } from "vue";
import { t } from "../i18n";
import { movePage, setPageExcluded } from "../editor/pages";
import HelpTip from "./HelpTip.vue";
import Segmented from "./Segmented.vue";
import SwitchRow from "./ui/SwitchRow.vue";
import { useDocumentStore } from "../stores/document";
import { useScreenStore } from "../stores/screen";

const props = defineProps<{ id: string }>();
const doc = useDocumentStore();
const scr = useScreenStore();
const index = computed(() => doc.document?.pages.findIndex((item) => item.id === props.id) ?? -1);
const page = computed(() => doc.document?.pages[index.value]);
const orders = computed(() => (doc.document?.pages || []).map((_, at) => [at, String(at + 1)] as [number, string]));
</script>

<template>
  <template v-if="page">
    <SwitchRow class="page-check" :label="t('editor.pages.include_navigation')" :description="t('editor.pages.include_navigation_hint')"
      :model-value="!page.navigation.excludeFromPagination" :disabled="!scr.pageReady" @update:model-value="(on) => setPageExcluded(id, !on)" />
    <div v-if="orders.length > 1" class="f beside">
      <span class="f-label"><span id="page-order-label">{{ t('editor.pages.order') }}</span><HelpTip :text="t('editor.pages.order_hint')" /></span>
      <Segmented id="page-order" :choices="orders" :value="index" aria-labelledby="page-order-label" @pick="(to) => movePage(index, Number(to))" />
    </div>
  </template>
</template>
