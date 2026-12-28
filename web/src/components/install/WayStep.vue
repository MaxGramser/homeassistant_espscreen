<script setup lang="ts">
// New screen's question how the software gets made (docs/PREBUILT.md), only for a board GitHub makes firmware of ahead:
// the quick start, which is ready and only has to be written, or a build of its own, which takes its time first and is
// what a screen with plugins or lines of its own needs. Each card says what it gives and what it costs. A quick start
// that is not there now stays on the page and says why, so nobody wonders where it went; building always works.
import { computed } from "vue";
import { injectInstaller } from "../../composables/useInstaller";
import { t } from "../../i18n";
import Icon from "../ui/Icon.vue";

const install = injectInstaller();
const camera = computed(() => install.prebuilt?.plugins?.some((plugin) => plugin.id === "screen_camera"));
const cards = computed(() => [
  { key: "quick" as const, icon: "flash" as const, points: ["ready", "own", ...(camera.value ? ["camera"] : []), "later"] },
  { key: "build" as const, icon: "hammer-wrench" as const, points: ["plugins", "override", "slow"] },
]);
</script>

<template>
  <section class="ob-step way" data-step="way">
    <h1>{{ t("editor.installer.flow.way.title") }}</h1>
    <p class="ob-lead">{{ t(install.quickReady ? "editor.installer.flow.way.lead" : "editor.installer.flow.way.lead_build") }}</p>
    <fieldset id="install-way" class="ob-cards" style="--cards: 2">
      <legend class="sr-only">{{ t("editor.installer.flow.way.title") }}</legend>
      <label v-for="card in cards" :key="card.key" class="ob-card way-card" :data-way="card.key"
        :class="{ chosen: install.way === card.key, off: card.key === 'quick' && !install.quickReady }">
        <input type="radio" name="way" :value="card.key" v-model="install.way" :disabled="card.key === 'quick' && !install.quickReady" />
        <span class="ob-card-words">
          <span class="way-name"><Icon :name="card.icon" /><b>{{ t(`editor.installer.flow.way.${card.key}`) }}</b>
            <em v-if="card.key === 'quick' && install.quickReady" class="way-tag">{{ t("editor.installer.flow.way.recommended") }}</em></span>
          <small>{{ t(`editor.installer.flow.way.${card.key}_detail`) }}</small>
        </span>
        <span class="way-points">
          <span v-for="point in card.points" :key="point"><Icon :name="point === 'slow' ? 'clock-outline' : 'check'" />{{ t(`editor.installer.flow.way.points.${point}`) }}</span>
        </span>
        <span class="ob-tick" aria-hidden="true"><Icon name="check" /></span>
      </label>
    </fieldset>
    <p v-if="install.prebuilt && !install.quickReady" class="ob-note" id="way-why" role="status"><Icon name="alert-circle-outline" />{{ t(`editor.installer.flow.way.why.${install.quickState}`) }}</p>
  </section>
</template>
