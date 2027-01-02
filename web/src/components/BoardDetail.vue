<script setup lang="ts">
// A community board in the store's window (plugins/StoreWindow.vue), laid out as a plugin: the way to a screen with it, its
// stars and who looks after it beside its photo, what is printed on it and what works.
import { computed, ref, watch } from "vue";
import { editorNumber, t } from "../i18n";
import { boardTitle } from "../model/boards";
import { changeLines, issuesOf, type CommunityBoard } from "../model/community-boards";
import { useCommunityStore } from "../stores/community";
import { useUiStore } from "../stores/ui";
import BoardParts from "./BoardParts.vue";
import BoardPhoto from "./BoardPhoto.vue";
import StarPicker from "./StarPicker.vue";
import Icon from "./ui/Icon.vue";

const props = defineProps<{ board: CommunityBoard }>();
const community = useCommunityStore();
const ui = useUiStore();
// A heart for any board, stars for one a screen here has (board_numbers.py). The first heart asks once whether it counts.
const busy = ref(false), askingLike = ref(false);
async function going(asked: Promise<void>) {
  busy.value = true;
  try { await asked; } catch (error: any) { ui.toast(error.message); } finally { busy.value = false; }
}
function heart(consent = false) {
  if (!props.board.liked && !community.sharing?.consented && !consent) { askingLike.value = true; return; }
  askingLike.value = false;
  void going(community.like(props.board, !props.board.liked, consent));
}
watch(() => community.likeAsk, (asked) => { if (asked === props.board.id) { community.likeAsk = null; askingLike.value = true; } }, { immediate: true });
const numbers = computed(() => {
  const { rating, ratings = 0, homes = 0 } = props.board;
  return [rating != null ? t("editor.plugins.numbers.rating", { rating: editorNumber(rating.toFixed(1)), n: ratings }, ratings)
    : ratings ? t("editor.plugins.numbers.few", { n: ratings }, ratings) : "", homes ? t("editor.plugins.numbers.homes", { n: homes }, homes) : ""].filter(Boolean).join(" · ");
});
const facts = computed(() => [`${props.board.glass.width} × ${props.board.glass.height}`, props.board.chip, props.board.touch].filter(Boolean));
</script>

<template>
  <div class="pd-top">
    <span class="plugin-icon large" aria-hidden="true"><Icon name="tablet-dashboard" /></span>
    <div class="pd-title">
      <h2 id="board-name">{{ boardTitle({ name: board.name, inch: board.glass.inch }) }}</h2>
      <p class="pd-by">{{ t("editor.plugins.by", { maker: board.maintainer }) }} · {{ t("editor.boards.version", { version: board.version, date: board.date }) }}</p>
    </div>
    <span class="pd-top-end">
      <button v-if="community.sharing?.usable" type="button" class="pd-like" id="board-like" :class="{ on: board.liked }" :aria-pressed="Boolean(board.liked)" :disabled="busy"
        :aria-label="t(board.liked ? 'editor.plugins.likes.unlike' : 'editor.plugins.likes.like')" :title="t(board.liked ? 'editor.plugins.likes.unlike' : 'editor.boards.like_hint')"
        @click="heart()"><Icon :name="board.liked ? 'heart' : 'heart-outline'" /><span>{{ board.likes || 0 }}</span></button>
    </span>
  </div>
  <div v-if="askingLike" class="pd-confirm" id="board-like-ask">
    <p>{{ t("editor.boards.like_ask") }} <a href="https://tessera-maxgramser.on-forge.com/privacy" target="_blank" rel="noopener">{{ t("editor.plugins.privacy") }}</a></p>
    <div class="pd-buttons">
      <button type="button" class="btn primary" id="board-like-yes" @click="heart(true)"><Icon name="heart" />{{ t("editor.plugins.likes.like") }}</button>
      <button type="button" class="btn quiet" @click="askingLike = false">{{ t("editor.common.cancel") }}</button>
    </div>
  </div>
  <p v-if="numbers" class="pd-numbers" id="board-numbers"><Icon v-if="board.rating != null" name="star" class="pd-star" />{{ numbers }}</p>

  <div class="pd-columns">
    <div class="pd-side">
      <button type="button" class="btn primary bd-go" id="board-set-up" :disabled="!!board.waits" @click="community.setUp(board.id)">{{ t("editor.boards.set_up") }}</button>
      <p v-if="board.waits" class="pd-warning" id="board-waits">{{ t("editor.boards.waits", { maker: board.maintainer }) }}</p>
      <div v-if="community.sharing?.usable && (board.here || board.stars)" class="pd-rate" id="board-rate">
        <span class="pd-rate-label">{{ board.stars ? t("editor.plugins.stars.yours") : t("editor.plugins.stars.give") }}</span>
        <StarPicker :model-value="board.stars ?? null" :label="t('editor.plugins.stars.label', { name: board.name })" :disabled="busy || !board.here" small id="board-rate-stars" @update:model-value="(stars: number) => going(community.rate(board, stars))" />
        <button v-if="board.stars" type="button" class="btn link pd-rate-clear" id="board-rate-clear" :disabled="busy" @click="going(community.rate(board, null))">{{ t("editor.plugins.stars.clear") }}</button>
      </div>
      <div class="pd-facts">
        <section class="pd-section">
          <h3>{{ t("editor.boards.who") }}</h3>
          <ul class="pd-list">
            <li><Icon name="account-circle-outline" /><span><b>{{ t("editor.boards.keeps", { maker: board.maintainer }) }}</b><small>{{ t("editor.boards.keeps_hint") }}</small></span></li>
            <li v-if="!board.waits"><Icon name="check-circle" class="bd-ok" /><span><b>{{ t("editor.boards.builds", { version: board.built }) }}</b><small>{{ t("editor.boards.builds_hint") }}</small></span></li>
          </ul>
          <p class="pd-warning">{{ t("editor.boards.untested") }}</p>
        </section>
        <p class="pd-links"><a :href="board.link" target="_blank" rel="noopener noreferrer">{{ t("editor.boards.page") }}</a><a :href="issuesOf(board.repo) || board.repo" target="_blank" rel="noopener noreferrer">{{ t("editor.boards.report") }}</a></p>
      </div>
    </div>

    <div class="pd-main">
      <BoardPhoto :board="board" class="bd-pic" />
      <p class="pd-chips"><em class="plugin-chip">{{ t("editor.boards.kind") }}</em><em v-for="fact in facts" :key="fact" class="plugin-chip attribute">{{ fact }}</em></p>
      <p class="pd-description">{{ t("editor.boards.printed", { model: board.model }) }}</p>
      <section class="pd-section"><h3>{{ t("editor.boards.what_works") }}</h3><BoardParts :board="board" /></section>
      <section v-if="board.changes.length" class="pd-section" id="board-changes">
        <h3>{{ t("editor.boards.changes") }}</h3>
        <div v-for="change in board.changes" :key="change.version" class="bd-change"><b>{{ change.version }}</b><ul><li v-for="line in changeLines(change)" :key="line">{{ line }}</li></ul></div>
      </section>
    </div>
  </div>
</template>

<style scoped>
.bd-pic { flex: none; border-radius: 14px; }
.bd-go { width: 100%; height: 40px; font-size: 14px; }
.bd-ok { color: var(--good); }
.bd-change b { font-size: 13px; font-weight: 600; }
.bd-change ul { margin: 2px 0 0; padding-left: 18px; font-size: 13px; line-height: 1.5; color: var(--ink-2); }
</style>
