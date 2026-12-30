<script setup lang="ts">
// How a page stands in the Dock (docs/PAGES.md "The Dock"): its icon, automatic until one is picked, and whether it is
// there at all. The icon's own field shows what the Dock shows and opens the icons, Automatic first with the icon it
// gives. In a page's settings (PageDock.vue) and where a page is made (PageWizard.vue).
import { computed } from "vue";
import { t } from "../i18n";
import IconPicker from "./IconPicker.vue";
import SwitchRow from "./ui/SwitchRow.vue";
import { useEntitiesStore } from "../stores/entities";

// `automatic`: the name of the icon the page has without one of its own (model/page-icon.ts).
const props = defineProps<{ icon?: string; automatic: string; shown: boolean; disabled?: boolean }>();
const emit = defineEmits<{ icon: [name: string | undefined]; shown: [on: boolean] }>();
const entities = useEntitiesStore();
const automaticCp = computed(() => entities.iconNamed(props.automatic)?.cp ?? "");
</script>

<template>
  <div class="dock-field">
    <IconPicker v-if="shown" :selected="icon || 'auto'" :automatic="automaticCp" :auto-label="t('editor.pages.dock_automatic')" @pick="(name) => emit('icon', name === 'auto' ? undefined : name)" />
    <SwitchRow class="dock-shown" :label="t('editor.pages.dock_shown')" :description="t('editor.pages.dock_shown_hint')" :model-value="shown" :disabled="disabled"
      @update:model-value="(on) => emit('shown', on)" />
  </div>
</template>

<style scoped>
.dock-field { display: grid; gap: 10px; }
</style>
