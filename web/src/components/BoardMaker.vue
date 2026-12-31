<script setup lang="ts">
// Your screen isn't here? Making a board and keeping it up, in three steps under the list, as PluginMaker.vue is for a
// plugin. The board helper has the whole way in it, for an AI to follow: from the cable to the pull request that lists the
// board (board_helper/AGENTS.md).
import { t } from "../i18n";
import { useCommunityStore } from "../stores/community";
import Icon from "./ui/Icon.vue";

const community = useCommunityStore();
const GUIDE = "https://github.com/MaxGramser/tessera-plugins/blob/main/docs/BOARDS.md";
</script>

<template>
  <section class="plugin-maker" id="board-maker">
    <header class="pm-head">
      <span class="pm-mark" aria-hidden="true"><Icon name="tablet-dashboard" /></span>
      <div class="pm-words">
        <h2>{{ t("editor.boards.maker.title") }}</h2>
        <p>{{ t("editor.boards.maker.lead") }}</p>
      </div>
      <a class="btn link pm-guide" :href="GUIDE" target="_blank" rel="noopener">{{ t("editor.boards.maker.guide") }}<Icon name="arrow-right" /></a>
    </header>
    <ol class="pm-steps">
      <li>
        <span class="pm-step"><Icon name="hammer-wrench" /></span>
        <b>{{ t("editor.boards.maker.make.title") }}</b>
        <p>{{ t("editor.boards.maker.make.text") }}</p>
        <a class="btn quiet" id="maker-helper" href="api/boards/helper" download="tessera-board-helper.zip"><Icon name="tray-arrow-down" />{{ t("editor.installer.own.helper_button") }}</a>
      </li>
      <li>
        <span class="pm-step"><Icon name="tablet-dashboard" /></span>
        <b>{{ t("editor.boards.maker.use.title") }}</b>
        <p>{{ t("editor.boards.maker.use.text") }}</p>
        <button type="button" class="btn quiet" id="maker-add" @click="community.addOne()"><Icon name="link-variant" />{{ t("editor.installer.own.title") }}</button>
      </li>
      <li>
        <span class="pm-step"><Icon name="account-multiple-outline" /></span>
        <b>{{ t("editor.boards.maker.share.title") }}</b>
        <p>{{ t("editor.boards.maker.share.text") }}</p>
        <q>{{ t("editor.boards.maker.share.say") }}</q>
      </li>
    </ol>
  </section>
</template>

<style scoped>
/* Beside an open board the three stand under each other before a key outgrows its card. */
.pm-steps { grid-template-columns: repeat(auto-fit, minmax(232px, 1fr)); }
.pm-steps q { margin-top: 6px; padding: 7px 11px; border-radius: 9px; background: var(--surface-2); font-size: 12.5px; font-weight: 500; }
</style>
