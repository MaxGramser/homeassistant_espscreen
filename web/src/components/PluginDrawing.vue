<script setup lang="ts">
// Drawing a plugin's tile on the add-on's machine, for a plugin the editor has no drawing of (stores/drawings.ts): the key
// that asks for it, its turn in the build line, how far it is, and why it did not come. On the tile itself (`small`) in a
// few words; in the tile's settings with the whole story, the log and the way to cancel.
import { computed, watchEffect } from "vue";
import { t } from "../i18n";
import { drawingText } from "../model/drawing";
import { buildLogHref, useBuildsStore } from "../stores/builds";
import { useDrawingsStore } from "../stores/drawings";
import { useScreenStore } from "../stores/screen";
import ProgressRing from "./ui/ProgressRing.vue";

const props = defineProps<{ plugin: string; small?: boolean }>();
const scr = useScreenStore(), drawings = useDrawingsStore(), builds = useBuildsStore();
watchEffect(() => drawings.ask(scr.currentScreen));
const undrawn = computed(() => drawings.of(scr.currentScreen, props.plugin));
const build = computed(() => drawings.buildOf(undrawn.value));
const busy = computed(() => Boolean(undrawn.value && drawings.asking.includes(undrawn.value.key)));
const words = computed(() => (build.value ? drawingText(build.value) : ""));
const first = computed(() => (build.value ? drawings.first(build.value) : ""));
const percent = computed(() => (build.value?.state === "running" ? build.value.percent ?? 0 : 0));
const draw = () => { if (scr.currentScreen) void drawings.draw(scr.currentScreen, props.plugin); };
</script>

<template>
  <template v-if="small">
    <small v-if="build" class="drawing-now" role="status"><ProgressRing :percent="percent" :label="words" /><template v-if="percent">{{ percent }} % · </template>{{ words }}</small>
    <small v-if="build && first" class="drawing-first">{{ first }}</small>
    <template v-else-if="!build">
      <small v-if="undrawn?.state === 'failed'" class="where">{{ t("editor.drawing.failed") }}</small>
      <!-- The tile under it is dragged and opened: the key answers by itself. -->
      <button v-else-if="undrawn?.state === 'can'" type="button" class="btn tonal mini drawing-go" :disabled="busy" @pointerdown.stop @click.stop="draw">{{ t("editor.drawing.go") }}</button>
      <small v-else class="where">{{ t("editor.plugin_tile.on_screen") }}</small>
    </template>
  </template>
  <div v-else-if="undrawn" class="drawing" id="plugin-drawing">
    <template v-if="build">
      <p class="drawing-now" role="status"><ProgressRing :percent="percent" :label="words" :size="16" /><strong>{{ words }}</strong><span v-if="percent">{{ percent }} %</span></p>
      <p v-if="first" class="hint">{{ first }}</p>
      <p v-if="build.phase === 'tools'" class="hint">{{ t("editor.drawing.tools_once") }}</p>
      <button v-if="builds.canCancel(build)" type="button" class="btn quiet mini" data-action="cancel" @click="builds.cancelBuild(build, build.draws?.name || '')">{{ t("editor.build.cancel.button") }}</button>
    </template>
    <template v-else>
      <p class="hint" :class="{ warn: undrawn.state === 'failed' }">{{ undrawn.reason || t("editor.drawing.about") }}</p>
      <div v-if="undrawn.state !== 'never'" class="drawing-keys">
        <button type="button" class="btn tonal mini drawing-go" :disabled="busy" @click="draw">{{ t(undrawn.state === "failed" ? "editor.drawing.again" : "editor.drawing.go") }}</button>
        <a v-if="undrawn.log" class="btn link mini" :href="buildLogHref(undrawn.log)" download>{{ t("editor.build.show_log") }}</a>
      </div>
    </template>
  </div>
</template>
