<script setup lang="ts">
// Download of a screen's factory image, for ESPHome Web on the owner's own computer (New screen and Firmware & USB).
// The page fetches the file and saves it only once it is a whole factory image (flasher/logic.ts imageChip): a plain
// link saved whatever came back, and an error of the add-on ("Build the firmware first", 88 bytes of JSON) went onto a
// SenseCAP Indicator as its firmware, which then never started. Now that error shows here and nothing is saved.
import { computed, ref } from "vue";
import { api } from "../api";
import { imageChip } from "../flasher/logic";
import { t } from "../i18n";
import { firmwareImage } from "../model/firmware-job";

const props = defineProps<{ file: string; id: string; linkClass: string; errorClass: string }>();
const image = computed(() => firmwareImage(props.file));
const busy = ref(false);
const error = ref("");

async function save() {
  if (busy.value) return;
  busy.value = true;
  error.value = "";
  try {
    const data = new Uint8Array(await (await api(image.value.path)).arrayBuffer());
    if (!imageChip(data)) throw new Error(t("editor.firmware.download_not_image"));
    const url = URL.createObjectURL(new Blob([data], { type: "application/octet-stream" }));
    const link = Object.assign(document.createElement("a"), { href: url, download: image.value.name });
    document.body.append(link);
    link.click();
    link.remove();
    setTimeout(() => URL.revokeObjectURL(url), 60_000);
  } catch (err) {
    error.value = String((err as Error)?.message || err);
  } finally {
    busy.value = false;
  }
}
</script>

<template>
  <a :id="id" :class="linkClass" :href="image.href" :download="image.name" :aria-busy="busy" @click.prevent="save">
    <slot />{{ busy ? t("editor.webflash.phase.downloading") : t("editor.firmware.download_file", { name: image.name }) }}
  </a>
  <p v-if="error" :id="`${id}-error`" :class="errorClass" role="alert">{{ error }}</p>
</template>
