<script setup lang="ts">
// Adding a board Tessera does not know (docs/OWN_BOARDS.md), at the end of New screen's list of boards: from a link to
// GitHub, a branch of it, a folder on the Home Assistant machine or a zip someone sent. The add-on reads and checks it, and
// it stands in the list from then on. Under it the board helper, the package to make such a board with an AI.
// It stands inside New screen's own form, so it is no form of its own: Enter in a field reads the board.
import { computed, onMounted, reactive, ref } from "vue";
import { api, getJson, send } from "../../api";
import { injectInstaller } from "../../composables/useInstaller";
import { useBusy } from "../../composables/useBusy";
import { t } from "../../i18n";
import type { OwnBoard } from "../../types";
import Icon from "../ui/Icon.vue";
import UiSegmented from "../ui/UiSegmented.vue";
import UiSelect from "../ui/UiSelect.vue";

const install = injectInstaller();
type Source = "link" | "branch" | "folder" | "file";
const from = reactive({ source: "link" as Source, url: "", branch: "main", folder: "" });
const file = ref<File | null>(null);
const folders = ref<string[]>([]);
const problem = ref("");
const { busy, run } = useBusy();
const sources = computed(() => [...(["link", "branch", "folder"] as const).map((value) => ({ value, label: t(`editor.plugins.link.sources.${value}`) })),
  { value: "file", label: t("editor.installer.own.file") }]);
const ready = computed(() => ({
  link: /^https:\/\/github\.com\/[^/]+\/[^/]+/.test(from.url.trim()),
  branch: /^https:\/\/github\.com\/[^/]+\/[^/]+/.test(from.url.trim()) && !!from.branch.trim(),
  folder: !!from.folder, file: !!file.value,
})[from.source]);
async function lookForFolders() {
  try {
    folders.value = (await getJson<{ folders: string[] }>("boards/own")).folders;
    if (!folders.value.includes(from.folder)) from.folder = folders.value[0] || "";
  } catch (error: any) { problem.value = error.message; }
}
onMounted(lookForFolders);
function choose(source: Source) { from.source = source; problem.value = ""; if (source === "folder") void lookForFolders(); }
const read = () => run(async () => {
  if (!ready.value) return;
  problem.value = "";
  try {
    const board: OwnBoard = from.source === "file"
      ? await (await api("boards/own/file", { method: "POST", body: file.value, headers: { "Content-Type": "application/zip" } })).json()
      : await send("boards/own", "POST", from.source === "folder" ? { folder: from.folder }
        : { url: from.url.trim(), ...(from.source === "branch" ? { branch: from.branch.trim() } : {}) });
    await install.boardAdded(board.key);
  } catch (error: any) { problem.value = error.message; }
});
</script>

<template>
  <section class="ob-step add-board" data-step="add-board">
    <h1>{{ t("editor.installer.own.title") }}</h1>
    <p class="ob-lead">{{ t("editor.installer.own.lead") }}</p>
    <div class="ob-more-box" id="add-board">
      <UiSegmented :label="t('editor.installer.own.title')" :segments="sources" :model-value="from.source" @update:model-value="(value: string) => choose(value as Source)" />
      <div v-if="from.source === 'link' || from.source === 'branch'" class="field">
        <label class="f-label" for="board-url">{{ t("editor.plugins.link.url") }}</label>
        <input id="board-url" v-model="from.url" @keydown.enter.prevent="read" type="url" placeholder="https://github.com/…/…" autocomplete="off" spellcheck="false" />
      </div>
      <div v-if="from.source === 'branch'" class="field">
        <label class="f-label" for="board-branch">{{ t("editor.plugins.link.branch") }}</label>
        <input id="board-branch" v-model="from.branch" @keydown.enter.prevent="read" autocomplete="off" spellcheck="false" />
      </div>
      <div v-if="from.source === 'folder'" class="field">
        <label v-if="folders.length" class="f-label" for="board-folder">{{ t("editor.plugins.link.folder") }}</label>
        <UiSelect v-if="folders.length" id="board-folder" v-model="from.folder" :options="folders.map((name) => [name, name] as const)" />
        <small>{{ t("editor.installer.own.folder_hint", { folder: "/config/tessera-boards" }) }}</small>
      </div>
      <div v-if="from.source === 'file'" class="field">
        <label class="f-label" for="board-file">{{ t("editor.installer.own.file_hint") }}</label>
        <input id="board-file" type="file" accept=".zip,application/zip" @change="file = ($event.target as HTMLInputElement).files?.[0] || null" />
      </div>
      <button type="button" class="btn primary" id="board-read" :disabled="!ready || busy" @click="read"><span v-if="busy" class="spin small"></span>{{ t("editor.installer.own.read") }}</button>
      <p v-if="problem" class="ob-error" id="board-problem" role="alert">{{ problem }}</p>
      <small>{{ t("editor.installer.own.warning") }}</small>
    </div>
    <div class="ob-more-box" id="board-helper">
      <p class="ob-more-head"><b>{{ t("editor.installer.own.helper_title") }}</b></p>
      <small>{{ t("editor.installer.own.helper_text") }}</small>
      <a class="btn quiet" id="board-helper-download" href="api/boards/helper" download="tessera-board-helper.zip"><Icon name="tray-arrow-down" />{{ t("editor.installer.own.helper_button") }}</a>
    </div>
  </section>
</template>
