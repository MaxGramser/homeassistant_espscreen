<script setup lang="ts">
// While anything builds, one quiet ring in the head of the page (the sidebar's top, the overview's head on a phone), as
// a browser shows its downloads: how far the builds are together and how many there are, and a click lists each
// screen's with its step (BuildList). Nothing builds, nothing shows.
import { PopoverContent, PopoverPortal, PopoverRoot, PopoverTrigger } from "reka-ui";
import { computed, ref } from "vue";
import { t } from "../i18n";
import { drawingText } from "../model/drawing";
import { waitingText } from "../model/screen-status";
import BuildList from "./BuildList.vue";
import ProgressRing from "./ui/ProgressRing.vue";
import { useBuildsStore } from "../stores/builds";

const builds = useBuildsStore();
const open = ref(false);
const screens = computed(() => builds.buildingScreens);
// Every build's share together, one waiting its turn at nothing yet.
const count = computed(() => screens.value.length + builds.drawings.length);
const together = computed(() => Math.round((screens.value.reduce((sum, screen) => sum + (builds.buildProgress(screen)?.percent ?? 0), 0)
  + builds.drawings.reduce((sum, build) => sum + (build.percent ?? 0), 0)) / Math.max(1, count.value)));
const label = computed(() => count.value === 1 && builds.drawings.length ? `${builds.drawings[0].draws?.name} · ${drawingText(builds.drawings[0])}` : count.value === 1
  ? `${screens.value[0].name} · ${builds.buildProgress(screens.value[0])?.text ?? waitingText(builds.buildOf(screens.value[0]))}` : t("editor.build.count", count.value));
</script>

<template>
  <PopoverRoot v-if="count" v-model:open="open">
    <PopoverTrigger as-child>
      <button type="button" id="builds" class="icon-btn builds-btn" :aria-label="label" :title="label">
        <ProgressRing :percent="together" :label="label" :size="16" />
        <span v-if="count > 1" class="builds-count" aria-hidden="true">{{ count }}</span>
      </button>
    </PopoverTrigger>
    <PopoverPortal>
      <PopoverContent class="ui-popover builds-pop" align="start" side="bottom" :side-offset="6" :collision-padding="12">
        <BuildList @done="open = false" />
      </PopoverContent>
    </PopoverPortal>
  </PopoverRoot>
</template>
