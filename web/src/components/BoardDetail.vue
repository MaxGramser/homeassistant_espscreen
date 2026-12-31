<script setup lang="ts">
// A community board beside the list: its photo, what is printed on it, what works, who looks after it, and the way to a
// screen with it.
import { computed } from "vue";
import { t } from "../i18n";
import { boardTitle } from "../model/boards";
import { changeLines, issuesOf, type CommunityBoard } from "../model/community-boards";
import { useCommunityStore } from "../stores/community";
import BoardParts from "./BoardParts.vue";
import BoardPhoto from "./BoardPhoto.vue";
import Icon from "./ui/Icon.vue";

const props = defineProps<{ board: CommunityBoard }>();
defineEmits<{ close: [] }>();
const community = useCommunityStore();
const facts = computed(() => [`${props.board.glass.width} × ${props.board.glass.height}`, props.board.chip, props.board.touch].filter(Boolean));
</script>

<template>
  <div class="pd-top"><h3 class="bd-kind">{{ t("editor.boards.kind") }}</h3>
    <button type="button" class="icon-btn" id="board-close" :aria-label="t('editor.common.close')" :title="t('editor.common.close')" @click="$emit('close')"><Icon name="close" /></button></div>
  <BoardPhoto :board="board" class="bd-pic" />
  <div class="pd-title">
    <h2>{{ boardTitle({ name: board.name, inch: board.glass.inch }) }}</h2>
    <p class="pd-by">{{ t("editor.plugins.by", { maker: board.maintainer }) }} · {{ t("editor.boards.version", { version: board.version, date: board.date }) }}</p>
    <p class="pd-chips"><em v-for="fact in facts" :key="fact" class="plugin-chip attribute">{{ fact }}</em></p>
  </div>
  <p class="pd-description">{{ t("editor.boards.printed", { model: board.model }) }}</p>
  <button type="button" class="btn primary bd-go" id="board-set-up" :disabled="!!board.waits" @click="community.setUp(board.id)">{{ t("editor.boards.set_up") }}</button>
  <p v-if="board.waits" class="pd-warning" id="board-waits">{{ t("editor.boards.waits", { maker: board.maintainer }) }}</p>
  <section class="pd-section"><h3>{{ t("editor.boards.what_works") }}</h3><BoardParts :board="board" /></section>
  <section class="pd-section">
    <h3>{{ t("editor.boards.who") }}</h3>
    <ul class="pd-list">
      <li><Icon name="account-circle-outline" /><span><b>{{ t("editor.boards.keeps", { maker: board.maintainer }) }}</b><small>{{ t("editor.boards.keeps_hint") }}</small></span></li>
      <li v-if="!board.waits"><Icon name="check-circle" class="bd-ok" /><span><b>{{ t("editor.boards.builds", { version: board.built }) }}</b><small>{{ t("editor.boards.builds_hint") }}</small></span></li>
    </ul>
    <p class="pd-warning">{{ t("editor.boards.untested") }}</p>
  </section>
  <section v-if="board.changes.length" class="pd-section" id="board-changes">
    <h3>{{ t("editor.boards.changes") }}</h3>
    <div v-for="change in board.changes" :key="change.version" class="bd-change"><b>{{ change.version }}</b><ul><li v-for="line in changeLines(change)" :key="line">{{ line }}</li></ul></div>
  </section>
  <p class="pd-links"><a :href="board.link" target="_blank" rel="noopener noreferrer">{{ t("editor.boards.page") }}</a><a :href="issuesOf(board.repo) || board.repo" target="_blank" rel="noopener noreferrer">{{ t("editor.boards.report") }}</a></p>
</template>

<style scoped>
.bd-kind { align-self: center; font-size: 13px; font-weight: 600; color: var(--muted); }
.bd-pic { flex: none; border-radius: 14px; }
.bd-go { height: 40px; font-size: 14px; }
.bd-ok { color: var(--good); }
.bd-change b { font-size: 13px; font-weight: 600; }
.bd-change ul { margin: 2px 0 0; padding-left: 18px; font-size: 13px; line-height: 1.5; color: var(--ink-2); }
</style>
