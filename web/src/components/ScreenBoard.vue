<script setup lang="ts">
// The board of a screen someone built on a board they added (docs/OWN_BOARDS.md): what its maker says of it, and, once the
// maker has a newer one, the key that builds this screen with it. A screen keeps its board until then.
import { ref, watch } from "vue";
import { getJson, send } from "../api";
import { useBusy } from "../composables/useBusy";
import { t } from "../i18n";
import { useUiStore } from "../stores/ui";
import type { OwnBoard as Board, Screen } from "../types";
import OwnBoard from "./OwnBoard.vue";

const props = defineProps<{ screen: Screen }>();
const ui = useUiStore();
const state = ref<{ newest: string; update: boolean; problem: string | null } | null>(null);
const { busy, run } = useBusy();
const route = () => `screens/${encodeURIComponent(props.screen.id)}/board`;
async function look() {
  const asked = props.screen.id;
  state.value = null;
  // A screen built from YAML of its own has no board file of the app's: nothing to offer then.
  try { const found = await getJson(route()); if (asked === props.screen.id) state.value = found; } catch { /* only what is known */ }
}
watch(() => props.screen.id, look, { immediate: true });
const update = () => run(async () => {
  try { await send(`${route()}/update`, "POST"); await look(); } catch (error: any) { ui.toast(error.message); }
});
const own = () => props.screen.shape?.catalog?.own as Board;
</script>

<template>
  <OwnBoard :board="own()" />
  <p v-if="state?.problem" class="hint">{{ state.problem }}</p>
  <div v-if="state?.update" class="s-action">
    <button type="button" class="btn quiet" id="board-update" :disabled="busy || !screen.online" @click="update">{{ t("editor.installer.own.update", { version: state.newest }) }}</button>
  </div>
</template>
