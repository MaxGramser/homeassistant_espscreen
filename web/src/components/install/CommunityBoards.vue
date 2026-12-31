<script setup lang="ts">
// The boards other people made, folded away under Tessera's own in New screen's list: they open with a click, or when a
// search finds one. One chosen here is fetched when the person goes on (useInstaller next).
import { computed, ref, watch } from "vue";
import { t } from "../../i18n";
import { boardTitle } from "../../model/boards";
import { issuesOf, type CommunityBoard } from "../../model/community-boards";
import { injectInstaller } from "../../composables/useInstaller";
import BoardParts from "../BoardParts.vue";
import BoardPhoto from "../BoardPhoto.vue";
import Icon from "../ui/Icon.vue";

const props = defineProps<{ boards: (CommunityBoard & { inch: number })[] }>();
const install = injectInstaller();
const chosen = (board: CommunityBoard) => (install.wanted ? install.wanted === board.id : install.form.board === board.key);
const opened = ref(false);
watch(() => props.boards.some(chosen), (has) => { if (has) opened.value = true; }, { immediate: true });
const open = computed(() => opened.value || !!install.query.trim());
</script>

<template>
  <section class="cb" id="community-boards">
    <button type="button" class="cb-head" id="community-toggle" :aria-expanded="open" @click="opened = !open">
      <Icon :name="open ? 'chevron-down' : 'chevron-right'" />
      <span><b>{{ t("editor.boards.group", { n: boards.length }) }}</b><small>{{ t("editor.boards.group_hint") }}</small></span>
    </button>
    <fieldset v-if="open" class="ob-rows cb-rows">
      <legend class="sr-only">{{ t("editor.boards.title") }}</legend>
      <template v-for="board in boards" :key="board.id">
        <label class="ob-row" :class="{ chosen: chosen(board), waits: board.waits }" @dblclick="!board.waits && (install.pickCommunity(board), install.next())">
          <input type="radio" name="board" :value="board.key" :checked="chosen(board)" :disabled="!!board.waits" @change="install.pickCommunity(board)" />
          <span class="ob-row-art" aria-hidden="true"><BoardPhoto :board="board" class="cb-photo" /></span>
          <span class="ob-row-words"><b>{{ boardTitle(board) }}</b><small>{{ board.model }} · {{ t("editor.plugins.by", { maker: board.maintainer }) }}</small></span>
          <em v-if="board.waits" class="ob-tag">{{ t("editor.boards.waiting") }}</em>
          <span class="ob-tick" aria-hidden="true"><Icon name="check" /></span>
        </label>
        <div v-if="chosen(board)" class="cb-more" id="community-chosen">
          <BoardParts :board="board" />
          <p>{{ t("editor.boards.wrong", { maker: board.maintainer }) }} <a :href="issuesOf(board.repo) || board.link" target="_blank" rel="noopener noreferrer">{{ t("editor.boards.report") }}</a></p>
          <p>{{ t("editor.boards.untested") }}</p>
        </div>
      </template>
    </fieldset>
  </section>
</template>

<style scoped>
.cb { width: min(100%, 640px); margin: 18px 0 14px; text-align: left; }
.cb-head { width: 100%; display: flex; align-items: center; gap: 12px; padding: 12px 14px; border: 0; border-radius: 12px; background: none; font: inherit; color: var(--ink); text-align: left; cursor: pointer; }
.cb-head:hover { background: var(--surface-2); }
.cb-head .ui-icon { font-size: 22px; color: var(--muted); }
.cb-head b { display: block; font-size: 15px; font-weight: 600; }
.cb-head small { font-size: 13px; color: var(--muted); }
.cb .cb-rows { width: 100%; margin-top: 4px; background: none; box-shadow: inset 0 0 0 1px var(--line); }
.cb-rows .ob-row-words b { font-weight: 500; }
.cb-photo { width: 76px; height: 48px; border-radius: 8px; }
.ob-row.waits { cursor: default; opacity: 0.7; }
.cb-more { margin: 2px 8px 10px; padding: 18px; border-radius: 12px; background: var(--surface-2); display: grid; gap: 14px; }
.cb-more p { margin: 0; font-size: 13px; line-height: 1.5; color: var(--ink-2); }
.cb-more .board-parts + p { padding-top: 14px; border-top: 1px solid var(--line); }
</style>
