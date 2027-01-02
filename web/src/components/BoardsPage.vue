<script setup lang="ts">
// Plugins > Boards: the boards other people made and keep up (docs/OWN_BOARDS.md, "On the Boards page"). Tessera's own
// come first, as a way into New screen; then the community's, to search and to narrow by size; then how to make one.
import { computed, onMounted, ref } from "vue";
import { editorNumber, t } from "../i18n";
import { boardTitle } from "../model/boards";
import { boardParts, PART_ICON, type CommunityBoard } from "../model/community-boards";
import { boardsMatching, SIZES, type SizeFilter } from "../model/installer";
import { useCommunityStore } from "../stores/community";
import { useUiStore } from "../stores/ui";
import BoardMaker from "./BoardMaker.vue";
import BoardPhoto from "./BoardPhoto.vue";
import DeviceArt from "./DeviceArt.vue";
import Icon from "./ui/Icon.vue";
import UiSwitch from "./ui/UiSwitch.vue";

defineProps<{ chosen: string | null }>();
const emit = defineEmits<{ open: [id: string, row: CommunityBoard[]] }>();
const ui = useUiStore();
const community = useCommunityStore();
onMounted(() => community.load());
const query = ref(""), size = ref<SizeFilter>("");
const rows = computed(() => community.boards.map((board) => ({ ...board, inch: board.glass.inch })));
const found = (key: SizeFilter) => boardsMatching(rows.value, query.value, key);
const title = (board: CommunityBoard) => boardTitle({ name: board.name, inch: board.glass.inch });
// A heart right on the card; the first one opens the details, which ask once whether it may count.
async function heart(board: CommunityBoard) {
  if (!board.liked && !community.sharing?.consented) { community.likeAsk = board.id; emit("open", board.id, found(size.value)); return; }
  try { await community.like(board, !board.liked); } catch (error: any) { ui.toast(error.message); }
}
// Counting is asked of who has such a board, and stays in sight while it is on.
const countable = computed(() => community.sharing?.usable && (community.sharing.counting || community.boards.some((board) => board.here)));
const busy = ref(false);
async function setCounting(on: boolean) {
  busy.value = true;
  try { await community.setCounting(on); } catch (error: any) { ui.toast(error.message); } finally { busy.value = false; }
}
// The three sizes of glass the banner draws, large to small.
const ARTS = [[1280, 800, 4, 3], [800, 480, 3, 3], [480, 480, 2, 3]];
</script>

<template>
  <section class="bs-own" id="tessera-boards">
    <span class="bs-arts" aria-hidden="true"><DeviceArt v-for="[width, height, columns, rows_] in ARTS" :key="width" :width="width" :height="height" :columns="columns" :rows="rows_" /></span>
    <span class="bs-own-words"><b>{{ t("editor.boards.own.title") }}</b><small>{{ t("editor.boards.own.text") }}</small></span>
    <button type="button" class="btn quiet" id="see-tessera-boards" @click="ui.go('#new-screen')">{{ t("editor.boards.own.action") }}</button>
  </section>
  <div class="bs-head"><h2>{{ t("editor.boards.title") }}</h2><p>{{ t("editor.boards.lead") }}</p></div>
  <template v-if="community.boards.length">
    <div class="plugin-bar" id="boards-bar" role="search">
      <label class="pb-search"><Icon name="magnify" /><span class="sr-only">{{ t("editor.installer.search") }}</span>
        <input id="boards-search" v-model="query" type="search" :placeholder="t('editor.installer.search')" autocomplete="off" spellcheck="false" /></label>
      <div class="seg pb-tabs" role="group" :aria-label="t('editor.installer.board')">
        <button v-for="key in SIZES" :key="key" type="button" :aria-pressed="size === key" @click="size = key">{{ t(`editor.installer.sizes.${key || "all"}`) }} <small>{{ found(key).length }}</small></button>
      </div>
    </div>
    <div v-if="countable" class="notice plugin-counting" id="board-counting">
      <Icon name="home-outline" />
      <span class="notice-text"><strong>{{ t("editor.boards.counting.label") }}</strong>{{ t(community.sharing!.counting ? "editor.boards.counting.on_hint" : "editor.boards.counting.hint") }}</span>
      <UiSwitch id="board-counting-switch" :model-value="community.sharing!.counting" :disabled="busy" :aria-label="t('editor.boards.counting.label')" @update:model-value="setCounting" />
    </div>
    <div class="plugin-grid bs-grid" role="list">
      <div v-for="board in found(size)" :key="board.id" role="listitem" tabindex="0" class="plugin-card bs-card" :class="{ chosen: chosen === board.id }" :data-board="board.id"
        @click="$emit('open', board.id, found(size))" @keydown.enter.self="$emit('open', board.id, found(size))">
        <BoardPhoto :board="board" class="bs-pic" />
        <span class="bs-words"><b>{{ title(board) }}</b><small>{{ board.model }}</small></span>
        <span class="bs-parts"><span v-for="part in boardParts(board)" :key="part.state + part.name" :class="part.state" :title="t(`editor.boards.part.${part.state}`)"><Icon :name="PART_ICON[part.state]" />{{ part.name }}</span></span>
        <span class="plugin-foot">
          <em v-if="board.waits" class="plugin-chip beta">{{ t("editor.boards.waiting") }}</em>
          <span v-if="board.rating != null" class="plugin-numbers" :title="t('editor.plugins.numbers.rating', { rating: editorNumber(board.rating.toFixed(1)), n: board.ratings || 0 }, board.ratings || 0)"><Icon name="star" class="star" />{{ editorNumber(board.rating.toFixed(1)) }}</span>
          <span v-if="board.homes" class="plugin-numbers" :title="t('editor.plugins.numbers.homes', { n: board.homes }, board.homes)"><Icon name="home-outline" />{{ board.homes }}</span>
          <button v-if="community.sharing?.usable" type="button" class="plugin-likes" :class="{ mine: board.liked }" :aria-pressed="Boolean(board.liked)"
            :title="board.likes ? t('editor.plugins.likes.count', { n: board.likes }, board.likes) : t('editor.boards.like_hint')"
            :aria-label="t(board.liked ? 'editor.plugins.likes.unlike' : 'editor.plugins.likes.like')" @click.stop="heart(board)"><Icon :name="board.liked ? 'heart' : 'heart-outline'" /><template v-if="board.likes">{{ board.likes }}</template></button>
          <span class="plugin-state">{{ t("editor.plugins.by", { maker: board.maintainer }) }}</span>
        </span>
      </div>
      <p v-if="!found(size).length" class="pick-none">{{ t("editor.installer.none_found", { query: query.trim() }) }}</p>
    </div>
  </template>
  <p v-else-if="community.state" class="bs-none" id="boards-none"><Icon name="tablet-dashboard" />{{ t(community.state === "failed" ? "editor.boards.failed" : "editor.boards.none") }}</p>
  <BoardMaker />
</template>

<style scoped>
.bs-own { display: flex; flex-wrap: wrap; gap: 14px 20px; align-items: center; padding: 16px 20px; border-radius: 16px; background: var(--accent-soft); }
.bs-arts { display: flex; align-items: flex-end; gap: 8px; }
.bs-arts .device-art { width: auto; height: 46px; }
.bs-arts .device-art:nth-child(1) { height: 58px; }
.bs-arts .device-art:nth-child(3) { height: 40px; }
.bs-own-words { flex: 1 1 260px; min-width: 0; }
.bs-own-words b { display: block; font-size: 15px; font-weight: 600; }
.bs-own-words small { display: block; margin-top: 2px; font-size: 13px; color: var(--ink-2); }
.bs-head { margin-top: 10px; }
.bs-head h2 { font-size: 18px; font-weight: 650; letter-spacing: -0.01em; }
.bs-head p { margin-top: 3px; font-size: 13.5px; color: var(--ink-2); }
.bs-grid { grid-template-columns: repeat(auto-fill, minmax(min(100%, 290px), 1fr)); gap: 14px; }
.bs-card { grid-template-columns: minmax(0, 1fr); grid-template-rows: auto auto 1fr auto; padding: 0 16px 14px; overflow: hidden; }
.bs-pic { width: calc(100% + 32px); margin: 0 -16px; }
.bs-words b { display: block; font-size: 15px; font-weight: 600; }
.bs-words small { font-size: 12.5px; color: var(--muted); overflow-wrap: anywhere; }
.bs-parts { display: flex; flex-wrap: wrap; align-content: start; gap: 4px 12px; font-size: 12.5px; color: var(--ink-2); }
.bs-parts span { display: inline-flex; align-items: center; gap: 4px; }
.bs-parts .ui-icon { font-size: 14px; }
.bs-parts .works .ui-icon { color: var(--good); }
.bs-parts .does_not_work, .bs-parts .not_tested { color: var(--muted); }
.bs-parts .does_not_work .ui-icon { color: var(--danger); }
.bs-none { display: grid; justify-items: center; gap: 10px; padding: 36px 20px; border-radius: 16px; background: var(--surface-2); color: var(--ink-2); font-size: 14px; text-align: center; }
.bs-none .ui-icon { font-size: 28px; color: var(--muted); }
</style>
