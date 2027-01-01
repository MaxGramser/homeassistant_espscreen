<script setup lang="ts">
// The builds on their way, each screen's ring, name and step, and the way to the log: what the head's ring opens
// (BuildIndicator). A row opens its screen; the cross beside it cancels that build, after a yes (GitHub #499).
import { t } from "../i18n";
import { drawingText } from "../model/drawing";
import { waitingText } from "../model/screen-status";
import type { LineBuild, Screen } from "../types";
import Icon from "./ui/Icon.vue";
import ProgressRing from "./ui/ProgressRing.vue";
import { useBuildsStore } from "../stores/builds";
import { useDrawingsStore } from "../stores/drawings";
import { useSessionStore } from "../stores/session";
import { useUiStore } from "../stores/ui";

const builds = useBuildsStore();
const session = useSessionStore();
const ui = useUiStore();
const emit = defineEmits<{ done: [] }>();

// A screen waiting its turn is an empty ring; the one that runs says its step.
const percent = (screen: Screen) => builds.buildProgress(screen)?.percent ?? 0;
const step = (screen: Screen) => builds.buildProgress(screen)?.text ?? waitingText(builds.buildOf(screen));
function choose(screen: Screen) {
  emit("done");
  session.select(screen.id);
}
// Cancel asks first (builds.cancelBuild); the list stays open meanwhile, so the person sees the row go.
function cancel(screen: Screen) {
  const build = builds.buildOf(screen);
  if (build) void builds.cancelBuild(build, screen.name);
}
const drawings = useDrawingsStore();
const drawn = (build: LineBuild) => [drawingText(build), drawings.first(build)].filter(Boolean).join(" · ");
function showLog() {
  emit("done");
  ui.go("#firmware");
}
</script>

<template>
  <h4>{{ t("editor.build.title") }}</h4>
  <div v-for="screen in builds.buildingScreens" :key="screen.id" class="builds-item" :data-screen="screen.id">
    <button type="button" class="builds-row" :data-screen="screen.id" @click="choose(screen)">
      <ProgressRing :percent="percent(screen)" :label="`${screen.name} · ${step(screen)}`" />
      <span class="builds-name"><strong>{{ screen.name }}</strong><small>{{ step(screen) }}</small></span>
      <small class="builds-percent">{{ builds.buildProgress(screen) ? `${percent(screen)} %` : "" }}</small>
    </button>
    <button v-if="builds.canCancel(builds.buildOf(screen))" type="button" class="icon-btn builds-cancel" data-action="cancel"
      :aria-label="t('editor.build.cancel.label', { name: screen.name })" :title="t('editor.build.cancel.label', { name: screen.name })"
      @click="cancel(screen)"><Icon name="close" /></button>
  </div>
  <!-- A plugin drawn for the editor: in the same line, of no screen. -->
  <div v-for="build in builds.drawings" :key="`drawing-${build.id}`" class="builds-item" :data-drawing="build.draws?.plugin">
    <span class="builds-row">
      <ProgressRing :percent="build.percent ?? 0" :label="`${build.draws?.name} · ${drawn(build)}`" />
      <span class="builds-name"><strong>{{ build.draws?.name }}</strong><small>{{ drawn(build) }}</small></span>
      <small class="builds-percent">{{ build.percent ? `${build.percent} %` : "" }}</small>
    </span>
    <button v-if="builds.canCancel(build)" type="button" class="icon-btn builds-cancel" data-action="cancel"
      :aria-label="t('editor.build.cancel.label', { name: build.draws?.name || '' })" :title="t('editor.build.cancel.label', { name: build.draws?.name || '' })"
      @click="builds.cancelBuild(build, build.draws?.name || '')"><Icon name="close" /></button>
  </div>
  <button type="button" class="builds-log" @click="showLog"><Icon name="code-braces" />{{ t("editor.build.show_log") }}</button>
</template>
