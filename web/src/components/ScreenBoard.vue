<script setup lang="ts">
// The board of a screen someone built on a board they added (docs/OWN_BOARDS.md): what its maker says of it, and, once the
// maker has a newer one, what changed and the key that builds this screen with it. A screen keeps its board until then. For
// a board of the community list also its photo, and why the newest Tessera waits for its maker.
import { computed, ref, watch } from "vue";
import { getJson, send } from "../api";
import { useBusy } from "../composables/useBusy";
import { t } from "../i18n";
import { changeLines, type BoardChange } from "../model/community-boards";
import { useUiStore } from "../stores/ui";
import type { OwnBoard as Board, Screen } from "../types";
import BoardPhoto from "./BoardPhoto.vue";
import OwnBoard from "./OwnBoard.vue";
import Icon from "./ui/Icon.vue";

const props = defineProps<{ screen: Screen }>();
const ui = useUiStore();
const state = ref<{ newest: string; version?: string; update: boolean; problem: string | null; held?: string | null; changes?: BoardChange[] } | null>(null);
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
const own = computed(() => props.screen.shape?.catalog?.own as Board);
const photo = computed(() => {
  const { width = 480, height = 480, columns = 2, rows = 3 } = props.screen.shape || {};
  return own.value.source === "index" ? { image: `api/boards/community/${own.value.key.replace(/^own-/, "")}/photo`, glass: { width, height, columns, rows, inch: 0 } } : null;
});
const lines = computed(() => (state.value?.changes || []).flatMap(changeLines));
</script>

<template>
  <div class="screen-board" :class="{ pictured: photo }">
    <BoardPhoto v-if="photo" :board="photo" class="sb-photo" />
    <div v-if="state?.held" class="sb-box waits" id="board-held"><b>{{ t("editor.boards.held") }}</b><p>{{ state.held }}</p></div>
    <div v-else-if="state?.update" class="sb-box">
      <b>{{ t("editor.boards.ready", { version: state.newest }) }}</b>
      <ul v-if="lines.length" id="board-news"><li v-for="line in lines" :key="line">{{ line }}</li></ul>
      <div class="sb-row">
        <button type="button" class="btn primary" id="board-update" :disabled="busy || !screen.online" @click="update"><Icon name="update" />{{ t("editor.boards.update_screen") }}</button>
        <small>{{ t("editor.boards.pages_stay") }}</small>
      </div>
    </div>
    <p v-if="state?.problem" class="hint">{{ state.problem }}</p>
    <OwnBoard :board="own" />
  </div>
</template>

<style scoped>
.screen-board { display: grid; gap: 16px; }
.sb-photo { width: min(100%, 300px); border-radius: 12px; }
.sb-box { padding: 16px; border-radius: 12px; background: var(--accent-soft); font-size: 13px; }
.sb-box.waits { background: var(--warn-soft); }
.sb-box b { font-size: 14.5px; font-weight: 600; }
.sb-box ul { margin: 6px 0 0; padding-left: 18px; line-height: 1.6; color: var(--ink-2); }
.sb-box p { margin: 5px 0 0; line-height: 1.5; color: var(--ink-2); }
.sb-row { display: flex; flex-wrap: wrap; align-items: center; gap: 10px 14px; margin-top: 14px; }
.sb-row small { color: var(--ink-2); font-size: 12.5px; }
</style>
