<script setup lang="ts">
// What the maker of a board someone added says of it (docs/OWN_BOARDS.md): who made it, that Tessera has not tested it,
// and what works, what doesn't and what nobody has tried. Under New screen and on the screen's settings.
import { t } from "../i18n";
import { issuesOf } from "../model/community-boards";
import type { OwnBoard } from "../types";
import BoardParts from "./BoardParts.vue";

defineProps<{ board: OwnBoard }>();
</script>

<template>
  <div class="own-board">
    <p class="own-maker">{{ t("editor.installer.own.made_by", { maker: board.maker, version: board.version }) }}
      <a v-if="board.link" :href="board.link" target="_blank" rel="noopener noreferrer">{{ t("editor.installer.own.page") }}</a>
      <a v-if="board.source === 'index' && issuesOf(board.link)" :href="issuesOf(board.link)!" target="_blank" rel="noopener noreferrer">{{ t("editor.boards.report") }}</a></p>
    <BoardParts :board="board" />
  </div>
</template>

<style scoped>
.own-board { display: grid; gap: 16px; text-align: left; }
.own-maker { margin: 0; font-size: 13.5px; line-height: 1.45; color: var(--ink-2); }
.own-maker a { margin-left: 8px; }
</style>
