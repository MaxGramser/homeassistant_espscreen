<script setup lang="ts">
// Copy one page's top bar onto others: its items only, or the whole bar with its title and Home key. It stands under the
// bar in its inspector (TopbarInspector.vue), which names it. What was copied is said, with the way back, since the pages
// it went to are often out of sight; `done` then closes it.
import { computed, ref, watch } from 'vue';
import { t } from '../i18n';
import { titleOf } from '../model/pages';
import CheckRow from './ui/CheckRow.vue';
import Icon from './ui/Icon.vue';
import UiSelect from './ui/UiSelect.vue';
import { useTopbarStore } from "../stores/topbar";
import { useDocumentStore } from "../stores/document";

const topbar = useTopbarStore();
const doc = useDocumentStore();
const props = defineProps<{ pageId: string }>();
const emit = defineEmits<{ done: [] }>();
const source = ref(props.pageId), targets = ref<string[]>([]), whole = ref('items');
watch(() => props.pageId, (id) => { source.value = id; targets.value = []; });
watch(source, (id) => { targets.value = id === props.pageId ? [] : [props.pageId]; });
const pages = computed(() => doc.document!.pages.map((page, index) => [page.id, [t('editor.page.label', { page: index + 1 }), titleOf(doc.document!, page)].filter(Boolean).join(' · ')] as [string, string]));
const others = computed(() => pages.value.filter(([id]) => id !== source.value));
const toggle = (id: string) => { targets.value = targets.value.includes(id) ? targets.value.filter((item) => item !== id) : [...targets.value, id]; };
const every = computed(() => others.value.length > 0 && others.value.every(([id]) => targets.value.includes(id)));
const toggleEvery = () => { targets.value = every.value ? [] : others.value.map(([id]) => id); };
function copy() {
  const n = targets.value.length;
  if (!topbar.copyPageBars(source.value, targets.value, whole.value === 'whole')) return;
  targets.value = [];
  doc.undoToast(t('editor.pages.bar_copied', n));
  emit('done');
}
</script>
<template>
  <div class="copy-bar">
    <div class="f"><label class="f-label" for="copy-bar-from">{{ t('editor.pages.copy_from') }}</label>
      <UiSelect id="copy-bar-from" v-model="source" :options="pages" />
    </div>
    <div class="f"><label class="f-label" for="copy-bar-content">{{ t('editor.pages.copy_content') }}</label>
      <UiSelect id="copy-bar-content" v-model="whole" :options="[['items', t('editor.pages.copy_items')], ['whole', t('editor.pages.copy_whole')]]" />
    </div>
    <div class="f"><span class="f-label">{{ t('editor.pages.copy_to') }}</span>
      <div class="check-list">
        <CheckRow v-if="others.length > 1" id="copy-every" :checked="every" @toggle="toggleEvery"><b>{{ t('editor.pages.every_page') }}</b></CheckRow>
        <CheckRow v-for="[id, text] in others" :key="id" class="copy-target" :checked="targets.includes(id)" @toggle="toggle(id)">{{ text }}</CheckRow>
      </div>
    </div>
    <button class="btn primary" type="button" :disabled="!targets.length" @click="copy"><Icon name="content-copy" />{{ t('editor.pages.copy_apply') }}</button>
  </div>
</template>

<style scoped>
.copy-bar { display: grid; grid-template-columns: minmax(0, 1fr); gap: 12px; }
.copy-bar b { font-weight: 600; }
</style>
