<script setup lang="ts">
// What works on a board, what doesn't and what nobody has tried, part by part, in its maker's words.
import { computed } from "vue";
import { t } from "../i18n";
import { boardParts, PART_ICON, type CommunityBoard } from "../model/community-boards";
import Icon from "./ui/Icon.vue";

const props = defineProps<{ board: Pick<CommunityBoard, "works" | "does_not_work" | "not_tested"> }>();
const parts = computed(() => boardParts(props.board));
</script>

<template>
  <ul class="board-parts">
    <li v-for="part in parts" :key="part.state + part.name" :class="part.state" :data-part="part.state">
      <span class="bp-mark" aria-hidden="true"><Icon :name="PART_ICON[part.state]" /></span>
      <span><b>{{ part.name }}</b><small>{{ part.why || t(`editor.boards.part.${part.state}`) }}</small></span>
    </li>
  </ul>
</template>

<style scoped>
.board-parts { list-style: none; margin: 0; padding: 0; display: grid; grid-template-columns: repeat(auto-fit, minmax(200px, 1fr)); gap: 12px 22px; text-align: left; }
.board-parts li { display: grid; grid-template-columns: 22px minmax(0, 1fr); gap: 11px; align-items: start; }
.bp-mark { width: 22px; height: 22px; border-radius: 50%; display: grid; place-items: center; font-size: 14px; background: var(--seg); color: var(--muted); }
.works .bp-mark { background: var(--good-soft); color: var(--good); }
.does_not_work .bp-mark { background: var(--danger-soft); color: var(--danger); }
.board-parts b { display: block; font-size: 13.5px; font-weight: 550; line-height: 22px; overflow-wrap: anywhere; }
.board-parts small { display: block; font-size: 12.5px; color: var(--muted); line-height: 1.4; overflow-wrap: anywhere; }
</style>
