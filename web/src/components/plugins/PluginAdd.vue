<script setup lang="ts">
// Add, where the store shows a plugin: it sets the plugin aside in the tray (PluginTray) without opening its details, and
// says Added until it is taken out again.
import { t } from "../../i18n";
import Icon from "../ui/Icon.vue";

defineProps<{ staged: boolean; name: string }>();
defineEmits<{ add: [] }>();
</script>

<template>
  <button type="button" class="plugin-get" :class="{ on: staged }" :aria-pressed="staged" :aria-label="`${t(staged ? 'editor.plugins.tray.added' : 'editor.plugins.tray.add')}: ${name}`" @click.stop="$emit('add')">
    <Icon v-if="staged" name="check" />{{ t(staged ? "editor.plugins.tray.added" : "editor.plugins.tray.add") }}
  </button>
</template>
