<script setup lang="ts">
// The key that chooses files, for the photos (made ready for the screen) and for a folder (as they are).
import { ref } from "vue";
import { t } from "../../i18n";
import { levelOf, PHOTO_TYPES } from "../../model/storage";
import { useStorageStore } from "../../stores/storage";
import { useUiStore } from "../../stores/ui";
import Icon from "../ui/Icon.vue";

const props = withDefaults(defineProps<{ label: string; album?: boolean; into?: string; quiet?: boolean; id?: string }>(), { album: true, into: "", id: undefined });
const storage = useStorageStore();
const ui = useUiStore();
const field = ref<HTMLInputElement | null>(null);
function chosen() {
  const files = [...(field.value?.files ?? [])];
  if (field.value) field.value.value = "";
  if (!files.length) return;
  storage.add(files, { album: props.album, into: props.into });
  if (props.album && ui.storagePart !== "photos") void ui.openStorage("photos");
}
</script>

<template>
  <button :id="id" type="button" class="btn" :class="quiet ? 'quiet' : 'primary'" :disabled="!storage.reachable || levelOf(storage.card) === 'full'" @click="field?.click()">
    <Icon name="plus" />{{ label }}
  </button>
  <input ref="field" type="file" multiple hidden :accept="album ? PHOTO_TYPES : undefined" :aria-label="t('editor.storage.choose')" @change="chosen" />
</template>
