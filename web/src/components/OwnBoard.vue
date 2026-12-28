<script setup lang="ts">
// What the maker of a board someone added says of it (docs/OWN_BOARDS.md): who made it, that Tessera has not tested it,
// and what works, what doesn't and what nobody has tried, all three always. Under New screen and on the screen's settings.
import { computed } from "vue";
import { t } from "../i18n";
import type { OwnBoard } from "../types";

const props = defineProps<{ board: OwnBoard }>();
const lists = computed(() => (["works", "does_not_work", "not_tested"] as const).map((key) => ({ key, lines: props.board[key] })));
</script>

<template>
  <div class="own-board">
    <p class="own-maker">{{ t("editor.installer.own.made_by", { maker: board.maker, version: board.version }) }}
      <a v-if="board.link" :href="board.link" target="_blank" rel="noopener noreferrer">{{ t("editor.installer.own.page") }}</a></p>
    <div class="own-lists">
      <section v-for="list in lists" :key="list.key" :data-list="list.key">
        <h5>{{ t(`editor.installer.own.${list.key}`) }}</h5>
        <ul v-if="list.lines.length"><li v-for="line in list.lines" :key="line">{{ line }}</li></ul>
        <p v-else>–</p>
      </section>
    </div>
  </div>
</template>

<style scoped>
.own-board { display: grid; gap: 14px; text-align: left; }
.own-maker { margin: 0; font-size: 13.5px; line-height: 1.45; color: var(--ink-2); }
.own-lists { display: grid; grid-template-columns: repeat(auto-fit, minmax(150px, 1fr)); gap: 14px 20px; }
.own-lists h5 { margin: 0 0 4px; font-size: 13px; font-weight: 600; }
.own-lists ul { margin: 0; padding-left: 16px; }
.own-lists li, .own-lists p { margin: 0; font-size: 13px; line-height: 1.45; color: var(--muted); overflow-wrap: anywhere; }
</style>
